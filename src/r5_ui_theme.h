#ifndef _r5_ui_theme_h_
#define _r5_ui_theme_h_

/*
 * Obsidian Amber UI theme for the R5.221 menu.
 *
 * The menu theme uses palette entries 81..95.  The LUT Shelf already borrows
 * entries 81..254 for its sprite palettes and resets them when it closes;
 * the menu and the shelf are never drawn at the same time, and the menu
 * applies these entries again at the start of each draw.
 */

#define R5_UI_HEADER            81
#define R5_UI_CARD_EDGE         82
#define R5_UI_ROW_SELECT        83
#define R5_UI_ROW_SELECT_EDGE   84
#define R5_UI_TILE              85
#define R5_UI_TILE_EDGE         86
#define R5_UI_VALUE             87
#define R5_UI_DIM               88
#define R5_UI_ACCENT            89
#define R5_UI_ACCENT_BRIGHT     90
#define R5_UI_DIVIDER           91
#define R5_UI_HELP              92
#define R5_UI_PANEL             93
#define R5_UI_ACCENT_DIM        94
#define R5_UI_TEXT              95

#define R5_UI_ARGB_HEADER       0xFF090909u
#define R5_UI_ARGB_CARD_EDGE    0xFF2A2520u
#define R5_UI_ARGB_ROW_SELECT   0xFF231B13u
#define R5_UI_ARGB_ROW_EDGE     0xFF463019u
#define R5_UI_ARGB_TILE         0xFF1D130Au
#define R5_UI_ARGB_TILE_EDGE    0xFF35230Fu
#define R5_UI_ARGB_VALUE        0xFF8C847Au
#define R5_UI_ARGB_DIM          0xFF6D665Eu
#define R5_UI_ARGB_ACCENT       0xFFF0912Bu
#define R5_UI_ARGB_ACCENT_BRIGHT 0xFFFFA33Fu
#define R5_UI_ARGB_DIVIDER      0xFF201D1Au
#define R5_UI_ARGB_HELP         0xFFA69E93u
#define R5_UI_ARGB_PANEL        0xFF0B0A09u
#define R5_UI_ARGB_ACCENT_DIM   0xFFB7701Du
#define R5_UI_ARGB_TEXT         0xFFF4EFE7u

static inline void r5_ui_apply_menu_palette(void)
{
    indexed2rgb_set(R5_UI_HEADER, R5_UI_ARGB_HEADER);
    indexed2rgb_set(R5_UI_CARD_EDGE, R5_UI_ARGB_CARD_EDGE);
    indexed2rgb_set(R5_UI_ROW_SELECT, R5_UI_ARGB_ROW_SELECT);
    indexed2rgb_set(R5_UI_ROW_SELECT_EDGE, R5_UI_ARGB_ROW_EDGE);
    indexed2rgb_set(R5_UI_TILE, R5_UI_ARGB_TILE);
    indexed2rgb_set(R5_UI_TILE_EDGE, R5_UI_ARGB_TILE_EDGE);
    indexed2rgb_set(R5_UI_VALUE, R5_UI_ARGB_VALUE);
    indexed2rgb_set(R5_UI_DIM, R5_UI_ARGB_DIM);
    indexed2rgb_set(R5_UI_ACCENT, R5_UI_ARGB_ACCENT);
    indexed2rgb_set(R5_UI_ACCENT_BRIGHT, R5_UI_ARGB_ACCENT_BRIGHT);
    indexed2rgb_set(R5_UI_DIVIDER, R5_UI_ARGB_DIVIDER);
    indexed2rgb_set(R5_UI_HELP, R5_UI_ARGB_HELP);
    indexed2rgb_set(R5_UI_PANEL, R5_UI_ARGB_PANEL);
    indexed2rgb_set(R5_UI_ACCENT_DIM, R5_UI_ARGB_ACCENT_DIM);
    indexed2rgb_set(R5_UI_TEXT, R5_UI_ARGB_TEXT);
}

#endif
