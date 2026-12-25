#include "main.h"
#include <string.h>
#include <dirent.h>
#include <signal.h>
#include <time.h>
#include <stdlib.h>
#include "draw.h"
#include "ui_touch.h"
#include "ui_hit.h"
#include "strutil.h"
#include "mplayer_ctl.h"

#define MAX_VIDEO 30
#define VIDEO_DIR "/root/project/video"
#define VIDEO_FIFO "/fifo"
#define VIDEO_LOG "/tmp/video_mplayer.log"
#define VIDEO_PIDFILE "/tmp/video.pid"
#define VIDEO_VOL_FILE "/root/project/.video_volume"
#define VIDEO_VOLUME_STEP 10
#define VIDEO_LIST_ROWS 6

//普通模式：上方画面区 800x340，底部信息/控制栏 800x140
#define VIDEO_NORMAL_AREA_H 340
#define VIDEO_BAR_Y 340
#define VIDEO_BAR_H 140
//进度条区域（位于底部栏信息行内）
#define VIDEO_PROGRESS_X 10
#define VIDEO_PROGRESS_Y 364
#define VIDEO_PROGRESS_W 550
#define VIDEO_PROGRESS_H 12

static char video_list[MAX_VIDEO][128];
static int video_count = 0;
static int video_current = 0;
static int video_volume = 100;
static int video_state = 1;//1 播放中 2 暂停中 0 未启动/失败
static int video_fullscreen = 0;
static int video_rotate = 0;
static double video_speed = 1.0;
static int video_speed_index = 0;
static MPlayerCtl video_ctl;
static int video_src_w = 0;
static int video_src_h = 0;
static int video_src_index = -1;
static double video_seek_hold_pos = 0.0;
static long long video_seek_hold_until = 0;
//暂停状态下拖动进度/切换全屏旋转时，临时让播放器处理指令后再次暂停的截止时间
static long long video_pause_resume_deadline = 0;

static const double video_speeds[4] = { 1.0, 1.5, 2.0, 0.5 };

//扫描 /root/project/video 下的 .avi 并按文件名自然排序
int Scan_Video(void)
{
    video_count = 0;
    DIR *dir = opendir(VIDEO_DIR);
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
            strncpy(video_list[video_count], ent->d_name, sizeof(video_list[0]) - 1);
            video_list[video_count][sizeof(video_list[0]) - 1] = '\0';
            video_count++;
        }
    }
    closedir(dir);

    for(int i = 0; i < video_count - 1; i++)
    {
        for(int j = i + 1; j < video_count; j++)
        {
            if(Str_NaturalCompare(video_list[i],video_list[j]) > 0)
            {
                char temp[128];
                strcpy(temp,video_list[i]);
                strcpy(video_list[i],video_list[j]);
                strcpy(video_list[j],temp);
            }
        }
    }
    return video_count;
}

static long long video_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static void Video_LoadVolume(void)
{
    FILE *fp = fopen(VIDEO_VOL_FILE,"r");
    int v = 100;
    if(fp != NULL)
    {
        if(fscanf(fp,"%d",&v) == 1 && v >= 0 && v <= 100)
        {
            video_volume = v;
        }
        fclose(fp);
    }
}

static void Video_SaveVolume(void)
{
    FILE *fp = fopen(VIDEO_VOL_FILE,"w");
    if(fp != NULL)
    {
        fprintf(fp,"%d\n",video_volume);
        fclose(fp);
    }
}

static void Video_ShortName(char *out,int out_size,const char *name,int max_chars)
{
    int max_len = out_size - 1;
    if(max_len > max_chars)
    {
        max_len = max_chars;
    }
    strncpy(out,name,max_len);
    out[max_len] = '\0';
    if((int)strlen(name) > max_len && max_len >= 2)
    {
        out[max_len - 2] = '.';
        out[max_len - 1] = '.';
    }
}

