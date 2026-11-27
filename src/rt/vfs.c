/* vfs.c - real files, the built-in game pack and the CD image (see vfs.h).
 *
 * The pack (written by tools/pack_game.py), little-endian:
 *   "WRMPAK01", u32 count, then `count` entries: u16 path length, the path (upper case, '\' between
 *   components, relative to the game folder, e.g. "DATA\MARS\FONT1"), u32 offset, u32 size, u16 DOS time,
 *   u16 DOS date; the file data at the offsets (from the start of the pack).  Folders are implied by paths.
 *
 * The CD image is an ISO 9660 file system kept as 2048-byte sectors or as raw 2352-byte sectors (MODE1/2352,
 * the data track of a BIN/CUE pair: 16 bytes of sync and header before each sector's 2048 data bytes).  Its
 * directory is read once, into the same kind of index as the pack's. */
#include "vfs.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct Entry {
    const char *path; /* not terminated: path_len characters */
    uint16_t path_len, dos_time, dos_date;
    uint32_t offset, size; /* offset: bytes from the start of the pack; the first sector on the CD */
} Entry;

typedef struct Archive {
    const char *root;
    Entry *ent;
    uint32_t nent, cap;
    const uint8_t *mem; /* the pack's bytes */
    VFile *img;         /* the CD image */
    uint32_t ssize, skip;
    int active;
} Archive;

static Archive g_pack = {VFS_PACK_ROOT};
static Archive g_cd = {VFS_CD_ROOT};

struct VFile {
    FILE *f;
    const uint8_t *mem; /* a pack file */
    int cd;             /* a file on the CD image: `lba` is its first sector */
    uint32_t lba;
    size_t size, pos;
};

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

int vfs_set_pack(const uint8_t *data, size_t size)
{
    size_t pos = 12;
    uint32_t n, i;
    Entry *ent;
    if (data == NULL || size < 12 || memcmp(data, "WRMPAK01", 8) != 0) return 0;
    n = rd32(data + 8);
    ent = (Entry *)calloc(n ? n : 1, sizeof *ent);
    if (ent == NULL) return 0;
    for (i = 0; i < n; i++) {
        Entry *e = &ent[i];
        if (pos + 2 > size) goto bad;
        e->path_len = rd16(data + pos);
        pos += 2;
        if (pos + e->path_len + 12 > size) goto bad;
        e->path = (const char *)data + pos;
        pos += e->path_len;
        e->offset = rd32(data + pos);
        e->size = rd32(data + pos + 4);
        e->dos_time = rd16(data + pos + 8);
        e->dos_date = rd16(data + pos + 10);
        pos += 12;
        if ((size_t)e->offset + e->size > size) goto bad;
    }
    free(g_pack.ent);
    g_pack.ent = ent;
    g_pack.mem = data;
    g_pack.nent = n;
    g_pack.active = 1;
    return 1;
bad:
    free(ent);
    return 0;
}

int vfs_have_pack(void)
{
    return g_pack.active;
}

/* ---- the CD image ------------------------------------------------------------------------------------------ */
static int cd_sector(uint32_t lba, uint8_t *buf)
{
    vfs_seek(g_cd.img, (long)(lba * g_cd.ssize + g_cd.skip), SEEK_SET);
    return vfs_read(g_cd.img, buf, 2048) == 2048;
}

static int cd_add(const char *path, uint32_t lba, uint32_t size, const uint8_t *when)
{
    Entry *e;
    char *p;
    size_t l = strlen(path);
    if (g_cd.nent == g_cd.cap) {
        uint32_t cap = g_cd.cap ? g_cd.cap * 2 : 256;
        Entry *ne = (Entry *)realloc(g_cd.ent, cap * sizeof *ne);
        if (ne == NULL) return 0;
        g_cd.ent = ne;
        g_cd.cap = cap;
    }
    p = (char *)malloc(l + 1);
    if (p == NULL) return 0;
    memcpy(p, path, l + 1);
    e = &g_cd.ent[g_cd.nent++];
    e->path = p;
    e->path_len = (uint16_t)l;
    e->offset = lba;
    e->size = size;
    /* the recording time: years since 1900, month, day, hour, minute, second */
    e->dos_date = (uint16_t)(((when[0] >= 80 ? when[0] - 80 : 0) << 9) | (when[1] << 5) | when[2]);
    e->dos_time = (uint16_t)((when[3] << 11) | (when[4] << 5) | (when[5] / 2));
    return 1;
}

