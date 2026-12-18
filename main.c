#include <pspkernel.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <pspthreadman.h>
#include <string.h>

PSP_MODULE_INFO("BatteryHUD", 0x1000, 1, 1);
PSP_MAIN_THREAD_ATTR(0);

/* 8x8 bitmap font for digits 0-9 and '%' */
static const unsigned char font_digits[11][8] = {
    {0x3C, 0x66, 0x6E, 0x76, 0x66, 0x66, 0x3C, 0x00}, /* 0 */
    {0x18, 0x38, 0x18, 0x18, 0x18, 0x18, 0x7E, 0x00}, /* 1 */
    {0x3C, 0x66, 0x06, 0x1C, 0x30, 0x60, 0x7E, 0x00}, /* 2 */
    {0x3C, 0x66, 0x06, 0x1C, 0x06, 0x66, 0x3C, 0x00}, /* 3 */
    {0x0C, 0x1C, 0x3C, 0x6C, 0x7E, 0x0C, 0x0C, 0x00}, /* 4 */
    {0x7E, 0x60, 0x7C, 0x06, 0x06, 0x66, 0x3C, 0x00}, /* 5 */
    {0x3C, 0x66, 0x60, 0x7C, 0x66, 0x66, 0x3C, 0x00}, /* 6 */
    {0x7E, 0x66, 0x0C, 0x18, 0x18, 0x18, 0x18, 0x00}, /* 7 */
    {0x3C, 0x66, 0x66, 0x3C, 0x66, 0x66, 0x3C, 0x00}, /* 8 */
    {0x3C, 0x66, 0x66, 0x3E, 0x06, 0x66, 0x3C, 0x00}, /* 9 */
    {0x00, 0x66, 0x66, 0x0C, 0x18, 0x30, 0x66, 0x66}  /* % */
};

/* Pack pixel value according to framebuffer format */
static unsigned int pack_pixel(unsigned char r, unsigned char g, unsigned char b, int format) {
    switch (format) {
        case 0: /* RGBA8888: A B G R in memory (little-endian) */
            return ((unsigned int)0xFF << 24) | ((unsigned int)b << 16) |
                   ((unsigned int)g << 8) | r;
        case 1: /* RGB565 */
            return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
        case 2: /* RGBA5551 */
            return ((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1) | 1;
        case 3: /* RGBA4444 */
            return ((r >> 4) << 12) | ((g >> 4) << 8) | ((b >> 4) << 4) | 0xF;
        default:
            return 0;
    }
}

/* Write a pixel to the framebuffer */
static void put_pixel(void *fb, int stride, int format, int x, int y, unsigned int color) {
    if (format == 0) { /* 32-bit */
        unsigned int *p = (unsigned int *)fb;
        p[y * stride + x] = color;
    } else { /* 16-bit */
        unsigned short *p = (unsigned short *)fb;
        p[y * stride + x] = (unsigned short)color;
    }
}

/* Draw a single 8x8 glyph with black outline */
static void draw_glyph(void *fb, int stride, int format, int x, int y,
                       const unsigned char *glyph, unsigned int fg, unsigned int bg) {
    /* Draw black background/outline first (1 pixel larger) */
    for (int row = -1; row <= 8; row++) {
        for (int col = -1; col <= 8; col++) {
            int px = x + col;
            int py = y + row;
            if (px >= 0 && px < 480 && py >= 0 && py < 272) {
                put_pixel(fb, stride, format, px, py, bg);
            }
        }
    }
    /* Draw white glyph */
    for (int row = 0; row < 8; row++) {
        unsigned char bits = glyph[row];
        for (int col = 0; col < 8; col++) {
            if (bits & (0x80 >> col)) {
                int px = x + col;
                int py = y + row;
                if (px >= 0 && px < 480 && py >= 0 && py < 272) {
                    put_pixel(fb, stride, format, px, py, fg);
                }
            }
        }
    }
}

/* Draw battery percentage string in top-right corner */
static void draw_battery_hud(void *fb, int stride, int format) {
    int percent = scePowerGetBatteryLifePercent();
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    char text[8];
    int len = 0;

    if (percent == 100) {
        text[len++] = '1';
        text[len++] = '0';
        text[len++] = '0';
        text[len++] = '%';
    } else if (percent >= 10) {
        text[len++] = '0' + (percent / 10);
        text[len++] = '0' + (percent % 10);
        text[len++] = '%';
    } else {
        text[len++] = '0' + percent;
        text[len++] = '%';
    }

    unsigned int white = pack_pixel(255, 255, 255, format);
    unsigned int black = pack_pixel(0, 0, 0, format);

    /* Top-right corner: x = 480 - (len * 8) - 8 margin, y = 8 */
    int start_x = 480 - (len * 8) - 8;
    int start_y = 8;

    for (int i = 0; i < len; i++) {
        int glyph_idx;
        char c = text[i];
        if (c >= '0' && c <= '9') {
            glyph_idx = c - '0';
        } else {
            glyph_idx = 10; /* '%' */
        }
        draw_glyph(fb, stride, format, start_x + i * 8, start_y,
                   font_digits[glyph_idx], white, black);
    }
}

/* Background thread: periodically draw HUD to current framebuffer */
static int hud_thread(SceSize args, void *argp) {
    (void)args;
    (void)argp;

    while (1) {
        void *fb = NULL;
        int stride = 0;
        int format = 0;

        if (sceDisplayGetFrameBuf(&fb, &stride, &format, 0) == 0 && fb != NULL) {
            draw_battery_hud(fb, stride, format);
        }

        /* Wait roughly 1 second (60 vblanks at 60Hz) */
        for (int i = 0; i < 60; i++) {
            sceDisplayWaitVblankStart();
        }
    }

    return 0;
}

int module_start(SceSize args, void *argp) {
    (void)args;
    (void)argp;

    SceUID thid = sceKernelCreateThread("BatteryHUDThread", hud_thread,
                                         0x18, 0x1000, 0, NULL);
    if (thid >= 0) {
        sceKernelStartThread(thid, 0, NULL);
    }

    return 0;
}

int module_stop(SceSize args, void *argp) {
    (void)args;
    (void)argp;
    return 0;
}
