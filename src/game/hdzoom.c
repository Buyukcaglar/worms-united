/* hdzoom.c - the zoomed-out view of the playfield at a higher resolution ("HD zoom"), and as wide as the window.
 *
 * While the view zooms out (0x628b88 from 0x10000, one to one, to 0x20000, two to one), WRMS.EXE draws the
 * playfield with 0x407290, which composes the sky, the mountains and the landscape scaled down with 0x432cf0:
 *
 *   0x432cf0(layer1, layer2, layer3, dest, stride1, stride2, stride3, dest stride, rows, step, x1, x2, x3)
 *
 * the same as the one-to-one composer 0x4302cc (see wide.c) with a step in 16.16 (the zoom): output column c
 * reads the layers at x + floor(c * step), output row r at row floor(r * step) (each layer wrapping at its
 * period: its stride, or its stride - 4 when narrower than the world; the landscape, as wide as the world, is the
 * one whose x is the camera's).  The worms, mines and other objects come scaled down the same way from their
 * full-size pictures (320 bytes a row) through 0x4375a1(picture, dest, columns, rows, step), whose output pixel
 * (c, r) is the picture's (floor(c * step), floor(r * step)) unless that has bit 7 set (clear).  At two to one
 * half of the world's pixels are dropped, and in between the dropped ones fall unevenly and change from frame
 * to frame: the jagged look of the zoom.  The landscape preview before a match and the menus' backdrop are
 * drawn the same way.
 *
 * Here both are also rendered K times denser: dense pixel (C, R), of the K x K per game pixel, reads the layers
 * at x + floor(C * step / K), row floor(R * step / K) (rows counted from the first of the composer's call), and
 * an object's picture on the same grid.  The game's own calls still run, and a copy of what they write is kept
 * (computed here the same way): what the game then draws on top (names, the clock, messages) is where its
 * picture differs from that copy, and is laid over the dense picture as K x K blocks.
 *
 * Between one to one and two to one a world pixel is K / step dense pixels wide, not a whole number: drawn as
 * whole pixels some would be one wider than others.  So a dense pixel that a world pixel's edge crosses is
 * mixed from the two world pixels by how much of it each covers (the "sharp bilinear" of emulators; the blocks
 * stay sharp), which needs colours: the frame is handed over as RGB (hdzoom_rgb).
 *
 * Widescreen (wide_width): the dense picture is as many columns wide as the view, as far as the world goes
 * (at two to one 480 columns show all 960 of it), with the game's own 320 columns in the middle.  The layers are
 * composed over the whole width in the game's own run, on one grid.  For the zoom between turns, which the
 * frame function 0x4052d1 draws, wide.c also runs that function for the windows at the sides (as for its own
 * wide view), with the camera moved; from those runs only their objects and what is drawn over them are kept
 * (hdzoom_side), on the same grid.  The menus and the preview have nothing at the sides but the landscape.
 *
 * The dense picture is kept per screen page, like wide.c's wide pictures, and shown in place of the page while
 * the game does not draw something else there (core.c, present).  The front end sets K from the size it shows
 * the picture at (hdzoom_set_scale; 0: off).  For tests, HDZOOM=K sets it, and HDZOOM_DUMP=DIR writes each
 * zoomed frame there as a BMP, the game's picture (K times, at its place) above the dense one (before the
 * mixing). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../rt/rt.h"
#include "hdzoom.h"
#include "wide.h"

#define VIEW 0x54b2f0u
#define VIEW_W 320
#define VIEW_H 168
#define WORLD_W 960
#define ZOOM 0x628b88u
#define DENSE_W (WIDE_MAX * HDZOOM_MAX)
#define DENSE_H (VIEW_H * HDZOOM_MAX)

typedef struct {
    uint8_t *pix;                  /* VIEW_H * k rows of wc * k */
    int k;                         /* 0: none */
    int wc, off;                   /* its columns (game pixels), and where the game's own 320 are */
    uint16_t wx[DENSE_W];          /* how much of dense column C is the next column's world pixel (of 256) */
    uint16_t wy[DENSE_H];          /* the same for rows */
    uint8_t blk[VIEW_H][WIDE_MAX]; /* game pixels drawn as blocks */
    unsigned serial;               /* counts the pictures */
} Page;

