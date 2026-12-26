#include "../inc/graph.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>
#include <math.h>

static uint32_t *g_fb = NULL;
static uint32_t *g_front_fb = NULL;
static uint32_t *g_back_buffer = NULL;
static int g_width = 0;
static int g_height = 0;
static int g_stride = 0;       /* 每行像素数（可能大于宽度） */
static int g_front_stride = 0;
static int g_fd = -1;
static size_t g_mmap_size = 0;

int graph_width(void)
{
    return g_width;
}

int graph_height(void)
{
    return g_height;
}

int graph_ready(void)
{
    return g_fb != NULL;
}

uint32_t *graph_buffer(void)
{
    return g_fb;
}

int graph_stride(void)
{
    return g_stride;
}

int graph_init(const char *fb_path)
{
    const char *path = fb_path ? fb_path : "/dev/fb0";
    struct fb_var_screeninfo var;
    struct fb_fix_screeninfo fix;
    int width = GRAPH_WIDTH;
    int height = GRAPH_HEIGHT;
    int stride = GRAPH_WIDTH;

    graph_exit();

    int fd = open(path, O_RDWR);
    if (fd < 0)
    {
        perror("open framebuffer");
        return -1;
    }

    if (ioctl(fd, FBIOGET_VSCREENINFO, &var) == 0)
    {
        if (var.xres > 0 && var.yres > 0)
        {
            width = (int)var.xres;
            height = (int)var.yres;
            stride = width;
        }
        if (var.bits_per_pixel != 32)
        {
            fprintf(stderr, "graph: only 32bpp framebuffer is supported (got %u)\n",
                    var.bits_per_pixel);
            close(fd);
            return -1;
        }
    }

    if (ioctl(fd, FBIOGET_FSCREENINFO, &fix) == 0 && fix.line_length > 0)
    {
        int line_pixels = (int)(fix.line_length / sizeof(uint32_t));
        if (line_pixels >= width)
        {
            stride = line_pixels;
        }
    }

    size_t size = (size_t)stride * (size_t)height * sizeof(uint32_t);
    uint32_t *fb = (uint32_t *)mmap(NULL, size, PROT_READ | PROT_WRITE,
                                    MAP_SHARED, fd, 0);
    if (fb == MAP_FAILED)
    {
        perror("mmap framebuffer");
        close(fd);
        return -1;
    }

    g_fb = fb;
    g_front_fb = fb;
    g_width = width;
    g_height = height;
    g_stride = stride;
    g_front_stride = stride;
    g_fd = fd;
    g_mmap_size = size;
    return 0;
}

int graph_init_buffer(uint32_t *buffer, int width, int height)
{
    if (!buffer || width <= 0 || height <= 0)
    {
        return -1;
    }

    graph_exit();
    g_fb = buffer;
    g_width = width;
    g_height = height;
    g_stride = width;
    return 0;
}

int graph_enable_double_buffer(void)
{
    if (!g_front_fb || g_fd < 0 || g_fb != g_front_fb)
    {
        return -1;
    }
    if (g_back_buffer)
    {
        return 0;
    }

    uint32_t *buffer = (uint32_t *)calloc((size_t)g_height,
                                           (size_t)g_width * sizeof(*buffer));
    if (!buffer)
    {
        perror("allocate framebuffer back buffer");
        return -1;
    }

    for (int y = 0; y < g_height; y++)
    {
        memcpy(buffer + (size_t)y * g_width,
               g_front_fb + (size_t)y * g_front_stride,
               (size_t)g_width * sizeof(*buffer));
    }

    g_back_buffer = buffer;
    g_fb = buffer;
    g_stride = g_width;
    return 0;
}

int graph_present(void)
{
    if (!g_front_fb || !g_back_buffer || g_fb != g_back_buffer)
    {
        return -1;
    }

    for (int y = 0; y < g_height; y++)
    {
        memcpy(g_front_fb + (size_t)y * g_front_stride,
               g_back_buffer + (size_t)y * g_width,
               (size_t)g_width * sizeof(*g_back_buffer));
    }
    return 0;
}

