#include "main.h"
#include "process_manager.h"
#include <string.h>
#include <dirent.h>
#include <time.h>
#include <stdlib.h>
#include <signal.h>
#include "draw.h"
#include "ui_touch.h"
#include "ui_hit.h"
#include "ui_style.h"
#include "strutil.h"
#include "mplayer_ctl.h"

// 界面资源（BMP 贴图，由 UiStyle 绘制）
#define UI_MUSIC_BG           "/root/project/ui/music/ui_music_bg.bmp"
#define UI_MUSIC_BTN_PLAY     "/root/project/ui/music/ui_music_btn_play.bmp"
#define UI_MUSIC_STATUS_PLAY  "/root/project/ui/music/ui_music_status_play.bmp"
#define UI_MUSIC_STATUS_PAUSE "/root/project/ui/music/ui_music_status_pause.bmp"
#define UI_MUSIC_STATUS_STOP  "/root/project/ui/music/ui_music_status_stop.bmp"
#define UI_MUSIC_FILL         "/root/project/ui/music/ui_music_progress_fill.bmp"
#define UI_MUSIC_KNOB         "/root/project/ui/music/ui_music_progress_knob.bmp"
#define UI_MUSIC_MODE_SEQ     "/root/project/ui/music/ui_music_mode_seq.bmp"
#define UI_MUSIC_MODE_SINGLE  "/root/project/ui/music/ui_music_mode_single.bmp"
#define UI_MUSIC_MODE_RAND    "/root/project/ui/music/ui_music_mode_rand.bmp"
#define UI_MUSIC_LIST_BG      "/root/project/ui/music/ui_music_list_bg.bmp"
#define UI_LIST_SEL           "/root/project/ui/common/ui_list_sel.bmp"
#define UI_LIST_PREV_OFF      "/root/project/ui/common/ui_list_prev_off.bmp"
#define UI_LIST_NEXT_OFF      "/root/project/ui/common/ui_list_next_off.bmp"

#define MAX_MUSIC 50
#define MUSIC_DIR "/root/project/music"
#define MUSIC_FIFO "/fifo_music"
#define MUSIC_LOG "/tmp/music_mplayer.log"
#define MUSIC_PIDFILE "/tmp/music.pid"
#define MUSIC_VOL_FILE "/root/project/.music_volume"
#define MUSIC_VOLUME_STEP 10
#define MUSIC_LIST_ROWS 6

//界面布局（与 ui_hit.h 的音乐触摸分区保持一致）
#define MUSIC_PROGRESS_X 20
#define MUSIC_PROGRESS_Y 58
#define MUSIC_PROGRESS_W 760
#define MUSIC_PROGRESS_H 16
#define MUSIC_BTN_Y0 110
#define MUSIC_BTN_ROW_H 185
#define MUSIC_BTN_COL_W 200

static char music_list[MAX_MUSIC][128];
static int music_count = 0;
static int music_current = 0;
static int music_volume = 100;
static int music_mode = 0;//0 顺序循环 1 单曲循环 2 随机
static int music_state = 0;//0 未播放 1 播放中 2 暂停中
static int music_background_restart = 0;
static MPlayerCtl music_ctl;
//暂停状态下拖动进度时，临时恢复播放器处理 seek 后再次暂停的截止时间
static long long music_pause_resume_deadline = 0;

//扫描 /root/project/music 下的 .mp3 并按文件名自然排序
int Scan_Music(void)
{
    music_count = 0;
    DIR *dir = opendir(MUSIC_DIR);
    if(dir == NULL)
    {
        printf("打开音乐目录失败了\n");
        return -1;
    }

    struct dirent *ent;
    while((ent = readdir(dir)) != NULL && music_count < MAX_MUSIC)
    {
        int len = strlen(ent->d_name);
        if(len > 4 && strcmp(ent->d_name + len - 4, ".mp3") == 0)
        {
            strncpy(music_list[music_count], ent->d_name, sizeof(music_list[0]) - 1);
            music_list[music_count][sizeof(music_list[0]) - 1] = '\0';
            music_count++;
        }
    }
    closedir(dir);

    for(int i = 0; i < music_count - 1; i++)
    {
        for(int j = i + 1; j < music_count; j++)
        {
            if(Str_NaturalCompare(music_list[i],music_list[j]) > 0)
            {
                char temp[128];
                strcpy(temp,music_list[i]);
                strcpy(music_list[i],music_list[j]);
                strcpy(music_list[j],temp);
            }
        }
    }
    return music_count;
}

