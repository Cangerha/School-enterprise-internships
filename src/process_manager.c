#include "main.h"
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <sys/wait.h>
#include <sys/mman.h>
#include <time.h>
#include <signal.h>
#include "draw.h"
#include "process_manager.h"

#define APP_TASK_LIMIT 8
#define PREVIEW_W 220
#define PREVIEW_H 160

typedef struct
{
    pid_t pid;
    char name[32];
    int *preview;
} AppTask;

static void app_audio_release(void)
{
    const char *pid_files[] = { "/tmp/music.pid", "/tmp/video.pid", "/tmp/sfx.pid" };
    for(size_t i = 0; i < sizeof(pid_files) / sizeof(pid_files[0]); i++)
    {
        FILE *file = fopen(pid_files[i],"r");
        long pid = 0;
        if(file != NULL)
        {
            if(fscanf(file,"%ld",&pid) == 1 && pid > 1)
            {
                kill((pid_t)pid,SIGTERM);
                usleep(20000);
                if(kill((pid_t)pid,0) == 0)
                {
                    kill((pid_t)pid,SIGKILL);
                }
            }
            fclose(file);
        }
    }
}
static AppTask app_tasks[APP_TASK_LIMIT];
static int app_task_count;
static int app_task_selected = -1;
static int app_task_scroll;

void Process_Log(const char *action,const char *name,int pid)
{
    time_t now = time(NULL);
    struct tm local_time;
    char timestamp[32] = "时间未知";
    char line[192];
    FILE *file;

    if(localtime_r(&now,&local_time) != NULL)
    {
        strftime(timestamp,sizeof(timestamp),"%Y-%m-%d %H:%M:%S",&local_time);
    }
    snprintf(line,sizeof(line),"[%s] %s%s，PID=%d",timestamp,action,name,pid);
    printf("%s\n",line);
    file = fopen("/tmp/app_process.log","a");
    if(file != NULL)
    {
        fprintf(file,"%s\n",line);
        fclose(file);
    }
}

//在上滑进入后台时短暂把当前画面像素化并淡暗，效果与登录页滑动过渡一致。
static void app_task_blur_transition(void)
{
    const int blur_w = 80;
    const int blur_h = 48;
    int *original = malloc(DRAW_W*DRAW_H*sizeof(*original));
    int *blur_cells = malloc(blur_w*blur_h*sizeof(*blur_cells));
    int fd;
    const int *frame;

    if(original == NULL || blur_cells == NULL)
    {
        free(original);
        free(blur_cells);
        return;
    }
    fd = open("/dev/fb0",O_RDWR);
    if(fd < 0)
    {
        free(original);
        free(blur_cells);
        return;
    }
    frame = mmap(NULL,DRAW_W*DRAW_H*sizeof(*original),PROT_READ,MAP_SHARED,fd,0);
    if(frame == MAP_FAILED)
    {
        close(fd);
        free(original);
        free(blur_cells);
        return;
    }
    memcpy(original,frame,DRAW_W*DRAW_H*sizeof(*original));

    for(int cell_y = 0; cell_y < blur_h; cell_y++)
    {
        for(int cell_x = 0; cell_x < blur_w; cell_x++)
        {
            unsigned int red = 0;
            unsigned int green = 0;
            unsigned int blue = 0;
            for(int y = 0; y < 10; y++)
            {
                for(int x = 0; x < 10; x++)
                {
                    unsigned int color = (unsigned int)original[(cell_y*10+y)*DRAW_W+cell_x*10+x];
                    red += (color >> 16) & 255u;
                    green += (color >> 8) & 255u;
                    blue += color & 255u;
                }
            }
            blur_cells[cell_y*blur_w+cell_x] = (int)(((red/100u)<<16) |
                                                     ((green/100u)<<8) |
                                                     (blue/100u));
        }
    }

    int *buffer = Draw_Buffer();
    for(int step = 1; step <= 8; step++)
    {
        for(int y = 0; y < DRAW_H; y++)
        {
            for(int x = 0; x < DRAW_W; x++)
            {
                unsigned int from = (unsigned int)original[y*DRAW_W+x];
                unsigned int to = (unsigned int)blur_cells[(y/10)*blur_w+x/10];
                unsigned int red = ((((from>>16)&255u)*(8-step) + ((to>>16)&255u)*step)/8u)*
                                   (255u-step*10u)/255u;
                unsigned int green = ((((from>>8)&255u)*(8-step) + ((to>>8)&255u)*step)/8u)*
                                     (255u-step*10u)/255u;
                unsigned int blue = (((from&255u)*(8-step) + (to&255u)*step)/8u)*
                                    (255u-step*10u)/255u;
                buffer[y*DRAW_W+x] = (int)((red<<16)|(green<<8)|blue);
            }
        }
        Draw_BlitFull();
        usleep(12000);
    }

    memcpy(buffer,original,DRAW_W*DRAW_H*sizeof(*buffer));
    Draw_BlitFull();
    munmap((void *)frame,DRAW_W*DRAW_H*sizeof(*original));
    close(fd);
    free(original);
    free(blur_cells);
}

