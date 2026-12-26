// 飞机大战游戏（基于图形库 graph.c）
//============================================================
// 在 main.c 中进入游戏，只需包含头文件并调用 plane_war_run()：
//
//     #include "plane_war.h"
//
//     // 例如在触摸主界面的某个区域后：
//     plane_war_run();
//
// 说明：
//   1. plane_war_run() 会自动打开并映射 /dev/fb0，同时打开触摸屏
//      /dev/input/event0，退出时自动清理资源，无需外部再初始化。
//   2. 返回值：正常退出返回 0，帧缓冲初始化失败返回 -1。
//   3. 开始界面和结束界面左上角有 BACK 按钮，点击即可返回主菜单
//      （让 plane_war_run() 返回）。
//   4. 游戏操作：触摸并拖动屏幕控制飞机，飞机自动开火。

#define _POSIX_C_SOURCE 200809L

#include "../inc/graph.h"
#include "../inc/plane_war.h"
#include "../inc/sfx.h"
#include "../inc/process_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/input.h>

#define MAX_BULLETS 128
#define MAX_ENEMY_BULLETS 128
#define MAX_ENEMIES 32
#define MAX_EXPLOSIONS 32
#define MAX_PICKUPS 16
#define MAX_STARS 90

#define PI_F 3.14159265f

enum
{
    STATE_START = 0,
    STATE_HELP,
    STATE_PLAYING,
    STATE_PAUSED,
    STATE_GAME_OVER
};

typedef struct
{
    float x, y, vx, vy;
    int active;
} bullet_t;

typedef struct
{
    float x, y, vx, vy;
    float w, h;
    int type;
    int hp, max_hp;
    int score;
    float shoot_timer;
    int active;
} enemy_t;

typedef struct
{
    float x, y;
    float tx, ty;
    float w, h;
    float fire_timer;
    float invincible;
    float power_timer;
} player_t;

typedef struct
{
    float x, y, vy;
    int type; /* 0 = power, 1 = life */
    int active;
} pickup_t;

typedef struct
{
    float x, y;
    float life, dur;
    float max_r;
    int active;
} explosion_t;

typedef struct
{
    float x, y, speed;
    int size;
    uint32_t color;
} star_t;

typedef struct
{
    int width, height;
    int state;
    int score, best, lives;
    float play_time;
    float anim_time;
    float spawn_timer;
    float game_over_time;
    int ignore_touch;
    int level;
    float level_up_timer;
    float skill_cd[3];

    player_t player;
    bullet_t bullets[MAX_BULLETS];
    bullet_t enemy_bullets[MAX_ENEMY_BULLETS];
    enemy_t enemies[MAX_ENEMIES];
    pickup_t pickups[MAX_PICKUPS];
    explosion_t explosions[MAX_EXPLOSIONS];
    star_t stars[MAX_STARS];
} game_t;

static game_t g;
static volatile sig_atomic_t g_running = 1;

/* ---------------- 触摸屏输入 ---------------- */

typedef struct
{
    int fd;
    int down;
    int tapped;   /* 本帧内是否发生过一次按下事件（快速点击也可识别） */
    int released;
    int x, y;
    int press_x, press_y;
    int have_x, have_y;
    int min_x, max_x, min_y, max_y;
} touch_t;

static int try_abs_range(int fd, int code, int *min, int *max)
{
    struct input_absinfo info;
    if (ioctl(fd, EVIOCGABS(code), &info) == 0 && info.maximum > info.minimum)
    {
        *min = info.minimum;
        *max = info.maximum;
        return 1;
    }
    return 0;
}

static int map_axis(int v, int min, int max, int screen_max)
{
    if (max <= min || screen_max <= 0)
    {
        return v;
    }
    if (v < min)
    {
        v = min;
    }
    if (v > max)
    {
        v = max;
    }
    return (int)((long long)(v - min) * screen_max / (max - min));
}

static int touch_open(touch_t *t)
{
    memset(t, 0, sizeof(*t));
    t->fd = -1;
    t->x = g.width / 2;
    t->y = g.height - 90;

    t->fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (t->fd < 0)
    {
        perror("open /dev/input/event0");
        return -1;
    }

    if (!try_abs_range(t->fd, ABS_X, &t->min_x, &t->max_x) &&
        !try_abs_range(t->fd, ABS_MT_POSITION_X, &t->min_x, &t->max_x))
    {
        /* GEC6818 常见触摸屏原始范围为 0~1023 x 0~599 */
        t->min_x = 0;
        t->max_x = 1023;
    }
    if (!try_abs_range(t->fd, ABS_Y, &t->min_y, &t->max_y) &&
        !try_abs_range(t->fd, ABS_MT_POSITION_Y, &t->min_y, &t->max_y))
    {
        t->min_y = 0;
        t->max_y = 599;
    }
    return 0;
}

static void touch_poll(touch_t *t)
{
    struct input_event ev;
    if (t->fd < 0)
    {
        return;
    }
    while (read(t->fd, &ev, sizeof(ev)) == (ssize_t)sizeof(ev))
    {
        if (ev.type == EV_ABS)
        {
            if (ev.code == ABS_X || ev.code == ABS_MT_POSITION_X)
            {
                t->x = map_axis(ev.value, t->min_x, t->max_x, g.width - 1);
                t->have_x = 1;
            }
            else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y)
            {
                t->y = map_axis(ev.value, t->min_y, t->max_y, g.height - 1);
                t->have_y = 1;
            }
            else if (ev.code == ABS_MT_TRACKING_ID)
            {
                int was_down = t->down;
                t->down = (ev.value >= 0) ? 1 : 0;
                if (!was_down && t->down)
                {
                    t->tapped = 1;
                    t->press_x = t->x;
                    t->press_y = t->y;
                }
                else if (was_down && !t->down)
                {
                    t->released = 1;
                }
            }
        }
        else if (ev.type == EV_KEY && (ev.code == BTN_TOUCH || ev.code == BTN_LEFT))
        {
            int was_down = t->down;
            t->down = (ev.value != 0) ? 1 : 0;
            if (!was_down && t->down)
            {
                t->tapped = 1;
                t->press_x = t->x;
                t->press_y = t->y;
            }
            else if (was_down && !t->down)
            {
                t->released = 1;
            }
        }
    }
}

/* ---------------- 5x7 点阵字体 ---------------- */

typedef struct
{
    char ch;
    unsigned char rows[7];
} glyph_t;

static const glyph_t FONT[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'A', {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'B', {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}},
    {'C', {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E}},
    {'D', {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}},
    {'E', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}},
    {'F', {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}},
    {'G', {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0E}},
    {'H', {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}},
    {'I', {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'J', {0x07, 0x02, 0x02, 0x02, 0x02, 0x12, 0x0C}},
    {'K', {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}},
    {'L', {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}},
    {'M', {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}},
    {'N', {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}},
    {'O', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'P', {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}},
    {'Q', {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}},
    {'R', {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}},
    {'S', {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}},
    {'T', {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
    {'U', {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
    {'V', {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}},
    {'W', {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11}},
    {'X', {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}},
    {'Y', {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}},
    {'Z', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}},
    {'0', {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}},
    {'1', {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E}},
    {'2', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}},
    {'3', {0x1F, 0x02, 0x04, 0x02, 0x01, 0x11, 0x0E}},
    {'4', {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}},
    {'5', {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E}},
    {'6', {0x0E, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x0E}},
    {'7', {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}},
    {'8', {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}},
    {'9', {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E}},
    {':', {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00}},
    {'-', {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00}},
    {'!', {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}},
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04}},
    {'+', {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00}},
    {'|', {0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}},
};

