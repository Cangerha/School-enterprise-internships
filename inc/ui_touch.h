#ifndef UI_TOUCH_H
#define UI_TOUCH_H

//轻量非阻塞触摸事件读取：支持按下/移动/松开（用于进度条拖动、图片拖动与双击）
#define UI_TOUCH_NONE 0
#define UI_TOUCH_DOWN 1
#define UI_TOUCH_MOVE 2
#define UI_TOUCH_UP   3

typedef struct
{
    int type;
    int x;
    int y;
} UiTouchEvent;

//清空队列与按下状态
void UiTouch_Reset(void);
//从 touch_fd 读取并返回一个事件：1 有事件，0 暂无事件
int UiTouch_Read(int touch_fd,UiTouchEvent *event);
//丢弃当前设备中未读的残留事件并重置状态
void UiTouch_Flush(int touch_fd);

#endif
