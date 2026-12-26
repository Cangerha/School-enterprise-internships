#include "main.h"
#include <string.h>
#include <time.h>
#include <errno.h>
#include <poll.h>
#include "ui_hit.h"
#include "ui_touch.h"

#define LCD_WIDTH 800
#define LCD_HEIGHT 480
#define PICTURE_COUNT 3 // 幻灯片素材数量：/root/project/slideshow/1.bmp ~ 3.bmp

// 扫光效果参数（偏慢扫光 + 宽柔和光带，营造沉稳质感）
#define SHINE_BAND_HALF_WIDTH 90    // 光带半宽（像素）
#define SHINE_BASE_BRIGHTNESS 110   // 文字基础亮度（0~255）
#define SHINE_SLANT 4               // 光带倾斜程度（每SHINE_SLANT行水平偏移1像素）
#define SHINE_FRAME_COUNT 120       // 一次扫光的帧数（保持约60fps的顺滑度）
#define SHINE_DURATION_MS 2000      // 一次扫光的时长
#define SHINE_HOLD_MS 400           // 扫光结束后正常显示的时长
// 浅色主题判定：按采样平均亮度区分浅底黑字页面与深色页面
#define SHINE_THEME_SAMPLE_STEP 8
#define SHINE_LIGHT_THEME_LUMA 160
// 浅色主题下黑色文字判定：低亮度且低饱和度（排除彩色图标与浅色背景）
#define SHINE_TEXT_MAX_LUMA 90
#define SHINE_TEXT_MAX_SAT 45
// 深色连通块面积上限：超过视为黑色图标/图形块，不参与扫光（文字单字约 530 像素，最小黑色图标圆块约 1150 像素）
#define SHINE_TEXT_MAX_COMPONENT 800
// 最多记录的大块外接矩形数量（黑色图标、Logo 色块等）
#define SHINE_MAX_BIG_RECTS 32

// 屏幕方向（已经过上下翻转）的ARGB像素缓存
static int bmp_argb2[LCD_WIDTH * LCD_HEIGHT];
// 当前页面是否为浅色主题（浅底黑字）：浅色主题下扫光只作用于黑色文字
static int picture_shine_light_theme = 0;
// 浅色主题下参与扫光的黑色文字像素掩码（0不扫，1扫）
static unsigned char picture_shine_text_mask[LCD_WIDTH * LCD_HEIGHT];
// 连通域标记用的队列（保存像素下标）
static int picture_shine_queue[LCD_WIDTH * LCD_HEIGHT];
// 大块深色图形（黑色图标/Logo 色块）的外接矩形：x0,y0,x1,y1
static int picture_shine_big_rects[SHINE_MAX_BIG_RECTS][4];
static int picture_shine_big_count = 0;

// 读取BMP文件并转换成屏幕方向的ARGB像素
static int picture_bmp_load(char *pathname)
{
    // 1.打开图片文件
    int bmp_fd = open(pathname, O_RDONLY);
    if (bmp_fd == -1) // 说明失败
    {
        printf("打开图片文件失败了：%s\n", pathname);
        return -1;
    }

    // 2.读取54字节格式头
    char bmp_header[54];
    if (read(bmp_fd, bmp_header, 54) != 54)
    {
        printf("读取图片格式头失败了\n");
        close(bmp_fd);
        return -1;
    }

    // 3.再读取800*480*3字节RGB数据
    static unsigned char bmp_rgb[LCD_WIDTH * LCD_HEIGHT * 3];
    if (read(bmp_fd, bmp_rgb, LCD_WIDTH * LCD_HEIGHT * 3) != LCD_WIDTH * LCD_HEIGHT * 3)
    {
        printf("读取图片数据失败了\n");
        close(bmp_fd);
        return -1;
    }

    // 4.关闭图片文件
    close(bmp_fd);

    // 5.将RGB数据转换成ARGB数据，并上下颠倒
    // 第0个像素点       蓝分量        绿分量               红分量               透明度
    //  bmp_argb2[0] = bmp_rgb[0] | (bmp_rgb[1] << 8) | (bmp_rgb[2] << 16) | (0x00 << 24);
    //  bmp_argb2[1] = bmp_rgb[3] | (bmp_rgb[4] << 8) | (bmp_rgb[5] << 16) | (0x00 << 24);
    //  bmp_argb2[2] = bmp_rgb[6] | (bmp_rgb[7] << 8) | (bmp_rgb[8] << 16) | (0x00 << 24);
    for (int y = 0; y < LCD_HEIGHT; y++)
    {
        for (int x = 0; x < LCD_WIDTH; x++)
        {
            int src = ((LCD_HEIGHT - 1 - y) * LCD_WIDTH + x) * 3;
            bmp_argb2[y * LCD_WIDTH + x] = bmp_rgb[src] | (bmp_rgb[src + 1] << 8) | (bmp_rgb[src + 2] << 16) | (0x00 << 24);
        }
    }

    return 0;
}

