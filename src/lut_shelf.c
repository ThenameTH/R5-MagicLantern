/*
 * EOS R5 LUT Shelf.
 *
 * Each entry in R5LUTS is a UserDef1 (Custom Picture Style) blob.  This
 * screen only browses them; SET is the first thing that writes the 83,036 B
 * blob to PROP_PC_FLAVOR1_PARAM.  Canon's built-in Picture Styles are left
 * alone: the working slot is UserDef1, and the seven factory styles keep
 * their normal meaning.
 *
 * The visual assets under ML/LUTS are pre-rendered indexed sprites with their
 * own palettes.  Main sprite colours live in palette entries 81..160, the
 * two neighbour thumbs in 161..200 and 201..240; the dark UI chrome uses
 * 241..254.  Text is drawn with the 24 px UI and 48 px display RBF fonts.
 */

#include "dryos.h"
#include "bmp.h"
#include "fio-ml.h"
#include "gui-common.h"
#include "menu.h"
#include "notify_box.h"
#include "property.h"
#include "rbf_font.h"
#include "tasks.h"
#include "ui_draw.h"
#include "lut_shelf.h"

#include <stdio.h>
#include <string.h>

#define LUT_MAX_ITEMS       64
#define LUT_NCATS           5
#define LUT_MAIN_BUF_SIZE   70000u
#define LUT_THUMB_BUF_SIZE  20000u
#define LUT_BLOB_BUF_SIZE   83968u

#define LUT_MAIN_BASE       81
#define LUT_LEFT_BASE       161
#define LUT_RIGHT_BASE      201
#define LUT_MAIN_COLORS     80
#define LUT_THUMB_COLORS    40

#define LUT_MAIN_MAX_W      400
#define LUT_MAIN_MAX_H      260
#define LUT_THUMB_MAX_W     220
#define LUT_THUMB_MAX_H     160

#define LUT_SHELF_TXT       "ML/LUTS/SHELF.TXT"
/* Build art paths without printf: Canon's vsnprintf() turned a "%c"
 * conversion into a run of that character ("ML/LUTS/ART/03TTTT..."). */
#define LUT_ART_DIR         "ML/LUTS/ART/"
/* LUTW always used the SD card explicitly (B:); keep that so the library is
 * found even when the camera's shooting card is the CF slot. */
#define LUT_BLOB_FMT        "B:/R5LUTS/BLOB/LUT%02d.BIN"
#define LUT_ACTIVE_TXT      "B:/R5LUTS/ACTIVE.TXT"

#define LUT_PROP_FLAVOR     0x04010001u  /* PROP_PC_FLAVOR1_PARAM */
#define LUT_PROP_FLAVOR_APPLY 0x04010000u
#define LUT_STYLE_STANDARD  0x81u
#define LUT_STYLE_USER1     0x21u

/* Wait for Canon's startup work and the card mount to settle before
 * restoring the saved LUT.  The restore task is low priority and runs once. */
#define LUT_RESTORE_DELAY_MS 2500u

#define LUT_CAT_COLOUR      0
#define LUT_CAT_SLIDE       1
#define LUT_CAT_BW          2
#define LUT_CAT_CINE        3
#define LUT_CAT_DIGITAL     4

struct lut_item
{
    uint8_t id;
    char menu[48];
    char title[44];
    char brand[24];
    char iso[8];
    char process[16];
    char cat;
    char art;
    char desc[80];
};

static struct lut_item lut_items[LUT_MAX_ITEMS];
static int lut_item_count;
static uint8_t lut_cat_items[LUT_NCATS][LUT_MAX_ITEMS];
static uint8_t lut_cat_count[LUT_NCATS];

static const char *const lut_cat_labels[LUT_NCATS] =
{
    "彩色", "反转", "黑白", "电影", "数码"
};

static const uint32_t lut_bg_rgb[8] =
{
    /* Obsidian Amber: warm graphite rather than the old blue-black. */
    0x090909u, 0x0A0908u, 0x0D0B0Au, 0x100E0Cu,
    0x14110Fu, 0x181410u, 0x1D1712u, 0x231B13u
};

struct lut_sprite
{
    int kind;
    int w;
    int h;
    int ncolors;
    const uint8_t *palette;   /* 3 bytes per colour, RGB */
    const uint8_t *pixels;    /* 0xFF = transparent, otherwise palette index */
};

static uint8_t lut_main_buf[LUT_MAIN_BUF_SIZE] __attribute__((aligned(32)));
static uint8_t lut_left_buf[LUT_THUMB_BUF_SIZE] __attribute__((aligned(32)));
static uint8_t lut_right_buf[LUT_THUMB_BUF_SIZE] __attribute__((aligned(32)));
static uint8_t lut_blob_buf[LUT_BLOB_BUF_SIZE] __attribute__((aligned(32)));
/* Small DMA staging buffer: FIO_ReadFile() would otherwise allocate an 8 KiB
 * temporary with fio_malloc() for every cached destination, which can fail
 * late in a session.  Reading through the uncached alias keeps the staged
 * path allocation-free. */
static uint8_t lut_io_stage[8192] __attribute__((aligned(32)));

static struct lut_sprite lut_main_sprite;
static struct lut_sprite lut_left_sprite;
static struct lut_sprite lut_right_sprite;
static int lut_loaded_main_id = -1;
static int lut_loaded_left_id = -1;
static int lut_loaded_right_id = -1;

static int lut_open;
static int lut_started;
static int lut_cat = LUT_CAT_COLOUR;
static int lut_cat_pos[LUT_NCATS];
static int lut_loaded_id;
static int lut_applying;
static int lut_error;
static char lut_status[48];
static uint32_t lut_status_time;

static void lut_log_failure(const char *what, const char *path,
                            size_t got, size_t want)
{
    char line[256];
    int len = snprintf(line, sizeof(line),
                       "LUT %s failed: %s read=%d/%d items=%d\n",
                       what, path, (int)got, (int)want, lut_item_count);
    if (len <= 0)
        return;
    FILE *f = FIO_CreateFile("ML/LOGS/LUT.TXT");
    if (!f)
        return;
    FIO_WriteFile(f, line, (size_t)len);
    FIO_CloseFile(f);
}