static const glyph_t *find_glyph(char c)
{
    if (c >= 'a' && c <= 'z')
    {
        c = (char)(c - 'a' + 'A');
    }
    for (size_t i = 0; i < sizeof(FONT) / sizeof(FONT[0]); i++)
    {
        if (FONT[i].ch == c)
        {
            return &FONT[i];
        }
    }
    return NULL;
}

static int text_width(const char *s, int scale)
{
    int n = (int)strlen(s);
    if (n <= 0)
    {
        return 0;
    }
    return (n * 6 - 1) * scale;
}

static void draw_text(int x, int y, const char *s, int scale, uint32_t color)
{
    if (scale < 1)
    {
        scale = 1;
    }
    int cx = x;
    for (; *s; s++)
    {
        const glyph_t *gl = find_glyph(*s);
        if (gl)
        {
            for (int r = 0; r < 7; r++)
            {
                unsigned char bits = gl->rows[r];
                for (int c = 0; c < 5; c++)
                {
                    if (bits & (1u << (4 - c)))
                    {
                        graph_rect(cx + c * scale, y + r * scale, scale, scale, color);
                    }
                }
            }
        }
        cx += 6 * scale;
    }
}

static void draw_text_centered(int y, const char *s, int scale, uint32_t color)
{
    int w = text_width(s, scale);
    draw_text((g.width - w) / 2, y, s, scale, color);
}

/* ---------------- 随机与工具 ---------------- */

static float frand(void)
{
    return (float)rand() / (float)RAND_MAX;
}

static float frand_range(float a, float b)
{
    return a + (b - a) * frand();
}

static int iround(float v)
{
    return (int)(v + (v >= 0.0f ? 0.5f : -0.5f));
}

static void draw_heart(int cx, int cy, int s, uint32_t color)
{
    graph_circle(cx - s, cy - s / 2, s, color);
    graph_circle(cx + s, cy - s / 2, s, color);
    graph_triangle(cx - 2 * s, cy, cx + 2 * s, cy, cx, cy + 2 * s + 1, color);
}

/* ---------------- 游戏状态与实体 ---------------- */

static void init_stars(void)
{
    uint32_t palette[4] = {
        GRAPH_RGB(255, 255, 255),
        GRAPH_RGB(180, 200, 230),
        GRAPH_RGB(120, 150, 200),
        GRAPH_RGB(80, 110, 160),
    };
    for (int i = 0; i < MAX_STARS; i++)
    {
        g.stars[i].x = frand_range(0, (float)g.width);
        g.stars[i].y = frand_range(0, (float)g.height);
        g.stars[i].speed = frand_range(18.0f, 115.0f);
        g.stars[i].size = (frand() < 0.25f) ? 2 : 1;
        g.stars[i].color = palette[rand() % 4];
    }
}

static void update_stars(float dt)
{
    for (int i = 0; i < MAX_STARS; i++)
    {
        g.stars[i].y += g.stars[i].speed * dt;
        if (g.stars[i].y >= (float)g.height)
        {
            g.stars[i].y = 0.0f;
            g.stars[i].x = frand_range(0, (float)g.width);
            g.stars[i].speed = frand_range(18.0f, 115.0f);
        }
    }
}

static void draw_stars(void)
{
    for (int i = 0; i < MAX_STARS; i++)
    {
        graph_rect(iround(g.stars[i].x), iround(g.stars[i].y),
                   g.stars[i].size, g.stars[i].size, g.stars[i].color);
    }
}

static void spawn_explosion(float x, float y, float max_r, float dur)
{
    for (int i = 0; i < MAX_EXPLOSIONS; i++)
    {
        if (!g.explosions[i].active)
        {
            g.explosions[i].x = x;
            g.explosions[i].y = y;
            g.explosions[i].life = 0.0f;
            g.explosions[i].dur = dur;
            g.explosions[i].max_r = max_r;
            g.explosions[i].active = 1;
            return;
        }
    }
}

static void update_explosions(float dt)
{
    for (int i = 0; i < MAX_EXPLOSIONS; i++)
    {
        if (!g.explosions[i].active)
        {
            continue;
        }
        g.explosions[i].life += dt;
        if (g.explosions[i].life >= g.explosions[i].dur)
        {
            g.explosions[i].active = 0;
        }
    }
}

static void draw_explosions(void)
{
    for (int i = 0; i < MAX_EXPLOSIONS; i++)
    {
        explosion_t *e = &g.explosions[i];
        if (!e->active)
        {
            continue;
        }
        float t = e->life / e->dur;
        if (t < 0.0f)
        {
            t = 0.0f;
        }
        if (t > 1.0f)
        {
            t = 1.0f;
        }
        int r = iround(e->max_r * (0.25f + 0.75f * t));
        uint32_t color;
        if (t < 0.30f)
        {
            color = GRAPH_RGB(255, 255, 230);
        }
        else if (t < 0.55f)
        {
            color = GRAPH_RGB(255, 230, 70);
        }
        else if (t < 0.78f)
        {
            color = GRAPH_RGB(255, 140, 30);
        }
        else
        {
            color = GRAPH_RGB(230, 50, 40);
        }
        graph_circle_outline(iround(e->x), iround(e->y), r, 2, color);
        if (t < 0.55f)
        {
            int cr = iround(e->max_r * 0.45f * (1.0f - t * 1.6f));
            if (cr > 0)
            {
                graph_circle(iround(e->x), iround(e->y), cr, GRAPH_RGB(255, 200, 60));
            }
        }
    }
}

static void spawn_pickup(float x, float y, int type)
{
    if (type == 1 && g.lives >= 5)
    {
        return;
    }
    for (int i = 0; i < MAX_PICKUPS; i++)
    {
        if (!g.pickups[i].active)
        {
            g.pickups[i].x = x;
            g.pickups[i].y = y;
            g.pickups[i].vy = 75.0f;
            g.pickups[i].type = type;
            g.pickups[i].active = 1;
            return;
        }
    }
}

static void update_pickups(float dt)
{
    for (int i = 0; i < MAX_PICKUPS; i++)
    {
        pickup_t *p = &g.pickups[i];
        if (!p->active)
        {
            continue;
        }
        p->y += p->vy * dt;
        if (p->y > (float)g.height + 20.0f)
        {
            p->active = 0;
            continue;
        }
        if (fabsf(p->x - g.player.x) < 24.0f &&
            fabsf(p->y - g.player.y) < 24.0f)
        {
            p->active = 0;
            sfx_play(SFX_PICKUP);
            g.score += 50;
            if (p->type == 0)
            {
                g.player.power_timer = 8.0f;
                spawn_explosion(p->x, p->y, 18.0f, 0.25f);
            }
            else
            {
                if (g.lives < 5)
                {
                    g.lives++;
                }
                spawn_explosion(p->x, p->y, 18.0f, 0.25f);
            }
        }
    }
}

