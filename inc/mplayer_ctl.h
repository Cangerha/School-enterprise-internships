#ifndef MPLAYER_CTL_H
#define MPLAYER_CTL_H

//独立的 mplayer slave 控制器：只管理自己启动的播放器（PID + FIFO + 输出日志）
typedef struct
{
    int fifo_fd;
    int pid;
    int log_fd;
    int pending_len;
    char fifo_path[48];
    char log_path[64];
    char pid_path[48];
    char pending[256];
    double pos;        //最近一次 ANS_TIME_POSITION
    double length;     //最近一次 ANS_LENGTH
    int have_length;
} MPlayerCtl;

//初始化控制管道与日志文件
int MPlayer_Init(MPlayerCtl *ctl,const char *fifo_path,const char *log_path,const char *pid_path);
//启动播放器：args 为 mplayer 参数（不含 -slave/-quiet/-input 与重定向）
int MPlayer_Launch(MPlayerCtl *ctl,const char *args);
//发送一条 slave 指令（自动补换行）
int MPlayer_Send(MPlayerCtl *ctl,const char *cmd);
//判断自己启动的播放器是否还在运行
int MPlayer_Alive(MPlayerCtl *ctl);
//结束自己启动的播放器
void MPlayer_Kill(MPlayerCtl *ctl);
//读取播放器输出日志中的 ANS_TIME_POSITION / ANS_LENGTH，返回 1 表示有更新
int MPlayer_ReadStatus(MPlayerCtl *ctl);
//发送位置/长度查询指令
void MPlayer_QueryPos(MPlayerCtl *ctl);
void MPlayer_QueryLength(MPlayerCtl *ctl);
//退出清理：发送 quit、结束进程、关闭并删除管道/日志
void MPlayer_Close(MPlayerCtl *ctl);

#endif
