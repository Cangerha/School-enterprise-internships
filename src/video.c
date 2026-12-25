#include "main.h"
#include <string.h>
#include <signal.h>

static int fifo_fd = -1;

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

int video_run(void)
{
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

    //2.显示视频操作界面（上方黑屏，底部四个按钮）
    if(picture_bmp_show("/root/project/video.bmp") != 0)
    {
        printf("视频界面显示失败了\n");
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }

    //3.启动视频播放器
    system("killall -9 mplayer 2>/dev/null");
    if(system("mplayer -slave -quiet -input file=/fifo -geometry 0:0 -zoom -x 800 -y 400 /root/project/1.avi &") == -1)
    {
        printf("启动视频播放器失败了\n");
        Video_Cleanup();
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }

    int x = 0;
    int y = 0;
    int state = 1;//1=播放中 2=暂停中

    while(1)
    {
        if(Get_Touch_Data(&x,&y) != 0)
        {
            printf("读取触摸屏数据失败了\n");
            Video_Cleanup();
            signal(SIGINT, SIG_DFL);
            signal(SIGTERM, SIG_DFL);
            return -1;
        }

        //视频自然播放结束后退出，回到主界面
        if(system("pidof mplayer >/dev/null 2>&1") != 0)
        {
            printf("视频播放结束\n");
            break;
        }

        //4.底部四个按钮
        if(x > 0 && x < 200 && y > 400 && y < 480)//暂停
        {
            if(state == 1)
            {
                Send_Video_Cmd("pause\n");
                state = 2;
                if(Show_Video_Bar("/root/project/video_bar_pause.bmp") != 0)
                {
                    printf("视频状态栏显示失败了\n");
                }
                printf("暂停播放\n");
            }
        }
        else if(x > 200 && x < 400 && y > 400 && y < 480)//继续播放
        {
            if(state == 2)
            {
                Send_Video_Cmd("pause\n");
                state = 1;
                if(Show_Video_Bar("/root/project/video_bar_play.bmp") != 0)
                {
                    printf("视频状态栏显示失败了\n");
                }
                printf("继续播放\n");
            }
        }
        else if(x > 400 && x < 600 && y > 400 && y < 480)//快进5秒
        {
            Send_Video_Cmd("seek +5\n");
            printf("快进5秒\n");
        }
        else if(x > 600 && x < 800 && y > 400 && y < 480)//退出
        {
            printf("退出视频播放\n");
            break;
        }
    }

    Video_Cleanup();
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);

    return 0;
}