static void app_task_capture(AppTask *task)
{
    int fd = open("/dev/fb0",O_RDWR);
    if(fd < 0)
    {
        return;
    }

    const int *frame = mmap(NULL,DRAW_W*DRAW_H*sizeof(int),PROT_READ,MAP_SHARED,fd,0);
    if(frame == MAP_FAILED)
    {
        close(fd);
        return;
    }
    int *preview = malloc(PREVIEW_W*PREVIEW_H*sizeof(int));
    if(preview == NULL)
    {
        munmap((void *)frame,DRAW_W*DRAW_H*sizeof(int));
        close(fd);
        return;
    }
    for(int y = 0; y < PREVIEW_H; y++)
    {
        int source_y = y * DRAW_H / PREVIEW_H;
        for(int x = 0; x < PREVIEW_W; x++)
        {
            int source_x = x * DRAW_W / PREVIEW_W;
            preview[y*PREVIEW_W+x] = frame[source_y*DRAW_W+source_x] & 0x00FFFFFF;
        }
    }
    munmap((void *)frame,DRAW_W*DRAW_H*sizeof(int));
    close(fd);
    free(task->preview);
    task->preview = preview;
}

static void app_task_remove(int index,int terminate)
{
    if(index < 0 || index >= app_task_count)
    {
        return;
    }
    AppTask *task = &app_tasks[index];
    if(terminate)
    {
        kill(-task->pid,SIGKILL);
        kill(task->pid,SIGKILL);
        while(waitpid(task->pid,NULL,0) < 0 && errno == EINTR)
        {
        }
        Process_Log("删除了后台进程 ",task->name,task->pid);
    }
    else
    {
        Process_Log("结束了进程 ",task->name,task->pid);
    }
    free(task->preview);
    for(int i = index; i + 1 < app_task_count; i++)
    {
        app_tasks[i] = app_tasks[i+1];
    }
    app_task_count--;
    memset(&app_tasks[app_task_count],0,sizeof(app_tasks[0]));
    if(app_task_selected == index)
    {
        app_task_selected = -1;
    }
    else if(app_task_selected > index)
    {
        app_task_selected--;
    }
    if(app_task_scroll >= app_task_count)
    {
        app_task_scroll = app_task_count > 0 ? ((app_task_count - 1) / 4) * 4 : 0;
    }
}

static void app_task_draw_preview(const AppTask *task,int x,int y,int w,int h)
{
    if(task->preview == NULL)
    {
        Draw_Rect(x,y,w,h,0xDDE5EA);
        Draw_Rect(x+12,y+12,w-24,34,0x487C9D);
        Draw_Rect(x+12,y+60,w-24,h-72,0xC0D2DE);
        return;
    }
    for(int py = 0; py < h; py++)
    {
        int sy = py * PREVIEW_H / h;
        for(int px = 0; px < w; px++)
        {
            int sx = px * PREVIEW_W / w;
            Draw_Pixel(x+px,y+py,task->preview[sy*PREVIEW_W+sx] & 0x00FFFFFF);
        }
    }
}

