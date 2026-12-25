#include "main.h"
#include <string.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <math.h>
#include <sys/ioctl.h>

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

/* ---------------- 多手势识别 ---------------- */

#define TOUCH_MAX_FINGERS 5
#define TOUCH_SCREEN_WIDTH 800
#define TOUCH_SCREEN_HEIGHT 480
#define TOUCH_RAW_DEFAULT_WIDTH 1024
#define TOUCH_RAW_DEFAULT_HEIGHT 600

#define TOUCH_TAP_TIMEOUT_MS 350            //单击等待双击的时间窗口
#define TOUCH_TAP_MAX_MS 450                //按下到松手超过该时间不算点击
#define TOUCH_LONG_PRESS_MS 600             //单指长按时间
#define TOUCH_TWO_FINGER_LONG_PRESS_MS 600  //双指长按时间
#define TOUCH_TAP_SLOP 25                   //点击/长按允许偏移
#define TOUCH_DOUBLE_TAP_SLOP 80            //两次点击允许的位置偏差
#define TOUCH_SWIPE_MIN_DISTANCE 100        //滑动手势最小距离
#define TOUCH_SWIPE_MAX_MS 600              //滑动手势最大时长
#define TOUCH_DRAG_DELAY_MS 160             //移动超过阈值后开始拖动事件的延迟
#define TOUCH_DRAG_STEP 2                   //拖动事件最小位移
#define TOUCH_PINCH_SCALE_DELTA 0.12f       //缩放判定阈值
#define TOUCH_PINCH_MIN_DISTANCE 30         //缩放最小间距变化（像素）
#define TOUCH_PINCH_MIN_START_DISTANCE 20   //起始双指距离太近不判定缩放
#define TOUCH_PINCH_CHANGE_SCALE 0.01f      //缩放更新事件阈值
#define TOUCH_PINCH_CHANGE_ANGLE 1.0f       //旋转更新事件阈值（度）
#define TOUCH_EVENT_QUEUE_SIZE 32
#define TOUCH_PI 3.14159265358979323846f

typedef struct
{
    int x;
    int y;
} TouchPoint;

typedef struct
{
    int slot;

    //协议B（ABS_MT_SLOT/ABS_MT_TRACKING_ID）
    int slot_active[TOUCH_MAX_FINGERS];
    int slot_have_x[TOUCH_MAX_FINGERS];
    int slot_have_y[TOUCH_MAX_FINGERS];
    int slot_raw_x[TOUCH_MAX_FINGERS];
    int slot_raw_y[TOUCH_MAX_FINGERS];

    //单点触摸（BTN_TOUCH + ABS_X/ABS_Y）
    int single_down;
    int single_have_x;
    int single_have_y;
    int single_raw_x;
    int single_raw_y;

    //没有SLOT/TRACKING_ID时的多点回退
    int mt_down;
    int mt_have_x;
    int mt_have_y;
    int mt_raw_x;
    int mt_raw_y;

    //协议A（SYN_MT_REPORT分隔）
    int proto_a;
    int proto_b;
    int a_have_x;
    int a_have_y;
    int a_raw_x;
    int a_raw_y;
    TouchPoint a_points[TOUCH_MAX_FINGERS];
    int a_count;

    //坐标范围
    int min_x;
    int max_x;
    int min_y;
    int max_y;
} TouchReader;

typedef struct
{
    int active;
    int count;
    long long down_time;

    int start_x;
    int start_y;
    int last_x;
    int last_y;

    int start_dist;
    int last_dist;
    float start_angle;
    float last_angle;

    int moved;
    int center_moved;
    long long move_start_time;

    int dragging;
    int drag_last_x;
    int drag_last_y;

    int long_sent;
    int two_long_sent;

    int pinching;
    int pinch_type;
    float pinch_last_scale;
    float pinch_last_angle;
    int pinch_last_x;
    int pinch_last_y;

    int suppress_tap;
    int candidate_active;

    //单击延迟返回，用于和下一次点击组成双击
    int pending_tap;
    long long pending_tap_time;
    int pending_tap_x;
    int pending_tap_y;
} TouchRecognizer;

static TouchReader touch_reader;
static TouchRecognizer touch_rec;
static int touch_prepared_fd = -1;
static int touch_wait_fd = -1;

static TouchGesture touch_queue[TOUCH_EVENT_QUEUE_SIZE];
static int touch_queue_head = 0;
static int touch_queue_tail = 0;
static int touch_queue_count = 0;

static long long touch_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}

static void touch_queue_clear(void)
{
    touch_queue_head = 0;
    touch_queue_tail = 0;
    touch_queue_count = 0;
}

