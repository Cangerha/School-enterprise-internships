#include "main.h"

int main()
{
    //0.开机动画

    //0.登录界面

    //0.手势滑动条

    //1.主界面 -> 显示图片
    

    //2.触摸屏
    int x = 0,y = 0;

    while(1)
    {
        picture_bmp_show("/project/main.bmp");
        Get_Touch_Data(&x,&y);//等待你触摸屏幕
        if(x > 0 && x < 400 && y > 0 && y < 480)
        {
            printf("幻灯片播放\n");
            picture_bmp_show("/project/1.bmp");//显示图片
            sleep(1);
            picture_bmp_show("/project/2.bmp");//显示图片
            sleep(1);
            picture_bmp_show("/project/3.bmp");//显示图片
        }
        else if(x > 400 && x < 800 && y > 0 && y < 480)
        {
            printf("浏览图片界面\n");
            picture_bmp_browse();
        }
    }

    return 0;
}