//用 mplayer -identify 读取视频分辨率（宽高用于计算等比缩放与黑边）
static void Video_GetSourceSize(const char *path,int *w,int *h)
{
    char cmd[300];
    char line[256];
    FILE *fp;

    *w = 16;
    *h = 9;
    //-ao null -vo null：只读取文件信息，避免和正在播放的 mplayer 抢占音频/显示设备
    snprintf(cmd,sizeof(cmd),"mplayer -identify -frames 0 -ao null -vo null \"%s\" 2>/dev/null",path);
    fp = popen(cmd,"r");
    if(fp == NULL)
    {
        return;
    }
    while(fgets(line,sizeof(line),fp) != NULL)
    {
        char *p = strstr(line,"ID_VIDEO_WIDTH=");
        if(p != NULL)
        {
            int v = 0;
            if(sscanf(p + 15,"%d",&v) == 1 && v > 0)
            {
                *w = v;
            }
        }
        p = strstr(line,"ID_VIDEO_HEIGHT=");
        if(p != NULL)
        {
            int v = 0;
            if(sscanf(p + 16,"%d",&v) == 1 && v > 0)
            {
                *h = v;
            }
        }
    }
    pclose(fp);
}

//按比例计算 mplayer 输出尺寸与偏移；旋转时输出尺寸与预旋转尺寸互换
static void Video_ComputeGeometry(int *gx,int *gy,int *arg_x,int *arg_y,int *out_w,int *out_h)
{
    int area_w = 800;
    int area_h = video_fullscreen ? 480 : VIDEO_NORMAL_AREA_H;
    int sw = video_rotate ? video_src_h : video_src_w;
    int sh = video_rotate ? video_src_w : video_src_h;
    double fit_w, fit_h, fit;
    int w, h, x, y;

    if(sw <= 0 || sh <= 0)
    {
        sw = 16;
        sh = 9;
    }
    fit_w = (double)area_w / sw;
    fit_h = (double)area_h / sh;
    fit = fit_w < fit_h ? fit_w : fit_h;
    w = (int)(sw * fit + 0.5);
    h = (int)(sh * fit + 0.5);
    if(w < 1)
    {
        w = 1;
    }
    if(h < 1)
    {
        h = 1;
    }
    if(w > area_w)
    {
        w = area_w;
    }
    if(h > area_h)
    {
        h = area_h;
    }
    x = (area_w - w) / 2;
    y = (area_h - h) / 2;

    *gx = x;
    *gy = y;
    *out_w = w;
    *out_h = h;
    if(video_rotate)
    {
        //rotate 滤镜会在缩放后交换宽高，因此先传交换后的尺寸
        *arg_x = h;
        *arg_y = w;
    }
    else
    {
        *arg_x = w;
        *arg_y = h;
    }
}

static void Video_ApplyVolume(void)
{
    char cmd[32];
    sprintf(cmd,"volume %d 1\n",video_volume);
    MPlayer_Send(&video_ctl,cmd);
}

static void Video_ApplySpeed(void)
{
    char cmd[32];
    //即使回到 1.0X 也要发送，才能把之前 0.5X/1.5X 的速度改回来
    sprintf(cmd,"speed_set %.2f\n",video_speed);
    MPlayer_Send(&video_ctl,cmd);
}

//此版 mplayer 的 FIFO pause 指令实测不能停住播放，改用信号暂停/恢复进程
static void Video_PausePlayer(void)
{
    if(video_ctl.pid > 0 && MPlayer_Alive(&video_ctl))
    {
        kill(video_ctl.pid,SIGSTOP);
    }
}

static void Video_ResumePlayer(void)
{
    if(video_ctl.pid > 0 && MPlayer_Alive(&video_ctl))
    {
        kill(video_ctl.pid,SIGCONT);
    }
}

static void Video_SeekTo(double seconds)
{
    char cmd[48];
    if(video_ctl.length > 0.0)
    {
        if(seconds < 0.0)
        {
            seconds = 0.0;
        }
        if(seconds > video_ctl.length)
        {
            seconds = video_ctl.length;
        }
    }
    if(seconds < 0.0)
    {
        seconds = 0.0;
    }
    sprintf(cmd,"seek %.2f 2\n",seconds);
    MPlayer_Send(&video_ctl,cmd);
    video_ctl.pos = seconds;
    video_seek_hold_pos = seconds;
    video_seek_hold_until = video_now_ms() + 300;
    MPlayer_QueryPos(&video_ctl);
    if(video_state == 2 && video_ctl.pid > 0 && MPlayer_Alive(&video_ctl))
    {
        video_pause_resume_deadline = video_now_ms() + 180;
        Video_ResumePlayer();
    }
}