static int app_task_hit(int x,int y,int *index)
{
    const int card_w = 340;
    const int card_h = 150;
    const int left = 50;
    const int top = 82;
    for(int visible = 0; visible < 4; visible++)
    {
        int i = app_task_scroll + visible;
        if(i >= app_task_count)
        {
            break;
        }
        int col = visible % 2;
        int row = visible / 2;
        int cx = left + col * (card_w + 20);
        int cy = top + row * (card_h + 16);
        if(x >= cx && x < cx + card_w && y >= cy && y < cy + card_h)
        {
            *index = i;
            return 1;
        }
    }
    return 0;
}

//返回 1 表示选择了任务，2 表示继续显示概览，0 表示回到菜单。
static int app_task_recent_screen(int resume_selected_on_dismiss)
{
    TouchGesture gesture;
    if(app_task_count <= 0)
    {
        return 0;
    }
    const int card_w = 340;
    const int card_h = 150;
    const int left = 50;
    const int top = 82;
    int visible_count = app_task_count - app_task_scroll;
    if(visible_count > 4)
    {
        visible_count = 4;
    }

    Draw_Clear(0x446E70);
    Draw_Rect(0,0,DRAW_W,DRAW_H,0x446E70);
    Draw_Text(30,25,"最近任务",2,0xFFFFFF);
    for(int visible = 0; visible < visible_count; visible++)
    {
        int i = app_task_scroll + visible;
        int col = visible % 2;
        int row = visible / 2;
        int x = left + col * (card_w + 20);
        int y = top + row * (card_h + 16);
        Draw_Rect(x,y,card_w,card_h,0xF0F1F1);
        Draw_Outline(x,y,card_w,card_h,app_task_selected == i ? 4 : 2,
                     app_task_selected == i ? 0x49A9D8 : 0xCCD3D6);
        app_task_draw_preview(&app_tasks[i],x+10,y+10,130,130);
        Draw_Text(x+156,y+54,app_tasks[i].name,1,0x20282E);
        Draw_Text(x+156,y+82,"后台保留",1,0x60737D);
    }
    Draw_Rect(0,410,DRAW_W,70,0xE6E9E9);
    Draw_Text(32,436,"点卡片恢复",1,0x34434C);
    if(app_task_scroll > 0)
    {
        Draw_Text(265,436,"向右滑看前面",1,0x53646D);
    }
    if(app_task_scroll + visible_count < app_task_count)
    {
        Draw_Text(490,436,"向左滑看更多",1,0x53646D);
    }
    Draw_Rect(714,416,58,58,0x527B7D);
    Draw_Rect(729,434,28,25,0xFFFFFF);
    Draw_Rect(726,429,34,4,0xFFFFFF);
    Draw_Rect(735,424,16,4,0xFFFFFF);
    Draw_BlitFull();

    while(Touch_Wait_Gesture(&gesture) == 0)
    {
        int index = -1;
        if(gesture.type == GESTURE_TAP && app_task_hit(gesture.x,gesture.y,&index))
        {
            app_task_selected = index;
            return 1;
        }
        if((gesture.type == GESTURE_UP ||
            (gesture.type == GESTURE_DRAG && gesture.phase == TOUCH_PHASE_END && gesture.dy <= -60)) &&
           app_task_hit(gesture.start_x,gesture.start_y,&index))
        {
            app_task_selected = index;
            app_task_remove(index,1);
            if(app_task_scroll >= app_task_count)
            {
                app_task_scroll = app_task_count > 0 ? ((app_task_count - 1) / 4) * 4 : 0;
            }
            return 2;
        }
        if(gesture.type == GESTURE_TAP && gesture.x >= 700 && gesture.y >= 410)
        {
            while(app_task_count > 0)
            {
                app_task_remove(0,1);
            }
            app_task_selected = -1;
            app_task_scroll = 0;
            return 2;
        }
        if(gesture.type == GESTURE_TAP)
        {
            if(resume_selected_on_dismiss && app_task_selected >= 0 &&
               app_task_selected < app_task_count)
            {
                return 1;
            }
            return 0;
        }
        if((gesture.type == GESTURE_LEFT || gesture.type == GESTURE_RIGHT) && app_task_count > 4)
        {
            if(gesture.type == GESTURE_LEFT && app_task_scroll + 4 < app_task_count)
            {
                app_task_scroll += 4;
            }
            else if(gesture.type == GESTURE_RIGHT && app_task_scroll > 0)
            {
                app_task_scroll -= 4;
            }
            return 2;
        }
    }
    return 0;
}

