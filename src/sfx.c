#define _POSIX_C_SOURCE 200809L

#include "../inc/sfx.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define SFX_SAMPLE_RATE 22050
#define MIX_BLOCK_SAMPLES 220
#define MAX_VOICES 16
#define MAX_WAV_BYTES (4U * 1024U * 1024U)
#define SFX_STOP_COMMAND 255

typedef struct
{
    const char *filename;
    int16_t *samples;
    size_t sample_count;
} sound_t;

typedef struct
{
    const sound_t *sound;
    size_t position;
} voice_t;

static sound_t sounds[SFX_COUNT] = {
    [SFX_SHOOT] = { "shoot.wav", NULL, 0 },
    [SFX_ENEMY_SHOOT] = { "enemy_shoot.wav", NULL, 0 },
    [SFX_HIT] = { "hit.wav", NULL, 0 },
    [SFX_EXPLODE] = { "explode.wav", NULL, 0 },
    [SFX_EXPLODE_BIG] = { "explode_big.wav", NULL, 0 },
    [SFX_PLAYER_HIT] = { "player_hit.wav", NULL, 0 },
    [SFX_PICKUP] = { "pickup.wav", NULL, 0 },
    [SFX_SKILL] = { "skill.wav", NULL, 0 },
    [SFX_GAME_OVER] = { "game_over.wav", NULL, 0 },
    [SFX_CLICK] = { "click.wav", NULL, 0 },
    [SFX_SELECT] = { "select.wav", NULL, 0 },
    [SFX_MOVE] = { "move.wav", NULL, 0 },
    [SFX_BLOCKED] = { "blocked.wav", NULL, 0 },
    [SFX_UNDO] = { "undo.wav", NULL, 0 },
    [SFX_WIN] = { "win.wav", NULL, 0 },
};

static int event_fd = -1;
static pid_t mixer_pid = -1;
static int sound_errors_reported;

static uint16_t read_le16(const unsigned char *data)
{
    return (uint16_t)data[0] | (uint16_t)((uint16_t)data[1] << 8);
}

static uint32_t read_le32(const unsigned char *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

static int load_wav(sound_t *sound, const char *path)
{
    unsigned char header[12];
    unsigned char chunk[8];
    unsigned char format[16];
    FILE *file = fopen(path, "rb");
    if (file == NULL)
    {
        return -1;
    }

    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "RIFF", 4) != 0 ||
        memcmp(header + 8, "WAVE", 4) != 0)
    {
        fprintf(stderr, "音效文件格式错误：%s\n", path);
        fclose(file);
        return -1;
    }

    uint32_t remaining = read_le32(header + 4);
    if (remaining < 4)
    {
        fclose(file);
        return -1;
    }
    remaining -= 4;

    int valid_format = 0;
    long data_offset = -1;
    uint32_t data_size = 0;
    while (remaining >= sizeof(chunk))
    {
        if (fread(chunk, 1, sizeof(chunk), file) != sizeof(chunk))
        {
            break;
        }
        remaining -= sizeof(chunk);
        uint32_t chunk_size = read_le32(chunk + 4);
        if (chunk_size > remaining)
        {
            break;
        }

        if (memcmp(chunk, "fmt ", 4) == 0)
        {
            if (chunk_size < sizeof(format) ||
                fread(format, 1, sizeof(format), file) != sizeof(format))
            {
                break;
            }
            valid_format =
                read_le16(format) == 1 &&
                read_le16(format + 2) == 1 &&
                read_le32(format + 4) == SFX_SAMPLE_RATE &&
                read_le16(format + 14) == 16;
            if (fseek(file, (long)(chunk_size - sizeof(format)), SEEK_CUR) != 0)
            {
                break;
            }
        }
        else if (memcmp(chunk, "data", 4) == 0)
        {
            data_offset = ftell(file);
            data_size = chunk_size;
            if (fseek(file, (long)chunk_size, SEEK_CUR) != 0)
            {
                break;
            }
        }
        else if (fseek(file, (long)chunk_size, SEEK_CUR) != 0)
        {
            break;
        }

        remaining -= chunk_size;
        if ((chunk_size & 1U) != 0)
        {
            if (fseek(file, 1, SEEK_CUR) != 0 || remaining == 0)
            {
                break;
            }
            remaining--;
        }
    }

    if (!valid_format || data_offset < 0 || data_size < 2 ||
        data_size > MAX_WAV_BYTES || (data_size & 1U) != 0)
    {
        fprintf(stderr, "音效 WAV 必须是 22050Hz/16-bit/单声道 PCM：%s\n", path);
        fclose(file);
        return -1;
    }

    unsigned char *raw = malloc(data_size);
    if (raw == NULL)
    {
        perror("malloc sound effect");
        fclose(file);
        return -1;
    }
    if (fseek(file, data_offset, SEEK_SET) != 0 ||
        fread(raw, 1, data_size, file) != data_size)
    {
        fprintf(stderr, "读取音效 WAV 失败：%s\n", path);
        free(raw);
        fclose(file);
        return -1;
    }
    fclose(file);

    sound->samples = malloc(data_size);
    if (sound->samples == NULL)
    {
        perror("malloc sound samples");
        free(raw);
        return -1;
    }
    sound->sample_count = data_size / 2;
    for (size_t i = 0; i < sound->sample_count; i++)
    {
        sound->samples[i] = (int16_t)read_le16(raw + i * 2);
    }
    free(raw);
    return 0;
}