static void Video_SeekBy(int delta)
{
    char cmd[32];
    double target = video_ctl.pos + delta;
    if(video_ctl.length > 0.0 && target > video_ctl.length)
    {
        target = video_ctl.length;
    }
    if(target < 0.0)
    {
        target = 0.0;
    }
    sprintf(cmd,"seek %+d\n",delta);
    MPlayer_Send(&video_ctl,cmd);
    video_ctl.pos = target;
    video_seek_hold_pos = target;
    video_seek_hold_until = video_now_ms() + 300;
    MPlayer_QueryPos(&video_ctl);
    if(video_state == 2 && video_ctl.pid > 0 && MPlayer_Alive(&video_ctl))
    {
        video_pause_resume_deadline = video_now_ms() + 180;
        Video_ResumePlayer();
    }
}

//启动当前视频；start_pos>0 时从该位置开始（全屏/旋转切换后恢复位置用）
static int Video_StartAt(double start_pos,int preserve_pause)
{
    char path[256];
    char args[360];
    char cmd[48];
    int gx, gy, arg_x, arg_y, out_w, out_h;
    int clear_h;

    snprintf(path,sizeof(path),"%s/%s",VIDEO_DIR,video_list[video_current]);
    if(video_src_index != video_current || video_src_w <= 0 || video_src_h <= 0)
    {
        Video_GetSourceSize(path,&video_src_w,&video_src_h);
        video_src_index = video_current;
    }
    Video_ComputeGeometry(&gx,&gy,&arg_x,&arg_y,&out_w,&out_h);
    printf("视频画面区域：x=%d y=%d w=%d h=%d（源 %dx%d 旋转=%d 全屏=%d）\n",
           gx,gy,out_w,out_h,video_src_w,video_src_h,video_rotate,video_fullscreen);

    //先结束旧播放器，再把视频区域清成黑色
    MPlayer_Kill(&video_ctl);
    clear_h = video_fullscreen ? 480 : VIDEO_NORMAL_AREA_H;
    Draw_Clear(0x000000);
    Draw_BlitRect(0,0,800,clear_h);

    if(video_rotate)
    {
        snprintf(args,sizeof(args),"-vf rotate=1 -geometry %d:%d -zoom -x %d -y %d \"%s\"",
                 gx,gy,arg_x,arg_y,path);
    }
    else
    {
        snprintf(args,sizeof(args),"-geometry %d:%d -zoom -x %d -y %d \"%s\"",
                 gx,gy,arg_x,arg_y,path);
    }
    if(MPlayer_Launch(&video_ctl,args) != 0)
    {
        video_state = 0;
        return -1;
    }

    video_pause_resume_deadline = 0;
    Video_ApplyVolume();
    Video_ApplySpeed();
    if(start_pos > 0.2)
    {
        sprintf(cmd,"seek %.2f 2\n",start_pos);
        MPlayer_Send(&video_ctl,cmd);
        video_ctl.pos = start_pos;
        video_seek_hold_pos = start_pos;
        video_seek_hold_until = video_now_ms() + 300;
    }
    MPlayer_QueryLength(&video_ctl);
    MPlayer_QueryPos(&video_ctl);
    if(preserve_pause && video_state == 2)
    {
        //暂停状态切换全屏/旋转等：让新播放器短暂运行以处理 seek 和查询，再恢复暂停
        video_pause_resume_deadline = video_now_ms() + 250;
    }
    return 0;
}

