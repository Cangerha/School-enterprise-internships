#ifndef __MAIN_H__
#define __MAIN_H__ // 无参宏
// 防止头文件被重复包含

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/types.h>
#include <linux/input.h>

// 手势方向
#define GESTURE_NONE 0
#define GESTURE_LEFT 1
#define GESTURE_RIGHT 2
#define GESTURE_UP 3
#define GESTURE_DOWN 4
// 单击/双击/长按/双指
#define GESTURE_TAP 5
#define GESTURE_DOUBLE_TAP 6
#define GESTURE_LONG_PRESS 7
#define GESTURE_TWO_FINGER_TAP 8
#define GESTURE_TWO_FINGER_LONG_PRESS 9
// 双指缩放：IN为捏合缩小，OUT为张开放大
#define GESTURE_PINCH_IN 10
#define GESTURE_PINCH_OUT 11
#define GESTURE_ZOOM_OUT GESTURE_PINCH_IN
#define GESTURE_ZOOM_IN GESTURE_PINCH_OUT
// 拖动/平移（连续手势）
#define GESTURE_DRAG 12

// 连续手势的阶段，离散手势该字段为TOUCH_PHASE_NONE
#define TOUCH_PHASE_NONE 0
#define TOUCH_PHASE_BEGIN 1
#define TOUCH_PHASE_CHANGE 2
#define TOUCH_PHASE_END 3

typedef struct
{
    int type;             // GESTURE_xxx
    int phase;            // 连续手势阶段
    int fingers;          // 参与手指数
    int x, y;             // 当前中心/结束坐标
    int start_x, start_y; // 手势起始中心
    int dx, dy;           // 相对起始中心的位移
    int distance;         // 双指当前间距
    float scale;          // 双指缩放比例（当前间距/起始间距）
    float angle;          // 双指旋转角度（度，顺时针为正）
} TouchGesture;

// 函数声明
int picture_bmp_show(char *pathname);
int picture_bmp_read(char *pathname, int *pixels);
int picture_bmp_shine(char *pathname, int rounds);
// 扫光重载：可自定义光带颜色（0xRRGGBB，传0沿用像素自身颜色）
int picture_bmp_shine_color(char *pathname, int rounds, int shine_color);
// 显示页面并播放扫光，同时等待一次点击：扫光期间触摸立即响应，点击后立即停止扫光
int picture_bmp_shine_wait_touch(char *pathname, int rounds, int shine_color, int *x, int *y);
// 显示页面并播放扫光，同时等待点击或底部上滑手势：*swipe_up=0 点击返回按下坐标，=1 底部上滑
int picture_bmp_shine_wait_gesture(char *pathname, int rounds, int shine_color, int *x, int *y, int *swipe_up);

// 主界面与菜单页面进入时的扫光效果（浅色页面下为白色文字扫光）
#define PAGE_SHINE_COLOR 0xFFFFFF
#define PAGE_SHINE_ROUNDS 1
// 开机动画（组员 A）与登录页（密码/九点手势共用 password.txt）
int boot_animation_play(void);
int login_run(const char *password_path);
int Get_Touch_Data(int *x, int *y);
int Get_Touch_Swipe(void);
int Get_Touch_Gesture(void);
void Touch_Reset_Poll(void);
int Touch_Poll(int touch_fd, int *x, int *y);
int picture_bmp_browse(void);

// 相册与幻灯片（二级菜单使用）
int picture_bmp_browse_from(int start_num);
void Play_Slideshow(void);

// 帧缓冲局部绘制（音乐/视频进度条、列表高亮框使用，color 为 0xRRGGBB）
int picture_fb_fill(int x0, int y0, int w, int h, int color);
int picture_fb_outline(int x0, int y0, int w, int h, int thickness, int color);
int picture_fb_progress(int x0, int y0, int w, int h, int fill_w, int track_color, int fill_color);

// 新版多手势识别接口
// 重置识别状态；touch_fd需为O_NONBLOCK打开的设备文件
void Touch_Gesture_Reset(void);
// 非阻塞读取：识别到手势返回1，无手势返回0，出错返回-1
int Touch_Poll_Gesture(int touch_fd, TouchGesture *gesture);
// 阻塞等待一次完整手势（长按/双指长按在按下过程中返回），成功返回0，失败返回-1
int Touch_Wait_Gesture(TouchGesture *gesture);
// 关闭阻塞接口内部打开的触摸屏并重置状态
void Touch_Wait_Close(void);
// 以下为简单阻塞封装：成功返回1或手势类型，失败返回-1
int Get_Touch_DoubleTap(int *x, int *y); // 双击返回1，单击返回0
int Get_Touch_LongPress(int *x, int *y);
int Get_Touch_TwoFingerLongPress(int *x, int *y);
int Get_Touch_Pinch(float *scale); // 返回GESTURE_PINCH_IN/OUT

// 结束条件编译
#endif