static void start_voice(voice_t voices[MAX_VOICES], const sound_t *sound)
{
    int slot = -1;
    for (int i = 0; i < MAX_VOICES; i++)
    {
        if (voices[i].sound == sound)
        {
            slot = i;
            break;
        }
        if (slot < 0 && voices[i].sound == NULL)
        {
            slot = i;
        }
    }
    if (slot < 0)
    {
        slot = 0;
    }
    voices[slot].sound = sound;
    voices[slot].position = 0;
}

static void mixer_process(int socket_fd, const sound_t *loaded_sounds)
{
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);

    int audio_pipe[2];
    if (pipe(audio_pipe) != 0)
    {
        perror("sfx pipe");
        _exit(1);
    }

    pid_t player_pid = fork();
    if (player_pid < 0)
    {
        perror("sfx fork aplay");
        close(audio_pipe[0]);
        close(audio_pipe[1]);
        _exit(1);
    }
    if (player_pid == 0)
    {
        close(audio_pipe[1]);
        close(socket_fd);
        if (dup2(audio_pipe[0], STDIN_FILENO) < 0)
        {
            perror("sfx dup2");
            _exit(127);
        }
        close(audio_pipe[0]);
        execlp("aplay", "aplay", "-q", "-t", "raw", "-f", "S16_LE",
               "-c", "1", "-r", "22050", "-", (char *)NULL);
        perror("sfx exec aplay");
        _exit(127);
    }

    close(audio_pipe[0]);
    signal(SIGPIPE, SIG_IGN);
    voice_t voices[MAX_VOICES] = {{ NULL, 0 }};
    int16_t output[MIX_BLOCK_SAMPLES];
    int32_t mixed[MIX_BLOCK_SAMPLES];
    int stopping = 0;

    while (!stopping)
    {
        unsigned char command;
        ssize_t received;
        while ((received = recv(socket_fd, &command, sizeof(command), MSG_DONTWAIT)) > 0)
        {
            if (command == SFX_STOP_COMMAND)
            {
                stopping = 1;
                break;
            }
            if (command < SFX_COUNT && loaded_sounds[command].samples != NULL)
            {
                start_voice(voices, &loaded_sounds[command]);
            }
        }
        if (stopping)
        {
            break;
        }

        memset(mixed, 0, sizeof(mixed));
        for (int v = 0; v < MAX_VOICES; v++)
        {
            voice_t *voice = &voices[v];
            if (voice->sound == NULL)
            {
                continue;
            }
            for (int i = 0; i < MIX_BLOCK_SAMPLES; i++)
            {
                if (voice->position >= voice->sound->sample_count)
                {
                    voice->sound = NULL;
                    break;
                }
                mixed[i] += (int32_t)voice->sound->samples[voice->position++] * 3 / 4;
            }
            if (voice->sound != NULL &&
                voice->position >= voice->sound->sample_count)
            {
                voice->sound = NULL;
            }
        }
        for (int i = 0; i < MIX_BLOCK_SAMPLES; i++)
        {
            if (mixed[i] > INT16_MAX)
            {
                mixed[i] = INT16_MAX;
            }
            else if (mixed[i] < INT16_MIN)
            {
                mixed[i] = INT16_MIN;
            }
            output[i] = (int16_t)mixed[i];
        }

        const unsigned char *bytes = (const unsigned char *)output;
        size_t bytes_left = sizeof(output);
        while (bytes_left > 0)
        {
            ssize_t written = write(audio_pipe[1], bytes, bytes_left);
            if (written < 0 && errno == EINTR)
            {
                continue;
            }
            if (written <= 0)
            {
                if (errno != EPIPE)
                {
                    perror("sfx write audio");
                }
                stopping = 1;
                break;
            }
            bytes += written;
            bytes_left -= (size_t)written;
        }
    }

    close(audio_pipe[1]);
    int status;
    while (waitpid(player_pid, &status, 0) < 0 && errno == EINTR)
    {
    }
    close(socket_fd);
    _exit(0);
}