//绘制普通模式底部信息与控制栏（只刷新 y=340~479）
static void Video_DrawUI(double display_pos,double length,int dragging)
{
    char buf[160];
    char t1[24];
    char t2[24];
    char name[64];
    const char *labels[12];
    int fill_w = 0;

    if(video_fullscreen)
    {
        return;
    }

    Draw_Clear(0x000000);

    //第一行：序号+文件名；右侧音量与倍速（旋转时附加 ROT）
    if(video_count > 0)
    {
        Video_ShortName(name,sizeof(name),video_list[video_current],20);
    }
    else
    {
        strcpy(name,"-");
    }
    snprintf(buf,sizeof(buf),"%02d/%02d  %s",video_current + 1,video_count,name);
    Draw_Text(10,343,buf,2,0xF0F0F0);
    if(video_rotate)
    {
        snprintf(buf,sizeof(buf),"VOL %d%% %.1fX ROT",video_volume,video_speed);
    }
    else
    {
        snprintf(buf,sizeof(buf),"VOL %d%% %.1fX",video_volume,video_speed);
    }
    Draw_TextRight(790,343,buf,2,0xE0E0E0);

    //第二行：进度条 + 时间
    if(length > 0.0)
    {
        if(display_pos < 0.0)
        {
            display_pos = 0.0;
        }
        if(display_pos > length)
        {
            display_pos = length;
        }
        fill_w = (int)((double)VIDEO_PROGRESS_W * display_pos / length);
    }
    Draw_Rect(VIDEO_PROGRESS_X,VIDEO_PROGRESS_Y,VIDEO_PROGRESS_W,VIDEO_PROGRESS_H,0x303030);
    if(fill_w > 0)
    {
        Draw_Rect(VIDEO_PROGRESS_X,VIDEO_PROGRESS_Y,fill_w,VIDEO_PROGRESS_H,0xE6E6E6);
    }
    Draw_Outline(VIDEO_PROGRESS_X - 2,VIDEO_PROGRESS_Y - 2,VIDEO_PROGRESS_W + 4,VIDEO_PROGRESS_H + 4,1,0x808080);
    if(dragging)
    {
        int kx = VIDEO_PROGRESS_X + fill_w;
        if(kx > VIDEO_PROGRESS_X + VIDEO_PROGRESS_W - 4)
        {
            kx = VIDEO_PROGRESS_X + VIDEO_PROGRESS_W - 4;
        }
        Draw_Rect(kx,VIDEO_PROGRESS_Y - 4,4,VIDEO_PROGRESS_H + 8,0xFFFFFF);
    }
    Draw_FormatTime(t1,sizeof(t1),(int)display_pos);
    Draw_FormatTime(t2,sizeof(t2),(int)(length + 0.5));
    snprintf(buf,sizeof(buf),"%s / %s",t1,t2);
    Draw_Text(572,362,buf,2,0xE6E6E6);

    //按钮分隔线
    Draw_Rect(0,379,800,2,0x505050);
    Draw_Rect(0,430,800,2,0x505050);
    for(int vx = 133; vx < 800; vx += 133)
    {
        Draw_Rect(vx,380,1,100,0x505050);
    }

    labels[0] = "PREV";
    labels[1] = "NEXT";
    labels[2] = (video_state == 1) ? "PAUSE" : "PLAY";
    labels[3] = "-5s";
    labels[4] = "+5s";
    labels[5] = "FULL";
    labels[6] = "VOL-";
    labels[7] = "VOL+";
    labels[8] = "SPEED";
    labels[9] = "ROT";
    labels[10] = "LIST";
    labels[11] = "EXIT";
    for(int i = 0; i < 12; i++)
    {
        int row = i / 6;
        int col = i % 6;
        int bx = col * 133;
        int bw = (col == 5) ? 135 : 133;
        int by = 380 + row * 50;
        Draw_Rect(bx + 1,by + 1,bw - 2,48,0x181C24);
        Draw_Outline(bx,by,bw,50,1,0x506080);
        Draw_TextCenter(bx + bw / 2,by + 17,labels[i],2,0xFFFFFF);
    }

    Draw_BlitRect(0,VIDEO_BAR_Y,800,VIDEO_BAR_H);
}

