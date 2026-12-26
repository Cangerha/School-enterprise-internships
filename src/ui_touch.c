#include "main.h"
#include "ui_touch.h"

#define UI_TOUCH_QUEUE_SIZE 128

static UiTouchEvent touch_queue[UI_TOUCH_QUEUE_SIZE];
static int queue_head = 0;
static int queue_tail = 0;

static int touch_last_x = 0;
static int touch_last_y = 0;
static int touch_have_x = 0;
static int touch_have_y = 0;
static int touch_down = 0;
static int touch_reported_down = 0;
static int touch_position_changed = 0;

static void UiTouch_Push(int type,int x,int y)
{
    int next = (queue_tail + 1) % UI_TOUCH_QUEUE_SIZE;
    if(next == queue_head)//队列满则丢弃最旧事件
    {
        return;
    }
    touch_queue[queue_tail].type = type;
    touch_queue[queue_tail].x = x;
    touch_queue[queue_tail].y = y;
    queue_tail = next;
}

void UiTouch_Reset(void)
{
    queue_head = 0;
    queue_tail = 0;
    touch_down = 0;
    touch_reported_down = 0;
    touch_position_changed = 0;
}

void UiTouch_Flush(int touch_fd)
{
    struct input_event ev;
    while(read(touch_fd,&ev,sizeof(ev)) == sizeof(ev))
    {
    }
    UiTouch_Reset();
}

//把一条输入事件转换成按下/移动/松开事件
static void UiTouch_HandleEvent(struct input_event *ev)
{
    if(ev->type == EV_ABS && ev->code == ABS_X)
    {
        touch_last_x = ev->value * 800 / 1024;
        touch_have_x = 1;
        touch_position_changed = 1;
    }
    else if(ev->type == EV_ABS && ev->code == ABS_Y)
    {
        touch_last_y = ev->value * 480 / 600;
        touch_have_y = 1;
        touch_position_changed = 1;
    }
    else if(ev->type == EV_KEY && ev->code == BTN_TOUCH)
    {
        touch_down = ev->value != 0;
    }
    else if(ev->type == EV_SYN && ev->code == SYN_REPORT)
    {
        if(touch_have_x && touch_have_y)
        {
            if(touch_down != touch_reported_down)
            {
                int type = touch_down ? UI_TOUCH_DOWN : UI_TOUCH_UP;
                UiTouch_Push(type,touch_last_x,touch_last_y);
                touch_reported_down = touch_down;
            }
            else if(touch_down && touch_position_changed)
            {
                UiTouch_Push(UI_TOUCH_MOVE,touch_last_x,touch_last_y);
            }
        }
        touch_position_changed = 0;
    }
}

int UiTouch_Read(int touch_fd,UiTouchEvent *event)
{
    //先处理队列里已有的事件
    if(queue_head != queue_tail)
    {
        *event = touch_queue[queue_head];
        queue_head = (queue_head + 1) % UI_TOUCH_QUEUE_SIZE;
        return 1;
    }

    struct input_event ev;
    if(read(touch_fd,&ev,sizeof(ev)) == sizeof(ev))
    {
        UiTouch_HandleEvent(&ev);
    }
    if(queue_head != queue_tail)
    {
        *event = touch_queue[queue_head];
        queue_head = (queue_head + 1) % UI_TOUCH_QUEUE_SIZE;
        return 1;
    }
    return 0;
}
