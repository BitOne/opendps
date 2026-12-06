/*
 * Emulated ILI9163C display and SPI DMA: everything the real tft.c sends
 * ends up in a 128x128 RGB565 framebuffer that can be saved as a PPM image.
 * MIT License, part of the OpenDPS emulator.
 */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include "ili9163c.h"
#include <stdbool.h>
#include "spi_driver.h"

#define EMU_W 128
#define EMU_H 128

uint16_t emu_fb[EMU_W * EMU_H];
static uint16_t win_x0, win_y0, win_x1, win_y1, cur_x, cur_y;
static bool inverted;

static void put(int x, int y, uint16_t c)
{
    if (x >= 0 && y >= 0 && x < EMU_W && y < EMU_H)
        emu_fb[y * EMU_W + x] = c;
}

void ili9163c_init(void) {}
void ili9163c_get_geometry(uint16_t *w, uint16_t *h) { *w = EMU_W; *h = EMU_H; }
void ili9163c_set_rotation(uint8_t r) { (void) r; }
void ili9163c_invert_display(bool i) { inverted = i; }
void ili9163c_display(bool on) { (void) on; }
bool ili9163c_boundary_check(int16_t x, int16_t y) { return x >= EMU_W || y >= EMU_H; }

void ili9163c_set_window(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    win_x0 = x0; win_y0 = y0; win_x1 = x1; win_y1 = y1;
    cur_x = x0; cur_y = y0;
}

void ili9163c_push_color(uint16_t color)
{
    put(cur_x, cur_y, color);
    if (++cur_x > win_x1) {
        cur_x = win_x0;
        if (++cur_y > win_y1)
            cur_y = win_y0;
    }
}

void ili9163c_draw_pixel(int16_t x, int16_t y, uint16_t c) { put(x, y, c); }
void ili9163c_draw_hline(int16_t x, int16_t y, int16_t w, uint16_t c) { for (int i = 0; i < w; i++) put(x + i, y, c); }
void ili9163c_draw_vline(int16_t x, int16_t y, int16_t h, uint16_t c) { for (int i = 0; i < h; i++) put(x, y + i, c); }
void ili9163c_fill_rect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c)
{
    for (int j = 0; j < h; j++)
        ili9163c_draw_hline(x, y + j, w, c);
}
void ili9163c_fill_screen(uint16_t c) { ili9163c_fill_rect(0, 0, EMU_W, EMU_H, c); }

/** Pixels are sent big endian, as the display controller receives them */
bool spi_dma_transceive(uint8_t *tx_buf, uint32_t tx_len, uint8_t *rx_buf, uint32_t rx_len)
{
    (void) rx_buf; (void) rx_len;
    for (uint32_t i = 0; i + 1 < tx_len; i += 2)
        ili9163c_push_color((uint16_t) (tx_buf[i] << 8 | tx_buf[i + 1]));
    return true;
}

bool emu_display_save_ppm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return false;
    fprintf(f, "P6\n%d %d\n255\n", EMU_W, EMU_H);
    for (int i = 0; i < EMU_W * EMU_H; i++) {
        uint16_t c = emu_fb[i];
        if (inverted)
            c = ~c;
        /** The panel receives BGR565 (red in the low bits): that is how the
         *  graphics assets are generated (gen_lookup.py) and what tft.c turns
         *  the color constants into with the default COLORSPACE=0 */
        uint8_t rgb[3] = {
            (uint8_t) ((c & 0x1f) * 255 / 31),
            (uint8_t) (((c >> 5) & 0x3f) * 255 / 63),
            (uint8_t) (((c >> 11) & 0x1f) * 255 / 31),
        };
        fwrite(rgb, 1, 3, f);
    }
    fclose(f);
    return true;
}
