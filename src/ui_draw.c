#include "dryos.h"
#include "bmp.h"
#include "ui_draw.h"

int ui_isqrt(int v)
{
    if (v <= 0)
        return 0;
    int x = 0;
    while ((x + 1) * (x + 1) <= v)
        x++;
    return x;
}

void ui_fill_round_rect(uint8_t color, int x, int y, int w, int h, int radius)
{
    if (w <= 0 || h <= 0)
        return;
    if (radius < 0)
        radius = 0;
    if (radius > w / 2)
        radius = w / 2;
    if (radius > h / 2)
        radius = h / 2;
    if (radius == 0)
    {
        bmp_fill(color, x, y, w, h);
        return;
    }
    for (int row = 0; row < h; row++)
    {
        int inset = 0;
        int d = -1;
        if (row < radius)
            d = radius - row;
        else if (row >= h - radius)
            d = radius - (h - 1 - row);
        if (d >= 0)
            inset = radius - ui_isqrt(radius * radius - d * d);
        if (w - 2 * inset > 0)
            bmp_fill(color, x + inset, y + row, w - 2 * inset, 1);
    }
}

void ui_recolor_round_rect(uint8_t old_color, uint8_t new_color,
                           int x, int y, int w, int h, int radius)
{
    if (old_color == new_color || w <= 0 || h <= 0)
        return;
    if (radius < 0)
        radius = 0;
    if (radius > w / 2)
        radius = w / 2;
    if (radius > h / 2)
        radius = h / 2;
    uint8_t *v = bmp_vram();
    if (!v)
        return;
    for (int row = 0; row < h; row++)
    {
        int inset = 0;
        int d = -1;
        if (row < radius)
            d = radius - row;
        else if (row >= h - radius)
            d = radius - (h - 1 - row);
        if (d >= 0)
            inset = radius - ui_isqrt(radius * radius - d * d);
        int dy = y + row;
        if (dy < 0 || dy >= 480)
            continue;
        int x0 = x + inset;
        int x1 = x + w - inset;
        if (x0 < 0) x0 = 0;
        if (x1 > 720) x1 = 720;
        for (int xx = x0; xx < x1; xx++)
        {
            if (v[xx + dy * BMPPITCH] == old_color)
                v[xx + dy * BMPPITCH] = new_color;
        }
    }
}

void ui_round_rect(uint8_t fill, uint8_t border, int x, int y, int w, int h,
                   int radius, int thickness)
{
    if (w <= 0 || h <= 0)
        return;
    ui_fill_round_rect(border, x, y, w, h, radius);
    if (thickness > 0 && w > 2 * thickness && h > 2 * thickness)
        ui_fill_round_rect(fill, x + thickness, y + thickness,
                           w - 2 * thickness, h - 2 * thickness,
                           radius - thickness);
}

void ui_fill_ellipse(uint8_t color, int cx, int cy, int rx, int ry)
{
    if (rx <= 0 || ry <= 0)
        return;
    for (int dy = -ry; dy <= ry; dy++)
    {
        int v = ry * ry - dy * dy;
        if (v < 0)
            continue;
        int half = (rx * ui_isqrt(v)) / ry;
        if (half > 0)
            bmp_fill(color, cx - half, cy + dy, half * 2 + 1, 1);
    }
}

void ui_fill_pill(uint8_t color, int x, int y, int w, int h)
{
    ui_fill_round_rect(color, x, y, w, h, h / 2);
}
