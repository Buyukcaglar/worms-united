/* wide.c - a wider view of the playfield (widescreen).
 *
 * WRMS.EXE draws the playfield 320 pixels wide into a picture of its own (320 x 168 at 0x54b2f0), out of a
 * world of 960 columns, and copies that picture to the screen; the 32 rows below it are the status strip.  The
 * function at 0x4052d1 draws one frame: the sky, the mountains, the water and the landscape first (0x406d51,
 * which composes three layers per band of rows with 0x4302cc), then everything else on top of them, and at the
 * end the copy to the screen (0x4371a7) and the page flip.
 *
 * For a view of W columns the frame is drawn more than once:
 *   - the layers are composed once, W columns wide, by a version of 0x4302cc in C (the layers wrap or are as
 *     wide as the world, so they simply go on to the right);
 *   - the rest of the frame function runs once per 320-column window of the wide view, with the camera moved
 *     to that window and the window's part of the layers as its background.  The windows at the sides are
 *     drawn first, with the screen and the interrupts left alone, and the game's memory is put back after each
 *     of them, so only the last run - the game's own, at its own camera position - counts for the game (a run
 *     changes nothing but the program's data and stack: WIDE_DEBUG=1 lists what it changes);
 *   - the windows together are the wide picture of that frame.  It is kept per screen page and shown in
 *     place of the page for as long as the game does not draw something else there.
 *
 * What the game draws at fixed places of its 320 columns (the clock, the weapon panel, messages, the icons) is
 * left out of the windows at the sides, so it is drawn once, in the game's own window: in the middle of the
 * wide view, except near the ends of the world.  WIDE_DEBUG=2 logs where the windows do not agree.
 *
 * The recompiled functions named here call wrms_hook first (tools/gen_all.py lists them). */
#include <stdlib.h>
#include <string.h>

#include "../rt/rt.h"
#include "hdzoom.h"
#include "wide.h"
#include "wrms.h"

#define VIEW 0x54b2f0u       /* the game's picture of the playfield */
#define VIEW_W 320
#define VIEW_H 168
#define WORLD_W 960
#define CAM_X 0x628b8cu      /* the left column of the view in the world */
#define ZOOM 0x628b88u       /* 0x10000: one to one (the zoomed out views are drawn by another function) */
#define PAGED 0x625510u      /* non-zero: the game draws to the hidden screen page and flips */
#define DATA_LO 0x450000u    /* the program's data and stack: what a run of the frame function may change */
#define DATA_HI 0x671200u

/* the steps of the frame function that draw at fixed places of the screen (or only the status strip, or the
 * palette, or flip the page): not run for the windows at the sides */
static const uint32_t FIXED[] = {
    0x40118au, /* the turn's clock */
    0x401fc8u, /* the teams' energy bars (status strip) */
    0x403c99u, /* a blinking icon */
    0x403f55u, /* an icon at the top */
    0x404a32u, /* the weapon panel */
    0x404c24u, /* the weapon panel's highlight */
    0x4050fcu, /* icons */
    0x4051c1u, /* a blinking icon */
    0x40115cu, /* a marker at the bottom */
    0x410593u, /* the palette */
    0x417f59u, /* the sliding panels over the whole view */
    0x43761fu, /* the line of text at the bottom (messages, the weapon's name) */
    0x4026f3u, /* the teams' energy bars sliding in at the top */
    0x4025a1u, /* the wind (status strip) */
    0x401dc5u, /* the status strip */
    0x4069a1u, /* the page flip */
};

enum { PASS_NONE, PASS_SIDE, PASS_OWN, PASS_LAYERS };

static volatile int g_want;                /* the width asked for (set from the UI thread); 0: the game's own */
static int g_pass, g_cam, g_left, g_w;     /* the run in progress, its camera, the wide view's left column, width */
static int g_layers_done;
static uint8_t g_layers[VIEW_H][WIDE_MAX]; /* the composed layers of this frame */
static uint8_t g_layer_row[VIEW_H];
static uint8_t g_out[VIEW_H][WIDE_MAX];    /* this frame's wide picture */
static uint8_t g_page[4][VIEW_H][WIDE_MAX];
static int g_page_w[4], g_page_x[4];
static uint8_t *g_save;
static int g_debug = -1;
static uint32_t g_skip[64];
static int g_nskip;

/* vga.c */
extern int vga_inhibit;       /* writes to the screen and its registers are dropped */
extern int vga_wide_owner;    /* the write in progress is the game's copy of the playfield */
extern uint8_t vga_wide_valid[4];

void wide_set_width(int w)
{
    if (w <= VIEW_W) {
        g_want = 0;
        return;
    }
    if (w > WIDE_MAX) w = WIDE_MAX;
    g_want = w & ~3;
}

