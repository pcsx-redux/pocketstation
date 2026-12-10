/*
 * Hello LCD: draw a border and "HELLO" on the 32x32 screen, then idle.
 */
#include "psk_app.h"

PSK_TITLE(0, PSK_SJ('H'), PSK_SJ('E'), PSK_SJ('L'), PSK_SJ('L'), PSK_SJ('O'), PSK_SJ(' '), PSK_SJ('L'),
          PSK_SJ('C'), PSK_SJ('D'));

/* 3x5 glyphs, one row per entry, bit 2 = left column. */
static const unsigned char glyph_h[5] = {5, 5, 7, 5, 5};
static const unsigned char glyph_e[5] = {7, 4, 7, 4, 7};
static const unsigned char glyph_l[5] = {4, 4, 4, 4, 7};
static const unsigned char glyph_o[5] = {7, 5, 5, 5, 7};

static void draw_glyph(unsigned *rows, const unsigned char *g, int x, int y) {
    for (int r = 0; r < 5; r++) {
        for (int c = 0; c < 3; c++) {
            if (g[r] & (4 >> c)) rows[y + r] |= 1u << (x + c);
        }
    }
}

/* The menu icon: the border alone. */
const unsigned int psk_mono_icon[32] = {
    0xFFFFFFFFu, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u,
    0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u,
    0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u,
    0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u, 0x80000001u,
    0x80000001u, 0x80000001u, 0x80000001u, 0xFFFFFFFFu,
};

int main(void) {
    unsigned rows[LCD_HEIGHT];
    for (int r = 0; r < LCD_HEIGHT; r++) rows[r] = psk_mono_icon[r];
    draw_glyph(rows, glyph_h, 6, 13);
    draw_glyph(rows, glyph_e, 10, 13);
    draw_glyph(rows, glyph_l, 14, 13);
    draw_glyph(rows, glyph_l, 18, 13);
    draw_glyph(rows, glyph_o, 22, 13);

    PSK_MMIO(LCD_MODE) = LCD_MODE_ENABLED;
    psk_lcd_put(rows);
    for (;;) {
    }
}
