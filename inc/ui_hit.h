#ifndef UI_HIT_H
#define UI_HIT_H

//界面触摸分区判断（坐标范围：0~799，0~479）
//主界面：0 实用工具（左半），1 游戏（右半），-1 无效
int Ui_Main_Zone(int x,int y);

//2x2 菜单：0 左上，1 右上，2 左下，3 右下，-1 无效
int Ui_Grid2x2_Zone(int x,int y);

//游戏菜单：0 雷霆战机，1 华容道，2 返回，-1 无效
int Ui_Games_Zone(int x,int y);

//九宫格预览：0~8 表示第1~9格图片，9 表示返回按钮，-1 无效
int Ui_PictureGrid_Zone(int x,int y);

#endif
