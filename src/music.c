#include "main.h"
#include <string.h>
#include <dirent.h>

#define MAX_MUSIC 20

static char music_list[MAX_MUSIC][128];
static int music_count = 0;
static int music_current = 0;

//扫描/root/project/music目录下的mp3文件并按文件名排序
int Scan_Music(void)
{
    music_count = 0;
    DIR *dir = opendir("/root/project/music");
    if(dir == NULL)
    {
        printf("打开音乐目录失败了\n");
        return -1;
    }

    struct dirent *ent;
    while((ent = readdir(dir)) != NULL && music_count < MAX_MUSIC)
    {
        int len = strlen(ent->d_name);
        if(len > 4 && strcmp(ent->d_name + len - 4, ".mp3") == 0)
        {
            strcpy(music_list[music_count], ent->d_name);
            music_count++;
        }
    }
    closedir(dir);

    //按文件名从小到大排序
    for(int i = 0; i < music_count - 1; i++)
    {
        for(int j = i + 1; j < music_count; j++)
        {
            if(strcmp(music_list[i], music_list[j]) > 0)
            {
                char temp[128];
                strcpy(temp, music_list[i]);
                strcpy(music_list[i], music_list[j]);
                strcpy(music_list[j], temp);
            }
        }
    }

    return music_count;
}

//播放当前选中的音乐
int Start_Music(void)
{
    char cmd[256];
    system("killall -9 mplayer 2>/dev/null");
    sprintf(cmd, "mplayer \"/root/project/music/%s\" &", music_list[music_current]);
    if(system(cmd) == -1)
    {
        printf("启动音乐播放器失败了\n");
        return -1;
    }
    printf("正在播放：%d/%d %s\n", music_current + 1, music_count, music_list[music_current]);
    return 0;
}

int music_run(void)
{
    int x = 0,y = 0;
    int state = 0;//0=未播放 1=播放中 2=暂停中
    int start_delay = 0;

    if(Scan_Music() <= 0)
    {
        printf("没有找到音乐文件\n");
        return -1;
    }
    music_current = 0;

    system("killall -9 mplayer 2>/dev/null");//进入前先关闭已有的播放器

    //显示六宫格操作界面
    if(picture_bmp_show("/root/project/music.bmp") != 0)
    {
        printf("音乐界面显示失败了\n");
        return -1;
    }

    int touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        system("killall -9 mplayer 2>/dev/null");
        return -1;
    }
    Touch_Reset_Poll();

    while(1)
    {
        //播放器的启动需要一点时间，避免刚启动就被误判为播放结束
        if(start_delay > 0)
        {
            start_delay--;
        }
        //当前音乐自然播放结束后，自动播放下一首
        else if(state == 1 && system("pidof mplayer >/dev/null 2>&1") != 0)
        {
            music_current++;
            if(music_current >= music_count)
            {
                music_current = 0;
            }
            if(Start_Music() == 0)
            {
                state = 1;
                start_delay = 20;
                picture_bmp_show("/root/project/music_play.bmp");
            }
        }

        if(Touch_Poll(touch_fd,&x,&y) == 1)
        {
            if(x > 0 && x < 267 && y > 0 && y < 260)//左上：上一首
            {
                music_current--;
                if(music_current < 0)
                {
                    music_current = music_count - 1;
                }
                if(Start_Music() == 0)
                {
                    state = 1;
                    start_delay = 20;
                    picture_bmp_show("/root/project/music_play.bmp");
                }
                printf("上一首\n");
            }
            else if(x > 267 && x < 533 && y > 0 && y < 260)//中上：暂停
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
            else if(x > 533 && x < 800 && y > 0 && y < 260)//右上：下一首
            {
                music_current++;
                if(music_current >= music_count)
                {
                    music_current = 0;
                }
                if(Start_Music() == 0)
                {
                    state = 1;
                    start_delay = 20;
                    picture_bmp_show("/root/project/music_play.bmp");
                }
                printf("下一首\n");
            }
            else if(x > 0 && x < 267 && y > 260 && y < 480)//左下：播放
            {
                if(state == 0)
                {
                    if(Start_Music() == 0)
                    {
                        state = 1;
                        start_delay = 20;
                        picture_bmp_show("/root/project/music_play.bmp");
                        printf("开始播放\n");
                    }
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
            else if(x > 267 && x < 533 && y > 260 && y < 480)//中下：继续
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
            else if(x > 533 && x < 800 && y > 260 && y < 480)//右下：退出
            {
                system("killall -9 mplayer 2>/dev/null");//强制终止mplayer
                printf("退出播放\n");
                break;
            }
        }

        usleep(30000);
    }

    close(touch_fd);
    return 0;
}
