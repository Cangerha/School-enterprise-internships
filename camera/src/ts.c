#include "ts.h"

/*
	获取触摸屏状态
	参数：
		ts_x：存储x坐标的变量地址
		ts_y：存储y坐标的变量地址
	返回值：
		1：下划
		2：上划
		3：右划
		4：左划
		5：点击
*/
int get_xy(int *ts_x, int *ts_y)
{
	//1.打开触摸屏
	int ts_fd = open("/dev/input/event0", O_RDONLY);
	if(ts_fd < 0)
	{
		perror("打开触摸屏失败");
		return -1;
	}
	
	//定义事件结构体
	struct input_event buf;
	int x_s, y_s, x_e, y_e;
	//2.循环读取触摸屏中数据
	while(1)
	{
		read(ts_fd, &buf, sizeof(buf));
		//X轴事件
		if(buf.type == 3 && buf.code == 0)
		{
			*ts_x = buf.value;
		}
		//Y轴事件
		if(buf.type == 3 && buf.code == 1)
		{
			*ts_y = buf.value;
		}
		//按下的判断
		if(buf.type == 1 && buf.code == 330 && buf.value == 1)
		{
			x_s = *ts_x;
			y_s = *ts_y;
		}
		//判断事件是否是自己想要的（松手判断）
		if(buf.type == 1 && buf.code == 330 && buf.value == 0)
		{
			x_e = *ts_x;
			y_e = *ts_y;
			break;
		}
	}
	
	//3.关闭触摸屏
	close(ts_fd);
	
	//根据坐标判断划动方向，并返回对应的值
	if(x_e - x_s > -50 && x_e - x_s < 50)
	{
		if(y_e - y_s > -50 && y_e - y_s < 50)
		{
			return CLICK;		//点击
		}
		else if(y_e > y_s)	//下划
		{
			return DOWN;
		}
		else if(y_e < y_s)  //上划
		{
			return UP;
		}
	}
	else if(x_e > x_s)	//右划
	{
		return RIGHT;
	}
	else if(x_e < x_s)  //左划
	{
		return LEFT;
	}
	
	return 0;
}