static volatile int g_want;          /* K asked for by the front end (any thread) */
static int g_env = -1;               /* HDZOOM, when set */
static const char *g_dump;
static int g_dumped;
/* the frame in progress */
static int g_open;                   /* one is in progress */
static int g_k;                      /* its K */
static uint32_t g_step;              /* its step */
static int g_wc, g_off;              /* its width, and the column of the game's own window in it */
static int g_side = -1;              /* the run in progress is a window at the side, at this column */
static uint8_t *g_hd;                /* its dense picture: VIEW_H * K rows of g_wc * K */
static uint8_t *g_ov, *g_ovm;        /* what the windows at the sides drew: pixels; 1 object, 2 block */
static int g_ov_used;
static uint8_t g_sblk[VIEW_H][WIDE_MAX]; /* their blocks */
static uint16_t g_wy[DENSE_H];
/* the run in progress (the game's 320 columns) */
static uint8_t g_lo[VIEW_H][VIEW_W];   /* the game's composed layers, as computed here */
static uint8_t g_row[VIEW_H];          /* rows composed */
static uint8_t g_band[VIEW_H];         /* the first row of the composer's call that made each row */
static uint8_t g_spr[VIEW_H][VIEW_W];  /* what the game's objects drew, as computed here ... */
static uint8_t g_sprf[VIEW_H][VIEW_W]; /* ... and where */
static uint32_t g_col[3][DENSE_W];
static Page g_page[4];

extern void vga_palette(uint32_t *pal);
extern uint8_t vga_wide_valid[4];

void hdzoom_set_scale(int k)
{
    g_want = k < 2 ? 0 : k > HDZOOM_MAX ? HDZOOM_MAX : k;
}

static int scale(void)
{
    if (g_env < 0) {
        const char *e = getenv("HDZOOM");
        g_env = e ? atoi(e) : 0;
        if (g_env != 0 && (g_env < 2 || g_env > HDZOOM_MAX)) g_env = 0;
        g_dump = getenv("HDZOOM_DUMP");
    }
    return g_env ? g_env : g_want;
}

static int buffers(void)
{
    size_t n = (size_t)DENSE_W * DENSE_H;
    int i;
    if (g_hd == NULL) g_hd = (uint8_t *)malloc(n);
    if (g_ov == NULL) g_ov = (uint8_t *)malloc(n);
    if (g_ovm == NULL) g_ovm = (uint8_t *)malloc(n);
    for (i = 0; i < 4; i++)
        if (g_page[i].pix == NULL) g_page[i].pix = (uint8_t *)malloc(n);
    return g_hd != NULL && g_ov != NULL && g_ovm != NULL && g_page[0].pix != NULL && g_page[1].pix != NULL &&
           g_page[2].pix != NULL && g_page[3].pix != NULL;
}

static int64_t floor_div(int64_t a, int64_t b) /* b > 0 */
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

/* world pixel of dense column (or row) i: floor(i * step / K), counted from the grid's start (i may be < 0) */
static int32_t texel(int64_t i, uint32_t step, int k)
{
    return (int32_t)floor_div(i * (int64_t)step, (int64_t)k << 16);
}

/* how much of dense pixel i lies in the next world pixel (0..256) */
static uint16_t cover(int64_t i, uint32_t step, int k)
{
    int64_t unit = (int64_t)k << 16, a = i * (int64_t)step, b = a + step, edge = (floor_div(a, unit) + 1) * unit;
    return b > edge ? (uint16_t)((b - edge) * 256 / step) : 0;
}

/* a layer's column: wrapping at its period (0: none; clamped at 0) */
static uint32_t layer_col(int64_t c, uint32_t period)
{
    if (period == 0) return c < 0 ? 0u : (uint32_t)c;
    c %= (int64_t)period;
    return (uint32_t)(c < 0 ? c + period : c);
}

/* the frame's width and where the game's 320 columns lie in it: as wide as asked for, as far as the world goes
 * (cam: the landscape's left column, < 0: not known) */