int wide_width(void)
{
    return g_want;
}

int wide_page(int page, const uint8_t **rows, int *w, int *x)
{
    page &= 3;
    if (!vga_wide_valid[page] || g_page_w[page] == 0) return 0;
    *rows = &g_page[page][0][0];
    *w = g_page_w[page];
    *x = g_page_x[page];
    return VIEW_H;
}

static void init(void)
{
    const char *e = getenv("WIDE_DEBUG"), *s = getenv("WIDE_SKIP");
    size_t i;
    g_debug = e ? atoi(e) : 0;
    for (i = 0; i < sizeof FIXED / sizeof FIXED[0]; i++) g_skip[g_nskip++] = FIXED[i];
    while (s && *s && g_nskip < 64) { /* debugging: more steps to leave out */
        char *q;
        g_skip[g_nskip++] = (uint32_t)strtoul(s, &q, 16);
        s = *q ? q + 1 : q;
    }
}

/* ---- debugging: what a run of the frame function changes in the guest's memory (WIDE_DEBUG=1) ------------- */
static void debug_changes(void)
{
    static uint8_t *before;
    static int count;
    uint32_t a, lo = 0, n = 0;
    int in = 0, sample = ++count % 64 == 0;
    if (before == NULL) before = (uint8_t *)malloc(RT_MEM_SIZE);
    if (before != NULL && sample) memcpy(before, M, RT_MEM_SIZE);
    g_pass = PASS_OWN;
    PUSH32(0);
    wrms_4052d1();
    g_pass = PASS_NONE;
    if (before == NULL || !sample) return;
    for (a = 0; a < RT_MEM_SIZE; a++) {
        int d = M[a] != before[a];
        if (d && !in) lo = a, in = 1, n = 0;
        if (d)
            n = 0;
        else
            n++;
        if (in && n > 4096) {
            rt_log("wide: the frame changed %06x..%06x", lo, a - n);
            in = 0;
        }
    }
}

/* ---- the layers, W columns wide ---------------------------------------------------------------------------- */
/* 0x4302cc(layer1, layer2, layer3, dest, stride1, stride2, stride3, dest stride, rows, x1, x2, x3): per pixel
 * the first layer whose byte has bit 7 clear (the third as it is).  A layer is read four columns at a time
 * from its x on; a layer narrower than the world starts again at column `stride - 4` (its rows have four
 * columns more than its period). */
static int hook_compose(void)
{
    uint32_t a[13];
    uint32_t period[3], x[3], r, g;
    int i, j, row, cols = g_w;
    if (g_pass != PASS_LAYERS) return 0;
    for (i = 1; i <= 12; i++) a[i] = RD32(R.esp + 4u * (uint32_t)i);
    if ((int32_t)a[9] <= 0) { /* no rows (the original returns at once) */
        R.esp += 4u;
        return 1;
    }
    row = (int)((a[4] - VIEW) / VIEW_W);
    if (a[8] != VIEW_W || (a[4] - VIEW) % VIEW_W != 0 || row < 0 || row + (int)a[9] > VIEW_H) return 0;
    for (i = 0; i < 3; i++) period[i] = a[5 + i] == WORLD_W ? a[5 + i] : a[5 + i] - 4u;
    for (r = 0; r < a[9]; r++) {
        const uint8_t *l1 = M + ((a[1] + r * a[5]) & RT_MEM_MASK), *l2 = M + ((a[2] + r * a[6]) & RT_MEM_MASK),
                      *l3 = M + ((a[3] + r * a[7]) & RT_MEM_MASK);
        uint8_t *o = g_layers[row + (int)r];
        x[0] = a[10];
        x[1] = a[11];
        x[2] = a[12];
        for (g = 0; g < (uint32_t)cols; g += 4) {
            for (j = 0; j < 4; j++) {
                uint8_t b = l1[x[0] + (uint32_t)j];
                if (b & 0x80) {
                    b = l2[x[1] + (uint32_t)j];
                    if (b & 0x80) b = l3[x[2] + (uint32_t)j];
                }
                o[g + (uint32_t)j] = b;
            }
            for (i = 0; i < 3; i++) {
                x[i] += 4;
                if (x[i] > period[i]) x[i] -= period[i];
            }
        }
        g_layer_row[row + (int)r] = 1;
    }
    R.esp += 4u;
    return 1;
}

