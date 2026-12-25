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

//音乐主界面（顶部80像素为状态/进度区，下面3x3按钮）：
//0 上一首 1 暂停 2 下一首 3 播放 4 继续 5 退出 6 音量- 7 音量+ 8 列表，-1 无效
int Ui_Music_Zone(int x,int y);

//视频底部菜单（360~479）：0 上一部 1 下一部 2 暂停继续 3 退出 4 快进5秒 5 音量- 6 音量+ 7 列表，-1 无效
int Ui_Video_Zone(int x,int y);

//列表页（音乐/视频共用）：0~5 行号，9 表示顶部右侧返回按钮，-1 无效
int Ui_List_Zone(int x,int y);

#endif