static void layout(uint32_t step, int cam)
{
    int want = wide_width(), wc = want > VIEW_W ? want : VIEW_W, off;
    int64_t left = 1 << 20, right = 1 << 20;
    if (cam >= 0 && cam <= WORLD_W) {
        left = ((int64_t)cam << 16) / step;               /* columns to the world's left end ... */
        right = ((int64_t)(WORLD_W - cam) << 16) / step; /* ... and from the view's left to its right end */
        if (right < VIEW_W) right = VIEW_W;
    }
    if (wc > left + right) wc = (int)(left + right);
    if (wc > WIDE_MAX) wc = WIDE_MAX;
    wc &= ~1;
    if (wc < VIEW_W) wc = VIEW_W;
    off = (wc - VIEW_W) / 2;
    if (off > left) off = (int)left;
    if (wc - off > right) off = wc - (int)right;
    if (off < 0) off = 0;
    g_wc = wc;
    g_off = off;
}

static void run_reset(void)
{
    memset(g_row, 0, sizeof g_row);
    memset(g_sprf, 0, sizeof g_sprf);
}

static int begin(uint32_t step, int cam)
{
    g_open = 0;
    g_k = scale();
    if (g_k == 0 || step == 0 || !buffers()) return 0;
    g_step = step;
    layout(step, cam);
    memset(g_wy, 0, sizeof g_wy);
    memset(g_sblk, 0, sizeof g_sblk);
    g_ov_used = 0;
    run_reset();
    g_open = 1;
    return 1;
}

int hdzoom_begin(int cam, uint32_t step, int *wc, int *off)
{
    g_side = -1;
    if (!begin(step, cam)) return 0;
    *wc = g_wc;
    *off = g_off;
    return 1;
}

void hdzoom_side(int col)
{
    if (!g_open) return;
    g_side = col;
    run_reset();
    if (!g_ov_used) {
        memset(g_ovm, 0, (size_t)(g_wc * g_k) * (size_t)(VIEW_H * g_k));
        g_ov_used = 1;
    }
}

/* the game's composed layers of the run in progress, as it computes them */
static void compose_lo(const uint32_t *a, const uint32_t *x, const uint32_t *period, uint32_t step, int row,
                       int rows)
{
    int r, c, i;
    for (i = 0; i < 3; i++)
        for (c = 0; c < VIEW_W; c++) g_col[i][c] = layer_col((int64_t)x[i] + texel(c, step, 1), period[i]);
    for (r = 0; r < rows; r++) {
        uint32_t sr = (uint32_t)texel(r, step, 1);
        const uint8_t *l1 = M + ((a[1] + sr * a[5]) & RT_MEM_MASK), *l2 = M + ((a[2] + sr * a[6]) & RT_MEM_MASK),
                      *l3 = M + ((a[3] + sr * a[7]) & RT_MEM_MASK);
        uint8_t *o = g_lo[row + r];
        for (c = 0; c < VIEW_W; c++) {
            uint8_t b = l1[g_col[0][c]];
            if (b & 0x80) {
                b = l2[g_col[1][c]];
                if (b & 0x80) b = l3[g_col[2][c]];
            }
            o[c] = b;
        }
    }
}

/* the dense layers over the frame's whole width, on the grid of the game's own window */
static void compose_dense(const uint32_t *a, const uint32_t *x, const uint32_t *period, uint32_t step, int row,
                          int rows)
{
    int k = g_k, W = g_wc * k, r, c, i;
    for (i = 0; i < 3; i++)
        for (c = 0; c < W; c++)
            g_col[i][c] = layer_col((int64_t)x[i] + texel((int64_t)c - (int64_t)g_off * k, step, k), period[i]);
    for (r = 0; r < rows * k; r++) {
        uint32_t sr = (uint32_t)texel(r, step, k);
        const uint8_t *l1 = M + ((a[1] + sr * a[5]) & RT_MEM_MASK), *l2 = M + ((a[2] + sr * a[6]) & RT_MEM_MASK),
                      *l3 = M + ((a[3] + sr * a[7]) & RT_MEM_MASK);
        uint8_t *o = g_hd + (size_t)(row * k + r) * (size_t)W;
        for (c = 0; c < W; c++) {
            uint8_t b = l1[g_col[0][c]];
            if (b & 0x80) {
                b = l2[g_col[1][c]];
                if (b & 0x80) b = l3[g_col[2][c]];
            }
            o[c] = b;
        }
    }
    for (i = 0; i < rows * k; i++) g_wy[row * k + i] = i + 1 < rows * k ? cover(i, step, k) : 0;
}

