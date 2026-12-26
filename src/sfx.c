/* 游戏音效：复用音乐模块的 mplayer -slave/FIFO 方案播放 assets/sfx 目录下的 wav。
 *
 * 和 music.c 的区别只在“文件生命周期”：
 *   - music.c 每换一首歌都 MPlayer_Launch 一次（一首歌要放几分钟，启动开销无所谓）；
 *   - 音效要几十一百毫秒就切一个，所以常驻 1 个带 -idle 的 mplayer，
 *     换音效用 slave 指令 loadfile，不再反复 fork 播放器。
 * 其余沿用 music.c 的做法：独立的 MPlayerCtl（自己的 FIFO/日志/pid 文件）、
 * volume 指令调音量、MPlayer_Alive 存活检测、失败重启用 MPlayer_Launch。 */

#define _POSIX_C_SOURCE 200809L

#include "../inc/sfx.h"
#include "../inc/mplayer_ctl.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define SFX_FIFO "/fifo_sfx"
#define SFX_LOG  "/tmp/sfx_mplayer.log"
#define SFX_PID  "/tmp/sfx.pid"

#define SFX_DEBOUNCE_MS 40   /* 同一音效最小触发间隔（毫秒），避免一帧内重复叠响 */
#define SFX_PROTECT_MS  350  /* 高优先级音效至少保护这么久不被低优先级打断 */
#define SFX_FALLBACK_MS 200  /* 读不到 WAV 时长时的兜底值（毫秒） */

typedef struct
{
    const char *filename;
    int priority;   /* 数值越大越重要：低优先级音效不打断正在响的高优先级音效 */
} sound_t;

static const sound_t SOUNDS[SFX_COUNT] = {
    [SFX_SHOOT]       = { "shoot.wav",       1 },
    [SFX_ENEMY_SHOOT] = { "enemy_shoot.wav", 1 },
    [SFX_HIT]         = { "hit.wav",         2 },
    [SFX_EXPLODE]     = { "explode.wav",     2 },
    [SFX_EXPLODE_BIG] = { "explode_big.wav", 3 },
    [SFX_PLAYER_HIT]  = { "player_hit.wav",  3 },
    [SFX_PICKUP]      = { "pickup.wav",      3 },
    [SFX_SKILL]       = { "skill.wav",       3 },
    [SFX_GAME_OVER]   = { "game_over.wav",   4 },
    [SFX_CLICK]       = { "click.wav",       2 },
    [SFX_SELECT]      = { "select.wav",      2 },
    [SFX_MOVE]        = { "move.wav",        1 },
    [SFX_BLOCKED]     = { "blocked.wav",     2 },
    [SFX_UNDO]        = { "undo.wav",        2 },
    [SFX_WIN]         = { "win.wav",         4 },
};

static MPlayerCtl sfx_ctl;
static int sfx_ready;      /* MPlayer_Init 已成功 */
static int sfx_launched;   /* 启动过 mplayer（进程可能已退出，用 alive 判断） */
static char sfx_path[SFX_COUNT][320];
static int sfx_priority[SFX_COUNT];
static int sfx_duration_ms[SFX_COUNT];
static long long sfx_last_ms[SFX_COUNT];
static long long sfx_busy_until_ms;
static int sfx_busy_priority;

static long long sfx_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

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