/* 0x406d51(eax = camera x, edx = camera y): the layers of one frame */
static int hook_layers(void)
{
    int r, d;
    if ((g_pass != PASS_SIDE && g_pass != PASS_OWN) || g_w == 0) return 0;
    if (!g_layers_done) {
        Cpu regs = R;
        int pass = g_pass;
        memset(g_layer_row, 0, sizeof g_layer_row);
        R.eax = (uint32_t)g_left;
        g_pass = PASS_LAYERS;
        PUSH32(0);
        wrms_406d51();
        g_pass = pass;
        R = regs;
        g_layers_done = 1;
    }
    d = g_cam - g_left;
    for (r = 0; r < VIEW_H; r++)
        if (g_layer_row[r]) memcpy(M + VIEW + (uint32_t)r * VIEW_W, g_layers[r] + d, VIEW_W);
    R.esp += 4u;
    return 1;
}

/* ---- the frame --------------------------------------------------------------------------------------------- */
static void take_window(void)
{
    int r, d = g_cam - g_left;
    if (g_debug & 2) {
        static int left = 200;
        int x0 = 9999, x1 = -1, y0 = 9999, y1 = -1, n = 0, c;
        for (r = 0; r < VIEW_H; r++)
            for (c = 0; c < VIEW_W; c++)
                if (g_out[r][d + c] != 0xFF && g_out[r][d + c] != M[VIEW + (uint32_t)r * VIEW_W + (uint32_t)c]) {
                    n++;
                    if (c < x0) x0 = c;
                    if (c > x1) x1 = c;
                    if (r < y0) y0 = r;
                    if (r > y1) y1 = r;
                }
        if (n && left > 0) {
            left--;
            rt_log("wide: window at %d differs from the others in %d pixels, x %d..%d y %d..%d", d, n, x0 + d, x1 + d,
                   y0, y1);
        }
    }
    for (r = 0; r < VIEW_H; r++) memcpy(g_out[r] + d, M + VIEW + (uint32_t)r * VIEW_W, VIEW_W);
}

static void side_window(int cam, int hd_col)
{
    Cpu regs = R;
    if (g_save == NULL) g_save = (uint8_t *)malloc(DATA_HI - DATA_LO);
    if (g_save == NULL) return;
    memcpy(g_save, M + DATA_LO, DATA_HI - DATA_LO);
    WR32(CAM_X, (uint32_t)cam);
    g_cam = cam;
    g_pass = PASS_SIDE;
    vga_inhibit++;
    rt_in_irq++; /* no interrupts: rt_poll returns at once */
    if (hd_col >= 0) hdzoom_side(hd_col);
    PUSH32(0);
    wrms_4052d1();
    rt_in_irq--;
    vga_inhibit--;
    if (hd_col >= 0)
        hdzoom_side_done();
    else
        take_window();
    memcpy(M + DATA_LO, g_save, DATA_HI - DATA_LO);
    R = regs;
}

/* a zoomed-out frame (the zoom between turns), drawn at a higher resolution by hdzoom.c: the windows at the sides
 * run with the camera moved by their distance in the world (columns times the zoom); hdzoom.c keeps their
 * objects and what is drawn over them */
static int hook_frame_zoomed(int x)
{
    uint32_t zoom = RD32(ZOOM);
    int wc, off;
    if (!hdzoom_begin(x, zoom, &wc, &off)) return 0;
    if (off > 0) side_window(x + (int)(((int64_t)(0 - off) * zoom) >> 16), 0);
    if (off + VIEW_W < wc) side_window(x + (int)(((int64_t)(wc - VIEW_W - off) * zoom) >> 16), wc - VIEW_W);
    WR32(CAM_X, (uint32_t)x);
    g_pass = PASS_OWN;
    PUSH32(0);
    wrms_4052d1();
    g_pass = PASS_NONE;
    R.esp += 4u;
    return 1;
}

static int hook_frame(void)
{
    int x, off, w = g_want;
    if (g_pass != PASS_NONE) return 0;
    if (g_debug < 0) init();
    if (g_debug & 1) {
        debug_changes();
        R.esp += 4u;
        return 1;
    }
    g_w = 0;
    x = (int)RD32(CAM_X);
    if (w != 0 && RD32(ZOOM) != 0x10000u && RD32(PAGED) != 0u) return hook_frame_zoomed(x);
    if (w == 0 || RD32(ZOOM) != 0x10000u || RD32(PAGED) == 0u || x < 0 || x > WORLD_W - VIEW_W) return 0;
    g_w = w;
    g_left = x - (g_w - VIEW_W) / 2;
    if (g_left > WORLD_W - g_w) g_left = WORLD_W - g_w;
    if (g_left < 0) g_left = 0;
    g_left &= ~3; /* the layers are read four columns at a time */
    off = x - g_left;
    g_layers_done = 0;
    if (g_debug & 2) memset(g_out, 0xFF, sizeof g_out);
    if (off > 0) side_window(g_left, -1);
    if (off + VIEW_W < g_w) side_window(g_left + g_w - VIEW_W, -1);
    g_cam = x;
    g_pass = PASS_OWN;
    PUSH32(0);
    wrms_4052d1();
    g_pass = PASS_NONE;
    R.esp += 4u;
    return 1;
}