static size_t lut_read_staged(const char *path, void *dst, size_t size)
{
    FILE *f = FIO_OpenFile(path, O_RDONLY | O_SYNC);
    if (!f)
        return (size_t)-1;
    uint8_t *stage = (uint8_t *)((uintptr_t)lut_io_stage | 0x40000000u);
    size_t done = 0;
    while (done < size)
    {
        size_t want = size - done;
        if (want > sizeof(lut_io_stage))
            want = sizeof(lut_io_stage);
        int r = FIO_ReadFile(f, stage, want);
        if (r <= 0)
        {
            if (done == 0)
                done = (size_t)-1;
            break;
        }
        if ((size_t)r > want)
            r = (int)want;
        memcpy((uint8_t *)dst + done, stage, (size_t)r);
        done += (size_t)r;
        if ((size_t)r < want)
            break;
    }
    FIO_CloseFile(f);
    return done;
}

static int lut_cat_index(char c)
{
    switch (c)
    {
        case 'C': return LUT_CAT_COLOUR;
        case 'S': return LUT_CAT_SLIDE;
        case 'B': return LUT_CAT_BW;
        case 'N': return LUT_CAT_CINE;
        case 'D': return LUT_CAT_DIGITAL;
        default:  return -1;
    }
}

static int lut_find_item(int id)
{
    for (int i = 0; i < lut_item_count; i++)
        if (lut_items[i].id == id)
            return i;
    return -1;
}

static void lut_copy_field(char *dst, size_t size, const char *src)
{
    if (!size)
        return;
    if (!src)
        src = "";
    while (*src == ' ' || *src == '\t')
        src++;
    size_t n = strlen(src);
    while (n && (src[n - 1] == '\r' || src[n - 1] == '\n' ||
                 src[n - 1] == ' ' || src[n - 1] == '\t'))
        n--;
    if (n >= size)
        n = size - 1;
    memcpy(dst, src, n);
    dst[n] = 0;
}

static void lut_art_path(char *path, size_t size, int id, char which)
{
    const char *prefix = LUT_ART_DIR;
    size_t n = strlen(prefix);
    if (size < n + 7)
        return;
    memcpy(path, prefix, n);
    path[n++] = (char)('0' + (id / 10) % 10);
    path[n++] = (char)('0' + (id % 10));
    path[n++] = which;
    path[n++] = '.';
    path[n++] = 'B';
    path[n++] = 'I';
    path[n++] = 'N';
    path[n] = 0;
}

static void lut_set_field(char **line, char **out)
{
    char *p = *line;
    if (!p)
    {
        *out = "";
        return;
    }
    char *bar = strchr(p, '|');
    if (bar)
    {
        *bar = 0;
        *line = bar + 1;
    }
    else
    {
        *line = p + strlen(p);
    }
    *out = p;
}

static void lut_parse_library(void)
{
    static char text[8192];
    size_t n = lut_read_staged(LUT_SHELF_TXT, text, sizeof(text) - 1);
    lut_item_count = 0;
    memset(lut_cat_count, 0, sizeof(lut_cat_count));
    memset(lut_cat_pos, 0, sizeof(lut_cat_pos));
    lut_error = 0;
    if (n == (size_t)-1 || n < 8)
    {
        lut_error = 1;
        lut_log_failure("SHELF", LUT_SHELF_TXT, n, 8);
        return;
    }
    text[n] = 0;
    char *line = text;
    while (*line && lut_item_count < LUT_MAX_ITEMS)
    {
        char *eol = strchr(line, '\n');
        if (eol)
            *eol = 0;
        if (*line && *line != '#' && *line != '\r')
        {
            char *fields[9];
            char *p = line;
            for (int i = 0; i < 9; i++)
                lut_set_field(&p, &fields[i]);
            if (fields[0][0])
            {
                struct lut_item *it = &lut_items[lut_item_count];
                memset(it, 0, sizeof(*it));
                int id = 0;
                for (const char *ip = fields[0]; *ip >= '0' && *ip <= '9'; ip++)
                    id = id * 10 + (*ip - '0');
                it->id = (uint8_t)id;
                lut_copy_field(it->menu, sizeof(it->menu), fields[1]);
                lut_copy_field(it->title, sizeof(it->title), fields[2]);
                lut_copy_field(it->brand, sizeof(it->brand), fields[3]);
                lut_copy_field(it->iso, sizeof(it->iso), fields[4]);
                lut_copy_field(it->process, sizeof(it->process), fields[5]);
                char tmp[4];
                lut_copy_field(tmp, sizeof(tmp), fields[6]);
                it->cat = tmp[0];
                lut_copy_field(tmp, sizeof(tmp), fields[7]);
                it->art = tmp[0];
                lut_copy_field(it->desc, sizeof(it->desc), fields[8]);
                int ci = lut_cat_index(it->cat);
                if (ci >= 0 && lut_cat_count[ci] < LUT_MAX_ITEMS)
                {
                    lut_cat_items[ci][lut_cat_count[ci]++] = (uint8_t)lut_item_count;
                    lut_item_count++;
                }
            }
        }
        if (!eol)
            break;
        line = eol + 1;
    }
    if (lut_item_count == 0)
        lut_error = 1;
}

static int lut_read_active_id(void)
{
    char text[16];
    size_t n = lut_read_staged(LUT_ACTIVE_TXT, text, sizeof(text) - 1);
    if (n == (size_t)-1 || n == 0)
        return 0;
    text[n] = 0;
    int id = 0;
    for (size_t i = 0; i < n && i < 8; i++)
    {
        if (text[i] >= '0' && text[i] <= '9')
            id = id * 10 + (text[i] - '0');
        else if (id)
            break;
    }
    return id;
}

static void lut_set_palette_entry(int entry, uint32_t rgb)
{
    indexed2rgb_set((uint8_t)entry, 0xFF000000u | (rgb & 0x00FFFFFFu));
}