/* 只读 WAV 头，按 data 块大小算时长（毫秒），不把 PCM 读进内存 */
static int wav_duration_ms(const char *path)
{
    unsigned char header[12];
    unsigned char chunk[8];
    unsigned char format[16];
    int channels = 1;
    int rate = 22050;
    int bits = 16;
    long data_size = -1;
    FILE *file = fopen(path, "rb");

    if (file == NULL)
    {
        return 0;
    }
    if (fread(header, 1, sizeof(header), file) != sizeof(header) ||
        memcmp(header, "RIFF", 4) != 0 ||
        memcmp(header + 8, "WAVE", 4) != 0)
    {
        fclose(file);
        return 0;
    }

    uint32_t remaining = read_le32(header + 4);
    if (remaining < 4)
    {
        fclose(file);
        return 0;
    }
    remaining -= 4;

    while (remaining >= sizeof(chunk) &&
           fread(chunk, 1, sizeof(chunk), file) == sizeof(chunk))
    {
        uint32_t chunk_size = read_le32(chunk + 4);
        remaining -= sizeof(chunk);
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
            channels = (int)read_le16(format + 2);
            rate = (int)read_le32(format + 4);
            bits = (int)read_le16(format + 14);
            long rest = (long)chunk_size - (long)sizeof(format);
            if (rest > 0 && fseek(file, rest, SEEK_CUR) != 0)
            {
                break;
            }
        }
        else if (memcmp(chunk, "data", 4) == 0)
        {
            data_size = (long)chunk_size;
            break;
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
    fclose(file);

    if (data_size <= 0 || channels <= 0 || rate <= 0 || bits <= 0)
    {
        return 0;
    }
    return (int)((long long)data_size * 1000 /
                 ((long long)rate * channels * (bits / 8)));
}

/* 丢掉 FIFO 里残留的旧指令（上次播放器被杀时没读完的 loadfile） */
static void sfx_drain_fifo(void)
{
    char buf[128];

    if (sfx_ctl.fifo_fd < 0)
    {
        return;
    }
    while (read(sfx_ctl.fifo_fd, buf, sizeof(buf)) > 0)
    {
    }
}

/* 启动（或重启）播放器，和 Music_StartTrack 一样走 MPlayer_Launch；
 * id < 0 时不带文件（-idle 常驻预热），带文件时首声直接播该音效。 */
static int sfx_launch(int id)
{
    char args[400];

    if (id >= 0 && id < SFX_COUNT && sfx_path[id][0] != '\0')
    {
        snprintf(args, sizeof(args),
                 "-idle -noconsolecontrols -nolirc \"%s\"", sfx_path[id]);
    }
    else
    {
        snprintf(args, sizeof(args), "-idle -noconsolecontrols -nolirc");
    }

    sfx_drain_fifo();
    if (MPlayer_Launch(&sfx_ctl, args) != 0)
    {
        sfx_ctl.pid = 0;
        return -1;
    }
    /* 同 Music_ApplyVolume：拉满音量，避免被之前的音量设置压得听不见 */
    MPlayer_Send(&sfx_ctl, "volume 100 1\n");
    return 0;
}

int sfx_init(void)
{
    static const char *directories[] = {
        "/root/project/sfx",
        "assets/sfx",
        "/root/project/assets/sfx",
    };
    char probe[512];
    const char *directory = NULL;

    if (sfx_ready)
    {
        return 0;
    }

    for (size_t i = 0; i < sizeof(directories) / sizeof(directories[0]); i++)
    {
        if (snprintf(probe, sizeof(probe), "%s/%s",
                     directories[i], SOUNDS[SFX_SHOOT].filename) < (int)sizeof(probe) &&
            access(probe, R_OK) == 0)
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

    for (int i = 0; i < SFX_COUNT; i++)
    {
        if (snprintf(sfx_path[i], sizeof(sfx_path[i]), "%s/%s",
                     directory, SOUNDS[i].filename) >= (int)sizeof(sfx_path[i]))
        {
            sfx_path[i][0] = '\0';
            sfx_duration_ms[i] = SFX_FALLBACK_MS;
            sfx_priority[i] = SOUNDS[i].priority;
            sfx_last_ms[i] = 0;
            continue;
        }
        sfx_priority[i] = SOUNDS[i].priority;
        sfx_duration_ms[i] = wav_duration_ms(sfx_path[i]);
        if (sfx_duration_ms[i] <= 0)
        {
            sfx_duration_ms[i] = SFX_FALLBACK_MS;
        }
        sfx_last_ms[i] = 0;
    }

    if (MPlayer_Init(&sfx_ctl, SFX_FIFO, SFX_LOG, SFX_PID) != 0)
    {
        fprintf(stderr, "音效：初始化 mplayer 控制管道失败\n");
        return -1;
    }

    /* FIFO 设非阻塞：drain 不会卡住；指令只有几十字节，写入也不会阻塞 */
    int flags = fcntl(sfx_ctl.fifo_fd, F_GETFL, 0);
    if (flags >= 0)
    {
        fcntl(sfx_ctl.fifo_fd, F_SETFL, flags | O_NONBLOCK);
    }

    sfx_busy_until_ms = 0;
    sfx_busy_priority = 0;
    sfx_launched = 0;

    /* 预热：让 mplayer 常驻等 loadfile，第一次出音不用再等进程启动。
     * 如果这版 mplayer 不支持空转，进程会自己退出，
     * 第一次 sfx_play 检测到不在运行会带文件重新启动，不影响使用。 */
    if (sfx_launch(-1) == 0)
    {
        sfx_launched = 1;
    }
    sfx_ready = 1;
    return 0;
}

void sfx_play(sfx_id_t id)
{
    long long now;
    char cmd[400];

    if (!sfx_ready || id < 0 || id >= SFX_COUNT || sfx_path[id][0] == '\0')
    {
        return;
    }

    now = sfx_now_ms();
    if (now - sfx_last_ms[id] < SFX_DEBOUNCE_MS)
    {
        return;                                  /* 同一音效去抖 */
    }
    if (now < sfx_busy_until_ms && sfx_priority[id] < sfx_busy_priority)
    {
        return;                                  /* 保护正在响的重要音效 */
    }
    sfx_last_ms[id] = now;

    if (!sfx_launched || !MPlayer_Alive(&sfx_ctl))
    {
        /* 播放器没起来/已退出：和 Music_StartTrack 一样直接带文件启动 */
        if (sfx_launch((int)id) != 0)
        {
            fprintf(stderr, "音效：启动 mplayer 失败（详见 %s）\n", SFX_LOG);
            return;
        }
    }
    else
    {
        /* 常用路径：不重启进程，只发 loadfile 切换音效 */
        snprintf(cmd, sizeof(cmd), "loadfile \"%s\"\n", sfx_path[id]);
        if (MPlayer_Send(&sfx_ctl, cmd) != 0 && sfx_launch((int)id) != 0)
        {
            fprintf(stderr, "音效：切换音效失败（详见 %s）\n", SFX_LOG);
            return;
        }
    }

    sfx_busy_priority = sfx_priority[id];
    sfx_busy_until_ms = now + (sfx_duration_ms[id] < SFX_PROTECT_MS
                               ? sfx_duration_ms[id] : SFX_PROTECT_MS);
}

void sfx_shutdown(void)
{
    if (!sfx_ready)
    {
        return;
    }
    MPlayer_Close(&sfx_ctl);
    sfx_ready = 0;
    sfx_launched = 0;
    sfx_busy_until_ms = 0;
    sfx_busy_priority = 0;
    memset(sfx_last_ms, 0, sizeof(sfx_last_ms));
}
