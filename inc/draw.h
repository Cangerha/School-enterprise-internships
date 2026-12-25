#ifndef PROJECT_DRAW_H
#define PROJECT_DRAW_H

//屏幕尺寸与软件后备缓冲绘制（颜色格式 0xRRGGBB）
#define DRAW_W 800
#define DRAW_H 480

int *Draw_Buffer(void);
void Draw_Clear(int color);
void Draw_Rect(int x,int y,int w,int h,int color);
void Draw_Outline(int x,int y,int w,int h,int thickness,int color);
void Draw_Pixel(int x,int y,int color);

//ASCII 8x8 点阵文字，scale 为放大倍数（1~4），超出屏幕部分自动裁剪
void Draw_Text(int x,int y,const char *text,int scale,int color);
void Draw_TextRight(int right_x,int y,const char *text,int scale,int color);
void Draw_TextCenter(int cx,int y,const char *text,int scale,int color);
int Draw_TextWidth(const char *text,int scale);

//把秒数格式化为 MM:SS 或 H:MM:SS
void Draw_FormatTime(char *buf,int size,int seconds);

//把后备缓冲刷新到 /dev/fb0
int Draw_BlitFull(void);
int Draw_BlitRect(int x,int y,int w,int h);

#endif