static void touch_queue_push(const TouchGesture *gesture)
{
    if(touch_queue_count >= TOUCH_EVENT_QUEUE_SIZE)
    {
        touch_queue_head = (touch_queue_head+1)%TOUCH_EVENT_QUEUE_SIZE;
        touch_queue_count--;
    }
    touch_queue[touch_queue_tail] = *gesture;
    touch_queue_tail = (touch_queue_tail+1)%TOUCH_EVENT_QUEUE_SIZE;
    touch_queue_count++;
}

static int touch_queue_pop(TouchGesture *gesture)
{
    if(touch_queue_count <= 0)
    {
        return 0;
    }
    *gesture = touch_queue[touch_queue_head];
    touch_queue_head = (touch_queue_head+1)%TOUCH_EVENT_QUEUE_SIZE;
    touch_queue_count--;
    return 1;
}

static void touch_emit(int type,int phase,int fingers,
                       int x,int y,int start_x,int start_y,
                       int distance,float scale,float angle)
{
    TouchGesture gesture;
    memset(&gesture,0,sizeof(gesture));
    gesture.type = type;
    gesture.phase = phase;
    gesture.fingers = fingers;
    gesture.x = x;
    gesture.y = y;
    gesture.start_x = start_x;
    gesture.start_y = start_y;
    gesture.dx = x - start_x;
    gesture.dy = y - start_y;
    gesture.distance = distance;
    gesture.scale = scale;
    gesture.angle = angle;
    touch_queue_push(&gesture);
}

static void touch_sort_points(TouchPoint *points,int count)
{
    for(int i = 0; i < count; i++)
    {
        for(int j = i+1; j < count; j++)
        {
            if(points[j].x < points[i].x ||
               (points[j].x == points[i].x && points[j].y < points[i].y))
            {
                TouchPoint temp = points[i];
                points[i] = points[j];
                points[j] = temp;
            }
        }
    }
}

static void touch_geometry(const TouchPoint *points,int count,
                           int *cx,int *cy,int *distance,float *angle)
{
    if(count <= 0)
    {
        *cx = 0;
        *cy = 0;
        *distance = 0;
        *angle = 0.0f;
        return;
    }
    if(count == 1)
    {
        *cx = points[0].x;
        *cy = points[0].y;
        *distance = 0;
        *angle = 0.0f;
        return;
    }

    int dx = points[1].x - points[0].x;
    int dy = points[1].y - points[0].y;
    *cx = (points[0].x + points[1].x)/2;
    *cy = (points[0].y + points[1].y)/2;
    *distance = (int)(sqrtf((float)(dx*dx + dy*dy)) + 0.5f);
    *angle = atan2f((float)dy,(float)dx)*180.0f/TOUCH_PI;
}

static float touch_angle_delta(float angle,float base)
{
    float delta = angle - base;
    while(delta > 180.0f)
    {
        delta -= 360.0f;
    }
    while(delta < -180.0f)
    {
        delta += 360.0f;
    }
    return delta;
}

static int touch_swipe_direction(int dx,int dy)
{
    if(abs(dx) >= abs(dy))
    {
        if(dx > 0 && abs(dx) >= TOUCH_SWIPE_MIN_DISTANCE)
        {
            return GESTURE_RIGHT;
        }
        if(dx < 0 && abs(dx) >= TOUCH_SWIPE_MIN_DISTANCE)
        {
            return GESTURE_LEFT;
        }
    }
    else
    {
        if(dy > 0 && abs(dy) >= TOUCH_SWIPE_MIN_DISTANCE)
        {
            return GESTURE_DOWN;
        }
        if(dy < 0 && abs(dy) >= TOUCH_SWIPE_MIN_DISTANCE)
        {
            return GESTURE_UP;
        }
    }
    return GESTURE_NONE;
}

static int touch_map_axis(int value,int min,int max,int out_max)
{
    if(max <= min)
    {
        if(value < 0)
        {
            return 0;
        }
        if(value > out_max)
        {
            return out_max;
        }
        return value;
    }
    long long mapped = (long long)(value - min)*out_max/(max - min);
    if(mapped < 0)
    {
        mapped = 0;
    }
    if(mapped > out_max)
    {
        mapped = out_max;
    }
    return (int)mapped;
}

static void touch_reader_setup(TouchReader *reader,int fd)
{
    memset(reader,0,sizeof(*reader));
    reader->min_x = 0;
    reader->max_x = TOUCH_RAW_DEFAULT_WIDTH - 1;
    reader->min_y = 0;
    reader->max_y = TOUCH_RAW_DEFAULT_HEIGHT - 1;

    if(fd < 0)
    {
        return;
    }

    struct input_absinfo info;
    if(ioctl(fd,EVIOCGABS(ABS_X),&info) == 0 && info.maximum > info.minimum)
    {
        reader->min_x = info.minimum;
        reader->max_x = info.maximum;
    }
    else if(ioctl(fd,EVIOCGABS(ABS_MT_POSITION_X),&info) == 0 && info.maximum > info.minimum)
    {
        reader->min_x = info.minimum;
        reader->max_x = info.maximum;
    }

    if(ioctl(fd,EVIOCGABS(ABS_Y),&info) == 0 && info.maximum > info.minimum)
    {
        reader->min_y = info.minimum;
        reader->max_y = info.maximum;
    }
    else if(ioctl(fd,EVIOCGABS(ABS_MT_POSITION_Y),&info) == 0 && info.maximum > info.minimum)
    {
        reader->min_y = info.minimum;
        reader->max_y = info.maximum;
    }
}

