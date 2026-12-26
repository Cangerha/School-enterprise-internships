#ifndef __TS_H
#define __TS_H

#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <linux/input.h>
#include <pthread.h>

#define  DOWN    1
#define  UP      2
#define  LEFT    4
#define  RIGHT   3
#define  CLICK   5

//函数声明
int get_xy(int *ts_x, int *ts_y);

#endif
