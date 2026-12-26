#include "main.h"
#include "process_manager.h"
#include <string.h>
#include <dirent.h>
#include <time.h>
#include "draw.h"
#include "ui_touch.h"
#include "ui_hit.h"
#include "ui_style.h"
#include "strutil.h"
#include "gallery.h"

// 界面资源（BMP 贴图，由 UiStyle 绘制）
#define UI_GALLERY_BACK    "/root/project/ui/gallery/ui_gallery_back.bmp"
#define UI_GALLERY_BAR     "/root/project/ui/gallery/ui_gallery_bar.bmp"
#define UI_GALLERY_GRID_BG "/root/project/ui/gallery/ui_gallery_grid_bg.bmp"
#define UI_GALLERY_LIGHT_BG "/root/project/ui/common/ui_light_bg.bmp"
#define UI_GALLERY_ZOOM_TAG "/root/project/ui/gallery/ui_gallery_zoom_tag.bmp"
#define UI_LIST_PREV_OFF   "/root/project/ui/common/ui_list_prev_off.bmp"
#define UI_LIST_NEXT_OFF   "/root/project/ui/common/ui_list_next_off.bmp"

#ifndef GALLERY_DIR
#define GALLERY_DIR   "/root/project/photos"
#endif
#define GALLERY_MAX   99
#define VIEW_AREA_X   0
#define VIEW_AREA_Y   0
#define VIEW_AREA_W   800
#define VIEW_AREA_H   448
#define GRID_PAGE_SIZE 9
#define DOUBLE_TAP_MS  380
// 浅色 Fluent 主题配色
#define COLOR_BG      0xF4F7FC
#define COLOR_TEXT    0x1F1F1F
#define COLOR_DIM     0x605E5C
#define COLOR_LINE    0xDCE5F0
#define COLOR_ERR     0xC42B1C

typedef struct
{
    int w;
    int h;
    unsigned int *pix;   //0x00RRGGBB
} GalleryImage;

static char gallery_files[GALLERY_MAX][128];
static int gallery_total = 0;

