/*
 * The header regions every example shares: the PS1 colour icon (shown by the PS1 memory card
 * manager) and the executable mono icon list (shown by the PocketStation menu).
 */
#include "psk_app.h"

/* 16x16 at 4 bits per pixel, two words per row, low nibble = left pixel: a green frame
 * (palette 2) on black. */
#define EDGE 0x22222222u
#define SIDE_L 0x00000002u
#define SIDE_R 0x20000000u
#define SIDES SIDE_L, SIDE_R
const unsigned int psk_colour_icon[32] PSK_SECTION(1) = {
    EDGE, EDGE, SIDES, SIDES, SIDES, SIDES, SIDES, SIDES, SIDES,
    SIDES, SIDES, SIDES, SIDES, SIDES, SIDES, SIDES, EDGE, EDGE,
};

/* One entry, one frame; zero padded to 80h. */
const struct psk_exec_icon psk_exec_icons[16] PSK_SECTION(3) = {
    {1, 1, (unsigned)psk_mono_icon},
};
