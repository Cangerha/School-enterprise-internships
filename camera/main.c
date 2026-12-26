#include "lcd.h"
#include "ts.h"
#include "photo.h"
#include "recording.h"
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <time.h>
#include <signal.h>
#include <sys/ioctl.h>

enum { SCREEN_W = 800, SCREEN_H = 480, PREVIEW_W = 680 };
enum { BUTTON_X = 740, BUTTON_Y = 235, BUTTON_R = 42 };
enum { THUMB_MS = 1000 };
enum camera_mode { PHOTO, VIDEO_READY, VIDEO_RECORDING };

extern int *lcd_buf;

static pthread_mutex_t frame_lock = PTHREAD_MUTEX_INITIALIZER;
static struct jpg_data latest_frame, displayed_frame;
static unsigned long frame_number, displayed_number;
static int preview_running = 1;
static int preview_failed;

static struct photo_job {
    struct jpg_data frame;
    char path[PATH_MAX];
    int width, height;
    int thumbnail[THUMB_W * THUMB_H];
    int error;
} job;

/* 拍照线程写完结果才设置 photo_done。主线程收到结果后先 join，
 * 之后才能读取路径和缩略图，也才能把 job 交给下一次连拍。 */
static pthread_mutex_t photo_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t photo_worker;
static int photo_busy, photo_done;
static char latest_photo_path[PATH_MAX];
static int latest_thumbnail[THUMB_W * THUMB_H];
static long long highlight_until;
static unsigned int photo_sequence;

static enum camera_mode mode = PHOTO;
static int flash_enabled, page_open = 1;
static int shutter_pressed;
static long long recording_started;
static const char *photo_directory = "/root/project/photos";
static const char *video_directory = "/root/project/video";
static struct input_absinfo touch_x_range, touch_y_range;
static int touch_debug;

/* 已有目录直接使用。若同名路径是普通文件，保留文件并报告错误。 */
static int ensure_save_directory(const char *path)
{
    struct stat info;
    if (mkdir(path, 0777) == 0)
        return 0;
    if (errno != EEXIST)
        return -1;
    if (stat(path, &info) < 0)
        return -1;
    if (S_ISDIR(info.st_mode))
        return 0;
    errno = ENOTDIR;
    return -1;
}

/* 按驱动实际报告的范围换算到界面坐标。 */
static int touch_to_screen(int value, const struct input_absinfo *range, int size)
{
    long long span = (long long)range->maximum - range->minimum;
    if (span <= 0)
        return value;
    if (value <= range->minimum)
        return 0;
    if (value >= range->maximum)
        return size - 1;
    return (int)(((long long)value - range->minimum) * (size - 1) / span);
}

static long long now_ms(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (long long)now.tv_sec * 1000 + now.tv_nsec / 1000000;
}

/* 摄像头只由这个线程打开和关闭。主线程拿到的是 JPEG 的副本，
 * 因此绘制和保存期间，采集可以继续更新最新帧。 */
static void *preview_thread(void *unused)
{
    struct jpg_data frame;
    char device[] = "/dev/video7";
    int initialized = 0;
    int failed;

    /* 设备不存在或无法访问时，不进入旧库的采集初始化流程。 */
    if (access(device, R_OK | W_OK) < 0)
        perror(device);
    else
        initialized = linux_v4l2_yuyv_init(device) >= 0;
    failed = !initialized;
    (void)unused;

    if (initialized)
        failed = linux_v4l2_start_yuyv_capturing() < 0;
    while (!failed) {
        int running;
        pthread_mutex_lock(&frame_lock);
        running = preview_running;
        pthread_mutex_unlock(&frame_lock);
        if (!running)
            break;

        if (linux_v4l2_get_yuyv_data(&frame) < 0 ||
            frame.jpg_size <= 0 || frame.jpg_size > sizeof(frame.jpg_data)) {
            failed = 1;
            break;
        }
        pthread_mutex_lock(&frame_lock);
        latest_frame.jpg_size = frame.jpg_size;
        memcpy(latest_frame.jpg_data, frame.jpg_data, frame.jpg_size);
        ++frame_number;
        pthread_mutex_unlock(&frame_lock);
        recording_append(&frame, now_ms());
    }

    if (initialized)
        linux_v4l2_yuyv_quit();
    pthread_mutex_lock(&frame_lock);
    preview_failed = failed;
    pthread_mutex_unlock(&frame_lock);
    return NULL;
}