//读取BMP到调用者提供的像素缓冲（登录页壁纸等动态页面使用）
int picture_bmp_read(char *pathname, int *pixels)
{
    if(picture_bmp_load(pathname) != 0)
    {
        return -1;
    }
    memcpy(pixels, bmp_argb2, sizeof(bmp_argb2));
    return 0;
}

int picture_bmp_show(char *pathname)
{
    // 1.读取图片数据
    if (picture_bmp_load(pathname) != 0)
    {
        return -1;
    }

    // 2.打开LCD文件
    int lcd_fd = open("/dev/fb0", O_RDWR);
    if (lcd_fd == -1) // 说明失败
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    // 3.内存映射
    int *addr = (int *)mmap(NULL, LCD_WIDTH * LCD_HEIGHT * 4, PROT_READ | PROT_WRITE, MAP_SHARED, lcd_fd, 0);
    if (addr == MAP_FAILED) // 说明失败
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    // 4.将处理好的数据映射到LCD文件中
    memcpy(addr, bmp_argb2, LCD_WIDTH * LCD_HEIGHT * sizeof(int));

    // 5.解除内存映射
    munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);

    // 6.关闭LCD文件
    close(lcd_fd);

    return 0;
}

// 获取当前单调时钟的毫秒数
static long long picture_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// 估算像素亮度（0~255）
static int picture_pixel_luma(int color)
{
    int r = (color >> 16) & 0xFF;
    int g = (color >> 8) & 0xFF;
    int b = color & 0xFF;
    return (r * 77 + g * 150 + b * 29) >> 8;
}

// 浅色主题下的黑色文字判定：亮度低且接近中性灰
static int picture_shine_is_text(int color)
{
    int r = (color >> 16) & 0xFF;
    int g = (color >> 8) & 0xFF;
    int b = color & 0xFF;
    int hi = r > g ? r : g;
    if (b > hi)
    {
        hi = b;
    }
    int lo = r < g ? r : g;
    if (b < lo)
    {
        lo = b;
    }
    return (hi - lo) <= SHINE_TEXT_MAX_SAT &&
           picture_pixel_luma(color) <= SHINE_TEXT_MAX_LUMA;
}

