#include "dir.h"


/*
	目录遍历文件名，保存到buf中
	参数：
		dirpath：要遍历的目录名
		filename：要筛选的后缀名
		buf：存储路径名的地址
		filenum：要存储的文件数
*/
int show_dir(char *dirpath, char *filename, char (*buf)[256], int filenum)
{
	//1.访问目录
	DIR *dp = opendir(dirpath);
	if(dp == NULL)
	{
		perror("打开目录失败");
		return -1;
	}
	
	//定义目录结构体指针
	struct dirent *ep;
	int i = 0;
	//2.循环读取目录
	while(1)
	{
		ep = readdir(dp);
		if(ep == NULL)
		{
			printf("读取完毕\n");
			break;
		}
		else if(ep->d_name[0] == '.')
		{
			continue;
		}
		else
		{
			//判断文件名后缀是否为filename
			if(strcmp(filename, ep->d_name+strlen(ep->d_name)-strlen(filename)) == 0)
			{
				//补充路径与文件名直接的分隔符
				if(dirpath[strlen(dirpath)-1] != '/')
				{
					sprintf(buf[i++], "%s/%s", dirpath, ep->d_name);
				}
				else
				{
					sprintf(buf[i++], "%s%s", dirpath, ep->d_name);
				}
				//最大文件名存储数
				if(i >= filenum)
				{
					break;
				}
			}
		}
	}
	
	//3.关闭目录
	closedir(dp);
	return 0;
}
