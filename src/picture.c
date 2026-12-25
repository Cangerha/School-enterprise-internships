#include "main.h"
#include <string.h>
#include <time.h>

#define LCD_WIDTH  800
#define LCD_HEIGHT 480

//扫光效果参数
#define SHINE_BAND_HALF_WIDTH 70    //光带半宽（像素）
#define SHINE_BASE_BRIGHTNESS 110   //文字基础亮度（0~255）
#define SHINE_SLANT 4               //光带倾斜程度（每SHINE_SLANT行水平偏移1像素）
#define SHINE_FRAME_COUNT 60        //一次扫光的帧数
#define SHINE_DURATION_MS 1000      //一次扫光的时长
#define SHINE_HOLD_MS 200           //扫光结束后正常显示的时长

//屏幕方向（已经过上下翻转）的ARGB像素缓存
static int bmp_argb2[LCD_WIDTH*LCD_HEIGHT];

//读取BMP文件并转换成屏幕方向的ARGB像素
static int picture_bmp_load(char *pathname)
{
    //1.打开图片文件
    int bmp_fd = open(pathname,O_RDONLY);
    if(bmp_fd == -1)//说明失败
    {
        printf("打开图片文件失败了：%s\n",pathname);
        return -1;
    }

    //2.读取54字节格式头
    char bmp_header[54];
    if(read(bmp_fd,bmp_header,54) != 54)
    {
        printf("读取图片格式头失败了\n");
        close(bmp_fd);
        return -1;
    }

    //3.再读取800*480*3字节RGB数据
    static unsigned char bmp_rgb[LCD_WIDTH*LCD_HEIGHT*3];
    if(read(bmp_fd,bmp_rgb,LCD_WIDTH*LCD_HEIGHT*3) != LCD_WIDTH*LCD_HEIGHT*3)
    {
        printf("读取图片数据失败了\n");
        close(bmp_fd);
        return -1;
    }

    //4.关闭图片文件
    close(bmp_fd);

    //5.将RGB数据转换成ARGB数据，并上下颠倒
    //第0个像素点       蓝分量        绿分量               红分量               透明度
    // bmp_argb2[0] = bmp_rgb[0] | (bmp_rgb[1] << 8) | (bmp_rgb[2] << 16) | (0x00 << 24);
    // bmp_argb2[1] = bmp_rgb[3] | (bmp_rgb[4] << 8) | (bmp_rgb[5] << 16) | (0x00 << 24);
    // bmp_argb2[2] = bmp_rgb[6] | (bmp_rgb[7] << 8) | (bmp_rgb[8] << 16) | (0x00 << 24);
    for(int y = 0; y < LCD_HEIGHT; y++)
    {
        for(int x = 0; x < LCD_WIDTH; x++)
        {
            int src = ((LCD_HEIGHT-1-y)*LCD_WIDTH+x)*3;
            bmp_argb2[y*LCD_WIDTH+x] = bmp_rgb[src] | (bmp_rgb[src+1] << 8) | (bmp_rgb[src+2] << 16) | (0x00 << 24);
        }
    }

    return 0;
}

int picture_bmp_show(char *pathname)
{
    //1.读取图片数据
    if(picture_bmp_load(pathname) != 0)
    {
        return -1;
    }

    //2.打开LCD文件
    int lcd_fd = open("/dev/fb0",O_RDWR);
    if(lcd_fd == -1)//说明失败
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    //3.内存映射
    int *addr = (int *)mmap(NULL, LCD_WIDTH*LCD_HEIGHT*4, PROT_READ | PROT_WRITE, MAP_SHARED,lcd_fd,0);
    if(addr == MAP_FAILED)//说明失败
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    //4.将处理好的数据映射到LCD文件中
    memcpy(addr, bmp_argb2, LCD_WIDTH*LCD_HEIGHT*sizeof(int));

    //5.解除内存映射
    munmap(addr, LCD_WIDTH*LCD_HEIGHT*4);

    //6.关闭LCD文件
    close(lcd_fd);

    return 0;
}