// 按采样平均亮度判断是否为浅色页面，并生成黑色文字扫光掩码：
// 低亮度、低饱和度的像素为候选，再剔除面积过大的深色连通块（黑色图标、Logo 色块等）
static void picture_shine_update_theme(void)
{
    long long sum = 0;
    int count = 0;
    const int total = LCD_WIDTH * LCD_HEIGHT;
    static const int dx[4] = {1, -1, 0, 0};
    static const int dy[4] = {0, 0, 1, -1};

    for (int y = 0; y < LCD_HEIGHT; y += SHINE_THEME_SAMPLE_STEP)
    {
        for (int x = 0; x < LCD_WIDTH; x += SHINE_THEME_SAMPLE_STEP)
        {
            sum += picture_pixel_luma(bmp_argb2[y * LCD_WIDTH + x]);
            count++;
        }
    }
    picture_shine_light_theme = (count > 0 && sum / count > SHINE_LIGHT_THEME_LUMA);
    if (!picture_shine_light_theme)
    {
        return;
    }

    for (int i = 0; i < total; i++)
    {
        picture_shine_text_mask[i] = picture_shine_is_text(bmp_argb2[i]) ? 1 : 0;
    }

    picture_shine_big_count = 0;
    for (int i = 0; i < total; i++)
    {
        if (picture_shine_text_mask[i] != 1)
        {
            continue;
        }
        int head = 0;
        int tail = 0;
        int minx = LCD_WIDTH;
        int miny = LCD_HEIGHT;
        int maxx = 0;
        int maxy = 0;
        picture_shine_queue[tail++] = i;
        picture_shine_text_mask[i] = 2; // 2 表示本次 BFS 已访问
        while (head < tail)
        {
            int idx = picture_shine_queue[head++];
            int px = idx % LCD_WIDTH;
            int py = idx / LCD_WIDTH;
            if (px < minx) minx = px;
            if (px > maxx) maxx = px;
            if (py < miny) miny = py;
            if (py > maxy) maxy = py;
            for (int k = 0; k < 4; k++)
            {
                int nx = px + dx[k];
                int ny = py + dy[k];
                if (nx < 0 || nx >= LCD_WIDTH || ny < 0 || ny >= LCD_HEIGHT)
                {
                    continue;
                }
                int nidx = ny * LCD_WIDTH + nx;
                if (picture_shine_text_mask[nidx] == 1)
                {
                    picture_shine_text_mask[nidx] = 2;
                    picture_shine_queue[tail++] = nidx;
                }
            }
        }
        if (tail > SHINE_TEXT_MAX_COMPONENT)
        {
            // 面积过大的是黑色图标/图形块：清零并记录外接矩形
            for (int q = 0; q < tail; q++)
            {
                picture_shine_text_mask[picture_shine_queue[q]] = 0;
            }
            if (picture_shine_big_count < SHINE_MAX_BIG_RECTS)
            {
                picture_shine_big_rects[picture_shine_big_count][0] = minx;
                picture_shine_big_rects[picture_shine_big_count][1] = miny;
                picture_shine_big_rects[picture_shine_big_count][2] = maxx;
                picture_shine_big_rects[picture_shine_big_count][3] = maxy;
                picture_shine_big_count++;
            }
        }
        else
        {
            // 面积较小的是黑色文字
            for (int q = 0; q < tail; q++)
            {
                picture_shine_text_mask[picture_shine_queue[q]] = 1;
            }
        }
    }

    // 清除大块外接矩形内残留的封闭小深色块（如黑色图标内部被白色线条围出的区域）
    for (int r = 0; r < picture_shine_big_count; r++)
    {
        for (int y = picture_shine_big_rects[r][1]; y <= picture_shine_big_rects[r][3]; y++)
        {
            for (int x = picture_shine_big_rects[r][0]; x <= picture_shine_big_rects[r][2]; x++)
            {
                picture_shine_text_mask[y * LCD_WIDTH + x] = 0;
            }
        }
    }
}

// 根据光带位置渲染一帧扫光画面，shine_color为光带颜色（0xRRGGBB，传0表示沿用像素自身颜色）
static void picture_shine_render(int *addr, int sweep_x, int shine_color)
{
    for (int y = 0; y < LCD_HEIGHT; y++)
    {
        // 光带略微倾斜，y方向每SHINE_SLANT行水平偏移1像素
        int center = sweep_x - (y - LCD_HEIGHT / 2) / SHINE_SLANT;

        for (int x = 0; x < LCD_WIDTH; x++)
        {
            int color = bmp_argb2[y * LCD_WIDTH + x];
            if (picture_shine_light_theme)
            {
                // 浅色主题：背景、彩色图标与黑色图标块保持原样，只让黑色文字参与扫光
                if (picture_shine_text_mask[y * LCD_WIDTH + x] == 0)
                {
                    addr[y * LCD_WIDTH + x] = color;
                    continue;
                }
            }
            else if (color == 0) // 深色主题：黑色背景像素不受扫光影响
            {
                addr[y * LCD_WIDTH + x] = 0;
                continue;
            }

            // 文字基础亮度
            int r = ((color >> 16) & 0xFF) * SHINE_BASE_BRIGHTNESS / 255;
            int g = ((color >> 8) & 0xFF) * SHINE_BASE_BRIGHTNESS / 255;
            int b = (color & 0xFF) * SHINE_BASE_BRIGHTNESS / 255;

            // 光带高亮颜色：未指定时使用像素自身颜色
            int tr = (shine_color == 0) ? ((color >> 16) & 0xFF) : ((shine_color >> 16) & 0xFF);
            int tg = (shine_color == 0) ? ((color >> 8) & 0xFF) : ((shine_color >> 8) & 0xFF);
            int tb = (shine_color == 0) ? (color & 0xFF) : (shine_color & 0xFF);

            int dist = x - center;
            if (dist < 0)
            {
                dist = -dist;
            }

            if (dist < SHINE_BAND_HALF_WIDTH)
            {
                // 使用平滑曲线让光带边缘自然过渡
                int t = (SHINE_BAND_HALF_WIDTH - dist) * 255 / SHINE_BAND_HALF_WIDTH;
                int strength = t * t * (3 * 255 - 2 * t) / (255 * 255);
                r = r + (tr - r) * strength / 255;
                g = g + (tg - g) * strength / 255;
                b = b + (tb - b) * strength / 255;
            }

            addr[y * LCD_WIDTH + x] = (r << 16) | (g << 8) | b;
        }
    }
}

