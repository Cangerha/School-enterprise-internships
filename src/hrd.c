// 华容道游戏（基于图形库 graph.c）
//============================================================
// 在 main.c 中进入游戏，只需包含头文件并调用 hrd_run()：
//
//     #include "hrd.h"
//
//     hrd_run();
//
// 说明：
//   1. hrd_run() 会自动打开并映射 /dev/fb0，同时打开触摸屏
//      (/dev/input/event0)，退出时自动清理资源。
//   2. 返回值：正常退出返回 0，帧缓冲/触摸屏初始化失败返回 -1。
//   3. 操作方式：
//      - 在方块上滑动，方块朝滑动方向移动一格；
//      - 点击方块选中它，再点击相邻高亮的空格移动；
//      - 右侧“重来/撤销/退出”按钮分别用于重新开始、撤销一步、返回主菜单。
//   4. 目标：把 2x2 的“曹操”移动到棋盘底部中间的“出口”。

#define _POSIX_C_SOURCE 200809L

#include "../inc/graph.h"
#include "../inc/hrd.h"
#include "../inc/sfx.h"
#include "../inc/process_manager.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <fcntl.h>
#include <unistd.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <linux/input.h>

#define BOARD_COLS 4
#define BOARD_ROWS 5
#define PIECE_COUNT 10
#define MAX_UNDO 2048

#define CELL 80
#define BOARD_X 50
#define BOARD_Y 38
#define BOARD_W (BOARD_COLS * CELL)
#define BOARD_H (BOARD_ROWS * CELL)

#define PANEL_X 400
#define PANEL_Y 24
#define PANEL_W 350
#define PANEL_H 432

#define SIDE_BTN_X 435
#define SIDE_BTN_W 280
#define SIDE_BTN_H 50

#define SWIPE_MIN 22

/* ---------------- 颜色 ---------------- */

#define C_BG            GRAPH_RGB(12, 16, 27)
#define C_FRAME         GRAPH_RGB(86, 60, 38)
#define C_FRAME_EDGE    GRAPH_RGB(202, 156, 84)
#define C_BOARD         GRAPH_RGB(21, 26, 42)
#define C_CELL_A        GRAPH_RGB(31, 38, 58)
#define C_CELL_B        GRAPH_RGB(28, 35, 54)
#define C_CELL_EXIT     GRAPH_RGB(58, 48, 32)
#define C_GOLD          GRAPH_RGB(240, 198, 96)
#define C_GOLD_DIM      GRAPH_RGB(176, 138, 62)
#define C_PANEL         GRAPH_RGB(21, 27, 44)
#define C_PANEL_EDGE    GRAPH_RGB(72, 88, 122)
#define C_CARD          GRAPH_RGB(13, 18, 31)
#define C_CARD_EDGE     GRAPH_RGB(54, 68, 98)
#define C_TEXT          GRAPH_RGB(236, 242, 255)
#define C_TEXT_DIM      GRAPH_RGB(154, 172, 204)
#define C_SHADOW        GRAPH_RGB(5, 7, 13)
#define C_TEXT_SHADOW   GRAPH_RGB(24, 16, 22)

/* ---------------- 16x16 中文点阵字库 ---------------- */

typedef struct
{
    uint32_t code;
    uint16_t rows[16];
} glyph16_t;