static long long music_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

//读取/保存上次音量（保存在工程目录下的小文件里）
static void Music_LoadVolume(void)
{
    FILE *fp = fopen(MUSIC_VOL_FILE,"r");
    int v = 100;
    if(fp != NULL)
    {
        if(fscanf(fp,"%d",&v) == 1 && v >= 0 && v <= 100)
        {
            music_volume = v;
        }
        fclose(fp);
    }
}

static void Music_SaveVolume(void)
{
    FILE *fp = fopen(MUSIC_VOL_FILE,"w");
    if(fp != NULL)
    {
        fprintf(fp,"%d\n",music_volume);
        fclose(fp);
    }
}

//把文件名按像素宽度截短（支持中文/英文/数字混合，保留完整字符）
static void Music_ShortName(char *out,int out_size,const char *name,int max_width)
{
    Draw_Truncate(out,out_size,name,max_width,1);
}

static void Music_ApplyVolume(void)
{
    char cmd[32];
    sprintf(cmd,"volume %d 1\n",music_volume);
    MPlayer_Send(&music_ctl,cmd);
}

static void Music_QueryNow(void)
{
    if(music_state == 1 && MPlayer_Alive(&music_ctl))
    {
        MPlayer_QueryPos(&music_ctl);
        if(!music_ctl.have_length)
        {
            MPlayer_QueryLength(&music_ctl);
        }
    }
}

//此版 mplayer 的 FIFO pause 指令实测不能停住播放，改用信号暂停/恢复进程
static void Music_PausePlayer(void)
{
    if(music_ctl.pid > 0 && MPlayer_Alive(&music_ctl))
    {
        kill(music_ctl.pid,SIGSTOP);
    }
}

static void Music_ResumePlayer(void)
{
    if(music_ctl.pid > 0 && MPlayer_Alive(&music_ctl))
    {
        kill(music_ctl.pid,SIGCONT);
    }
}

//按当前循环模式算出下一首曲目
static void Music_NextByMode(void)
{
    if(music_mode == 1)//单曲循环
    {
        //保持当前曲目
    }
    else if(music_mode == 2 && music_count > 1)//随机
    {
        int next = music_current;
        while(next == music_current)
        {
            next = rand() % music_count;
        }
        music_current = next;
    }
    else//顺序循环
    {
        music_current = (music_current + 1) % music_count;
    }
}

//拖动进度条松手后：发送绝对定位 seek，并短暂用目标位置显示避免旧回复导致跳动
static double music_seek_hold_pos = 0.0;
static long long music_seek_hold_until = 0;

static void Music_SeekTo(double seconds)
{
    char cmd[48];
    if(music_ctl.length > 0.0)
    {
        if(seconds < 0.0)
        {
            seconds = 0.0;
        }
        if(seconds > music_ctl.length)
        {
            seconds = music_ctl.length;
        }
    }
    if(seconds < 0.0)
    {
        seconds = 0.0;
    }
    sprintf(cmd,"seek %.2f 2\n",seconds);
    MPlayer_Send(&music_ctl,cmd);
    music_ctl.pos = seconds;
    music_seek_hold_pos = seconds;
    music_seek_hold_until = music_now_ms() + 300;
    MPlayer_QueryPos(&music_ctl);
    if(music_state == 2 && music_ctl.pid > 0 && MPlayer_Alive(&music_ctl))
    {
        //暂停状态下也要让播放器短暂运行一下，才能处理 seek 指令
        music_pause_resume_deadline = music_now_ms() + 180;
        Music_ResumePlayer();
    }
}