static void draw_pickups(void)
{
    for (int i = 0; i < MAX_PICKUPS; i++)
    {
        pickup_t *p = &g.pickups[i];
        if (!p->active)
        {
            continue;
        }
        int x = iround(p->x);
        int y = iround(p->y);
        if (p->type == 0)
        {
            int pulse = ((int)(g.anim_time * 6.0f)) & 1;
            graph_circle_outline(x, y, 12 + pulse, 2, GRAPH_RGB(255, 225, 60));
            graph_circle(x, y, 8, GRAPH_RGB(35, 175, 215));
            graph_rect(x - 5, y - 1, 11, 3, GRAPH_RGB(255, 255, 255));
            graph_rect(x - 1, y - 5, 3, 11, GRAPH_RGB(255, 255, 255));
        }
        else
        {
            draw_heart(x, y, 5, GRAPH_RGB(255, 60, 95));
        }
    }
}

#define GAME_MAX_LEVEL 10
#define LEVEL_DURATION 15.0f

static int game_level(void)
{
    int lv = 1 + (int)(g.play_time / LEVEL_DURATION);
    if (lv > GAME_MAX_LEVEL)
    {
        lv = GAME_MAX_LEVEL;
    }
    return lv;
}

static float game_difficulty(void)
{
    float d = g.play_time / (LEVEL_DURATION * (float)(GAME_MAX_LEVEL - 1));
    if (d < 0.0f)
    {
        d = 0.0f;
    }
    if (d > 1.0f)
    {
        d = 1.0f;
    }
    return d;
}

static void start_game(void)
{
    sfx_play(SFX_CLICK);
    memset(g.bullets, 0, sizeof(g.bullets));
    memset(g.enemy_bullets, 0, sizeof(g.enemy_bullets));
    memset(g.enemies, 0, sizeof(g.enemies));
    memset(g.pickups, 0, sizeof(g.pickups));
    memset(g.explosions, 0, sizeof(g.explosions));

    g.state = STATE_PLAYING;
    g.score = 0;
    g.lives = 3;
    g.play_time = 0.0f;
    g.spawn_timer = 0.7f;
    g.game_over_time = 0.0f;
    g.ignore_touch = 1;
    g.level = 1;
    g.level_up_timer = 0.0f;
    g.skill_cd[0] = 0.0f;
    g.skill_cd[1] = 0.0f;
    g.skill_cd[2] = 0.0f;

    g.player.x = g.width * 0.5f;
    g.player.y = g.height - 86.0f;
    g.player.tx = g.player.x;
    g.player.ty = g.player.y;
    g.player.w = 20.0f;
    g.player.h = 24.0f;
    g.player.fire_timer = 0.2f;
    g.player.invincible = 1.2f;
    g.player.power_timer = 0.0f;
}

static void finish_game(void)
{
    if (g.score > g.best)
    {
        g.best = g.score;
    }
    g.state = STATE_GAME_OVER;
    sfx_play(SFX_GAME_OVER);
    g.game_over_time = 0.0f;
    memset(g.bullets, 0, sizeof(g.bullets));
    memset(g.enemy_bullets, 0, sizeof(g.enemy_bullets));
    memset(g.enemies, 0, sizeof(g.enemies));
    memset(g.pickups, 0, sizeof(g.pickups));
}

static void player_fire(void)
{
    int mx = iround(g.player.x);
    int my = iround(g.player.y) - 20;
    int count = (g.player.power_timer > 0.0f) ? 3 : 1;

    for (int k = 0; k < count; k++)
    {
        for (int i = 0; i < MAX_BULLETS; i++)
        {
            if (!g.bullets[i].active)
            {
                bullet_t *b = &g.bullets[i];
                b->x = (float)mx;
                b->y = (float)my;
                if (count == 3)
                {
                    float speed = 580.0f;
                    float angle; /* 向上发射，左右两发偏转 */
                    if (k == 0)
                    {
                        angle = -0.16f;
                    }
                    else if (k == 1)
                    {
                        angle = 0.0f;
                    }
                    else
                    {
                        angle = 0.16f;
                    }
                    b->vx = sinf(angle) * speed;
                    b->vy = -cosf(angle) * speed;
                }
                else
                {
                    b->vx = 0.0f;
                    b->vy = -620.0f;
                }
                b->active = 1;
                break;
            }
        }
    }
    sfx_play(SFX_SHOOT);
}

static void update_player(float dt, const touch_t *touch)
{
    player_t *p = &g.player;

    if (touch && touch->down && !g.ignore_touch)
    {
        float tx = (float)touch->x;
        float ty = (float)touch->y - 34.0f;
        if (tx < 24.0f)
        {
            tx = 24.0f;
        }
        if (tx > (float)g.width - 24.0f)
        {
            tx = (float)g.width - 24.0f;
        }
        if (ty < 34.0f)
        {
            ty = 34.0f;
        }
        if (ty > (float)g.height - 84.0f)
        {
            ty = (float)g.height - 84.0f;
        }
        p->tx = tx;
        p->ty = ty;
    }

    float dx = p->tx - p->x;
    float dy = p->ty - p->y;
    float dist = sqrtf(dx * dx + dy * dy);
    float step = 900.0f * dt;
    if (dist > 0.001f && dist > step)
    {
        p->x += dx / dist * step;
        p->y += dy / dist * step;
    }
    else
    {
        p->x = p->tx;
        p->y = p->ty;
    }

    if (p->invincible > 0.0f)
    {
        p->invincible -= dt;
    }
    if (p->power_timer > 0.0f)
    {
        p->power_timer -= dt;
    }

    p->fire_timer -= dt;
    if (p->fire_timer <= 0.0f)
    {
        player_fire();
        p->fire_timer = (p->power_timer > 0.0f) ? 0.09f : 0.16f;
    }
}

static void update_bullets(float dt)
{
    for (int i = 0; i < MAX_BULLETS; i++)
    {
        bullet_t *b = &g.bullets[i];
        if (!b->active)
        {
            continue;
        }
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        if (b->y < -14.0f || b->y > (float)g.height + 14.0f ||
            b->x < -14.0f || b->x > (float)g.width + 14.0f)
        {
            b->active = 0;
        }
    }
}

static void spawn_enemy(void)
{
    int slot = -1;
    for (int i = 0; i < MAX_ENEMIES; i++)
    {
        if (!g.enemies[i].active)
        {
            slot = i;
            break;
        }
    }
    if (slot < 0)
    {
        return;
    }

    float diff = game_difficulty();
    int lv = game_level();

    enemy_t *e = &g.enemies[slot];
    memset(e, 0, sizeof(*e));
    e->type = (frand() < 0.08f + 0.42f * diff) ? 1 : 0;
    e->active = 1;
    if (e->type == 0)
    {
        e->w = 28.0f;
        e->h = 24.0f;
        e->hp = 1;
        e->score = 100;
        e->vy = frand_range(100.0f, 140.0f) + 90.0f * diff;
        float amp = 30.0f + 40.0f * diff;
        e->vx = frand_range(-amp, amp);
        e->shoot_timer = 999.0f;
    }
    else
    {
        e->w = 44.0f;
        e->h = 36.0f;
        e->hp = 3 + (lv >= 5 ? 1 : 0) + (lv >= 9 ? 1 : 0);
        e->score = 300 + (e->hp - 3) * 100;
        e->vy = frand_range(62.0f, 86.0f) + 55.0f * diff;
        float amp = 25.0f + 35.0f * diff;
        e->vx = frand_range(-amp, amp);
        e->shoot_timer = frand_range(1.0f, 2.2f) * (1.0f - 0.35f * diff);
        if (e->shoot_timer < 0.4f)
        {
            e->shoot_timer = 0.4f;
        }
    }
    e->max_hp = e->hp;
    e->x = frand_range(e->w * 0.6f, (float)g.width - e->w * 0.6f);
    e->y = -e->h * 0.5f;
}

