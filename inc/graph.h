#ifndef GRAPH_H
#define GRAPH_H

#include <stdint.h>

/* 默认屏幕分辨率（GEC6818 / ARM Linux 800x480） */
#define GRAPH_WIDTH  800
#define GRAPH_HEIGHT 480

/* 32bpp 帧缓冲颜色格式：0x00RRGGBB */
#define GRAPH_RGB(r, g, b) \
    (((uint32_t)(r) << 16) | ((uint32_t)(g) << 8) | (uint32_t)(b))

typedef struct
{
    int x;
    int y;
} graph_point_t;

/* 初始化 / 释放 */
int graph_init(const char *fb_path);            /* 打开 /dev/fb0 并映射，失败返回 -1 */
int graph_init_buffer(uint32_t *buffer, int width, int height); /* 直接绘制到内存 */
int graph_enable_double_buffer(void);             /* 启用离屏绘制 */
int graph_present(void);                         /* 将完整画面提交到帧缓冲 */
void graph_exit(void);

/* 基础信息 */
int graph_width(void);
int graph_height(void);
int graph_ready(void);
uint32_t *graph_buffer(void);
int graph_stride(void);

/* 基础操作 */
void graph_clear(uint32_t color);
void graph_pixel(int x, int y, uint32_t color);
uint32_t graph_get_pixel(int x, int y);
void graph_hline(int x0, int x1, int y, uint32_t color);
void graph_vline(int x, int y0, int y1, uint32_t color);

/* 直线 */
void graph_line(int x0, int y0, int x1, int y1, uint32_t color);
void graph_line_thick(int x0, int y0, int x1, int y1, int thickness, uint32_t color);

/* 矩形 */
void graph_rect(int x, int y, int w, int h, uint32_t color);                      /* 填充 */
void graph_rect_outline(int x, int y, int w, int h, int thickness, uint32_t color);

/* 圆 */
void graph_circle(int cx, int cy, int r, uint32_t color);                         /* 填充 */
void graph_circle_outline(int cx, int cy, int r, int thickness, uint32_t color);

/* 椭圆 */
void graph_ellipse(int cx, int cy, int rx, int ry, uint32_t color);               /* 填充 */
void graph_ellipse_outline(int cx, int cy, int rx, int ry, int thickness, uint32_t color);

/* 三角形与多边形 */
void graph_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color);
void graph_triangle_outline(int x0, int y0, int x1, int y1, int x2, int y2,
                            int thickness, uint32_t color);
void graph_polygon(const graph_point_t *pts, int n, uint32_t color);
void graph_polygon_outline(const graph_point_t *pts, int n, int thickness, uint32_t color);

/* 圆角矩形 */
void graph_round_rect(int x, int y, int w, int h, int r, uint32_t color);         /* 填充 */
void graph_round_rect_outline(int x, int y, int w, int h, int r,
                              int thickness, uint32_t color);

#endif /* GRAPH_H */
