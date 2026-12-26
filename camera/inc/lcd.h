#ifndef __LCD_H
#define __LCD_H

#include <stdio.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <stdlib.h>
#include <string.h>
#include "jpeglib.h"


//函数声明
int lcd_open(void);
int lcd_close(void);
int lcd_draw_bmp(int x_s, int y_s, char *pathname);
int lcd_clear(void);
int lcd_save_bmp(const char *pathname);
int lcd_draw_jpg(int x_s, int y_s, int s_w, int s_h, char *pathname);
int file_size_get(char *pathname);
int lcd_draw_camera(int x_s, int y_s, int s_w, int s_h, char *pjpg_buf, int jpg_size);


#endif