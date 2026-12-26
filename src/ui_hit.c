#include "ui_hit.h"

#define SCREEN_WIDTH  800
#define SCREEN_HEIGHT 480

//判断坐标是否在屏幕范围内
static int ui_point_valid(int x,int y)
{
    if(x < 0 || x >= SCREEN_WIDTH || y < 0 || y >= SCREEN_HEIGHT)
    {
        return 0;
    }
    return 1;
}

//主界面：左侧为 Logo 装饰区，右侧上下两个按钮（上：实用工具，下：游戏）
int Ui_Main_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(x >= 444 && x <= 792)
    {
        if(y >= 92 && y <= 216)
        {
            return 0;
        }
        if(y >= 220 && y <= 344)
        {
            return 1;
        }
    }
    return -1;
}

//二级菜单（左侧视觉 + 右侧 4 行半透明按钮）：0~3 分别为第 1~4 行按钮，-1 无效
int Ui_MenuList_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(x < 434 || x > 790 || y < 86 || y > 389)
    {
        return -1;
    }
    return (y - 86) / 76;
}

//实用工具菜单：右侧 4 行 + 底部独立相机按钮
int Ui_ToolsMenu_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(x < 434 || x > 790)
    {
        return -1;
    }
    if(y >= 400 && y <= 467)
    {
        return 4;
    }
    return Ui_MenuList_Zone(x,y);
}

//游戏菜单（左侧视觉 + 右侧 3 行半透明按钮）：0 雷霆战机，1 华容道，2 返回，-1 无效
int Ui_Games_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(x < 434 || x > 790 || y < 96 || y > 383)
    {
        return -1;
    }
    return (y - 96) / 96;
}

//九宫格预览：顶部60像素为标题栏，右侧为返回按钮，下面3x3为图片格子
//音乐主界面：y<110 为信息/进度区，下面2行x4列按钮
int Ui_Music_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(y < 110)
    {
        return -1;
    }
    int col = x / 200;
    if(y < 295)
    {
        return col;//上行：0 上一首 1 播放/暂停 2 下一首 3 循环模式
    }
    return 4 + col;//下行：4 音量- 5 音量+ 6 列表 7 退出
}

//音乐进度条触摸热区
int Ui_Music_Progress_Zone(int x,int y)
{
    if(x >= 10 && x <= 790 && y >= 46 && y <= 92)
    {
        return 1;
    }
    return 0;
}

//视频底部菜单：380~429第一行6键，430~479第二行6键，列宽133
int Ui_Video_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(y < 380)
    {
        return -1;
    }
    int col = x / 133;
    if(col > 5)
    {
        col = 5;
    }
    if(y < 430)
    {
        return col;//第一行：0 上一部 1 下一部 2 暂停/继续 3 快退5秒 4 快进5秒 5 全屏
    }
    return 6 + col;//第二行：6 音量- 7 音量+ 8 倍速 9 旋转 10 列表 11 退出
}

//视频进度条触摸热区（整行）
int Ui_Video_Progress_Zone(int x,int y)
{
    if(x >= 0 && x < 800 && y >= 340 && y <= 379)
    {
        return 1;
    }
    return 0;
}

//顶部列表/九宫格栏：10 上一页，11 下一页，9 返回
static int ui_header_zone(int x)
{
    if(x < 120)
    {
        return 10;
    }
    if(x >= 560 && x < 660)
    {
        return 11;
    }
    if(x >= 660)
    {
        return 9;
    }
    return -1;
}

//列表页（音乐/视频共用）：顶部60像素标题栏，下面6行各70像素
int Ui_List_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(y < 60)
    {
        return ui_header_zone(x);
    }

    int row = (y - 60) / 70;
    if(row > 5)
    {
        return -1;
    }
    return row;
}

//图库九宫格（分页）：顶部60像素栏，下面3x3格子
int Ui_GalleryGrid_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(y < 60)
    {
        return ui_header_zone(x);
    }

    int col;
    if(x < 266)
    {
        col = 0;
    }
    else if(x < 532)
    {
        col = 1;
    }
    else
    {
        col = 2;
    }

    int row;
    if(y < 200)
    {
        row = 0;
    }
    else if(y < 340)
    {
        row = 1;
    }
    else
    {
        row = 2;
    }
    return row * 3 + col;
}

//图库查看页右上角返回按钮
int Ui_Gallery_View_Back(int x,int y)
{
    if(x >= 680 && x < 800 && y >= 6 && y < 50)
    {
        return 1;
    }
    return 0;
}

//图库查看页左右半屏点击切换：左半屏上一张(-1)、右半屏下一张(1)
int Ui_Gallery_View_Side(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return 0;
    }
    if(y >= 448)//底部信息条不参与切换
    {
        return 0;
    }
    if(Ui_Gallery_View_Back(x,y))
    {
        return 0;
    }
    return x < SCREEN_WIDTH / 2 ? -1 : 1;
}

int Ui_PictureGrid_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }

    //标题栏
    if(y < 60)
    {
        if(x >= 660)
        {
            return 9;//返回按钮
        }
        return -1;
    }

    //三个列边界：0~265、266~531、532~799
    int col;
    if(x < 266)
    {
        col = 0;
    }
    else if(x < 532)
    {
        col = 1;
    }
    else
    {
        col = 2;
    }

    //三个行边界：60~199、200~339、340~479
    int row;
    if(y < 200)
    {
        row = 0;
    }
    else if(y < 340)
    {
        row = 1;
    }
    else
    {
        row = 2;
    }

    return row * 3 + col;
}
