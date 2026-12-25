#include "main.h"

//滑动手势判断参数
#define SWIPE_START_MAX 400
#define SWIPE_END_MIN 500
#define SWIPE_MIN_DISTANCE 200
#define GESTURE_MIN_DISTANCE 100

//保存最近一次收到的触摸坐标，避免连续点击同一位置时收不到ABS事件
static int last_x = 0;
static int last_y = 0;
static int have_x = 0;
static int have_y = 0;

//非阻塞触摸检测状态
static int poll_down = 0;
static int poll_press_x = 0;
static int poll_press_y = 0;

void Touch_Reset_Poll(void)
{
    poll_down = 0;
    poll_press_x = 0;
    poll_press_y = 0;
}

//读取一次非阻塞触摸事件，松手完成一次点击时返回1
int Touch_Poll(int touch_fd,int *x,int *y)
{
    struct input_event touch_event;
    int clicked = 0;

    while(read(touch_fd,&touch_event,sizeof(touch_event)) == sizeof(touch_event))
    {
        if(touch_event.type == EV_ABS)
        {
            if(touch_event.code == ABS_X)
            {
                last_x = touch_event.value*800/1024;
                have_x = 1;
            }
            else if(touch_event.code == ABS_Y)
            {
                last_y = touch_event.value*480/600;
                have_y = 1;
            }
        }
        else if(touch_event.type == EV_KEY && touch_event.code == BTN_TOUCH)
        {
            if(touch_event.value == 1)//按下
            {
                poll_down = 1;
                if(have_x == 1 && have_y == 1)
                {
                    poll_press_x = last_x;
                    poll_press_y = last_y;
                }
            }
            else if(touch_event.value == 0 && poll_down == 1)//松手
            {
                poll_down = 0;
                if(have_x == 1 && have_y == 1)
                {
                    *x = poll_press_x;
                    *y = poll_press_y;
                    clicked = 1;
                }
            }
        }
    }

    return clicked;
}

//获取一次完整的触摸坐标
int Get_Touch_Data(int *x,int *y)
{
    //1.打开触摸屏文件
    int touch_fd = open("/dev/input/event0",O_RDONLY);
    if(touch_fd == -1)//说明失败
    {
        printf("打开触摸屏文件失败了\n");
        return -1;
    }

    struct input_event touch_event;

    while(1)//死循环
    {
        //2.读取触摸屏文件数据
        if(read(touch_fd,&touch_event,sizeof(struct input_event)) != sizeof(struct input_event))
        {
            printf("读取触摸屏数据失败了\n");
            close(touch_fd);
            return -1;
        }

        //3.筛选我们想要的数据
        if(touch_event.type == EV_ABS)//说明这个数据是触摸屏
        {
            if(touch_event.code == ABS_X)//说明这个数据是X轴坐标
            {
                last_x = touch_event.value*800/1024;
                have_x = 1;
            }
            else if(touch_event.code == ABS_Y)//说明这个数据是Y轴坐标
            {
                last_y = touch_event.value*480/600;
                have_y = 1;
            }
        }

        //4.等待松手，并且之前已经收到过X、Y坐标
        if(touch_event.type == EV_KEY && touch_event.code == BTN_TOUCH && touch_event.value == 0)
        {
            if(have_x == 1 && have_y == 1)
            {
                *x = last_x;
                *y = last_y;
                break;
            }
        }
    }

    //5.关闭触摸屏文件
    close(touch_fd);

    return 0;
}

//获取一次从左向右的滑动手势（返回1表示滑动成功，-1表示失败）
int Get_Touch_Swipe(void)
{
    //1.打开触摸屏文件
    int touch_fd = open("/dev/input/event0",O_RDONLY);
    if(touch_fd == -1)//说明失败
    {
        printf("打开触摸屏文件失败了\n");
        return -1;
    }

    int start_x = -1;

    struct input_event touch_event;

    while(1)//死循环
    {
        //2.读取触摸屏文件数据
        if(read(touch_fd,&touch_event,sizeof(struct input_event)) != sizeof(struct input_event))
        {
            printf("读取触摸屏数据失败了\n");
            close(touch_fd);
            return -1;
        }

        //3.获取X、Y坐标
        if(touch_event.type == EV_ABS)
        {
            if(touch_event.code == ABS_X)
            {
                last_x = touch_event.value*800/1024;
                have_x = 1;
            }
            else if(touch_event.code == ABS_Y)
            {
                last_y = touch_event.value*480/600;
                have_y = 1;
            }
        }

        //4.记录按下位置，松手时判断是否从左向右滑动
        if(touch_event.type == EV_KEY && touch_event.code == BTN_TOUCH)
        {
            if(touch_event.value == 1)//按下
            {
                if(have_x == 1 && have_y == 1)
                {
                    start_x = last_x;
                }
            }
            else if(touch_event.value == 0)//松手
            {
                if(start_x >= 0 && have_x == 1 && have_y == 1
                   && start_x < SWIPE_START_MAX && last_x > SWIPE_END_MIN
                   && last_y > 0 && last_y < 480
                   && (last_x - start_x) > SWIPE_MIN_DISTANCE)
                {
                    printf("手势滑动成功\n");
                    close(touch_fd);
                    return 1;
                }
                start_x = -1;
            }
        }
    }
}

//获取一次滑动手势：左滑返回GESTURE_LEFT，右滑返回GESTURE_RIGHT，上滑返回GESTURE_UP
int Get_Touch_Gesture(void)
{
    //1.打开触摸屏文件
    int touch_fd = open("/dev/input/event0",O_RDONLY);
    if(touch_fd == -1)//说明失败
    {
        printf("打开触摸屏文件失败了\n");
        return -1;
    }

    int start_x = -1;
    int start_y = -1;

    struct input_event touch_event;

    while(1)//死循环
    {
        //2.读取触摸屏文件数据
        if(read(touch_fd,&touch_event,sizeof(struct input_event)) != sizeof(struct input_event))
        {
            printf("读取触摸屏数据失败了\n");
            close(touch_fd);
            return -1;
        }

        //3.获取X、Y坐标
        if(touch_event.type == EV_ABS)
        {
            if(touch_event.code == ABS_X)
            {
                last_x = touch_event.value*800/1024;
                have_x = 1;
            }
            else if(touch_event.code == ABS_Y)
            {
                last_y = touch_event.value*480/600;
                have_y = 1;
            }
        }

        //4.记录按下位置，松手时判断滑动方向
        if(touch_event.type == EV_KEY && touch_event.code == BTN_TOUCH)
        {
            if(touch_event.value == 1)//按下
            {
                if(have_x == 1 && have_y == 1)
                {
                    start_x = last_x;
                    start_y = last_y;
                }
            }
            else if(touch_event.value == 0)//松手
            {
                if(start_x >= 0 && start_y >= 0 && have_x == 1 && have_y == 1)
                {
                    int dx = last_x - start_x;
                    int dy = last_y - start_y;

                    //左右滑动切换图片
                    if(abs(dx) > abs(dy) && abs(dx) > GESTURE_MIN_DISTANCE)
                    {
                        if(dx > 0)
                        {
                            close(touch_fd);
                            return GESTURE_RIGHT;
                        }
                        else
                        {
                            close(touch_fd);
                            return GESTURE_LEFT;
                        }
                    }
                    //向上滑动退出浏览
                    if(abs(dy) > abs(dx) && abs(dy) > GESTURE_MIN_DISTANCE && dy < 0)
                    {
                        close(touch_fd);
                        return GESTURE_UP;
                    }
                }
                start_x = -1;
                start_y = -1;
            }
        }
    }
}