static void enemy_fire(enemy_t *e)
{
    int lv = game_level();
    float diff = game_difficulty();
    int shots = 1;
    if (lv >= 4)
    {
        shots++;
    }
    if (lv >= 7)
    {
        shots++;
    }

    float dx = g.player.x - e->x + frand_range(-40.0f, 40.0f);
    float dy = g.player.y - e->y;
    float base = atan2f(dy, dx);
    float spread = 0.17f;
    float speed = 175.0f + 85.0f * diff;

    for (int k = 0; k < shots; k++)
    {
        for (int i = 0; i < MAX_ENEMY_BULLETS; i++)
        {
            if (g.enemy_bullets[i].active)
            {
                continue;
            }
            float angle = base + (k - (shots - 1) * 0.5f) * spread;
            float vx = cosf(angle) * speed;
            float vy = sinf(angle) * speed;
            if (vy < 70.0f)
            {
                vy = 70.0f;
            }
            bullet_t *b = &g.enemy_bullets[i];
            b->x = e->x;
            b->y = e->y + e->h * 0.35f;
            b->vx = vx;
            b->vy = vy;
            b->active = 1;
            break;
        }
    }
    sfx_play(SFX_ENEMY_SHOOT);
}

static void update_enemies(float dt)
{
    float diff = game_difficulty();

    for (int i = 0; i < MAX_ENEMIES; i++)
    {
        enemy_t *e = &g.enemies[i];
        if (!e->active)
        {
            continue;
        }
        e->x += e->vx * dt;
        e->y += e->vy * dt;

        float left = e->w * 0.55f;
        float right = (float)g.width - e->w * 0.55f;
        if (e->x < left)
        {
            e->x = left;
            e->vx = fabsf(e->vx);
        }
        else if (e->x > right)
        {
            e->x = right;
            e->vx = -fabsf(e->vx);
        }

        if (e->type == 1 && e->y > 8.0f && e->y < (float)g.height * 0.72f)
        {
            e->shoot_timer -= dt;
            if (e->shoot_timer <= 0.0f)
            {
                enemy_fire(e);
                e->shoot_timer = frand_range(1.25f, 2.4f) * (1.0f - 0.40f * diff);
                if (e->shoot_timer < 0.45f)
                {
                    e->shoot_timer = 0.45f;
                }
            }
        }

        if (e->y > (float)g.height + e->h)
        {
            e->active = 0;
        }
    }
}

static void update_enemy_bullets(float dt)
{
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++)
    {
        bullet_t *b = &g.enemy_bullets[i];
        if (!b->active)
        {
            continue;
        }
        b->x += b->vx * dt;
        b->y += b->vy * dt;
        if (b->y < -14.0f || b->y > (float)g.height + 14.0f ||
            b->x < -14.0f || b->x > (float)g.width + 14.0f)
        {
            b->active = 0;
        }
    }
}

static void damage_enemy(enemy_t *e)
{
    if (!e->active)
    {
        return;
    }
    e->hp--;
    if (e->hp > 0)
    {
        sfx_play(SFX_HIT);
        return;
    }
    e->active = 0;
    g.score += e->score;
    sfx_play(e->type == 1 ? SFX_EXPLODE_BIG : SFX_EXPLODE);
    spawn_explosion(e->x, e->y, (e->type == 1) ? 38.0f : 22.0f,
                    (e->type == 1) ? 0.36f : 0.28f);

    float power_chance = (e->type == 1) ? 0.32f : 0.06f;
    if (frand() < power_chance)
    {
        spawn_pickup(e->x, e->y, 0);
    }
    else if (frand() < ((e->type == 1) ? 0.12f : 0.025f))
    {
        spawn_pickup(e->x, e->y, 1);
    }
}

static void player_hit(void)
{
    if (g.player.invincible > 0.0f)
    {
        return;
    }
    g.player.invincible = 1.8f;
    if (g.lives > 0)
    {
        g.lives--;
    }
    sfx_play(SFX_PLAYER_HIT);
    spawn_explosion(g.player.x, g.player.y, 36.0f, 0.45f);
}

static void handle_collisions(void)
{
    player_t *p = &g.player;

    /* 玩家子弹 -> 敌机 */
    for (int i = 0; i < MAX_BULLETS; i++)
    {
        bullet_t *b = &g.bullets[i];
        if (!b->active)
        {
            continue;
        }
        for (int j = 0; j < MAX_ENEMIES; j++)
        {
            enemy_t *e = &g.enemies[j];
            if (!e->active)
            {
                continue;
            }
            if (fabsf(b->x - e->x) <= e->w * 0.5f + 3.0f &&
                fabsf(b->y - e->y) <= e->h * 0.5f + 6.0f)
            {
                b->active = 0;
                damage_enemy(e);
                break;
            }
        }
    }

    /* 敌机 -> 玩家 */
    for (int i = 0; i < MAX_ENEMIES; i++)
    {
        enemy_t *e = &g.enemies[i];
        if (!e->active)
        {
            continue;
        }
        if (fabsf(e->x - p->x) <= (e->w * 0.5f + p->w * 0.5f) * 0.8f &&
            fabsf(e->y - p->y) <= (e->h * 0.5f + p->h * 0.5f) * 0.8f)
        {
            e->active = 0;
            spawn_explosion(e->x, e->y, (e->type == 1) ? 36.0f : 22.0f, 0.3f);
            player_hit();
        }
    }

    /* 敌方子弹 -> 玩家 */
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++)
    {
        bullet_t *b = &g.enemy_bullets[i];
        if (!b->active)
        {
            continue;
        }
        if (fabsf(b->x - p->x) <= p->w * 0.5f + 4.0f &&
            fabsf(b->y - p->y) <= p->h * 0.5f + 4.0f)
        {
            b->active = 0;
            player_hit();
        }
    }
}

static void update_game(float dt, const touch_t *touch)
{
    g.play_time += dt;

    int lv = game_level();
    if (lv > g.level)
    {
        g.level = lv;
        g.level_up_timer = 1.6f;
    }
    if (g.level_up_timer > 0.0f)
    {
        g.level_up_timer -= dt;
    }
    for (int i = 0; i < 3; i++)
    {
        if (g.skill_cd[i] > 0.0f)
        {
            g.skill_cd[i] -= dt;
            if (g.skill_cd[i] < 0.0f)
            {
                g.skill_cd[i] = 0.0f;
            }
        }
    }

    update_player(dt, touch);
    update_bullets(dt);
    update_enemies(dt);
    update_enemy_bullets(dt);
    update_pickups(dt);
    update_explosions(dt);
    handle_collisions();

    g.spawn_timer -= dt;
    if (g.spawn_timer <= 0.0f)
    {
        float diff = game_difficulty();
        int cur_lv = game_level();
        int burst = 1;
        if (cur_lv >= 4 && frand() < 0.20f + 0.25f * diff)
        {
            burst = 2;
        }
        if (cur_lv >= 7 && frand() < 0.10f + 0.20f * diff)
        {
            burst = 3;
        }
        for (int i = 0; i < burst; i++)
        {
            spawn_enemy();
        }
        g.spawn_timer = (0.92f - 0.62f * diff) * frand_range(0.65f, 1.05f);
        if (g.spawn_timer < 0.18f)
        {
            g.spawn_timer = 0.18f;
        }
    }

    if (g.lives <= 0)
    {
        finish_game();
    }
}