//动态视频列表：每页6行，支持翻页；返回选中序号，-1 返回，-2 出错
static int Video_List_Show(int *page_ptr)
{
    int x = 0;
    int y = 0;
    int page = *page_ptr;
    int pages = (video_count + VIDEO_LIST_ROWS - 1) / VIDEO_LIST_ROWS;

    if(pages < 1)
    {
        pages = 1;
    }
    if(page < 0)
    {
        page = 0;
    }
    if(page >= pages)
    {
        page = pages - 1;
    }

    while(1)
    {
        char title[64];
        Draw_Clear(0x000000);
        Draw_Rect(0,0,800,60,0x101828);
        Draw_Rect(0,60,800,2,0x505050);
        Draw_Rect(120,0,2,60,0x505050);
        Draw_Rect(560,0,2,60,0x505050);
        Draw_Rect(660,0,2,60,0x505050);
        snprintf(title,sizeof(title),"VIDEO LIST %d/%d",page + 1,pages);
        Draw_TextCenter(340,22,title,2,0xFFFFFF);
        Draw_TextCenter(60,22,"PREV",2,page > 0 ? 0xFFFFFF : 0x555555);
        Draw_TextCenter(610,22,"NEXT",2,page + 1 < pages ? 0xFFFFFF : 0x555555);
        Draw_TextCenter(730,22,"BACK",2,0xFFFFFF);

        for(int row = 0; row < VIDEO_LIST_ROWS; row++)
        {
            int idx = page * VIDEO_LIST_ROWS + row;
            int row_y = 60 + row * 70;
            if(idx >= video_count)
            {
                break;
            }
            char line[160];
            char name[64];
            Video_ShortName(name,sizeof(name),video_list[idx],40);
            snprintf(line,sizeof(line),"%02d  %s",idx + 1,name);
            Draw_Text(24,row_y + 27,line,2,idx == video_current ? 0x00E080 : 0xFFFFFF);
            if(idx == video_current)
            {
                Draw_Outline(6,row_y + 4,788,62,2,0x00CC66);
            }
        }
        for(int ly = 130; ly < 480; ly += 70)
        {
            Draw_Rect(0,ly,800,1,0x303030);
        }
        Draw_BlitFull();

        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -2;
        }
        int zone = Ui_List_Zone(x,y);
        if(zone == 9)//返回
        {
            printf("返回视频播放界面\n");
            *page_ptr = page;
            return -1;
        }
        else if(zone == 10)//上一页
        {
            if(page > 0)
            {
                page--;
            }
        }
        else if(zone == 11)//下一页
        {
            if(page + 1 < pages)
            {
                page++;
            }
        }
        else if(zone >= 0 && zone < VIDEO_LIST_ROWS)
        {
            int idx = page * VIDEO_LIST_ROWS + zone;
            if(idx < video_count)
            {
                printf("选择第%d部视频\n",idx + 1);
                *page_ptr = page;
                return idx;
            }
        }
    }
}

static void Video_Signal(int sig)
{
    MPlayer_Close(&video_ctl);
    signal(sig,SIG_DFL);
    raise(sig);
}

