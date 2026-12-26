#define _POSIX_C_SOURCE 200809L

#include "main.h"
#include "draw.h"
#include "login_lock.h"
#include "ui_touch.h"

#include <stdint.h>
#include <string.h>
#include <time.h>

#define LOGIN_BG_COLOR 0x00151B2B
#define LOGIN_BG_ALPHA 94
#define LOGIN_BG_PATH "/root/project/login/login_picture.bmp"
#define LOGIN_WHITE 0x00FFFFFF
#define LOGIN_BLUE 0x008FD3FF
#define LOGIN_RED 0x00FF5268
#define LOGIN_DIGIT_COUNT 6
#define LOGIN_GESTURE_DOTS 9
#define LOGIN_DOT_RADIUS 11
#define LOGIN_DOT_HIT_RADIUS 27

typedef struct { int x; int y; } LoginPoint;

static const LoginPoint login_gesture_points[LOGIN_GESTURE_DOTS] = {
    {260,180}, {400,180}, {540,180},
    {260,260}, {400,260}, {540,260},
    {260,340}, {400,340}, {540,340}
};

static void login_sleep_ms(long milliseconds)
{
    struct timespec delay = {milliseconds / 1000, (milliseconds % 1000) * 1000000L};
    nanosleep(&delay, NULL);
}

static int login_load_password(const char *path, char password[LOGIN_DIGIT_COUNT + 1])
{
    FILE *file = fopen(path, "r");
    if(file == NULL) { perror("打开密码文件失败"); return -1; }
    char line[64];
    if(fgets(line, sizeof(line), file) == NULL) { fclose(file); return -1; }
    fclose(file);
    size_t length = strcspn(line, "\r\n");
    if(length != LOGIN_DIGIT_COUNT) { printf("密码文件必须包含 6 位数字\n"); return -1; }
    for(size_t i = 0; i < length; i++)
        if(line[i] < '0' || line[i] > '9') { printf("密码文件必须只包含数字\n"); return -1; }
    memcpy(password, line, length);
    password[length] = '\0';
    return 0;
}

static void login_blend_pixel(int x, int y, int color, int alpha)
{
    if(x < 0 || x >= DRAW_W || y < 0 || y >= DRAW_H) return;
    int *buffer = Draw_Buffer();
    unsigned int old = (unsigned int)buffer[y * DRAW_W + x];
    unsigned int red = (((old >> 16) & 255u) * (255 - alpha) + (((unsigned int)color >> 16) & 255u) * alpha) / 255u;
    unsigned int green = (((old >> 8) & 255u) * (255 - alpha) + (((unsigned int)color >> 8) & 255u) * alpha) / 255u;
    unsigned int blue = ((old & 255u) * (255 - alpha) + ((unsigned int)color & 255u) * alpha) / 255u;
    buffer[y * DRAW_W + x] = (int)((red << 16) | (green << 8) | blue);
}

static int *login_background;

static void login_prepare_background(const int *wallpaper)
{
    size_t size = DRAW_W * DRAW_H * sizeof(*wallpaper);
    login_background = malloc(size);
    if (login_background == NULL) return;
    memcpy(Draw_Buffer(), wallpaper, size);
    for (int y = 0; y < DRAW_H; y++)
        for (int x = 0; x < DRAW_W; x++)
            login_blend_pixel(x, y, LOGIN_BG_COLOR, LOGIN_BG_ALPHA);
    memcpy(login_background, Draw_Buffer(), size);
}

static void login_draw_background(void)
{
    if(login_background != NULL)
        memcpy(Draw_Buffer(), login_background, DRAW_W * DRAW_H * sizeof(*login_background));
    else
        Draw_Clear(LOGIN_BG_COLOR);
}

static void login_circle(int cx, int cy, int radius, int color, int alpha)
{
    for(int y = -radius; y <= radius; y++)
        for(int x = -radius; x <= radius; x++)
            if(x * x + y * y <= radius * radius)
                login_blend_pixel(cx + x, cy + y, color, alpha);
}

