#ifndef PROCESS_MANAGER_H
#define PROCESS_MANAGER_H

typedef int (*AppTaskEntry)(void);

//写入控制台和 /tmp/app_process.log 的进程状态日志。
void Process_Log(const char *action,const char *name,int pid);

//由主进程创建并管理一个独立模块进程，返回后模块仍保留在后台。
int AppTask_Run(const char *name,AppTaskEntry entry);
//在模块触摸循环识别到上滑后暂停整个模块进程组。
void AppTask_BackgroundNow(void);
//显示最近任务卡片，可从任意菜单页进入。
void AppTask_ShowRecent(void);
//显示页面并等待点击/上滑（show_shine!=0 时先播放扫光）；上滑打开最近任务后继续等待，点击返回0并带出坐标，失败-1
int AppTask_WaitPageTouch(const char *page,int show_shine,int *x,int *y);

#endif
