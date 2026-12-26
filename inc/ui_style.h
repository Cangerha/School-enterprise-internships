#ifndef UI_STYLE_H
#define UI_STYLE_H

// 浅色 Fluent 主题文字颜色（0xRRGGBB）
#define UI_COLOR_INK     0x1F1F1F
#define UI_COLOR_SUB     0x605E5C
#define UI_COLOR_ACCENT  0x0067B8
#define UI_COLOR_MUTED   0x8A8886

// 界面资源图片工具：由 BMP 资源绘制界面背景与图标贴图（24/32 位 BMP，32 位支持 alpha 混合）
// 整屏背景（800x480），带缓存：同一路径重复调用只做内存拷贝，返回 0 成功
int UiStyle_DrawBackground(const char *path);

// 将 BMP 贴图叠加到后备缓冲的 (x,y)（24 位不透明、32 位按 alpha 混合）
int UiStyle_DrawImage(const char *path,int x,int y);

// 只绘制贴图左侧 clip_w 列（用于进度条填充裁剪）
int UiStyle_DrawImageClipX(const char *path,int x,int y,int clip_w);

// 数字/符号字形图集资源（0-9 : / % . X - 空格），用于动态数值显示
#ifndef UI_DIGITS_FILE
#define UI_DIGITS_FILE "/root/project/ui/common/ui_digits.bmp"
#endif

// 计算数字文本宽度（像素）
int UiStyle_NumberWidth(const char *text);
// 用字形图集绘制数字/符号文本，y 为字形顶部；color 为 0xRRGGBB
int UiStyle_DrawNumber(const char *text,int x,int y,int color);
// 右对齐绘制（right_x 为右边界）
int UiStyle_DrawNumberRight(const char *text,int right_x,int y,int color);

// 释放背景与贴图缓存
void UiStyle_Release(void);

#endif
