#ifndef _lut_shelf_h_
#define _lut_shelf_h_

#include <stdint.h>

void lut_shelf_open(void);
void lut_shelf_close(void);
void lut_shelf_shutdown(void);
int  lut_shelf_is_open(void);
void lut_shelf_draw(void);
int  lut_shelf_key(int key);
void lut_shelf_touch_event(uint32_t x, uint32_t y, uint32_t touch, uint32_t id);

/* 0 when no LUT is loaded in this session, otherwise the library item id. */
int  lut_shelf_loaded_id(void);
const char *lut_shelf_loaded_title(void);

#endif