void graph_exit(void)
{
    free(g_back_buffer);
    g_back_buffer = NULL;

    if (g_fd >= 0 && g_front_fb)
    {
        munmap(g_front_fb, g_mmap_size);
    }
    if (g_fd >= 0)
    {
        close(g_fd);
    }
    g_fb = NULL;
    g_front_fb = NULL;
    g_fd = -1;
    g_width = 0;
    g_height = 0;
    g_stride = 0;
    g_front_stride = 0;
    g_mmap_size = 0;
}

void graph_clear(uint32_t color)
{
    if (!g_fb)
    {
        return;
    }
    for (int y = 0; y < g_height; y++)
    {
        uint32_t *row = g_fb + (size_t)y * g_stride;
        for (int x = 0; x < g_width; x++)
        {
            row[x] = color;
        }
    }
}

void graph_pixel(int x, int y, uint32_t color)
{
    if (!g_fb || (unsigned int)x >= (unsigned int)g_width ||
        (unsigned int)y >= (unsigned int)g_height)
    {
        return;
    }
    g_fb[(size_t)y * g_stride + x] = color;
}

uint32_t graph_get_pixel(int x, int y)
{
    if (!g_fb || (unsigned int)x >= (unsigned int)g_width ||
        (unsigned int)y >= (unsigned int)g_height)
    {
        return 0;
    }
    return g_fb[(size_t)y * g_stride + x];
}

void graph_hline(int x0, int x1, int y, uint32_t color)
{
    if (!g_fb || y < 0 || y >= g_height)
    {
        return;
    }
    if (x0 > x1)
    {
        int t = x0;
        x0 = x1;
        x1 = t;
    }
    if (x1 < 0 || x0 >= g_width)
    {
        return;
    }
    if (x0 < 0)
    {
        x0 = 0;
    }
    if (x1 >= g_width)
    {
        x1 = g_width - 1;
    }
    uint32_t *row = g_fb + (size_t)y * g_stride;
    for (int x = x0; x <= x1; x++)
    {
        row[x] = color;
    }
}

void graph_vline(int x, int y0, int y1, uint32_t color)
{
    if (!g_fb || x < 0 || x >= g_width)
    {
        return;
    }
    if (y0 > y1)
    {
        int t = y0;
        y0 = y1;
        y1 = t;
    }
    if (y1 < 0 || y0 >= g_height)
    {
        return;
    }
    if (y0 < 0)
    {
        y0 = 0;
    }
    if (y1 >= g_height)
    {
        y1 = g_height - 1;
    }
    for (int y = y0; y <= y1; y++)
    {
        g_fb[(size_t)y * g_stride + x] = color;
    }
}

