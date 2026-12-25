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
#include <sys/mman.h>
#include <linux/input.h>

//函数声明
int picture_bmp_show(char *pathname);
int Get_Touch_Data(int *x,int *y);
int picture_bmp_browse();


//结束条件编译
#endif