int video_run(void)
{
    int touch_fd = -1;
    int running = 1;
    int start_delay = 0;
    int dragging = 0;
    int down = 0;
    int down_x = 0;
    int down_y = 0;
    int need_redraw = 1;
    int last_redraw_sec = -1;
    double drag_pos = 0.0;
    long long last_query_ms = 0;
    UiTouchEvent ev;

    if(Scan_Video() <= 0)
    {
        printf("没有找到视频文件\n");
        return -1;
    }
    video_current = 0;
    video_state = 1;
    video_fullscreen = 0;
    video_rotate = 0;
    video_speed = 1.0;
    video_speed_index = 0;
    video_src_w = 0;
    video_src_h = 0;
    video_src_index = -1;
    video_seek_hold_until = 0;
    video_pause_resume_deadline = 0;
    Video_LoadVolume();

    if(MPlayer_Init(&video_ctl,VIDEO_FIFO,VIDEO_LOG,VIDEO_PIDFILE) != 0)
    {
        return -1;
    }
    signal(SIGINT, Video_Signal);
    signal(SIGTERM, Video_Signal);

    touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        MPlayer_Close(&video_ctl);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }
    UiTouch_Reset();
    UiTouch_Flush(touch_fd);

    //启动第一段视频
    if(Video_StartAt(0.0,0) != 0)
    {
        close(touch_fd);
        MPlayer_Close(&video_ctl);
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        return -1;
    }
    video_state = 1;
    start_delay = 50;
    Video_DrawUI(0.0,video_ctl.length,0);
    last_redraw_sec = 0;
    need_redraw = 0;

    while(running)
    {
        //处理触摸事件
        while(UiTouch_Read(touch_fd,&ev) == 1)
        {
            if(video_fullscreen)//全屏模式：任意一次松手退出全屏
            {
                if(ev.type == UI_TOUCH_UP)
                {
                    double pos = video_ctl.pos;
                    if(video_seek_hold_until > 0 && video_now_ms() < video_seek_hold_until)
                    {
                        pos = video_seek_hold_pos;
                    }
                    video_fullscreen = 0;
                    if(Video_StartAt(pos,1) != 0)
                    {
                        video_state = 0;
                    }
                    else
                    {
                        start_delay = 50;
                    }
                    last_query_ms = 0;
                    last_redraw_sec = -1;
                    need_redraw = 1;
                }
                continue;
            }

            if(ev.type == UI_TOUCH_DOWN)
            {
                down = 1;
                down_x = ev.x;
                down_y = ev.y;
                dragging = 0;
                if(Ui_Video_Progress_Zone(ev.x,ev.y) && video_ctl.length > 0.0)
                {
                    double ratio = (double)(ev.x - VIDEO_PROGRESS_X) / VIDEO_PROGRESS_W;
                    if(ratio < 0.0)
                    {
                        ratio = 0.0;
                    }
                    if(ratio > 1.0)
                    {
                        ratio = 1.0;
                    }
                    drag_pos = ratio * video_ctl.length;
                    dragging = 1;
                    need_redraw = 1;
                }
            }
            else if(ev.type == UI_TOUCH_MOVE && down == 1)
            {
                if(dragging)
                {
                    double ratio = (double)(ev.x - VIDEO_PROGRESS_X) / VIDEO_PROGRESS_W;
                    if(ratio < 0.0)
                    {
                        ratio = 0.0;
                    }
                    if(ratio > 1.0)
                    {
                        ratio = 1.0;
                    }
                    drag_pos = ratio * video_ctl.length;
                    need_redraw = 1;
                }
            }
            else if(ev.type == UI_TOUCH_UP && down == 1)
            {
                int ddx = ev.x - down_x;
                int ddy = ev.y - down_y;
                down = 0;

                if(dragging)
                {
                    double ratio = (double)(ev.x - VIDEO_PROGRESS_X) / VIDEO_PROGRESS_W;
                    if(ratio < 0.0)
                    {
                        ratio = 0.0;
                    }
                    if(ratio > 1.0)
                    {
                        ratio = 1.0;
                    }
                    drag_pos = ratio * video_ctl.length;
                    printf("视频进度拖动到 %.1f 秒\n",drag_pos);
                    Video_SeekTo(drag_pos);
                    dragging = 0;
                    need_redraw = 1;
                }
                else if(abs(ddx) < 40 && abs(ddy) < 40)
                {
                    int zone = Ui_Video_Zone(ev.x,ev.y);
                    if(zone == 0)//上一部
                    {
                        video_current--;
                        if(video_current < 0)
                        {
                            video_current = video_count - 1;
                        }
                        video_state = 1;
                        if(Video_StartAt(0.0,0) == 0)
                        {
                            start_delay = 50;
                        }
                        last_query_ms = 0;
                        last_redraw_sec = -1;
                        need_redraw = 1;
                        printf("上一部\n");
                    }
                    else if(zone == 1)//下一部
                    {
                        video_current++;
                        if(video_current >= video_count)
                        {
                            video_current = 0;
                        }
                        video_state = 1;
                        if(Video_StartAt(0.0,0) == 0)
                        {
                            start_delay = 50;
                        }
                        last_query_ms = 0;
                        last_redraw_sec = -1;
                        need_redraw = 1;
                        printf("下一部\n");
                    }
                    else if(zone == 2)//暂停/继续
                    {
                        if(video_state == 1)
                        {
                            Video_PausePlayer();
                            video_state = 2;
                            video_pause_resume_deadline = 0;
                            need_redraw = 1;
                            printf("暂停播放\n");
                        }
                        else if(video_state == 2)
                        {
                            if(video_ctl.pid > 0 && MPlayer_Alive(&video_ctl))
                            {
                                Video_ResumePlayer();
                                video_state = 1;
                                video_pause_resume_deadline = 0;
                                last_query_ms = 0;
                                need_redraw = 1;
                                printf("继续播放\n");
                            }
                            else
                            {
                                //暂停期间播放器已经结束，自动切到下一部
                                video_current = (video_current + 1) % video_count;
                                video_state = 1;
                                if(Video_StartAt(0.0,0) == 0)
                                {
                                    start_delay = 50;
                                }
                                last_query_ms = 0;
                                last_redraw_sec = -1;
                                need_redraw = 1;
                                printf("开始播放\n");
                            }
                        }
                    }
                    else if(zone == 3)//快退5秒
                    {
                        Video_SeekBy(-5);
                        need_redraw = 1;
                        printf("快退5秒\n");
                    }
                    else if(zone == 4)//快进5秒
                    {
                        Video_SeekBy(5);
                        need_redraw = 1;
                        printf("快进5秒\n");
                    }
                    else if(zone == 5)//全屏切换
                    {
                        double pos = video_ctl.pos;
                        if(video_seek_hold_until > 0 && video_now_ms() < video_seek_hold_until)
                        {
                            pos = video_seek_hold_pos;
                        }
                        video_fullscreen = 1;
                        if(Video_StartAt(pos,1) == 0)
                        {
                            start_delay = 50;
                        }
                        last_query_ms = 0;
                        last_redraw_sec = -1;
                        need_redraw = 1;
                        printf("进入全屏播放\n");
                    }
                    else if(zone == 6)//音量-
                    {
                        video_volume -= VIDEO_VOLUME_STEP;
                        if(video_volume < 0)
                        {
                            video_volume = 0;
                        }
                        Video_ApplyVolume();
                        Video_SaveVolume();
                        need_redraw = 1;
                        printf("音量：%d%%\n",video_volume);
                    }
                    else if(zone == 7)//音量+
                    {
                        video_volume += VIDEO_VOLUME_STEP;
                        if(video_volume > 100)
                        {
                            video_volume = 100;
                        }
                        Video_ApplyVolume();
                        Video_SaveVolume();
                        need_redraw = 1;
                        printf("音量：%d%%\n",video_volume);
                    }
                    else if(zone == 8)//倍速
                    {
                        video_speed_index = (video_speed_index + 1) % 4;
                        video_speed = video_speeds[video_speed_index];
                        Video_ApplySpeed();
                        need_redraw = 1;
                        printf("播放倍速：%.1fX\n",video_speed);
                    }
                    else if(zone == 9)//旋转90度切换
                    {
                        double pos = video_ctl.pos;
                        if(video_seek_hold_until > 0 && video_now_ms() < video_seek_hold_until)
                        {
                            pos = video_seek_hold_pos;
                        }
                        video_rotate = !video_rotate;
                        if(Video_StartAt(pos,1) == 0)
                        {
                            start_delay = 50;
                        }
                        last_query_ms = 0;
                        last_redraw_sec = -1;
                        need_redraw = 1;
                        printf("画面旋转：%d\n",video_rotate);
                    }
                    else if(zone == 10)//列表
                    {
                        if(MPlayer_Alive(&video_ctl))
                        {
                            kill(video_ctl.pid,SIGSTOP);//暂停播放器进程，避免视频画面覆盖列表
                        }
                        video_pause_resume_deadline = 0;//列表期间保持停住
                        usleep(50000);
                        int page = video_current / VIDEO_LIST_ROWS;
                        int pick = Video_List_Show(&page);
                        UiTouch_Flush(touch_fd);//清掉列表操作期间主触摸缓存里的残留事件
                        if(pick == -2)
                        {
                            close(touch_fd);
                            MPlayer_Close(&video_ctl);
                            signal(SIGINT, SIG_DFL);
                            signal(SIGTERM, SIG_DFL);
                            return -1;
                        }
                        if(pick >= 0)//选择新视频
                        {
                            video_current = pick;
                            video_state = 1;
                            if(Video_StartAt(0.0,0) == 0)
                            {
                                start_delay = 50;
                            }
                            last_query_ms = 0;
                            last_redraw_sec = -1;
                            need_redraw = 1;
                        }
                        else//返回播放页
                        {
                            //先清掉列表画面；只有原本在播放才恢复进程，暂停状态保持停住
                            Draw_Clear(0x000000);
                            Draw_BlitFull();
                            if(video_state == 1 && MPlayer_Alive(&video_ctl))
                            {
                                kill(video_ctl.pid,SIGCONT);
                            }
                            last_query_ms = 0;
                            last_redraw_sec = -1;
                            need_redraw = 1;
                        }
                    }
                    else if(zone == 11)//退出
                    {
                        printf("退出视频播放\n");
                        running = 0;
                        break;
                    }
                }
            }
        }
        if(running == 0)
        {
            break;
        }

        //读取 mplayer 状态并定时查询进度
        MPlayer_ReadStatus(&video_ctl);
        long long now_ms = video_now_ms();

        //暂停时临时恢复用于处理 seek，到时间后再停住
        if(video_state == 2 && video_pause_resume_deadline > 0 && now_ms >= video_pause_resume_deadline)
        {
            Video_PausePlayer();
            video_pause_resume_deadline = 0;
        }

        //只在播放中（或暂停处理 seek 的短暂窗口）查询进度
        long long query_gap = (video_state == 2) ? 100 : 200;
        int want_query = (video_state == 1) || (video_state == 2 && video_pause_resume_deadline > 0);
        if(want_query && now_ms - last_query_ms >= query_gap && MPlayer_Alive(&video_ctl))
        {
            MPlayer_QueryPos(&video_ctl);
            if(!video_ctl.have_length)
            {
                MPlayer_QueryLength(&video_ctl);
            }
            last_query_ms = now_ms;
        }

        //启动延时与自动下一部
        if(start_delay > 0)
        {
            start_delay--;
        }
        else if(video_state == 1 && video_ctl.pid > 0 && MPlayer_Alive(&video_ctl) == 0)
        {
            printf("视频播放结束，自动下一部\n");
            video_current = (video_current + 1) % video_count;
            video_state = 1;
            if(Video_StartAt(0.0,0) == 0)
            {
                start_delay = 50;
            }
            last_query_ms = 0;
            last_redraw_sec = -1;
            need_redraw = 1;
        }

        //显示位置：拖动时用拖动位置，seek 后短暂用目标位置，否则用 mplayer 报告位置
        double display_pos = video_ctl.pos;
        if(dragging)
        {
            display_pos = drag_pos;
        }
        else if(video_seek_hold_until > 0 && now_ms < video_seek_hold_until)
        {
            display_pos = video_seek_hold_pos;
        }
        else
        {
            video_seek_hold_until = 0;
        }

        if(!video_fullscreen)
        {
            int shown_sec = (int)display_pos;
            if(shown_sec != last_redraw_sec)
            {
                need_redraw = 1;
                last_redraw_sec = shown_sec;
            }
            if(need_redraw)
            {
                Video_DrawUI(display_pos,video_ctl.length,dragging);
                need_redraw = 0;
            }
        }
        else
        {
            need_redraw = 0;
        }

        usleep(15000);
    }

    close(touch_fd);
    MPlayer_Close(&video_ctl);
    signal(SIGINT, SIG_DFL);
    signal(SIGTERM, SIG_DFL);
    return 0;
}
