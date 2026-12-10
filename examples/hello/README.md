# hello

Draws a one-pixel border and "HELLO" in a 3x5 font, then idles.

The LCD is 32 words at 0x0D000100, one per row, bit 0 = left-most pixel, 1 = dark.
LCD_MODE = 0x58 turns it on.

Check: after one second the 32x32 frame read back from the core equals the expected picture.
