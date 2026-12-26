#include "main.h"
#include "menu.h"
#include "music.h"
#include "video.h"
#include "plane_war.h"
#include "hrd.h"
#include "gallery.h"
#include "ui_hit.h"
#include "process_manager.h"
#include <stdlib.h>
#include <unistd.h>

//相机独立子进程入口：设置共享库/ffmpeg路径后 exec 相机程序
static int menu_camera_task(void)
{
    setenv("CAMERA_FFMPEG","/root/project/ffmpeg",1);
    setenv("LD_LIBRARY_PATH","/root/project/lib:/root/project/ffmpeg_lib:/lib:/usr/lib",1);
    execl("/root/project/camera","camera","/root/project/photos","/root/project/video",(char *)NULL);
    perror("启动相机失败");
    return -1;
}

//把图片相关功能包成独立后台任务入口
static int menu_gallery_view_task(void)
{
    return gallery_view_run(0);
}

static int menu_gallery_grid_task(void)
{
    return gallery_grid_run();
}

static int menu_slideshow_task(void)
{
    Play_Slideshow();
    return 0;
}

//显示菜单页并等待一次点击；底部上滑打开最近任务后继续等待
static int menu_wait_page_touch(const char *page,int *x,int *y,int *show_shine)
{
    if(AppTask_WaitPageTouch(page,*show_shine,x,y) != 0)
    {
        return -1;
    }
    *show_shine = 0;
    return 0;
}

//实用工具二级菜单：左侧视觉，右侧竖排按钮 音乐 / 视频 / 图片 / 返回
int tools_menu_run(void)
{
    int x = 0,y = 0;
    int zone = -1;
    int show_shine = 1;

    while(1)//循环显示菜单，子功能退出后回到这里
    {
        if(menu_wait_page_touch("/root/project/menu/tools.bmp",&x,&y,&show_shine) != 0)
        {
            printf("实用工具菜单显示失败了\n");
            return -1;
        }

        zone = Ui_ToolsMenu_Zone(x,y);
        if(zone == 0)//第1行：音乐
        {
            printf("进入音乐界面\n");
            if(AppTask_Run("音乐",music_run) == 1) return 1;
            show_shine = 1; //子功能返回后重播扫光
        }
        else if(zone == 1)//第2行：视频
        {
            printf("进入视频界面\n");
            if(AppTask_Run("视频",video_run) == 1) return 1;
            show_shine = 1;
        }
        else if(zone == 2)//第3行：图片
        {
            printf("进入图片界面\n");
            if(picture_menu_run() == 1) return 1;
            show_shine = 1;
        }
        else if(zone == 3)//第4行：返回主界面
        {
            printf("返回主界面\n");
            break;
        }
        else if(zone == 4)//底部：相机
        {
            printf("进入相机界面\n");
            if(AppTask_Run("相机",menu_camera_task) == 1) return 1;
            show_shine = 1;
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
        if(menu_wait_page_touch("/root/project/menu/picture_menu.bmp",&x,&y,&show_shine) != 0)
        {
            printf("图片菜单显示失败了\n");
            return -1;
        }

        zone = Ui_MenuList_Zone(x,y);
        if(zone == 0)//第1行：单图浏览（动态扫描相册，任意尺寸BMP）
        {
            printf("单图浏览\n");
            if(AppTask_Run("图片浏览",menu_gallery_view_task) == 1) return 1;
            show_shine = 1; //子功能返回后重播扫光
        }
        else if(zone == 1)//第2行：多图预览（九宫格分页）
        {
            printf("多图预览\n");
            if(AppTask_Run("图片九宫格",menu_gallery_grid_task) == 1) return 1;
            show_shine = 1;
        }
        else if(zone == 2)//第3行：幻灯片
        {
            printf("幻灯片播放\n");
            if(AppTask_Run("幻灯片",menu_slideshow_task) == 1) return 1;
            show_shine = 1;
        }
        else if(zone == 3)//第4行：返回实用工具
        {
            printf("返回实用工具菜单\n");
            break;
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

    while(1)//循环显示菜单，游戏退出后回到这里
    {
        if(menu_wait_page_touch("/root/project/menu/games.bmp",&x,&y,&show_shine) != 0)
        {
            printf("游戏菜单显示失败了\n");
            return -1;
        }

        zone = Ui_Games_Zone(x,y);
        if(zone == 0)//第1行：雷霆战机
        {
            printf("进入雷霆战机\n");
            if(AppTask_Run("雷霆战机",plane_war_run) == 1) return 1;
            show_shine = 1; //游戏退出后重播扫光
        }
        else if(zone == 1)//第2行：华容道
        {
            printf("进入华容道\n");
            if(AppTask_Run("华容道",hrd_run) == 1) return 1;
            show_shine = 1;
        }
        else if(zone == 2)//第3行：返回主界面
        {
            printf("返回主界面\n");
            break;
        }
    }

    return 0;
}
