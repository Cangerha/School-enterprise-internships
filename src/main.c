#include "main.h"
#include "plane_war.h"
#include "music.h"
#include "video.h"

//检查幻灯片播放期间是否有触摸按下/松开
int Touch_Check_Slideshow(int touch_fd,int *pressed,int *released)
{
    struct input_event touch_event;
    while(read(touch_fd,&touch_event,sizeof(touch_event)) == sizeof(touch_event))
    {
        if(touch_event.type == EV_KEY && touch_event.code == BTN_TOUCH)
        {
            if(touch_event.value == 1)
            {
                *pressed = 1;
            }
            else if(touch_event.value == 0 && *pressed == 1)
            {
                *released = 1;
            }
        }
    }
    return 0;
}

//幻灯片播放：播放过程中触摸一次可提前返回主界面
void Play_Slideshow(void)
{
    int touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    int pressed = 0;
    int released = 0;
    int interrupted = 0;

    for(int num = 1; num <= 3 && interrupted == 0; num++)
    {
        char buf[64];
        sprintf(buf,"/root/project/%d.bmp",num);
        if(picture_bmp_show(buf) != 0)
        {
            printf("幻灯片图片显示失败了：%s\n",buf);
            break;
        }

        //每50ms检查一次触摸，总共等待1秒
        for(int t = 0; t < 20; t++)
        {
            usleep(50000);
            if(touch_fd >= 0)
            {
                Touch_Check_Slideshow(touch_fd,&pressed,&released);
                if(pressed == 1)
                {
                    interrupted = 1;
                    break;
                }
            }
        }
    }

    if(touch_fd >= 0)
    {
        //提前退出时等待手指松开，避免残留事件影响主界面点击
        while(interrupted == 1 && released == 0)
        {
            usleep(10000);
            Touch_Check_Slideshow(touch_fd,&pressed,&released);
        }

        struct input_event touch_event;
        while(read(touch_fd,&touch_event,sizeof(touch_event)) == sizeof(touch_event)){}
        close(touch_fd);
    }
}

int main()
{
    //0.开机动画
    if(picture_bmp_show("/root/project/boot1.bmp") != 0)
    {
        printf("开机动画1显示失败了\n");
        return -1;
    }
    sleep(1);
    if(picture_bmp_show("/root/project/boot2.bmp") != 0)
    {
        printf("开机动画2显示失败了\n");
        return -1;
    }
    sleep(1);

    //0.登录界面
    if(picture_bmp_show("/root/project/login.bmp") != 0)
    {
        printf("登录界面显示失败了\n");
        return -1;
    }
    printf("请触摸屏幕登录\n");
    int x = 0,y = 0;
    if(Get_Touch_Data(&x,&y) != 0)
    {
        return -1;
    }
    printf("登录成功\n");

    //0.手势滑动条
    if(picture_bmp_show("/root/project/slide.bmp") != 0)
    {
        printf("手势滑动条显示失败了\n");
        return -1;
    }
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
        if(picture_bmp_show("/root/project/main.bmp") != 0)
        {
            printf("主界面显示失败了\n");
            return -1;
        }
        if(Get_Touch_Data(&x,&y) != 0)//等待你触摸屏幕
        {
            return -1;
        }

        if(x > 0 && x < 400 && y > 0 && y < 240)//左上：幻灯片
        {
            printf("幻灯片播放\n");
            Play_Slideshow();
        }
        else if(x > 400 && x < 800 && y > 0 && y < 240)//右上：相册
        {
            printf("浏览图片界面\n");
            if(picture_bmp_browse() != 0)
            {
                return -1;
            }
        }
        else if(x > 0 && x < 267 && y > 240 && y < 480)//左下：音乐
        {
            printf("进入音乐界面\n");
            if(music_run() != 0)
            {
                printf("音乐程序启动失败\n");
            }
            continue;
        }
        else if(x > 267 && x < 533 && y > 240 && y < 480)//中下：视频
        {
            printf("进入视频界面\n");
            if(video_run() != 0)
            {
                printf("视频程序启动失败\n");
            }
            continue;
        }
        else if(x > 533 && x < 800 && y > 240 && y < 480)//右下：飞机大战
        {
            printf("进入飞机大战\n");
            if(plane_war_run() != 0)
            {
                printf("飞机大战启动失败\n");
            }
            continue;
        }
    }

    return 0;
}