static const glyph16_t HZ_FONT[] = {
    { 0x534E, { 0x0130, 0x1130, 0x1D18, 0x0F1C, 0x03DE, 0x215A, 0x3318, 0x3F18, 0x0000, 0x0080, 0x3FFE, 0x01C0, 0x0080, 0x0080, 0x0080, 0x0000 } }, /* 华 */
    { 0x5BB9, { 0x0080, 0x01C0, 0x3FFE, 0x3006, 0x3636, 0x0C98, 0x19CC, 0x0364, 0x0630, 0x1C1C, 0x3FFE, 0x0C18, 0x0C18, 0x0FF8, 0x0C18, 0x0000 } }, /* 容 */
    { 0x9053, { 0x08C0, 0x0C86, 0x3FEC, 0x030C, 0x0300, 0x1FC0, 0x104E, 0x1FCC, 0x1048, 0x1FC8, 0x1048, 0x1FC8, 0x003E, 0x3FE2, 0x0000, 0x0000 } }, /* 道 */
    { 0x6ED1, { 0x0000, 0x1FCC, 0x1858, 0x1BC0, 0x1A40, 0x3FF6, 0x203C, 0x3FF0, 0x1840, 0x1FC8, 0x1848, 0x1FCC, 0x1844, 0x1846, 0x1C40, 0x0000 } }, /* 滑 */
    { 0x52A8, { 0x0400, 0x0600, 0x067E, 0x0600, 0x3F00, 0x267E, 0x260C, 0x260C, 0x266C, 0x2244, 0x3264, 0x33FE, 0x33CE, 0x3180, 0x1C80, 0x0000 } }, /* 动 */
    { 0x65B9, { 0x0000, 0x0180, 0x0180, 0x3FFC, 0x3FFC, 0x0060, 0x0060, 0x1FE0, 0x1FE0, 0x1860, 0x1820, 0x1830, 0x0818, 0x0C1C, 0x0F0C, 0x0000 } }, /* 方 */
    { 0x5757, { 0x0208, 0x030C, 0x030C, 0x1FCC, 0x131E, 0x130C, 0x130C, 0x330C, 0x3FCC, 0x071C, 0x051E, 0x0D86, 0x18C0, 0x3060, 0x2020, 0x0000 } }, /* 块 */
    { 0x8BA9, { 0x0200, 0x020C, 0x0218, 0x0200, 0x0200, 0x1E0E, 0x060C, 0x0208, 0x0208, 0x0208, 0x0228, 0x0238, 0x0218, 0x7FEC, 0x0000, 0x0000 } }, /* 让 */
    { 0x66F9, { 0x0640, 0x7FFC, 0x06C0, 0x3FF8, 0x2648, 0x3FF8, 0x2648, 0x3FF8, 0x0000, 0x1FF0, 0x1010, 0x1FF0, 0x1010, 0x1FF0, 0x1010, 0x0000 } }, /* 曹 */
    { 0x64CD, { 0x000C, 0x1F8C, 0x188C, 0x1F9E, 0x000C, 0x3DEC, 0x256C, 0x257C, 0x3DFE, 0x060E, 0x3FEC, 0x0F0C, 0x1FCC, 0x326C, 0x2226, 0x0000 } }, /* 操 */
    { 0x5230, { 0x6000, 0x6BFC, 0x6CB0, 0x6C90, 0x6D98, 0x6DFC, 0x6D18, 0x6C60, 0x6C60, 0x6FFC, 0x6C60, 0x6060, 0x63F8, 0x781C, 0x0000, 0x0000 } }, /* 到 */
    { 0x8FBE, { 0x0200, 0x0206, 0x030C, 0x3FE8, 0x0300, 0x0300, 0x070E, 0x070C, 0x0D88, 0x18C8, 0x30E8, 0x202C, 0x003E, 0x3FE2, 0x0000, 0x0000 } }, /* 达 */
    { 0x51FA, { 0x0080, 0x1084, 0x188C, 0x188C, 0x188C, 0x19CC, 0x1FFC, 0x0080, 0x3086, 0x3086, 0x3086, 0x3086, 0x39C6, 0x3FFE, 0x3000, 0x0000 } }, /* 出 */
    { 0x53E3, { 0x0000, 0x1FFC, 0x1FFC, 0x1004, 0x1004, 0x1004, 0x1004, 0x1004, 0x1004, 0x1004, 0x1004, 0x1FFC, 0x1FFC, 0x1004, 0x0004, 0x0000 } }, /* 口 */
    { 0x6B65, { 0x0180, 0x0188, 0x1F98, 0x0198, 0x0198, 0x3FFE, 0x01C0, 0x1890, 0x1898, 0x0C8C, 0x0786, 0x0380, 0x01E0, 0x007E, 0x0006, 0x0000 } }, /* 步 */
    { 0x6570, { 0x0210, 0x0256, 0x0254, 0x3EFE, 0x3338, 0x135C, 0x1792, 0x1E88, 0x0C7E, 0x0C6C, 0x0C6C, 0x1E3C, 0x3378, 0x318E, 0x2082, 0x0000 } }, /* 数 */
    { 0x7528, { 0x3FF8, 0x2318, 0x2118, 0x2118, 0x3FF8, 0x2318, 0x2118, 0x2318, 0x3FF8, 0x2108, 0x2108, 0x210C, 0x210C, 0x3904, 0x0000, 0x0000 } }, /* 用 */
    { 0x65F6, { 0x1800, 0x183E, 0x1836, 0x7FA6, 0x1826, 0x1826, 0x19BE, 0x1936, 0x1B26, 0x1A26, 0x1836, 0x183E, 0x1806, 0x1F00, 0x0000, 0x0000 } }, /* 时 */
    { 0x91CD, { 0x0E00, 0x0FFC, 0x0080, 0x3FFE, 0x0080, 0x1FFC, 0x188C, 0x1FFC, 0x188C, 0x1FFC, 0x0080, 0x1FFC, 0x0080, 0x3FFE, 0x0000, 0x0000 } }, /* 重 */
    { 0x6765, { 0x0080, 0x0080, 0x3FFE, 0x19C8, 0x0888, 0x0C98, 0x0490, 0x3FFE, 0x03E0, 0x03E0, 0x06B0, 0x0C98, 0x388E, 0x3086, 0x0080, 0x0000 } }, /* 来 */
    { 0x64A4, { 0x0844, 0x08C4, 0x0FE4, 0x7C5E, 0x256C, 0x37E4, 0x3E24, 0x3FEC, 0x193E, 0x19E6, 0x1924, 0x19E4, 0x1D24, 0x3724, 0x27A6, 0x0000 } }, /* 撤 */
    { 0x9500, { 0x0404, 0x248C, 0x35BE, 0x1506, 0x0602, 0x3FBE, 0x2088, 0x3088, 0x3FFE, 0x2088, 0x3F88, 0x3088, 0x20B8, 0x309C, 0x3880, 0x0000 } }, /* 销 */
    { 0x9000, { 0x0000, 0x1FC6, 0x184C, 0x1FC8, 0x1840, 0x1840, 0x1FCE, 0x3248, 0x1E48, 0x0C48, 0x1BE8, 0x10EC, 0x003E, 0x3FE2, 0x0000, 0x0000 } }, /* 退 */
    { 0x606D, { 0x0630, 0x0630, 0x1FFC, 0x0630, 0x0630, 0x3FFE, 0x0E38, 0x0C18, 0x384C, 0x344E, 0x0D58, 0x1B4C, 0x124C, 0x0040, 0x0070, 0x0000 } }, /* 恭 */
    { 0x559C, { 0x0080, 0x3FFE, 0x0080, 0x1FFC, 0x0000, 0x0FF8, 0x0808, 0x0FF8, 0x0630, 0x3FFE, 0x0000, 0x1FF8, 0x1808, 0x1FF8, 0x0808, 0x0000 } }, /* 喜 */
    { 0x901A, { 0x0000, 0x3FE6, 0x1C8C, 0x0708, 0x3FE0, 0x3260, 0x3FEF, 0x326C, 0x3268, 0x3FE8, 0x3268, 0x3A6C, 0x003E, 0x3FE2, 0x0000, 0x0000 } }, /* 通 */
    { 0x5173, { 0x0C10, 0x0C10, 0x0630, 0x0630, 0x1FFC, 0x0080, 0x0080, 0x01C0, 0x3FFE, 0x01C0, 0x03C0, 0x0660, 0x0C38, 0x381E, 0x3006, 0x0000 } }, /* 关 */
    { 0x518D, { 0x0000, 0x3FFE, 0x00C0, 0x00C0, 0x1FFC, 0x188C, 0x188C, 0x1FFC, 0x188C, 0x18CC, 0x7FFF, 0x180C, 0x180C, 0x180C, 0x0E0C, 0x0000 } }, /* 再 */
    { 0x4E00, { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x3FFE, 0x3FFE, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 } }, /* 一 */
    { 0x5C40, { 0x3FF8, 0x3018, 0x3018, 0x3FF8, 0x0018, 0x0018, 0x7FF8, 0x6008, 0x67C8, 0x6448, 0x644C, 0x67C4, 0x3046, 0x3800, 0x0000, 0x0000 } }, /* 局 */
    { 0x8FD4, { 0x1800, 0x1FC6, 0x004C, 0x0048, 0x1FC0, 0x1840, 0x196E, 0x0B6C, 0x0E6C, 0x0E6C, 0x1BBC, 0x11AC, 0x003E, 0x3FF2, 0x0000, 0x0000 } }, /* 返 */
    { 0x56DE, { 0x1FFC, 0x3FFE, 0x3006, 0x3006, 0x3006, 0x37F6, 0x3636, 0x3636, 0x3636, 0x37F6, 0x3006, 0x3006, 0x3006, 0x3FFE, 0x3006, 0x0000 } }, /* 回 */
    { 0x7FBD, { 0x0000, 0x7EFC, 0x60C0, 0x60C0, 0x66CC, 0x64D8, 0x6CD8, 0x60C0, 0x70C0, 0x7CF0, 0x66DC, 0x62C4, 0x60C0, 0x78F0, 0x3870, 0x0000 } }, /* 羽 */
    { 0x5F20, { 0x0080, 0x31BE, 0x19B0, 0x0DB0, 0x07BC, 0x0186, 0x3FC6, 0x0D86, 0x0DBE, 0x0DB0, 0x0990, 0x1990, 0x3790, 0x3798, 0x219E, 0x0000 } }, /* 张 */
    { 0x98DE, { 0x0000, 0x03FE, 0x33FE, 0x1200, 0x0E00, 0x0600, 0x0E00, 0x1E00, 0x3200, 0x0600, 0x0600, 0x2400, 0x2C00, 0x3800, 0x1000, 0x0000 } }, /* 飞 */
    { 0x8D75, { 0x0010, 0x1018, 0x117E, 0x1B18, 0x1E18, 0x0EFE, 0x0C18, 0x0C10, 0x1E16, 0x1276, 0x3316, 0x019E, 0x001A, 0x3FF3, 0x0000, 0x0000 } }, /* 赵 */
    { 0x4E91, { 0x0000, 0x0FF8, 0x1FFC, 0x0000, 0x0000, 0x0000, 0x3FFE, 0x3FFE, 0x0060, 0x0630, 0x0C18, 0x0C18, 0x1FFC, 0x3FFC, 0x1000, 0x0000 } }, /* 云 */
    { 0x9A6C, { 0x0000, 0x1FF8, 0x1800, 0x1810, 0x1830, 0x1830, 0x0810, 0x7FF0, 0x6000, 0x6000, 0x6000, 0x6FFC, 0x2000, 0x3000, 0x3C00, 0x0000 } }, /* 马 */
    { 0x8D85, { 0x0018, 0x3F98, 0x367E, 0x3218, 0x3318, 0x19FE, 0x0018, 0x3F10, 0x3116, 0x3176, 0x3116, 0x3F1E, 0x001E, 0x3FF3, 0x0002, 0x0000 } }, /* 超 */
    { 0x9EC4, { 0x0630, 0x0630, 0x1FFC, 0x0630, 0x3FFE, 0x01C0, 0x1FFC, 0x188C, 0x188C, 0x1FFC, 0x188C, 0x1FFC, 0x0630, 0x1C3C, 0x3006, 0x0000 } }, /* 黄 */
    { 0x5FE0, { 0x0080, 0x0080, 0x1FFC, 0x18CC, 0x1084, 0x1084, 0x1FFC, 0x00C0, 0x0080, 0x09F4, 0x19B4, 0x3436, 0x2432, 0x07F2, 0x0000, 0x0000 } }, /* 忠 */
    { 0x5175, { 0x0E00, 0x0FF8, 0x0018, 0x0018, 0x0018, 0x3FF8, 0x0618, 0x0618, 0x0618, 0x3FFE, 0x0220, 0x0630, 0x1C18, 0x380E, 0x0006, 0x0000 } }, /* 兵 */
};

