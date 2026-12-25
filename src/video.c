#define _GNU_SOURCE
#include "main.h"
#include <string.h>
#include <dirent.h>
#include <signal.h>
#include <time.h>
#include "ui_hit.h"

#define MAX_VIDEO 20
#define VIDEO_AREA_HEIGHT 360   //视频画面区域高度
#define VIDEO_BAR_Y 360         //底部控制栏起始y坐标
#define VIDEO_BAR_H 120         //底部控制栏高度
#define VIDEO_VOLUME_STEP 10

//进度条区域（与 video_bar_*.bmp 顶部轨道一致）
#define VIDEO_PROGRESS_X 20
#define VIDEO_PROGRESS_Y 364
#define VIDEO_PROGRESS_W 760
#define VIDEO_PROGRESS_H 10
#define VIDEO_COLOR_TRACK 0x383838
#define VIDEO_COLOR_FILL  0xE6E6E6

static char video_list[MAX_VIDEO][128];
static int video_count = 0;
static int video_current = 0;
static int video_volume = 100;
static int fifo_fd = -1;

//扫描/root/project/video目录下的avi文件并按文件名排序
int Scan_Video(void)
{
    video_count = 0;
    DIR *dir = opendir("/root/project/video");
    if(dir == NULL)
    {
        printf("打开视频目录失败了\n");
        return -1;
    }

    struct dirent *ent;
    while((ent = readdir(dir)) != NULL && video_count < MAX_VIDEO)
    {
        int len = strlen(ent->d_name);
        if(len > 4 && strcmp(ent->d_name + len - 4, ".avi") == 0)
        {
            strcpy(video_list[video_count], ent->d_name);
            video_count++;
        }
    }
    closedir(dir);

    //按文件名从小到大排序
    for(int i = 0; i < video_count - 1; i++)
    {
        for(int j = i + 1; j < video_count; j++)
        {
            if(strcmp(video_list[i], video_list[j]) > 0)
            {
                char temp[128];
                strcpy(temp, video_list[i]);
                strcpy(video_list[i], video_list[j]);
                strcpy(video_list[j], temp);
            }
        }
    }

    return video_count;
}

//获取单调时钟的毫秒数，用于播放计时
static long long video_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}

//用 mplayer -identify 读取视频总时长（秒），读取失败返回 0
static double Video_Get_Length(char *pathname)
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

//向命名管道发送控制指令
int Send_Video_Cmd(char *cmd)
{
    int len = strlen(cmd);
    if(write(fifo_fd,cmd,len) != len)
    {
        printf("发送控制指令失败了\n");
        return -1;
    }
    return 0;
}

//把当前音量发送给 mplayer（volume 音量值 1：1表示绝对音量，范围0~100）
static void Video_Apply_Volume(void)
{
    char cmd[32];
    sprintf(cmd,"volume %d 1\n",video_volume);
    Send_Video_Cmd(cmd);
}

//按已播时长比例绘制底部进度条
static void Video_Draw_Progress(double elapsed,double length)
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
        fill_w = (int)((double)VIDEO_PROGRESS_W * elapsed / length);
    }
    picture_fb_progress(VIDEO_PROGRESS_X,VIDEO_PROGRESS_Y,VIDEO_PROGRESS_W,VIDEO_PROGRESS_H,
                        fill_w,VIDEO_COLOR_TRACK,VIDEO_COLOR_FILL);
}

//退出时关闭播放器、管道并删除命名管道
void Video_Cleanup(void)
{
    if(fifo_fd >= 0)
    {
        write(fifo_fd,"quit\n",strlen("quit\n"));//通知mplayer退出
        close(fifo_fd);
        fifo_fd = -1;
    }
    system("killall -9 mplayer 2>/dev/null");//强制终止mplayer
    unlink("/fifo");//删除命名管道
}

//程序被Ctrl+C或kill时也要清理播放器
void Video_Signal(int sig)
{
    Video_Cleanup();
    signal(sig, SIG_DFL);
    raise(sig);
}

