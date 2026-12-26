#include "recording.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

/* 主线程负责打开和封装，预览线程负责写入。
 * 关闭文件与追加帧使用同一把锁，避免 FFmpeg 读到还没写完的数据。 */
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *stream;
static char session[PATH_MAX];
static char input_path[PATH_MAX];
static unsigned long frames;
static long long first_frame_ms, last_frame_ms;
static int write_failed;

int recording_open(const char *directory)
{
    int written = snprintf(session, sizeof(session), "%s/.recording-XXXXXX", directory);
    if (written < 0 || (size_t)written >= sizeof(session) ||
        (size_t)written + sizeof("/capture.mjpeg") >= sizeof(input_path)) {
        errno = ENAMETOOLONG;
        return -1;
    }

    /* 临时目录建在视频目录中，既能隔离每次录制，也方便最后
     * 将完整 AVI 发布到同一文件系统，避免用户看到半个 AVI。 */
    if (!mkdtemp(session))
        return -1;
    snprintf(input_path, sizeof(input_path), "%s/capture.mjpeg", session);

    pthread_mutex_lock(&lock);
    stream = fopen(input_path, "wb");
    frames = 0;
    first_frame_ms = last_frame_ms = 0;
    write_failed = 0;
    int error = stream ? 0 : errno;
    pthread_mutex_unlock(&lock);

    if (error) {
        rmdir(session);
        errno = error;
        return -1;
    }
    return 0;
}

void recording_append(const struct jpg_data *frame, long long timestamp_ms)
{
    pthread_mutex_lock(&lock);
    if (stream && !write_failed) {
        /* 摄像头的每一帧都是 JPEG。按采集顺序拼接，形成 MJPEG
         * 字节流。用原始 JPEG 帧封装，保留摄像头原始画面尺寸。 */
        size_t length = (size_t)frame->jpg_size;
        if (fwrite(frame->jpg_data, 1, length, stream) != length) {
            write_failed = errno ? errno : EIO;
        } else {
            if (frames == 0)
                first_frame_ms = timestamp_ms;
            last_frame_ms = timestamp_ms;
            ++frames;
        }
    }
    pthread_mutex_unlock(&lock);
}

static int mux_avi(const char *input, const char *rate, const char *output,
                   const char *rate_option)
{
    /* 直接传参数给 FFmpeg，路径里有空格也能用。-c:v copy 只封装
     * 视频流，避免 ARM 开发板为每一帧重复做解码和编码。 */
    const char *program = getenv("CAMERA_FFMPEG");
    if (!program || !*program) {
        if (access("/root/project/ffmpeg", X_OK) == 0)
            program = "/root/project/ffmpeg";
        else if (access("/IOT/ffmpeg", X_OK) == 0)
            program = "/IOT/ffmpeg";
        else
            program = "ffmpeg";
    }
    char *const args[] = {
        (char *)program, "-y", "-loglevel", "error", "-f", "mjpeg",
        (char *)rate_option, (char *)rate, "-i", (char *)input, "-an",
        "-c:v", "copy", "-f", "avi", (char *)output, NULL
    };
    pid_t child, waited;
    int status;
    int error = posix_spawnp(&child, program, NULL, NULL, args, environ);
    if (error) {
        fprintf(stderr, "Cannot start %s: %s\n", program, strerror(error));
        errno = error;
        return -1;
    }
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    if (waited < 0)
        return -1;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        errno = EIO;
        return -1;
    }
    return 0;
}

int recording_finish(void)
{
    char staging[PATH_MAX], output[PATH_MAX], rate[32];
    unsigned long count;
    long long span;
    int error;

    /* 在锁内关闭并摘掉文件句柄，锁外再启动 FFmpeg。
     * 此后预览照常采集，但新帧不会进入这次录像。 */
    pthread_mutex_lock(&lock);
    if (!stream) {
        pthread_mutex_unlock(&lock);
        errno = EINVAL;
        return -1;
    }
    error = write_failed;
    if (fclose(stream) != 0 && !error)
        error = errno ? errno : EIO;
    stream = NULL;
    count = frames;
    span = last_frame_ms - first_frame_ms;
    pthread_mutex_unlock(&lock);

    if (count == 0 && !error) {
        unlink(input_path);
        rmdir(session);
        errno = ENODATA;
        return -1;
    }

    /* AVI 使用一个固定帧率。用帧数和采集跨度估算平均值，
     * 避免写死 25 fps 导致录像整体快进或慢放。 */
    unsigned long fps_milli = count > 1 && span > 0
        ? (unsigned long)((count - 1) * 1000000ULL / (unsigned long long)span)
        : 25000;
    if (fps_milli == 0)
        fps_milli = 1;
    snprintf(rate, sizeof(rate), "%lu/1000", fps_milli);

    snprintf(staging, sizeof(staging), "%s/video.avi", session);
    const char *suffix = strrchr(session, '-') + 1;
    const char *name = strrchr(session, '/') + 1;
    int length = snprintf(output, sizeof(output), "%.*svideo-%lld-%s.avi",
                          (int)(name - session), session, (long long)time(NULL), suffix);
    if (!error && (length < 0 || (size_t)length >= sizeof(output)))
        error = ENAMETOOLONG;
    if (!error && mux_avi(input_path, rate, staging, "-framerate") < 0) {
        error = errno;
        /* 旧版 FFmpeg 的 MJPEG 输入可能只接受输入选项 -r。 */
        if (error == EIO)
            error = mux_avi(input_path, rate, staging, "-r") < 0 ? errno : 0;
    }
    if (!error) {
        /* 先保留名字，避免覆盖旧录像，再用同一文件系统内的
         * rename 发布录像。这样也能用于不支持硬链接的存储卡。 */
        int reservation = open(output, O_WRONLY | O_CREAT | O_EXCL, 0666);
        if (reservation < 0) {
            error = errno;
        } else {
            if (close(reservation) < 0 || rename(staging, output) < 0) {
                error = errno;
                unlink(output);
            }
        }
    }
    unlink(staging);

    if (error) {
        /* 导出或写入失败时保留已采集的数据，终端会给出恢复路径。 */
        fprintf(stderr, "Recording data retained at %s (input rate %s)\n",
                input_path, rate);
        errno = error;
        return -1;
    }

    unlink(input_path);
    rmdir(session);
    printf("Saved %s\n", output);
    return 0;
}