//开始播放当前选中的音乐并重置启动延时
static int Music_StartTrack(int *start_delay)
{
    char path[256];
    char args[320];

    sprintf(path,"%s/%s",MUSIC_DIR,music_list[music_current]);
    sprintf(args,"\"%s\"",path);
    if(MPlayer_Launch(&music_ctl,args) != 0)
    {
        music_state = 0;
        return -1;
    }
    Music_ApplyVolume();
    MPlayer_QueryLength(&music_ctl);
    MPlayer_QueryPos(&music_ctl);
    music_state = 1;
    *start_delay = 40;
    music_seek_hold_until = 0;
    music_pause_resume_deadline = 0;
    return 0;
}

static void Music_DrawUI(double display_pos,double length,int dragging)
{
    char buf[160];
    char t1[24];
    char t2[24];
    char name[64];
    const char *status_patch;
    const char *mode_patch;
    int fill_w = 0;
    int knob_x;

    (void)dragging;

    // 背景资源（含进度条轨道、“曲目/音量/模式”文字与 8 个图标按钮）
    if(UiStyle_DrawBackground(UI_MUSIC_BG) != 0)
    {
        Draw_Clear(0xF4F7FC);
    }

    // 右上角状态标签（贴图）
    if(music_state == 1)
    {
        status_patch = UI_MUSIC_STATUS_PLAY;
    }
    else if(music_state == 2)
    {
        status_patch = UI_MUSIC_STATUS_PAUSE;
    }
    else
    {
        status_patch = UI_MUSIC_STATUS_STOP;
    }
    UiStyle_DrawImage(status_patch,660,4);

    // 播放/暂停按钮：背景默认“暂停”态，非播放中切换为“播放”贴图
    if(music_state != 1)
    {
        UiStyle_DrawImage(UI_MUSIC_BTN_PLAY,200,110);
    }

    // 第1行：曲目序号（“曲目”文字已烘焙在背景中，数字用字形图集绘制）
    if(music_count > 0)
    {
        snprintf(buf,sizeof(buf),"%d/%d",music_current + 1,music_count);
    }
    else
    {
        strcpy(buf,"0/0");
    }
    UiStyle_DrawNumber(buf,50,11,UI_COLOR_SUB);

    // 第2行：曲目文件名（动态内容，由 16px 点阵字库绘制）
    if(music_count > 0)
    {
        Music_ShortName(name,sizeof(name),music_list[music_current],600);
    }
    else
    {
        strcpy(name,"-");
    }
    Draw_Text(16,30,name,1,UI_COLOR_INK);

    // 进度条：填充贴图 + 圆形滑块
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
        fill_w = (int)((double)MUSIC_PROGRESS_W * display_pos / length);
    }
    if(fill_w > MUSIC_PROGRESS_W)
    {
        fill_w = MUSIC_PROGRESS_W;
    }
    if(fill_w > 0)
    {
        UiStyle_DrawImageClipX(UI_MUSIC_FILL,MUSIC_PROGRESS_X,MUSIC_PROGRESS_Y,fill_w);
    }
    knob_x = MUSIC_PROGRESS_X + fill_w;
    if(knob_x < MUSIC_PROGRESS_X)
    {
        knob_x = MUSIC_PROGRESS_X;
    }
    if(knob_x > MUSIC_PROGRESS_X + MUSIC_PROGRESS_W)
    {
        knob_x = MUSIC_PROGRESS_X + MUSIC_PROGRESS_W;
    }
    UiStyle_DrawImage(UI_MUSIC_KNOB,knob_x - 16,MUSIC_PROGRESS_Y + MUSIC_PROGRESS_H / 2 - 16);

    // 时间（字形图集）
    Draw_FormatTime(t1,sizeof(t1),(int)display_pos);
    Draw_FormatTime(t2,sizeof(t2),(int)(length + 0.5));
    snprintf(buf,sizeof(buf),"%s / %s",t1,t2);
    UiStyle_DrawNumber(buf,20,82,UI_COLOR_SUB);

    // 音量数值（“音量”文字已烘焙在背景中）
    snprintf(buf,sizeof(buf),"%d%%",music_volume);
    UiStyle_DrawNumber(buf,662,82,UI_COLOR_SUB);

    // 循环模式文字贴图（“模式”文字已烘焙在背景中）
    if(music_mode == 0)
    {
        mode_patch = UI_MUSIC_MODE_SEQ;
    }
    else if(music_mode == 1)
    {
        mode_patch = UI_MUSIC_MODE_SINGLE;
    }
    else
    {
        mode_patch = UI_MUSIC_MODE_RAND;
    }
    UiStyle_DrawImage(mode_patch,740,78);

    Draw_BlitFull();
}