static void lut_program_sprite_palette(const struct lut_sprite *s, int base)
{
    if (!s || !s->palette || s->ncolors <= 0)
        return;
    for (int i = 0; i < s->ncolors; i++)
    {
        uint32_t rgb = ((uint32_t)s->palette[i * 3] << 16) |
                       ((uint32_t)s->palette[i * 3 + 1] << 8) |
                       (uint32_t)s->palette[i * 3 + 2];
        lut_set_palette_entry(base + i, rgb);
    }
}

static void lut_ui_palette(void)
{
    for (int i = 0; i < 8; i++)
        lut_set_palette_entry(241 + i, lut_bg_rgb[i]);
    lut_set_palette_entry(249, 0x12100Du);  /* panel */
    lut_set_palette_entry(250, 0x423428u);  /* hairline / pill edge */
    lut_set_palette_entry(251, 0x82786Cu);  /* tertiary text */
    lut_set_palette_entry(252, 0xC4B9AAu);  /* secondary text */
    lut_set_palette_entry(253, 0xF6F0E7u);  /* primary text */
    lut_set_palette_entry(254, 0xF0912Bu);  /* amber accent */
}

static void lut_ui_palette_reset(void)
{
    for (int i = 81; i <= 254; i++)
        indexed2rgb_set((uint8_t)i, indexed2rgb_default((uint8_t)i));
}

static int lut_parse_sprite(uint8_t *buf, size_t bytes, int maxcolors,
                            int maxw, int maxh, struct lut_sprite *s)
{
    if (bytes < 14 || memcmp(buf, "LSPR", 4) != 0 || buf[4] != 1 || buf[5] != 0)
        return 0;
    int kind = buf[6];
    int nc = buf[7];
    int w = buf[8] | (buf[9] << 8);
    int h = buf[10] | (buf[11] << 8);
    if (kind > 1 || nc < 2 || nc > maxcolors || w < 2 || h < 2 ||
        w > maxw || h > maxh)
        return 0;
    size_t need = 14 + (size_t)nc * 3 + (size_t)w * h;
    if (bytes < need)
        return 0;
    s->kind = kind;
    s->w = w;
    s->h = h;
    s->ncolors = nc;
    s->palette = buf + 14;
    s->pixels = buf + 14 + nc * 3;
    return 1;
}

static int lut_load_sprite(int id, char which, uint8_t *buf, size_t bufsize,
                           int maxcolors, int maxw, int maxh,
                           struct lut_sprite *s, int palette_base)
{
    char path[64];
    lut_art_path(path, sizeof(path), id, which);
    size_t n = lut_read_staged(path, buf, bufsize);
    if (n == (size_t)-1 || !lut_parse_sprite(buf, n, maxcolors, maxw, maxh, s))
    {
        lut_log_failure("ART", path, n, bufsize);
        return 0;
    }
    lut_program_sprite_palette(s, palette_base);
    return 1;
}

static int lut_current_item_index(void)
{
    if (lut_cat < 0 || lut_cat >= LUT_NCATS)
        return -1;
    int n = lut_cat_count[lut_cat];
    if (!n)
        return -1;
    int pos = lut_cat_pos[lut_cat];
    if (pos < 0) pos = 0;
    if (pos >= n) pos = n - 1;
    lut_cat_pos[lut_cat] = pos;
    return lut_cat_items[lut_cat][pos];
}

static void lut_load_assets(void)
{
    int idx = lut_current_item_index();
    if (idx < 0)
    {
        lut_loaded_main_id = lut_loaded_left_id = lut_loaded_right_id = -1;
        return;
    }
    int n = lut_cat_count[lut_cat];
    int pos = lut_cat_pos[lut_cat];
    int id = lut_items[idx].id;
    int prev_idx = lut_cat_items[lut_cat][(pos + n - 1) % n];
    int next_idx = lut_cat_items[lut_cat][(pos + 1) % n];
    int prev_id = n > 1 ? lut_items[prev_idx].id : -1;
    int next_id = n > 1 ? lut_items[next_idx].id : -1;

    if (lut_loaded_main_id != id)
    {
        if (!lut_load_sprite(id, 'M', lut_main_buf, sizeof(lut_main_buf),
                             LUT_MAIN_COLORS, LUT_MAIN_MAX_W, LUT_MAIN_MAX_H,
                             &lut_main_sprite, LUT_MAIN_BASE))
            lut_loaded_main_id = -1;
        else
            lut_loaded_main_id = id;
    }
    if (lut_loaded_left_id != prev_id)
    {
        if (prev_id < 0 ||
            !lut_load_sprite(prev_id, 'T', lut_left_buf, sizeof(lut_left_buf),
                             LUT_THUMB_COLORS, LUT_THUMB_MAX_W, LUT_THUMB_MAX_H,
                             &lut_left_sprite, LUT_LEFT_BASE))
            lut_loaded_left_id = -1;
        else
            lut_loaded_left_id = prev_id;
    }
    if (lut_loaded_right_id != next_id)
    {
        if (next_id < 0 ||
            !lut_load_sprite(next_id, 'T', lut_right_buf, sizeof(lut_right_buf),
                             LUT_THUMB_COLORS, LUT_THUMB_MAX_W, LUT_THUMB_MAX_H,
                             &lut_right_sprite, LUT_RIGHT_BASE))
            lut_loaded_right_id = -1;
        else
            lut_loaded_right_id = next_id;
    }
}

static void lut_update_assets_for_position(int old_cat, int old_pos)
{
    (void)old_cat;
    (void)old_pos;
    lut_load_assets();
}

static int lut_has_cat(int cat)
{
    return cat >= 0 && cat < LUT_NCATS && lut_cat_count[cat] > 0;
}

static void lut_adjust_category(int dir)
{
    if (lut_item_count == 0)
        return;
    int old_cat = lut_cat;
    for (int i = 0; i < LUT_NCATS; i++)
    {
        lut_cat = (lut_cat + dir + LUT_NCATS) % LUT_NCATS;
        if (lut_has_cat(lut_cat))
            break;
    }
    if (lut_cat != old_cat)
    {
        lut_update_assets_for_position(old_cat, lut_cat_pos[old_cat]);
        lut_error = 0;
        lut_status[0] = 0;
        menu_redraw();
    }
}

