#define _POSIX_C_SOURCE 200809L
#include "login_lock.h"
#include "draw.h"
#include "ui_touch.h"
#include "login_clock_font.h"
#include "login_lunar_data.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define W DRAW_W
#define H DRAW_H
#define SWIPE_DISTANCE 35
#define CLOCK_CX 400
#define CLOCK_CY 166
#define CLOCK_FONT_WIDTH 20
#define CLOCK_FONT_HEIGHT 20
#define WHITE 0x00FFFFFFu

static const char *const weekday_names[] = {
    "星期日", "星期一", "星期二", "星期三", "星期四", "星期五", "星期六"
};
static const char *const lunar_month_names[] = {
    "正月", "二月", "三月", "四月", "五月", "六月",
    "七月", "八月", "九月", "十月", "冬月", "腊月"
};
static const char *const lunar_day_names[] = {
    "初一", "初二", "初三", "初四", "初五", "初六", "初七", "初八", "初九", "初十",
    "十一", "十二", "十三", "十四", "十五", "十六", "十七", "十八", "十九", "二十",
    "廿一", "廿二", "廿三", "廿四", "廿五", "廿六", "廿七", "廿八", "廿九", "三十"
};

typedef struct {
    int year;
    int month;
    int day;
    int leap_month;
    int leap_day;
} lunar_date;

static void pixel(int x, int y, uint32_t color)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        Draw_Pixel(x, y, (int)color);
}

static void circle(int cx, int cy, int radius, uint32_t color)
{
    for (int y = -radius; y <= radius; y++)
        for (int x = -radius; x <= radius; x++)
            if (x * x + y * y <= radius * radius)
                pixel(cx + x, cy + y, color);
}

static void draw_bitmap_text(int x, int y, const char *text, int scale,
                             uint32_t color)
{
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        unsigned int codepoint;
        int bytes;

        if (*cursor < 0x80) {
            codepoint = *cursor;
            bytes = 1;
        } else if ((*cursor & 0xE0u) == 0xC0u && cursor[1] != '\0') {
            codepoint = ((unsigned int)(cursor[0] & 0x1Fu) << 6) |
                        (unsigned int)(cursor[1] & 0x3Fu);
            bytes = 2;
        } else if ((*cursor & 0xF0u) == 0xE0u && cursor[1] != '\0' && cursor[2] != '\0') {
            codepoint = ((unsigned int)(cursor[0] & 0x0Fu) << 12) |
                        ((unsigned int)(cursor[1] & 0x3Fu) << 6) |
                        (unsigned int)(cursor[2] & 0x3Fu);
            bytes = 3;
        } else {
            cursor++;
            x += CLOCK_FONT_WIDTH * scale;
            continue;
        }

        int glyph = -1;
        if (codepoint >= '0' && codepoint <= '9') {
            glyph = (int)(codepoint - '0');
        } else {
            static const unsigned int chinese_codepoints[] = {
                24180, 26376, 26085, 26143, 26399, 19968, 20108, 19977,
                22235, 20116, 20845, 22825, 20892, 21382, 27491, 20908,
                33229, 38388, 21021, 21313, 24319, 19971, 20843, 20061, 20844,
                35831, 36755, 20837, 23494, 30721, 25163, 21183, 25968, 23383
            };
            for (int i = 0; i < (int)(sizeof(chinese_codepoints) / sizeof(chinese_codepoints[0])); i++) {
                if (codepoint == chinese_codepoints[i]) {
                    glyph = 10 + i;
                    break;
                }
            }
        }

        if (glyph >= 0 && glyph < LOGIN_CLOCK_GLYPH_COUNT) {
            for (int row = 0; row < CLOCK_FONT_HEIGHT; row++) {
                for (int column = 0; column < CLOCK_FONT_WIDTH; column++) {
                    if ((login_clock_font[glyph][row] & (1u << (19 - column))) == 0)
                        continue;
                    for (int sy = 0; sy < scale; sy++)
                        for (int sx = 0; sx < scale; sx++)
                            pixel(x + column * scale + sx,
                                  y + row * scale + sy, color);
                }
            }
        }

        x += CLOCK_FONT_WIDTH * scale;
        cursor += bytes;
    }
}

