#ifndef __MAIN_H__
#define __MAIN_H__//无参宏
//防止头文件被重复包含

#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/types.h>
#include <linux/input.h>

//手势方向
#define GESTURE_LEFT 1
#define GESTURE_RIGHT 2
#define GESTURE_UP 3

//函数声明
int picture_bmp_show(char *pathname);
int picture_bmp_shine(char *pathname,int rounds);
int Get_Touch_Data(int *x,int *y);
int Get_Touch_Swipe(void);
int Get_Touch_Gesture(void);
void Touch_Reset_Poll(void);
int Touch_Poll(int touch_fd,int *x,int *y);
int picture_bmp_browse(void);

//结束条件编译
#endif