// 文字扫光效果（可自定义光带颜色），rounds表示扫光重复的次数，
// shine_color为光带颜色（0xRRGGBB），传0表示沿用像素自身颜色
int picture_bmp_shine_color(char *pathname, int rounds, int shine_color)
{
    // 1.读取图片数据
    if (picture_bmp_load(pathname) != 0)
    {
        return -1;
    }
    picture_shine_update_theme();

    // 2.打开LCD文件
    int lcd_fd = open("/dev/fb0", O_RDWR);
    if (lcd_fd == -1) // 说明失败
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    // 3.内存映射
    int *addr = (int *)mmap(NULL, LCD_WIDTH * LCD_HEIGHT * 4, PROT_READ | PROT_WRITE, MAP_SHARED, lcd_fd, 0);
    if (addr == MAP_FAILED) // 说明失败
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    if (rounds < 1)
    {
        rounds = 1;
    }

    // 光带完全离开屏幕时对应的光带位置
    int slant_max = (LCD_HEIGHT / 2) / SHINE_SLANT;
    int sweep_start = -SHINE_BAND_HALF_WIDTH - slant_max;
    int sweep_end = LCD_WIDTH + SHINE_BAND_HALF_WIDTH + slant_max;

    for (int round = 0; round < rounds; round++)
    {
        long long start_ms = picture_now_ms();

        for (int frame = 0; frame < SHINE_FRAME_COUNT; frame++)
        {
            // 4.计算当前帧光带位置并渲染到LCD
            int sweep_x = sweep_start + (sweep_end - sweep_start) * frame / (SHINE_FRAME_COUNT - 1);
            picture_shine_render(addr, sweep_x, shine_color);

            // 5.控制帧间隔，使一次扫光接近SHINE_DURATION_MS
            long long deadline_ms = start_ms + (long long)SHINE_DURATION_MS * (frame + 1) / SHINE_FRAME_COUNT;
            long long now_ms = picture_now_ms();
            if (deadline_ms > now_ms)
            {
                usleep((useconds_t)((deadline_ms - now_ms) * 1000));
            }
        }
    }

    // 6.扫光结束后恢复正常亮度显示
    memcpy(addr, bmp_argb2, LCD_WIDTH * LCD_HEIGHT * sizeof(int));
    usleep(SHINE_HOLD_MS * 1000);

    // 7.解除内存映射并关闭LCD文件
    munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
    close(lcd_fd);

    return 0;
}

// 开机动画文字扫光效果（默认光带颜色），rounds表示扫光重复的次数
int picture_bmp_shine(char *pathname, int rounds)
{
    return picture_bmp_shine_color(pathname, rounds, 0);
}

//等待触摸事件直到deadline_ms（单调时钟毫秒），期间完成一次点击返回1，超时返回0，出错返回-1
static int picture_wait_touch_until(int touch_fd, long long deadline_ms, int *x, int *y)
{
    for (;;)
    {
        long long remain_ms = deadline_ms - picture_now_ms();
        if (remain_ms < 0)
        {
            remain_ms = 0;
        }

        struct pollfd pfd;
        pfd.fd = touch_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int ret = poll(&pfd, 1, (int)remain_ms);
        if (ret < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return -1;
        }
        if (ret == 0)
        {
            return 0;
        }
        if (pfd.revents & POLLIN)
        {
            if (Touch_Poll(touch_fd, x, y) == 1)
            {
                return 1;
            }
        }
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
        {
            return -1;
        }

        if (picture_now_ms() >= deadline_ms)
        {
            return 0;
        }
    }
}