static int bitmap_text_width(const char *text, int scale)
{
    int columns = 0;
    const unsigned char *cursor = (const unsigned char *)text;
    while (*cursor != '\0') {
        if (*cursor < 0x80) {
            columns++;
            cursor++;
        } else if ((*cursor & 0xE0u) == 0xC0u && cursor[1] != '\0') {
            columns++;
            cursor += 2;
        } else if ((*cursor & 0xF0u) == 0xE0u && cursor[1] != '\0' && cursor[2] != '\0') {
            columns++;
            cursor += 3;
        } else {
            cursor++;
        }
    }
    return columns * CLOCK_FONT_WIDTH * scale;
}

static void draw_clock_time(int center_x, int y, const struct tm *now)
{
    char digits[5];
    snprintf(digits, sizeof(digits), "%02d%02d", now->tm_hour, now->tm_min);

    const int scale = 4;
    const int digit_width = CLOCK_FONT_WIDTH * scale;
    const int gap = 10;
    const int colon_width = 14;
    const int total_width = digit_width * 4 + gap * 2 + colon_width;
    int x = center_x - total_width / 2;

    for (int i = 0; i < 4; i++) {
        char digit[2] = {digits[i], '\0'};
        draw_bitmap_text(x, y, digit, scale, WHITE);
        x += digit_width;
        if (i == 1) {
            x += gap;
            circle(x + 5, y + 27, 4, WHITE);
            circle(x + 5, y + 53, 4, WHITE);
            x += colon_width + gap;
        }
    }
}

static int gregorian_lunar_date(const struct tm *today, lunar_date *result)
{
    struct tm current_tm = *today;
    current_tm.tm_hour = 12;
    current_tm.tm_min = 0;
    current_tm.tm_sec = 0;
    time_t current = mktime(&current_tm);
    if (current == (time_t)-1) return -1;

    for (int year = 1901; year <= 2099; year++) {
        uint16_t new_year_data = login_lunar_year_data[year - 1901];
        struct tm new_year = {0};
        new_year.tm_year = year - 1900;
        new_year.tm_mon = (int)((new_year_data >> 5) & 0x03u) - 1;
        new_year.tm_mday = new_year_data & 0x1Fu;
        new_year.tm_hour = 12;
        time_t start = mktime(&new_year);
        if (start == (time_t)-1) continue;

        uint32_t encoded = login_lunar_month_data[year - 1901];
        int leap_month = (int)((encoded >> 13) & 0x0Fu);
        int offset = (int)((current - start) / 86400);
        if (offset < 0) continue;

        for (int month = 1; month <= 12; month++) {
            int month_start = (encoded & (1u << (month - 1))) ? 30 : 29;
            if (offset < month_start) {
                result->year = year;
                result->month = month;
                result->day = offset + 1;
                result->leap_month = 0;
                result->leap_day = 0;
                return 0;
            }
            offset -= month_start;

            if (month == leap_month) {
                int leap_days = (encoded & 0x1000u) ? 30 : 29;
                if (offset < leap_days) {
                    result->year = year;
                    result->month = month;
                    result->day = offset + 1;
                    result->leap_month = 1;
                    result->leap_day = 1;
                    return 0;
                }
                offset -= leap_days;
            }
        }
    }

    return -1;
}

static void draw_clock_date(const struct tm *now)
{
    char date_text[64];
    lunar_date lunar;

    if (gregorian_lunar_date(now, &lunar) == 0) {
        char lunar_text[96];
        const char *month_name = lunar_month_names[lunar.month - 1];
        const char *day_name = lunar_day_names[lunar.day - 1];
        snprintf(lunar_text, sizeof(lunar_text), "%s%s%s",
                 lunar.leap_month ? "闰" : "", month_name, day_name);
        snprintf(date_text, sizeof(date_text), "%d月%d日 %s %s",
                 now->tm_mon + 1, now->tm_mday,
                 weekday_names[now->tm_wday], lunar_text);
    } else {
        snprintf(date_text, sizeof(date_text), "%d月%d日 %s",
                 now->tm_mon + 1, now->tm_mday, weekday_names[now->tm_wday]);
    }

    int date_width = bitmap_text_width(date_text, 2);
    draw_bitmap_text(CLOCK_CX - date_width / 2, 276, date_text, 2, WHITE);
}

static void draw_clock_face(const struct tm *now, int vertical_offset)
{
    draw_clock_time(CLOCK_CX, CLOCK_CY + vertical_offset, now);
    draw_clock_date(now);
}

static double monotonic_seconds(void)
{
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (double)now.tv_sec + (double)now.tv_nsec / 1000000000.0;
}