static void *photo_thread(void *arg)
{
    struct photo_job *capture = arg;
    capture->error = save_photo_bmp(&capture->frame, capture->path,
                                    capture->width, capture->height,
                                    capture->thumbnail) < 0 ? errno : 0;
    pthread_mutex_lock(&photo_lock);
    photo_done = 1;
    pthread_mutex_unlock(&photo_lock);
    return NULL;
}

/* 快门使用主线程已经画过的那帧。尺寸也在此时固定，
 * 用户随后切换分辨率，只会影响下一次拍照。 */
static int start_photo_capture(void)
{
    int length, result;
    struct timespec now;
    if (photo_busy || !displayed_number)
        return 0;

    if (ensure_save_directory(photo_directory) < 0) {
        perror(photo_directory);
        return 0;
    }

    clock_gettime(CLOCK_REALTIME, &now);
    length = snprintf(job.path, sizeof(job.path), "%s/photo-%lld-%09ld-%u.bmp",
                      photo_directory, (long long)now.tv_sec, now.tv_nsec,
                      ++photo_sequence);
    if (length < 0 || length >= sizeof(job.path)) {
        fprintf(stderr, "Photo path is too long\n");
        return 0;
    }

    job.frame.jpg_size = displayed_frame.jpg_size;
    memcpy(job.frame.jpg_data, displayed_frame.jpg_data, displayed_frame.jpg_size);
    job.width = PHOTO_W;
    job.height = PHOTO_H;
    photo_done = 0;
    result = pthread_create(&photo_worker, NULL, photo_thread, &job);
    if (result) {
        fprintf(stderr, "Photo thread: %s\n", strerror(result));
        return 0;
    }
    photo_busy = 1;
    return 1;
}

/* 只在 BMP 成功写完后切换最近照片。白框由主循环根据时间绘制，
 * 拍照线程不用等这一秒，连拍时也能接着保存下一张。 */
static void collect_photo_result(int wait)
{
    int done;
    if (!photo_busy)
        return;

    pthread_mutex_lock(&photo_lock);
    done = photo_done;
    pthread_mutex_unlock(&photo_lock);
    if (!done && !wait)
        return;

    pthread_join(photo_worker, NULL);
    photo_busy = 0;
    if (job.error) {
        fprintf(stderr, "%s: %s\n", job.path, strerror(job.error));
        return;
    }
    strcpy(latest_photo_path, job.path);
    memcpy(latest_thumbnail, job.thumbnail, sizeof(latest_thumbnail));
    highlight_until = now_ms() + THUMB_MS;
    printf("Saved %s\n", latest_photo_path);
}

/* 视频目录打开成功后再启动计时和红色方块，避免用户在目录
 * 不可写时误以为已经开始录像。 */
static void start_recording(void)
{
    if (ensure_save_directory(video_directory) < 0 ||
        recording_open(video_directory) < 0) {
        perror(video_directory);
        return;
    }
    recording_started = now_ms();
    mode = VIDEO_RECORDING;
}

/* 停止按钮和上滑退出走同一个保存入口。录制模块先关掉
 * MJPEG 输入，再运行 FFmpeg，成功之后才发布最终 AVI。 */
static void stop_recording(void)
{
    if (recording_finish() < 0)
        perror("Save AVI");
    mode = VIDEO_READY;
}

static int in_shutter(int x, int y)
{
    int dx = x - BUTTON_X, dy = y - BUTTON_Y;
    return dx * dx + dy * dy <= BUTTON_R * BUTTON_R;
}