void graph_line(int x0, int y0, int x1, int y1, uint32_t color)
{
    if (!g_fb)
    {
        return;
    }

    int dx = abs(x1 - x0);
    int dy = abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    for (;;)
    {
        graph_pixel(x0, y0, color);
        if (x0 == x1 && y0 == y1)
        {
            break;
        }
        int e2 = 2 * err;
        if (e2 > -dy)
        {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

void graph_line_thick(int x0, int y0, int x1, int y1, int thickness, uint32_t color)
{
    if (!g_fb || thickness <= 0)
    {
        return;
    }
    if (thickness == 1)
    {
        graph_line(x0, y0, x1, y1, color);
        return;
    }

    int radius = thickness / 2;
    int dx = abs(x1 - x0);
    int dy = abs(y1 - y0);
    int sx = (x0 < x1) ? 1 : -1;
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx - dy;

    for (;;)
    {
        graph_circle(x0, y0, radius, color);
        if (x0 == x1 && y0 == y1)
        {
            break;
        }
        int e2 = 2 * err;
        if (e2 > -dy)
        {
            err -= dy;
            x0 += sx;
        }
        if (e2 < dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

void graph_rect(int x, int y, int w, int h, uint32_t color)
{
    if (!g_fb || w <= 0 || h <= 0)
    {
        return;
    }

    int y0 = y;
    int y1 = y + h - 1;
    if (y0 < 0)
    {
        y0 = 0;
    }
    if (y1 >= g_height)
    {
        y1 = g_height - 1;
    }
    for (int yy = y0; yy <= y1; yy++)
    {
        graph_hline(x, x + w - 1, yy, color);
    }
}

void graph_rect_outline(int x, int y, int w, int h, int thickness, uint32_t color)
{
    if (!g_fb || w <= 0 || h <= 0 || thickness <= 0)
    {
        return;
    }

    int max_t = (w < h) ? w : h;
    if (thickness >= max_t)
    {
        graph_rect(x, y, w, h, color);
        return;
    }

    graph_rect(x, y, w, thickness, color);
    graph_rect(x, y + h - thickness, w, thickness, color);
    graph_rect(x, y + thickness, thickness, h - 2 * thickness, color);
    graph_rect(x + w - thickness, y + thickness, thickness, h - 2 * thickness, color);
}

static void circle_plot_points(int cx, int cy, int x, int y, uint32_t color)
{
    graph_pixel(cx + x, cy + y, color);
    graph_pixel(cx - x, cy + y, color);
    graph_pixel(cx + x, cy - y, color);
    graph_pixel(cx - x, cy - y, color);
    graph_pixel(cx + y, cy + x, color);
    graph_pixel(cx - y, cy + x, color);
    graph_pixel(cx + y, cy - x, color);
    graph_pixel(cx - y, cy - x, color);
}

void graph_circle(int cx, int cy, int r, uint32_t color)
{
    if (!g_fb || r < 0)
    {
        return;
    }

    int x = 0;
    int y = r;
    int d = 1 - r;
    while (x <= y)
    {
        graph_hline(cx - y, cx + y, cy + x, color);
        graph_hline(cx - y, cx + y, cy - x, color);
        graph_hline(cx - x, cx + x, cy + y, color);
        graph_hline(cx - x, cx + x, cy - y, color);

        if (d < 0)
        {
            d += 2 * x + 3;
        }
        else
        {
            d += 2 * (x - y) + 5;
            y--;
        }
        x++;
    }
}

void graph_circle_outline(int cx, int cy, int r, int thickness, uint32_t color)
{
    if (!g_fb || r < 0 || thickness <= 0)
    {
        return;
    }
    if (thickness > r)
    {
        thickness = r;
    }
    if (thickness == 0)
    {
        graph_pixel(cx, cy, color);
        return;
    }

    for (int i = 0; i < thickness; i++)
    {
        int rr = r - i;
        int x = 0;
        int y = rr;
        int d = 1 - rr;
        while (x <= y)
        {
            circle_plot_points(cx, cy, x, y, color);
            if (d < 0)
            {
                d += 2 * x + 3;
            }
            else
            {
                d += 2 * (x - y) + 5;
                y--;
            }
            x++;
        }
    }
}

static int ellipse_half_width(int rx, int ry, int y)
{
    if (ry <= 0)
    {
        return 0;
    }
    double t = (double)y / (double)ry;
    double v = 1.0 - t * t;
    if (v < 0.0)
    {
        v = 0.0;
    }
    return (int)((double)rx * sqrt(v) + 0.5);
}

void graph_ellipse(int cx, int cy, int rx, int ry, uint32_t color)
{
    if (!g_fb || rx < 0 || ry < 0)
    {
        return;
    }
    if (rx == 0 && ry == 0)
    {
        graph_pixel(cx, cy, color);
        return;
    }
    if (rx == 0)
    {
        graph_vline(cx, cy - ry, cy + ry, color);
        return;
    }
    if (ry == 0)
    {
        graph_hline(cx - rx, cx + rx, cy, color);
        return;
    }

    for (int y = -ry; y <= ry; y++)
    {
        int x = ellipse_half_width(rx, ry, y);
        graph_hline(cx - x, cx + x, cy + y, color);
    }
}

void graph_ellipse_outline(int cx, int cy, int rx, int ry, int thickness, uint32_t color)
{
    if (!g_fb || rx < 0 || ry < 0 || thickness <= 0)
    {
        return;
    }
    if (rx == 0 || ry == 0 || thickness >= rx || thickness >= ry)
    {
        /* 退化或边框过厚时直接填充更稳定 */
        graph_ellipse(cx, cy, rx, ry, color);
        return;
    }

    int irx = rx - thickness;
    int iry = ry - thickness;
    for (int y = -ry; y <= ry; y++)
    {
        int outer = ellipse_half_width(rx, ry, y);
        int inner = -1;
        if (abs(y) <= iry)
        {
            inner = ellipse_half_width(irx, iry, y);
        }
        if (inner < 0)
        {
            graph_hline(cx - outer, cx + outer, cy + y, color);
        }
        else
        {
            graph_hline(cx - outer, cx - inner, cy + y, color);
            graph_hline(cx + inner, cx + outer, cy + y, color);
        }
    }
}

void graph_triangle(int x0, int y0, int x1, int y1, int x2, int y2, uint32_t color)
{
    graph_point_t pts[3] = {
        { x0, y0 },
        { x1, y1 },
        { x2, y2 },
    };
    graph_polygon(pts, 3, color);
}

void graph_triangle_outline(int x0, int y0, int x1, int y1, int x2, int y2,
                            int thickness, uint32_t color)
{
    graph_line_thick(x0, y0, x1, y1, thickness, color);
    graph_line_thick(x1, y1, x2, y2, thickness, color);
    graph_line_thick(x2, y2, x0, y0, thickness, color);
}

void graph_polygon_outline(const graph_point_t *pts, int n, int thickness, uint32_t color)
{
    if (!g_fb || !pts || n < 2 || thickness <= 0)
    {
        return;
    }
    for (int i = 0; i < n; i++)
    {
        int j = (i + 1) % n;
        graph_line_thick(pts[i].x, pts[i].y, pts[j].x, pts[j].y, thickness, color);
    }
}

void graph_polygon(const graph_point_t *pts, int n, uint32_t color)
{
    if (!g_fb || !pts || n < 3)
    {
        return;
    }

    int min_y = pts[0].y;
    int max_y = pts[0].y;
    for (int i = 1; i < n; i++)
    {
        if (pts[i].y < min_y)
        {
            min_y = pts[i].y;
        }
        if (pts[i].y > max_y)
        {
            max_y = pts[i].y;
        }
    }
    if (min_y < 0)
    {
        min_y = 0;
    }
    if (max_y >= g_height)
    {
        max_y = g_height - 1;
    }
    if (min_y > max_y)
    {
        return;
    }

    double *xs = (double *)malloc(sizeof(double) * (size_t)n);
    if (!xs)
    {
        return;
    }

    for (int y = min_y; y <= max_y; y++)
    {
        int count = 0;
        for (int i = 0; i < n; i++)
        {
            int j = (i + 1) % n;
            int y0 = pts[i].y;
            int y1 = pts[j].y;
            if ((y0 <= y && y1 > y) || (y1 <= y && y0 > y))
            {
                double x0 = pts[i].x;
                double x1 = pts[j].x;
                double x = x0 + (double)(y - y0) * (x1 - x0) / (double)(y1 - y0);
                xs[count++] = x;
            }
        }
        /* 插入排序交点 */
        for (int i = 1; i < count; i++)
        {
            double v = xs[i];
            int j = i - 1;
            while (j >= 0 && xs[j] > v)
            {
                xs[j + 1] = xs[j];
                j--;
            }
            xs[j + 1] = v;
        }
        for (int i = 0; i + 1 < count; i += 2)
        {
            int x0 = (int)(xs[i] + 0.5);
            int x1 = (int)(xs[i + 1] + 0.5);
            graph_hline(x0, x1, y, color);
        }
    }

    free(xs);
}

/* 计算圆角矩形某一行的水平范围，返回 1 表示有效 */
static int round_rect_span(int x, int y, int w, int h, int r, int row,
                           int *out_x0, int *out_x1)
{
    if (w <= 0 || h <= 0 || row < y || row >= y + h)
    {
        return 0;
    }
    if (r > w / 2)
    {
        r = w / 2;
    }
    if (r > h / 2)
    {
        r = h / 2;
    }
    if (r < 0)
    {
        r = 0;
    }

    int min_x = x + w;
    int max_x = x - 1;

    /* 中间竖直条：x+r .. x+w-1-r，覆盖全部行 */
    int cx0 = x + r;
    int cx1 = x + w - 1 - r;
    if (cx0 <= cx1)
    {
        if (cx0 < min_x)
        {
            min_x = cx0;
        }
        if (cx1 > max_x)
        {
            max_x = cx1;
        }
    }

    /* 中间水平条：覆盖中间行 */
    if (row >= y + r && row <= y + h - 1 - r)
    {
        if (x < min_x)
        {
            min_x = x;
        }
        if (x + w - 1 > max_x)
        {
            max_x = x + w - 1;
        }
    }

    /* 四个角的圆 */
    int cxs[2] = { x + r, x + w - 1 - r };
    int cys[2] = { y + r, y + h - 1 - r };
    for (int i = 0; i < 2; i++)
    {
        for (int j = 0; j < 2; j++)
        {
            double dy = (double)(row - cys[j]);
            if (fabs(dy) <= (double)r)
            {
                double ext_d = sqrt((double)r * (double)r - dy * dy);
                int ext = (int)(ext_d + 0.5);
                int lx = cxs[i] - ext;
                int rx = cxs[i] + ext;
                if (lx < min_x)
                {
                    min_x = lx;
                }
                if (rx > max_x)
                {
                    max_x = rx;
                }
            }
        }
    }

    if (min_x > max_x)
    {
        return 0;
    }
    *out_x0 = min_x;
    *out_x1 = max_x;
    return 1;
}

void graph_round_rect(int x, int y, int w, int h, int r, uint32_t color)
{
    if (!g_fb || w <= 0 || h <= 0)
    {
        return;
    }
    if (r <= 0)
    {
        graph_rect(x, y, w, h, color);
        return;
    }

    for (int row = y; row < y + h; row++)
    {
        int x0, x1;
        if (round_rect_span(x, y, w, h, r, row, &x0, &x1))
        {
            graph_hline(x0, x1, row, color);
        }
    }
}

void graph_round_rect_outline(int x, int y, int w, int h, int r,
                              int thickness, uint32_t color)
{
    if (!g_fb || w <= 0 || h <= 0 || thickness <= 0)
    {
        return;
    }
    if (r < 0)
    {
        r = 0;
    }

    int iw = w - 2 * thickness;
    int ih = h - 2 * thickness;
    int ir = r - thickness;
    if (ir < 0)
    {
        ir = 0;
    }

    for (int row = y; row < y + h; row++)
    {
        int ox0, ox1;
        if (!round_rect_span(x, y, w, h, r, row, &ox0, &ox1))
        {
            continue;
        }

        int ix0, ix1;
        if (iw > 0 && ih > 0 &&
            round_rect_span(x + thickness, y + thickness, iw, ih, ir, row, &ix0, &ix1))
        {
            graph_hline(ox0, ix0 - 1, row, color);
            graph_hline(ix1 + 1, ox1, row, color);
        }
        else
        {
            graph_hline(ox0, ox1, row, color);
        }
    }
}