static int cd_walk(uint32_t lba, uint32_t size, const char *prefix, int depth)
{
    uint8_t *dir;
    uint32_t n = (size + 2047) / 2048, i, pos = 0;
    if (depth > 8 || n > 4096) return 0;
    dir = (uint8_t *)malloc((size_t)n * 2048);
    if (dir == NULL) return 0;
    for (i = 0; i < n; i++)
        if (!cd_sector(lba + i, dir + (size_t)i * 2048)) {
            free(dir);
            return 0;
        }
    while (pos < size) {
        const uint8_t *r = dir + pos;
        uint32_t len = r[0], nl, k;
        char name[64], path[512];
        if (len == 0) { /* the rest of this sector is unused */
            pos = (pos / 2048 + 1) * 2048;
            continue;
        }
        if (pos + len > n * 2048 || len < 34) break;
        nl = r[32];
        pos += len;
        if (nl == 1 && (r[33] == 0 || r[33] == 1)) continue; /* "." and ".." */
        for (k = 0; k < nl && k + 1 < sizeof name && r[33 + k] != ';'; k++)
            name[k] = (char)toupper((unsigned char)r[33 + k]);
        while (k > 0 && name[k - 1] == '.') k--; /* "NAME." has no extension */
        name[k] = '\0';
        snprintf(path, sizeof path, "%s%s%s", prefix, prefix[0] ? "\\" : "", name);
        if (r[25] & 2) {
            if (!cd_walk(rd32(r + 2), rd32(r + 10), path, depth + 1)) {
                free(dir);
                return 0;
            }
        } else if (!cd_add(path, rd32(r + 2), rd32(r + 10), r + 18)) {
            free(dir);
            return 0;
        }
    }
    free(dir);
    return 1;
}

int vfs_mount_cd(const char *image_path)
{
    static const uint8_t sync[12] = {0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0};
    uint8_t sec[2048];
    VFile *img = vfs_open(image_path, "rb");
    if (img == NULL) return 0;
    g_cd.img = img;
    g_cd.nent = 0;
    g_cd.active = 0;
    if (vfs_read(img, sec, 12) != 12) goto bad;
    if (memcmp(sec, sync, 12) == 0) {
        g_cd.ssize = 2352;
        g_cd.skip = 16;
    } else {
        g_cd.ssize = 2048;
        g_cd.skip = 0;
    }
    /* the primary volume descriptor, with the root directory's record at 156 */
    if (!cd_sector(16, sec) || sec[0] != 1 || memcmp(sec + 1, "CD001", 5) != 0) goto bad;
    if (!cd_walk(rd32(sec + 156 + 2), rd32(sec + 156 + 10), "", 0)) goto bad;
    g_cd.active = 1;
    return 1;
bad:
    vfs_close(img);
    g_cd.img = NULL;
    return 0;
}

uint32_t vfs_cd_sectors(void)
{
    return g_cd.active ? (uint32_t)(vfs_size(g_cd.img) / (long)g_cd.ssize) : 0;
}

/* ---- paths in an archive ----------------------------------------------------------------------------------- */
/* "<built-in>/DATA/X.DAT" -> the pack and "DATA\X.DAT" (upper case); NULL for a host path */
static Archive *arc_rel(const char *path, char *out, size_t n)
{
    Archive *arcs[2] = {&g_pack, &g_cd};
    int a;
    for (a = 0; a < 2; a++) {
        size_t root = strlen(arcs[a]->root), i;
        if (!arcs[a]->active || strncmp(path, arcs[a]->root, root) != 0) continue;
        path += root;
        while (*path == '/' || *path == '\\') path++;
        for (i = 0; path[i] && i + 1 < n; i++)
            out[i] = path[i] == '/' ? '\\' : (char)toupper((unsigned char)path[i]);
        while (i > 0 && out[i - 1] == '\\') i--;
        out[i] = '\0';
        return arcs[a];
    }
    return NULL;
}