//阻塞等待一次完整点击，成功返回1，出错返回-1
static int picture_wait_touch_block(int touch_fd, int *x, int *y)
{
    for (;;)
    {
        struct pollfd pfd;
        pfd.fd = touch_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int ret = poll(&pfd, 1, -1);
        if (ret < 0)
        {
            if (errno == EINTR)
            {
                continue;
            }
            return -1;
        }
        if (pfd.revents & POLLIN)
        {
            if (Touch_Poll(touch_fd, x, y) == 1)
            {
                return 1;
            }
        }
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))
        {
            return -1;
        }
    }
}

//显示页面并播放扫光，同时等待一次点击：扫光期间触摸立即响应，
//点击后立刻结束扫光并返回坐标；成功返回0
int picture_bmp_shine_wait_touch(char *pathname, int rounds, int shine_color, int *x, int *y)
{
    // 1.读取图片数据
    if (picture_bmp_load(pathname) != 0)
    {
        return -1;
    }
    picture_shine_update_theme();

    // 2.打开LCD文件
    int lcd_fd = open("/dev/fb0", O_RDWR);
    if (lcd_fd == -1)
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    // 3.内存映射
    int *addr = (int *)mmap(NULL, LCD_WIDTH * LCD_HEIGHT * 4, PROT_READ | PROT_WRITE, MAP_SHARED, lcd_fd, 0);
    if (addr == MAP_FAILED)
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    // 4.打开触摸屏并清掉进入本页面前的残留事件
    int touch_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
        close(lcd_fd);
        return -1;
    }
    struct input_event touch_event;
    while (read(touch_fd, &touch_event, sizeof(touch_event)) == sizeof(touch_event))
    {
    }
    Touch_Reset_Poll();

    if (rounds < 1)
    {
        rounds = 1;
    }

    int slant_max = (LCD_HEIGHT / 2) / SHINE_SLANT;
    int sweep_start = -SHINE_BAND_HALF_WIDTH - slant_max;
    int sweep_end = LCD_WIDTH + SHINE_BAND_HALF_WIDTH + slant_max;

    int clicked = 0;

    // 5.边扫光边轮询触摸：一帧渲染完后等待下一帧时间点，期间触摸可立即打断扫光
    for (int round = 0; round < rounds && clicked == 0; round++)
    {
        long long start_ms = picture_now_ms();

        for (int frame = 0; frame < SHINE_FRAME_COUNT && clicked == 0; frame++)
        {
            int sweep_x = sweep_start + (sweep_end - sweep_start) * frame / (SHINE_FRAME_COUNT - 1);
            picture_shine_render(addr, sweep_x, shine_color);

            long long deadline_ms = start_ms + (long long)SHINE_DURATION_MS * (frame + 1) / SHINE_FRAME_COUNT;
            int ret = picture_wait_touch_until(touch_fd, deadline_ms, x, y);
            if (ret == 1)
            {
                clicked = 1;
            }
            else if (ret < 0)
            {
                munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
                close(lcd_fd);
                close(touch_fd);
                return -1;
            }
        }
    }

    // 6.扫光结束或点击提前结束，恢复正常亮度显示；保持期间同样响应触摸
    memcpy(addr, bmp_argb2, LCD_WIDTH * LCD_HEIGHT * sizeof(int));
    if (clicked == 0)
    {
        int ret = picture_wait_touch_until(touch_fd, picture_now_ms() + SHINE_HOLD_MS, x, y);
        if (ret == 1)
        {
            clicked = 1;
        }
        else if (ret < 0)
        {
            munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
            close(lcd_fd);
            close(touch_fd);
            return -1;
        }
    }

    // 7.扫光结束后继续等待点击
    while (clicked == 0)
    {
        int ret = picture_wait_touch_block(touch_fd, x, y);
        if (ret < 0)
        {
            munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
            close(lcd_fd);
            close(touch_fd);
            return -1;
        }
        clicked = 1;
    }

    munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
    close(lcd_fd);
    close(touch_fd);
    return 0;
}