//动态音乐列表：每页6行，支持翻页；返回选中序号，-1 返回，-2 出错
static int Music_List_Show(int *page_ptr)
{
    int x = 0;
    int y = 0;
    int page = *page_ptr;
    int pages = (music_count + MUSIC_LIST_ROWS - 1) / MUSIC_LIST_ROWS;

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
        if(UiStyle_DrawBackground(UI_MUSIC_LIST_BG) != 0)
        {
            Draw_Clear(0xF4F7FC);
        }
        snprintf(title,sizeof(title),"%d/%d",page + 1,pages);
        UiStyle_DrawNumber(title,361,25,UI_COLOR_INK);
        if(page <= 0)
        {
            UiStyle_DrawImage(UI_LIST_PREV_OFF,16,8);
        }
        if(page + 1 >= pages)
        {
            UiStyle_DrawImage(UI_LIST_NEXT_OFF,566,8);
        }

        for(int row = 0; row < MUSIC_LIST_ROWS; row++)
        {
            int idx = page * MUSIC_LIST_ROWS + row;
            int row_y = 60 + row * 70;
            if(idx >= music_count)
            {
                break;
            }
            char idxbuf[16];
            char name[480];
            int selected = (idx == music_current);
            if(selected)
            {
                UiStyle_DrawImage(UI_LIST_SEL,8,row_y + 5);
            }
            snprintf(idxbuf,sizeof(idxbuf),"%02d",idx + 1);
            UiStyle_DrawNumber(idxbuf,26,row_y + 29,selected ? UI_COLOR_ACCENT : UI_COLOR_SUB);
            Music_ShortName(name,sizeof(name),music_list[idx],700);
            Draw_Text(62,row_y + 27,name,1,selected ? UI_COLOR_ACCENT : UI_COLOR_INK);
        }
        Draw_BlitFull();

        if(Get_Touch_Data(&x,&y) != 0)
        {
            return -2;
        }
        int zone = Ui_List_Zone(x,y);
        if(zone == 9)//返回
        {
            printf("返回音乐播放界面\n");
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
        else if(zone >= 0 && zone < MUSIC_LIST_ROWS)
        {
            int idx = page * MUSIC_LIST_ROWS + zone;
            if(idx < music_count)
            {
                printf("选择第%d首音乐\n",idx + 1);
                *page_ptr = page;
                return idx;
            }
        }
    }
}

