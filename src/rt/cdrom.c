/* cdrom.c - the CD-ROM drive as the game sees it through MSCDEX (int 2Fh AX=15xxh): the drive check, and the
 * device-driver requests the game sends for its music (table of contents, play, stop, resume, volume,
 * position).
 *
 * The disc is the game's CD: track 1 is the data track (the image the file system reads, vfs.h), tracks 2
 * and up are the music.  The GOG.com release keeps the music as Ogg Vorbis files next to the image
 * (WORMS1.OGG is track 2, and so on; WORMS.DAT is the cue sheet that says so); the Steam release names them by
 * their track (02.ogg is track 2), beside worms.bin and worms.cue.  A track is decoded while it
 * plays and mixed into the sound output by audio.c (cd_mix). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rt.h"
#include "vfs.h"

#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_NO_PUSHDATA_API
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4244 4245 4456 4457 4701 4267)
#endif
#include "../third_party/stb_vorbis.c"
#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#define CD_FPS 75u          /* sectors (frames) a second */
#define CD_SPF 588u         /* samples a sector at 44100 Hz */
#define MAX_TRACKS 32

typedef struct Track {
    char file[1100];   /* the Ogg Vorbis file ("" for the data track) */
    uint32_t start;    /* first sector (the logical block address) */
    uint32_t sectors;
} Track;

static Track g_trk[MAX_TRACKS + 1]; /* 1-based */
static int g_ntrk;
static uint32_t g_leadout;
static int g_toc_done;

static struct {
    int playing, paused;
    uint32_t start, end; /* sectors of the last play request */
    uint64_t pos;        /* samples (44100 Hz) from the start of the disc */
    uint64_t end_pos;
    int track;           /* the track the decoder is in (0: none) */
    stb_vorbis *dec;
    uint8_t *data;
    uint8_t vol[4];
    double frac;         /* resampling to another output rate */
    int16_t last[2], cur[2];
} g_cd;

static uint8_t *load_file(const char *path, size_t *n)
{
    VFile *f = vfs_open(path, "rb");
    uint8_t *buf;
    long size;
    if (f == NULL) return NULL;
    size = vfs_size(f);
    buf = (uint8_t *)malloc(size > 0 ? (size_t)size : 1);
    if (buf != NULL) *n = vfs_read(f, buf, (size_t)size);
    vfs_close(f);
    return buf;
}

/* the disc's tracks: the data track's length from the image, the music tracks' from their files */
static void cd_toc(void)
{
    int t;
    uint32_t at;
    if (g_toc_done) return;
    g_toc_done = 1;
    memset(g_trk, 0, sizeof g_trk);
    g_ntrk = 1;
    g_trk[1].start = 0;
    g_trk[1].sectors = vfs_cd_sectors();
    at = g_trk[1].sectors;
    for (t = 2; t <= MAX_TRACKS; t++) {
        char name[32], real[64];
        uint8_t *data;
        size_t n = 0;
        stb_vorbis *v;
        int err = 0;
        uint32_t samples;
        /* GOG.com: WORMS1.OGG is track 2; Steam: 02.ogg is track 2 */
        snprintf(name, sizeof name, "WORMS%d.OGG", t - 1);
        if (!vfs_find_name(rt_cd_dir, name, real, sizeof real)) {
            snprintf(name, sizeof name, "%02d.OGG", t);
            if (!vfs_find_name(rt_cd_dir, name, real, sizeof real)) break;
        }
        snprintf(g_trk[t].file, sizeof g_trk[t].file, "%s/%s", rt_cd_dir, real);
        data = load_file(g_trk[t].file, &n);
        if (data == NULL) break;
        v = stb_vorbis_open_memory(data, (int)n, &err, NULL);
        samples = v != NULL ? stb_vorbis_stream_length_in_samples(v) : 0;
        if (v != NULL) stb_vorbis_close(v);
        free(data);
        g_trk[t].start = at;
        g_trk[t].sectors = (samples + CD_SPF - 1) / CD_SPF;
        at += g_trk[t].sectors;
        g_ntrk = t;
    }
    g_leadout = at;
    rt_log("CD: %d tracks, %u sectors", g_ntrk, g_leadout);
}

static void cd_close_track(void)
{
    if (g_cd.dec != NULL) stb_vorbis_close(g_cd.dec);
    free(g_cd.data);
    g_cd.dec = NULL;
    g_cd.data = NULL;
    g_cd.track = 0;
}

void cd_init(void)
{
    cd_close_track();
    memset(&g_cd, 0, sizeof g_cd);
    g_cd.vol[0] = g_cd.vol[1] = g_cd.vol[2] = g_cd.vol[3] = 255;
    g_toc_done = 0;
}