static int touch_reader_map_x(const TouchReader *reader,int raw)
{
    return touch_map_axis(raw,reader->min_x,reader->max_x,TOUCH_SCREEN_WIDTH-1);
}

static int touch_reader_map_y(const TouchReader *reader,int raw)
{
    return touch_map_axis(raw,reader->min_y,reader->max_y,TOUCH_SCREEN_HEIGHT-1);
}

static void touch_reader_handle_event(TouchReader *reader,const struct input_event *event)
{
    if(event->type == EV_ABS)
    {
        if(event->code == ABS_X)
        {
            reader->single_raw_x = event->value;
            reader->single_have_x = 1;
        }
        else if(event->code == ABS_Y)
        {
            reader->single_raw_y = event->value;
            reader->single_have_y = 1;
        }
        else if(event->code == ABS_MT_SLOT)
        {
            if(event->value >= 0 && event->value < TOUCH_MAX_FINGERS)
            {
                reader->slot = event->value;
            }
            reader->proto_b = 1;
        }
        else if(event->code == ABS_MT_TRACKING_ID)
        {
            if(!reader->proto_a)
            {
                reader->proto_b = 1;
            }
            if(reader->slot >= 0 && reader->slot < TOUCH_MAX_FINGERS)
            {
                reader->slot_active[reader->slot] = (event->value >= 0);
            }
        }
        else if(event->code == ABS_MT_POSITION_X)
        {
            reader->mt_raw_x = event->value;
            reader->mt_have_x = 1;
            reader->mt_down = 1;
            if(reader->slot >= 0 && reader->slot < TOUCH_MAX_FINGERS)
            {
                reader->slot_raw_x[reader->slot] = event->value;
                reader->slot_have_x[reader->slot] = 1;
            }
            reader->a_raw_x = event->value;
            reader->a_have_x = 1;
        }
        else if(event->code == ABS_MT_POSITION_Y)
        {
            reader->mt_raw_y = event->value;
            reader->mt_have_y = 1;
            reader->mt_down = 1;
            if(reader->slot >= 0 && reader->slot < TOUCH_MAX_FINGERS)
            {
                reader->slot_raw_y[reader->slot] = event->value;
                reader->slot_have_y[reader->slot] = 1;
            }
            reader->a_raw_y = event->value;
            reader->a_have_y = 1;
        }
    }
    else if(event->type == EV_KEY && event->code == BTN_TOUCH)
    {
        if(event->value != 0)
        {
            reader->single_down = 1;
            reader->mt_down = 1;
        }
        else
        {
            reader->single_down = 0;
            reader->mt_down = 0;
            if(reader->proto_b)
            {
                for(int i = 0; i < TOUCH_MAX_FINGERS; i++)
                {
                    reader->slot_active[i] = 0;
                }
            }
            if(reader->proto_a)
            {
                reader->a_count = 0;
                reader->a_have_x = 0;
                reader->a_have_y = 0;
            }
        }
    }
    else if(event->type == EV_SYN && event->code == SYN_MT_REPORT)
    {
        reader->proto_a = 1;
        if(reader->a_have_x && reader->a_have_y && reader->a_count < TOUCH_MAX_FINGERS)
        {
            reader->a_points[reader->a_count].x = touch_reader_map_x(reader,reader->a_raw_x);
            reader->a_points[reader->a_count].y = touch_reader_map_y(reader,reader->a_raw_y);
            reader->a_count++;
        }
        reader->a_have_x = 0;
        reader->a_have_y = 0;
    }
}

static int touch_reader_commit(TouchReader *reader,TouchPoint *points)
{
    int count = 0;

    if(reader->proto_a)
    {
        for(int i = 0; i < reader->a_count && count < TOUCH_MAX_FINGERS; i++)
        {
            points[count++] = reader->a_points[i];
        }
        reader->a_count = 0;
        reader->a_have_x = 0;
        reader->a_have_y = 0;
    }
    else if(reader->proto_b)
    {
        for(int i = 0; i < TOUCH_MAX_FINGERS && count < TOUCH_MAX_FINGERS; i++)
        {
            if(reader->slot_active[i] && reader->slot_have_x[i] && reader->slot_have_y[i])
            {
                points[count].x = touch_reader_map_x(reader,reader->slot_raw_x[i]);
                points[count].y = touch_reader_map_y(reader,reader->slot_raw_y[i]);
                count++;
            }
        }
    }
    else if(reader->mt_have_x && reader->mt_have_y && (reader->mt_down || reader->single_down))
    {
        points[count].x = touch_reader_map_x(reader,reader->mt_raw_x);
        points[count].y = touch_reader_map_y(reader,reader->mt_raw_y);
        count = 1;
    }
    else if(reader->single_down && reader->single_have_x && reader->single_have_y)
    {
        points[count].x = touch_reader_map_x(reader,reader->single_raw_x);
        points[count].y = touch_reader_map_y(reader,reader->single_raw_y);
        count = 1;
    }

    return count;
}

