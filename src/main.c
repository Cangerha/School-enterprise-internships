#include "main.h"
#include "plane_war.h"
#include "music.h"
#include "video.h"
#include "menu.h"
#include "ui_hit.h"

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
        sprintf(buf,"/root/project/slideshow/%d.bmp",num);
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
    setvbuf(stdout,NULL,_IONBF,0);//日志实时输出，方便调试与演示

    //0.开机动画（组员 A 的新开机动画；失败时回退到旧文字扫光）
    if(boot_animation_play() != 0)
    {
        picture_bmp_shine("/root/project/boot/boot1.bmp",1);
        picture_bmp_shine("/root/project/boot/boot2.bmp",1);
    }

    //0.登录界面：壁纸时钟 + 上滑解锁 + 九点手势/6位数字密码（共用 password.txt）
    int x = 0,y = 0;
    if(login_run("/root/project/password.txt") != 0)
    {
        printf("登录失败\n");
        return -1;
    }
    printf("密码正确，登录成功\n");

    //1.主界面：左侧为 Logo，右侧为“实用工具”/“游戏”两个按钮
    //2.触摸屏：点击右侧按钮进入对应二级菜单，菜单返回后重新显示主界面；
    //  点击 Logo 或空白区域只保持当前界面继续等待点击，不重播扫光
    while(1)
    {
        if(picture_bmp_shine_wait_touch("/root/project/menu/main.bmp",PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR,&x,&y) != 0)
        {
            printf("主界面显示失败了\n");
            return -1;
        }

        while(1)
        {
            int zone = Ui_Main_Zone(x,y);
            if(zone == 0)//右侧上方：实用工具
            {
                printf("进入实用工具\n");
                tools_menu_run();
                break;
            }
            if(zone == 1)//右侧下方：游戏
            {
                printf("进入游戏\n");
                game_menu_run();
                break;
            }
            //点击非按钮区域：保持主界面显示，直接等待下一次点击
            if(picture_bmp_show("/root/project/menu/main.bmp") != 0)
            {
                printf("主界面显示失败了\n");
                return -1;
            }
            if(Get_Touch_Data(&x,&y) != 0)
            {
                return -1;
            }
        }
    }

    return 0;
}
