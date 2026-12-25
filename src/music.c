#include "main.h"
#include <string.h>
#include <dirent.h>
#include <time.h>
#include <stdlib.h>
#include <signal.h>
#include "draw.h"
#include "ui_touch.h"
#include "ui_hit.h"
#include "strutil.h"
#include "mplayer_ctl.h"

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

//把文件名截短到适合界面显示的 ASCII 长度
static void Music_ShortName(char *out,int out_size,const char *name)
{
    int max_len = out_size - 1;
    if(max_len > 44)
    {
        max_len = 44;
    }
    strncpy(out,name,max_len);
    out[max_len] = '\0';
    if((int)strlen(name) > max_len && max_len >= 2)
    {
        out[max_len - 2] = '.';
        out[max_len - 1] = '.';
    }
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
    const char *status;
    const char *mode_text;
    const char *labels[8];
    int fill_w = 0;

    Draw_Clear(0x000000);

    if(music_state == 0)
    {
        status = "STOPPED";
    }
    else if(music_state == 1)
    {
        status = "PLAYING";
    }
    else
    {
        status = "PAUSED";
    }

    //第1行：曲目序号 + 播放状态
    if(music_count > 0)
    {
        snprintf(buf,sizeof(buf),"TRACK %d/%d",music_current + 1,music_count);
    }
    else
    {
        snprintf(buf,sizeof(buf),"TRACK 0/0");
    }
    Draw_Text(12,8,buf,2,0xF0F0F0);
    Draw_TextRight(788,8,status,2,music_state == 1 ? 0x7CFC8C : (music_state == 2 ? 0xFFD070 : 0xAAAAAA));

    //第2行：曲目文件名
    if(music_count > 0)
    {
        Music_ShortName(name,sizeof(name),music_list[music_current]);
    }
    else
    {
        strcpy(name,"-");
    }
    Draw_Text(12,30,name,2,0xCCCCCC);

    //进度条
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
    Draw_Rect(MUSIC_PROGRESS_X,MUSIC_PROGRESS_Y,MUSIC_PROGRESS_W,MUSIC_PROGRESS_H,0x303030);
    if(fill_w > 0)
    {
        Draw_Rect(MUSIC_PROGRESS_X,MUSIC_PROGRESS_Y,fill_w,MUSIC_PROGRESS_H,0xE6E6E6);
    }
    Draw_Outline(MUSIC_PROGRESS_X - 2,MUSIC_PROGRESS_Y - 2,MUSIC_PROGRESS_W + 4,MUSIC_PROGRESS_H + 4,1,0x808080);
    if(dragging)
    {
        int kx = MUSIC_PROGRESS_X + fill_w;
        if(kx > MUSIC_PROGRESS_X + MUSIC_PROGRESS_W - 4)
        {
            kx = MUSIC_PROGRESS_X + MUSIC_PROGRESS_W - 4;
        }
        Draw_Rect(kx,MUSIC_PROGRESS_Y - 4,4,MUSIC_PROGRESS_H + 8,0xFFFFFF);
    }

    //时间 + 音量 + 循环模式
    Draw_FormatTime(t1,sizeof(t1),(int)display_pos);
    Draw_FormatTime(t2,sizeof(t2),(int)(length + 0.5));
    snprintf(buf,sizeof(buf),"%s / %s",t1,t2);
    Draw_Text(12,84,buf,2,0xE0E0E0);
    if(music_mode == 0)
    {
        mode_text = "LOOP";
    }
    else if(music_mode == 1)
    {
        mode_text = "ONE";
    }
    else
    {
        mode_text = "RAND";
    }
    snprintf(buf,sizeof(buf),"VOL %d%%  MODE %s",music_volume,mode_text);
    Draw_TextRight(788,84,buf,2,0xE0E0E0);

    //分隔线
    Draw_Rect(0,MUSIC_BTN_Y0 - 2,800,2,0x505050);

    //2行x4列按钮
    labels[0] = "PREV";
    labels[1] = (music_state == 1) ? "PAUSE" : "PLAY";
    labels[2] = "NEXT";
    labels[3] = "MODE";
    labels[4] = "VOL-";
    labels[5] = "VOL+";
    labels[6] = "LIST";
    labels[7] = "EXIT";
    for(int i = 0; i < 8; i++)
    {
        int row = i / 4;
        int col = i % 4;
        int bx = col * MUSIC_BTN_COL_W;
        int by = MUSIC_BTN_Y0 + row * MUSIC_BTN_ROW_H;
        Draw_Rect(bx + 2,by + 2,MUSIC_BTN_COL_W - 4,MUSIC_BTN_ROW_H - 4,0x181C24);
        Draw_Outline(bx,by,MUSIC_BTN_COL_W,MUSIC_BTN_ROW_H,2,0x506080);
        Draw_TextCenter(bx + MUSIC_BTN_COL_W / 2,by + (MUSIC_BTN_ROW_H - 24) / 2,labels[i],3,0xFFFFFF);
    }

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
        Draw_Clear(0x000000);
        Draw_Rect(0,0,800,60,0x101828);
        Draw_Rect(0,60,800,2,0x505050);
        Draw_Rect(120,0,2,60,0x505050);
        Draw_Rect(560,0,2,60,0x505050);
        Draw_Rect(660,0,2,60,0x505050);
        snprintf(title,sizeof(title),"MUSIC LIST %d/%d",page + 1,pages);
        Draw_TextCenter(340,22,title,2,0xFFFFFF);
        Draw_TextCenter(60,22,"PREV",2,page > 0 ? 0xFFFFFF : 0x555555);
        Draw_TextCenter(610,22,"NEXT",2,page + 1 < pages ? 0xFFFFFF : 0x555555);
        Draw_TextCenter(730,22,"BACK",2,0xFFFFFF);

        for(int row = 0; row < MUSIC_LIST_ROWS; row++)
        {
            int idx = page * MUSIC_LIST_ROWS + row;
            int row_y = 60 + row * 70;
            if(idx >= music_count)
            {
                break;
            }
            char line[160];
            char name[64];
            Music_ShortName(name,sizeof(name),music_list[idx]);
            snprintf(line,sizeof(line),"%02d  %s",idx + 1,name);
            Draw_Text(24,row_y + 27,line,2,idx == music_current ? 0x00E080 : 0xFFFFFF);
            if(idx == music_current)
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
                                //暂停期间播放器已经结束，按循环模式切到下一首
                                Music_NextByMode();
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
                        printf("退出播放\n");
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
            printf("音乐播放结束，自动切换\n");
            Music_NextByMode();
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