static void login_circle_outline(int cx, int cy, int radius, int color)
{
    int inner = radius - 2;
    for(int y = -radius; y <= radius; y++)
        for(int x = -radius; x <= radius; x++) {
            int distance = x * x + y * y;
            if(distance <= radius * radius && distance >= inner * inner)
                Draw_Pixel(cx + x, cy + y, color);
        }
}

static void login_line(int x0, int y0, int x1, int y1, int color)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int error = dx - dy;
    for(;;) {
        login_circle(x0, y0, 2, color, 255);
        if(x0 == x1 && y0 == y1) break;
        int doubled = error * 2;
        if(doubled > -dy) { error -= dy; x0 += sx; }
        if(doubled < dx) { error += dx; y0 += sy; }
    }
}

static void login_draw_button(int x, int y, const char *label)
{
    for(int py = y; py < y + 46; py++)
        for(int px = x; px < x + 130; px++)
            login_blend_pixel(px, py, 0x00313B50, 150);
    Draw_Outline(x, y, 130, 46, 1, 0x0095A4BC);
    Draw_TextCenter(x + 65, y + 15, label, 1, LOGIN_WHITE);
}

static void login_draw_numeric(const char input[LOGIN_DIGIT_COUNT + 1], const char *message, int shake_offset, int present)
{
    int sx = shake_offset;
    int error = message != NULL;
    int input_len = (int)strlen(input);
    login_draw_background();
    //错误时把提示放到顶部标题位置（红色并随界面一起抖动），避免和底部数字 0 重叠
    Draw_TextCenter(400 + sx, 92, error ? "密码错误，请重试" : "请输入密码", 1, error ? LOGIN_RED : LOGIN_WHITE);
    for(int i = 0; i < LOGIN_DIGIT_COUNT; i++) {
        int x = 285 + i * 46 + sx;
        if(i < input_len) login_circle(x, 70, 8, error ? LOGIN_RED : LOGIN_WHITE, 255);
        else login_circle_outline(x, 70, 8, LOGIN_WHITE);
    }
    for(int number = 1; number <= 9; number++) {
        int index = number - 1;
        int x = 250 + sx + (index % 3) * 150;
        int y = 160 + (index / 3) * 80;
        char label[2] = {(char)('0' + number), '\0'};
        login_circle(x, y, 35, LOGIN_WHITE, 75);
        login_circle_outline(x, y, 35, LOGIN_WHITE);
        Draw_TextCenter(x, y - 8, label, 1, LOGIN_WHITE);
    }
    login_circle(400 + sx, 410, 35, LOGIN_WHITE, 75);
    login_circle_outline(400 + sx, 410, 35, LOGIN_WHITE);
    Draw_TextCenter(400 + sx, 402, "0", 1, LOGIN_WHITE);
    login_draw_button(645, 388, "手势");
    if (present) Draw_BlitFull();
}

static void login_draw_gesture(const int sequence[LOGIN_GESTURE_DOTS], int count,
                               int pointer_x, int pointer_y, int tracking,
                               int error, const char *message)
{
    int color = error ? LOGIN_RED : LOGIN_BLUE;
    login_draw_background();
    Draw_TextCenter(400, 92, message != NULL ? "密码错误，请重试" : "请输入密码", 1, message != NULL ? LOGIN_RED : LOGIN_WHITE);
    login_draw_button(645, 388, "退出手势");
    for(int i = 1; i < count; i++) {
        LoginPoint from = login_gesture_points[sequence[i - 1]];
        LoginPoint to = login_gesture_points[sequence[i]];
        login_line(from.x, from.y, to.x, to.y, color);
    }
    if(tracking && count > 0) {
        LoginPoint from = login_gesture_points[sequence[count - 1]];
        login_line(from.x, from.y, pointer_x, pointer_y, color);
    }
    for(int index = 0; index < LOGIN_GESTURE_DOTS; index++) {
        int selected = 0;
        for(int i = 0; i < count; i++) if(sequence[i] == index) selected = 1;
        LoginPoint point = login_gesture_points[index];
        if(selected) login_circle(point.x, point.y, LOGIN_DOT_RADIUS, color, 255);
        else login_circle_outline(point.x, point.y, LOGIN_DOT_RADIUS, LOGIN_WHITE);
    }
    Draw_BlitFull();
}