//等待一次点击或底部上滑手势直到deadline_ms；返回1表示手势完成（*is_up区分），0超时
static int picture_wait_gesture_until(int touch_fd, long long deadline_ms, UiTouchEvent *ev,
                                      int *down, int *down_x, int *down_y,
                                      int *x, int *y, int *is_up)
{
    for (;;)
    {
        while (UiTouch_Read(touch_fd, ev) == 1)
        {
            if (ev->type == UI_TOUCH_DOWN)
            {
                *down = 1;
                *down_x = ev->x;
                *down_y = ev->y;
                *is_up = 0;
            }
            else if (ev->type == UI_TOUCH_UP && *down == 1)
            {
                int dx = ev->x - *down_x;
                int dy = ev->y - *down_y;
                int adx = dx < 0 ? -dx : dx;
                int ady = dy < 0 ? -dy : dy;
                *down = 0;
                if (*down_y >= 380 && dy <= -90 && ady > adx)
                {
                    *x = *down_x;
                    *y = *down_y;
                    *is_up = 1;
                    return 1;
                }
                if (adx < 40 && ady < 40)
                {
                    *x = *down_x;
                    *y = *down_y;
                    *is_up = 0;
                    return 1;
                }
            }
        }
        if (picture_now_ms() >= deadline_ms)
        {
            return 0;
        }
        usleep(2000);
    }
}

//显示页面并播放扫光，同时等待点击或底部上滑（用于主界面/二级菜单进后台任务）
int picture_bmp_shine_wait_gesture(char *pathname, int rounds, int shine_color, int *x, int *y, int *swipe_up)
{
    if (picture_bmp_load(pathname) != 0)
    {
        return -1;
    }
    picture_shine_update_theme();
    if (swipe_up != NULL)
    {
        *swipe_up = 0;
    }

    int lcd_fd = open("/dev/fb0", O_RDWR);
    if (lcd_fd == -1)
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }
    int *addr = (int *)mmap(NULL, LCD_WIDTH * LCD_HEIGHT * 4, PROT_READ | PROT_WRITE, MAP_SHARED, lcd_fd, 0);
    if (addr == MAP_FAILED)
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    int touch_fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
        close(lcd_fd);
        return -1;
    }
    UiTouch_Flush(touch_fd);

    if (rounds < 1)
    {
        rounds = 1;
    }
    int slant_max = (LCD_HEIGHT / 2) / SHINE_SLANT;
    int sweep_start = -SHINE_BAND_HALF_WIDTH - slant_max;
    int sweep_end = LCD_WIDTH + SHINE_BAND_HALF_WIDTH + slant_max;

    int down = 0, down_x = 0, down_y = 0;
    int got = 0, is_up = 0;
    UiTouchEvent ev;

    for (int round = 0; round < rounds && got == 0; round++)
    {
        long long start_ms = picture_now_ms();
        for (int frame = 0; frame < SHINE_FRAME_COUNT && got == 0; frame++)
        {
            int sweep_x = sweep_start + (sweep_end - sweep_start) * frame / (SHINE_FRAME_COUNT - 1);
            picture_shine_render(addr, sweep_x, shine_color);
            long long deadline_ms = start_ms + (long long)SHINE_DURATION_MS * (frame + 1) / SHINE_FRAME_COUNT;
            if (picture_wait_gesture_until(touch_fd, deadline_ms, &ev, &down, &down_x, &down_y, x, y, &is_up) == 1)
            {
                got = 1;
            }
        }
    }

    memcpy(addr, bmp_argb2, LCD_WIDTH * LCD_HEIGHT * sizeof(int));
    if (got == 0)
    {
        if (picture_wait_gesture_until(touch_fd, picture_now_ms() + SHINE_HOLD_MS, &ev,
                                       &down, &down_x, &down_y, x, y, &is_up) == 1)
        {
            got = 1;
        }
    }
    while (got == 0)
    {
        if (picture_wait_gesture_until(touch_fd, picture_now_ms() + 50, &ev,
                                       &down, &down_x, &down_y, x, y, &is_up) == 1)
        {
            got = 1;
        }
    }

    if (swipe_up != NULL)
    {
        *swipe_up = is_up;
    }
    UiTouch_Flush(touch_fd);
    munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
    close(lcd_fd);
    close(touch_fd);
    return 0;
}