/* 松手先判断上滑，再判断按钮点击。一次有效点击拍一张。 */
static void touch_up(int x, int y, int start_x, int start_y)
{
    int was_pressed = shutter_pressed;
    fprintf(stderr, "[Touch] X=%d Y=%d\n", x, y);
    if (touch_debug)
        fprintf(stderr, "Touch up: start=%d,%d end=%d,%d shutter=%d mode=%d\n",
                start_x, start_y, x, y, was_pressed, mode);
    shutter_pressed = 0;
    if (start_y - y > 70 && abs(x - start_x) < start_y - y) {
        if (mode == VIDEO_RECORDING)
            stop_recording();
        /* 底部上滑进入后台任务：主进程收到 SIGSTOP 后显示最近任务，SIGCONT 恢复相机 */
        kill(0, SIGSTOP);
        return;
    }
    if (abs(x - start_x) > 35 || abs(y - start_y) > 35)
        return;

    if (was_pressed && in_shutter(x, y)) {
        if (mode == PHOTO)
            start_photo_capture();
        else if (mode == VIDEO_READY)
            start_recording();
        else if (mode == VIDEO_RECORDING)
            stop_recording();
    } else if (x >= PREVIEW_W && start_x >= PREVIEW_W && mode != VIDEO_RECORDING) {
        if (y >= 70 && y < 130)
            flash_enabled = !flash_enabled;  /* 预留硬件闪光控制 */
        else if (y >= 410)
            mode = x < BUTTON_X ? PHOTO : VIDEO_READY;
        /* 缩略图的图片阅览入口预留，路径在 latest_photo_path 中。 */
    }
}

/* 等 SYN_REPORT 汇齐这一组坐标，再判断按下、移动或松手。 */
static void process_touch(const struct input_event *event)
{
    static int x, y, start_x, start_y, down, contact;

    if (touch_debug && event->type != EV_SYN)
        fprintf(stderr, "Touch event: type=%u code=%u value=%d\n",
                event->type, event->code, event->value);


    if (event->type == EV_ABS && event->code == ABS_X)
        x = touch_to_screen(event->value, &touch_x_range, SCREEN_W);
    if (event->type == EV_ABS && event->code == ABS_Y)
        y = touch_to_screen(event->value, &touch_y_range, SCREEN_H);
    if (event->type == EV_KEY && event->code == BTN_TOUCH)
        contact = event->value != 0;
    if (event->type != EV_SYN || event->code != SYN_REPORT)
        return;

    if (contact && !down) {
        down = 1;
        start_x = x;
        start_y = y;
        shutter_pressed = in_shutter(x, y);
    } else if (!contact && down) {
        down = 0;
        touch_up(x, y, start_x, start_y);
    } else if (down && !in_shutter(x, y)) {
        shutter_pressed = 0;
    }
}

/* 右侧面板先在内存画完整，再逐行复制到 LCD。
 * 预览只写左侧，所以不会先盖掉按钮或计时。 */
enum { PANEL_W = SCREEN_W - PREVIEW_W };
static int panel[SCREEN_H][PANEL_W];

static void fill_rect(int x, int y, int width, int height, int color)
{
    int row, col;
    for (row = y; row < y + height; ++row)
        for (col = x; col < x + width; ++col)
            panel[row][col - PREVIEW_W] = color;
}

static void circle(int radius, int thickness, int color)
{
    int x, y;
    int inner = radius - thickness;
    for (y = -radius; y <= radius; ++y) {
        for (x = -radius; x <= radius; ++x) {
            int squared = x * x + y * y;
            if (squared <= radius * radius &&
                (inner <= 0 || squared >= inner * inner))
                panel[BUTTON_Y + y][BUTTON_X + x - PREVIEW_W] = color;
        }
    }
}