static void touch_recognizer_reset_session(TouchRecognizer *rec)
{
    rec->active = 0;
    rec->count = 0;
    rec->down_time = 0;
    rec->start_x = 0;
    rec->start_y = 0;
    rec->last_x = 0;
    rec->last_y = 0;
    rec->start_dist = 0;
    rec->last_dist = 0;
    rec->start_angle = 0.0f;
    rec->last_angle = 0.0f;
    rec->moved = 0;
    rec->center_moved = 0;
    rec->move_start_time = 0;
    rec->dragging = 0;
    rec->drag_last_x = 0;
    rec->drag_last_y = 0;
    rec->long_sent = 0;
    rec->two_long_sent = 0;
    rec->pinching = 0;
    rec->pinch_type = 0;
    rec->pinch_last_scale = 1.0f;
    rec->pinch_last_angle = 0.0f;
    rec->pinch_last_x = 0;
    rec->pinch_last_y = 0;
    rec->suppress_tap = 0;
    rec->candidate_active = 0;
}

static void touch_recognizer_start(TouchRecognizer *rec,int count,long long now,
                                   int cx,int cy,int distance,float angle)
{
    touch_recognizer_reset_session(rec);
    rec->active = 1;
    rec->count = count;
    rec->down_time = now;
    rec->start_x = cx;
    rec->start_y = cy;
    rec->last_x = cx;
    rec->last_y = cy;
    rec->start_dist = distance;
    rec->last_dist = distance;
    rec->start_angle = angle;
    rec->last_angle = angle;
    rec->pinch_last_scale = 1.0f;

    if(count == 1 && rec->pending_tap)
    {
        long long elapsed = now - rec->pending_tap_time;
        if(elapsed >= 0 && elapsed <= TOUCH_TAP_TIMEOUT_MS &&
           abs(cx - rec->pending_tap_x) <= TOUCH_DOUBLE_TAP_SLOP &&
           abs(cy - rec->pending_tap_y) <= TOUCH_DOUBLE_TAP_SLOP)
        {
            rec->candidate_active = 1;
        }
    }
}

static void touch_emit_drag(TouchRecognizer *rec,int phase)
{
    touch_emit(GESTURE_DRAG,phase,rec->count,
               rec->last_x,rec->last_y,rec->start_x,rec->start_y,
               rec->last_dist,1.0f,0.0f);
    rec->drag_last_x = rec->last_x;
    rec->drag_last_y = rec->last_y;
}

static void touch_emit_pinch(TouchRecognizer *rec,int phase,float scale)
{
    int type;
    if(scale > 1.0f)
    {
        type = GESTURE_PINCH_OUT;
    }
    else if(scale < 1.0f)
    {
        type = GESTURE_PINCH_IN;
    }
    else
    {
        type = rec->pinch_type ? rec->pinch_type : GESTURE_PINCH_OUT;
    }
    rec->pinch_type = type;

    float angle = touch_angle_delta(rec->last_angle,rec->start_angle);
    touch_emit(type,phase,rec->count,
               rec->last_x,rec->last_y,rec->start_x,rec->start_y,
               rec->last_dist,scale,angle);
    rec->pinch_last_scale = scale;
    rec->pinch_last_angle = angle;
    rec->pinch_last_x = rec->last_x;
    rec->pinch_last_y = rec->last_y;
}