static void sleep_microseconds(long microseconds)
{
    struct timespec delay;
    delay.tv_sec = microseconds / 1000000L;
    delay.tv_nsec = (microseconds % 1000000L) * 1000L;
    nanosleep(&delay, NULL);
}

static void render_transition(const int *lock_screen, const int *password_page, int progress)
{
    if (progress < 0) progress = 0;
    if (progress > 1000) progress = 1000;

    int *fb = Draw_Buffer();
    for (int i = 0; i < W * H; i++) {
        uint32_t clear = lock_screen[i];
        uint32_t target = password_page[i];
        unsigned int r = (((clear >> 16) & 255u) * (1000 - progress) +
                          ((target >> 16) & 255u) * progress) / 1000;
        unsigned int g = (((clear >> 8) & 255u) * (1000 - progress) +
                          ((target >> 8) & 255u) * progress) / 1000;
        unsigned int b = ((clear & 255u) * (1000 - progress) +
                          (target & 255u) * progress) / 1000;
        fb[i] = (r << 16) | (g << 8) | b;
    }
    Draw_BlitFull();
}

static void animate_transition(const int *lock_screen, const int *password_page, int from, int to, int duration_ms)
{
    int frames = duration_ms / 16;
    if (frames < 1) frames = 1;

    for (int frame = 1; frame <= frames; frame++) {
        int t = frame * 1000 / frames;
        int eased = t * t * (3000 - 2 * t) / 1000000;
        int progress = from + (to - from) * eased / 1000;
        render_transition(lock_screen, password_page, progress);
        sleep_microseconds(16000);
    }
    render_transition(lock_screen, password_page, to);
}


int login_lock_wait(int fd, const int *wallpaper, const int *password_page)
{
    int *lock_screen = malloc(W * H * sizeof(*lock_screen));
    if (lock_screen == NULL) return -1;
    struct tm displayed = {0};
    int clock_ready = 0;
    int touching = 0, start_x = 0, start_y = 0;
    double started_at = 0.0, last_render = 0.0, next_clock_check = 0.0;
    UiTouch_Flush(fd);

    for (;;) {
        double now = monotonic_seconds();
        if (!touching && (!clock_ready || now >= next_clock_check)) {
            time_t seconds = time(NULL);
            struct tm current;
            int valid = localtime_r(&seconds, &current) != NULL;
            if (!clock_ready || (valid && (current.tm_min != displayed.tm_min ||
                    current.tm_hour != displayed.tm_hour || current.tm_yday != displayed.tm_yday))) {
                memcpy(Draw_Buffer(), wallpaper, W * H * sizeof(*wallpaper));
                if (valid) {
                    draw_clock_face(&current, 0);
                    displayed = current;
                }
                memcpy(lock_screen, Draw_Buffer(), W * H * sizeof(*lock_screen));
                Draw_BlitFull();
                clock_ready = 1;
            }
            next_clock_check = now + 0.2;
        }

        UiTouchEvent event;
        if (UiTouch_Read(fd, &event) != 1) {
            sleep_microseconds(5000);
            continue;
        }
        if (event.type == UI_TOUCH_DOWN) {
            touching = 1;
            start_x = event.x;
            start_y = event.y;
            started_at = now;
            last_render = 0.0;
            continue;
        }
        if (!touching) continue;
        int dx = abs(event.x - start_x);
        int dy = abs(event.y - start_y);
        int horizontal = dx * 1000 / W;
        int vertical = dy * 1000 / H;
        int progress = horizontal > vertical ? horizontal : vertical;
        if (progress > 1000) progress = 1000;

        if (event.type == UI_TOUCH_MOVE && now - last_render >= 0.016) {
            render_transition(lock_screen, password_page, progress);
            last_render = now;
        } else if (event.type == UI_TOUCH_UP) {
            touching = 0;
            int distance = dx > dy ? dx : dy;
            if (progress >= 250 || distance >= SWIPE_DISTANCE) {
                double elapsed = now - started_at;
                double speed = distance / (elapsed < 0.001 ? 0.001 : elapsed);
                int duration = speed >= 900.0 ? 45 : (speed >= 450.0 ? 60 : 85);
                render_transition(lock_screen, password_page, progress);
                animate_transition(lock_screen, password_page, progress, 1000, duration);
                free(lock_screen);
                UiTouch_Flush(fd);
                return 0;
            }
            if (progress > 0 || last_render > 0.0)
                animate_transition(lock_screen, password_page, progress, 0, 160);
        }
    }
}