static void cd_stop(void)
{
    g_cd.playing = 0;
    g_cd.paused = 0;
    cd_close_track();
}

static void cd_play(uint32_t start, uint32_t count)
{
    cd_toc();
    cd_close_track();
    g_cd.start = start;
    g_cd.end = start + count;
    if (g_cd.end > g_leadout) g_cd.end = g_leadout;
    g_cd.pos = (uint64_t)start * CD_SPF;
    g_cd.end_pos = (uint64_t)g_cd.end * CD_SPF;
    g_cd.playing = g_cd.end > start;
    g_cd.paused = 0;
    g_cd.frac = 0;
    rt_trace("CD: play sectors %u to %u", start, g_cd.end);
}

/* the next 44100 Hz stereo sample of the playing track (silence in the data track and between files) */
static void cd_next(int16_t *lr)
{
    int t;
    uint32_t sector;
    lr[0] = lr[1] = 0;
    if (g_cd.pos >= g_cd.end_pos) {
        g_cd.playing = 0;
        cd_close_track();
        return;
    }
    sector = (uint32_t)(g_cd.pos / CD_SPF);
    for (t = g_ntrk; t > 1 && sector < g_trk[t].start; t--) {
    }
    if (t != g_cd.track) {
        cd_close_track();
        g_cd.track = t;
        if (g_trk[t].file[0]) {
            size_t n = 0;
            int err = 0;
            g_cd.data = load_file(g_trk[t].file, &n);
            if (g_cd.data != NULL) g_cd.dec = stb_vorbis_open_memory(g_cd.data, (int)n, &err, NULL);
            if (g_cd.dec != NULL) {
                uint64_t off = g_cd.pos - (uint64_t)g_trk[t].start * CD_SPF;
                if (off > 0) stb_vorbis_seek(g_cd.dec, (unsigned int)off);
            }
        }
    }
    if (g_cd.dec != NULL) {
        short s[2];
        if (stb_vorbis_get_samples_short_interleaved(g_cd.dec, 2, s, 2) > 0) {
            lr[0] = s[0];
            lr[1] = s[1];
        }
    }
    g_cd.pos++;
}

void cd_mix(int16_t *frames, int count, int rate)
{
    double step = 44100.0 / (double)(rate > 0 ? rate : 44100);
    int i;
    if (!g_cd.playing || g_cd.paused) return;
    for (i = 0; i < count; i++) {
        int32_t l, r;
        g_cd.frac += step;
        while (g_cd.frac >= 1.0) {
            g_cd.last[0] = g_cd.cur[0];
            g_cd.last[1] = g_cd.cur[1];
            cd_next(g_cd.cur);
            g_cd.frac -= 1.0;
        }
        l = g_cd.last[0] + (int32_t)((g_cd.cur[0] - g_cd.last[0]) * g_cd.frac);
        r = g_cd.last[1] + (int32_t)((g_cd.cur[1] - g_cd.last[1]) * g_cd.frac);
        l = frames[i * 2] + l * g_cd.vol[0] / 255;
        r = frames[i * 2 + 1] + r * g_cd.vol[1] / 255;
        frames[i * 2] = (int16_t)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
        frames[i * 2 + 1] = (int16_t)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
        if (!g_cd.playing) return;
    }
}

/* ---- the device-driver requests -------------------------------------------------------------------------- */
/* a sector number as a Red Book address: frame, second, minute, 0 (the disc starts at 00:02:00) */
static void put_msf(uint32_t a, uint32_t lba)
{
    lba += 150;
    WR8(a, lba % CD_FPS);
    WR8(a + 1, (lba / CD_FPS) % 60);
    WR8(a + 2, lba / CD_FPS / 60);
    WR8(a + 3, 0);
}

static uint32_t get_addr(uint32_t a, int mode)
{
    if (mode == 1) { /* Red Book */
        uint32_t lba = (uint32_t)RD8(a + 2) * 60u * CD_FPS + (uint32_t)RD8(a + 1) * CD_FPS + RD8(a);
        return lba >= 150 ? lba - 150 : 0;
    }
    return RD32(a);
}

static uint8_t bcd(uint32_t v)
{
    return (uint8_t)(((v / 10) << 4) | (v % 10));
}

