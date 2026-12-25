#include "main.h"
#include <string.h>
#include "draw.h"
#include "font8x8.h"

//软件后备缓冲：先画到这里，再整体或按区域刷新到帧缓冲
static int draw_buf[DRAW_W * DRAW_H];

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
    int len = strlen(text);
    return len * 8 * scale;
}

void Draw_Text(int x,int y,const char *text,int scale,int color)
{
    if(scale < 1)
    {
        scale = 1;
    }

    int pen_x = x;
    for(int i = 0; text[i] != '\0'; i++)
    {
        unsigned char ch = (unsigned char)text[i];
        if(ch < FONT8X8_FIRST || ch > FONT8X8_LAST)
        {
            ch = '?';
        }
        int idx = ch - FONT8X8_FIRST;
        for(int row = 0; row < 8; row++)
        {
            unsigned char bits = font8x8_basic[idx][row];
            for(int col = 0; col < 8; col++)
            {
                if(bits & (0x80 >> col))
                {
                    Draw_Rect(pen_x + col * scale,y + row * scale,scale,scale,color);
                }
            }
        }
        pen_x += 8 * scale;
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