int sfx_init(void)
{
    static const char *directories[] = {
        "/root/project/sfx",
        "assets/sfx",
        "/root/project/assets/sfx",
    };
    char path[512];
    const char *directory = NULL;

    if (event_fd >= 0)
    {
        return 0;
    }
    sound_errors_reported = 0;

    for (size_t i = 0; i < sizeof(directories) / sizeof(directories[0]); i++)
    {
        if (snprintf(path, sizeof(path), "%s/%s",
                     directories[i], sounds[SFX_SHOOT].filename) < (int)sizeof(path) &&
            access(path, R_OK) == 0)
        {
            directory = directories[i];
            break;
        }
    }
    if (directory == NULL)
    {
        fprintf(stderr, "找不到音效目录（请将 assets/sfx 部署到 /root/project/sfx）\n");
        return -1;
    }

    int loaded_count = 0;
    for (int i = 0; i < SFX_COUNT; i++)
    {
        if (snprintf(path, sizeof(path), "%s/%s",
                     directory, sounds[i].filename) >= (int)sizeof(path))
        {
            fprintf(stderr, "音效路径过长：%s\n", sounds[i].filename);
            continue;
        }
        if (load_wav(&sounds[i], path) == 0)
        {
            loaded_count++;
        }
        else
        {
            fprintf(stderr, "未加载音效：%s\n", path);
        }
    }
    if (loaded_count == 0)
    {
        fprintf(stderr, "没有可播放的 WAV 音效\n");
        return -1;
    }

    int sockets[2];
    if (socketpair(AF_UNIX, SOCK_DGRAM, 0, sockets) != 0)
    {
        perror("sfx socketpair");
        return -1;
    }

    mixer_pid = fork();
    if (mixer_pid < 0)
    {
        perror("sfx fork mixer");
        close(sockets[0]);
        close(sockets[1]);
        return -1;
    }
    if (mixer_pid == 0)
    {
        close(sockets[0]);
        mixer_process(sockets[1], sounds);
    }

    close(sockets[1]);
    int flags = fcntl(sockets[0], F_GETFL, 0);
    if (flags < 0 || fcntl(sockets[0], F_SETFL, flags | O_NONBLOCK) < 0)
    {
        perror("sfx set non-blocking");
        close(sockets[0]);
        kill(mixer_pid, SIGTERM);
        waitpid(mixer_pid, NULL, 0);
        mixer_pid = -1;
        return -1;
    }
    event_fd = sockets[0];
    return 0;
}

void sfx_play(sfx_id_t id)
{
    if (event_fd < 0 || id < 0 || id >= SFX_COUNT)
    {
        return;
    }

    unsigned char command = (unsigned char)id;
    if (send(event_fd, &command, sizeof(command), MSG_DONTWAIT | MSG_NOSIGNAL) < 0 &&
        errno != EAGAIN && errno != EWOULDBLOCK && !sound_errors_reported)
    {
        perror("sfx send event");
        sound_errors_reported = 1;
    }
}

void sfx_shutdown(void)
{
    if (event_fd >= 0)
    {
        unsigned char command = SFX_STOP_COMMAND;
        if (send(event_fd, &command, sizeof(command), MSG_DONTWAIT | MSG_NOSIGNAL) < 0 &&
            errno != EAGAIN && errno != EWOULDBLOCK)
        {
            perror("sfx send stop");
        }
        close(event_fd);
        event_fd = -1;
    }

    if (mixer_pid > 0)
    {
        int status;
        int finished = 0;
        for (int i = 0; i < 50; i++)
        {
            pid_t result = waitpid(mixer_pid, &status, WNOHANG);
            if (result == mixer_pid || (result < 0 && errno == ECHILD))
            {
                finished = 1;
                break;
            }
            if (result < 0 && errno != EINTR)
            {
                perror("sfx waitpid");
                finished = 1;
                break;
            }
            struct timespec delay = { 0, 10000000L };
            nanosleep(&delay, NULL);
        }
        if (!finished)
        {
            if (kill(mixer_pid, SIGTERM) != 0 && errno != ESRCH)
            {
                perror("sfx terminate mixer");
            }
            while (waitpid(mixer_pid, &status, 0) < 0 && errno == EINTR)
            {
            }
        }
        mixer_pid = -1;
    }

    for (int i = 0; i < SFX_COUNT; i++)
    {
        free(sounds[i].samples);
        sounds[i].samples = NULL;
        sounds[i].sample_count = 0;
    }
}