//只更新LCD底部 VIDEO_BAR_H 像素，用于显示播放状态栏
int Show_Video_Bar(char *pathname)
{
    int lcd_fd = open("/dev/fb0",O_RDWR);
    if(lcd_fd == -1)
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    int bmp_fd = open(pathname,O_RDONLY);
    if(bmp_fd == -1)
    {
        printf("打开图片文件失败了：%s\n",pathname);
        close(lcd_fd);
        return -1;
    }

    int *addr = (int *)mmap(NULL, 800*480*4, PROT_READ | PROT_WRITE, MAP_SHARED,lcd_fd,0);
    if(addr == MAP_FAILED)
    {
        printf("内存映射失败了\n");
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    char bmp_header[54];
    if(read(bmp_fd,bmp_header,54) != 54)
    {
        printf("读取图片格式头失败了\n");
        munmap(addr,800*480*4);
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    static unsigned char bar_rgb[800*VIDEO_BAR_H*3];
    if(read(bmp_fd,bar_rgb,800*VIDEO_BAR_H*3) != 800*VIDEO_BAR_H*3)
    {
        printf("读取图片数据失败了\n");
        munmap(addr,800*480*4);
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    //将800*120的底部状态栏写到屏幕 y=360~479
    for(int y = 0; y < VIDEO_BAR_H; y++)
    {
        for(int x = 0; x < 800; x++)
        {
            int index = ((VIDEO_BAR_H - 1 - y) * 800 + x) * 3;
            unsigned char b = bar_rgb[index];
            unsigned char g = bar_rgb[index + 1];
            unsigned char r = bar_rgb[index + 2];
            addr[(VIDEO_BAR_Y + y) * 800 + x] = b | (g << 8) | (r << 16);
        }
    }

    munmap(addr, 800*480*4);
    close(lcd_fd);
    close(bmp_fd);

    return 0;
}

//启动当前选中的视频（画面区域 800 x VIDEO_AREA_HEIGHT）
int Start_Video(void)
{
    char cmd[320];
    system("killall -9 mplayer 2>/dev/null");
    sprintf(cmd, "mplayer -slave -quiet -input file=/fifo -geometry 0:0 -zoom -x 800 -y %d \"/root/project/video/%s\" &", VIDEO_AREA_HEIGHT, video_list[video_current]);
    if(system(cmd) == -1)
    {
        printf("启动视频播放器失败了\n");
        return -1;
    }
    printf("正在播放：%d/%d %s\n", video_current + 1, video_count, video_list[video_current]);
    Video_Apply_Volume();
    return 0;
}

//播放当前选中的视频，并重置计时、时长和启动延时
static int Video_Play_Current(int *start_delay,double *elapsed,double *length,long long *last_ms)
{
    char path[256];

    sprintf(path, "/root/project/video/%s", video_list[video_current]);
    *elapsed = 0.0;
    *last_ms = video_now_ms();
    if(Start_Video() != 0)
    {
        return -1;
    }
    *length = Video_Get_Length(path);
    *start_delay = 50;
    return 0;
}

//显示对应播放状态的底部栏并重画进度条
static void Video_Show_State(int state,double elapsed,double length,int *last_pct)
{
    if(state == 1)
    {
        Show_Video_Bar("/root/project/video_bar_play.bmp");
    }
    else
    {
        Show_Video_Bar("/root/project/video_bar_pause.bmp");
    }
    Video_Draw_Progress(elapsed,length);
    if(length > 0.0)
    {
        *last_pct = (int)(elapsed * 100.0 / length);
    }
    else
    {
        *last_pct = -1;
    }
}

//清空触摸屏缓存并重置非阻塞点击状态（列表页使用阻塞接口后，清掉主循环里重复收到的事件）
static void Video_Flush_Touch(int touch_fd)
{
    struct input_event touch_event;
    while(read(touch_fd,&touch_event,sizeof(touch_event)) == sizeof(touch_event))
    {
    }
    Touch_Reset_Poll();
}

//视频列表页：返回选中的序号（0~video_count-1），-1表示返回，-2表示出错
//进入前调用者会先暂停 mplayer，避免视频画面覆盖列表
static int Video_List_Show(void)
{
    int x = 0;
    int y = 0;

    while(1)
    {
        if(picture_bmp_show("/root/project/video_list.bmp") != 0)
        {
            printf("视频列表显示失败了\n");
            return -2;
        }
        //当前视频所在行画高亮框（行高70，列表从y=60开始）
        int row_y = 60 + video_current * 70;
        picture_fb_outline(12,row_y + 4,776,62,2,0x00CC66);

        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -2;
        }
        int zone = Ui_List_Zone(x,y);
        if(zone == 9)//顶部右侧返回按钮
        {
            printf("返回视频播放界面\n");
            return -1;
        }
        if(zone >= 0 && zone < video_count)//点击了有效的视频行
        {
            printf("选择第%d部视频\n", zone + 1);
            return zone;
        }
    }
}

int video_run(void)
{
    int x = 0;
    int y = 0;
    int state = 1;//1=播放中 2=暂停中
    int start_delay = 0;
    int last_pct = -1;
    double elapsed = 0.0;
    double length = 0.0;
    long long last_ms = 0;
    int touch_fd = -1;

    if(Scan_Video() <= 0)
    {
        printf("没有找到视频文件\n");
        return -1;
    }
    video_current = 0;

    //1.创建并打开命名管道
    if(access("/fifo",F_OK) == -1)
    {
        if(mkfifo("/fifo",0777) == -1)
        {
            printf("创建命名管道失败了\n");
            return -1;
        }
    }

    fifo_fd = open("/fifo",O_RDWR);
    if(fifo_fd == -1)
    {
        printf("打开命名管道失败了\n");
        return -1;
    }

    signal(SIGINT, Video_Signal);
    signal(SIGTERM, Video_Signal);

    //2.显示视频操作界面（上方黑屏，底部两行按钮）
    if(picture_bmp_show("/root/project/video.bmp") != 0)
    {
        printf("视频界面显示失败了\n");
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }

    //3.启动视频播放器
    if(Video_Play_Current(&start_delay,&elapsed,&length,&last_ms) != 0)
    {
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }
    Video_Show_State(state,elapsed,length,&last_pct);

    touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }
    Touch_Reset_Poll();

    while(1)
    {
        //1.播放中按真实时间累计已播秒数（暂停时不累计）
        long long now_ms = video_now_ms();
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
                Video_Draw_Progress(elapsed,length);
                last_pct = pct;
            }
        }

        //3.等待播放器启动完成，避免被误判为播放结束
        if(start_delay > 0)
        {
            start_delay--;
        }
        //4.当前视频自然播放结束后，自动播放下一部
        else if(state == 1 && system("pidof mplayer >/dev/null 2>&1") != 0)
        {
            video_current++;
            if(video_current >= video_count)
            {
                video_current = 0;
            }
            if(Video_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
            {
                state = 1;
                Video_Show_State(state,elapsed,length,&last_pct);
            }
        }

        //5.触摸按键处理
        if(Touch_Poll(touch_fd,&x,&y) == 1)
        {
            int zone = Ui_Video_Zone(x,y);
            if(zone == 0)//上一部
            {
                video_current--;
                if(video_current < 0)
                {
                    video_current = video_count - 1;
                }
                if(Video_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                {
                    state = 1;
                    Video_Show_State(state,elapsed,length,&last_pct);
                }
                printf("上一部\n");
            }
            else if(zone == 1)//下一部
            {
                video_current++;
                if(video_current >= video_count)
                {
                    video_current = 0;
                }
                if(Video_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                {
                    state = 1;
                    Video_Show_State(state,elapsed,length,&last_pct);
                }
                printf("下一部\n");
            }
            else if(zone == 2)//暂停/继续
            {
                if(state == 1)
                {
                    Send_Video_Cmd("pause\n");
                    state = 2;
                    Video_Show_State(state,elapsed,length,&last_pct);
                    printf("暂停播放\n");
                }
                else if(state == 2)
                {
                    Send_Video_Cmd("pause\n");
                    state = 1;
                    Video_Show_State(state,elapsed,length,&last_pct);
                    printf("继续播放\n");
                }
            }
            else if(zone == 3)//退出
            {
                printf("退出视频播放\n");
                break;
            }
            else if(zone == 4)//快进5秒
            {
                Send_Video_Cmd("seek +5\n");
                elapsed += 5.0;
                if(length > 0.0 && elapsed > length)
                {
                    elapsed = length;
                }
                last_pct = -1;
                Video_Draw_Progress(elapsed,length);
                printf("快进5秒\n");
            }
            else if(zone == 5)//音量-
            {
                video_volume -= VIDEO_VOLUME_STEP;
                if(video_volume < 0)
                {
                    video_volume = 0;
                }
                Video_Apply_Volume();
                printf("音量：%d%%\n", video_volume);
            }
            else if(zone == 6)//音量+
            {
                video_volume += VIDEO_VOLUME_STEP;
                if(video_volume > 100)
                {
                    video_volume = 100;
                }
                Video_Apply_Volume();
                printf("音量：%d%%\n", video_volume);
            }
            else if(zone == 7)//列表
            {
                //暂停 mplayer 进程，避免视频画面继续刷新覆盖列表界面
                system("killall -19 mplayer 2>/dev/null");//SIGSTOP 暂停播放器进程
                usleep(80000);
                int pick = Video_List_Show();
                Video_Flush_Touch(touch_fd);//清掉列表操作时主循环触摸缓存里的残留事件
                if(pick == -2)
                {
                    close(touch_fd);
                    Video_Cleanup();
                    signal(SIGINT, SIG_DFL);
                    signal(SIGTERM, SIG_DFL);
                    return -1;
                }
                if(pick >= 0)//选择了新的视频
                {
                    video_current = pick;
                    if(Video_Play_Current(&start_delay,&elapsed,&length,&last_ms) == 0)
                    {
                        state = 1;
                        Video_Show_State(state,elapsed,length,&last_pct);
                    }
                }
                else//返回视频播放页
                {
                    if(picture_bmp_show("/root/project/video.bmp") != 0)
                    {
                        close(touch_fd);
                        Video_Cleanup();
                        signal(SIGINT, SIG_DFL);
                        signal(SIGTERM, SIG_DFL);
                        return -1;
                    }
                    system("killall -18 mplayer 2>/dev/null");//SIGCONT 恢复播放器进程（原本暂停的仍保持暂停）
                    Video_Show_State(state,elapsed,length,&last_pct);
                }
                last_ms = video_now_ms();//列表停留期间不计入已播时长
            }
        }

        usleep(30000);
    }

    close(touch_fd);
    Video_Cleanup();
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);

    return 0;
}
