#define _GNU_SOURCE
#include "main.h"
#include <string.h>
#include <dirent.h>
#include <time.h>
#include "ui_hit.h"

#define MAX_MUSIC 20
#define MUSIC_VOLUME_STEP 10

//顶部进度条区域（与 music*.bmp 中的轨道位置一致）
#define MUSIC_PROGRESS_X 60
#define MUSIC_PROGRESS_Y 48
#define MUSIC_PROGRESS_W 680
#define MUSIC_PROGRESS_H 14
#define MUSIC_COLOR_TRACK 0x383838
#define MUSIC_COLOR_FILL  0xE6E6E6

static char music_list[MAX_MUSIC][128];
static int music_count = 0;
static int music_current = 0;
static int music_volume = 100;
static int music_fifo_fd = -1;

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

//获取单调时钟的毫秒数，用于播放计时
static long long music_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}

//用 mplayer -identify 读取音乐总时长（秒），读取失败返回 0
static double Music_Get_Length(char *pathname)
{
    char cmd[300];
    char line[128];
    double length = 0.0;
    FILE *fp;

    sprintf(cmd, "mplayer -identify -frames 0 \"%s\" 2>/dev/null | grep ID_LENGTH", pathname);
    fp = popen(cmd,"r");
    if(fp == NULL)
    {
        return 0.0;
    }
    while(fgets(line,sizeof(line),fp) != NULL)
    {
        if(sscanf(line,"ID_LENGTH=%lf",&length) == 1)
        {
            break;
        }
    }
    pclose(fp);
    return length;
}

//创建并打开音乐控制管道（音量指令用）
static int Music_Fifo_Open(void)
{
    if(access("/fifo_music",F_OK) == -1)
    {
        if(mkfifo("/fifo_music",0777) == -1)
        {
            printf("创建音乐控制管道失败了\n");
            return -1;
        }
    }
    music_fifo_fd = open("/fifo_music",O_RDWR);
    if(music_fifo_fd == -1)
    {
        printf("打开音乐控制管道失败了\n");
        return -1;
    }
    return 0;
}

//向 mplayer 发送一条控制指令
static void Music_Send_Cmd(char *cmd)
{
    int len;

    if(music_fifo_fd < 0)
    {
        return;
    }
    len = strlen(cmd);
    if(write(music_fifo_fd,cmd,len) != len)
    {
        printf("发送音乐控制指令失败了\n");
    }
}

//把当前音量发送给 mplayer（volume 音量值 1：1表示绝对音量，范围0~100）
static void Music_Apply_Volume(void)
{
    char cmd[32];
    sprintf(cmd,"volume %d 1\n",music_volume);
    Music_Send_Cmd(cmd);
}

//启动当前选中的音乐（通过 /fifo_music 支持音量控制）
int Start_Music(void)
{
    char cmd[320];
    system("killall -9 mplayer 2>/dev/null");
    sprintf(cmd, "mplayer -slave -quiet -input file=/fifo_music \"/root/project/music/%s\" &", music_list[music_current]);
    if(system(cmd) == -1)
    {
        printf("启动音乐播放器失败了\n");
        return -1;
    }
    printf("正在播放：%d/%d %s\n", music_current + 1, music_count, music_list[music_current]);
    Music_Apply_Volume();
    return 0;
}

//播放当前选中的音乐，并重置计时、时长和启动延时
static int Music_Play_Current(int *start_delay,double *elapsed,double *length,long long *last_ms)
{
    char path[256];

    sprintf(path, "/root/project/music/%s", music_list[music_current]);
    *elapsed = 0.0;
    *last_ms = music_now_ms();
    if(Start_Music() != 0)
    {
        return -1;
    }
    *length = Music_Get_Length(path);
    *start_delay = 25;
    return 0;
}

//按已播时长比例绘制顶部进度条
static void Music_Draw_Progress(double elapsed,double length)
{
    int fill_w = 0;

    if(length > 0.0)
    {
        if(elapsed < 0.0)
        {
            elapsed = 0.0;
        }
        if(elapsed > length)
        {
            elapsed = length;
        }
        fill_w = (int)((double)MUSIC_PROGRESS_W * elapsed / length);
    }
    picture_fb_progress(MUSIC_PROGRESS_X,MUSIC_PROGRESS_Y,MUSIC_PROGRESS_W,MUSIC_PROGRESS_H,
                        fill_w,MUSIC_COLOR_TRACK,MUSIC_COLOR_FILL);
}

