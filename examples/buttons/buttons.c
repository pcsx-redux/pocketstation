/*
 * Buttons: five boxes laid out like the keys (Up, Down, Left, Right, and Fire in the middle).
 * A box is filled while its button is held. The buttons are polled from INT_INPUT.
 */
#include "psk_app.h"

PSK_TITLE(0, PSK_SJ('B'), PSK_SJ('U'), PSK_SJ('T'), PSK_SJ('T'), PSK_SJ('O'), PSK_SJ('N'), PSK_SJ('S'));

/* Top-left corner of each 8x8 box, indexed by INT_INPUT bit. */
static const unsigned char box_x[5] = {12, 21, 3, 12, 12};  /* Fire, Right, Left, Down, Up */
static const unsigned char box_y[5] = {12, 12, 12, 21, 3};

const unsigned int psk_mono_icon[32] = {
    0, 0, 0, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u,
    0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x7FFFFFFEu, 0x7FFFFFFEu, 0x7FFFFFFEu,
    0x7FFFFFFEu, 0x7FFFFFFEu, 0x7FFFFFFEu, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u,
    0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0x00018000u, 0, 0, 0,
};

static void draw(unsigned *rows, unsigned buttons) {
    for (int r = 0; r < LCD_HEIGHT; r++) rows[r] = 0;
    for (int b = 0; b < 5; b++) {
        const unsigned edge = 0xFFu << box_x[b];
        const unsigned sides = (0x81u << box_x[b]) | ((buttons & (1u << b)) ? edge : 0);
        rows[box_y[b]] |= edge;
        for (int r = 1; r < 7; r++) rows[box_y[b] + r] |= sides;
        rows[box_y[b] + 7] |= edge;
    }
}

int main(void) {
    unsigned rows[LCD_HEIGHT];
    PSK_MMIO(LCD_MODE) = LCD_MODE_ENABLED;
    for (;;) {
        draw(rows, psk_buttons());
        psk_lcd_put(rows);
    }
}
