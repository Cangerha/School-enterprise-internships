#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <linux/input.h>
#include <sys/mman.h>

int Get_Touch_Data(int *x,int *y)
{
      //1.打开触摸屏文件
    int touch_fd = open("/dev/input/event0",O_RDWR);
    if(touch_fd == -1)//说明失败
    {
        printf("打开触摸屏文件失败了\n");
        return -1;
    }

    int num = 0;

    struct input_event touch_event;

    while(1)//死循环
    {
        //2.读取触摸屏文件数据
        read(touch_fd,&touch_event,sizeof(struct input_event));//读一个数据

        //3.筛选我们想要的数据
        if(touch_event.type == EV_ABS)//说明这个数据是触摸屏
        {
            if(touch_event.code == ABS_X)//说明这个数据是X轴坐标
            {
                *x = touch_event.value*800/1024;
                num++;
            }
            else if(touch_event.code == ABS_Y)//说明这个数据是Y轴坐标
            {
                *y = touch_event.value*480/600;
                num++;
            }
        }

        //4.打印坐标
        if(num == 2)
        {
            break;
        }
    }

    //5.关闭触摸屏文件
    close(touch_fd);

}

int main()
{
    int x = 0,y = 0;

    while(1)
    {
        Get_Touch_Data(&x,&y);
        if(x > 0 && x < 400 && y > 0 && y < 240)
        {
            system("mplayer 1.mp3 &");//&表示后台播放
        }
        else if(x > 400 && x < 800 && y > 0 && y < 240)
        {
            system("killall -SIGSTOP mplayer");//停止mplayer
        }
        else if(x > 0 && x < 400 && y > 240 && y < 480)
        {
            system("killall -18 mplayer");//强制终止mplayer
        }
        else if(x > 400 && x < 800 && y > 240 && y < 480)
        {
            system("killall -9 mplayer");//强制终止mplayer
            break;

        }
    }
    return 0;
}