/* 简单点阵字模，原工程没有字体库。这里覆盖界面实际用到的字符。 */
static void draw_text(int x, int y, const char *text, int color)
{
    static const char glyphs[] = "0123456789x:PHOTVIDEFLASN";
    static const unsigned char rows[][5] = {
        {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},
        {7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},{7,5,7,5,7},{7,5,7,1,7},
        {0,5,2,5,0},{0,2,0,2,0},{7,5,7,4,4},{5,5,7,5,5},
        {7,5,5,5,7},{7,2,2,2,2},{5,5,5,5,2},{7,2,2,2,7},
        {6,5,5,5,6},{7,4,6,4,7},{7,4,6,4,4},{4,4,4,4,7},
        {2,5,7,5,5},{7,4,7,1,7},{5,7,7,7,5}
    };
    for (; *text; ++text, x += 8) {
        const char *glyph = strchr(glyphs, *text);
        int row, col;
        if (!glyph)
            continue;
        for (row = 0; row < 5; ++row)
            for (col = 0; col < 3; ++col)
                if (rows[glyph - glyphs][row] & (4 >> col))
                    fill_rect(x + 2 * col, y + 2 * row, 2, 2, color);
    }
}

static void draw_controls(long long now)
{
    enum { WHITE = 0xffffff, RED = 0xff2525, DIM = 0x888888 };
    int radius = mode == PHOTO && shutter_pressed ? 38 : BUTTON_R;
    char label[32];
    int y;
    static int last_mode = -1, last_radius, last_flash, last_border;
    static long long last_second = -2, last_photo;
    long long second = mode == VIDEO_RECORDING ? (now - recording_started) / 1000 : -1;
    int border = now < highlight_until;

    /* 控件状态或秒数变化才重画。定时器结束时也会触发一次。 */
    if (last_mode == (int)mode && last_radius == radius &&
        last_flash == flash_enabled && last_border == border &&
        last_second == second && last_photo == highlight_until)
        return;
    last_mode = mode;
    last_radius = radius;
    last_flash = flash_enabled;
    last_border = border;
    last_second = second;
    last_photo = highlight_until;

    fill_rect(PREVIEW_W, 0, SCREEN_W - PREVIEW_W, SCREEN_H, 0x161616);
    snprintf(label, sizeof(label), "%dx%d", PHOTO_W, PHOTO_H);
    draw_text(712, 34, label, WHITE);
    draw_text(720, 92, "FLASH", flash_enabled ? 0xffdd55 : DIM);

    circle(radius, 2, WHITE);
    if (mode == PHOTO)
        circle(radius - 9, radius, WHITE);
    else if (mode == VIDEO_READY) {
        circle(radius - 9, radius, WHITE);
        circle(13, 13, RED);
    } else {
        fill_rect(BUTTON_X - 14, BUTTON_Y - 14, 28, 28, RED);
        fill_rect(BUTTON_X - 11, BUTTON_Y - 17, 22, 34, RED);
    }

    if (latest_photo_path[0]) {
        if (now < highlight_until)
            fill_rect(690, 340, THUMB_W + 4, THUMB_H + 4, WHITE);
        for (y = 0; y < THUMB_H; ++y)
            memcpy(panel[342 + y] + 692 - PREVIEW_W,
                   latest_thumbnail + y * THUMB_W, THUMB_W * sizeof(int));
    }

    draw_text(687, 433, "PHOTO", mode == PHOTO ? WHITE : DIM);
    draw_text(750, 433, "VIDEO", mode == PHOTO ? DIM : RED);
    if (mode == VIDEO_RECORDING) {
        snprintf(label, sizeof(label), "%02lld:%02lld", (second / 60) % 1000, second % 60);
        fill_rect(695, 141, 90, 23, 0x222222);
        draw_text(713, 147, label, WHITE);
    }
    for (y = 0; y < SCREEN_H; ++y)
        memcpy(lcd_buf + y * SCREEN_W + PREVIEW_W, panel[y], sizeof(panel[y]));
}

/* LCD 只有主线程写入，预览和控件绘制顺序固定，缩略图、按压
 * 状态和计时不会被摄像头线程覆盖。 */
static void draw_preview(void)
{
    unsigned long number = displayed_number;
    pthread_mutex_lock(&frame_lock);
    if (frame_number != displayed_number) {
        number = frame_number;
        displayed_frame.jpg_size = latest_frame.jpg_size;
        memcpy(displayed_frame.jpg_data, latest_frame.jpg_data, latest_frame.jpg_size);
    }
    pthread_mutex_unlock(&frame_lock);

    if (number != displayed_number) {
        lcd_draw_camera(0, 0, PREVIEW_W, SCREEN_H,
                        (char *)displayed_frame.jpg_data, displayed_frame.jpg_size);
        displayed_number = number;
    }
}