/* ---------------- 绘制 ---------------- */

static void draw_player_at(float fx, float fy, int invincible, float power_timer)
{
    int x = iround(fx);
    int y = iround(fy);

    uint32_t outline = GRAPH_RGB(10, 40, 90);
    uint32_t body = GRAPH_RGB(80, 170, 255);
    uint32_t wing = GRAPH_RGB(35, 110, 210);
    uint32_t darkwing = GRAPH_RGB(20, 75, 160);
    uint32_t cockpit = GRAPH_RGB(160, 240, 255);
    uint32_t flame1 = GRAPH_RGB(255, 140, 0);
    uint32_t flame2 = GRAPH_RGB(255, 230, 60);

    int flame_len = 9 + (int)(4.0f * (0.5f + 0.5f * sinf(g.anim_time * 30.0f)));
    graph_triangle(x - 4, y + 14, x + 4, y + 14, x, y + 14 + flame_len, flame1);
    graph_triangle(x - 2, y + 14, x + 2, y + 14, x, y + 10 + flame_len / 2, flame2);

    graph_point_t tail[6] = {
        {x - 14, y + 9},
        {x - 4, y + 4},
        {x + 4, y + 4},
        {x + 14, y + 9},
        {x + 8, y + 15},
        {x - 8, y + 15},
    };
    graph_polygon(tail, 6, darkwing);

    graph_point_t lw[4] = {
        {x - 4, y + 1},
        {x - 26, y + 10},
        {x - 20, y + 15},
        {x - 6, y + 11},
    };
    graph_point_t rw[4] = {
        {x + 4, y + 1},
        {x + 26, y + 10},
        {x + 20, y + 15},
        {x + 6, y + 11},
    };
    graph_polygon(lw, 4, wing);
    graph_polygon(rw, 4, wing);
    graph_polygon_outline(lw, 4, 1, outline);
    graph_polygon_outline(rw, 4, 1, outline);

    graph_triangle(x, y - 21, x - 7, y + 13, x + 7, y + 13, body);
    graph_triangle_outline(x, y - 21, x - 7, y + 13, x + 7, y + 13, 1, outline);

    graph_circle(x, y - 5, 4, cockpit);
    graph_circle_outline(x, y - 5, 4, 1, outline);
    graph_line(x, y - 18, x, y - 10, GRAPH_RGB(220, 245, 255));

    if (power_timer > 0.0f && ((int)(g.anim_time * 12.0f) & 1))
    {
        graph_circle_outline(x, y, 23, 1, GRAPH_RGB(80, 230, 255));
    }
    if (invincible > 0.0f && ((int)(g.anim_time * 18.0f) & 1))
    {
        graph_circle_outline(x, y, 26, 2, GRAPH_RGB(160, 255, 255));
    }
}

static void draw_player(void)
{
    draw_player_at(g.player.x, g.player.y, g.player.invincible > 0.0f ? 1 : 0,
                   g.player.power_timer);
}

static void draw_enemy(const enemy_t *e)
{
    int x = iround(e->x);
    int y = iround(e->y);
    int flame_len = 7 + (int)(3.0f * (0.5f + 0.5f * sinf(g.anim_time * 26.0f + e->x)));

    if (e->type == 0)
    {
        uint32_t outline = GRAPH_RGB(120, 15, 20);
        uint32_t body = GRAPH_RGB(255, 70, 75);
        uint32_t wing = GRAPH_RGB(200, 35, 45);
        uint32_t cockpit = GRAPH_RGB(255, 210, 170);

        graph_triangle(x - 4, y - 10, x + 4, y - 10, x, y - 10 - flame_len,
                       GRAPH_RGB(255, 140, 30));

        graph_point_t lw[4] = {
            {x - 4, y - 4},
            {x - 17, y - 9},
            {x - 14, y + 2},
            {x - 5, y + 6},
        };
        graph_point_t rw[4] = {
            {x + 4, y - 4},
            {x + 17, y - 9},
            {x + 14, y + 2},
            {x + 5, y + 6},
        };
        graph_polygon(lw, 4, wing);
        graph_polygon(rw, 4, wing);
        graph_polygon_outline(lw, 4, 1, outline);
        graph_polygon_outline(rw, 4, 1, outline);

        graph_triangle(x, y + 16, x - 8, y - 12, x + 8, y - 12, body);
        graph_triangle_outline(x, y + 16, x - 8, y - 12, x + 8, y - 12, 1, outline);
        graph_circle(x, y - 4, 3, cockpit);
    }
    else
    {
        uint32_t outline = GRAPH_RGB(65, 20, 105);
        uint32_t body = GRAPH_RGB(190, 105, 255);
        uint32_t wing = GRAPH_RGB(140, 70, 210);
        uint32_t inner = GRAPH_RGB(225, 165, 255);
        uint32_t cockpit = GRAPH_RGB(255, 235, 140);

        graph_triangle(x - 6, y - 14, x + 6, y - 14, x, y - 14 - flame_len - 2,
                       GRAPH_RGB(255, 140, 30));
        graph_triangle(x - 3, y - 14, x + 3, y - 14, x, y - 10 - flame_len,
                       GRAPH_RGB(255, 230, 70));

        graph_point_t lw[4] = {
            {x - 6, y - 8},
            {x - 27, y - 14},
            {x - 23, y + 2},
            {x - 7, y + 8},
        };
        graph_point_t rw[4] = {
            {x + 6, y - 8},
            {x + 27, y - 14},
            {x + 23, y + 2},
            {x + 7, y + 8},
        };
        graph_polygon(lw, 4, wing);
        graph_polygon(rw, 4, wing);
        graph_polygon_outline(lw, 4, 1, outline);
        graph_polygon_outline(rw, 4, 1, outline);

        graph_triangle(x, y + 20, x - 11, y - 16, x + 11, y - 16, body);
        graph_triangle_outline(x, y + 20, x - 11, y - 16, x + 11, y - 16, 1, outline);
        graph_triangle(x, y + 11, x - 5, y - 11, x + 5, y - 11, inner);
        graph_circle(x, y - 5, 4, cockpit);
        graph_circle_outline(x, y - 5, 4, 1, outline);

        if (e->hp < e->max_hp)
        {
            int bw = 36;
            int bx = x - bw / 2;
            int by = y - 28;
            int fill = (int)((float)bw * (float)e->hp / (float)e->max_hp);
            graph_rect(bx - 1, by - 1, bw + 2, 5, GRAPH_RGB(50, 10, 60));
            graph_rect(bx, by, fill, 3, GRAPH_RGB(120, 255, 120));
        }
    }
}

static void draw_bullets(void)
{
    for (int i = 0; i < MAX_BULLETS; i++)
    {
        if (!g.bullets[i].active)
        {
            continue;
        }
        int x = iround(g.bullets[i].x);
        int y = iround(g.bullets[i].y);
        graph_rect(x - 2, y - 6, 4, 12, GRAPH_RGB(255, 225, 90));
        graph_rect(x - 1, y - 4, 2, 8, GRAPH_RGB(255, 255, 235));
    }
    for (int i = 0; i < MAX_ENEMY_BULLETS; i++)
    {
        if (!g.enemy_bullets[i].active)
        {
            continue;
        }
        int x = iround(g.enemy_bullets[i].x);
        int y = iround(g.enemy_bullets[i].y);
        graph_circle(x, y, 4, GRAPH_RGB(255, 60, 115));
        graph_circle(x, y, 2, GRAPH_RGB(255, 225, 235));
    }
}

