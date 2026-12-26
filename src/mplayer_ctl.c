#include "main.h"
#include <string.h>
#include <signal.h>
#include <errno.h>
#include "mplayer_ctl.h"

int MPlayer_Init(MPlayerCtl *ctl,const char *fifo_path,const char *log_path,const char *pid_path)
{
    int fd;

    memset(ctl,0,sizeof(*ctl));
    ctl->fifo_fd = -1;
    ctl->log_fd = -1;
    ctl->pid = 0;
    strncpy(ctl->fifo_path,fifo_path,sizeof(ctl->fifo_path) - 1);
    strncpy(ctl->log_path,log_path,sizeof(ctl->log_path) - 1);
    strncpy(ctl->pid_path,pid_path,sizeof(ctl->pid_path) - 1);

    if(access(ctl->fifo_path,F_OK) == -1)
    {
        if(mkfifo(ctl->fifo_path,0777) == -1)
        {
            printf("创建播放控制管道失败了\n");
            return -1;
        }
    }
    ctl->fifo_fd = open(ctl->fifo_path,O_RDWR);
    if(ctl->fifo_fd == -1)
    {
        printf("打开播放控制管道失败了\n");
        return -1;
    }

    fd = open(ctl->log_path,O_WRONLY | O_CREAT | O_TRUNC,0644);
    if(fd != -1)
    {
        close(fd);
    }
    ctl->log_fd = open(ctl->log_path,O_RDONLY | O_NONBLOCK);
    return 0;
}

int MPlayer_Launch(MPlayerCtl *ctl,const char *args)
{
    char cmd[800];
    char line[32];
    int fd;

    if(ctl == NULL || ctl->fifo_fd < 0)
    {
        return -1;
    }

    //先结束自己上一次启动的播放器（不影响其它模块的播放器）
    MPlayer_Kill(ctl);

    //重新创建/截断输出日志并从头读取
    if(ctl->log_fd >= 0)
    {
        close(ctl->log_fd);
        ctl->log_fd = -1;
    }
    fd = open(ctl->log_path,O_WRONLY | O_CREAT | O_TRUNC,0644);
    if(fd != -1)
    {
        close(fd);
    }
    ctl->log_fd = open(ctl->log_path,O_RDONLY | O_NONBLOCK);
    ctl->pending_len = 0;
    ctl->pos = 0.0;
    ctl->length = 0.0;
    ctl->have_length = 0;

    snprintf(cmd,sizeof(cmd),
             ": > %s; mplayer -slave -quiet -input file=%s %s < /dev/null > %s 2>&1 & echo $! > %s",
             ctl->log_path,ctl->fifo_path,args,ctl->log_path,ctl->pid_path);
    if(system(cmd) == -1)
    {
        printf("启动播放器失败了\n");
        return -1;
    }

    //等待 shell 把 mplayer 的 PID 写入文件
    ctl->pid = 0;
    for(int i = 0; i < 30; i++)
    {
        FILE *fp = fopen(ctl->pid_path,"r");
        if(fp != NULL)
        {
            line[0] = '\0';
            if(fgets(line,sizeof(line),fp) != NULL)
            {
                ctl->pid = atoi(line);
            }
            fclose(fp);
        }
        if(ctl->pid > 0)
        {
            break;
        }
        usleep(10000);
    }
    if(ctl->pid <= 0)
    {
        printf("获取播放器进程号失败了\n");
        return -1;
    }
    return 0;
}

int MPlayer_Send(MPlayerCtl *ctl,const char *cmd)
{
    int len;

    if(ctl == NULL || ctl->fifo_fd < 0)
    {
        return -1;
    }
    len = strlen(cmd);
    if(write(ctl->fifo_fd,cmd,len) != len)
    {
        printf("发送播放器控制指令失败了\n");
        return -1;
    }
    return 0;
}

int MPlayer_Alive(MPlayerCtl *ctl)
{
    if(ctl == NULL || ctl->pid <= 0)
    {
        return 0;
    }
    if(kill(ctl->pid,0) == 0)
    {
        return 1;
    }
    if(errno == EPERM)
    {
        return 1;
    }
    return 0;
}

void MPlayer_Kill(MPlayerCtl *ctl)
{
    if(ctl == NULL || ctl->pid <= 0)
    {
        return;
    }
    kill(ctl->pid,SIGKILL);
    usleep(10000);
    ctl->pid = 0;
}

static int mplayer_parse_line(MPlayerCtl *ctl,const char *line)
{
    int updated = 0;
    const char *p;
    double v;

    p = strstr(line,"ANS_TIME_POSITION=");
    if(p != NULL && sscanf(p + 18,"%lf",&v) == 1)
    {
        ctl->pos = v;
        updated = 1;
    }
    p = strstr(line,"ANS_LENGTH=");
    if(p != NULL && sscanf(p + 11,"%lf",&v) == 1)
    {
        ctl->length = v;
        ctl->have_length = 1;
        updated = 1;
    }
    return updated;
}

int MPlayer_ReadStatus(MPlayerCtl *ctl)
{
    char buf[512];
    ssize_t n;
    int updated = 0;

    if(ctl == NULL || ctl->log_fd < 0)
    {
        return 0;
    }
    while((n = read(ctl->log_fd,buf,sizeof(buf))) > 0)
    {
        for(ssize_t i = 0; i < n; i++)
        {
            char c = buf[i];
            if(c == '\n')
            {
                ctl->pending[ctl->pending_len] = '\0';
                if(ctl->pending_len > 0 && mplayer_parse_line(ctl,ctl->pending))
                {
                    updated = 1;
                }
                ctl->pending_len = 0;
            }
            else if(c != '\r')
            {
                if(ctl->pending_len < (int)sizeof(ctl->pending) - 1)
                {
                    ctl->pending[ctl->pending_len++] = c;
                }
                else
                {
                    ctl->pending_len = 0;
                }
            }
        }
    }
    return updated;
}

void MPlayer_QueryPos(MPlayerCtl *ctl)
{
    MPlayer_Send(ctl,"get_time_pos\n");
}

void MPlayer_QueryLength(MPlayerCtl *ctl)
{
    MPlayer_Send(ctl,"get_time_length\n");
}

void MPlayer_Close(MPlayerCtl *ctl)
{
    if(ctl == NULL)
    {
        return;
    }
    if(ctl->fifo_fd >= 0)
    {
        MPlayer_Send(ctl,"quit\n");
    }
    MPlayer_Kill(ctl);
    if(ctl->log_fd >= 0)
    {
        close(ctl->log_fd);
        ctl->log_fd = -1;
    }
    if(ctl->fifo_fd >= 0)
    {
        close(ctl->fifo_fd);
        ctl->fifo_fd = -1;
    }
    if(ctl->fifo_path[0] != '\0')
    {
        unlink(ctl->fifo_path);
    }
    if(ctl->pid_path[0] != '\0')
    {
        remove(ctl->pid_path);
    }
}