static uint16_t ioctl_input(uint32_t cb)
{
    cd_toc();
    switch (RD8(cb)) {
    case 0: /* the device header's address */
        WR32(cb + 1, 0);
        break;
    case 1: /* head location */
        if (RD8(cb + 1) == 1)
            put_msf(cb + 2, (uint32_t)(g_cd.pos / CD_SPF));
        else
            WR32(cb + 2, (uint32_t)(g_cd.pos / CD_SPF));
        break;
    case 4: { /* audio channel info */
        int i;
        for (i = 0; i < 4; i++) {
            WR8(cb + 1 + (uint32_t)i * 2, i);
            WR8(cb + 2 + (uint32_t)i * 2, g_cd.vol[i]);
        }
        break;
    }
    case 6: /* device status: data and audio, audio channel control, HSG and Red Book addressing */
        WR32(cb + 1, 0x00000314u);
        break;
    case 7:
        WR16(cb + 2, 2048);
        break;
    case 8:
        WR32(cb + 1, g_trk[1].sectors);
        break;
    case 9: /* media changed: no */
        WR8(cb + 1, 1);
        break;
    case 10: /* audio disc info */
        WR8(cb + 1, 1);
        WR8(cb + 2, g_ntrk);
        put_msf(cb + 3, g_leadout);
        break;
    case 11: { /* audio track info */
        int t = RD8(cb + 1);
        if (t < 1 || t > g_ntrk) return 0x8101u; /* error, done */
        put_msf(cb + 2, g_trk[t].start);
        WR8(cb + 6, t == 1 ? 0x40 : 0x00); /* a data track / an audio track */
        break;
    }
    case 12: { /* the Q channel: where the head is */
        uint32_t sector = (uint32_t)(g_cd.pos / CD_SPF), rel;
        int t;
        for (t = g_ntrk; t > 1 && sector < g_trk[t].start; t--) {
        }
        rel = sector - g_trk[t].start;
        WR8(cb + 1, t == 1 ? 0x41 : 0x01);
        WR8(cb + 2, bcd((uint32_t)t));
        WR8(cb + 3, 1);
        WR8(cb + 4, rel / CD_FPS / 60);
        WR8(cb + 5, (rel / CD_FPS) % 60);
        WR8(cb + 6, rel % CD_FPS);
        WR8(cb + 7, 0);
        sector += 150;
        WR8(cb + 8, sector / CD_FPS / 60);
        WR8(cb + 9, (sector / CD_FPS) % 60);
        WR8(cb + 10, sector % CD_FPS);
        break;
    }
    case 15: /* audio status */
        WR16(cb + 1, g_cd.paused ? 1 : 0);
        put_msf(cb + 3, g_cd.start);
        put_msf(cb + 7, g_cd.end);
        break;
    default:
        rt_trace("MSCDEX: IOCTL input %u not emulated", RD8(cb));
        return 0x8103u;
    }
    return 0x0100u;
}

static uint16_t ioctl_output(uint32_t cb)
{
    switch (RD8(cb)) {
    case 0: /* eject */
    case 1: /* lock, unlock */
    case 5: /* close the tray */
        break;
    case 2: /* reset */
        cd_stop();
        break;
    case 3: { /* audio channel control: an input channel and a volume for each output */
        int i;
        for (i = 0; i < 4; i++) g_cd.vol[i] = RD8(cb + 2 + (uint32_t)i * 2);
        break;
    }
    default:
        rt_trace("MSCDEX: IOCTL output %u not emulated", RD8(cb));
        return 0x8103u;
    }
    return 0x0100u;
}

/* int 2Fh AX=1510h: the request header at `req` (linear) */
void cd_request(uint32_t req)
{
    uint8_t cmd = RD8(req + 2);
    uint16_t status = 0x0100u;
    switch (cmd) {
    case 3:  /* IOCTL input: the control block at the transfer address (offset, segment) */
        status = ioctl_input(((uint32_t)RD16(req + 16) << 4) + RD16(req + 14));
        break;
    case 12: /* IOCTL output */
        status = ioctl_output(((uint32_t)RD16(req + 16) << 4) + RD16(req + 14));
        break;
    case 131: /* seek */
        break;
    case 132: /* play: addressing mode, start, number of sectors */
        cd_play(get_addr(req + 14, RD8(req + 13)), RD32(req + 18));
        break;
    case 133: /* stop: the first one pauses, a second one stops */
        if (g_cd.playing && !g_cd.paused) {
            g_cd.paused = 1;
        } else {
            cd_stop();
        }
        break;
    case 136: /* resume */
        if (g_cd.playing) g_cd.paused = 0;
        break;
    default:
        rt_trace("MSCDEX: device request %u not emulated", cmd);
        status = 0x8103u;
        break;
    }
    if (g_cd.playing && !g_cd.paused) status |= 0x0200u; /* busy: playing */
    WR16(req + 3, status);
}