static const Entry *arc_file(const Archive *arc, const char *rel)
{
    size_t l = strlen(rel);
    uint32_t i;
    for (i = 0; i < arc->nent; i++)
        if (arc->ent[i].path_len == l && memcmp(arc->ent[i].path, rel, l) == 0) return &arc->ent[i];
    return NULL;
}

/* a folder: the root, or a prefix "rel\" of some entry */
static int arc_dir(const Archive *arc, const char *rel)
{
    size_t l = strlen(rel);
    uint32_t i;
    if (l == 0) return 1;
    for (i = 0; i < arc->nent; i++)
        if (arc->ent[i].path_len > l && memcmp(arc->ent[i].path, rel, l) == 0 && arc->ent[i].path[l] == '\\')
            return 1;
    return 0;
}

VFile *vfs_open(const char *path, const char *mode)
{
    char rel[512];
    VFile *v;
    Archive *arc = arc_rel(path, rel, sizeof rel);
    if (arc != NULL) {
        const Entry *e;
        if (mode[0] != 'r' || strchr(mode, '+') != NULL) return NULL;
        e = arc_file(arc, rel);
        if (e == NULL) return NULL;
        v = (VFile *)calloc(1, sizeof *v);
        if (v == NULL) return NULL;
        if (arc == &g_cd) {
            v->cd = 1;
            v->lba = e->offset;
        } else {
            v->mem = arc->mem + e->offset;
        }
        v->size = e->size;
        return v;
    }
    v = (VFile *)calloc(1, sizeof *v);
    if (v == NULL) return NULL;
    v->f = fopen(path, mode);
    if (v->f == NULL) {
        free(v);
        return NULL;
    }
    return v;
}

size_t vfs_read(VFile *f, void *buf, size_t n)
{
    if (f->f != NULL) return fread(buf, 1, n, f->f);
    if (f->pos >= f->size) return 0;
    if (n > f->size - f->pos) n = f->size - f->pos;
    if (f->cd) {
        uint8_t *out = (uint8_t *)buf;
        size_t left = n;
        while (left > 0) {
            uint32_t sec = f->lba + (uint32_t)(f->pos / 2048), off = (uint32_t)(f->pos % 2048);
            size_t k = 2048 - off;
            if (k > left) k = left;
            vfs_seek(g_cd.img, (long)(sec * g_cd.ssize + g_cd.skip + off), SEEK_SET);
            if (vfs_read(g_cd.img, out, k) != k) return n - left;
            out += k;
            f->pos += k;
            left -= k;
        }
        return n;
    }
    memcpy(buf, f->mem + f->pos, n);
    f->pos += n;
    return n;
}

size_t vfs_write(VFile *f, const void *buf, size_t n)
{
    return f->f != NULL ? fwrite(buf, 1, n, f->f) : 0;
}

int vfs_getc(VFile *f)
{
    uint8_t c;
    if (f->f != NULL) {
        int ch = fgetc(f->f);
        return ch == EOF ? -1 : ch;
    }
    return vfs_read(f, &c, 1) == 1 ? c : -1;
}

long vfs_seek(VFile *f, long off, int whence)
{
    long base;
    if (f->f != NULL) {
        fseek(f->f, off, whence);
        return ftell(f->f);
    }
    base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? (long)f->pos : (long)f->size;
    if (base + off < 0) off = -base;
    f->pos = (size_t)(base + off); /* past the end reads nothing, as with a file */
    return (long)f->pos;
}