static void touch_update_multi_gesture(TouchRecognizer *rec)
{
    if(rec->count < 2 || rec->two_long_sent)
    {
        return;
    }

    float scale = 1.0f;
    if(rec->start_dist > 0)
    {
        scale = (float)rec->last_dist/(float)rec->start_dist;
    }

    if(!rec->pinching)
    {
        if(rec->start_dist >= TOUCH_PINCH_MIN_START_DISTANCE &&
           (fabsf(scale-1.0f) >= TOUCH_PINCH_SCALE_DELTA ||
            abs(rec->last_dist - rec->start_dist) >= TOUCH_PINCH_MIN_DISTANCE))
        {
            if(rec->dragging)
            {
                touch_emit_drag(rec,TOUCH_PHASE_END);
                rec->dragging = 0;
            }
            rec->pinching = 1;
            rec->pinch_type = 0;
            rec->moved = 1;
            rec->candidate_active = 0;
            touch_emit_pinch(rec,TOUCH_PHASE_BEGIN,scale);
        }
    }
    else
    {
        float angle = touch_angle_delta(rec->last_angle,rec->start_angle);
        if(fabsf(scale - rec->pinch_last_scale) >= TOUCH_PINCH_CHANGE_SCALE ||
           fabsf(angle - rec->pinch_last_angle) >= TOUCH_PINCH_CHANGE_ANGLE ||
           abs(rec->last_x - rec->pinch_last_x) + abs(rec->last_y - rec->pinch_last_y) >= 2)
        {
            touch_emit_pinch(rec,TOUCH_PHASE_CHANGE,scale);
        }
    }
}

static void touch_recognizer_single_tap(TouchRecognizer *rec,long long now)
{
    if(rec->candidate_active && rec->pending_tap)
    {
        int near = abs(rec->last_x - rec->pending_tap_x) <= TOUCH_DOUBLE_TAP_SLOP &&
                   abs(rec->last_y - rec->pending_tap_y) <= TOUCH_DOUBLE_TAP_SLOP;
        if(near)
        {
            touch_emit(GESTURE_DOUBLE_TAP,TOUCH_PHASE_NONE,1,
                       rec->last_x,rec->last_y,
                       rec->pending_tap_x,rec->pending_tap_y,
                       0,1.0f,0.0f);
            rec->pending_tap = 0;
            rec->candidate_active = 0;
            return;
        }
    }

    if(rec->pending_tap)
    {
        touch_emit(GESTURE_TAP,TOUCH_PHASE_NONE,1,
                   rec->pending_tap_x,rec->pending_tap_y,
                   rec->pending_tap_x,rec->pending_tap_y,
                   0,1.0f,0.0f);
        rec->pending_tap = 0;
    }

    rec->pending_tap = 1;
    rec->pending_tap_time = now;
    rec->pending_tap_x = rec->last_x;
    rec->pending_tap_y = rec->last_y;
    rec->candidate_active = 0;
}

static void touch_recognizer_tick(TouchRecognizer *rec,long long now)
{
    if(rec->active && rec->candidate_active &&
       (rec->moved || now - rec->down_time > TOUCH_TAP_MAX_MS))
    {
        rec->candidate_active = 0;
    }

    if(rec->pending_tap && !rec->candidate_active &&
       now - rec->pending_tap_time >= TOUCH_TAP_TIMEOUT_MS)
    {
        touch_emit(GESTURE_TAP,TOUCH_PHASE_NONE,1,
                   rec->pending_tap_x,rec->pending_tap_y,
                   rec->pending_tap_x,rec->pending_tap_y,
                   0,1.0f,0.0f);
        rec->pending_tap = 0;
    }

    if(!rec->active)
    {
        return;
    }

    long long held = now - rec->down_time;

    if(rec->count == 1 && !rec->moved && !rec->long_sent && !rec->dragging &&
       !rec->two_long_sent && !rec->suppress_tap && held >= TOUCH_LONG_PRESS_MS)
    {
        touch_emit(GESTURE_LONG_PRESS,TOUCH_PHASE_NONE,1,
                   rec->start_x,rec->start_y,rec->start_x,rec->start_y,
                   0,1.0f,0.0f);
        rec->long_sent = 1;
        rec->candidate_active = 0;
    }

    if(rec->count == 2 && !rec->moved && !rec->two_long_sent && !rec->pinching &&
       !rec->dragging && !rec->suppress_tap && held >= TOUCH_TWO_FINGER_LONG_PRESS_MS)
    {
        touch_emit(GESTURE_TWO_FINGER_LONG_PRESS,TOUCH_PHASE_NONE,rec->count,
                   rec->start_x,rec->start_y,rec->start_x,rec->start_y,
                   rec->last_dist,1.0f,0.0f);
        rec->two_long_sent = 1;
        rec->candidate_active = 0;
    }

    if(rec->center_moved && !rec->dragging && !rec->pinching &&
       !rec->long_sent && !rec->two_long_sent && rec->move_start_time != 0 &&
       now - rec->move_start_time >= TOUCH_DRAG_DELAY_MS)
    {
        rec->dragging = 1;
        rec->candidate_active = 0;
        touch_emit_drag(rec,TOUCH_PHASE_BEGIN);
    }
}

