#ifndef PROJECT_DRAW_H
#define PROJECT_DRAW_H

//屏幕尺寸与软件后备缓冲绘制（颜色格式 0xRRGGBB）
#define DRAW_W 800
#define DRAW_H 480
#define DRAW_FONT_DEFAULT "/root/project/fonts/font16.bin"

int *Draw_Buffer(void);
void Draw_Clear(int color);
void Draw_Rect(int x,int y,int w,int h,int color);
void Draw_Outline(int x,int y,int w,int h,int thickness,int color);
void Draw_Pixel(int x,int y,int color);

//加载 16px 中英文点阵字库（font16.bin），成功返回 0
int Draw_LoadFont(const char *path);

//统一 16 像素基准：scale=1 高 16 像素（ASCII 宽 8、汉字宽 16），scale=2 高 32 像素
//支持 UTF-8 与 GBK 中文文件名，找不到字形时显示 ?
void Draw_Text(int x,int y,const char *text,int scale,int color);
void Draw_TextRight(int right_x,int y,const char *text,int scale,int color);
void Draw_TextCenter(int cx,int y,const char *text,int scale,int color);
int Draw_TextWidth(const char *text,int scale);

//按像素宽度截断字符串（保留完整 UTF-8/GBK 字符，超出时末尾补 ".."）
void Draw_Truncate(char *out,int out_size,const char *text,int max_width,int scale);

//把秒数格式化为 MM:SS 或 H:MM:SS
void Draw_FormatTime(char *buf,int size,int seconds);

//把后备缓冲刷新到 /dev/fb0
int Draw_BlitFull(void);
int Draw_BlitRect(int x,int y,int w,int h);

#endif
