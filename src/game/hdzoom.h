/* hdzoom.h - the zoomed-out view of the playfield at a higher resolution (see hdzoom.c). */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HDZOOM_MAX 6 /* the largest K */

/* K, the game pixels' size in the dense picture (2..HDZOOM_MAX); 0 or 1: off.  Any thread, any time. */
void hdzoom_set_scale(int k);

/* hooks (wide.c's wrms_hook calls them): 0x432cf0, the scaled composer; 0x4375a1, the scaled objects; at
 * 0x4371a7, the copy of the game's finished picture of the playfield to screen page `page`: returns 1 when that
 * page now has a dense picture */
int hdzoom_compose(void);
int hdzoom_sprite(void);
int hdzoom_view_ready(int page);
void hdzoom_drop_page(int page);

/* wide.c, for a zoomed-out frame of the frame function in widescreen: starts the frame (camera, zoom) and gives
 * its width and the column of the game's own window in it (0: HD zoom is off); then each run for a window at
 * the side between hdzoom_side(its column) and hdzoom_side_done() */
int hdzoom_begin(int cam, uint32_t step, int *wc, int *off);
void hdzoom_side(int col);
void hdzoom_side_done(void);

/* the dense picture standing for screen page `page`, when it has one: writes it to `out` in the colours of `pal`
 * (0x00RRGGBB, wc * K a row) and returns its rows (168 * K; the 32 rows of the status strip below are the
 * game's), and gives K, its width wc in game pixels (320 up to WIDE_MAX) and the column `off` of the game's
 * own 320 in it; else 0 */
int hdzoom_rgb(int page, const uint32_t *pal, uint32_t *out, int *k, int *wc, int *off);

#ifdef __cplusplus
}
#endif