static unsigned int gallery_u16(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int gallery_u32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static int gallery_is_bmp_name(const char *name)
{
    int len = strlen(name);
    if(len < 5)
    {
        return 0;
    }
    const char *ext = name + len - 4;
    return (ext[0] == '.' &&
            (ext[1] == 'b' || ext[1] == 'B') &&
            (ext[2] == 'm' || ext[2] == 'M') &&
            (ext[3] == 'p' || ext[3] == 'P'));
}

int gallery_scan(void)
{
    gallery_total = 0;
    DIR *dir = opendir(GALLERY_DIR);
    if(dir == NULL)
    {
        return 0;
    }

    struct dirent *ent;
    while((ent = readdir(dir)) != NULL && gallery_total < GALLERY_MAX)
    {
        if(ent->d_name[0] == '.')
        {
            continue;
        }
        if(gallery_is_bmp_name(ent->d_name) == 0)
        {
            continue;
        }
        if(ent->d_type == DT_DIR)
        {
            continue;
        }
        strncpy(gallery_files[gallery_total], ent->d_name, sizeof(gallery_files[0]) - 1);
        gallery_files[gallery_total][sizeof(gallery_files[0]) - 1] = '\0';
        gallery_total++;
    }
    closedir(dir);

    //按文件名自然排序（1.bmp、2.bmp ... 10.bmp）
    for(int i = 0; i < gallery_total - 1; i++)
    {
        for(int j = i + 1; j < gallery_total; j++)
        {
            if(Str_NaturalCompare(gallery_files[i], gallery_files[j]) > 0)
            {
                char temp[128];
                strcpy(temp, gallery_files[i]);
                strcpy(gallery_files[i], gallery_files[j]);
                strcpy(gallery_files[j], temp);
            }
        }
    }
    return gallery_total;
}

int gallery_count(void)
{
    return gallery_total;
}

static void gallery_free(GalleryImage *img)
{
    if(img->pix != NULL)
    {
        free(img->pix);
        img->pix = NULL;
    }
    img->w = 0;
    img->h = 0;
}

//读取 BMP 文件（24/32 位、无压缩、任意宽高、支持上下/顶向下），转换成 0xRRGGBB 像素
static int gallery_load(const char *name,GalleryImage *img)
{
    char path[256];
    unsigned char head[54];
    int fd;
    unsigned char *row = NULL;
    int w, h, top_down = 0;
    unsigned int off, dib, comp;
    unsigned int bpp;
    long long pixels;
    size_t row_bytes;

    img->w = 0;
    img->h = 0;
    img->pix = NULL;

    sprintf(path, "%s/%s", GALLERY_DIR, name);
    fd = open(path, O_RDONLY);
    if(fd == -1)
    {
        return -1;
    }
    if(read(fd, head, 54) != 54)
    {
        close(fd);
        return -1;
    }
    if(head[0] != 'B' || head[1] != 'M')
    {
        close(fd);
        return -1;
    }

    off = gallery_u32(head + 10);
    dib = gallery_u32(head + 14);
    w = (int)gallery_u32(head + 18);
    h = (int)gallery_u32(head + 22);
    bpp = gallery_u16(head + 28);
    comp = gallery_u32(head + 30);

    if(h < 0)
    {
        top_down = 1;
        h = -h;
    }
    if(dib < 40 || w <= 0 || h <= 0 || w > 8192 || h > 8192)
    {
        close(fd);
        return -1;
    }
    if((bpp != 24 && bpp != 32) || comp != 0 || off < 54)
    {
        close(fd);
        return -1;
    }
    pixels = (long long)w * h;
    if(pixels > 16000000LL)
    {
        close(fd);
        return -1;
    }

    img->pix = (unsigned int *)malloc((size_t)w * (size_t)h * sizeof(unsigned int));
    if(img->pix == NULL)
    {
        close(fd);
        return -1;
    }
    row_bytes = (((size_t)w * bpp + 31) / 32) * 4;
    row = (unsigned char *)malloc(row_bytes);
    if(row == NULL)
    {
        gallery_free(img);
        close(fd);
        return -1;
    }
    if(lseek(fd, (off_t)off, SEEK_SET) != (off_t)off)
    {
        free(row);
        gallery_free(img);
        close(fd);
        return -1;
    }

    for(int y = 0; y < h; y++)
    {
        if(read(fd, row, row_bytes) != (ssize_t)row_bytes)
        {
            free(row);
            gallery_free(img);
            close(fd);
            return -1;
        }
        int dy = top_down ? y : (h - 1 - y);
        unsigned int *dst = img->pix + (size_t)dy * w;
        for(int x = 0; x < w; x++)
        {
            int i = (bpp == 24) ? x * 3 : x * 4;
            unsigned int b = row[i];
            unsigned int g = row[i + 1];
            unsigned int r = row[i + 2];
            dst[x] = (r << 16) | (g << 8) | b;
        }
    }

    free(row);
    close(fd);
    img->w = w;
    img->h = h;
    return 0;
}

//把图片按比例画到后备缓冲的指定区域内：zoom=1 适配区域，zoom=2 可配合 pan 平移
static void gallery_draw_image(const GalleryImage *img,int area_x,int area_y,int area_w,int area_h,
                               double zoom,int pan_x,int pan_y)
{
    if(img == NULL || img->pix == NULL || img->w <= 0 || img->h <= 0)
    {
        return;
    }

    double fit_w = (double)area_w / img->w;
    double fit_h = (double)area_h / img->h;
    double fit = fit_w < fit_h ? fit_w : fit_h;
    double scale = fit * zoom;
    int disp_w = (int)(img->w * scale + 0.5);
    int disp_h = (int)(img->h * scale + 0.5);
    int left = area_x + (area_w - disp_w) / 2 + pan_x;
    int top = area_y + (area_h - disp_h) / 2 + pan_y;

    int x0 = left > area_x ? left : area_x;
    int y0 = top > area_y ? top : area_y;
    int x1 = left + disp_w;
    int y1 = top + disp_h;
    if(x1 > area_x + area_w)
    {
        x1 = area_x + area_w;
    }
    if(y1 > area_y + area_h)
    {
        y1 = area_y + area_h;
    }
    if(x0 >= x1 || y0 >= y1)
    {
        return;
    }

    int inv = (int)(65536.0 / scale);
    if(inv < 1)
    {
        inv = 1;
    }
    int *fb = Draw_Buffer();
    for(int y = y0; y < y1; y++)
    {
        int src_y = ((y - top) * inv) >> 16;
        if(src_y < 0)
        {
            src_y = 0;
        }
        else if(src_y >= img->h)
        {
            src_y = img->h - 1;
        }
        const unsigned int *src_row = img->pix + (size_t)src_y * img->w;
        int *dst = fb + y * DRAW_W;
        for(int x = x0; x < x1; x++)
        {
            int src_x = ((x - left) * inv) >> 16;
            if(src_x < 0)
            {
                src_x = 0;
            }
            else if(src_x >= img->w)
            {
                src_x = img->w - 1;
            }
            dst[x] = (int)src_row[src_x];
        }
    }
}

static long long gallery_now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

//限制拖动范围，避免放大后的图片被拖出屏幕
static void gallery_clamp_pan(const GalleryImage *img,int area_w,int area_h,double zoom,int *pan_x,int *pan_y)
{
    if(img == NULL || img->pix == NULL)
    {
        return;
    }
    double fit_w = (double)area_w / img->w;
    double fit_h = (double)area_h / img->h;
    double fit = fit_w < fit_h ? fit_w : fit_h;
    int disp_w = (int)(img->w * fit * zoom + 0.5);
    int disp_h = (int)(img->h * fit * zoom + 0.5);
    int max_x = disp_w > area_w ? (disp_w - area_w) / 2 : 0;
    int max_y = disp_h > area_h ? (disp_h - area_h) / 2 : 0;
    if(*pan_x < -max_x)
    {
        *pan_x = -max_x;
    }
    if(*pan_x > max_x)
    {
        *pan_x = max_x;
    }
    if(*pan_y < -max_y)
    {
        *pan_y = -max_y;
    }
    if(*pan_y > max_y)
    {
        *pan_y = max_y;
    }
}

//双击放大时，让点击处的图像内容尽量留在点击位置
static void gallery_zoom_at_point(const GalleryImage *img,int tx,int ty,int *pan_x,int *pan_y)
{
    if(img == NULL || img->pix == NULL)
    {
        return;
    }
    double fit_w = (double)VIEW_AREA_W / img->w;
    double fit_h = (double)VIEW_AREA_H / img->h;
    double fit = fit_w < fit_h ? fit_w : fit_h;
    int base_w = (int)(img->w * fit + 0.5);
    int base_h = (int)(img->h * fit + 0.5);
    int base_left = (VIEW_AREA_W - base_w) / 2;
    int base_top = (VIEW_AREA_H - base_h) / 2;

    double ix = (tx - base_left) / fit;
    double iy = (ty - base_top) / fit;
    if(ix < 0)
    {
        ix = 0;
    }
    if(ix > img->w - 1)
    {
        ix = img->w - 1;
    }
    if(iy < 0)
    {
        iy = 0;
    }
    if(iy > img->h - 1)
    {
        iy = img->h - 1;
    }

    double scale2 = fit * 2.0;
    int disp_w = (int)(img->w * scale2 + 0.5);
    int disp_h = (int)(img->h * scale2 + 0.5);
    int left = tx - (int)(ix * scale2);
    int top = ty - (int)(iy * scale2);
    int px = left - (VIEW_AREA_W - disp_w) / 2;
    int py = top - (VIEW_AREA_H - disp_h) / 2;
    gallery_clamp_pan(img,VIEW_AREA_W,VIEW_AREA_H,2.0,&px,&py);
    *pan_x = px;
    *pan_y = py;
}

static void gallery_draw_back_button(void)
{
    // 胶囊形“返回”按钮贴图（含箭头，位于触摸热区 680~799, 6~49 内）
    UiStyle_DrawImage(UI_GALLERY_BACK,684,6);
}

static void gallery_draw_info(int idx,int total,const char *name,int zoomed)
{
    char prefix[32];
    char short_name[256];
    int x, name_max;

    // 底部信息条贴图（右侧已内置“双击放大 2 倍”提示）
    UiStyle_DrawImage(UI_GALLERY_BAR,0,448);

    // 张数序号用字形图集绘制，文件名由点阵字库绘制
    snprintf(prefix,sizeof(prefix),"%d/%d",idx + 1,total);
    UiStyle_DrawNumber(prefix,14,458,UI_COLOR_ACCENT);
    x = 14 + UiStyle_NumberWidth(prefix) + 8;
    name_max = (zoomed ? 540 : 680) - x;
    if(name_max < 16)
    {
        name_max = 16;
    }
    Draw_Truncate(short_name,sizeof(short_name),name,name_max,1);
    Draw_Text(x,456,short_name,1,UI_COLOR_INK);
    if(zoomed)
    {
        // “放大 2 倍”状态贴图
        UiStyle_DrawImage(UI_GALLERY_ZOOM_TAG,544,450);
    }
}

//显示一条提示界面并等待点击右上角返回
static void gallery_message_screen(int touch_fd,const char *title,const char *detail)
{
    UiTouchEvent ev;

    if(UiStyle_DrawImage(UI_GALLERY_LIGHT_BG,0,0) != 0)
    {
        Draw_Clear(COLOR_BG);
    }
    Draw_TextCenter(400,176,title,2,COLOR_TEXT);
    if(detail != NULL)
    {
        char detail_short[512];
        Draw_Truncate(detail_short,sizeof(detail_short),detail,700,1);
        Draw_TextCenter(400,236,detail_short,1,COLOR_DIM);
    }
    gallery_draw_back_button();
    Draw_BlitFull();
    UiTouch_Reset();
    UiTouch_Flush(touch_fd);

    while(1)
    {
        while(UiTouch_Read(touch_fd,&ev) == 1)
        {
            if(ev.type == UI_TOUCH_UP && Ui_Gallery_View_Back(ev.x,ev.y))
            {
                return;
            }
        }
        usleep(15000);
    }
}

//切换到相邻图片（step：-1 上一张，+1 下一张），失败时提示并返回 -1
static int gallery_view_step(GalleryImage *img,int *idx,int step,int touch_fd)
{
    int next = (*idx + step + gallery_total) % gallery_total;
    gallery_free(img);
    if(gallery_load(gallery_files[next],img) != 0)
    {
        char detail[256];
        snprintf(detail,sizeof(detail),"无法打开: %s",gallery_files[next]);
        gallery_message_screen(touch_fd,"图片打不开",detail);
        return -1;
    }
    *idx = next;
    return 0;
}

//从后台恢复时重新扫描相册：如果有新拍的照片，自动跳到第一张新增照片
static int gallery_view_resume_sync(GalleryImage *img,int *idx,int *zoomed,int *pan_x,int *pan_y)
{
    int old_total = gallery_total;
    gallery_scan();
    if(gallery_total <= 0)
    {
        return -1;
    }
    int target = *idx;
    if(gallery_total > old_total && old_total > 0)
    {
        target = old_total;//新增照片的第一张（相机刚拍的）
    }
    if(target >= gallery_total)
    {
        target = gallery_total - 1;
    }
    if(target < 0)
    {
        target = 0;
    }
    if(target != *idx)
    {
        GalleryImage next_img;
        if(gallery_load(gallery_files[target],&next_img) == 0)
        {
            gallery_free(img);
            *img = next_img;
            *idx = target;
            *zoomed = 0;
            *pan_x = 0;
            *pan_y = 0;
        }
    }
    return 0;
}

//重画查看页（图片 + 返回按钮 + 底部信息条）
static void gallery_view_paint(const GalleryImage *img,int idx,int total,int zoomed,int pan_x,int pan_y)
{
    Draw_Clear(COLOR_BG);
    gallery_draw_image(img,VIEW_AREA_X,VIEW_AREA_Y,VIEW_AREA_W,VIEW_AREA_H,
                       zoomed ? 2.0 : 1.0,pan_x,pan_y);
    gallery_draw_back_button();
    gallery_draw_info(idx,total,gallery_files[idx],zoomed);
    Draw_BlitFull();
}

int gallery_view_run(int start_index)
{
    GalleryImage img;
    int touch_fd;
    int idx;
    int zoomed = 0;
    int pan_x = 0;
    int pan_y = 0;
    int running = 1;
    int dirty = 1;
    int down = 0;
    int down_back = 0;
    int down_x = 0;
    int down_y = 0;
    int drag_last_x = 0;
    int drag_last_y = 0;
    int dragging = 0;
    int moved = 0;
    long long down_ms = 0;
    long long last_tap_ms = -10000;
    int last_tap_x = 0;
    int last_tap_y = 0;
    int pick_pending = 0;//单击切换等待双击窗口，窗口内无第二击才执行
    int pick_step = 0;
    long long pick_ms = 0;
    UiTouchEvent ev;

    gallery_scan();
    touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        return -1;
    }

    if(gallery_total <= 0)
    {
        gallery_message_screen(touch_fd,"没有图片","请把 BMP 图片放到 /root/project/photos");
        close(touch_fd);
        return 0;
    }

    idx = start_index;
    if(idx < 0)
    {
        idx = 0;
    }
    if(idx >= gallery_total)
    {
        idx %= gallery_total;
    }

    if(gallery_load(gallery_files[idx],&img) != 0)
    {
        char detail[256];
        snprintf(detail,sizeof(detail),"无法打开: %s",gallery_files[idx]);
        gallery_message_screen(touch_fd,"图片打不开",detail);
        close(touch_fd);
        return 0;
    }

    UiTouch_Reset();
    UiTouch_Flush(touch_fd);

    while(running)
    {
        if(dirty)
        {
            gallery_view_paint(&img,idx,gallery_total,zoomed,pan_x,pan_y);
            dirty = 0;
        }

        //单击切换的等待窗口已过且没有第二击：执行切换
        if(pick_pending && gallery_now_ms() - pick_ms >= DOUBLE_TAP_MS)
        {
            pick_pending = 0;
            last_tap_ms = -10000;
            if(gallery_view_step(&img,&idx,pick_step,touch_fd) != 0)
            {
                gallery_free(&img);
                close(touch_fd);
                return 0;
            }
            dirty = 1;
        }

        while(UiTouch_Read(touch_fd,&ev) == 1)
        {
            if(ev.type == UI_TOUCH_DOWN)
            {
                //若这次按下不是双击的第二击，先执行等待中的单击切换
                if(pick_pending)
                {
                    long long now = gallery_now_ms();
                    int is_second = (now - last_tap_ms < DOUBLE_TAP_MS &&
                                     abs(ev.x - last_tap_x) < 80 && abs(ev.y - last_tap_y) < 80);
                    if(is_second == 0)
                    {
                        pick_pending = 0;
                        last_tap_ms = -10000;
                        if(gallery_view_step(&img,&idx,pick_step,touch_fd) != 0)
                        {
                            gallery_free(&img);
                            close(touch_fd);
                            return 0;
                        }
                        dirty = 1;
                    }
                }
                down = 1;
                down_x = ev.x;
                down_y = ev.y;
                down_ms = gallery_now_ms();
                drag_last_x = ev.x;
                drag_last_y = ev.y;
                moved = 0;
                down_back = Ui_Gallery_View_Back(ev.x,ev.y);
                dragging = (zoomed && down_back == 0);
            }
            else if(ev.type == UI_TOUCH_MOVE && down == 1)
            {
                int dx = ev.x - drag_last_x;
                int dy = ev.y - drag_last_y;
                moved += abs(dx) + abs(dy);
                if(zoomed && down_back == 0 && (dragging || moved > 20))
                {
                    dragging = 1;
                    pan_x += dx;
                    pan_y += dy;
                    drag_last_x = ev.x;
                    drag_last_y = ev.y;
                    gallery_clamp_pan(&img,VIEW_AREA_W,VIEW_AREA_H,2.0,&pan_x,&pan_y);
                    dirty = 1;
                }
                else
                {
                    drag_last_x = ev.x;
                    drag_last_y = ev.y;
                }
            }
            else if(ev.type == UI_TOUCH_UP && down == 1)
            {
                int ddx = ev.x - down_x;
                int ddy = ev.y - down_y;
                long long dur = gallery_now_ms() - down_ms;
                int is_tap = (abs(ddx) < 25 && abs(ddy) < 25 && dur < 450);
                down = 0;
                dragging = 0;

                if(is_tap)
                {
                    if(Ui_Gallery_View_Back(ev.x,ev.y))
                    {
                        printf("图片进入后台任务\n");
                        AppTask_BackgroundNow();
                        UiTouch_Flush(touch_fd);//丢弃后台期间积压的触摸事件
                        UiTouch_Reset();
                        if(gallery_view_resume_sync(&img,&idx,&zoomed,&pan_x,&pan_y) != 0)
                        {
                            gallery_free(&img);
                            close(touch_fd);
                            return 0;
                        }
                        dirty = 1;
                        continue;
                    }
                    if(down_back)
                    {
                        continue;
                    }
                    long long now = gallery_now_ms();
                    if(now - last_tap_ms < DOUBLE_TAP_MS &&
                       abs(ev.x - last_tap_x) < 80 && abs(ev.y - last_tap_y) < 80)
                    {
                        pick_pending = 0;//确认双击，取消等待中的单击切换
                        if(zoomed == 0)//双击放大
                        {
                            zoomed = 1;
                            gallery_zoom_at_point(&img,ev.x,ev.y,&pan_x,&pan_y);
                        }
                        else//再次双击还原
                        {
                            zoomed = 0;
                            pan_x = 0;
                            pan_y = 0;
                        }
                        last_tap_ms = -10000;
                        dirty = 1;
                    }
                    else
                    {
                        last_tap_ms = now;
                        last_tap_x = ev.x;
                        last_tap_y = ev.y;
                        if(zoomed == 0)
                        {
                            int side = Ui_Gallery_View_Side(ev.x,ev.y);//左半屏 -1，右半屏 1
                            if(side != 0)
                            {
                                pick_pending = 1;
                                pick_step = side;
                                pick_ms = now;
                            }
                        }
                    }
                }
                else
                {
                    pick_pending = 0;
                }
                if(!is_tap && zoomed == 0)
                {
                    if(abs(ddx) > abs(ddy) && abs(ddx) > 80)//左右滑动切换
                    {
                        if(gallery_view_step(&img,&idx,ddx < 0 ? 1 : -1,touch_fd) != 0)
                        {
                            gallery_free(&img);
                            close(touch_fd);
                            return 0;
                        }
                        last_tap_ms = -10000;
                        dirty = 1;
                    }
                    else if(ddy < -80 && abs(ddy) > abs(ddx))//上滑进入后台任务
                    {
                        printf("图片进入后台任务\n");
                        AppTask_BackgroundNow();
                        UiTouch_Flush(touch_fd);//丢弃后台期间积压的触摸事件
                        UiTouch_Reset();
                        if(gallery_view_resume_sync(&img,&idx,&zoomed,&pan_x,&pan_y) != 0)
                        {
                            gallery_free(&img);
                            close(touch_fd);
                            return 0;
                        }
                        dirty = 1;
                        continue;
                    }
                }
            }
        }
        usleep(15000);
    }

    gallery_free(&img);
    close(touch_fd);
    return 0;
}