static void lut_adjust_item(int dir)
{
    if (lut_item_count == 0)
        return;
    int n = lut_cat_count[lut_cat];
    if (n < 1)
        return;
    int old_pos = lut_cat_pos[lut_cat];
    lut_cat_pos[lut_cat] = (old_pos + dir + n) % n;
    lut_update_assets_for_position(lut_cat, old_pos);
    lut_error = 0;
    lut_status[0] = 0;
    menu_redraw();
}

static int lut_write_active(int id)
{
    char buf[8];
    snprintf(buf, sizeof(buf), "%02d\n", id);
    FILE *f = FIO_CreateFile(LUT_ACTIVE_TXT);
    if (!f)
        return 0;
    int n = FIO_WriteFile(f, buf, (size_t)strlen(buf));
    FIO_CloseFile(f);
    return n > 0;
}

extern void _prop_request_change(unsigned property, const void *addr, size_t len);
extern void sync_caches(void);

static int lut_apply_id(int id)
{
    if (id < 1 || id > 99)
        return 0;
    char path[64];
    snprintf(path, sizeof(path), LUT_BLOB_FMT, id);
    sync_caches();
    uint8_t *blob = (uint8_t *)((uintptr_t)lut_blob_buf | 0x40000000u);
    size_t n = read_file(path, blob, 83036u);
    if (n != 83036u)
        return 0;
    _prop_request_change(LUT_PROP_FLAVOR, blob, 83036u);
    uint32_t one = 1;
    _prop_request_change(LUT_PROP_FLAVOR_APPLY, &one, 4u);
    msleep(400);
    uint32_t standard = LUT_STYLE_STANDARD;
    _prop_request_change(PROP_PICTURE_STYLE, &standard, 4u);
    msleep(600);
    uint32_t user1 = LUT_STYLE_USER1;
    _prop_request_change(PROP_PICTURE_STYLE, &user1, 4u);
    msleep(120);
    lut_loaded_id = id;
    lut_write_active(id);
    return 1;
}

/*
 * Re-apply the LUT selected in the previous session.
 *
 * ACTIVE.TXT only records the selection; Canon does not keep ML's injected
 * UserDef1 LUT blob over a power cycle.  Restore it once after boot, but do
 * not race a user who has already opened the shelf or started another apply.
 */
static void lut_restore_task(void *unused)
{
    (void)unused;

    msleep(LUT_RESTORE_DELAY_MS);

    int id = 0;
    for (int attempt = 0; attempt < 4; attempt++)
    {
        id = lut_read_active_id();
        if (id > 0)
            break;
        msleep(300);
    }
    if (id <= 0 || lut_open)
        return;

    if (__atomic_exchange_n(&lut_applying, 1, __ATOMIC_ACQ_REL))
        return;

    int ok = 0;
    for (int attempt = 0; attempt < 3 && !ok; attempt++)
    {
        if (lut_open)
            break;
        ok = lut_apply_id(id);
        if (!ok)
            msleep(400);
    }

    __atomic_store_n(&lut_applying, 0, __ATOMIC_RELEASE);
    if (ok)
        menu_redraw();
}

TASK_CREATE("lut.restore", lut_restore_task, 0, 0x1f, 0x2000);

static void lut_shelf_apply_current(void)
{
    if (__atomic_exchange_n(&lut_applying, 1, __ATOMIC_ACQ_REL))
        return;
    int idx = lut_current_item_index();
    if (idx < 0)
    {
        __atomic_store_n(&lut_applying, 0, __ATOMIC_RELEASE);
        return;
    }
    int id = lut_items[idx].id;
    lut_error = 0;
    menu_redraw();
    msleep(40);
    int ok = lut_apply_id(id);
    __atomic_store_n(&lut_applying, 0, __ATOMIC_RELEASE);
    if (!ok)
    {
        snprintf(lut_status, sizeof(lut_status), "加载 %02d 失败", id);
        lut_status_time = get_ms_clock() + 2500;
    }
    else
    {
        snprintf(lut_status, sizeof(lut_status), "已应用 %s", lut_items[idx].title);
        lut_status_time = get_ms_clock() + 1800;
    }
    menu_redraw();
}