static void touch_recognizer_end(TouchRecognizer *rec,long long now)
{
    int count = rec->count;
    long long duration = now - rec->down_time;
    int dx = rec->last_x - rec->start_x;
    int dy = rec->last_y - rec->start_y;
    int distance = (int)(sqrtf((float)(dx*dx + dy*dy)) + 0.5f);
    float scale = (rec->start_dist > 0) ? (float)rec->last_dist/(float)rec->start_dist : 1.0f;

    if(count == 1)
    {
        if(rec->long_sent)
        {
            //长按已经识别
        }
        else if(rec->dragging)
        {
            touch_emit_drag(rec,TOUCH_PHASE_END);
        }
        else if(rec->moved)
        {
            int dir = GESTURE_NONE;
            if(duration <= TOUCH_SWIPE_MAX_MS && distance >= TOUCH_SWIPE_MIN_DISTANCE)
            {
                dir = touch_swipe_direction(dx,dy);
            }
            if(dir != GESTURE_NONE)
            {
                touch_emit(dir,TOUCH_PHASE_NONE,1,
                           rec->last_x,rec->last_y,rec->start_x,rec->start_y,
                           0,1.0f,0.0f);
            }
            else
            {
                touch_emit_drag(rec,TOUCH_PHASE_END);
            }
        }
        else if(duration <= TOUCH_TAP_MAX_MS && !rec->suppress_tap)
        {
            touch_recognizer_single_tap(rec,now);
        }
    }
    else
    {
        if(rec->pinching)
        {
            touch_emit_pinch(rec,TOUCH_PHASE_END,scale);
        }
        else if(rec->two_long_sent)
        {
            //双指长按已经识别
        }
        else if(rec->dragging)
        {
            touch_emit_drag(rec,TOUCH_PHASE_END);
        }
        else if(rec->moved)
        {
            int dir = GESTURE_NONE;
            if(count == 2 && duration <= TOUCH_SWIPE_MAX_MS && distance >= TOUCH_SWIPE_MIN_DISTANCE)
            {
                dir = touch_swipe_direction(dx,dy);
            }
            if(dir != GESTURE_NONE)
            {
                touch_emit(dir,TOUCH_PHASE_NONE,count,
                           rec->last_x,rec->last_y,rec->start_x,rec->start_y,
                           rec->last_dist,1.0f,0.0f);
            }
            else if(count == 2 && rec->center_moved)
            {
                touch_emit_drag(rec,TOUCH_PHASE_END);
            }
        }
        else if(count == 2 && duration <= TOUCH_TAP_MAX_MS && !rec->suppress_tap)
        {
            touch_emit(GESTURE_TWO_FINGER_TAP,TOUCH_PHASE_NONE,2,
                       rec->last_x,rec->last_y,rec->start_x,rec->start_y,
                       rec->last_dist,1.0f,0.0f);
        }
    }

    touch_recognizer_reset_session(rec);
}

static void touch_recognizer_transition(TouchRecognizer *rec,int new_count,long long now,
                                        int cx,int cy,int distance,float angle)
{
    int old_count = rec->count;

    if(old_count == 1 && new_count >= 2)
    {
        if(rec->dragging)
        {
            touch_emit_drag(rec,TOUCH_PHASE_END);
        }
        touch_recognizer_start(rec,new_count,now,cx,cy,distance,angle);
        return;
    }

    if(old_count >= 2)
    {
        if(rec->pinching)
        {
            float scale = (rec->start_dist > 0) ? (float)rec->last_dist/(float)rec->start_dist : 1.0f;
            touch_emit_pinch(rec,TOUCH_PHASE_END,scale);
        }
        else if(rec->dragging)
        {
            touch_emit_drag(rec,TOUCH_PHASE_END);
        }
        else if(old_count == 2 && new_count == 1 && !rec->moved &&
                !rec->two_long_sent && !rec->suppress_tap &&
                now - rec->down_time <= TOUCH_TAP_MAX_MS)
        {
            //双指点击时两指通常不会同时抬起，抬起第一指即可判定
            touch_emit(GESTURE_TWO_FINGER_TAP,TOUCH_PHASE_NONE,2,
                       rec->last_x,rec->last_y,rec->start_x,rec->start_y,
                       rec->last_dist,1.0f,0.0f);
        }

        touch_recognizer_start(rec,new_count,now,cx,cy,distance,angle);
        rec->suppress_tap = 1;
        return;
    }

    touch_recognizer_start(rec,new_count,now,cx,cy,distance,angle);
}