typedef struct
{
    char ch;
    uint8_t rows[7];
} ascii_glyph_t;

static const ascii_glyph_t ASCII_FONT[] = {
    {' ', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {'0', {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}},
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
    {'.', {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04}},
    {'!', {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04}},
    {'?', {0x0E, 0x11, 0x01, 0x02, 0x04, 0x00, 0x04}},
};

/* ---------------- 文字绘制 ---------------- */

static uint32_t utf8_next(const char **pp)
{
    const unsigned char *s = (const unsigned char *)*pp;
    uint32_t cp;

    if (s[0] < 0x80)
    {
        cp = s[0];
        *pp += 1;
    }
    else if ((s[0] & 0xE0) == 0xC0 && s[1] != 0)
    {
        cp = ((uint32_t)(s[0] & 0x1F) << 6) | (uint32_t)(s[1] & 0x3F);
        *pp += 2;
    }
    else if ((s[0] & 0xF0) == 0xE0 && s[1] != 0 && s[2] != 0)
    {
        cp = ((uint32_t)(s[0] & 0x0F) << 12) |
             ((uint32_t)(s[1] & 0x3F) << 6) |
             (uint32_t)(s[2] & 0x3F);
        *pp += 3;
    }
    else if ((s[0] & 0xF8) == 0xF0 && s[1] != 0 && s[2] != 0 && s[3] != 0)
    {
        cp = ((uint32_t)(s[0] & 0x07) << 18) |
             ((uint32_t)(s[1] & 0x3F) << 12) |
             ((uint32_t)(s[2] & 0x3F) << 6) |
             (uint32_t)(s[3] & 0x3F);
        *pp += 4;
    }
    else
    {
        cp = '?';
        *pp += 1;
    }
    return cp;
}

static int utf8_char_count(const char *s)
{
    int n = 0;
    while (*s)
    {
        utf8_next(&s);
        n++;
    }
    return n;
}

static const glyph16_t *find_hz_glyph(uint32_t cp)
{
    for (size_t i = 0; i < sizeof(HZ_FONT) / sizeof(HZ_FONT[0]); i++)
    {
        if (HZ_FONT[i].code == cp)
        {
            return &HZ_FONT[i];
        }
    }
    return NULL;
}

static const ascii_glyph_t *find_ascii_glyph(char c)
{
    if (c >= 'a' && c <= 'z')
    {
        c = (char)(c - 'a' + 'A');
    }
    for (size_t i = 0; i < sizeof(ASCII_FONT) / sizeof(ASCII_FONT[0]); i++)
    {
        if (ASCII_FONT[i].ch == c)
        {
            return &ASCII_FONT[i];
        }
    }
    return NULL;
}

static void draw_glyph16(int x, int y, const glyph16_t *g, int scale, uint32_t color)
{
    for (int row = 0; row < 16; row++)
    {
        uint16_t bits = g->rows[row];
        int col = 0;
        while (col < 16)
        {
            if (bits & (uint16_t)(1u << col))
            {
                int start = col;
                while (col < 16 && (bits & (uint16_t)(1u << col)))
                {
                    col++;
                }
                graph_rect(x + start * scale, y + row * scale,
                           (col - start) * scale, scale, color);
            }
            else
            {
                col++;
            }
        }
    }
}

static void draw_ascii_char(int x, int y, char c, int scale, uint32_t color)
{
    if (c == ' ')
    {
        return;
    }
    const ascii_glyph_t *g = find_ascii_glyph(c);
    if (g == NULL)
    {
        g = find_ascii_glyph('?');
    }
    if (g == NULL)
    {
        return;
    }
    for (int row = 0; row < 7; row++)
    {
        uint8_t bits = g->rows[row];
        int col = 0;
        while (col < 5)
        {
            if (bits & (uint8_t)(1u << (4 - col)))
            {
                int start = col;
                while (col < 5 && (bits & (uint8_t)(1u << (4 - col))))
                {
                    col++;
                }
                graph_rect(x + start * scale, y + row * scale,
                           (col - start) * scale, scale, color);
            }
            else
            {
                col++;
            }
        }
    }
}

static int text_width(const char *s, int scale)
{
    int as = scale * 2;
    int w = 0;
    while (*s)
    {
        uint32_t cp = utf8_next(&s);
        w += (cp < 0x80) ? (6 * as) : (16 * scale);
    }
    return w;
}

static void draw_utf8(int x, int y, const char *s, int scale, uint32_t color)
{
    int as = scale * 2;
    while (*s)
    {
        uint32_t cp = utf8_next(&s);
        if (cp < 0x80)
        {
            draw_ascii_char(x, y + (16 * scale - 7 * as) / 2,
                            (char)cp, as, color);
            x += 6 * as;
        }
        else
        {
            const glyph16_t *g = find_hz_glyph(cp);
            if (g != NULL)
            {
                draw_glyph16(x, y, g, scale, color);
            }
            x += 16 * scale;
        }
    }
}

static void draw_utf8_centered(int cx, int y, const char *s, int scale, uint32_t color)
{
    int w = text_width(s, scale);
    draw_utf8(cx - w / 2, y, s, scale, color);
}

static void draw_utf8_centered_shadow(int cx, int y, const char *s, int scale,
                                      uint32_t color, uint32_t shadow)
{
    int off = (scale >= 3) ? 2 : 1;
    draw_utf8_centered(cx + off, y + off, s, scale, shadow);
    draw_utf8_centered(cx, y, s, scale, color);
}

static void draw_utf8_vertical_centered(int cx, int cy, const char *s, int scale,
                                        int gap, uint32_t color)
{
    int count = utf8_char_count(s);
    if (count <= 0)
    {
        return;
    }
    int line_h = 16 * scale + gap;
    int total = count * line_h - gap;
    int y = cy - total / 2;
    while (*s)
    {
        uint32_t cp = utf8_next(&s);
        const glyph16_t *g = find_hz_glyph(cp);
        if (g != NULL)
        {
            draw_glyph16(cx - 8 * scale, y, g, scale, color);
        }
        y += line_h;
    }
}

/* ---------------- 游戏数据 ---------------- */

enum
{
    STATE_PLAYING = 0,
    STATE_WON
};

enum
{
    BTN_NONE = -1,
    BTN_RESTART = 0,
    BTN_UNDO,
    BTN_EXIT,
    BTN_WIN_RESTART,
    BTN_WIN_EXIT
};

typedef struct
{
    int col;
    int row;
    int w;
    int h;
    const char *name;
    int style;
} piece_t;

typedef struct
{
    uint8_t piece;
    int8_t col;
    int8_t row;
} undo_t;

typedef struct
{
    uint32_t fill;
    uint32_t edge;
    uint32_t gloss;
    uint32_t text;
} piece_style_t;

static const piece_style_t PIECE_STYLES[7] = {
    /* 曹操 */ { GRAPH_RGB(174, 54, 50), GRAPH_RGB(255, 198, 128), GRAPH_RGB(224, 92, 80), GRAPH_RGB(255, 246, 224) },
    /* 关羽 */ { GRAPH_RGB(38, 122, 90), GRAPH_RGB(170, 238, 202), GRAPH_RGB(72, 162, 122), GRAPH_RGB(240, 255, 247) },
    /* 张飞 */ { GRAPH_RGB(54, 92, 164), GRAPH_RGB(164, 204, 255), GRAPH_RGB(90, 134, 204), GRAPH_RGB(242, 248, 255) },
    /* 赵云 */ { GRAPH_RGB(96, 76, 166), GRAPH_RGB(196, 180, 255), GRAPH_RGB(132, 110, 200), GRAPH_RGB(246, 242, 255) },
    /* 马超 */ { GRAPH_RGB(40, 118, 150), GRAPH_RGB(160, 226, 246), GRAPH_RGB(74, 154, 188), GRAPH_RGB(236, 250, 255) },
    /* 黄忠 */ { GRAPH_RGB(178, 108, 44), GRAPH_RGB(255, 218, 154), GRAPH_RGB(216, 142, 70), GRAPH_RGB(255, 249, 234) },
    /* 兵   */ { GRAPH_RGB(88, 101, 120), GRAPH_RGB(182, 198, 220), GRAPH_RGB(118, 132, 152), GRAPH_RGB(246, 249, 255) },
};

static const piece_t LAYOUT[PIECE_COUNT] = {
    { 1, 0, 2, 2, "曹操", 0 },
    { 0, 0, 1, 2, "张飞", 2 },
    { 3, 0, 1, 2, "赵云", 3 },
    { 0, 2, 1, 2, "马超", 4 },
    { 3, 2, 1, 2, "黄忠", 5 },
    { 1, 2, 2, 1, "关羽", 1 },
    { 1, 3, 1, 1, "兵", 6 },
    { 2, 3, 1, 1, "兵", 6 },
    { 0, 4, 1, 1, "兵", 6 },
    { 3, 4, 1, 1, "兵", 6 },
};

/* ---------------- 触摸输入 ---------------- */

typedef struct
{
    int fd;
    int down;
    int pressed;
    int released;
    int x;
    int y;
    int have_x;
    int have_y;
    int fresh_x;
    int fresh_y;
    int seen_x;
    int seen_y;
    int press_x;
    int press_y;
    int press_pending;
    int min_x;
    int max_x;
    int min_y;
    int max_y;
} touch_state_t;

typedef struct
{
    int width;
    int height;
    int state;
    piece_t pieces[PIECE_COUNT];
    int selected;
    int moves;
    int undo_count;
    undo_t undo_stack[MAX_UNDO];
    int timer_started;
    double start_time;
    double final_time;
    int drag_piece;
    int pressed_button;
} hrd_game_t;

static hrd_game_t g;
static volatile sig_atomic_t g_running = 1;

static const int DIR_DC[4] = { -1, 1, 0, 0 };
static const int DIR_DR[4] = { 0, 0, -1, 1 };

static double now_seconds(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

static int point_in_rect(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

/* ---------------- 游戏逻辑 ---------------- */

static void game_reset(void)
{
    memcpy(g.pieces, LAYOUT, sizeof(LAYOUT));
    g.state = STATE_PLAYING;
    g.selected = -1;
    g.moves = 0;
    g.undo_count = 0;
    g.timer_started = 0;
    g.start_time = 0.0;
    g.final_time = 0.0;
    g.drag_piece = -1;
    g.pressed_button = BTN_NONE;
}

static int piece_at_cell(int col, int row)
{
    for (int i = 0; i < PIECE_COUNT; i++)
    {
        const piece_t *p = &g.pieces[i];
        if (col >= p->col && col < p->col + p->w &&
            row >= p->row && row < p->row + p->h)
        {
            return i;
        }
    }
    return -1;
}

static int piece_can_move_idx(int idx, int dc, int dr)
{
    const piece_t *p = &g.pieces[idx];
    int nc = p->col + dc;
    int nr = p->row + dr;

    if (nc < 0 || nr < 0 || nc + p->w > BOARD_COLS || nr + p->h > BOARD_ROWS)
    {
        return 0;
    }
    for (int i = 0; i < PIECE_COUNT; i++)
    {
        if (i == idx)
        {
            continue;
        }
        const piece_t *q = &g.pieces[i];
        if (nc < q->col + q->w && nc + p->w > q->col &&
            nr < q->row + q->h && nr + p->h > q->row)
        {
            return 0;
        }
    }
    return 1;
}

static int move_piece(int idx, int dc, int dr)
{
    if (g.state != STATE_PLAYING || idx < 0 || idx >= PIECE_COUNT)
    {
        return 0;
    }
    if (!piece_can_move_idx(idx, dc, dr))
    {
        sfx_play(SFX_BLOCKED);
        return 0;
    }

    if (!g.timer_started)
    {
        g.timer_started = 1;
        g.start_time = now_seconds();
    }

    if (g.undo_count >= MAX_UNDO)
    {
        memmove(g.undo_stack, g.undo_stack + 1,
                sizeof(undo_t) * (MAX_UNDO - 1));
        g.undo_count = MAX_UNDO - 1;
    }
    g.undo_stack[g.undo_count].piece = (uint8_t)idx;
    g.undo_stack[g.undo_count].col = (int8_t)g.pieces[idx].col;
    g.undo_stack[g.undo_count].row = (int8_t)g.pieces[idx].row;
    g.undo_count++;

    g.pieces[idx].col += dc;
    g.pieces[idx].row += dr;
    g.moves++;

    if (idx == 0 && g.pieces[0].col == 1 && g.pieces[0].row == 3)
    {
        g.state = STATE_WON;
        sfx_play(SFX_WIN);
        g.final_time = now_seconds() - g.start_time;
        if (g.final_time < 0.0)
        {
            g.final_time = 0.0;
        }
        g.selected = -1;
        printf("华容道通关！步数：%d\n", g.moves);
    }
    else
    {
        sfx_play(SFX_MOVE);
    }
    return 1;
}

static int undo_move(void)
{
    if (g.state != STATE_PLAYING || g.undo_count <= 0)
    {
        return 0;
    }
    undo_t u = g.undo_stack[--g.undo_count];
    g.pieces[u.piece].col = u.col;
    g.pieces[u.piece].row = u.row;
    if (g.moves > 0)
    {
        g.moves--;
    }
    g.selected = u.piece;
    return 1;
}

static int move_dir_for_cell(int idx, int col, int row)
{
    const piece_t *p = &g.pieces[idx];
    if (col == p->col - 1 && row >= p->row && row < p->row + p->h)
    {
        return 0;
    }
    if (col == p->col + p->w && row >= p->row && row < p->row + p->h)
    {
        return 1;
    }
    if (row == p->row - 1 && col >= p->col && col < p->col + p->w)
    {
        return 2;
    }
    if (row == p->row + p->h && col >= p->col && col < p->col + p->w)
    {
        return 3;
    }
    return -1;
}

static double current_elapsed(void)
{
    if (g.state == STATE_WON)
    {
        return g.final_time;
    }
    if (!g.timer_started)
    {
        return 0.0;
    }
    double e = now_seconds() - g.start_time;
    return e > 0.0 ? e : 0.0;
}

static void format_time(double seconds, char *buf, size_t size)
{
    int t = (int)seconds;
    if (t < 0)
    {
        t = 0;
    }
    if (t > 99 * 60 + 59)
    {
        t = 99 * 60 + 59;
    }
    snprintf(buf, size, "%02d:%02d", t / 60, t % 60);
}

/* ---------------- 布局辅助 ---------------- */

static int btn_restart_y(void) { return 230; }
static int btn_undo_y(void)    { return 292; }
static int btn_exit_y(void)    { return 354; }

static int win_btn_x(void)      { return 280; }
static int win_btn_w(void)      { return 240; }
static int win_restart_y(void)  { return 268; }
static int win_exit_y(void)     { return 328; }

/* ---------------- 绘制 ---------------- */

static uint32_t shade_color(uint32_t c, int delta)
{
    int r = (int)((c >> 16) & 0xFF) + delta;
    int g2 = (int)((c >> 8) & 0xFF) + delta;
    int b = (int)(c & 0xFF) + delta;
    if (r < 0) r = 0;
    if (r > 255) r = 255;
    if (g2 < 0) g2 = 0;
    if (g2 > 255) g2 = 255;
    if (b < 0) b = 0;
    if (b > 255) b = 255;
    return GRAPH_RGB(r, g2, b);
}

static void draw_button(const touch_state_t *t, int id, int x, int y, int w, int h,
                        const char *label, uint32_t fill, uint32_t border,
                        uint32_t text_color, int enabled)
{
    int pressed = 0;
    if (enabled && g.pressed_button == id && t != NULL && t->down &&
        point_in_rect(t->x, t->y, x, y, w, h))
    {
        pressed = 1;
    }

    if (!enabled)
    {
        fill = GRAPH_RGB(34, 42, 60);
        border = GRAPH_RGB(60, 72, 98);
        text_color = GRAPH_RGB(108, 122, 148);
    }
    else if (pressed)
    {
        fill = shade_color(fill, -34);
    }

    graph_round_rect(x + 2, y + 3, w, h, 12, C_SHADOW);
    graph_round_rect(x, y, w, h, 12, fill);
    graph_round_rect_outline(x, y, w, h, 12, 2, border);
    if (enabled)
    {
        graph_round_rect(x + 10, y + 4, w - 20, 3, 2, shade_color(fill, 38));
    }
    draw_utf8_centered_shadow(x + w / 2, y + (h - 32) / 2, label, 2,
                              text_color, GRAPH_RGB(18, 16, 22));
}

static void draw_piece_label(const piece_t *p, int x, int y, int w, int h, uint32_t color)
{
    int cx = x + w / 2;
    int cy = y + h / 2;
    int scale = (p->style == 0) ? 3 : 2;
    int off = (scale >= 3) ? 2 : 1;
    int vertical = (w < h && utf8_char_count(p->name) > 1);

    if (vertical)
    {
        draw_utf8_vertical_centered(cx + off, cy + off, p->name, scale, 8, C_TEXT_SHADOW);
        draw_utf8_vertical_centered(cx, cy, p->name, scale, 8, color);
    }
    else
    {
        int top = cy - 8 * scale;
        draw_utf8_centered(cx + off, top + off, p->name, scale, C_TEXT_SHADOW);
        draw_utf8_centered(cx, top, p->name, scale, color);
    }
}

static void draw_piece(const piece_t *p, int selected)
{
    const piece_style_t *st = &PIECE_STYLES[p->style];
    int x = BOARD_X + p->col * CELL + 4;
    int y = BOARD_Y + p->row * CELL + 4;
    int w = p->w * CELL - 8;
    int h = p->h * CELL - 8;
    int r = 12;

    graph_round_rect(x + 3, y + 4, w, h, r, C_SHADOW);
    if (selected)
    {
        graph_round_rect(x - 3, y - 3, w + 6, h + 6, r + 2, C_GOLD);
    }
    graph_round_rect(x, y, w, h, r, st->fill);
    graph_round_rect_outline(x, y, w, h, r, 3, st->edge);
    graph_round_rect(x + 10, y + 5, w - 20, 3, 1, st->gloss);
    graph_round_rect_outline(x + 6, y + 6, w - 12, h - 12, r - 4, 1,
                             shade_color(st->fill, -28));
    draw_piece_label(p, x, y, w, h, st->text);
}

static void draw_board(void)
{
    graph_round_rect(BOARD_X - 12, BOARD_Y - 12, BOARD_W + 24, BOARD_H + 24, 18, C_SHADOW);
    graph_round_rect(BOARD_X - 8, BOARD_Y - 8, BOARD_W + 16, BOARD_H + 16, 16, C_FRAME);
    graph_round_rect_outline(BOARD_X - 8, BOARD_Y - 8, BOARD_W + 16, BOARD_H + 16, 16,
                             3, C_FRAME_EDGE);
    graph_round_rect_outline(BOARD_X - 3, BOARD_Y - 3, BOARD_W + 6, BOARD_H + 6, 11,
                             1, shade_color(C_FRAME, -24));
    graph_round_rect(BOARD_X, BOARD_Y, BOARD_W, BOARD_H, 8, C_BOARD);

    for (int row = 0; row < BOARD_ROWS; row++)
    {
        for (int col = 0; col < BOARD_COLS; col++)
        {
            int x = BOARD_X + col * CELL + 3;
            int y = BOARD_Y + row * CELL + 3;
            uint32_t color = ((row + col) & 1) ? C_CELL_A : C_CELL_B;
            if (row == BOARD_ROWS - 1 && (col == 1 || col == 2))
            {
                color = C_CELL_EXIT;
            }
            graph_round_rect(x, y, CELL - 6, CELL - 6, 8, color);
        }
    }

    graph_round_rect(BOARD_X + CELL + 10, BOARD_Y + BOARD_H, 2 * CELL - 20, 4, 2, C_GOLD);
    draw_utf8_centered(BOARD_X + 2 * CELL, BOARD_Y + BOARD_H + 9, "出口", 1, C_GOLD);
}

static void draw_move_hints(void)
{
    if (g.state != STATE_PLAYING || g.selected < 0)
    {
        return;
    }
    const piece_t *p = &g.pieces[g.selected];

    for (int dir = 0; dir < 4; dir++)
    {
        if (!piece_can_move_idx(g.selected, DIR_DC[dir], DIR_DR[dir]))
        {
            continue;
        }
        int sx, sy, sw, sh;
        if (dir == 0)
        {
            sx = BOARD_X + (p->col - 1) * CELL;
            sy = BOARD_Y + p->row * CELL;
            sw = CELL;
            sh = p->h * CELL;
        }
        else if (dir == 1)
        {
            sx = BOARD_X + (p->col + p->w) * CELL;
            sy = BOARD_Y + p->row * CELL;
            sw = CELL;
            sh = p->h * CELL;
        }
        else if (dir == 2)
        {
            sx = BOARD_X + p->col * CELL;
            sy = BOARD_Y + (p->row - 1) * CELL;
            sw = p->w * CELL;
            sh = CELL;
        }
        else
        {
            sx = BOARD_X + p->col * CELL;
            sy = BOARD_Y + (p->row + p->h) * CELL;
            sw = p->w * CELL;
            sh = CELL;
        }

        int x = sx + 5;
        int y = sy + 5;
        int w = sw - 10;
        int h = sh - 10;
        graph_round_rect(x, y, w, h, 8, GRAPH_RGB(56, 50, 34));
        graph_round_rect_outline(x, y, w, h, 8, 2, C_GOLD);

        int cx = sx + sw / 2;
        int cy = sy + sh / 2;
        uint32_t arrow = GRAPH_RGB(255, 214, 110);
        if (dir == 0)
        {
            graph_triangle(cx + 7, cy - 9, cx + 7, cy + 9, cx - 7, cy, arrow);
        }
        else if (dir == 1)
        {
            graph_triangle(cx - 7, cy - 9, cx - 7, cy + 9, cx + 7, cy, arrow);
        }
        else if (dir == 2)
        {
            graph_triangle(cx - 9, cy + 7, cx + 9, cy + 7, cx, cy - 7, arrow);
        }
        else
        {
            graph_triangle(cx - 9, cy - 7, cx + 9, cy - 7, cx, cy + 7, arrow);
        }
    }
}

static void draw_pieces(void)
{
    for (int i = 0; i < PIECE_COUNT; i++)
    {
        draw_piece(&g.pieces[i], i == g.selected);
    }
}

static void draw_panel(const touch_state_t *t)
{
    graph_round_rect(PANEL_X + 3, PANEL_Y + 4, PANEL_W, PANEL_H, 20, C_SHADOW);
    graph_round_rect(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 18, C_PANEL);
    graph_round_rect_outline(PANEL_X, PANEL_Y, PANEL_W, PANEL_H, 18, 2, C_PANEL_EDGE);

    draw_utf8_centered_shadow(PANEL_X + PANEL_W / 2, 38, "华容道", 3,
                              C_GOLD, GRAPH_RGB(57, 42, 20));
    graph_round_rect(PANEL_X + 115, 89, PANEL_W - 230, 2, 1, C_GOLD_DIM);
    draw_utf8_centered(PANEL_X + PANEL_W / 2, 96, "滑动方块 让曹操到达出口", 1, C_TEXT_DIM);

    int card_x1 = PANEL_X + 20;
    int card_x2 = PANEL_X + 180;
    int card_w = 150;
    int card_y = 126;
    int card_h = 78;

    graph_round_rect(card_x1, card_y, card_w, card_h, 12, C_CARD);
    graph_round_rect_outline(card_x1, card_y, card_w, card_h, 12, 2, C_CARD_EDGE);
    draw_utf8_centered(card_x1 + card_w / 2, card_y + 8, "步数", 1, C_TEXT_DIM);
    char moves_buf[32];
    snprintf(moves_buf, sizeof(moves_buf), "%d", g.moves);
    draw_utf8_centered(card_x1 + card_w / 2, card_y + 32, moves_buf, 2,
                       GRAPH_RGB(255, 231, 170));

    graph_round_rect(card_x2, card_y, card_w, card_h, 12, C_CARD);
    graph_round_rect_outline(card_x2, card_y, card_w, card_h, 12, 2, C_CARD_EDGE);
    draw_utf8_centered(card_x2 + card_w / 2, card_y + 8, "用时", 1, C_TEXT_DIM);
    char time_buf[16];
    format_time(current_elapsed(), time_buf, sizeof(time_buf));
    draw_utf8_centered(card_x2 + card_w / 2, card_y + 32, time_buf, 2,
                       GRAPH_RGB(255, 231, 170));

    draw_button(t, BTN_RESTART, SIDE_BTN_X, btn_restart_y(), SIDE_BTN_W, SIDE_BTN_H,
                "重来", GRAPH_RGB(204, 144, 54), GRAPH_RGB(255, 214, 128),
                GRAPH_RGB(34, 24, 10), 1);
    draw_button(t, BTN_UNDO, SIDE_BTN_X, btn_undo_y(), SIDE_BTN_W, SIDE_BTN_H,
                "撤销", GRAPH_RGB(54, 78, 122), GRAPH_RGB(112, 152, 214),
                GRAPH_RGB(236, 243, 255), g.undo_count > 0);
    draw_button(t, BTN_EXIT, SIDE_BTN_X, btn_exit_y(), SIDE_BTN_W, SIDE_BTN_H,
                "退出", GRAPH_RGB(122, 54, 62), GRAPH_RGB(214, 114, 124),
                GRAPH_RGB(255, 238, 238), 1);
}

static void render_playing(const touch_state_t *t)
{
    graph_clear(C_BG);
    draw_board();
    draw_move_hints();
    draw_pieces();
    draw_panel(t);
}

static void render_won(const touch_state_t *t)
{
    graph_clear(C_BG);

    graph_round_rect(146, 70, 520, 352, 22, C_SHADOW);
    graph_round_rect(140, 64, 520, 352, 20, GRAPH_RGB(24, 30, 50));
    graph_round_rect_outline(140, 64, 520, 352, 20, 3, C_GOLD);
    graph_round_rect_outline(149, 73, 502, 334, 14, 1, GRAPH_RGB(85, 99, 132));

    draw_utf8_centered_shadow(400, 96, "恭喜通关", 3, C_GOLD, GRAPH_RGB(57, 42, 20));
    graph_round_rect(310, 156, 180, 2, 1, C_GOLD_DIM);

    char moves_buf[64];
    snprintf(moves_buf, sizeof(moves_buf), "步数 %d", g.moves);
    draw_utf8_centered(400, 170, moves_buf, 2, C_TEXT);

    char time_buf[16];
    format_time(g.final_time, time_buf, sizeof(time_buf));
    char line_buf[64];
    snprintf(line_buf, sizeof(line_buf), "用时 %s", time_buf);
    draw_utf8_centered(400, 212, line_buf, 2, C_TEXT);

    draw_button(t, BTN_WIN_RESTART, win_btn_x(), win_restart_y(), win_btn_w(), SIDE_BTN_H,
                "再来一局", GRAPH_RGB(204, 144, 54), GRAPH_RGB(255, 214, 128),
                GRAPH_RGB(34, 24, 10), 1);
    draw_button(t, BTN_WIN_EXIT, win_btn_x(), win_exit_y(), win_btn_w(), SIDE_BTN_H,
                "返回", GRAPH_RGB(54, 78, 122), GRAPH_RGB(112, 152, 214),
                GRAPH_RGB(236, 243, 255), 1);
}

static void render(const touch_state_t *t)
{
    if (g.state == STATE_WON)
    {
        render_won(t);
    }
    else
    {
        render_playing(t);
    }
}

/* ---------------- 触摸处理 ---------------- */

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

static int touch_open(touch_state_t *t, int width, int height)
{
    memset(t, 0, sizeof(*t));
    t->fd = -1;
    t->x = width / 2;
    t->y = height / 2;

    t->fd = open("/dev/input/event0", O_RDONLY | O_NONBLOCK);
    if (t->fd < 0)
    {
        perror("open /dev/input/event0");
        return -1;
    }

    if (!try_abs_range(t->fd, ABS_X, &t->min_x, &t->max_x) &&
        !try_abs_range(t->fd, ABS_MT_POSITION_X, &t->min_x, &t->max_x))
    {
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

static void touch_begin(touch_state_t *t)
{
    t->down = 1;
    t->pressed = 1;
    t->seen_x = 0;
    t->seen_y = 0;
    if (t->have_x && t->have_y && t->fresh_x && t->fresh_y)
    {
        t->press_x = t->x;
        t->press_y = t->y;
        t->press_pending = 0;
    }
    else
    {
        t->press_x = t->x;
        t->press_y = t->y;
        t->press_pending = 1;
    }
    t->fresh_x = 0;
    t->fresh_y = 0;
}

static void touch_end(touch_state_t *t)
{
    t->down = 0;
    t->released = 1;
    t->press_pending = 0;
    t->fresh_x = 0;
    t->fresh_y = 0;
}

static void touch_poll(touch_state_t *t)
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
                t->fresh_x = 1;
                if (t->down && t->press_pending && !t->seen_x)
                {
                    t->press_x = t->x;
                    t->seen_x = 1;
                    if (t->seen_y)
                    {
                        t->press_pending = 0;
                    }
                }
            }
            else if (ev.code == ABS_Y || ev.code == ABS_MT_POSITION_Y)
            {
                t->y = map_axis(ev.value, t->min_y, t->max_y, g.height - 1);
                t->have_y = 1;
                t->fresh_y = 1;
                if (t->down && t->press_pending && !t->seen_y)
                {
                    t->press_y = t->y;
                    t->seen_y = 1;
                    if (t->seen_x)
                    {
                        t->press_pending = 0;
                    }
                }
            }
            else if (ev.code == ABS_MT_TRACKING_ID)
            {
                if (ev.value >= 0)
                {
                    if (!t->down)
                    {
                        touch_begin(t);
                    }
                }
                else if (t->down)
                {
                    touch_end(t);
                }
            }
        }
        else if (ev.type == EV_KEY && (ev.code == BTN_TOUCH || ev.code == BTN_LEFT))
        {
            if (ev.value != 0)
            {
                if (!t->down)
                {
                    touch_begin(t);
                }
            }
            else if (t->down)
            {
                touch_end(t);
            }
        }
    }
}

static int button_at(int x, int y)
{
    if (g.state == STATE_WON)
    {
        if (point_in_rect(x, y, win_btn_x(), win_restart_y(), win_btn_w(), SIDE_BTN_H))
        {
            return BTN_WIN_RESTART;
        }
        if (point_in_rect(x, y, win_btn_x(), win_exit_y(), win_btn_w(), SIDE_BTN_H))
        {
            return BTN_WIN_EXIT;
        }
        return BTN_NONE;
    }
    if (point_in_rect(x, y, SIDE_BTN_X, btn_restart_y(), SIDE_BTN_W, SIDE_BTN_H))
    {
        return BTN_RESTART;
    }
    if (g.undo_count > 0 && point_in_rect(x, y, SIDE_BTN_X, btn_undo_y(), SIDE_BTN_W, SIDE_BTN_H))
    {
        return BTN_UNDO;
    }
    if (point_in_rect(x, y, SIDE_BTN_X, btn_exit_y(), SIDE_BTN_W, SIDE_BTN_H))
    {
        return BTN_EXIT;
    }
    return BTN_NONE;
}

static int board_cell_at(int x, int y, int *col, int *row)
{
    if (x < BOARD_X || x >= BOARD_X + BOARD_W ||
        y < BOARD_Y || y >= BOARD_Y + BOARD_H)
    {
        return 0;
    }
    *col = (x - BOARD_X) / CELL;
    *row = (y - BOARD_Y) / CELL;
    return 1;
}

static void handle_press(const touch_state_t *t)
{
    int x = t->press_x;
    int y = t->press_y;

    g.pressed_button = button_at(x, y);
    if (g.pressed_button != BTN_NONE)
    {
        g.drag_piece = -1;
        return;
    }

    if (g.state != STATE_PLAYING)
    {
        g.drag_piece = -1;
        return;
    }

    int col = 0;
    int row = 0;
    if (board_cell_at(x, y, &col, &row))
    {
        int idx = piece_at_cell(col, row);
        g.drag_piece = idx;
        if (idx >= 0)
        {
            g.selected = idx;
            sfx_play(SFX_SELECT);
        }
    }
    else
    {
        g.drag_piece = -1;
    }
}

static void activate_button(int btn)
{
    if (btn == BTN_RESTART || btn == BTN_WIN_RESTART)
    {
        sfx_play(SFX_CLICK);
        game_reset();
    }
    else if (btn == BTN_UNDO)
    {
        if (undo_move())
        {
            sfx_play(SFX_UNDO);
        }
    }
    else if (btn == BTN_EXIT || btn == BTN_WIN_EXIT)
    {
        sfx_play(SFX_CLICK);
        AppTask_BackgroundNow();
    }
}

static void handle_release(const touch_state_t *t)
{
    int rx = t->x;
    int ry = t->y;
    int sx = t->press_x;
    int sy = t->press_y;

    if (g.pressed_button != BTN_NONE)
    {
        int btn = g.pressed_button;
        g.pressed_button = BTN_NONE;
        if (button_at(rx, ry) == btn)
        {
            activate_button(btn);
        }
        g.drag_piece = -1;
        return;
    }

    if (g.state != STATE_PLAYING)
    {
        g.drag_piece = -1;
        return;
    }

    int dx = rx - sx;
    int dy = ry - sy;
    int adx = abs(dx);
    int ady = abs(dy);

    int col = 0;
    int row = 0;
    int on_board = board_cell_at(sx, sy, &col, &row);

    if (on_board)
    {
        if (adx >= SWIPE_MIN || ady >= SWIPE_MIN)
        {
            int idx = g.drag_piece;
            if (idx >= 0)
            {
                int dc = 0;
                int dr = 0;
                if (adx >= ady)
                {
                    dc = (dx > 0) ? 1 : -1;
                }
                else
                {
                    dr = (dy > 0) ? 1 : -1;
                }
                move_piece(idx, dc, dr);
            }
        }
        else
        {
            int idx = g.drag_piece;
            if (idx >= 0)
            {
                g.selected = idx;
            }
            else if (g.selected >= 0)
            {
                int dir = move_dir_for_cell(g.selected, col, row);
                if (dir >= 0)
                {
                    move_piece(g.selected, DIR_DC[dir], DIR_DR[dir]);
                }
                else
                {
                    g.selected = -1;
                }
            }
        }
    }
    else
    {
        if (adx < SWIPE_MIN && ady < SWIPE_MIN)
        {
            g.selected = -1;
        }
    }

    g.drag_piece = -1;
}

static void on_signal(int sig)
{
    (void)sig;
    g_running = 0;
}

int hrd_run(void)
{
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    g_running = 1;

    if (graph_init("/dev/fb0") != 0)
    {
        fprintf(stderr, "华容道：初始化帧缓冲失败\n");
        return -1;
    }
    if (graph_enable_double_buffer() != 0)
    {
        fprintf(stderr, "华容道：初始化离屏绘制缓冲失败\n");
        graph_exit();
        return -1;
    }

    memset(&g, 0, sizeof(g));
    g.width = graph_width();
    g.height = graph_height();
    game_reset();

    touch_state_t touch;
    if (touch_open(&touch, g.width, g.height) != 0)
    {
        fprintf(stderr, "华容道：打开触摸屏失败\n");
        graph_exit();
        return -1;
    }

    if (sfx_init() != 0)
    {
        fprintf(stderr, "华容道：音效不可用，继续运行\n");
    }

    int dirty = 1;
    int last_second = -1;
    int result = 0;

    while (g_running)
    {
        touch.pressed = 0;
        touch.released = 0;
        touch_poll(&touch);

        if(touch.released && touch.press_y >= g.height - 90 &&
           touch.y <= touch.press_y - 90)
        {
            AppTask_BackgroundNow();
            dirty = 1;
            continue;
        }

        if (touch.pressed)
        {
            handle_press(&touch);
            dirty = 1;
        }
        if (touch.released)
        {
            handle_release(&touch);
            dirty = 1;
        }

        int sec = (int)current_elapsed();
        if (sec != last_second)
        {
            last_second = sec;
            dirty = 1;
        }

        if (dirty)
        {
            render(&touch);
            if (graph_present() != 0)
            {
                fprintf(stderr, "华容道：提交画面失败\n");
                result = -1;
                break;
            }
            dirty = 0;
        }

        struct timespec delay = { 0, 20000000L };
        nanosleep(&delay, NULL);
    }

    if (touch.fd >= 0)
    {
        close(touch.fd);
    }
    sfx_shutdown();
    graph_exit();
    return result;
}

#ifdef HRD_STANDALONE
int main(void)
{
    return hrd_run();
}
#endif