//显示对应播放状态的界面（未播放/播放中/已暂停），并重画进度条
static int Music_Show_State(int state,double elapsed,double length,int *last_pct)
{
    char *pathname;

    if(state == 0)
    {
        pathname = "/root/project/music.bmp";
    }
    else if(state == 1)
    {
        pathname = "/root/project/music_play.bmp";
    }
    else
    {
        pathname = "/root/project/music_pause.bmp";
    }

    if(picture_bmp_show(pathname) != 0)
    {
        printf("音乐界面显示失败了\n");
        return -1;
    }
    Music_Draw_Progress(elapsed,length);
    if(length > 0.0)
    {
        *last_pct = (int)(elapsed * 100.0 / length);
    }
    else
    {
        *last_pct = -1;
    }
    return 0;
}

//清空触摸屏缓存并重置非阻塞点击状态（列表页使用阻塞接口后，清掉主循环里重复收到的事件）
static void Music_Flush_Touch(int touch_fd)
{
    struct input_event touch_event;
    while(read(touch_fd,&touch_event,sizeof(touch_event)) == sizeof(touch_event))
    {
    }
    Touch_Reset_Poll();
}

//音乐列表页：返回选中的序号（0~music_count-1），-1表示返回，-2表示出错
static int Music_List_Show(void)
{
    int x = 0;
    int y = 0;

    while(1)
    {
        if(picture_bmp_show("/root/project/music_list.bmp") != 0)
        {
            printf("音乐列表显示失败了\n");
            return -2;
        }
        //当前播放曲目所在行画高亮框（行高70，列表从y=60开始）
        int row_y = 60 + music_current * 70;
        picture_fb_outline(12,row_y + 4,776,62,2,0x00CC66);

        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -2;
        }
        int zone = Ui_List_Zone(x,y);
        if(zone == 9)//顶部右侧返回按钮
        {
            printf("返回音乐播放界面\n");
            return -1;
        }
        if(zone >= 0 && zone < music_count)//点击了有效的曲目行
        {
            printf("选择第%d首音乐\n", zone + 1);
            return zone;
        }
    }
}

//关闭播放器、关闭并删除控制管道
static void Music_Cleanup(void)
{
    system("killall -9 mplayer 2>/dev/null");
    if(music_fifo_fd >= 0)
    {
        close(music_fifo_fd);
        music_fifo_fd = -1;
    }
    unlink("/fifo_music");
}