static void lut_draw_background(void)
{
    uint8_t *v = bmp_vram();
    if (!v)
        return;
    static const uint8_t bayer[4][4] = {
        { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
    };
    static uint8_t xterm[720];
    static uint8_t yterm[480];
    static uint8_t glowtab[201];
    for (int x = 0; x < 720; x++)
    {
        int dx = x - 360;
        int d = (dx * dx * 100) / (320 * 320);
        xterm[x] = (uint8_t)(d > 200 ? 200 : d);
    }
    for (int y = 0; y < 480; y++)
    {
        int dy = y - 210;
        int d = (dy * dy * 100) / (200 * 200);
        yterm[y] = (uint8_t)(d > 200 ? 200 : d);
    }
    for (int d = 0; d <= 200; d++)
        glowtab[d] = (uint8_t)(d < 85 ? (85 - d) * 48 / 85 : 0);
    for (int y = 0; y < 480; y++)
    {
        int by = (y * 112) / 479;
        uint8_t *row = v + y * BMPPITCH;
        int yt = yterm[y];
        for (int x = 0; x < 720; x++)
        {
            int dist = xterm[x] + yt;
            if (dist > 200)
                dist = 200;
            int level = by + glowtab[dist];
            int idx = level >> 4;
            int frac = level & 15;
            if (frac > bayer[y & 3][x & 3])
                idx++;
            if (idx < 0) idx = 0;
            if (idx > 7) idx = 7;
            row[x] = (uint8_t)(241 + idx);
        }
    }
}

/* Measure exactly the string we are about to draw through bmp_printf("%s").
 * bmp_string_width() translates its argument, while bmp_printf() only
 * translates the format string; using the raw RBF width avoids a mismatch
 * if an English LUT title happens to be a translation-pack key. */
static int lut_text_width(uint32_t fontspec, const char *text)
{
    return rbf_str_width((void*)font_dynamic[FONT_ID(fontspec)].bitmap, text);
}

static void lut_draw_text_centered(uint32_t fontspec, int cx, int y, const char *text)
{
    int w = lut_text_width(fontspec, text);
    bmp_printf(fontspec, cx - w / 2, y, "%s", text);
}

static void lut_draw_top_bar(int count)
{
    bmp_fill(241, 0, 0, 720, 50);
    bmp_fill(250, 0, 50, 720, 1);

    /* Back pill */
    ui_round_rect(249, 250, 12, 11, 86, 28, 14, 1);
    const char *back = "< 返回";
    int bw = lut_text_width(FONT_UI_24, back);
    bmp_printf(FONT(FONT_UI_24, 252, NO_BG_ERASE), 12 + (86 - bw) / 2, 12,
               "%s", back);

    /* Left-aligned title with the same amber mark as the menu. */
    ui_fill_pill(254, 122, 15, 3, 20);
    bmp_printf(FONT(FONT_UI_24, 253, NO_BG_ERASE), 133, 12, "LUT");

    /* Count at the right */
    char num[8];
    snprintf(num, sizeof(num), "%d", count);
    int nw = lut_text_width(FONT_UI_24, num);
    const char *suffix = " 个风格";
    int sw = lut_text_width(FONT_UI_24, suffix);
    int x = 702 - nw - sw;
    bmp_printf(FONT(FONT_UI_24, 254, NO_BG_ERASE), x, 12, "%s", num);
    bmp_printf(FONT(FONT_UI_24, 251, NO_BG_ERASE), x + nw, 12, "%s", suffix);
}

static void lut_draw_category_tabs(void)
{
    for (int i = 0; i < LUT_NCATS; i++)
    {
        int cx = 235 + i * 62;
        int active = i == lut_cat;
        uint32_t color = active ? 254 : 251;
        if (active)
            ui_round_rect(248, 250, cx - 28, 53, 56, 30, 15, 1);
        lut_draw_text_centered(FONT(FONT_UI_24, color, NO_BG_ERASE), cx, 55,
                               lut_cat_labels[i]);
    }
}

static void lut_blit_sprite(const struct lut_sprite *s, int x, int y, int palette_base)
{
    if (!s || !s->pixels || !s->w || !s->h)
        return;
    uint8_t *v = bmp_vram();
    if (!v)
        return;
    const uint8_t *p = s->pixels;
    for (int yy = 0; yy < s->h; yy++)
    {
        int dy = y + yy;
        if (dy < 0 || dy >= 480)
        {
            p += s->w;
            continue;
        }
        for (int xx = 0; xx < s->w; xx++)
        {
            uint8_t c = p[xx];
            if (c == 0xFF)
                continue;
            int dx = x + xx;
            if (dx < 0 || dx >= 720)
                continue;
            v[dx + dy * BMPPITCH] = (uint8_t)(palette_base + c);
        }
        p += s->w;
    }
}

static void lut_draw_shadow(int cx, int bottom, int rx)
{
    ui_fill_ellipse(241, cx, bottom - 3, rx, 7);
    ui_fill_ellipse(242, cx, bottom - 3, rx * 2 / 3, 4);
}

static void lut_draw_stage(int idx)
{
    int n = lut_cat_count[lut_cat];
    int pos = lut_cat_pos[lut_cat];
    int art = lut_items[idx].art;

    if (art == 'c')
    {
        /* Film sprites sit on a quiet inset stage, tying the shelf to the
         * Obsidian Amber menu card.  Digital swatches already are cards. */
        ui_round_rect(249, 250, 84, 88, 552, 228, 26, 1);
        if (n > 1 && lut_loaded_left_id >= 0)
        {
            int w = lut_left_sprite.w, h = lut_left_sprite.h;
            int x = 360 - 160 - w / 2;
            int y = 308 - h;
            lut_draw_shadow(360 - 160, 308, w / 2 + 8);
            lut_blit_sprite(&lut_left_sprite, x, y, LUT_LEFT_BASE);
        }
        if (n > 1 && lut_loaded_right_id >= 0)
        {
            int w = lut_right_sprite.w, h = lut_right_sprite.h;
            int x = 360 + 160 - w / 2;
            int y = 308 - h;
            lut_draw_shadow(360 + 160, 308, w / 2 + 8);
            lut_blit_sprite(&lut_right_sprite, x, y, LUT_RIGHT_BASE);
        }
        if (lut_loaded_main_id >= 0)
        {
            int w = lut_main_sprite.w, h = lut_main_sprite.h;
            int x = 360 - w / 2;
            int y = 312 - h;
            lut_draw_shadow(360, 312, w / 2 + 16);
            lut_blit_sprite(&lut_main_sprite, x, y, LUT_MAIN_BASE);
        }
    }
    else
    {
        if (n > 1 && lut_loaded_left_id >= 0)
        {
            int w = lut_left_sprite.w, h = lut_left_sprite.h;
            int x = 360 - 228 - w / 2;
            int y = 212 - h / 2;
            ui_fill_round_rect(241, x + 8, y + 10, w - 16, h - 4, 18);
            lut_blit_sprite(&lut_left_sprite, x, y, LUT_LEFT_BASE);
        }
        if (n > 1 && lut_loaded_right_id >= 0)
        {
            int w = lut_right_sprite.w, h = lut_right_sprite.h;
            int x = 360 + 228 - w / 2;
            int y = 212 - h / 2;
            ui_fill_round_rect(241, x + 8, y + 10, w - 16, h - 4, 18);
            lut_blit_sprite(&lut_right_sprite, x, y, LUT_RIGHT_BASE);
        }
        if (lut_loaded_main_id >= 0)
        {
            int w = lut_main_sprite.w, h = lut_main_sprite.h;
            int x = 360 - w / 2;
            int y = 206 - h / 2;
            ui_fill_round_rect(241, x + 10, y + 14, w - 20, h - 6, 28);
            lut_blit_sprite(&lut_main_sprite, x, y, LUT_MAIN_BASE);
        }
    }
    (void) pos;
}

static int lut_item_in_cat_pos(int idx, int *out_pos)
{
    for (int p = 0; p < lut_cat_count[lut_cat]; p++)
    {
        if (lut_cat_items[lut_cat][p] == idx)
        {
            if (out_pos) *out_pos = p;
            return 1;
        }
    }
    return 0;
}

static void lut_draw_dots(void)
{
    int n = lut_cat_count[lut_cat];
    if (n < 1)
        return;
    int spacing = n > 15 ? 14 : 16;
    int x0 = 360 - (n - 1) * spacing / 2;
    int pos = lut_cat_pos[lut_cat];
    for (int i = 0; i < n; i++)
    {
        int cx = x0 + i * spacing;
        if (i == pos)
            ui_fill_pill(254, cx - 6, 325, 12, 4);
        else
            ui_fill_ellipse(250, cx, 327, 2, 2);
    }
}

static void lut_draw_pills(const struct lut_item *it, int y)
{
    char label1[24];
    char label2[24];
    const char *label3;
    if (it->art == 'c')
    {
        if (it->iso[0] && strcmp(it->iso, "-") != 0)
            snprintf(label1, sizeof(label1), "ISO %s", it->iso);
        else
            snprintf(label1, sizeof(label1), "ISO -");
        snprintf(label2, sizeof(label2), "%s", it->process[0] ? it->process : "-");
        label3 = "36 EXP";
    }
    else
    {
        snprintf(label1, sizeof(label1), "DIGITAL");
        snprintf(label2, sizeof(label2), "3D LUT");
        label3 = "UserDef1";
    }
    const char *labels[3] = { label1, label2, label3 };
    int widths[3];
    int total = 0;
    for (int i = 0; i < 3; i++)
    {
        widths[i] = lut_text_width(FONT_UI_24, labels[i]) + 26;
        total += widths[i] + (i ? 8 : 0);
    }
    int x = 360 - total / 2;
    for (int i = 0; i < 3; i++)
    {
        ui_round_rect(249, 250, x, y, widths[i], 28, 14, 1);
        int tw = lut_text_width(FONT_UI_24, labels[i]);
        bmp_printf(FONT(FONT_UI_24, 252, NO_BG_ERASE),
                   x + (widths[i] - tw) / 2, y + 2, "%s", labels[i]);
        x += widths[i] + 8;
    }
}

static void lut_draw_hints(void)
{
    bmp_fill(241, 0, 448, 720, 32);
    bmp_fill(250, 0, 448, 720, 1);
    const char *arrows = "< >";
    int aw = lut_text_width(FONT_UI_24, arrows);
    bmp_printf(FONT(FONT_UI_24, 254, NO_BG_ERASE), 20, 452, "%s", arrows);
    bmp_printf(FONT(FONT_UI_24, 251, NO_BG_ERASE), 20 + aw + 4, 452,
               "%s", "左右滑动");
    lut_draw_text_centered(FONT(FONT_UI_24, 252, NO_BG_ERASE), 360, 452,
                           "轻点中央卡片应用");
    const char *right = "Q 返回";
    int rw = lut_text_width(FONT_UI_24, right);
    int qw = lut_text_width(FONT_UI_24, "Q");
    bmp_printf(FONT(FONT_UI_24, 254, NO_BG_ERASE), 702 - rw, 452,
               "%s", "Q");
    bmp_printf(FONT(FONT_UI_24, 251, NO_BG_ERASE), 702 - rw + qw, 452,
               "%s", " 返回");
}

static void lut_draw_error(void)
{
    lut_draw_text_centered(FONT(FONT_UI_24, 254, NO_BG_ERASE), 360, 190,
                           "未找到 LUT 资源");
    lut_draw_text_centered(FONT(FONT_UI_24, 252, NO_BG_ERASE), 360, 220,
                           "请安装 ML/LUTS 资源");
}

void lut_shelf_draw(void)
{
    bmp_on();
    lut_ui_palette();
    /* lut_ui_palette_reset() zeroes the borrowed range when the shelf is
     * closed.  Re-program the cached sprites on every frame so reopening the
     * shelf (or returning to the same item) never turns the art transparent. */
    if (lut_loaded_main_id >= 0)
        lut_program_sprite_palette(&lut_main_sprite, LUT_MAIN_BASE);
    if (lut_loaded_left_id >= 0)
        lut_program_sprite_palette(&lut_left_sprite, LUT_LEFT_BASE);
    if (lut_loaded_right_id >= 0)
        lut_program_sprite_palette(&lut_right_sprite, LUT_RIGHT_BASE);
    lut_draw_background();
    lut_draw_top_bar(lut_item_count);
    lut_draw_category_tabs();

    if (lut_error || lut_item_count == 0)
    {
        lut_draw_error();
        lut_draw_hints();
        ml_refresh_display_needed = 1;
        return;
    }

    int idx = lut_current_item_index();
    if (idx < 0)
    {
        lut_draw_error();
        lut_draw_hints();
        ml_refresh_display_needed = 1;
        return;
    }

    if (lut_loaded_main_id != lut_items[idx].id)
        lut_load_assets();

    if (lut_loaded_main_id < 0)
    {
        lut_draw_error();
        lut_draw_hints();
        ml_refresh_display_needed = 1;
        return;
    }

    lut_draw_stage(idx);
    lut_draw_dots();

    const struct lut_item *it = &lut_items[idx];
    int active = lut_loaded_id && lut_loaded_id == it->id;
    int bw = lut_text_width(FONT_UI_24, it->brand);
    int bx = 360 - bw / 2;
    if (active)
    {
        ui_fill_ellipse(254, bx - 10, 336, 3, 3);
        bx += 8;
    }
    bmp_printf(FONT(FONT_UI_24, active ? 254 : 252, NO_BG_ERASE), bx, 324,
               "%s", it->brand);

    lut_draw_text_centered(FONT(FONT_UI_48, 253, NO_BG_ERASE), 360, 340,
                           it->title);
    lut_draw_text_centered(FONT(FONT_UI_24, 252, NO_BG_ERASE), 360, 395,
                           it->desc);
    lut_draw_pills(it, 420);

    if (lut_applying)
    {
        uint32_t fg = 254;
        ui_round_rect(249, fg, 280, 282, 160, 34, 17, 1);
        lut_draw_text_centered(FONT(FONT_UI_24, fg, NO_BG_ERASE), 360, 287,
                               "正在应用");
    }
    else if (lut_status[0] && (int32_t)(lut_status_time - get_ms_clock()) > 0)
    {
        int sw = lut_text_width(FONT_UI_24, lut_status) + 30;
        ui_round_rect(249, 250, 360 - sw / 2, 282, sw, 34, 17, 1);
        lut_draw_text_centered(FONT(FONT_UI_24, 254, NO_BG_ERASE), 360, 287,
                               lut_status);
    }

    lut_draw_hints();
    ml_refresh_display_needed = 1;
}

static void lut_shelf_init_menu(void)
{
    lut_cat = LUT_CAT_COLOUR;
    memset(lut_cat_pos, 0, sizeof(lut_cat_pos));
    lut_parse_library();
}

void lut_shelf_open(void)
{
    if (lut_open)
        return;
    if (!lut_item_count)
        lut_parse_library();
    if (!lut_started)
    {
        lut_started = 1;
        int id = lut_read_active_id();
        int idx = lut_find_item(id);
        if (idx >= 0)
        {
            int ci = lut_cat_index(lut_items[idx].cat);
            int pos = 0;
            if (ci >= 0 && lut_item_in_cat_pos(idx, &pos))
            {
                lut_cat = ci;
                lut_cat_pos[ci] = pos;
            }
        }
    }
    if (!lut_has_cat(lut_cat))
    {
        for (int i = 0; i < LUT_NCATS; i++)
        {
            if (lut_has_cat(i))
            {
                lut_cat = i;
                break;
            }
        }
    }
    if (lut_cat_count[lut_cat] > 0)
    {
        int n = lut_cat_count[lut_cat];
        if (lut_cat_pos[lut_cat] >= n) lut_cat_pos[lut_cat] = n - 1;
        if (lut_cat_pos[lut_cat] < 0) lut_cat_pos[lut_cat] = 0;
    }
    lut_open = 1;
    lut_status[0] = 0;
    lut_load_assets();
    menu_redraw();
}

void lut_shelf_shutdown(void)
{
    if (!lut_open)
        return;
    lut_open = 0;
    lut_ui_palette_reset();
}

void lut_shelf_close(void)
{
    if (!lut_open)
        return;
    lut_shelf_shutdown();
    menu_redraw();
}

int lut_shelf_is_open(void)
{
    return lut_open;
}

int lut_shelf_loaded_id(void)
{
    return lut_loaded_id;
}

const char *lut_shelf_loaded_title(void)
{
    int idx = lut_find_item(lut_loaded_id);
    return idx >= 0 ? lut_items[idx].title : 0;
}

static void lut_fake_key(int press, int unpress)
{
    fake_simple_button(press);
    if (unpress)
        fake_simple_button(unpress);
}

int lut_shelf_key(int key)
{
    if (!lut_open)
        return 0;
    switch (key)
    {
        case BGMT_PRESS_LEFT:
        case BGMT_WHEEL_LEFT:
            lut_adjust_item(-1);
            return 1;
        case BGMT_PRESS_RIGHT:
        case BGMT_WHEEL_RIGHT:
            lut_adjust_item(1);
            return 1;
        case BGMT_PRESS_UP:
        case BGMT_WHEEL_UP:
            lut_adjust_category(-1);
            return 1;
        case BGMT_PRESS_DOWN:
        case BGMT_WHEEL_DOWN:
            lut_adjust_category(1);
            return 1;
        case BGMT_PRESS_SET:
            lut_shelf_apply_current();
            return 1;
        case BGMT_Q:
            lut_shelf_close();
            return 1;
        case BGMT_MENU:
        case BGMT_PRESS_HALFSHUTTER:
            lut_shelf_shutdown();
            return 0;
        default:
            return 1;
    }
}

/* ---- touch ------------------------------------------------------------- */

static int lut_touch_down;
static int32_t lut_touch_x0, lut_touch_y0, lut_touch_x, lut_touch_y;

static void lut_touch_handle_tap(int mx, int my)
{
    if (my < 50)
    {
        if (mx < 120)
            lut_fake_key(BGMT_Q, BGMT_UNPRESS_Q);
        return;
    }
    if (my < 84)
    {
        for (int i = 0; i < LUT_NCATS; i++)
        {
            int cx = 235 + i * 62;
            if (mx >= cx - 30 && mx <= cx + 30)
            {
                int target = i;
                if (!lut_has_cat(target))
                    return;
                int current = lut_cat;
                if (current != target)
                {
                    int fwd = (target - current + LUT_NCATS) % LUT_NCATS;
                    int back = (current - target + LUT_NCATS) % LUT_NCATS;
                    if (fwd <= back)
                    {
                        for (int k = 0; k < fwd; k++)
                            lut_fake_key(BGMT_PRESS_DOWN, BGMT_UNPRESS_UDLR);
                    }
                    else
                    {
                        for (int k = 0; k < back; k++)
                            lut_fake_key(BGMT_PRESS_UP, BGMT_UNPRESS_UDLR);
                    }
                }
                return;
            }
        }
        return;
    }
    if (my >= 322 && my <= 338)
    {
        int n = lut_cat_count[lut_cat];
        if (n > 1)
        {
            int spacing = n > 15 ? 14 : 16;
            int x0 = 360 - (n - 1) * spacing / 2;
            for (int i = 0; i < n; i++)
            {
                int cx = x0 + i * spacing;
                if (mx >= cx - 8 && mx <= cx + 8)
                {
                    int steps = i - lut_cat_pos[lut_cat];
                    if (steps > 0)
                    {
                        for (int k = 0; k < steps; k++)
                            lut_fake_key(BGMT_PRESS_RIGHT, BGMT_UNPRESS_UDLR);
                    }
                    else
                    {
                        for (int k = 0; k < -steps; k++)
                            lut_fake_key(BGMT_PRESS_LEFT, BGMT_UNPRESS_UDLR);
                    }
                    return;
                }
            }
        }
        return;
    }
    if (my >= 84 && my < 320)
    {
        int n = lut_cat_count[lut_cat];
        int idx = lut_current_item_index();
        if (idx < 0)
            return;
        int art = lut_items[idx].art;
        if (art == 'c')
        {
            if (n > 1 && lut_loaded_left_id >= 0)
            {
                int w = lut_left_sprite.w, h = lut_left_sprite.h;
                if (mx >= 360 - 160 - w / 2 && mx <= 360 - 160 + w / 2 &&
                    my >= 308 - h && my <= 308)
                {
                    lut_fake_key(BGMT_PRESS_LEFT, BGMT_UNPRESS_UDLR);
                    return;
                }
            }
            if (n > 1 && lut_loaded_right_id >= 0)
            {
                int w = lut_right_sprite.w, h = lut_right_sprite.h;
                if (mx >= 360 + 160 - w / 2 && mx <= 360 + 160 + w / 2 &&
                    my >= 308 - h && my <= 308)
                {
                    lut_fake_key(BGMT_PRESS_RIGHT, BGMT_UNPRESS_UDLR);
                    return;
                }
            }
            if (lut_loaded_main_id >= 0)
            {
                int w = lut_main_sprite.w, h = lut_main_sprite.h;
                if (mx >= 360 - w / 2 && mx <= 360 + w / 2 &&
                    my >= 312 - h && my <= 312)
                {
                    lut_fake_key(BGMT_PRESS_SET, BGMT_UNPRESS_SET);
                    return;
                }
            }
        }
        else
        {
            /* The wide swatch card overlaps its neighbours: the centre card
             * wins the overlap so a tap near its edge still applies it. */
            if (lut_loaded_main_id >= 0)
            {
                int w = lut_main_sprite.w, h = lut_main_sprite.h;
                if (mx >= 360 - w / 2 && mx <= 360 + w / 2 &&
                    my >= 206 - h / 2 && my <= 206 + h / 2)
                {
                    lut_fake_key(BGMT_PRESS_SET, BGMT_UNPRESS_SET);
                    return;
                }
            }
            if (n > 1 && lut_loaded_left_id >= 0)
            {
                int w = lut_left_sprite.w, h = lut_left_sprite.h;
                if (mx >= 360 - 228 - w / 2 && mx <= 360 - 228 + w / 2 &&
                    my >= 212 - h / 2 && my <= 212 + h / 2)
                {
                    lut_fake_key(BGMT_PRESS_LEFT, BGMT_UNPRESS_UDLR);
                    return;
                }
            }
            if (n > 1 && lut_loaded_right_id >= 0)
            {
                int w = lut_right_sprite.w, h = lut_right_sprite.h;
                if (mx >= 360 + 228 - w / 2 && mx <= 360 + 228 + w / 2 &&
                    my >= 212 - h / 2 && my <= 212 + h / 2)
                {
                    lut_fake_key(BGMT_PRESS_RIGHT, BGMT_UNPRESS_UDLR);
                    return;
                }
            }
        }
        return;
    }
    if (my >= 448 && mx >= 610)
    {
        /* The bottom-right "Q 返回" hint is also a touch target. */
        lut_fake_key(BGMT_Q, BGMT_UNPRESS_Q);
        return;
    }
    if (my >= 336)
        lut_fake_key(BGMT_PRESS_SET, BGMT_UNPRESS_SET);
}

void lut_shelf_touch_event(uint32_t x, uint32_t y, uint32_t touch, uint32_t id)
{
    if (!lut_open || id != 0)
        return;
    int mx = (int)(x * 720u / 1024u);
    int my = (int)(y * 480u / 682u);
    if (touch)
    {
        if (!lut_touch_down)
        {
            lut_touch_down = 1;
            lut_touch_x0 = mx;
            lut_touch_y0 = my;
        }
        lut_touch_x = mx;
        lut_touch_y = my;
        return;
    }
    if (!lut_touch_down)
        return;
    lut_touch_x = mx;
    lut_touch_y = my;
    int dx = lut_touch_x - lut_touch_x0;
    int dy = lut_touch_y - lut_touch_y0;
    int adx = dx < 0 ? -dx : dx;
    int ady = dy < 0 ? -dy : dy;
    lut_touch_down = 0;
    if (adx < 36 && ady < 36)
    {
        lut_touch_handle_tap(lut_touch_x0, lut_touch_y0);
        return;
    }
    if (adx >= ady)
    {
        /* Swiping the shelf left reveals the next LUT to the right. */
        lut_fake_key(dx < 0 ? BGMT_PRESS_RIGHT : BGMT_PRESS_LEFT,
                     BGMT_UNPRESS_UDLR);
    }
    else
    {
        lut_fake_key(dy < 0 ? BGMT_PRESS_DOWN : BGMT_PRESS_UP,
                     BGMT_UNPRESS_UDLR);
    }
}

/* ---- ML menu entries ---------------------------------------------------- */

static void lut_menu_update(struct menu_entry *entry, struct menu_display_info *info)
{
    (void)entry;
    const char *title = lut_shelf_loaded_title();
    if (title)
        MENU_SET_VALUE("使用中 %s", title);
    else
        MENU_SET_VALUE("选择 LUT");
}

static void lut_menu_open(void *priv, int delta)
{
    (void)priv;
    (void)delta;
    lut_shelf_open();
}

static void lut_menu_disable(void *priv, int delta)
{
    (void)priv;
    (void)delta;
    uint32_t standard = LUT_STYLE_STANDARD;
    _prop_request_change(PROP_PICTURE_STYLE, &standard, 4u);
    lut_loaded_id = 0;
    lut_write_active(0);
    menu_redraw();
}

static struct menu_entry lut_menu_entries[] =
{
    {
        .name = "LUT 胶片库",
        .select = lut_menu_open,
        .update = lut_menu_update,
        .help = "左右滑动浏览胶片 LUT，轻点中央卡片应用。",
    },
    {
        .name = "恢复 Canon 标准色彩",
        .select = lut_menu_disable,
        .help = "切回 Canon 标准 Picture Style，不使用自定义 LUT。",
    },
};

static void lut_shelf_init(void *unused)
{
    (void)unused;
    lut_shelf_init_menu();
    menu_add("LUT", lut_menu_entries, COUNT(lut_menu_entries));
}

INIT_FUNC("lut.shelf", lut_shelf_init);
