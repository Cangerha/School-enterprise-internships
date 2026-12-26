#include "main.h"
#include "menu.h"
#include "music.h"
#include "video.h"
#include "plane_war.h"
#include "hrd.h"
#include "gallery.h"
#include "ui_hit.h"

//实用工具二级菜单：音乐 / 视频 / 图片 / 返回
int tools_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;

    while(1)//循环显示菜单，子功能退出后回到这里
    {
        if(picture_bmp_shine_color("/root/project/tools.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR) != 0)
        {
            printf("实用工具菜单显示失败了\n");
            return -1;
        }
        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -1;
        }

        zone = Ui_Grid2x2_Zone(x,y);
        if(zone == 0)//左上：音乐
        {
            printf("进入音乐界面\n");
            music_run();
        }
        else if(zone == 1)//右上：视频
        {
            printf("进入视频界面\n");
            video_run();
        }
        else if(zone == 2)//左下：图片
        {
            printf("进入图片界面\n");
            picture_menu_run();
        }
        else if(zone == 3)//右下：返回主界面
        {
            printf("返回主界面\n");
            break;
        }
    }

    return 0;
}

//图片二级菜单：单图浏览 / 多图预览 / 幻灯片 / 返回
int picture_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;

    while(1)//循环显示图片菜单，各功能退出后回到这里
    {
        if(picture_bmp_shine_color("/root/project/picture_menu.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR) != 0)
        {
            printf("图片菜单显示失败了\n");
            return -1;
        }
        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -1;
        }

        zone = Ui_Grid2x2_Zone(x,y);
        if(zone == 0)//左上：单图浏览（动态扫描相册，任意尺寸BMP）
        {
            printf("单图浏览\n");
            gallery_view_run(0);
        }
        else if(zone == 1)//右上：多图预览（九宫格分页）
        {
            printf("多图预览\n");
            gallery_grid_run();
        }
        else if(zone == 2)//左下：幻灯片
        {
            printf("幻灯片播放\n");
            Play_Slideshow();
        }
        else if(zone == 3)//右下：返回实用工具
        {
            printf("返回实用工具菜单\n");
            break;
        }
    }

    return 0;
}

//游戏二级菜单：雷霆战机 / 华容道 / 返回
int game_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;

    while(1)//循环显示游戏菜单，游戏退出后回到这里
    {
        if(picture_bmp_shine_color("/root/project/games.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR) != 0)
        {
            printf("游戏菜单显示失败了\n");
            return -1;
        }
        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -1;
        }

        zone = Ui_Games_Zone(x,y);
        if(zone == 0)//左上：雷霆战机
        {
            printf("进入雷霆战机\n");
            plane_war_run();
        }
        else if(zone == 1)//右上：华容道
        {
            printf("进入华容道\n");
            hrd_run();
        }
        else if(zone == 2)//底部：返回主界面
        {
            printf("返回主界面\n");
            break;
        }
    }

    return 0;
}
