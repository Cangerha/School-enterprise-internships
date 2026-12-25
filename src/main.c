#include "main.h"
#include "plane_war.h"
#include "music.h"

int main()
{
    //0.开机动画
    picture_bmp_show("/root/project/boot1.bmp");
    sleep(1);
    picture_bmp_show("/root/project/boot2.bmp");
    sleep(1);

    //0.登录界面
    picture_bmp_show("/root/project/login.bmp");
    printf("请触摸屏幕登录\n");
    int x = 0,y = 0;
    if(Get_Touch_Data(&x,&y) != 0)
    {
        return -1;
    }
    printf("登录成功\n");

    //0.手势滑动条
    picture_bmp_show("/root/project/slide.bmp");
    printf("请从左向右滑动解锁\n");
    if(Get_Touch_Swipe() != 1)
    {
        printf("手势滑动解锁失败\n");
        return -1;
    }

    //1.主界面 -> 显示图片
    //2.触摸屏
    while(1)
    {
        picture_bmp_show("/root/project/main.bmp");
        if(Get_Touch_Data(&x,&y) != 0)//等待你触摸屏幕
        {
            return -1;
        }

        if(x > 0 && x < 400 && y > 0 && y < 240)
        {
            printf("幻灯片播放\n");
            picture_bmp_show("/root/project/1.bmp");//显示图片
            sleep(1);
            picture_bmp_show("/root/project/2.bmp");//显示图片
            sleep(1);
            picture_bmp_show("/root/project/3.bmp");//显示图片
            sleep(1);
        }
        else if(x > 400 && x < 800 && y > 0 && y < 240)
        {
            printf("浏览图片界面\n");
            if(picture_bmp_browse() != 0)
            {
                return -1;
            }
        }
        else if(x > 0 && x < 400 && y > 240 && y < 480)
        {
            printf("进入音乐界面\n");
            if(music_run() != 0)
            {
                printf("音乐程序启动失败\n");
            }
            continue;//返回主界面后重新显示main.bmp
        }
        else if(x > 400 && x < 800 && y > 240 && y < 480)
        {
            printf("进入飞机大战\n");
            if(plane_war_run() != 0)
            {
                printf("飞机大战启动失败\n");
            }
            continue;//返回主界面后重新显示main.bmp
        }
    }

    return 0;
}