static void touch_recognizer_frame(TouchRecognizer *rec,const TouchPoint *points,
                                   int count,long long now)
{
    int cx = 0;
    int cy = 0;
    int distance = 0;
    float angle = 0.0f;

    if(count > TOUCH_MAX_FINGERS)
    {
        count = TOUCH_MAX_FINGERS;
    }
    if(count > 0)
    {
        touch_geometry(points,count,&cx,&cy,&distance,&angle);
    }

    if(!rec->active)
    {
        if(count > 0)
        {
            touch_recognizer_start(rec,count,now,cx,cy,distance,angle);
        }
        return;
    }

    if(count == 0)
    {
        touch_recognizer_end(rec,now);
        return;
    }

    if(count != rec->count)
    {
        touch_recognizer_transition(rec,count,now,cx,cy,distance,angle);
        return;
    }

    rec->last_x = cx;
    rec->last_y = cy;
    rec->last_dist = distance;
    rec->last_angle = angle;

    int dx = cx - rec->start_x;
    int dy = cy - rec->start_y;
    int center_moved = (abs(dx) > TOUCH_TAP_SLOP || abs(dy) > TOUCH_TAP_SLOP);
    int distance_moved = (rec->count >= 2 &&
                          abs(distance - rec->start_dist) > TOUCH_TAP_SLOP);
    rec->center_moved = center_moved;

    if(center_moved || distance_moved)
    {
        if(!rec->moved)
        {
            rec->moved = 1;
        }
        if(rec->move_start_time == 0)
        {
            rec->move_start_time = now;
        }
        rec->candidate_active = 0;
    }

    if(rec->count >= 2)
    {
        touch_update_multi_gesture(rec);
    }

    if(rec->dragging && !rec->pinching && !rec->long_sent && !rec->two_long_sent)
    {
        if(abs(rec->last_x - rec->drag_last_x) >= TOUCH_DRAG_STEP ||
           abs(rec->last_y - rec->drag_last_y) >= TOUCH_DRAG_STEP)
        {
            touch_emit_drag(rec,TOUCH_PHASE_CHANGE);
        }
    }
}

static int touch_poll_timeout_ms(void)
{
    long long now = touch_now_ms();
    long long best = -1;

    if(touch_rec.pending_tap && !touch_rec.candidate_active)
    {
        long long remain = touch_rec.pending_tap_time + TOUCH_TAP_TIMEOUT_MS - now;
        if(remain < 0)
        {
            remain = 0;
        }
        if(best < 0 || remain < best)
        {
            best = remain;
        }
    }

    if(touch_rec.active)
    {
        if(touch_rec.candidate_active)
        {
            long long remain = touch_rec.down_time + TOUCH_TAP_MAX_MS - now;
            if(remain < 0)
            {
                remain = 0;
            }
            if(best < 0 || remain < best)
            {
                best = remain;
            }
        }
        if(touch_rec.count == 1 && !touch_rec.moved && !touch_rec.long_sent &&
           !touch_rec.dragging && !touch_rec.suppress_tap)
        {
            long long remain = touch_rec.down_time + TOUCH_LONG_PRESS_MS - now;
            if(remain < 0)
            {
                remain = 0;
            }
            if(best < 0 || remain < best)
            {
                best = remain;
            }
        }
        if(touch_rec.count == 2 && !touch_rec.moved && !touch_rec.two_long_sent &&
           !touch_rec.pinching && !touch_rec.dragging && !touch_rec.suppress_tap)
        {
            long long remain = touch_rec.down_time + TOUCH_TWO_FINGER_LONG_PRESS_MS - now;
            if(remain < 0)
            {
                remain = 0;
            }
            if(best < 0 || remain < best)
            {
                best = remain;
            }
        }
        if(touch_rec.center_moved && !touch_rec.dragging && !touch_rec.pinching &&
           !touch_rec.long_sent && !touch_rec.two_long_sent && touch_rec.move_start_time != 0)
        {
            long long remain = touch_rec.move_start_time + TOUCH_DRAG_DELAY_MS - now;
            if(remain < 0)
            {
                remain = 0;
            }
            if(best < 0 || remain < best)
            {
                best = remain;
            }
        }
    }

    if(best < 0)
    {
        return -1;
    }
    if(best > 60000)
    {
        best = 60000;
    }
    return (int)best;
}

static void touch_prepare_fd(int fd)
{
    if(touch_prepared_fd == fd)
    {
        return;
    }
    touch_reader_setup(&touch_reader,fd);
    memset(&touch_rec,0,sizeof(touch_rec));
    touch_queue_clear();
    touch_prepared_fd = fd;
}

void Touch_Gesture_Reset(void)
{
    touch_reader_setup(&touch_reader,-1);
    memset(&touch_rec,0,sizeof(touch_rec));
    touch_queue_clear();
    touch_prepared_fd = -1;
}

