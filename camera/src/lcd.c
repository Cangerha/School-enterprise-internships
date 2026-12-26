#include <errno.h>
#include "lcd.h"

//全局变量
int lcd_fd = 0;
int *lcd_buf = NULL;

//lcd设备初始化
int lcd_open(void)
{
	//1.打开lcd屏幕文件
	lcd_fd = open("/dev/fb0", O_RDWR);
	//判断是否打开成功
	if(lcd_fd < 0)
	{
		//打印错误信息
		perror("打开lcd屏幕失败");
		return -1;
	}
	
	//2.将LCD屏幕映射到内存中
	lcd_buf = mmap(NULL, 800*480*4, PROT_READ|PROT_WRITE, MAP_SHARED, lcd_fd, 0);
	if(lcd_buf == MAP_FAILED)
	{
		perror("mmap framebuffer");
		close(lcd_fd);
		lcd_buf = NULL;
		return -1;
	}
	//此时lcd_buf则相当于整个LCD屏幕文件，直接利用指针访问即可lcd_buf[i]
	
	return 0;
}

//lcd设备关闭
int lcd_close(void)
{
	if(lcd_buf == NULL)
	{
		printf("lcd屏幕未开启\n");
		return -1;
	}
	//6.解除映射
	munmap(lcd_buf, 800*480*4);
	
	//7.关闭文件
	close(lcd_fd);
	lcd_buf = NULL;
	return 0;
}

/*
	lcd显示bmp图片
	参数:
		x_s：显示图片的x起始坐标
		y_s：显示图片的y起始坐标
		pathname：显示图片的名字
*/
int lcd_draw_bmp(int x_s, int y_s, char *pathname)
{
	if(lcd_buf == NULL)
	{
		printf("lcd屏幕未开启\n");
		return -1;
	}
	//3.打开图片文件
	int pic_fd = open(pathname, O_RDWR);
	if(pic_fd < 0)
	{
		//打印错误信息
		perror("打开图片失败");
		return -1;
	}
	//4.读取图片文件的数据
	unsigned char head_buf[54] = {0};
	
	
	//先读取54个文件头结点数据
	read(pic_fd, head_buf, sizeof(head_buf));
	//保存图片宽高值
	int bmp_width = head_buf[18] | head_buf[19] << 8;
	int bmp_height = head_buf[22] | head_buf[23] << 8;
	
	//申请空间作为图片缓冲区
	unsigned char *pic_buf = malloc(bmp_width*bmp_height*3);
	//再读取图片颜色值数据
	read(pic_fd, pic_buf, bmp_width*bmp_height*3);
	
	//5.把图片数据写入到LCD屏幕中
	int x, y, n = 0;
	for(y=0; y<bmp_height; y++)
	{
		for(x=0; x<bmp_width; x++)
		{
			//防止越界
			if((x+x_s) >= 0 && (x+x_s) < 800 && (bmp_height+y_s-1-y) >= 0 && (bmp_height+y_s-1-y) < 480)
			{
				//(bmp_height-1-y)*800+x表示LCD屏幕像素点位置        //n表示BMP图片像素点位置
				lcd_buf[(bmp_height+y_s-1-y)*800+x+x_s] = pic_buf[3*n] | pic_buf[3*n+1] << 8 | pic_buf[3*n+2] << 16 | 0x00 << 24;
			}
			//处理下一个bmp的像素点
			n++;
		}
	}
	
	//释放空间
	free(pic_buf);
	
	//关闭文件
	close(pic_fd);
	return 0;
}

/*
	lcd显示jpg图片，并按照输入的长度与高度进行显示
	参数:
		x_s：显示图片的x起始坐标
		y_s：显示图片的y起始坐标
		s_w：图片显示的长度
		s_h：图片显示的高度
		pathname：显示图片的名字
*/
int lcd_draw_jpg(int x_s, int y_s, int s_w, int s_h, char *pathname)
{
	if(lcd_buf == NULL)
	{
		printf("lcd屏幕未开启\n");
		return -1;
	}
	
	//1.打开jpg图片
	int jpg_fd = open(pathname, O_RDWR);
	if(jpg_fd < 0)
	{
		perror("打开jpg图片失败");
		return -1;
	}
	
	//2.读取jpg图片数据
	
	//读取jpg图片大小
	int jpg_size = file_size_get(pathname);
	
	//为jpg文件申请内存空间	
	unsigned char *pjpg = malloc(jpg_size);
	
	//把图片的的值读取出来存放在以pjpg为首的内存地址
	read(jpg_fd, pjpg, jpg_size);  
	
	//3.处理jpg图片数据
	
	/*定义解码对象，错误处理对象*/
	struct 	jpeg_decompress_struct 	cinfo;
	struct 	jpeg_error_mgr 			jerr;
	
	/*注册出错处理*/
	cinfo.err = jpeg_std_error(&jerr);

	/*创建解码*/
	jpeg_create_decompress(&cinfo);

	/*直接解码内存数据*/		
	jpeg_mem_src(&cinfo,pjpg,jpg_size);
	
	/*读文件头*/
	jpeg_read_header(&cinfo, TRUE);

	/*开始解码*/
	jpeg_start_decompress(&cinfo);
	
	//4.写入jpg图片数据到lcd屏幕中
	
	//定义存储全部rgb值的缓冲区
	unsigned char *pcolor_buf = malloc(cinfo.output_height*cinfo.output_width*3);
	unsigned char *pbuf = pcolor_buf;
	
	int j;
	/* 读取jpg全部行的rgb值 */
	for(j=0; cinfo.output_scanline<cinfo.output_height; j++)
	{
		jpeg_read_scanlines(&cinfo,(JSAMPARRAY)&pbuf, 1);
		pbuf+=cinfo.output_width*3;
	}
	
	int x,y;
	int xx, yy;
	
	//长度高度不能为0
	if(s_w <= 0)
	{
		s_w = 1;
	}
	if(s_h <= 0)
	{
		s_h = 1;
	}
	
	//按行进行像素点的写入
	for(x=0; x<s_w; x++)
	{		
		//将一行的每一个像素点的颜色值数据写入到lcd中，i表示一行中像素点的位置，x表示lcd屏幕像素点的位置
		for(y=0; y<s_h; y++)
		{
			/* 显示像素点 */
			if(x_s+x < 800 && y_s+y < 480)
			{
				//将jpg图片中的像素点按比例写入到LCD屏幕
				xx = (x*cinfo.output_width/s_w);
				yy = (y*cinfo.output_height/s_h);
				
				//处理完后的jpg像素点组成格式：RGB
				lcd_buf[x_s+x+(y_s+y)*800] = pcolor_buf[(xx+yy*cinfo.output_width)*3] << 16 | pcolor_buf[(xx+yy*cinfo.output_width)*3+1] << 8 | pcolor_buf[(xx+yy*cinfo.output_width)*3+2];
			}
		}
	}
	
	//5.结束jpg图片处理
	
	/*解码完成*/
	jpeg_finish_decompress(&cinfo);
	jpeg_destroy_decompress(&cinfo);
	
	//关闭jpg文件
	close(jpg_fd);	
		
	//释放jpg文件内存空间
	free(pjpg);
	free(pcolor_buf);	
	
	return 0;
}