int hdzoom_compose(void)
{
    uint32_t a[14], period[3], x[3];
    int i, row, rows, cam = -1;
    uint32_t step;
    if (RD32(ZOOM) == 0x10000u) return 0;
    for (i = 1; i <= 13; i++) a[i] = RD32(R.esp + 4u * (uint32_t)i);
    rows = (int)a[9];
    step = a[10];
    if (rows <= 0 || step == 0 || a[8] != VIEW_W || a[4] < VIEW || (a[4] - VIEW) % VIEW_W != 0) return 0;
    row = (int)((a[4] - VIEW) / VIEW_W);
    if (row + rows > VIEW_H) return 0;
    for (i = 0; i < 3; i++) {
        uint32_t s = a[5 + i];
        period[i] = s == WORLD_W ? s : s > 4u && s < 4096u ? s - 4u : 0u;
        x[i] = a[11 + i];
        if (s == WORLD_W) cam = (int)x[i];
    }
    if (!g_open) { /* a frame wide.c did not start (the menus, the preview) */
        if (g_side >= 0 || !begin(step, cam)) return 0;
    }
    if (step != g_step) return 0;
    compose_lo(a, x, period, step, row, rows);
    for (i = 0; i < rows; i++) {
        g_row[row + i] = 1;
        g_band[row + i] = (uint8_t)row;
    }
    if (g_side < 0) compose_dense(a, x, period, step, row, rows);
    return 0; /* the game's own call runs as well */
}

int hdzoom_sprite(void)
{
    uint32_t src = RD32(R.esp + 4u), dest = RD32(R.esp + 8u), step = RD32(R.esp + 20u);
    int w = (int)RD32(R.esp + 12u), h = (int)RD32(R.esp + 16u), k = g_k, ox, oy, b0, r, c, W, base, c0, c1;
    int32_t shc, shr;
    uint32_t maxc, maxr;
    uint8_t *buf;
    if (!g_open || step != g_step || RD32(ZOOM) == 0x10000u || w <= 0 || h <= 0 || dest < VIEW) return 0;
    ox = (int)((dest - VIEW) % VIEW_W);
    oy = (int)((dest - VIEW) / VIEW_W);
    if (oy + h > VIEW_H || ox + w > VIEW_W) return 0;
    /* what the game's call writes */
    for (r = 0; r < h; r++) {
        uint32_t s = src + (uint32_t)texel(r, step, 1) * VIEW_W;
        for (c = 0; c < w; c++) {
            uint8_t v = M[(s + (uint32_t)texel(c, step, 1)) & RT_MEM_MASK];
            if (!(v & 0x80)) {
                g_spr[oy + r][ox + c] = v;
                g_sprf[oy + r][ox + c] = 1;
            }
        }
    }
    /* the picture, dense, on the grid of the layers (so that their mixing fits it too): within what the game's
     * call reads of it */
    base = g_side >= 0 ? g_side : g_off; /* the run's window in the frame */
    W = g_wc * k;
    buf = g_side >= 0 ? g_ov : g_hd;
    b0 = g_row[oy] ? g_band[oy] : 0;
    maxc = (uint32_t)texel(w - 1, step, 1);
    maxr = (uint32_t)texel(h - 1, step, 1);
    shc = texel(base + ox - g_off, step, 1);
    shr = texel(oy - b0, step, 1);
    c0 = (base + ox) * k;
    c1 = (base + ox + w) * k;
    if (c0 < 0) c0 = 0;
    if (c1 > W) c1 = W;
    for (r = oy * k; r < (oy + h) * k; r++) {
        uint32_t tr = (uint32_t)(texel(r - b0 * k, step, k) - shr), s;
        uint8_t *o = buf + (size_t)r * (size_t)W, *m = g_ovm + (size_t)r * (size_t)W;
        if (tr > maxr) tr = maxr;
        s = src + tr * VIEW_W;
        for (c = c0; c < c1; c++) {
            uint32_t tc = (uint32_t)(texel((int64_t)c - (int64_t)g_off * k, step, k) - shc);
            uint8_t v;
            if (tc > maxc) tc = maxc;
            v = M[(s + tc) & RT_MEM_MASK];
            if (!(v & 0x80)) {
                o[c] = v;
                if (g_side >= 0) m[c] = 1;
            }
        }
    }
    return 0; /* the game's own call runs as well */
}

/* what the run drew over its layers and objects, at its window `base` of the frame (leaving out columns skip0 up
 * to skip1): the game pixels to be blocks (into `blk`), drawn into `buf` (and marked in `mask`, when given) */