int main(int argc, char **argv)
{
    int touch_fd, status;
    struct pollfd input;
    struct input_event event;
    pthread_t preview;

    // 1. 初始化 LCD 和触摸屏。目录待定，暂时通过参数传入。
    if (argc > 1)
        photo_directory = argv[1];
    if (argc > 2)
        video_directory = argv[2];

    if (lcd_open() < 0)
        return EXIT_FAILURE;
    lcd_clear();

    const char *touch_device = getenv("CAMERA_TOUCH_DEVICE");
    touch_debug = getenv("CAMERA_TOUCH_DEBUG") != NULL;
    if (!touch_device || !*touch_device)
        touch_device = "/dev/input/event0";
    touch_fd = open(touch_device, O_RDONLY | O_NONBLOCK);
    if (touch_fd < 0) {
        perror(touch_device);
        lcd_close();
        return EXIT_FAILURE;
    }
    if (ioctl(touch_fd, EVIOCGABS(ABS_X), &touch_x_range) < 0)
        memset(&touch_x_range, 0, sizeof(touch_x_range));
    if (ioctl(touch_fd, EVIOCGABS(ABS_Y), &touch_y_range) < 0)
        memset(&touch_y_range, 0, sizeof(touch_y_range));
    if (touch_debug)
        fprintf(stderr, "Touch device: %s X=%d..%d Y=%d..%d\n", touch_device,
                touch_x_range.minimum, touch_x_range.maximum,
                touch_y_range.minimum, touch_y_range.maximum);
    input = (struct pollfd){ touch_fd, POLLIN, 0 };

    // 2. 开启预览线程。线程沿用原工程的摄像头接口连续取帧。
    //    主线程随后把帧画到左边，并在右侧画相机控件。
    mode = PHOTO;
    status = pthread_create(&preview, NULL, preview_thread, NULL);
    if (status) {
        fprintf(stderr, "Preview thread: %s\n", strerror(status));
        close(touch_fd);
        lcd_close();
        return EXIT_FAILURE;
    }
    draw_preview();
    draw_controls(now_ms());

    // 3. 主线程轮询触摸，把事件交给触摸函数，再刷新预览和控件。
    while (page_open) {
        int ready = poll(&input, 1, 20);
        long long now;
        int failed;

        if ((ready < 0 && errno != EINTR) ||
            (ready > 0 && (input.revents & (POLLERR | POLLHUP | POLLNVAL)))) {
            status = -1;
            break;
        }
        if (ready > 0 && (input.revents & POLLIN)) {
            struct input_event events[32];
            ssize_t bytes = read(touch_fd, events, sizeof(events));
            if (bytes <= 0 && !(bytes < 0 && (errno == EAGAIN || errno == EINTR))) {
                fprintf(stderr, "Touch read failed: %s\n",
                        bytes == 0 ? "end of device stream" : strerror(errno));
                status = -1;
                break;
            }
            /* 同一批按下、坐标和松手事件连续处理，再去解码预览。 */
            for (ssize_t i = 0; bytes > 0 && i < bytes / (ssize_t)sizeof(events[0]) &&
                 page_open; ++i)
                process_touch(&events[i]);
        }
        if (!page_open)
            break;

        collect_photo_result(0);
        draw_preview();
        now = now_ms();
        draw_controls(now);

        pthread_mutex_lock(&frame_lock);
        failed = preview_failed;
        pthread_mutex_unlock(&frame_lock);
        if (failed) {
            fprintf(stderr, "Camera capture failed\n");
            status = -1;
            break;
        }
    }

    // 4. 上滑退出。先保存当前录像，再释放摄像头并等照片写完。
    if (mode == VIDEO_RECORDING)
        stop_recording();

    pthread_mutex_lock(&frame_lock);
    preview_running = 0;
    pthread_mutex_unlock(&frame_lock);
    pthread_join(preview, NULL);
    collect_photo_result(1);
    lcd_clear();

    close(touch_fd);
    lcd_close();
    return status == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
