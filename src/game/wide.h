/* wide.h - a wider view of the playfield (see wide.c). */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WIDE_MAX 640 /* the widest view, in the game's pixels (320 is the game's own) */

/* the width of the view in the game's pixels; 320 or less: the game's own view */
void wide_set_width(int w);
int wide_width(void);

/* the wide picture that stands for screen page `page` (0..3), when it has one: returns its number of rows
 * (the playfield's; the rows below are the game's status strip) and gives its pixels (row stride WIDE_MAX), its
 * width and the column at which the game's own 320 columns lie in it; 0 when the page shows something else */
int wide_page(int page, const uint8_t **rows, int *w, int *x);
/* the game's pointer, while the game draws it: where it is now (in the game's own 320 columns, the motion the
 * game has not taken in yet included) and its picture (16 x 14, 16 a row, 0x80: clear); else 0 */
int wide_pointer(int page, int *x, int *y, const uint8_t **pic);

#ifdef __cplusplus
}
#endif