int Touch_Poll_Gesture(int touch_fd,TouchGesture *gesture)
{
    if(touch_fd < 0 || gesture == NULL)
    {
        return -1;
    }

    touch_prepare_fd(touch_fd);

    if(touch_queue_pop(gesture))
    {
        return 1;
    }

    struct input_event event;
    int eof = 0;
    while(1)
    {
        ssize_t bytes = read(touch_fd,&event,sizeof(event));
        if(bytes == (ssize_t)sizeof(event))
        {
            if(event.type == EV_SYN && event.code == SYN_REPORT)
            {
                TouchPoint points[TOUCH_MAX_FINGERS];
                int count = touch_reader_commit(&touch_reader,points);
                touch_sort_points(points,count);
                long long now = touch_now_ms();
                touch_recognizer_frame(&touch_rec,points,count,now);
                touch_recognizer_tick(&touch_rec,now);
                if(touch_queue_pop(gesture))
                {
                    return 1;
                }
            }
            else
            {
                touch_reader_handle_event(&touch_reader,&event);
            }
            continue;
        }
        if(bytes < 0)
        {
            if(errno == EINTR)
            {
                continue;
            }
            if(errno != EAGAIN && errno != EWOULDBLOCK)
            {
                return -1;
            }
        }
        else if(bytes == 0)
        {
            eof = 1;
        }
        break;
    }

    touch_recognizer_tick(&touch_rec,touch_now_ms());
    if(touch_queue_pop(gesture))
    {
        return 1;
    }
    if(eof)
    {
        return -1;
    }
    return 0;
}

void Touch_Wait_Close(void)
{
    if(touch_wait_fd >= 0)
    {
        close(touch_wait_fd);
        touch_wait_fd = -1;
    }
    Touch_Gesture_Reset();
}

int Touch_Wait_Gesture(TouchGesture *gesture)
{
    if(gesture == NULL)
    {
        return -1;
    }

    while(1)
    {
        if(touch_wait_fd < 0)
        {
            Touch_Gesture_Reset();
            touch_wait_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
            if(touch_wait_fd < 0)
            {
                printf("打开触摸屏文件失败了\n");
                return -1;
            }
        }

        int got = Touch_Poll_Gesture(touch_wait_fd,gesture);
        if(got < 0)
        {
            close(touch_wait_fd);
            touch_wait_fd = -1;
            Touch_Gesture_Reset();
            return -1;
        }
        if(got == 1)
        {
            if(gesture->phase == TOUCH_PHASE_NONE || gesture->phase == TOUCH_PHASE_END)
            {
                if(!touch_rec.active && touch_queue_count == 0)
                {
                    close(touch_wait_fd);
                    touch_wait_fd = -1;
                    Touch_Gesture_Reset();
                }
                return 0;
            }
            continue;
        }

        int timeout = touch_poll_timeout_ms();
        struct pollfd pfd;
        pfd.fd = touch_wait_fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        int ret = poll(&pfd,1,timeout);
        if(ret < 0)
        {
            if(errno == EINTR)
            {
                continue;
            }
            close(touch_wait_fd);
            touch_wait_fd = -1;
            Touch_Gesture_Reset();
            return -1;
        }
        if(ret > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) &&
           !(pfd.revents & POLLIN))
        {
            close(touch_wait_fd);
            touch_wait_fd = -1;
            Touch_Gesture_Reset();
            return -1;
        }
    }
}

int Get_Touch_DoubleTap(int *x,int *y)
{
    TouchGesture gesture;
    while(1)
    {
        if(Touch_Wait_Gesture(&gesture) != 0)
        {
            return -1;
        }
        if(gesture.type == GESTURE_DOUBLE_TAP)
        {
            if(x != NULL)
            {
                *x = gesture.x;
            }
            if(y != NULL)
            {
                *y = gesture.y;
            }
            return 1;
        }
        if(gesture.type == GESTURE_TAP)
        {
            if(x != NULL)
            {
                *x = gesture.x;
            }
            if(y != NULL)
            {
                *y = gesture.y;
            }
            return 0;
        }
    }
}

int Get_Touch_LongPress(int *x,int *y)
{
    TouchGesture gesture;
    while(1)
    {
        if(Touch_Wait_Gesture(&gesture) != 0)
        {
            return -1;
        }
        if(gesture.type == GESTURE_LONG_PRESS)
        {
            if(x != NULL)
            {
                *x = gesture.x;
            }
            if(y != NULL)
            {
                *y = gesture.y;
            }
            return 1;
        }
    }
}

int Get_Touch_TwoFingerLongPress(int *x,int *y)
{
    TouchGesture gesture;
    while(1)
    {
        if(Touch_Wait_Gesture(&gesture) != 0)
        {
            return -1;
        }
        if(gesture.type == GESTURE_TWO_FINGER_LONG_PRESS)
        {
            if(x != NULL)
            {
                *x = gesture.x;
            }
            if(y != NULL)
            {
                *y = gesture.y;
            }
            return 1;
        }
    }
}

int Get_Touch_Pinch(float *scale)
{
    TouchGesture gesture;
    while(1)
    {
        if(Touch_Wait_Gesture(&gesture) != 0)
        {
            return -1;
        }
        if(gesture.type == GESTURE_PINCH_IN || gesture.type == GESTURE_PINCH_OUT)
        {
            if(scale != NULL)
            {
                *scale = gesture.scale;
            }
            return gesture.type;
        }
    }
}
