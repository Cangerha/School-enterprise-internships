#include "main.h"

int music_run(void)
{
    int x = 0,y = 0;
    int state = 0;//0=未播放 1=播放中 2=暂停中

    system("killall -9 mplayer 2>/dev/null");//进入前先关闭已有的播放器

    //显示四宫格操作界面
    if(picture_bmp_show("/root/project/music.bmp") != 0)
    {
        printf("音乐界面显示失败了\n");
        return -1;
    }

    while(1)
    {
        //如果音乐已经自然播放结束，恢复为未播放状态
        if(state == 1 && system("pidof mplayer >/dev/null 2>&1") != 0)
        {
            state = 0;
            if(picture_bmp_show("/root/project/music.bmp") != 0)
            {
                printf("音乐界面显示失败了\n");
            }
        }

        if(Get_Touch_Data(&x,&y) != 0)
        {
            system("killall -9 mplayer 2>/dev/null");
            return -1;
        }

        if(x > 0 && x < 400 && y > 0 && y < 240)//左上：播放
        {
            if(state == 0)
            {
                system("killall -9 mplayer 2>/dev/null");//先关闭已有的播放器
                system("mplayer /root/project/1.mp3 &");//&表示后台播放
                state = 1;
                picture_bmp_show("/root/project/music_play.bmp");
                printf("开始播放\n");
            }
            else if(state == 2)
            {
                system("killall -18 mplayer");//继续播放
                state = 1;
                picture_bmp_show("/root/project/music_play.bmp");
                printf("继续播放\n");
            }
            else
            {
                printf("音乐正在播放中\n");
            }
        }
        else if(x > 400 && x < 800 && y > 0 && y < 240)//右上：暂停
        {
            if(state == 1)
            {
                system("killall -SIGSTOP mplayer");//暂停mplayer
                state = 2;
                picture_bmp_show("/root/project/music_pause.bmp");
                printf("暂停播放\n");
            }
            else
            {
                printf("当前没有播放中的音乐\n");
            }
        }
        else if(x > 0 && x < 400 && y > 240 && y < 480)//左下：继续
        {
            if(state == 2)
            {
                system("killall -18 mplayer");//继续播放mplayer
                state = 1;
                picture_bmp_show("/root/project/music_play.bmp");
                printf("继续播放\n");
            }
            else
            {
                printf("当前没有暂停的音乐\n");
            }
        }
        else if(x > 400 && x < 800 && y > 240 && y < 480)//右下：退出
        {
            system("killall -9 mplayer 2>/dev/null");//强制终止mplayer
            printf("退出播放\n");
            break;
        }
    }

    return 0;
}
