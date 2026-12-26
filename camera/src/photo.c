#include "lcd.h"
#include "photo.h"
#include <errno.h>
#include <setjmp.h>

struct decode_state {
    struct jpeg_decompress_struct jpeg;
    struct jpeg_error_mgr error;
    jmp_buf failed;
    unsigned char *pixels;
};

/* libjpeg 默认遇到坏帧会退出进程。抓拍失败时回到调用者，
 * 让实时预览继续工作。 */
static void decode_error(j_common_ptr jpeg)
{
    struct decode_state *state = jpeg->client_data;
    longjmp(state->failed, 1);
}

static void put_le(unsigned char *out, unsigned int value, int bytes)
{
    int i;
    for (i = 0; i < bytes; ++i)
        out[i] = (unsigned char)(value >> (8 * i));
}

/* JPEG 内存帧 -> RGB -> 指定尺寸的 24 位 BMP。
 * 缩略图取自相同的采样结果，主线程可以直接画到 LCD 上。 */
int save_photo_bmp(const struct jpg_data *frame, const char *path,
                   int output_width, int output_height,
                   int thumbnail[THUMB_W * THUMB_H])
{
    int row_bytes;
    unsigned char header[54] = { 'B', 'M' };
    unsigned char row[PHOTO_W * 3] = { 0 };
    struct decode_state *state;
    FILE *file;
    int fd, x, y, failed;
    unsigned int width, height;

    if (output_width <= 0 || output_width > PHOTO_W ||
        output_height <= 0 || output_height > PHOTO_H ||
        frame->jpg_size <= 0 || frame->jpg_size > sizeof(frame->jpg_data)) {
        errno = EINVAL;
        return -1;
    }
    row_bytes = (output_width * 3 + 3) & ~3;
    state = calloc(1, sizeof(*state));
    if (!state)
        return -1;

    state->jpeg.err = jpeg_std_error(&state->error);
    state->error.error_exit = decode_error;
    state->jpeg.client_data = state;
    if (setjmp(state->failed)) {
        jpeg_destroy_decompress(&state->jpeg);
        free(state->pixels);
        free(state);
        errno = EINVAL;
        return -1;
    }

    jpeg_create_decompress(&state->jpeg);
    /* The bundled libjpeg header lacks const on its read-only input. */
    jpeg_mem_src(&state->jpeg, (unsigned char *)frame->jpg_data, frame->jpg_size);
    jpeg_read_header(&state->jpeg, TRUE);
    state->jpeg.out_color_space = JCS_RGB;
    jpeg_start_decompress(&state->jpeg);
    width = state->jpeg.output_width;
    height = state->jpeg.output_height;
    if (width == 0 || height == 0 || width > 4096 || height > 4096 ||
        !(state->pixels = malloc((size_t)width * height * 3)))
        decode_error((j_common_ptr)&state->jpeg);

    while (state->jpeg.output_scanline < height) {
        JSAMPROW line = state->pixels + state->jpeg.output_scanline * width * 3;
        jpeg_read_scanlines(&state->jpeg, &line, 1);
    }
    jpeg_finish_decompress(&state->jpeg);
    jpeg_destroy_decompress(&state->jpeg);

    /* 正高度 BMP 按从底到顶的顺序存像素，每个像素写 B、G、R。 */
    put_le(header + 2, sizeof(header) + row_bytes * output_height, 4);
    put_le(header + 10, sizeof(header), 4);
    put_le(header + 14, 40, 4);
    put_le(header + 18, output_width, 4);
    put_le(header + 22, output_height, 4);
    put_le(header + 26, 1, 2);
    put_le(header + 28, 24, 2);
    put_le(header + 34, row_bytes * output_height, 4);

    fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0666);
    if (fd < 0) {
        free(state->pixels);
        free(state);
        return -1;
    }
    file = fdopen(fd, "wb");
    if (!file) {
        int error = errno;
        close(fd);
        unlink(path);
        free(state->pixels);
        free(state);
        errno = error;
        return -1;
    }

    failed = fwrite(header, 1, sizeof(header), file) != sizeof(header);
    for (y = output_height - 1; y >= 0 && !failed; --y) {
        const unsigned char *source = state->pixels + (y * height / output_height) * width * 3;
        for (x = 0; x < output_width; ++x) {
            const unsigned char *rgb = source + (x * width / output_width) * 3;
            row[3 * x] = rgb[2];
            row[3 * x + 1] = rgb[1];
            row[3 * x + 2] = rgb[0];
        }
        /* 行缓冲区按最大宽度分配，文件只写当前档位的行宽。 */
        failed = fwrite(row, 1, (size_t)row_bytes, file) != (size_t)row_bytes;
    }

    for (y = 0; y < THUMB_H; ++y) {
        for (x = 0; x < THUMB_W; ++x) {
            unsigned int sx = (x * output_width / THUMB_W) * width / output_width;
            unsigned int sy = (y * output_height / THUMB_H) * height / output_height;
            const unsigned char *rgb = state->pixels + (sy * width + sx) * 3;
            thumbnail[y * THUMB_W + x] = rgb[0] << 16 | rgb[1] << 8 | rgb[2];
        }
    }

    free(state->pixels);
    free(state);
    if (fclose(file) != 0)
        failed = 1;
    if (failed) {
        unlink(path);
        errno = EIO;
        return -1;
    }
    return 0;
}
