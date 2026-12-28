#ifndef _ui_draw_h_
#define _ui_draw_h_

/* Small rounded-rectangle helpers shared by the ML menu skin and the LUT
 * Shelf.  Colours are ordinary ML palette indices. */

void ui_fill_round_rect(uint8_t color, int x, int y, int w, int h, int radius);
void ui_recolor_round_rect(uint8_t old_color, uint8_t new_color,
                           int x, int y, int w, int h, int radius);
void ui_round_rect(uint8_t fill, uint8_t border, int x, int y, int w, int h,
                   int radius, int thickness);
void ui_fill_ellipse(uint8_t color, int cx, int cy, int rx, int ry);
void ui_fill_pill(uint8_t color, int x, int y, int w, int h);
int  ui_isqrt(int v);

#endif