/*
	lcd显示摄像头
	参数:
		x_s：显示图片的x起始坐标
		y_s：显示图片的y起始坐标
		s_w：图片显示的长度
		s_h：图片显示的高度
		pjpg_buf：摄像头jpg数据缓冲区地址
		jpg_size：摄像头jpg数据缓冲区大小
*/
int lcd_draw_camera(int x_s, int y_s, int s_w, int s_h, char *pjpg_buf, int jpg_size)
{
	if(lcd_buf == NULL)
	{
		printf("lcd屏幕未开启\n");
		return -1;
	}
	
	//为jpg文件申请内存空间	
	unsigned char *pjpg = (unsigned char *)pjpg_buf;
	
	//3.处理jpg图片数据
	
	/*定义解码对象，错误处理对象*/
	struct 	jpeg_decompress_struct 	cinfo;
	struct 	jpeg_error_mgr 			jerr;
	
	/*注册出错处理*/
	cinfo.err = jpeg_std_error(&jerr);

	/*创建解码*/
	jpeg_create_decompress(&cinfo);

	/*直接解码内存数据*/		
	jpeg_mem_src(&cinfo, pjpg, jpg_size);
	
	/*读文件头*/
	jpeg_read_header(&cinfo, TRUE);

	/*开始解码*/
	cinfo.out_color_space = JCS_RGB;
	jpeg_start_decompress(&cinfo);
	
	//4.写入jpg图片数据到lcd屏幕中
	
	//定义存储全部rgb值的缓冲区
	unsigned char *pcolor_buf = malloc(cinfo.output_height*cinfo.output_width*3);
	unsigned char *pbuf = pcolor_buf;
	
	int j;
	/* 读取jpg全部行的rgb值 */
	for(j=0; cinfo.output_scanline<cinfo.output_height; j++)
	{
		jpeg_read_scanlines(&cinfo,(JSAMPARRAY)&pbuf, 1);
		pbuf+=cinfo.output_width*3;
	}
	
	int x,y;
	int xx, yy;
	
	//长度高度不能为0
	if(s_w <= 0)
	{
		s_w = 1;
	}
	if(s_h <= 0)
	{
		s_h = 1;
	}
	
	//按行进行像素点的写入
	for(x=0; x<s_w; x++)
	{		
		//将一行的每一个像素点的颜色值数据写入到lcd中，i表示一行中像素点的位置，x表示lcd屏幕像素点的位置
		for(y=0; y<s_h; y++)
		{
			/* 显示像素点 */
			if(x_s+x < 800 && y_s+y < 480)
			{
				//将jpg图片中的像素点按比例写入到LCD屏幕
				xx = (x*cinfo.output_width/s_w);
				yy = (y*cinfo.output_height/s_h);
				
				//处理完后的jpg像素点组成格式：RGB
				lcd_buf[x_s+x+(y_s+y)*800] = pcolor_buf[(xx+yy*cinfo.output_width)*3] << 16 | pcolor_buf[(xx+yy*cinfo.output_width)*3+1] << 8 | pcolor_buf[(xx+yy*cinfo.output_width)*3+2];
			}
		}
	}
	
	//5.结束jpg图片处理
	
	/*解码完成*/
	jpeg_finish_decompress(&cinfo);
	jpeg_destroy_decompress(&cinfo);	
		
	//释放jpg文件内存空间
	free(pcolor_buf);	
	
	return 0;
}



//清屏函数
int lcd_clear(void)
{
	if(lcd_buf == NULL)
	{
		printf("lcd屏幕未开启\n");
		return -1;
	}
	bzero(lcd_buf, 800*480*4);
	return 0;
}

//获取文件大小
int file_size_get(char *pathname)
{
	//定义文件信息结构体
	struct stat buf;
	int ret = stat(pathname, &buf);
	if(ret < 0)
	{
		perror("读取文件信息失败");
		return -1;
	}
	else
	{
		return buf.st_size;
	}
}