int music_run(void)
{
    int x = 0,y = 0;
    int state = 0;//0=未播放 1=播放中 2=暂停中
    int start_delay = 0;
    int last_pct = -1;
    double elapsed = 0.0;
    double length = 0.0;
    long long last_ms = 0;
    int touch_fd = -1;

    if(Scan_Music() <= 0)
    {
        printf("没有找到音乐文件\n");
        return -1;
    }
    music_current = 0;

    system("killall -9 mplayer 2>/dev/null");//进入前先关闭已有的播放器
    unlink("/fifo_music");//清理可能残留的管道
    if(Music_Fifo_Open() != 0)
    {
        return -1;
    }
    if(picture_bmp_show("/root/project/music.bmp") != 0)
    {
        printf("音乐界面显示失败了\n");
        Music_Cleanup();
        return -1;
    }

    touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        Music_Cleanup();
        return -1;
    }
    Touch_Reset_Poll();
    last_ms = music_now_ms();

    while(1)
    {
        //1.播放中按真实时间累计已播秒数（暂停/停止时不累计）
        long long now_ms = music_now_ms();
        if(state == 1 && length > 0.0)
        {
            elapsed += (double)(now_ms - last_ms) / 1000.0;
            if(elapsed > length)
            {
                elapsed = length;
            }
        }
        last_ms = now_ms;

        //2.进度百分比变化时刷新进度条
        if(length > 0.0)
        {
            int pct = (int)(elapsed * 100.0 / length);
            if(pct != last_pct)
            {
                Music_Draw_Progress(elapsed,length);
                last_pct = pct;
            }
        }

        //3.播放器启动延时，避免刚启动就被误判为播放结束
        if(start_delay > 0)
        {
            start_delay--;
        }
        //4.当前音乐自然播放结束后，自动播放下一首
        else if(state == 1 && system("pidof mplayer >/dev/null 2>&1") != 0)
        {
            printf("当前音乐播放结束，自动播放下一首\n");
            music_current++;
            if(music_current >= music_count)
            {
                music_current = 0;
            }
            if(Music_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
            {
                state = 1;
                if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                {
                    close(touch_fd);
                    Music_Cleanup();
                    return -1;
                }
            }
        }

        //5.触摸按键处理
        if(Touch_Poll(touch_fd,&x,&y) == 1)
        {
            int zone = Ui_Music_Zone(x,y);
            if(zone == 0)//上一首
            {
                music_current--;
                if(music_current < 0)
                {
                    music_current = music_count - 1;
                }
                if(Music_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                {
                    state = 1;
                    if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                    {
                        close(touch_fd);
                        Music_Cleanup();
                        return -1;
                    }
                }
                printf("上一首\n");
            }
            else if(zone == 1)//暂停
            {
                if(state == 1)
                {
                    system("killall -SIGSTOP mplayer");//暂停mplayer
                    state = 2;
                    if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                    {
                        close(touch_fd);
                        Music_Cleanup();
                        return -1;
                    }
                    printf("暂停播放\n");
                }
                else
                {
                    printf("当前没有播放中的音乐\n");
                }
            }
            else if(zone == 2)//下一首
            {
                music_current++;
                if(music_current >= music_count)
                {
                    music_current = 0;
                }
                if(Music_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                {
                    state = 1;
                    if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                    {
                        close(touch_fd);
                        Music_Cleanup();
                        return -1;
                    }
                }
                printf("下一首\n");
            }
            else if(zone == 3)//播放
            {
                if(state == 0)
                {
                    if(Music_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                    {
                        state = 1;
                        if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                        {
                            close(touch_fd);
                            Music_Cleanup();
                            return -1;
                        }
                        printf("开始播放\n");
                    }
                }
                else if(state == 2)
                {
                    system("killall -18 mplayer");//继续播放
                    state = 1;
                    if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                    {
                        close(touch_fd);
                        Music_Cleanup();
                        return -1;
                    }
                    printf("继续播放\n");
                }
                else
                {
                    printf("音乐正在播放中\n");
                }
            }
            else if(zone == 4)//继续
            {
                if(state == 2)
                {
                    system("killall -18 mplayer");//继续播放mplayer
                    state = 1;
                    if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                    {
                        close(touch_fd);
                        Music_Cleanup();
                        return -1;
                    }
                    printf("继续播放\n");
                }
                else
                {
                    printf("当前没有暂停的音乐\n");
                }
            }
            else if(zone == 5)//退出
            {
                printf("退出播放\n");
                break;
            }
            else if(zone == 6)//音量-
            {
                music_volume -= MUSIC_VOLUME_STEP;
                if(music_volume < 0)
                {
                    music_volume = 0;
                }
                Music_Apply_Volume();
                printf("音量：%d%%\n", music_volume);
            }
            else if(zone == 7)//音量+
            {
                music_volume += MUSIC_VOLUME_STEP;
                if(music_volume > 100)
                {
                    music_volume = 100;
                }
                Music_Apply_Volume();
                printf("音量：%d%%\n", music_volume);
            }
            else if(zone == 8)//列表
            {
                int pick = Music_List_Show();
                Music_Flush_Touch(touch_fd);//清掉列表操作时主循环触摸缓存里的残留事件
                if(pick == -2)
                {
                    close(touch_fd);
                    Music_Cleanup();
                    return -1;
                }
                if(pick >= 0 && pick != music_current)//选择了新的曲目
                {
                    music_current = pick;
                    if(Music_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                    {
                        state = 1;
                    }
                }
                last_ms = music_now_ms();
                if(Music_Show_State(state,elapsed,length,&last_pct) != 0)
                {
                    close(touch_fd);
                    Music_Cleanup();
                    return -1;
                }
            }
        }

        usleep(30000);
    }

    close(touch_fd);
    Music_Cleanup();
    return 0;
}