static int login_mode_button_at(int x, int y)
{
    return x >= 645 && x < 775 && y >= 388 && y < 434;
}

static int login_add_segment(int from_x, int from_y, int to_x, int to_y,
                             int sequence[LOGIN_GESTURE_DOTS], int count)
{
    int crossed[LOGIN_GESTURE_DOTS];
    double positions[LOGIN_GESTURE_DOTS];
    int crossed_count = 0;
    double dx = (double)(to_x - from_x), dy = (double)(to_y - from_y);
    double length_squared = dx * dx + dy * dy;
    for(int index = 0; index < LOGIN_GESTURE_DOTS; index++) {
        int used = 0;
        for(int i = 0; i < count; i++) if(sequence[i] == index) used = 1;
        if(used) continue;
        LoginPoint point = login_gesture_points[index];
        double t = length_squared == 0.0 ? 0.0 :
            (((point.x - from_x) * dx + (point.y - from_y) * dy) / length_squared);
        if(t < 0.0) t = 0.0;
        if(t > 1.0) t = 1.0;
        double near_x = point.x - (from_x + t * dx);
        double near_y = point.y - (from_y + t * dy);
        if(near_x * near_x + near_y * near_y > LOGIN_DOT_HIT_RADIUS * LOGIN_DOT_HIT_RADIUS) continue;
        int insert = crossed_count;
        while(insert > 0 && positions[insert - 1] > t) {
            positions[insert] = positions[insert - 1];
            crossed[insert] = crossed[insert - 1];
            insert--;
        }
        positions[insert] = t;
        crossed[insert] = index;
        crossed_count++;
    }
    for(int i = 0; i < crossed_count && count < LOGIN_GESTURE_DOTS; i++)
        sequence[count++] = crossed[i];
    return count;
}

static int login_matches(const char *input, const char correct[LOGIN_DIGIT_COUNT + 1])
{
    return strcmp(input, correct) == 0;
}

static int login_read_gesture(int fd, const char correct[LOGIN_DIGIT_COUNT + 1])
{
    UiTouchEvent event;
    int sequence[LOGIN_GESTURE_DOTS], count = 0, tracking = 0;
    int last_x = 0, last_y = 0;
    UiTouch_Reset();
    login_draw_gesture(sequence, count, 0, 0, 0, 0, NULL);
    for(;;) {
        if(UiTouch_Read(fd, &event) != 1) { login_sleep_ms(5); continue; }
        if(event.type == UI_TOUCH_DOWN) {
            if(!login_mode_button_at(event.x, event.y)) {
                count = 0; tracking = 1; last_x = event.x; last_y = event.y;
                count = login_add_segment(event.x, event.y, event.x, event.y, sequence, count);
                login_draw_gesture(sequence, count, event.x, event.y, 1, 0, NULL);
            }
        } else if(event.type == UI_TOUCH_MOVE && tracking) {
            count = login_add_segment(last_x, last_y, event.x, event.y, sequence, count);
            last_x = event.x; last_y = event.y;
            login_draw_gesture(sequence, count, event.x, event.y, 1, 0, NULL);
        } else if(event.type == UI_TOUCH_UP) {
            if(tracking) {
                count = login_add_segment(last_x, last_y, event.x, event.y, sequence, count);
                tracking = 0;
                if(count == 0) continue;
                char input[LOGIN_GESTURE_DOTS + 1];
                for(int i = 0; i < count; i++) input[i] = (char)('1' + sequence[i]);
                input[count] = '\0';
                if(login_matches(input, correct)) return 1;
                login_draw_gesture(sequence, count, event.x, event.y, 0, 1, "密码错误，请重试");
                login_sleep_ms(1500);
                UiTouch_Flush(fd);
                count = 0;
                login_draw_gesture(sequence, count, 0, 0, 0, 0, NULL);
            } else if(login_mode_button_at(event.x, event.y)) {
                UiTouch_Flush(fd);
                return 0;
            }
        }
    }
}

