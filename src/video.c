#include "main.h"
#include <string.h>
#include <dirent.h>
#include <signal.h>

#define MAX_VIDEO 20

static char video_list[MAX_VIDEO][128];
static int video_count = 0;
static int video_current = 0;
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

//只更新LCD底部80像素，用于显示播放状态栏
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

    static unsigned char bar_rgb[800*80*3];
    if(read(bmp_fd,bar_rgb,800*80*3) != 800*80*3)
    {
        printf("读取图片数据失败了\n");
        munmap(addr,800*480*4);
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    //将800*80的底部状态栏写到屏幕y=400~479
    for(int y = 0; y < 80; y++)
    {
        for(int x = 0; x < 800; x++)
        {
            int index = ((79 - y) * 800 + x) * 3;
            unsigned char b = bar_rgb[index];
            unsigned char g = bar_rgb[index + 1];
            unsigned char r = bar_rgb[index + 2];
            addr[(400 + y) * 800 + x] = b | (g << 8) | (r << 16);
        }
    }

    munmap(addr, 800*480*4);
    close(lcd_fd);
    close(bmp_fd);

    return 0;
}

//启动当前选中的视频
int Start_Video(void)
{
    char cmd[256];
    system("killall -9 mplayer 2>/dev/null");
    sprintf(cmd, "mplayer -slave -quiet -input file=/fifo -geometry 0:0 -zoom -x 800 -y 400 \"/root/project/video/%s\" &", video_list[video_current]);
    if(system(cmd) == -1)
    {
        printf("启动视频播放器失败了\n");
        return -1;
    }
    printf("正在播放：%d/%d %s\n", video_current + 1, video_count, video_list[video_current]);
    return 0;
}

int video_run(void)
{
    int x = 0;
    int y = 0;
    int state = 1;//1=播放中 2=暂停中
    int start_delay = 0;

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

    //2.显示视频操作界面（上方黑屏，底部五个按钮）
    if(picture_bmp_show("/root/project/video.bmp") != 0)
    {
        printf("视频界面显示失败了\n");
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }

    //3.启动视频播放器
    if(Start_Video() != 0)
    {
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }
    start_delay = 50;

    int touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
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
        //等待播放器启动完成，避免被误判为播放结束
        if(start_delay > 0)
        {
            start_delay--;
        }
        //当前视频自然播放结束后，自动播放下一部
        else if(state == 1 && system("pidof mplayer >/dev/null 2>&1") != 0)
        {
            video_current++;
            if(video_current >= video_count)
            {
                video_current = 0;
            }
            if(Start_Video() == 0)
            {
                state = 1;
                start_delay = 50;
                Show_Video_Bar("/root/project/video_bar_play.bmp");
            }
        }

        if(Touch_Poll(touch_fd,&x,&y) == 1)
        {
            if(x > 0 && x < 160 && y > 400 && y < 480)//左侧：上一部
            {
                video_current--;
                if(video_current < 0)
                {
                    video_current = video_count - 1;
                }
                if(Start_Video() == 0)
                {
                    state = 1;
                    start_delay = 50;
                    Show_Video_Bar("/root/project/video_bar_play.bmp");
                }
                printf("上一部\n");
            }
            else if(x > 160 && x < 320 && y > 400 && y < 480)//下一部
            {
                video_current++;
                if(video_current >= video_count)
                {
                    video_current = 0;
                }
                if(Start_Video() == 0)
                {
                    state = 1;
                    start_delay = 50;
                    Show_Video_Bar("/root/project/video_bar_play.bmp");
                }
                printf("下一部\n");
            }
            else if(x > 320 && x < 480 && y > 400 && y < 480)//暂停/继续
            {
                if(state == 1)
                {
                    Send_Video_Cmd("pause\n");
                    state = 2;
                    Show_Video_Bar("/root/project/video_bar_pause.bmp");
                    printf("暂停播放\n");
                }
                else if(state == 2)
                {
                    Send_Video_Cmd("pause\n");
                    state = 1;
                    Show_Video_Bar("/root/project/video_bar_play.bmp");
                    printf("继续播放\n");
                }
            }
            else if(x > 480 && x < 640 && y > 400 && y < 480)//快进5秒
            {
                Send_Video_Cmd("seek +5\n");
                printf("快进5秒\n");
            }
            else if(x > 640 && x < 800 && y > 400 && y < 480)//退出
            {
                printf("退出视频播放\n");
                break;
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
