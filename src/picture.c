#include "main.h"

int picture_bmp_show(char *pathname)
{
     //1.打开LCD文件
    int lcd_fd = open("/dev/fb0",O_RDWR);
    if(lcd_fd == -1)//说明失败
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    //2.打开图片文件
    int bmp_fd = open(pathname,O_RDONLY);
    if(bmp_fd == -1)//说明失败
    {
        printf("打开图片文件失败了：%s\n",pathname);
        close(lcd_fd);
        return -1;
    }

    //3.内存映射
    int *addr = (int *)mmap(NULL, 800*480*4, PROT_READ | PROT_WRITE, MAP_SHARED,lcd_fd,0);
    if(addr == MAP_FAILED)//说明失败
    {
        printf("内存映射失败了\n");
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    //4.读取54字节格式头
    char bmp_header[54];
    if(read(bmp_fd,bmp_header,54) != 54)
    {
        printf("读取图片格式头失败了\n");
        munmap(addr,800*480*4);
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    //5.再读取800*480*3字节RGB数据
    static unsigned char bmp_rgb[800*480*3];
    if(read(bmp_fd,bmp_rgb,800*480*3) != 800*480*3)
    {
        printf("读取图片数据失败了\n");
        munmap(addr,800*480*4);
        close(bmp_fd);
        close(lcd_fd);
        return -1;
    }

    //6.将RGB数据转换成ARGB数据
    static int bmp_argb[800*480];
    //第0个像素点       蓝分量        绿分量               红分量               透明度
    // bmp_argb[0] = bmp_rgb[0] | (bmp_rgb[1] << 8) | (bmp_rgb[2] << 16) | (0x00 << 24);
    // bmp_argb[1] = bmp_rgb[3] | (bmp_rgb[4] << 8) | (bmp_rgb[5] << 16) | (0x00 << 24);
    // bmp_argb[2] = bmp_rgb[6] | (bmp_rgb[7] << 8) | (bmp_rgb[8] << 16) | (0x00 << 24);
    for(int i = 0;i<800*480;i++)
    {
        bmp_argb[i] = bmp_rgb[i*3] | (bmp_rgb[i*3+1] << 8) | (bmp_rgb[i*3+2] << 16) | (0x00 << 24);
    }

    //7.将数据进行上下颠倒
    static int bmp_argb2[800*480];

    // bmp_argb2[0] = bmp_argb[479*800+0];
    // bmp_argb2[1] = bmp_argb[479*800+1];
    // bmp_argb2[2] = bmp_argb[479*800+2];
    // bmp_argb2[3] = bmp_argb[479*800+3];
    // ...
    // bmp_argb2[800] = bmp_argb[(479-1)*800+0];
    // bmp_argb2[801] = bmp_argb[(479-1)*800+1];
    // bmp_argb2[802] = bmp_argb[(479-1)*800+2];

    for(int y = 0; y < 480; y++)
    {
        for(int x = 0; x < 800; x++)
        {
            bmp_argb2[y*800+x] = bmp_argb[(479-y)*800+x];
        }
    }

    //8.将处理好的数据映射到LCD文件中
    for(int y = 0; y < 480; y++)
    {
        for(int x = 0; x < 800; x++)
        {
            addr[y*800+x] = bmp_argb2[y*800+x];
        }
    }

    //9.解除内存映射
    munmap(addr, 800*480*4);

    //10.关闭LCD文件
    close(lcd_fd);

    //11.关闭图片文件
    close(bmp_fd);

    return 0;
}

//手动浏览图片
int picture_bmp_browse(void)
{
    char buf[128];
    int num = 1;

    //进入浏览界面先显示第一张图片
    sprintf(buf, "/root/project/%d.bmp", num);
    if(picture_bmp_show(buf) != 0)
    {
        printf("相册图片显示失败了：%s\n", buf);
        return -1;
    }

    while(1)
    {
        int gesture = Get_Touch_Gesture();
        if(gesture < 0)
        {
            return -1;
        }

        if(gesture == GESTURE_LEFT)//左滑：下一张
        {
            printf("下一张\n");
            num++;
            if(num == 4)
            {
                num = 1;
            }
            sprintf(buf , "/root/project/%d.bmp" , num );//拼接路径名
            if(picture_bmp_show(buf) != 0)//显示图片
            {
                printf("相册图片显示失败了：%s\n", buf);
                return -1;
            }
        }
        else if(gesture == GESTURE_RIGHT)//右滑：上一张
        {
            printf("上一张\n");
            num--;
            if(num == 0)
            {
                num = 3;
            }
            sprintf(buf , "/root/project/%d.bmp" , num );//拼接路径名
            if(picture_bmp_show(buf) != 0)//显示图片
            {
                printf("相册图片显示失败了：%s\n", buf);
                return -1;
            }
        }
        else if(gesture == GESTURE_UP)//上滑：退出浏览
        {
            printf("返回主界面\n");
            break;
        }
    }

    return 0;
}
