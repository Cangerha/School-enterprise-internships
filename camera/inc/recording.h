#ifndef CAMERA_RECORDING_H
#define CAMERA_RECORDING_H

#include "yuyv.h"

int recording_open(const char *directory);
void recording_append(const struct jpg_data *frame, long long timestamp_ms);
int recording_finish(void);

#endif
