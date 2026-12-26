#include "main.h"
#include <string.h>
#include "draw.h"

//软件后备缓冲：先画到这里，再整体或按区域刷新到帧缓冲
static int draw_buf[DRAW_W * DRAW_H];

//字库数据（font16.bin）：ASCII 8x16 + 汉字 16x16 + GBK 索引
static unsigned char *font_buf = NULL;
static int font_cn_count = 0;
static int font_gbk_count = 0;
static unsigned int font_cn_offset = 0;
static unsigned int font_gbk_offset = 0;
static unsigned int font_ascii_offset = 0;
static int font_tried = 0;

typedef struct
{
    int consumed;    //本字符占用字节数
    int width;       //未缩放宽度（8 或 16）
    int type;        //0 ASCII，1 汉字点阵，2 未知字符（画 ?）
    int index;       //汉字记录下标或 ASCII 码
} DrawGlyph;

static unsigned int draw_u16(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int draw_u32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

int Draw_LoadFont(const char *path)
{
    int fd;
    struct stat st;
    unsigned char *buf;
    ssize_t got;
    unsigned int total;

    if(font_buf != NULL)
    {
        return 0;
    }
    font_tried = 1;

    fd = open(path,O_RDONLY);
    if(fd == -1)
    {
        printf("打开字库文件失败了: %s\n",path);
        return -1;
    }
    if(fstat(fd,&st) != 0 || st.st_size < 32)
    {
        close(fd);
        printf("字库文件大小异常: %s\n",path);
        return -1;
    }
    total = (unsigned int)st.st_size;
    buf = (unsigned char *)malloc(total);
    if(buf == NULL)
    {
        close(fd);
        printf("字库内存分配失败\n");
        return -1;
    }
    got = read(fd,buf,total);
    close(fd);
    if(got != (ssize_t)total || memcmp(buf,"F16B",4) != 0 || draw_u16(buf + 4) != 1)
    {
        free(buf);
        printf("字库文件格式不正确: %s\n",path);
        return -1;
    }

    font_cn_count = (int)draw_u32(buf + 8);
    font_gbk_count = (int)draw_u32(buf + 12);
    font_cn_offset = draw_u32(buf + 16);
    font_gbk_offset = draw_u32(buf + 20);
    font_ascii_offset = draw_u32(buf + 24);
    if(font_cn_offset < 32 || font_gbk_offset < font_cn_offset ||
       font_ascii_offset < 32 ||
       font_ascii_offset + 95 * 16 > total ||
       font_cn_offset + (unsigned int)font_cn_count * 34 > total ||
       font_gbk_offset + (unsigned int)font_gbk_count * 4 > total)
    {
        free(buf);
        printf("字库索引越界: %s\n",path);
        return -1;
    }
    font_buf = buf;
    printf("字库加载成功：汉字 %d 个，GBK 索引 %d 条\n",font_cn_count,font_gbk_count);
    return 0;
}

static void draw_ensure_font(void)
{
    if(font_buf == NULL && font_tried == 0)
    {
        Draw_LoadFont(DRAW_FONT_DEFAULT);
    }
}

static int draw_find_unicode(unsigned int cp)
{
    int lo = 0;
    int hi = font_cn_count - 1;
    while(lo <= hi)
    {
        int mid = (lo + hi) / 2;
        unsigned int v = draw_u16(font_buf + font_cn_offset + (unsigned int)mid * 34);
        if(v == cp)
        {
            return mid;
        }
        if(v < cp)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }
    return -1;
}

static int draw_find_gbk(unsigned int gbk_code)
{
    int lo = 0;
    int hi = font_gbk_count - 1;
    while(lo <= hi)
    {
        int mid = (lo + hi) / 2;
        const unsigned char *p = font_buf + font_gbk_offset + (unsigned int)mid * 4;
        unsigned int code = draw_u16(p);
        if(code == gbk_code)
        {
            return (int)draw_u16(p + 2);
        }
        if(code < gbk_code)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }
    return -1;
}

static int draw_utf8_cont(unsigned char c)
{
    return (c & 0xC0) == 0x80;
}

//解析一个字符：优先按 UTF-8 解码，失败再按 GBK 双字节解码
static int draw_next_glyph(const unsigned char *s,DrawGlyph *g)
{
    unsigned char b = s[0];
    unsigned int cp = 0;
    int consumed = 0;
    int idx;

    if(b == 0)
    {
        return 0;
    }
    if(b < 0x80)
    {
        g->consumed = 1;
        g->width = 8;
        g->type = 0;
        g->index = (b >= 32 && b <= 126) ? (int)b : '?';
        return 1;
    }

    //UTF-8: 2字节（C0/C1 为非法过长编码，交给 GBK 逻辑处理）
    if(b >= 0xC2 && (b & 0xE0) == 0xC0 && s[1] != 0 && draw_utf8_cont(s[1]))
    {
        cp = ((unsigned int)(b & 0x1F) << 6) | (unsigned int)(s[1] & 0x3F);
        consumed = 2;
    }
    //UTF-8: 3字节
    else if((b & 0xF0) == 0xE0 && s[1] != 0 && s[2] != 0 &&
            draw_utf8_cont(s[1]) && draw_utf8_cont(s[2]))
    {
        cp = ((unsigned int)(b & 0x0F) << 12) |
             ((unsigned int)(s[1] & 0x3F) << 6) |
             (unsigned int)(s[2] & 0x3F);
        consumed = 3;
    }
    //UTF-8: 4字节（BMP 字库无对应字形，按未知处理）
    else if((b & 0xF8) == 0xF0 && s[1] != 0 && s[2] != 0 && s[3] != 0 &&
            draw_utf8_cont(s[1]) && draw_utf8_cont(s[2]) && draw_utf8_cont(s[3]))
    {
        cp = 0x10000;
        consumed = 4;
    }

    if(consumed > 0)
    {
        if(cp <= 0xFFFF)
        {
            idx = draw_find_unicode(cp);
            if(idx >= 0)
            {
                g->consumed = consumed;
                g->width = 16;
                g->type = 1;
                g->index = idx;
                return 1;
            }
        }
        //有些 GBK 汉字的两字节恰好也是合法 UTF-8（如“一” D2 BB），
        //若按 UTF-8 找不到字形，再按 GBK 试一次
        if(consumed == 2 && b >= 0x81 && b <= 0xFE)
        {
            unsigned char b2 = s[1];
            if(b2 >= 0x40 && b2 <= 0xFE && b2 != 0x7F)
            {
                idx = draw_find_gbk(((unsigned int)b << 8) | b2);
                if(idx >= 0 && idx < font_cn_count)
                {
                    g->consumed = 2;
                    g->width = 16;
                    g->type = 1;
                    g->index = idx;
                    return 1;
                }
            }
        }
        g->consumed = consumed;
        g->width = 8;
        g->type = 2;
        g->index = '?';
        return 1;
    }

    //GBK 双字节
    if(b >= 0x81 && b <= 0xFE && s[1] != 0)
    {
        unsigned char b2 = s[1];
        if(b2 >= 0x40 && b2 <= 0xFE && b2 != 0x7F)
        {
            unsigned int gbk_code = ((unsigned int)b << 8) | b2;
            idx = draw_find_gbk(gbk_code);
            if(idx >= 0 && idx < font_cn_count)
            {
                g->consumed = 2;
                g->width = 16;
                g->type = 1;
                g->index = idx;
                return 1;
            }
        }
    }

    //无法识别的字节：吃掉 1 字节显示 ?
    g->consumed = 1;
    g->width = 8;
    g->type = 2;
    g->index = '?';
    return 1;
}

int *Draw_Buffer(void)
{
    return draw_buf;
}

void Draw_Clear(int color)
{
    for(int i = 0; i < DRAW_W * DRAW_H; i++)
    {
        draw_buf[i] = color;
    }
}

void Draw_Pixel(int x,int y,int color)
{
    if(x < 0 || x >= DRAW_W || y < 0 || y >= DRAW_H)
    {
        return;
    }
    draw_buf[y * DRAW_W + x] = color;
}

void Draw_Rect(int x,int y,int w,int h,int color)
{
    if(x < 0)
    {
        w += x;
        x = 0;
    }
    if(y < 0)
    {
        h += y;
        y = 0;
    }
    if(x + w > DRAW_W)
    {
        w = DRAW_W - x;
    }
    if(y + h > DRAW_H)
    {
        h = DRAW_H - y;
    }
    if(w <= 0 || h <= 0)
    {
        return;
    }
    for(int yy = y; yy < y + h; yy++)
    {
        int *row = draw_buf + yy * DRAW_W;
        for(int xx = x; xx < x + w; xx++)
        {
            row[xx] = color;
        }
    }
}

void Draw_Outline(int x,int y,int w,int h,int thickness,int color)
{
    if(thickness < 1)
    {
        thickness = 1;
    }
    Draw_Rect(x,y,w,thickness,color);
    Draw_Rect(x,y + h - thickness,w,thickness,color);
    Draw_Rect(x,y,thickness,h,color);
    Draw_Rect(x + w - thickness,y,thickness,h,color);
}

int Draw_TextWidth(const char *text,int scale)
{
    const unsigned char *p = (const unsigned char *)text;
    DrawGlyph g;
    int w = 0;

    if(scale < 1)
    {
        scale = 1;
    }
    draw_ensure_font();
    while(draw_next_glyph(p,&g))
    {
        p += g.consumed;
        w += g.width * scale;
    }
    return w;
}

//画 ASCII 8x16 字符
static void draw_ascii_glyph(int x,int y,unsigned char ch,int scale,int color)
{
    unsigned char code = (ch >= 32 && ch <= 126) ? ch : (unsigned char)'?';
    const unsigned char *glyph = font_buf + font_ascii_offset + (unsigned int)(code - 32) * 16;
    for(int row = 0; row < 16; row++)
    {
        unsigned char bits = glyph[row];
        for(int col = 0; col < 8; col++)
        {
            if(bits & (0x80 >> col))
            {
                Draw_Rect(x + col * scale,y + row * scale,scale,scale,color);
            }
        }
    }
}

//画汉字 16x16 点阵
static void draw_hanzi_glyph(int x,int y,int index,int scale,int color)
{
    const unsigned char *glyph = font_buf + font_cn_offset + (unsigned int)index * 34 + 2;
    for(int row = 0; row < 16; row++)
    {
        unsigned int bits = ((unsigned int)glyph[row * 2] << 8) | glyph[row * 2 + 1];
        for(int col = 0; col < 16; col++)
        {
            if(bits & (0x8000 >> col))
            {
                Draw_Rect(x + col * scale,y + row * scale,scale,scale,color);
            }
        }
    }
}

void Draw_Text(int x,int y,const char *text,int scale,int color)
{
    const unsigned char *p = (const unsigned char *)text;
    DrawGlyph g;
    int pen_x = x;

    if(scale < 1)
    {
        scale = 1;
    }
    draw_ensure_font();
    if(font_buf == NULL)
    {
        return;
    }
    while(draw_next_glyph(p,&g))
    {
        p += g.consumed;
        if(g.type == 1)
        {
            draw_hanzi_glyph(pen_x,y,g.index,scale,color);
        }
        else
        {
            draw_ascii_glyph(pen_x,y,(unsigned char)g.index,scale,color);
        }
        pen_x += g.width * scale;
        if(pen_x >= DRAW_W)
        {
            break;
        }
    }
}

void Draw_TextRight(int right_x,int y,const char *text,int scale,int color)
{
    int w = Draw_TextWidth(text,scale);
    Draw_Text(right_x - w,y,text,scale,color);
}

void Draw_TextCenter(int cx,int y,const char *text,int scale,int color)
{
    int w = Draw_TextWidth(text,scale);
    Draw_Text(cx - w / 2,y,text,scale,color);
}

void Draw_Truncate(char *out,int out_size,const char *text,int max_width,int scale)
{
    const unsigned char *p = (const unsigned char *)text;
    DrawGlyph g;
    int used = 0;
    int width = 0;
    int dots_w;

    if(out_size <= 0)
    {
        return;
    }
    if(scale < 1)
    {
        scale = 1;
    }
    draw_ensure_font();
    out[0] = '\0';

    //先看原文是否放得下
    int full_w = Draw_TextWidth(text,scale);
    if(full_w <= max_width)
    {
        int len = strlen(text);
        if(len >= out_size)
        {
            len = out_size - 1;
        }
        memcpy(out,text,len);
        out[len] = '\0';
        return;
    }

    dots_w = 16 * scale;//两个 ASCII 点 ".."
    if(max_width < dots_w)
    {
        max_width = dots_w;
    }
    while(draw_next_glyph(p,&g))
    {
        int gw = g.width * scale;
        int need = used + g.consumed + 2 + 1;//预留 ".." 和结尾 0
        if(width + gw + dots_w > max_width)
        {
            break;
        }
        if(need > out_size)
        {
            break;
        }
        memcpy(out + used,p,g.consumed);
        used += g.consumed;
        width += gw;
        p += g.consumed;
    }
    if(used + 2 >= out_size)
    {
        used = (out_size >= 3) ? (out_size - 3) : 0;
    }
    out[used] = '.';
    out[used + 1] = '.';
    out[used + 2] = '\0';
}

void Draw_FormatTime(char *buf,int size,int seconds)
{
    if(seconds < 0)
    {
        seconds = 0;
    }
    int hours = seconds / 3600;
    int minutes = (seconds % 3600) / 60;
    int secs = seconds % 60;
    if(hours > 0)
    {
        snprintf(buf,size,"%d:%02d:%02d",hours,minutes,secs);
    }
    else
    {
        snprintf(buf,size,"%02d:%02d",minutes,secs);
    }
}

int Draw_BlitFull(void)
{
    int lcd_fd = open("/dev/fb0",O_RDWR);
    if(lcd_fd == -1)
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }
    int *addr = (int *)mmap(NULL,DRAW_W*DRAW_H*4,PROT_READ | PROT_WRITE,MAP_SHARED,lcd_fd,0);
    if(addr == MAP_FAILED)
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }
    memcpy(addr,draw_buf,(size_t)DRAW_W*DRAW_H*4);
    munmap(addr,DRAW_W*DRAW_H*4);
    close(lcd_fd);
    return 0;
}

int Draw_BlitRect(int x,int y,int w,int h)
{
    if(x < 0)
    {
        w += x;
        x = 0;
    }
    if(y < 0)
    {
        h += y;
        y = 0;
    }
    if(x + w > DRAW_W)
    {
        w = DRAW_W - x;
    }
    if(y + h > DRAW_H)
    {
        h = DRAW_H - y;
    }
    if(w <= 0 || h <= 0)
    {
        return 0;
    }

    int lcd_fd = open("/dev/fb0",O_RDWR);
    if(lcd_fd == -1)
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }
    int *addr = (int *)mmap(NULL,DRAW_W*DRAW_H*4,PROT_READ | PROT_WRITE,MAP_SHARED,lcd_fd,0);
    if(addr == MAP_FAILED)
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }
    for(int yy = 0; yy < h; yy++)
    {
        memcpy(addr + (y + yy) * DRAW_W + x,draw_buf + (y + yy) * DRAW_W + x,(size_t)w * 4);
    }
    munmap(addr,DRAW_W*DRAW_H*4);
    close(lcd_fd);
    return 0;
}
