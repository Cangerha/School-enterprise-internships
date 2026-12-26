#ifndef GALLERY_H
#define GALLERY_H

//动态扫描 /root/project/photos 下的 .bmp 图片（任意分辨率 24/32 位），返回图片数量
int gallery_scan(void);
int gallery_count(void);

//单图浏览：从 start_index 开始，支持左右滑动切换、左右半屏点击切换（左上一张/右下一张）、
//上滑返回、双击放大/还原、放大后单指拖动平移、右上角 BACK 按钮
int gallery_view_run(int start_index);

//九宫格多图预览：动态缩略图 + 分页（每页 9 张），右上角 BACK 按钮
int gallery_grid_run(void);

#endif
