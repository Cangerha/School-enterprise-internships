#ifndef UI_HIT_H
#define UI_HIT_H

//界面触摸分区判断（坐标范围：0~799，0~479）
//主界面：0 实用工具（右侧上方按钮），1 游戏（右侧下方按钮），-1 其他区域
int Ui_Main_Zone(int x,int y);

//二级菜单（左侧视觉 + 右侧 4 行按钮）：0~3 分别为第 1~4 行，-1 无效
int Ui_MenuList_Zone(int x,int y);
//实用工具菜单（含底部相机入口）：0 音乐 1 视频 2 图片 3 返回 4 相机，其余 -1
int Ui_ToolsMenu_Zone(int x,int y);

//游戏菜单（左侧视觉 + 右侧 3 行按钮）：0 雷霆战机，1 华容道，2 返回，-1 无效
int Ui_Games_Zone(int x,int y);

//九宫格预览：0~8 表示第1~9格图片，9 表示返回按钮，-1 无效
int Ui_PictureGrid_Zone(int x,int y);

//音乐主界面（y<110 为信息/进度区，下面 2行x4列 按钮）：
//上行(y110~294): 0 PREV 1 PLAY/PAUSE 2 NEXT 3 MODE
//下行(y295~479): 4 VOL- 5 VOL+ 6 LIST 7 EXIT；-1 无效
int Ui_Music_Zone(int x,int y);

//音乐进度条触摸热区（x10~790, y46~92），命中返回1
int Ui_Music_Progress_Zone(int x,int y);

//视频底部菜单（y<380无效；380~429第一行6键，430~479第二行6键，列宽133）：
//第一行 0 PREV 1 NEXT 2 PLAY/PAUSE 3 -5s 4 +5s 5 FULL
//第二行 6 VOL- 7 VOL+ 8 SPEED 9 ROT 10 LIST 11 EXIT；-1 无效
int Ui_Video_Zone(int x,int y);

//视频进度条触摸热区（y340~379 整行），命中返回1
int Ui_Video_Progress_Zone(int x,int y);

//列表页（音乐/视频共用）：0~5 行号；顶部栏 10 上一页(x<120)、11 下一页(560~659)、9 返回(>=660)；-1 无效
int Ui_List_Zone(int x,int y);

//图库九宫格（分页）：顶部栏 10 上一页、11 下一页、9 返回；下面 3x3 格子 0~8；-1 无效
int Ui_GalleryGrid_Zone(int x,int y);

//图库查看页右上角返回按钮（680~799, 6~49），命中返回 1，否则 0
int Ui_Gallery_View_Back(int x,int y);

//图库查看页左右半屏点击切换（图片区域内，不含返回按钮与底部信息条）：
//左半屏返回 -1（上一张），右半屏返回 1（下一张），其他区域返回 0
int Ui_Gallery_View_Side(int x,int y);

#endif