int music_run(void)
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

    if(Scan_Music() <= 0)
    {
        printf("没有找到音乐文件\n");
        return -1;
    }
    music_current = 0;
    music_state = 0;
    music_mode = 0;
    Music_LoadVolume();
    srand((unsigned)time(NULL));

    if(MPlayer_Init(&music_ctl,MUSIC_FIFO,MUSIC_LOG,MUSIC_PIDFILE) != 0)
    {
        return -1;
    }
    touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        MPlayer_Close(&music_ctl);
        return -1;
    }
    UiTouch_Reset();
    UiTouch_Flush(touch_fd);

    while(running)
    {
        //处理触摸事件
        while(UiTouch_Read(touch_fd,&ev) == 1)
        {
            if(ev.type == UI_TOUCH_DOWN)
            {
                down = 1;
                down_x = ev.x;
                down_y = ev.y;
                dragging = 0;
                if(Ui_Music_Progress_Zone(ev.x,ev.y) && music_state != 0 && music_ctl.length > 0.0)
                {
                    double ratio = (double)(ev.x - MUSIC_PROGRESS_X) / MUSIC_PROGRESS_W;
                    if(ratio < 0.0)
                    {
                        ratio = 0.0;
                    }
                    if(ratio > 1.0)
                    {
                        ratio = 1.0;
                    }
                    drag_pos = ratio * music_ctl.length;
                    dragging = 1;
                    need_redraw = 1;
                }
            }
            else if(ev.type == UI_TOUCH_MOVE && down == 1)
            {
                if(dragging)
                {
                    double ratio = (double)(ev.x - MUSIC_PROGRESS_X) / MUSIC_PROGRESS_W;
                    if(ratio < 0.0)
                    {
                        ratio = 0.0;
                    }
                    if(ratio > 1.0)
                    {
                        ratio = 1.0;
                    }
                    drag_pos = ratio * music_ctl.length;
                    need_redraw = 1;
                }
            }
            else if(ev.type == UI_TOUCH_UP && down == 1)
            {
                int ddx = ev.x - down_x;
                int ddy = ev.y - down_y;
                down = 0;

                if(down_y >= 390 && ddy <= -90)
                {
                    printf("音乐进入后台任务\n");
                    music_background_restart = 1;
                    dragging = 0;
                    AppTask_BackgroundNow();
                    need_redraw = 1;
                    continue;
                }

                if(dragging)
                {
                    double ratio = (double)(ev.x - MUSIC_PROGRESS_X) / MUSIC_PROGRESS_W;
                    if(ratio < 0.0)
                    {
                        ratio = 0.0;
                    }
                    if(ratio > 1.0)
                    {
                        ratio = 1.0;
                    }
                    drag_pos = ratio * music_ctl.length;
                    printf("进度拖动到 %.1f 秒\n",drag_pos);
                    Music_SeekTo(drag_pos);
                    dragging = 0;
                    need_redraw = 1;
                }
                else if(abs(ddx) < 40 && abs(ddy) < 40)
                {
                    int zone = Ui_Music_Zone(ev.x,ev.y);
                    if(zone == 0)//上一首
                    {
                        music_current--;
                        if(music_current < 0)
                        {
                            music_current = music_count - 1;
                        }
                        if(Music_StartTrack(&start_delay) == 0)
                        {
                            last_query_ms = 0;
                            need_redraw = 1;
                        }
                        printf("上一首\n");
                    }
                    else if(zone == 1)//播放/暂停切换
                    {
                        if(music_state == 0)
                        {
                            if(Music_StartTrack(&start_delay) == 0)
                            {
                                last_query_ms = 0;
                                need_redraw = 1;
                                printf("开始播放\n");
                            }
                        }
                        else if(music_state == 1)
                        {
                            Music_PausePlayer();
                            music_state = 2;
                            music_pause_resume_deadline = 0;
                            need_redraw = 1;
                            printf("暂停播放\n");
                        }
                        else if(music_state == 2)
                        {
                            if(music_ctl.pid > 0 && MPlayer_Alive(&music_ctl))
                            {
                                Music_ResumePlayer();
                                music_state = 1;
                                music_pause_resume_deadline = 0;
                                last_query_ms = 0;
                                need_redraw = 1;
                                printf("继续播放\n");
                            }
                            else
                            {
                                if(music_background_restart)
                                {
                                    music_background_restart = 0;
                                    printf("后台恢复当前曲目\n");
                                }
                                else
                                {
                                    //暂停期间播放器已经结束，按循环模式切到下一首
                                    Music_NextByMode();
                                }
                                if(Music_StartTrack(&start_delay) == 0)
                                {
                                    last_query_ms = 0;
                                    need_redraw = 1;
                                    printf("开始播放\n");
                                }
                            }
                        }
                    }
                    else if(zone == 2)//下一首
                    {
                        music_current++;
                        if(music_current >= music_count)
                        {
                            music_current = 0;
                        }
                        if(Music_StartTrack(&start_delay) == 0)
                        {
                            last_query_ms = 0;
                            need_redraw = 1;
                        }
                        printf("下一首\n");
                    }
                    else if(zone == 3)//循环模式
                    {
                        music_mode = (music_mode + 1) % 3;
                        need_redraw = 1;
                        printf("循环模式：%d\n",music_mode);
                    }
                    else if(zone == 4)//音量-
                    {
                        music_volume -= MUSIC_VOLUME_STEP;
                        if(music_volume < 0)
                        {
                            music_volume = 0;
                        }
                        Music_ApplyVolume();
                        Music_SaveVolume();
                        need_redraw = 1;
                        printf("音量：%d%%\n",music_volume);
                    }
                    else if(zone == 5)//音量+
                    {
                        music_volume += MUSIC_VOLUME_STEP;
                        if(music_volume > 100)
                        {
                            music_volume = 100;
                        }
                        Music_ApplyVolume();
                        Music_SaveVolume();
                        need_redraw = 1;
                        printf("音量：%d%%\n",music_volume);
                    }
                    else if(zone == 6)//列表
                    {
                        int page = music_current / MUSIC_LIST_ROWS;
                        int pick = Music_List_Show(&page);
                        UiTouch_Flush(touch_fd);//清掉列表操作期间主触摸缓存里的残留事件
                        if(pick == -2)
                        {
                            close(touch_fd);
                            MPlayer_Close(&music_ctl);
                            return -1;
                        }
                        if(pick >= 0 && pick != music_current)
                        {
                            music_current = pick;
                            if(Music_StartTrack(&start_delay) == 0)
                            {
                                last_query_ms = 0;
                            }
                        }
                        last_query_ms = 0;
                        need_redraw = 1;
                    }
                    else if(zone == 7)//退出
                    {
                        printf("进入后台任务\n");
                        music_background_restart = 1;
                        AppTask_BackgroundNow();
                        need_redraw = 1;
                    }
                }
            }
        }
        if(running == 0)
        {
            break;
        }

        //读取 mplayer 返回的位置/时长
        MPlayer_ReadStatus(&music_ctl);
        long long now_ms = music_now_ms();

        //暂停时临时恢复用于处理 seek，到时间后再停住
        if(music_state == 2 && music_pause_resume_deadline > 0 && now_ms >= music_pause_resume_deadline)
        {
            Music_PausePlayer();
            music_pause_resume_deadline = 0;
        }

        //只在播放中查询进度，暂停时不发送查询指令
        if(music_state == 1 && now_ms - last_query_ms >= 200)
        {
            Music_QueryNow();
            last_query_ms = now_ms;
        }

        //启动延时与自动下一首
        if(start_delay > 0)
        {
            start_delay--;
        }
        else if(music_state == 1 && music_ctl.pid > 0 && MPlayer_Alive(&music_ctl) == 0)
        {
            if(music_background_restart)
            {
                music_background_restart = 0;
                printf("后台恢复当前曲目\n");
            }
            else
            {
                printf("音乐播放结束，自动切换\n");
                Music_NextByMode();
            }
            if(Music_StartTrack(&start_delay) == 0)
            {
                last_query_ms = 0;
                need_redraw = 1;
            }
            else
            {
                music_state = 0;
                need_redraw = 1;
            }
        }

        //显示用位置：拖动时用拖动位置，seek 后短暂用目标位置，否则用 mplayer 报告位置
        double display_pos = music_ctl.pos;
        if(dragging)
        {
            display_pos = drag_pos;
        }
        else if(music_seek_hold_until > 0 && now_ms < music_seek_hold_until)
        {
            display_pos = music_seek_hold_pos;
        }
        else
        {
            music_seek_hold_until = 0;
        }

        int shown_sec = (int)display_pos;
        if(shown_sec != last_redraw_sec)
        {
            need_redraw = 1;
            last_redraw_sec = shown_sec;
        }
        if(need_redraw)
        {
            Music_DrawUI(display_pos,music_ctl.length,dragging);
            need_redraw = 0;
        }

        usleep(15000);
    }

    close(touch_fd);
    MPlayer_Close(&music_ctl);
    return 0;
}