static void gallery_draw_grid(int page)
{
    int pages = (gallery_total + GRID_PAGE_SIZE - 1) / GRID_PAGE_SIZE;
    char title[64];

    static const int cell_x0[3] = { 0, 266, 532 };
    static const int cell_w[3] = { 266, 266, 268 };

    if(pages < 1)
    {
        pages = 1;
    }
    // 背景资源：顶部栏（上一页/下一页/返回胶囊）+ 3x3 白色圆角缩略图卡片
    if(UiStyle_DrawBackground(UI_GALLERY_GRID_BG) != 0)
    {
        Draw_Clear(COLOR_BG);
    }
    snprintf(title,sizeof(title),"%d/%d",page + 1,pages);
    UiStyle_DrawNumber(title,346,25,COLOR_TEXT);
    if(page <= 0)
    {
        UiStyle_DrawImage(UI_LIST_PREV_OFF,16,8);
    }
    if(page + 1 >= pages)
    {
        UiStyle_DrawImage(UI_LIST_NEXT_OFF,566,8);
    }

    // 3x3 缩略图：画到卡片内缩 11px 的圆角区域内（244x118）
    for(int i = 0; i < GRID_PAGE_SIZE; i++)
    {
        int idx = page * GRID_PAGE_SIZE + i;
        if(idx >= gallery_total)
        {
            break;
        }
        int col = i % 3;
        int row = i / 3;
        int inner_x = cell_x0[col] + (cell_w[col] - 244) / 2;
        int inner_y = 60 + row * 140 + 11;

        GalleryImage img;
        if(gallery_load(gallery_files[idx],&img) == 0)
        {
            gallery_draw_image(&img,inner_x,inner_y,244,118,1.0,0,0);
            gallery_free(&img);
        }
        else
        {
            Draw_TextCenter(inner_x + 122,inner_y + 51,"打不开",1,COLOR_ERR);
        }
    }

    Draw_BlitFull();
}

