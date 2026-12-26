#include "main.h"
#include "menu.h"
#include "music.h"
#include "video.h"
#include "plane_war.h"
#include "hrd.h"
#include "gallery.h"
#include "ui_hit.h"

//实用工具二级菜单：左侧视觉，右侧竖排按钮 音乐 / 视频 / 图片 / 返回
int tools_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;
    int show_shine = 1;

    while(1)//循环显示菜单，子功能退出后回到这里
    {
        if(show_shine)
        {
            if(picture_bmp_shine_wait_touch("/root/project/menu/tools.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR,&x,&y) != 0)
            {
                printf("实用工具菜单显示失败了\n");
                return -1;
            }
            show_shine = 0;
        }

        zone = Ui_MenuList_Zone(x,y);
        if(zone == 0)//第1行：音乐
        {
            printf("进入音乐界面\n");
            music_run();
            show_shine = 1; //子功能返回后重播扫光
        }
        else if(zone == 1)//第2行：视频
        {
            printf("进入视频界面\n");
            video_run();
            show_shine = 1;
        }
        else if(zone == 2)//第3行：图片
        {
            printf("进入图片界面\n");
            picture_menu_run();
            show_shine = 1;
        }
        else if(zone == 3)//第4行：返回主界面
        {
            printf("返回主界面\n");
            break;
        }
        else
        {
            //点击左侧视觉区或空隙：保持当前界面，直接等待下一次点击（不重播扫光）
            if(Get_Touch_Data(&x,&y) != 0)
            {
                return -1;
            }
        }
    }

    return 0;
}

//图片二级菜单：左侧视觉，右侧竖排按钮 单图浏览 / 多图预览 / 幻灯片 / 返回
int picture_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;
    int show_shine = 1;

    while(1)//循环显示图片菜单，各功能退出后回到这里
    {
        if(show_shine)
        {
            if(picture_bmp_shine_wait_touch("/root/project/menu/picture_menu.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR,&x,&y) != 0)
            {
                printf("图片菜单显示失败了\n");
                return -1;
            }
            show_shine = 0;
        }

        zone = Ui_MenuList_Zone(x,y);
        if(zone == 0)//第1行：单图浏览（动态扫描相册，任意尺寸BMP）
        {
            printf("单图浏览\n");
            gallery_view_run(0);
            show_shine = 1; //子功能返回后重播扫光
        }
        else if(zone == 1)//第2行：多图预览（九宫格分页）
        {
            printf("多图预览\n");
            gallery_grid_run();
            show_shine = 1;
        }
        else if(zone == 2)//第3行：幻灯片
        {
            printf("幻灯片播放\n");
            Play_Slideshow();
            show_shine = 1;
        }
        else if(zone == 3)//第4行：返回实用工具
        {
            printf("返回实用工具菜单\n");
            break;
        }
        else
        {
            //点击左侧视觉区或空隙：保持当前界面，直接等待下一次点击（不重播扫光）
            if(Get_Touch_Data(&x,&y) != 0)
            {
                return -1;
            }
        }
    }

    return 0;
}

//游戏二级菜单：左侧视觉，右侧竖排按钮 雷霆战机 / 华容道 / 返回
int game_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;
    int show_shine = 1;

    while(1)//循环显示游戏菜单，游戏退出后回到这里
    {
        if(show_shine)
        {
            if(picture_bmp_shine_wait_touch("/root/project/menu/games.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR,&x,&y) != 0)
            {
                printf("游戏菜单显示失败了\n");
                return -1;
            }
            show_shine = 0;
        }

        zone = Ui_Games_Zone(x,y);
        if(zone == 0)//第1行：雷霆战机
        {
            printf("进入雷霆战机\n");
            plane_war_run();
            show_shine = 1; //游戏退出后重播扫光
        }
        else if(zone == 1)//第2行：华容道
        {
            printf("进入华容道\n");
            hrd_run();
            show_shine = 1;
        }
        else if(zone == 2)//第3行：返回主界面
        {
            printf("返回主界面\n");
            break;
        }
        else
        {
            //点击左侧视觉区或空隙：保持当前界面，直接等待下一次点击（不重播扫光）
            if(Get_Touch_Data(&x,&y) != 0)
            {
                return -1;
            }
        }
    }

    return 0;
}