/* 0x4371a7(eax = the picture, edx = a screen page): the game's copy of the playfield to the screen */
static int hook_view_copy(void)
{
    static int nested;
    int page, r;
    if (nested || g_pass != PASS_OWN || g_w == 0 || R.eax != VIEW) return 0;
    page = (int)(((R.edx - 0xA0000u) >> 14) & 3u);
    take_window();
    hdzoom_drop_page(page);
    for (r = 0; r < VIEW_H; r++) memcpy(g_page[page][r], g_out[r], (size_t)g_w);
    g_page_w[page] = g_w;
    g_page_x[page] = g_cam - g_left;
    nested = 1;
    vga_wide_owner++;
    PUSH32(0);
    wrms_4371a7();
    vga_wide_owner--;
    nested = 0;
    vga_wide_valid[page] = 1;
    R.esp += 4u;
    return 1;
}

/* ---- the pointer ------------------------------------------------------------------------------------------
 * The game reads the mouse once per frame (0x40686a), adds the motion to its pointer (0x417ce5: 0x461cc4,
 * 0x461cc8, at most 317 and 167) and draws it into its picture of the playfield (0x417dac: 16 x 14 pixels from
 * 0x51c800, 320 a row, 0x80 clear).  At the game's 25 or so frames a second it trails the hand.  Here the game
 * does not draw it; the runtime draws it into every frame it presents (wide_pointer), where the game's pointer is
 * plus the motion the game has not taken in yet, as long as the game draws it (it did in the last 120 ms). */
#define PTR_X 0x461cc4u
#define PTR_Y 0x461cc8u
#define PTR_PIC 0x51c800u
static uint64_t g_ptr_time;     /* when the game last drew it */
static uint8_t g_ptr_pic[14][16]; /* its picture then (the game builds it there for the drawing) */

int wide_pointer(int page, int *x, int *y, const uint8_t **pic)
{
    int dx, dy, px, py;
    (void)page;
    if (g_ptr_time == 0 || host_time_us() - g_ptr_time > 120000u) return 0; /* the game does not draw it now */
    mouse_unseen(&dx, &dy);
    px = (int)RD32(PTR_X) + dx;
    py = (int)RD32(PTR_Y) + dy;
    *x = px < 0 ? 0 : px > 0x13d ? 0x13d : px;
    *y = py < 0 ? 0 : py > 0xa7 ? 0xa7 : py;
    *pic = &g_ptr_pic[0][0];
    return 1;
}

/* 0x4371a7 for a zoomed-out view: when hdzoom.c made a dense picture of it, the copy runs as the page's owner
 * (as for a wide picture), so the dense picture stands for the page until the game draws something else there */
static int hook_hd_copy(void)
{
    static int nested;
    int page;
    if (nested || R.eax != VIEW) return 0;
    page = (int)(((R.edx - 0xA0000u) >> 14) & 3u);
    if (!hdzoom_view_ready(page)) return 0;
    g_page_w[page] = 0;
    nested = 1;
    vga_wide_owner++;
    PUSH32(0);
    wrms_4371a7();
    vga_wide_owner--;
    nested = 0;
    vga_wide_valid[page] = 1;
    R.esp += 4u;
    return 1;
}

int wrms_hook(uint32_t addr)
{
    int i;
    switch (addr) {
    case 0x4052d1u:
        return hook_frame();
    case 0x406d51u:
        return hook_layers();
    case 0x4302ccu:
        return hook_compose();
    case 0x4371a7u:
        if (hook_view_copy()) return 1;
        return hook_hd_copy();
    case 0x417dacu: /* the pointer: drawn by the runtime (wide_pointer) */
        if (g_pass != PASS_SIDE) {
            int r;
            g_ptr_time = host_time_us();
            for (r = 0; r < 14; r++) memcpy(g_ptr_pic[r], M + PTR_PIC + (uint32_t)r * 320u, 16);
        }
        R.esp += 4u;
        return 1;
    case 0x417ce5u: /* the motion read is added to the pointer now */
        if (g_pass != PASS_SIDE) mouse_seen();
        return 0;
    case 0x432cf0u:
        return hdzoom_compose();
    case 0x4375a1u:
        return hdzoom_sprite();
    default:
        break;
    }
    /* a step of the frame function: in a window at the side, the ones that draw at fixed places are left out */
    if (g_pass == PASS_SIDE) {
        for (i = 0; i < g_nskip; i++)
            if (g_skip[i] == addr) {
                R.esp += 4u;
                return 1;
            }
    }
    return 0;
}