long vfs_size(VFile *f)
{
    long pos, size;
    if (f->f == NULL) return (long)f->size;
    pos = ftell(f->f);
    fseek(f->f, 0, SEEK_END);
    size = ftell(f->f);
    fseek(f->f, pos, SEEK_SET);
    return size;
}

void vfs_close(VFile *f)
{
    if (f == NULL) return;
    if (f->f != NULL) fclose(f->f);
    free(f);
}

int vfs_is_dir(const char *path)
{
    char rel[512];
    Archive *arc = arc_rel(path, rel, sizeof rel);
    if (arc != NULL) return arc_dir(arc, rel);
    return host_is_dir(path);
}

int vfs_find_name(const char *dir, const char *name, char *out, size_t out_size)
{
    char rel[512], full[600];
    size_t i;
    Archive *arc = arc_rel(dir, rel, sizeof rel);
    if (arc == NULL) return host_find_name(dir, name, out, out_size);
    snprintf(full, sizeof full, "%s%s%s", rel, rel[0] ? "\\" : "", name);
    for (i = 0; full[i]; i++) full[i] = (char)toupper((unsigned char)full[i]);
    if (arc_file(arc, full) == NULL && !arc_dir(arc, full)) return 0;
    snprintf(out, out_size, "%s", full + strlen(full) - strlen(name));
    return 1;
}

/* a folder listing: an archive's children of a folder, gathered at open; otherwise the host's */
typedef struct ArcDir {
    int is_arc;
    void *host;
    HostDirEntry *e;
    int n, i;
} ArcDir;

void *vfs_dir_open(const char *path)
{
    char rel[512];
    ArcDir *d;
    Archive *arc = arc_rel(path, rel, sizeof rel);
    if (arc == NULL) {
        void *h = host_dir_open(path);
        if (h == NULL) return NULL;
        d = (ArcDir *)calloc(1, sizeof *d);
        if (d == NULL) {
            host_dir_close(h);
            return NULL;
        }
        d->host = h;
        return d;
    }
    if (!arc_dir(arc, rel)) return NULL;
    d = (ArcDir *)calloc(1, sizeof *d);
    if (d == NULL) return NULL;
    d->is_arc = 1;
    d->e = (HostDirEntry *)calloc(arc->nent ? arc->nent : 1, sizeof *d->e);
    if (d->e == NULL) {
        free(d);
        return NULL;
    }
    {
        size_t l = strlen(rel);
        uint32_t i;
        for (i = 0; i < arc->nent; i++) {
            const Entry *pe = &arc->ent[i];
            const char *rest;
            size_t rl, k;
            int is_dir, j, dup = 0;
            if (l > 0 && !(pe->path_len > l && memcmp(pe->path, rel, l) == 0 && pe->path[l] == '\\')) continue;
            rest = pe->path + (l ? l + 1 : 0);
            rl = pe->path_len - (size_t)(rest - pe->path);
            for (k = 0; k < rl && rest[k] != '\\'; k++) {
            }
            is_dir = k < rl;
            for (j = 0; j < d->n && !dup; j++)
                dup = strlen(d->e[j].name) == k && memcmp(d->e[j].name, rest, k) == 0;
            if (dup || k >= sizeof d->e[0].name) continue;
            memcpy(d->e[d->n].name, rest, k);
            d->e[d->n].name[k] = '\0';
            d->e[d->n].is_dir = is_dir;
            d->e[d->n].size = is_dir ? 0 : pe->size;
            d->e[d->n].dos_time = pe->dos_time;
            d->e[d->n].dos_date = pe->dos_date;
            d->n++;
        }
    }
    return d;
}

int vfs_dir_next(void *dir, HostDirEntry *e)
{
    ArcDir *d = (ArcDir *)dir;
    if (!d->is_arc) return host_dir_next(d->host, e);
    if (d->i >= d->n) return 0;
    *e = d->e[d->i++];
    return 1;
}

void vfs_dir_close(void *dir)
{
    ArcDir *d = (ArcDir *)dir;
    if (d == NULL) return;
    if (d->host != NULL) host_dir_close(d->host);
    free(d->e);
    free(d);
}