//九宫格从后台恢复时重新扫描相册：有新照片则自动翻到最后一张所在页
static void gallery_grid_resume_sync(int *page,int *pages)
{
    int old_total = gallery_total;
    gallery_scan();
    if(gallery_total <= 0)
    {
        *pages = 1;
        *page = 0;
        return;
    }
    *pages = (gallery_total + GRID_PAGE_SIZE - 1) / GRID_PAGE_SIZE;
    if(gallery_total > old_total && old_total > 0)
    {
        *page = *pages - 1;
    }
    if(*page >= *pages)
    {
        *page = *pages - 1;
    }
    if(*page < 0)
    {
        *page = 0;
    }
}

int gallery_grid_run(void)
{
    int touch_fd;
    int page = 0;
    int pages;
    UiTouchEvent ev;
    int down_x = 0;
    int down_y = 0;
    int swipe_up = 0;

    gallery_scan();
    touch_fd = open("/dev/input/event0",O_RDONLY | O_NONBLOCK);
    if(touch_fd == -1)
    {
        printf("打开触摸屏文件失败了\n");
        return -1;
    }
    if(gallery_total <= 0)
    {
        gallery_message_screen(touch_fd,"没有图片","请把 BMP 图片放到 /root/project/photos");
        close(touch_fd);
        return 0;
    }

    pages = (gallery_total + GRID_PAGE_SIZE - 1) / GRID_PAGE_SIZE;
    UiTouch_Reset();
    UiTouch_Flush(touch_fd);

    while(1)
    {
        gallery_draw_grid(page);

        while(1)//等待一次点击松手
        {
            int got = UiTouch_Read(touch_fd,&ev);
            if(got == 0)
            {
                usleep(15000);
                continue;
            }
            if(ev.type == UI_TOUCH_DOWN)
            {
                down_x = ev.x;
                down_y = ev.y;
                continue;
            }
            if(ev.type != UI_TOUCH_UP)
            {
                continue;
            }
            {
                int dx = ev.x - down_x;
                int dy = ev.y - down_y;
                int adx = dx < 0 ? -dx : dx;
                int ady = dy < 0 ? -dy : dy;
                if(down_y >= 380 && dy <= -90 && ady > adx)
                {
                    swipe_up = 1;
                }
            }
            break;
        }

        if(swipe_up)
        {
            swipe_up = 0;
            printf("图片进入后台任务\n");
            AppTask_BackgroundNow();
            gallery_grid_resume_sync(&page,&pages);
            gallery_draw_grid(page);
            UiTouch_Flush(touch_fd);
            UiTouch_Reset();
            continue;
        }

        int zone = Ui_GalleryGrid_Zone(ev.x,ev.y);
        if(zone == 9)//返回
        {
            printf("图片进入后台任务\n");
            AppTask_BackgroundNow();
            gallery_grid_resume_sync(&page,&pages);
            gallery_draw_grid(page);
            UiTouch_Flush(touch_fd);
            UiTouch_Reset();
            continue;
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
        else if(zone >= 0 && zone < GRID_PAGE_SIZE)//点击缩略图
        {
            int idx = page * GRID_PAGE_SIZE + zone;
            if(idx < gallery_total)
            {
                gallery_view_run(idx);
                gallery_grid_resume_sync(&page,&pages);//查看页返回后重新同步相册（相机可能刚拍新照片）
                UiTouch_Flush(touch_fd);//查看页使用独立触摸读取，回来后清掉残留事件
            }
        }
    }

    close(touch_fd);
    return 0;
}