#define PAUSE_PANEL_W 320
#define PAUSE_PANEL_H 220
#define PAUSE_BTN_W   180
#define PAUSE_BTN_H   44

static int pause_panel_x(void) { return (g.width - PAUSE_PANEL_W) / 2; }
static int pause_panel_y(void) { return (g.height - PAUSE_PANEL_H) / 2; }
static int pause_resume_x(void) { return pause_panel_x() + 70; }
static int pause_resume_y(void) { return pause_panel_y() + 100; }
static int pause_quit_x(void) { return pause_panel_x() + 70; }
static int pause_quit_y(void) { return pause_panel_y() + 160; }

static int point_in_rect(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

static int in_pause_button(int x, int y)
{
    int bx = g.width / 2 - 22;
    return point_in_rect(x, y, bx, 8, 44, 30);
}

static int in_resume_button(int x, int y)
{
    return point_in_rect(x, y, pause_resume_x(), pause_resume_y(),
                         PAUSE_BTN_W, PAUSE_BTN_H);
}

static int in_quit_button(int x, int y)
{
    return point_in_rect(x, y, pause_quit_x(), pause_quit_y(),
                         PAUSE_BTN_W, PAUSE_BTN_H);
}

static void draw_pause_button(void)
{
    int bx = g.width / 2 - 22;
    int by = 8;
    graph_rect(bx, by, 44, 30, GRAPH_RGB(10, 26, 48));
    graph_rect_outline(bx, by, 44, 30, 2, GRAPH_RGB(130, 190, 240));
    graph_rect(bx + 12, by + 7, 6, 16, GRAPH_RGB(225, 242, 255));
    graph_rect(bx + 26, by + 7, 6, 16, GRAPH_RGB(225, 242, 255));
}

static void draw_pause_overlay(void)
{
    int px = pause_panel_x();
    int py = pause_panel_y();

    graph_rect(px, py, PAUSE_PANEL_W, PAUSE_PANEL_H, GRAPH_RGB(8, 20, 38));
    graph_rect_outline(px, py, PAUSE_PANEL_W, PAUSE_PANEL_H, 3,
                       GRAPH_RGB(90, 180, 255));

    int tw = text_width("PAUSED", 4);
    draw_text(px + (PAUSE_PANEL_W - tw) / 2, py + 28, "PAUSED", 4,
              GRAPH_RGB(240, 248, 255));

    int rx = pause_resume_x();
    int ry = pause_resume_y();
    graph_rect(rx, ry, PAUSE_BTN_W, PAUSE_BTN_H, GRAPH_RGB(12, 58, 42));
    graph_rect_outline(rx, ry, PAUSE_BTN_W, PAUSE_BTN_H, 2,
                       GRAPH_RGB(70, 230, 140));
    tw = text_width("RESUME", 2);
    draw_text(rx + (PAUSE_BTN_W - tw) / 2, ry + (PAUSE_BTN_H - 14) / 2,
              "RESUME", 2, GRAPH_RGB(220, 255, 235));

    int qx = pause_quit_x();
    int qy = pause_quit_y();
    graph_rect(qx, qy, PAUSE_BTN_W, PAUSE_BTN_H, GRAPH_RGB(64, 16, 22));
    graph_rect_outline(qx, qy, PAUSE_BTN_W, PAUSE_BTN_H, 2,
                       GRAPH_RGB(255, 100, 100));
    tw = text_width("QUIT", 2);
    draw_text(qx + (PAUSE_BTN_W - tw) / 2, qy + (PAUSE_BTN_H - 14) / 2,
              "QUIT", 2, GRAPH_RGB(255, 225, 225));
}

#define SKILL_COUNT 3
#define SKILL_SIZE  46
#define SKILL_GAP   10

static const float SKILL_CD[SKILL_COUNT] = { 18.0f, 15.0f, 16.0f };

static int skill_slot_x(int i)
{
    int total = SKILL_COUNT * SKILL_SIZE + (SKILL_COUNT - 1) * SKILL_GAP;
    int start = (g.width - total) / 2;
    return start + i * (SKILL_SIZE + SKILL_GAP);
}

static int skill_slot_y(void)
{
    return g.height - SKILL_SIZE - 8;
}

static int skill_slot_at(int x, int y)
{
    for (int i = 0; i < SKILL_COUNT; i++)
    {
        if (point_in_rect(x, y, skill_slot_x(i), skill_slot_y(),
                          SKILL_SIZE, SKILL_SIZE))
        {
            return i;
        }
    }
    return -1;
}

static int activate_skill(int idx)
{
    if (idx < 0 || idx >= SKILL_COUNT || g.skill_cd[idx] > 0.0f)
    {
        return 0;
    }

    sfx_play(SFX_SKILL);
    if (idx == 0)
    {
        /* BOMB：清除敌方子弹并摧毁全部敌机 */
        for (int i = 0; i < MAX_ENEMY_BULLETS; i++)
        {
            g.enemy_bullets[i].active = 0;
        }
        for (int i = 0; i < MAX_ENEMIES; i++)
        {
            enemy_t *e = &g.enemies[i];
            if (!e->active)
            {
                continue;
            }
            g.score += e->score;
            spawn_explosion(e->x, e->y, (e->type == 1) ? 38.0f : 22.0f, 0.34f);
            e->active = 0;
        }
    }
    else if (idx == 1)
    {
        /* SHIELD：4 秒无敌护盾 */
        g.player.invincible = 4.0f;
    }
    else if (idx == 2)
    {
        /* POWER：8 秒三向火力 */
        g.player.power_timer = 8.0f;
    }

    g.skill_cd[idx] = SKILL_CD[idx];
    return 1;
}

static void draw_skill_slots(void)
{
    const uint32_t colors[SKILL_COUNT] = {
        GRAPH_RGB(255, 175, 60),
        GRAPH_RGB(80, 225, 255),
        GRAPH_RGB(120, 255, 140),
    };
    const char labels[SKILL_COUNT] = { 'B', 'S', 'P' };
    char buf[16];

    for (int i = 0; i < SKILL_COUNT; i++)
    {
        int x = skill_slot_x(i);
        int y = skill_slot_y();
        int ready = g.skill_cd[i] <= 0.0f;

        graph_rect(x + 2, y + 2, SKILL_SIZE, SKILL_SIZE, GRAPH_RGB(2, 6, 14));
        graph_rect(x, y, SKILL_SIZE, SKILL_SIZE,
                   ready ? GRAPH_RGB(14, 30, 52) : GRAPH_RGB(10, 18, 32));
        graph_rect_outline(x, y, SKILL_SIZE, SKILL_SIZE, 2,
                           ready ? colors[i] : GRAPH_RGB(60, 75, 95));

        char label[2] = { labels[i], 0 };
        int tw = text_width(label, 2);
        draw_text(x + (SKILL_SIZE - tw) / 2, y + 8, label, 2,
                  ready ? colors[i] : GRAPH_RGB(80, 95, 115));

        if (!ready)
        {
            snprintf(buf, sizeof(buf), "%d", (int)ceilf(g.skill_cd[i]));
            tw = text_width(buf, 1);
            draw_text(x + (SKILL_SIZE - tw) / 2, y + 28, buf, 1,
                      GRAPH_RGB(180, 200, 220));
        }

        float ratio = ready ? 1.0f : (1.0f - g.skill_cd[i] / SKILL_CD[i]);
        if (ratio < 0.0f)
        {
            ratio = 0.0f;
        }
        if (ratio > 1.0f)
        {
            ratio = 1.0f;
        }
        int bw = SKILL_SIZE - 8;
        int fill = (int)(bw * ratio);
        graph_rect(x + 4, y + SKILL_SIZE - 7, bw, 3, GRAPH_RGB(25, 40, 60));
        if (fill > 0)
        {
            graph_rect(x + 4, y + SKILL_SIZE - 7, fill, 3,
                       ready ? colors[i] : GRAPH_RGB(90, 120, 150));
        }
    }
}

static void draw_hud(void)
{
    char buf[64];

    snprintf(buf, sizeof(buf), "SCORE %06d", g.score);
    draw_text(12, 8, buf, 2, GRAPH_RGB(240, 248, 255));

    snprintf(buf, sizeof(buf), "LV %d", g.level);
    draw_text(12, 28, buf, 2, GRAPH_RGB(255, 185, 75));

    snprintf(buf, sizeof(buf), "BEST %06d", g.best);
    int bw = text_width(buf, 2);
    draw_text(g.width - 12 - bw, 8, buf, 2, GRAPH_RGB(255, 220, 80));

    for (int i = 0; i < g.lives; i++)
    {
        draw_heart(24 + i * 22, g.height - 16, 4, GRAPH_RGB(255, 60, 95));
    }

    if (g.player.power_timer > 0.0f)
    {
        int total = 60;
        int fill = (int)(g.player.power_timer / 8.0f * total);
        if (fill > total)
        {
            fill = total;
        }
        if (fill < 0)
        {
            fill = 0;
        }
        int bx = g.width - 12 - total;
        int by = g.height - 10;
        graph_rect(bx, by, total, 4, GRAPH_RGB(35, 60, 90));
        graph_rect(bx, by, fill, 4, GRAPH_RGB(80, 230, 255));

        const char *label = "POWER";
        int lw = text_width(label, 1);
        draw_text(g.width - 12 - lw, g.height - 22, label, 1, GRAPH_RGB(120, 235, 255));
    }

    draw_skill_slots();

    if (g.state == STATE_PLAYING)
    {
        draw_pause_button();
    }
}

static int in_back_button(int x, int y)
{
    return x >= 5 && x <= 90 && y >= 5 && y <= 42;
}

static int is_back_tap(int tap, const touch_t *touch)
{
    return tap && touch && g.state == STATE_GAME_OVER &&
           in_back_button(touch->x, touch->y);
}

static void draw_back_button(void)
{
    graph_rect_outline(10, 10, 70, 26, 2, GRAPH_RGB(110, 165, 220));
    draw_text(22, 16, "BACK", 2, GRAPH_RGB(200, 230, 255));
}

#define MENU_BTN_W 240
#define MENU_BTN_H 48
#define HELP_BACK_W 200
#define HELP_BACK_H 44

static int menu_btn_x(void) { return (g.width - MENU_BTN_W) / 2; }
static int menu_start_y(void) { return 236; }
static int menu_help_y(void) { return 294; }
static int menu_exit_y(void) { return 352; }
static int help_back_x(void) { return (g.width - HELP_BACK_W) / 2; }
static int help_back_y(void) { return g.height - 104; }

static int in_menu_start(int x, int y)
{
    return point_in_rect(x, y, menu_btn_x(), menu_start_y(), MENU_BTN_W, MENU_BTN_H);
}

static int in_menu_help(int x, int y)
{
    return point_in_rect(x, y, menu_btn_x(), menu_help_y(), MENU_BTN_W, MENU_BTN_H);
}

static int in_menu_exit(int x, int y)
{
    return point_in_rect(x, y, menu_btn_x(), menu_exit_y(), MENU_BTN_W, MENU_BTN_H);
}

static int in_help_back(int x, int y)
{
    return point_in_rect(x, y, help_back_x(), help_back_y(), HELP_BACK_W, HELP_BACK_H);
}

static void draw_menu_button(int x, int y, int w, int h, const char *label,
                             uint32_t fill, uint32_t outline, uint32_t text_color)
{
    graph_rect(x + 3, y + 3, w, h, GRAPH_RGB(2, 6, 14));
    graph_rect(x, y, w, h, fill);
    graph_rect_outline(x, y, w, h, 2, outline);
    int tw = text_width(label, 2);
    draw_text(x + (w - tw) / 2, y + (h - 14) / 2, label, 2, text_color);
}

static void render_start(void)
{
    graph_clear(GRAPH_RGB(4, 10, 24));
    draw_stars();

    const char *title = "PLANE WAR";
    int scale = 4;
    int tw = text_width(title, scale);
    int tx = (g.width - tw) / 2;
    draw_text(tx + 4, 38 + 4, title, scale, GRAPH_RGB(12, 40, 85));
    draw_text(tx, 38, title, scale, GRAPH_RGB(255, 225, 80));

    /* 装饰飞机 */
    enemy_t deco;
    memset(&deco, 0, sizeof(deco));
    deco.type = 0;
    deco.w = 28.0f; deco.h = 24.0f;
    deco.hp = 1; deco.max_hp = 1;
    deco.x = 210.0f + sinf(g.anim_time * 1.5f) * 25.0f;
    deco.y = 136.0f + sinf(g.anim_time * 2.1f) * 8.0f;
    draw_enemy(&deco);

    deco.type = 1;
    deco.w = 44.0f; deco.h = 36.0f;
    deco.hp = 3; deco.max_hp = 3;
    deco.x = 590.0f - sinf(g.anim_time * 1.3f) * 22.0f;
    deco.y = 136.0f + sinf(g.anim_time * 1.8f + 1.0f) * 8.0f;
    draw_enemy(&deco);

    float py = 140.0f + sinf(g.anim_time * 2.0f) * 8.0f;
    draw_player_at((float)g.width * 0.5f, py, 0, 0.0f);

    char buf[64];
    snprintf(buf, sizeof(buf), "BEST %06d", g.best);
    draw_text_centered(192, buf, 2, GRAPH_RGB(120, 200, 255));

    int bx = menu_btn_x();
    draw_menu_button(bx, menu_start_y(), MENU_BTN_W, MENU_BTN_H, "START",
                     GRAPH_RGB(12, 58, 42), GRAPH_RGB(70, 230, 140),
                     GRAPH_RGB(220, 255, 235));
    draw_menu_button(bx, menu_help_y(), MENU_BTN_W, MENU_BTN_H, "HELP",
                     GRAPH_RGB(12, 38, 72), GRAPH_RGB(90, 180, 255),
                     GRAPH_RGB(220, 240, 255));
    draw_menu_button(bx, menu_exit_y(), MENU_BTN_W, MENU_BTN_H, "EXIT",
                     GRAPH_RGB(64, 16, 22), GRAPH_RGB(255, 100, 100),
                     GRAPH_RGB(255, 225, 225));
}

static void render_help(void)
{
    graph_clear(GRAPH_RGB(4, 10, 24));
    draw_stars();

    const char *title = "HOW TO PLAY";
    int scale = 4;
    int tw = text_width(title, scale);
    int tx = (g.width - tw) / 2;
    draw_text(tx + 4, 44 + 4, title, scale, GRAPH_RGB(12, 40, 85));
    draw_text(tx, 44, title, scale, GRAPH_RGB(255, 225, 80));

    draw_text_centered(120, "DRAG TO MOVE PLANE", 2, GRAPH_RGB(225, 240, 255));
    draw_text_centered(162, "AUTO FIRE", 2, GRAPH_RGB(225, 240, 255));
    draw_text_centered(204, "TAP || TO PAUSE", 2, GRAPH_RGB(225, 240, 255));
    draw_text_centered(246, "SKILLS B BOMB S SHIELD P POWER", 2, GRAPH_RGB(255, 210, 90));
    draw_text_centered(288, "COLLECT + FOR POWER", 2, GRAPH_RGB(120, 235, 255));
    draw_text_centered(330, "HEART RESTORES LIFE", 2, GRAPH_RGB(255, 140, 160));

    draw_menu_button(help_back_x(), help_back_y(), HELP_BACK_W, HELP_BACK_H, "BACK",
                     GRAPH_RGB(12, 38, 72), GRAPH_RGB(90, 180, 255),
                     GRAPH_RGB(220, 240, 255));
}

static void render_game_over(void)
{
    graph_clear(GRAPH_RGB(6, 6, 16));
    draw_stars();
    draw_explosions();

    const char *title = "GAME OVER";
    int scale = 4;
    int tw = text_width(title, scale);
    int tx = (g.width - tw) / 2;
    draw_text(tx + 4, 110 + 4, title, scale, GRAPH_RGB(70, 10, 10));
    draw_text(tx, 110, title, scale, GRAPH_RGB(255, 80, 60));

    char buf[64];
    snprintf(buf, sizeof(buf), "SCORE %06d", g.score);
    draw_text_centered(225, buf, 2, GRAPH_RGB(240, 248, 255));

    snprintf(buf, sizeof(buf), "BEST %06d", g.best);
    draw_text_centered(265, buf, 2, GRAPH_RGB(255, 220, 80));

    if (((int)(g.anim_time * 2.0f) & 1) == 0)
    {
        draw_text_centered(350, "TAP TO RESTART", 2, GRAPH_RGB(120, 235, 255));
    }

    draw_back_button();
}

static void render_playing(void)
{
    graph_clear(GRAPH_RGB(4, 10, 24));
    draw_stars();

    draw_pickups();
    draw_bullets();

    for (int i = 0; i < MAX_ENEMIES; i++)
    {
        if (g.enemies[i].active)
        {
            draw_enemy(&g.enemies[i]);
        }
    }

    draw_player();

    draw_explosions();
    draw_hud();

    if (g.level_up_timer > 0.0f && ((int)(g.anim_time * 10.0f) & 1) == 0)
    {
        char buf[32];
        snprintf(buf, sizeof(buf), "LEVEL %d", g.level);
        draw_text_centered(86, buf, 3, GRAPH_RGB(255, 225, 90));
    }
}

static void render(void)
{
    if (g.state == STATE_START)
    {
        render_start();
    }
    else if (g.state == STATE_HELP)
    {
        render_help();
    }
    else if (g.state == STATE_PLAYING)
    {
        render_playing();
    }
    else if (g.state == STATE_PAUSED)
    {
        render_playing();
        draw_pause_overlay();
    }
    else
    {
        render_game_over();
    }
}

/* ---------------- 主循环 ---------------- */

static void on_signal(int sig)
{
    (void)sig;
    g_running = 0;
}

static double now_seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static void game_init(void)
{
    memset(&g, 0, sizeof(g));
    g.width = graph_width();
    g.height = graph_height();
    g.state = STATE_START;
    init_stars();
}

static void game_frame(float dt, const touch_t *touch, int tap)
{
    g.anim_time += dt;

    if (touch && (!touch->down || tap))
    {
        g.ignore_touch = 0;
    }

    if (g.state == STATE_START)
    {
        update_stars(dt);
        if (tap && touch)
        {
            if (in_menu_start(touch->x, touch->y))
            {
                start_game();
            }
            else if (in_menu_help(touch->x, touch->y))
            {
                sfx_play(SFX_CLICK);
                g.state = STATE_HELP;
            }
            else if (in_menu_exit(touch->x, touch->y))
            {
                sfx_play(SFX_CLICK);
                AppTask_BackgroundNow();
            }
        }
    }
    else if (g.state == STATE_HELP)
    {
        update_stars(dt);
        if (tap && touch && in_help_back(touch->x, touch->y))
        {
            sfx_play(SFX_CLICK);
            g.state = STATE_START;
        }
    }
    else if (g.state == STATE_PLAYING)
    {
        if (tap && touch)
        {
            if (in_pause_button(touch->x, touch->y))
            {
                sfx_play(SFX_CLICK);
                g.state = STATE_PAUSED;
                return;
            }
            int slot = skill_slot_at(touch->x, touch->y);
            if (slot >= 0)
            {
                activate_skill(slot);
                g.ignore_touch = 1;
            }
        }
        update_stars(dt);
        update_game(dt, touch);
    }
    else if (g.state == STATE_PAUSED)
    {
        if (tap && touch)
        {
            if (in_resume_button(touch->x, touch->y))
            {
                sfx_play(SFX_CLICK);
                g.state = STATE_PLAYING;
                g.ignore_touch = 1;
            }
            else if (in_quit_button(touch->x, touch->y))
            {
                sfx_play(SFX_CLICK);
                AppTask_BackgroundNow();
            }
        }
    }
    else
    {
        update_stars(dt);
        update_explosions(dt);
        g.game_over_time += dt;
        if (tap)
        {
            start_game();
        }
    }
}

int plane_war_run(void)
{
    srand((unsigned int)time(NULL));
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    g_running = 1;

    if (graph_init("/dev/fb0") != 0)
    {
        fprintf(stderr, "初始化帧缓冲失败\n");
        return -1;
    }

    game_init();

    touch_t touch;
    if (touch_open(&touch) != 0)
    {
        fprintf(stderr, "打开触摸屏失败，无法进行游戏\n");
        graph_exit();
        return -1;
    }

    if (sfx_init() != 0)
    {
        fprintf(stderr, "飞机大战：音效不可用，继续运行\n");
    }

    double last = now_seconds();
    while (g_running)
    {
        touch.released = 0;
        double now = now_seconds();
        float dt = (float)(now - last);
        last = now;
        if (dt > 0.08f)
        {
            dt = 0.08f;
        }
        if (dt < 0.0f)
        {
            dt = 0.0f;
        }

        touch_poll(&touch);
        if(touch.released && touch.press_y >= g.height - 90 &&
           touch.y <= touch.press_y - 90)
        {
            touch.tapped = 0;
            AppTask_BackgroundNow();
            last = now_seconds();
            continue;
        }
        int tap = touch.tapped;
        touch.tapped = 0;

        /* 结束界面左上角 BACK 按钮返回主菜单 */
        if (is_back_tap(tap, &touch))
        {
            AppTask_BackgroundNow();
            last = now_seconds();
            continue;
        }

        game_frame(dt, &touch, tap);
        render();

        struct timespec delay = {0, 30000000L};
        nanosleep(&delay, NULL);
    }

    if (touch.fd >= 0)
    {
        close(touch.fd);
    }
    sfx_shutdown();
    graph_exit();
    return 0;
}

#ifdef PLANE_WAR_STANDALONE
int main(void)
{
    return plane_war_run();
}
#endif
