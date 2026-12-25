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

//主界面：左半屏实用工具，右半屏游戏
int Ui_Main_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(x < 400)
    {
        return 0;
    }
    return 1;
}

//2x2 宫格菜单：按列和行分成四个区域
int Ui_Grid2x2_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    int col = x / 400;
    int row = y / 240;
    return row * 2 + col;
}

//游戏菜单：上方左右两个游戏，底部一行为返回
int Ui_Games_Zone(int x,int y)
{
    if(ui_point_valid(x,y) == 0)
    {
        return -1;
    }
    if(y >= 400)
    {
        return 2;
    }
    if(x < 400)
    {
        return 0;
    }
    return 1;
}

//九宫格预览：顶部60像素为标题栏，右侧为返回按钮，下面3x3为图片格子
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