static int login_read_numeric(int fd, const char correct[LOGIN_DIGIT_COUNT + 1])
{
    UiTouchEvent event;
    char input[LOGIN_DIGIT_COUNT + 1] = "";
    int count = 0;
    UiTouch_Reset();
    login_draw_numeric(input, NULL, 0, 1);
    for(;;) {
        if(UiTouch_Read(fd, &event) != 1) { login_sleep_ms(5); continue; }
        if(event.type != UI_TOUCH_UP) continue;
        if(login_mode_button_at(event.x, event.y)) {
            UiTouch_Flush(fd);
            return 0;
        }
        int number = -1;
        for(int key = 0; key <= 9; key++) {
            int x = key == 0 ? 400 : 250 + ((key - 1) % 3) * 150;
            int y = key == 0 ? 410 : 160 + ((key - 1) / 3) * 80;
            int dx = event.x - x, dy = event.y - y;
            if(dx * dx + dy * dy <= 35 * 35) {
                number = key;
                break;
            }
        }
        if(number < 0 || count >= LOGIN_DIGIT_COUNT) continue;
        input[count++] = (char)('0' + number);
        input[count] = '\0';
        login_draw_numeric(input, NULL, 0, 1);
        if(count < LOGIN_DIGIT_COUNT) continue;
        if(login_matches(input, correct)) return 1;
        const int offsets[] = {-12, 12, -9, 9, -5, 5, 0};
        for(size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); i++) {
            login_sleep_ms(28);
            login_draw_numeric(input, "密码错误，请重试", offsets[i], 1);
        }
        login_sleep_ms(1500);
        count = 0;
        memset(input, 0, sizeof(input));//清空全部输入位，避免残留导致上方圆点仍显示为实心
        UiTouch_Flush(fd);
        login_draw_numeric(input, NULL, 0, 1);
    }
}

int login_run(const char *password_path)
{
    if(password_path == NULL) password_path = "/root/project/password.txt";
    char correct[LOGIN_DIGIT_COUNT + 1];
    if(login_load_password(password_path, correct) != 0) return -1;
    if(Draw_LoadFont("/root/project/fonts/font16.bin") != 0)
        printf("登录提示字库加载失败，中文可能无法显示\n");
    int fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if(fd < 0) { perror("打开触摸屏失败"); return -1; }
    size_t frame_size = DRAW_W * DRAW_H * sizeof(int);
    int *wallpaper = malloc(frame_size);
    int *password_page = malloc(frame_size);
    int lock_result = -1;
    if (wallpaper != NULL && password_page != NULL) {
        if (picture_bmp_read(LOGIN_BG_PATH, wallpaper) != 0) {
            fprintf(stderr, "登录壁纸加载失败：%s\n", LOGIN_BG_PATH);
            Draw_Clear(LOGIN_BG_COLOR);
            memcpy(wallpaper, Draw_Buffer(), frame_size);
        }
        login_prepare_background(wallpaper);
        const char empty[LOGIN_DIGIT_COUNT + 1] = "";
        login_draw_numeric(empty, NULL, 0, 0);
        memcpy(password_page, Draw_Buffer(), frame_size);
        lock_result = login_lock_wait(fd, wallpaper, password_page);
    }
    free(wallpaper);
    free(password_page);
    if (lock_result != 0) {
        free(login_background);
        login_background = NULL;
        close(fd);
        return -1;
    }
    int gesture_mode = 0;
    for(;;) {
        int result = gesture_mode ? login_read_gesture(fd, correct) : login_read_numeric(fd, correct);
        if(result == 1) {
            UiTouch_Reset();
            close(fd);
            free(login_background);
            login_background = NULL;
            return 0;
        }
        gesture_mode = !gesture_mode;
    }
}
