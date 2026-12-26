#ifndef CAMERA_PHOTO_H
#define CAMERA_PHOTO_H

#include "yuyv.h"

enum { PHOTO_W = 800, PHOTO_H = 400, THUMB_W = 96, THUMB_H = 48 };
int save_photo_bmp(const struct jpg_data *frame, const char *path,
                   int output_width, int output_height,
                   int thumbnail[THUMB_W * THUMB_H]);

#endif