static void blocks(int base, uint8_t *buf, uint8_t *mask, uint8_t (*blk)[WIDE_MAX], int skip0, int skip1)
{
    int k = g_k, W = g_wc * k, y, x;
    for (y = 0; y < VIEW_H; y++)
        for (x = 0; x < VIEW_W; x++) {
            int col = base + x, keep;
            uint8_t v;
            if (col < 0 || col >= g_wc || (col >= skip0 && col < skip1)) continue;
            v = M[VIEW + (uint32_t)(y * VIEW_W + x)];
            keep = g_sprf[y][x] ? v == g_spr[y][x] : g_row[y] && v == g_lo[y][x];
            if (!keep) {
                size_t at = (size_t)(y * k) * (size_t)W + (size_t)(col * k);
                int i, j;
                blk[y][col] = 1;
                for (j = 0; j < k; j++, at += (size_t)W)
                    for (i = 0; i < k; i++) {
                        buf[at + (size_t)i] = v;
                        if (mask) mask[at + (size_t)i] = 2;
                    }
            }
        }
}

void hdzoom_side_done(void)
{
    if (g_open && g_side >= 0) blocks(g_side, g_ov, g_ovm, g_sblk, g_off, g_off + VIEW_W);
    g_side = -1;
    run_reset();
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void write_bmp(const char *path, const uint8_t *pix, int w, int h, const uint32_t *pal)
{
    FILE *f = fopen(path, "wb");
    uint8_t hdr[54] = {'B', 'M'};
    uint32_t stride = (uint32_t)((w + 3) & ~3);
    int y, i;
    if (f == NULL) return;
    put32(hdr + 2, 54u + 1024u + stride * (uint32_t)h);
    put32(hdr + 10, 54u + 1024u);
    put32(hdr + 14, 40);
    put32(hdr + 18, (uint32_t)w);
    put32(hdr + 22, (uint32_t)h);
    hdr[26] = 1;
    hdr[28] = 8;
    put32(hdr + 46, 256);
    fwrite(hdr, 1, 54, f);
    for (i = 0; i < 256; i++) {
        uint8_t q[4] = {(uint8_t)pal[i], (uint8_t)(pal[i] >> 8), (uint8_t)(pal[i] >> 16), 0};
        fwrite(q, 1, 4, f);
    }
    for (y = h - 1; y >= 0; y--) {
        static const uint8_t pad[4];
        fwrite(pix + (size_t)y * (size_t)w, 1, (size_t)w, f);
        fwrite(pad, 1, stride - (uint32_t)w, f);
    }
    fclose(f);
}

static void dump(int k)
{
    static uint8_t *both;
    uint32_t pal[256];
    char path[1100];
    int W = g_wc * k, x, y;
    size_t n = (size_t)W * (size_t)(VIEW_H * k);
    if (both == NULL) both = (uint8_t *)malloc(2 * (size_t)DENSE_W * DENSE_H);
    if (both == NULL) return;
    memset(both, 0, n);
    for (y = 0; y < VIEW_H * k; y++)
        for (x = 0; x < VIEW_W * k; x++)
            both[(size_t)y * (size_t)W + (size_t)(g_off * k + x)] = M[VIEW + (uint32_t)((y / k) * VIEW_W + x / k)];
    memcpy(both + n, g_hd, n);
    vga_palette(pal);
    snprintf(path, sizeof path, "%s/zoom_%04d_%05x.bmp", g_dump, g_dumped++, (unsigned)RD32(ZOOM));
    write_bmp(path, both, W, 2 * VIEW_H * k, pal);
}

int hdzoom_view_ready(int page)
{
    int k = g_k, W, y, x, any = 0;
    Page *p;
    if (g_side >= 0) return 0; /* a window at the side: wide.c takes what it drew */
    for (y = 0; y < VIEW_H; y++) any |= g_row[y];
    if (!g_open || !any || RD32(ZOOM) == 0x10000u) {
        g_open = 0;
        run_reset();
        return 0;
    }
    p = &g_page[page & 3];
    W = g_wc * k;
    memcpy(p->blk, g_sblk, sizeof p->blk);
    /* what the windows at the sides drew, outside the game's own window */
    if (g_ov_used) {
        int o0 = g_off * k, o1 = (g_off + VIEW_W) * k;
        for (y = 0; y < VIEW_H * k; y++) {
            const uint8_t *s = g_ov + (size_t)y * (size_t)W, *m = g_ovm + (size_t)y * (size_t)W;
            uint8_t *o = g_hd + (size_t)y * (size_t)W;
            for (x = 0; x < W; x++)
                if (m[x] && (x < o0 || x >= o1)) o[x] = s[x];
        }
    }
    /* what the game drew over its layers and objects (and every row it did not compose), as blocks */
    blocks(g_off, g_hd, NULL, p->blk, 0, 0);
    if (g_dump != NULL) dump(k);
    memcpy(p->pix, g_hd, (size_t)W * (size_t)(VIEW_H * k));
    for (x = 0; x < W; x++) p->wx[x] = x + 1 < W ? cover((int64_t)x - (int64_t)g_off * k, g_step, k) : 0;
    memcpy(p->wy, g_wy, sizeof p->wy);
    p->k = k;
    p->wc = g_wc;
    p->off = g_off;
    p->serial++;
    g_open = 0;
    run_reset();
    return 1;
}

void hdzoom_drop_page(int page)
{
    g_page[page & 3].k = 0;
}

static uint32_t mix(uint32_t a, uint32_t b, uint32_t w)
{
    uint32_t rb = ((a & 0xFF00FFu) * (256u - w) + (b & 0xFF00FFu) * w) >> 8;
    uint32_t g = ((a & 0x00FF00u) * (256u - w) + (b & 0x00FF00u) * w) >> 8;
    return (rb & 0xFF00FFu) | (g & 0x00FF00u);
}

int hdzoom_rgb(int page, const uint32_t *pal, uint32_t *out, int *k, int *wc, int *off)
{
    /* what `out` holds already: the same picture in the same colours is not made again */
    static const uint32_t *last_out;
    static unsigned last_serial;
    static int last_page = -1;
    static uint32_t last_pal[256];
    static uint32_t row[2][DENSE_W];
    static uint16_t colb[DENSE_W + 1];
    static int colb_k;
    const Page *p = &g_page[page & 3];
    int K = p->k, W, H, x, y;
    uint32_t *cur = row[0], *next = row[1];
    if (!vga_wide_valid[page & 3] || K == 0) return 0;
    W = p->wc * K;
    H = VIEW_H * K;
    *k = K;
    *wc = p->wc;
    *off = p->off;
    if (out == last_out && page == last_page && p->serial == last_serial && !memcmp(pal, last_pal, sizeof last_pal))
        return H;
    if (colb_k != K) {
        for (x = 0; x <= DENSE_W; x++) colb[x] = (uint16_t)(x / K < WIDE_MAX ? x / K : WIDE_MAX - 1);
        colb_k = K;
    }
    /* each row mixed across first (a pixel of a block is not mixed, nor mixed into its neighbour), then with
     * the row below */
#define ACROSS(dst, yy)                                                                                             \
    do {                                                                                                            \
        const uint8_t *s_ = p->pix + (size_t)(yy) * (size_t)W, *b_ = p->blk[(yy) / K];                              \
        for (x = 0; x < W; x++) {                                                                                   \
            uint32_t wx = p->wx[x];                                                                                 \
            (dst)[x] = wx && !b_[colb[x]] && !b_[colb[x + 1]] ? mix(pal[s_[x]], pal[s_[x + 1]], wx) : pal[s_[x]];   \
        }                                                                                                           \
    } while (0)
    ACROSS(cur, 0);
    for (y = 0; y < H; y++) {
        uint32_t wy = y + 1 < H ? p->wy[y] : 0, *o = out + (size_t)y * (size_t)W, *t;
        if (y + 1 < H) ACROSS(next, y + 1);
        if (wy == 0) {
            memcpy(o, cur, (size_t)W * sizeof *o);
        } else {
            const uint8_t *b0 = p->blk[y / K], *b1 = p->blk[(y + 1) / K];
            for (x = 0; x < W; x++) o[x] = b0[colb[x]] || b1[colb[x]] ? cur[x] : mix(cur[x], next[x], wy);
        }
        t = cur;
        cur = next;
        next = t;
    }
#undef ACROSS
    last_out = out;
    last_page = page;
    last_serial = p->serial;
    memcpy(last_pal, pal, sizeof last_pal);
    return H;
}