//获取当前单调时钟的毫秒数
static long long picture_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec*1000 + ts.tv_nsec/1000000;
}

//根据光带位置渲染一帧扫光画面
static void picture_shine_render(int *addr,int sweep_x)
{
    for(int y = 0; y < LCD_HEIGHT; y++)
    {
        //光带略微倾斜，y方向每SHINE_SLANT行水平偏移1像素
        int center = sweep_x + (y - LCD_HEIGHT/2)/SHINE_SLANT;

        for(int x = 0; x < LCD_WIDTH; x++)
        {
            int color = bmp_argb2[y*LCD_WIDTH+x];
            if(color == 0)//背景像素不受扫光影响
            {
                addr[y*LCD_WIDTH+x] = 0;
                continue;
            }

            int gain = SHINE_BASE_BRIGHTNESS;
            int dist = x - center;
            if(dist < 0)
            {
                dist = -dist;
            }

            if(dist < SHINE_BAND_HALF_WIDTH)
            {
                //使用平滑曲线让光带边缘自然过渡
                int t = (SHINE_BAND_HALF_WIDTH-dist)*255/SHINE_BAND_HALF_WIDTH;
                int strength = t*t*(3*255-2*t)/(255*255);
                gain = SHINE_BASE_BRIGHTNESS + (255-SHINE_BASE_BRIGHTNESS)*strength/255;
            }

            int r = ((color >> 16) & 0xFF)*gain/255;
            int g = ((color >> 8) & 0xFF)*gain/255;
            int b = (color & 0xFF)*gain/255;
            addr[y*LCD_WIDTH+x] = (r << 16) | (g << 8) | b;
        }
    }
}

//开机动画文字扫光效果，rounds表示扫光重复的次数
int picture_bmp_shine(char *pathname,int rounds)
{
    //1.读取图片数据
    if(picture_bmp_load(pathname) != 0)
    {
        return -1;
    }

    //2.打开LCD文件
    int lcd_fd = open("/dev/fb0",O_RDWR);
    if(lcd_fd == -1)//说明失败
    {
        printf("打开LCD文件失败了\n");
        return -1;
    }

    //3.内存映射
    int *addr = (int *)mmap(NULL, LCD_WIDTH*LCD_HEIGHT*4, PROT_READ | PROT_WRITE, MAP_SHARED,lcd_fd,0);
    if(addr == MAP_FAILED)//说明失败
    {
        printf("内存映射失败了\n");
        close(lcd_fd);
        return -1;
    }

    if(rounds < 1)
    {
        rounds = 1;
    }

    //光带完全离开屏幕时对应的光带位置
    int slant_max = (LCD_HEIGHT/2)/SHINE_SLANT;
    int sweep_start = -SHINE_BAND_HALF_WIDTH - slant_max;
    int sweep_end = LCD_WIDTH + SHINE_BAND_HALF_WIDTH + slant_max;

    for(int round = 0; round < rounds; round++)
    {
        long long start_ms = picture_now_ms();

        for(int frame = 0; frame < SHINE_FRAME_COUNT; frame++)
        {
            //4.计算当前帧光带位置并渲染到LCD
            int sweep_x = sweep_start + (sweep_end-sweep_start)*frame/(SHINE_FRAME_COUNT-1);
            picture_shine_render(addr, sweep_x);

            //5.控制帧间隔，使一次扫光接近SHINE_DURATION_MS
            long long deadline_ms = start_ms + (long long)SHINE_DURATION_MS*(frame+1)/SHINE_FRAME_COUNT;
            long long now_ms = picture_now_ms();
            if(deadline_ms > now_ms)
            {
                usleep((useconds_t)((deadline_ms-now_ms)*1000));
            }
        }
    }

    //6.扫光结束后恢复正常亮度显示
    memcpy(addr, bmp_argb2, LCD_WIDTH*LCD_HEIGHT*sizeof(int));
    usleep(SHINE_HOLD_MS*1000);

    //7.解除内存映射并关闭LCD文件
    munmap(addr, LCD_WIDTH*LCD_HEIGHT*4);
    close(lcd_fd);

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