// 在帧缓冲上填充一个矩形区域（用于进度条、列表高亮框等，color 为 0xRRGGBB）
int picture_fb_fill(int x0, int y0, int w, int h, int color)
{
    if (x0 < 0)
    {
        w = w + x0;
        x0 = 0;
    }
    if (y0 < 0)
    {
        h = h + y0;
        y0 = 0;
    }
    if (x0 + w > LCD_WIDTH)
    {
        w = LCD_WIDTH - x0;
    }
    if (y0 + h > LCD_HEIGHT)
    {
        h = LCD_HEIGHT - y0;
    }
    if (w <= 0 || h <= 0)
    {
        return 0;
    }

    int lcd_fd = open("/dev/fb0", O_RDWR);
    if (lcd_fd == -1)
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }
    int *addr = (int *)mmap(NULL, LCD_WIDTH * LCD_HEIGHT * 4, PROT_READ | PROT_WRITE, MAP_SHARED, lcd_fd, 0);
    if (addr == MAP_FAILED)
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    for (int y = y0; y < y0 + h; y++)
    {
        for (int x = x0; x < x0 + w; x++)
        {
            addr[y * LCD_WIDTH + x] = color;
        }
    }

    munmap(addr, LCD_WIDTH * LCD_HEIGHT * 4);
    close(lcd_fd);
    return 0;
}

// 在帧缓冲上画一个空心矩形框（用于列表选中行高亮）
int picture_fb_outline(int x0, int y0, int w, int h, int thickness, int color)
{
    if (thickness < 1)
    {
        thickness = 1;
    }
    if (picture_fb_fill(x0, y0, w, thickness, color) != 0)
    {
        return -1;
    }
    if (picture_fb_fill(x0, y0 + h - thickness, w, thickness, color) != 0)
    {
        return -1;
    }
    if (picture_fb_fill(x0, y0, thickness, h, color) != 0)
    {
        return -1;
    }
    if (picture_fb_fill(x0 + w - thickness, y0, thickness, h, color) != 0)
    {
        return -1;
    }
    return 0;
}

// 在帧缓冲上画进度条：先画轨道，再按 fill_w 画填充部分
int picture_fb_progress(int x0, int y0, int w, int h, int fill_w, int track_color, int fill_color)
{
    if (fill_w < 0)
    {
        fill_w = 0;
    }
    if (fill_w > w)
    {
        fill_w = w;
    }
    if (picture_fb_fill(x0, y0, w, h, track_color) != 0)
    {
        return -1;
    }
    if (fill_w > 0)
    {
        if (picture_fb_fill(x0, y0, fill_w, h, fill_color) != 0)
        {
            return -1;
        }
    }
    return 0;
}

// 从指定序号开始手动浏览图片（左滑下一张、右滑上一张、上滑退出）
int picture_bmp_browse_from(int start_num)
{
    char buf[128];
    int num = start_num;

    if (num < 1 || num > PICTURE_COUNT) // 序号不合法时从第一张开始
    {
        num = 1;
    }

    // 进入浏览界面先显示当前序号的图片
    sprintf(buf, "/root/project/slideshow/%d.bmp", num);
    if (picture_bmp_show(buf) != 0)
    {
        printf("相册图片显示失败了：%s\n", buf);
        return -1;
    }

    while (1)
    {
        int gesture = Get_Touch_Gesture();
        if (gesture < 0)
        {
            return -1;
        }

        if (gesture == GESTURE_LEFT) // 左滑：下一张
        {
            printf("下一张\n");
            num++;
            if (num > PICTURE_COUNT)
            {
                num = 1;
            }
            sprintf(buf, "/root/project/slideshow/%d.bmp", num); // 拼接路径名
            if (picture_bmp_show(buf) != 0)            // 显示图片
            {
                printf("相册图片显示失败了：%s\n", buf);
                return -1;
            }
        }
        else if (gesture == GESTURE_RIGHT) // 右滑：上一张
        {
            printf("上一张\n");
            num--;
            if (num < 1)
            {
                num = PICTURE_COUNT;
            }
            sprintf(buf, "/root/project/slideshow/%d.bmp", num); // 拼接路径名
            if (picture_bmp_show(buf) != 0)            // 显示图片
            {
                printf("相册图片显示失败了：%s\n", buf);
                return -1;
            }
        }
        else if (gesture == GESTURE_UP) // 上滑：退出浏览，回到图片菜单或九宫格
        {
            printf("退出图片浏览\n");
            break;
        }
    }

    return 0;
}

// 手动浏览图片（默认从第一张开始）
int picture_bmp_browse(void)
{
    return picture_bmp_browse_from(1);
}