static int app_task_wait(AppTask *task)
{
    int status;
    pid_t result;
    do
    {
        result = waitpid(task->pid,&status,WUNTRACED);
    } while(result < 0 && errno == EINTR);
    if(result < 0)
    {
        return -1;
    }
    if(WIFSTOPPED(status))
    {
        printf("子进程停止：%s PID=%d signal=%d\n",task->name,task->pid,WSTOPSIG(status));
        Process_Log("休眠了进程 ",task->name,task->pid);
        app_audio_release();
        app_task_capture(task);
        return 1;
    }
    return 0;
}

int AppTask_Run(const char *name,AppTaskEntry entry)
{
    int index = -1;
    for(int i = 0; i < app_task_count; i++)
    {
        if(strcmp(app_tasks[i].name,name) == 0)
        {
            index = i;
            break;
        }
    }
    if(index < 0)
    {
        if(app_task_count >= APP_TASK_LIMIT)
        {
            return -1;
        }
        pid_t pid = fork();
        if(pid < 0)
        {
            return -1;
        }
        if(pid == 0)
        {
            //脱离控制终端，避免子进程里的 mplayer/popen 访问 tty 时被作业控制信号停止
            setsid();
            setpgid(0,0);
            int result = entry();
            _exit(result == 0 ? 0 : 1);
        }
        index = app_task_count++;
        memset(&app_tasks[index],0,sizeof(app_tasks[index]));
        app_tasks[index].pid = pid;
        strncpy(app_tasks[index].name,name,sizeof(app_tasks[index].name)-1);
        setpgid(pid,pid);
        Process_Log("创建了进程 ",app_tasks[index].name,pid);
    }

    while(index >= 0 && index < app_task_count)
    {
        AppTask *task = &app_tasks[index];
        Process_Log("唤醒了进程 ",task->name,task->pid);
        app_audio_release();
        kill(-task->pid,SIGCONT);
        int state = app_task_wait(task);
        if(state <= 0)
        {
            app_task_remove(index,0);
            return state;
        }
        // 退出模块只挂起并返回主界面，最近任务页由主界面上滑打开。
        return 1;
    }
    return 0;
}

void AppTask_ShowRecent(void)
{
    while(app_task_count > 0)
    {
        int choice = app_task_recent_screen(0);
        if(choice == 2)
        {
            continue;
        }
        if(choice == 0)
        {
            return;
        }
        if(app_task_selected >= 0 && app_task_selected < app_task_count)
        {
            AppTask *task = &app_tasks[app_task_selected];
            Process_Log("唤醒了进程 ",task->name,task->pid);
            app_audio_release();
        kill(-task->pid,SIGCONT);
            int state = app_task_wait(task);
            if(state <= 0)
            {
                app_task_remove(app_task_selected,0);
            }
        }
    }
}

void AppTask_BackgroundNow(void)
{
    app_task_blur_transition();
    kill(0,SIGSTOP);
}

int AppTask_WaitPageTouch(const char *page,int show_shine,int *x,int *y)
{
    if(show_shine)
    {
        int up = 0;
        if(picture_bmp_shine_wait_gesture((char *)page,PAGE_SHINE_ROUNDS,PAGE_SHINE_COLOR,x,y,&up) != 0)
        {
            return -1;
        }
        if(up == 0)
        {
            return 0;
        }
        AppTask_ShowRecent();
        if(picture_bmp_show((char *)page) != 0)
        {
            return -1;
        }
    }

    for(;;)
    {
        TouchGesture gesture;
        if(Touch_Wait_Gesture(&gesture) != 0)
        {
            return -1;
        }
        int is_up = (gesture.type == GESTURE_UP) ||
                    (gesture.type == GESTURE_DRAG && gesture.phase == TOUCH_PHASE_END && gesture.dy <= -80);
        if(is_up && gesture.start_y >= 380)
        {
            AppTask_ShowRecent();
            if(picture_bmp_show((char *)page) != 0)
            {
                return -1;
            }
            continue;
        }
        if(gesture.type == GESTURE_TAP)
        {
            *x = gesture.x;
            *y = gesture.y;
            return 0;
        }
    }
}







