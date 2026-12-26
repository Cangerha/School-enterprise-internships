#include "main.h"
#include <string.h>
#include <stdlib.h>
#include "draw.h"
#include "ui_style.h"

// 背景缓存（仅保留最近使用的整屏背景）
#define UI_BG_PIXELS (DRAW_W * DRAW_H)
// 贴图缓存条目数（进度条填充、滑块、选中高亮等小图）
#define UI_IMG_CACHE_MAX 8

typedef struct
{
    int w;
    int h;
    unsigned int *pix; // 0xAARRGGBB
} UiBmp;

typedef struct
{
    int valid;
    char path[256];
    int w;
    int h;
    unsigned int *pix;
} UiImgCache;

static unsigned int *ui_bg_cache = NULL;
static char ui_bg_cache_path[256] = "";
static UiImgCache ui_img_cache[UI_IMG_CACHE_MAX];
static int ui_img_next = 0;

static unsigned int ui_u16(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

static unsigned int ui_u32(const unsigned char *p)
{
    return (unsigned int)p[0] | ((unsigned int)p[1] << 8) |
           ((unsigned int)p[2] << 16) | ((unsigned int)p[3] << 24);
}

static void ui_bmp_free(UiBmp *bmp)
{
    if(bmp->pix != NULL)
    {
        free(bmp->pix);
        bmp->pix = NULL;
    }
    bmp->w = 0;
    bmp->h = 0;
}

// 读取 BMP（24/32 位、无压缩 BI_RGB、支持上下/顶向下），转换为 0xAARRGGBB 像素
static int ui_bmp_load(const char *path,UiBmp *out,int require_full)
{
    unsigned char head[54];
    int fd;
    int w, h, top_down = 0;
    unsigned int off, dib, comp, bpp;
    size_t row_bytes;
    unsigned char *row = NULL;

    out->w = 0;
    out->h = 0;
    out->pix = NULL;

    fd = open(path,O_RDONLY);
    if(fd == -1)
    {
        return -1;
    }
    if(read(fd,head,54) != 54)
    {
        close(fd);
        return -1;
    }
    if(head[0] != 'B' || head[1] != 'M')
    {
        close(fd);
        return -1;
    }
    off = ui_u32(head + 10);
    dib = ui_u32(head + 14);
    w = (int)ui_u32(head + 18);
    h = (int)ui_u32(head + 22);
    bpp = ui_u16(head + 28);
    comp = ui_u32(head + 30);

    if(h < 0)
    {
        top_down = 1;
        h = -h;
    }
    if(dib < 40 || w <= 0 || h <= 0)
    {
        close(fd);
        return -1;
    }
    if((bpp != 24 && bpp != 32) || comp != 0 || off < 54)
    {
        close(fd);
        return -1;
    }
    if(require_full && (w != DRAW_W || h != DRAW_H))
    {
        close(fd);
        return -1;
    }
    if(w > DRAW_W || h > DRAW_H)
    {
        close(fd);
        return -1;
    }

    out->pix = (unsigned int *)malloc((size_t)w * (size_t)h * sizeof(unsigned int));
    if(out->pix == NULL)
    {
        close(fd);
        return -1;
    }
    row_bytes = (((size_t)w * bpp + 31) / 32) * 4;
    row = (unsigned char *)malloc(row_bytes);
    if(row == NULL)
    {
        ui_bmp_free(out);
        close(fd);
        return -1;
    }
    if(lseek(fd,(off_t)off,SEEK_SET) != (off_t)off)
    {
        free(row);
        ui_bmp_free(out);
        close(fd);
        return -1;
    }

    for(int y = 0; y < h; y++)
    {
        if(read(fd,row,row_bytes) != (ssize_t)row_bytes)
        {
            free(row);
            ui_bmp_free(out);
            close(fd);
            return -1;
        }
        int dy = top_down ? y : (h - 1 - y);
        unsigned int *dst = out->pix + (size_t)dy * (size_t)w;
        for(int x = 0; x < w; x++)
        {
            int i = (bpp == 24) ? (x * 3) : (x * 4);
            unsigned int b = row[i];
            unsigned int g = row[i + 1];
            unsigned int r = row[i + 2];
            unsigned int a = (bpp == 32) ? row[i + 3] : 255;
            dst[x] = (a << 24) | (r << 16) | (g << 8) | b;
        }
    }

    free(row);
    close(fd);
    out->w = w;
    out->h = h;
    return 0;
}

// 把解码后的图片叠加到后备缓冲，clip_w<0 表示不裁剪
static void ui_bmp_blit(const UiBmp *bmp,int x,int y,int clip_w)
{
    int *fb = Draw_Buffer();
    int max_x = bmp->w;

    if(clip_w >= 0 && clip_w < max_x)
    {
        max_x = clip_w;
    }
    if(max_x <= 0)
    {
        return;
    }

    for(int sy = 0; sy < bmp->h; sy++)
    {
        int dy = y + sy;
        if(dy < 0 || dy >= DRAW_H)
        {
            continue;
        }
        const unsigned int *src = bmp->pix + (size_t)sy * (size_t)bmp->w;
        int *dst = fb + dy * DRAW_W;
        for(int sx = 0; sx < max_x; sx++)
        {
            int dx = x + sx;
            if(dx < 0 || dx >= DRAW_W)
            {
                continue;
            }
            unsigned int c = src[sx];
            unsigned int a = c >> 24;
            if(a == 0)
            {
                continue;
            }
            if(a == 255)
            {
                dst[dx] = (int)(c & 0xFFFFFF);
            }
            else
            {
                int sr = (int)((c >> 16) & 0xFF);
                int sg = (int)((c >> 8) & 0xFF);
                int sb = (int)(c & 0xFF);
                int dc = dst[dx];
                int dr = (dc >> 16) & 0xFF;
                int dg = (dc >> 8) & 0xFF;
                int db = dc & 0xFF;
                int ia = (int)a;
                int r = (sr * ia + dr * (255 - ia)) / 255;
                int g = (sg * ia + dg * (255 - ia)) / 255;
                int b = (sb * ia + db * (255 - ia)) / 255;
                dst[dx] = (r << 16) | (g << 8) | b;
            }
        }
    }
}

// 贴图缓存查找（命中返回缓存指针，未命中加载并写入缓存）
static UiImgCache *ui_img_get(const char *path)
{
    for(int i = 0; i < UI_IMG_CACHE_MAX; i++)
    {
        if(ui_img_cache[i].valid && strcmp(ui_img_cache[i].path,path) == 0)
        {
            return &ui_img_cache[i];
        }
    }

    UiBmp bmp;
    if(ui_bmp_load(path,&bmp,0) != 0)
    {
        return NULL;
    }
    UiImgCache *slot = &ui_img_cache[ui_img_next];
    ui_img_next = (ui_img_next + 1) % UI_IMG_CACHE_MAX;
    if(slot->pix != NULL)
    {
        free(slot->pix);
    }
    slot->pix = bmp.pix;
    slot->w = bmp.w;
    slot->h = bmp.h;
    snprintf(slot->path,sizeof(slot->path),"%s",path);
    slot->valid = 1;
    return slot;
}

// ---------- 数字/符号字形图集绘制（资源图 ui_digits.bmp：0-9 : / % . X - 空格） ----------
static const char ui_num_chars[] = "0123456789:/%.X- ";
static const unsigned char ui_num_adv[] = { 9,9,9,9,9,9,9,9,9,9,5,6,14,5,9,6,4 };
#define UI_NUM_CW 16
#define UI_NUM_CH 16

static int ui_num_index(char c)
{
    const char *p = strchr(ui_num_chars,c);
    if(p == NULL)
    {
        return -1;
    }
    return (int)(p - ui_num_chars);
}

int UiStyle_NumberWidth(const char *text)
{
    int w = 0;
    if(text == NULL)
    {
        return 0;
    }
    for(; *text != '\0'; text++)
    {
        int idx = ui_num_index(*text);
        if(idx >= 0)
        {
            w += ui_num_adv[idx];
        }
    }
    return w;
}

static void ui_draw_num_glyph(UiImgCache *atlas,int cell,int pen_x,int y,int color)
{
    int cr = (color >> 16) & 0xFF;
    int cg = (color >> 8) & 0xFF;
    int cb = color & 0xFF;
    int cell_x = cell * UI_NUM_CW;
    int *fb = Draw_Buffer();

    if(atlas == NULL || atlas->w < (cell + 1) * UI_NUM_CW || atlas->h < UI_NUM_CH)
    {
        return;
    }
    for(int sy = 0; sy < UI_NUM_CH; sy++)
    {
        int dy = y + sy;
        if(dy < 0 || dy >= DRAW_H)
        {
            continue;
        }
        const unsigned int *src = atlas->pix + (size_t)sy * (size_t)atlas->w;
        int *dst = fb + dy * DRAW_W;
        for(int sx = 0; sx < UI_NUM_CW; sx++)
        {
            int dx = pen_x + sx;
            unsigned int a;
            if(dx < 0 || dx >= DRAW_W)
            {
                continue;
            }
            a = src[cell_x + sx] >> 24;
            if(a == 0)
            {
                continue;
            }
            if(a == 255)
            {
                dst[dx] = (cr << 16) | (cg << 8) | cb;
            }
            else
            {
                int dc = dst[dx];
                int dr = (dc >> 16) & 0xFF;
                int dg = (dc >> 8) & 0xFF;
                int db = dc & 0xFF;
                int ia = (int)a;
                dst[dx] = (((cr * ia + dr * (255 - ia)) / 255) << 16) |
                          (((cg * ia + dg * (255 - ia)) / 255) << 8) |
                          ((cb * ia + db * (255 - ia)) / 255);
            }
        }
    }
}

int UiStyle_DrawNumber(const char *text,int x,int y,int color)
{
    UiImgCache *atlas;
    int pen = x;

    if(text == NULL)
    {
        return 0;
    }
    atlas = ui_img_get(UI_DIGITS_FILE);
    if(atlas == NULL)
    {
        return -1;
    }
    for(; *text != '\0'; text++)
    {
        int idx = ui_num_index(*text);
        if(idx < 0)
        {
            continue;
        }
        if(*text != ' ')
        {
            ui_draw_num_glyph(atlas,idx,pen,y,color);
        }
        pen += ui_num_adv[idx];
    }
    return 0;
}

int UiStyle_DrawNumberRight(const char *text,int right_x,int y,int color)
{
    return UiStyle_DrawNumber(text,right_x - UiStyle_NumberWidth(text),y,color);
}

int UiStyle_DrawBackground(const char *path)
{
    if(path == NULL)
    {
        return -1;
    }
    if(ui_bg_cache == NULL || strcmp(ui_bg_cache_path,path) != 0)
    {
        UiBmp bmp;
        if(ui_bmp_load(path,&bmp,1) != 0)
        {
            return -1;
        }
        if(ui_bg_cache == NULL)
        {
            ui_bg_cache = (unsigned int *)malloc((size_t)UI_BG_PIXELS * sizeof(unsigned int));
            if(ui_bg_cache == NULL)
            {
                ui_bmp_free(&bmp);
                return -1;
            }
        }
        memcpy(ui_bg_cache,bmp.pix,(size_t)UI_BG_PIXELS * sizeof(unsigned int));
        ui_bmp_free(&bmp);
        snprintf(ui_bg_cache_path,sizeof(ui_bg_cache_path),"%s",path);
    }

    int *fb = Draw_Buffer();
    for(int i = 0; i < UI_BG_PIXELS; i++)
    {
        fb[i] = (int)(ui_bg_cache[i] & 0xFFFFFF);
    }
    return 0;
}

int UiStyle_DrawImage(const char *path,int x,int y)
{
    UiImgCache *img;
    if(path == NULL)
    {
        return -1;
    }
    img = ui_img_get(path);
    if(img == NULL)
    {
        return -1;
    }
    UiBmp bmp;
    bmp.w = img->w;
    bmp.h = img->h;
    bmp.pix = img->pix;
    ui_bmp_blit(&bmp,x,y,-1);
    return 0;
}

int UiStyle_DrawImageClipX(const char *path,int x,int y,int clip_w)
{
    UiImgCache *img;
    if(path == NULL)
    {
        return -1;
    }
    if(clip_w <= 0)
    {
        return 0;
    }
    img = ui_img_get(path);
    if(img == NULL)
    {
        return -1;
    }
    UiBmp bmp;
    bmp.w = img->w;
    bmp.h = img->h;
    bmp.pix = img->pix;
    ui_bmp_blit(&bmp,x,y,clip_w);
    return 0;
}

void UiStyle_Release(void)
{
    if(ui_bg_cache != NULL)
    {
        free(ui_bg_cache);
        ui_bg_cache = NULL;
    }
    ui_bg_cache_path[0] = '\0';
    for(int i = 0; i < UI_IMG_CACHE_MAX; i++)
    {
        if(ui_img_cache[i].pix != NULL)
        {
            free(ui_img_cache[i].pix);
            ui_img_cache[i].pix = NULL;
        }
        ui_img_cache[i].valid = 0;
    }
}
