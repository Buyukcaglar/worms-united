/* game.c - the recompiled programs of Worms United and the start of the game.
 *
 * The installed game is started by WORMS.BAT: it plays the introduction videos with the CD's player
 * (D:\FMV\PLAY.EXE /modex <file>.AVI) and then runs C:\BIN\WRMS.EXE, which runs the same player for the
 * videos it shows itself.  Both DOS/4GW programs are recompiled (gen/<module>); a DOS EXEC of one of them
 * runs its recompiled code. */
#include "game.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../rt/rt.h"
#include "../rt/vfs.h"

extern const RtModuleDef wrms_module; /* BIN\WRMS.EXE: the game */
extern const RtModuleDef play_module; /* FMV\PLAY.EXE on the CD: the video player */

typedef struct ModuleMap {
    const char *dos_path;
    const RtModuleDef *def;
} ModuleMap;

static const ModuleMap MODULES[] = {
    {"C:\\BIN\\WRMS.EXE", &wrms_module},
    {"D:\\FMV\\PLAY.EXE", &play_module},
};

const RtModuleDef *game_find_module(const char *dos_path)
{
    size_t i, l = strlen(dos_path);
    for (i = 0; i < sizeof MODULES / sizeof MODULES[0]; i++) {
        /* with or without the extension ("D:\FMV\PLAY") */
        if (strcmp(MODULES[i].dos_path, dos_path) == 0) return MODULES[i].def;
        if (strlen(MODULES[i].dos_path) == l + 4 && strncmp(MODULES[i].dos_path, dos_path, l) == 0)
            return MODULES[i].def;
    }
    return NULL;
}

/* the CD image in folder `dir`: WORMS.GOG in the GOG.com release, worms.bin in the Steam release, or a .ISO/.BIN
 * of another copy */
static int find_cd_image(const char *dir, char *out, size_t n)
{
    static const char *const names[] = {"WORMS.GOG", "WORMS.ISO", "WORMS.BIN", "WORMS.IMG"};
    size_t i;
    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        char real[64];
        if (vfs_find_name(dir, names[i], real, sizeof real)) {
            VFile *f;
            snprintf(out, n, "%s/%s", dir, real);
            f = vfs_open(out, "rb");
            if (f != NULL) {
                vfs_close(f);
                return 1;
            }
        }
    }
    return 0;
}

/* `dir` holds BIN\WRMS.EXE (the game as installed: C:) */
static int has_wrms(const char *dir)
{
    char bin[1100], path[1200], real[64];
    VFile *f;
    if (!vfs_find_name(dir, "BIN", real, sizeof real)) return 0;
    snprintf(bin, sizeof bin, "%s/%s", dir, real);
    if (!vfs_find_name(bin, "WRMS.EXE", real, sizeof real)) return 0;
    snprintf(path, sizeof path, "%s/%s", bin, real);
    f = vfs_open(path, "rb");
    if (f == NULL) return 0;
    vfs_close(f);
    return 1;
}

/* `path` without its last folder ("a/b/c" -> "a/b"); 0 when it has none */
static int parent_dir(char *path, char *last, size_t nl)
{
    size_t l = strlen(path);
    char *s;
    while (l > 1 && (path[l - 1] == '/' || path[l - 1] == '\\')) path[--l] = '\0';
    s = strrchr(path, '/');
    {
        char *b = strrchr(path, '\\');
        if (b != NULL && (s == NULL || b > s)) s = b;
    }
    if (s == NULL || s == path || s[-1] == ':') return 0;
    if (last != NULL) snprintf(last, nl, "%s", s + 1);
    *s = '\0';
    return 1;
}

int game_find_dirs(const char *dir, char *game, size_t ng, char *cd, size_t nc)
{
    char img[1200], sub[1100], real[64], real2[64], up[1100], name[260];
    /* the GOG.com release (and any copy kept the same way): BIN, DATA and the CD image in one folder */
    if (has_wrms(dir) && find_cd_image(dir, img, sizeof img)) {
        snprintf(game, ng, "%s", dir);
        snprintf(cd, nc, "%s", dir);
        return 1;
    }
    /* the Steam release, its folder (steamapps\common\Worms): the CD image worms.bin and the music 02.ogg..18.ogg
     * there, the game as installed in DriveC\WORMS */
    if (vfs_find_name(dir, "DRIVEC", real, sizeof real)) {
        snprintf(sub, sizeof sub, "%s/%s", dir, real);
        if (vfs_find_name(sub, "WORMS", real2, sizeof real2)) {
            snprintf(sub, sizeof sub, "%s/%s/%s", dir, real, real2);
            if (has_wrms(sub) && find_cd_image(dir, img, sizeof img)) {
                snprintf(game, ng, "%s", sub);
                snprintf(cd, nc, "%s", dir);
                return 1;
            }
        }
    }
    /* ... or its DriveC\WORMS folder (the one with BIN, as a launcher checks for), the image two folders up */
    snprintf(up, sizeof up, "%s", dir);
    if (has_wrms(dir) && parent_dir(up, NULL, 0) && parent_dir(up, name, sizeof name)) {
        char *c;
        for (c = name; *c; c++) *c = (char)toupper((unsigned char)*c);
        if (strcmp(name, "DRIVEC") == 0 && find_cd_image(up, img, sizeof img)) {
            snprintf(game, ng, "%s", dir);
            snprintf(cd, nc, "%s", up);
            return 1;
        }
    }
    return 0;
}

const char *game_check_dir(const char *dir)
{
    static char msg[512];
    char game[1100], cd[1100];
    if (game_find_dirs(dir, game, sizeof game, cd, sizeof cd)) return NULL;
    if (!has_wrms(dir) && !vfs_find_name(dir, "DRIVEC", game, sizeof game))
        snprintf(msg, sizeof msg, "BIN\\WRMS.EXE was not found in %s.", dir);
    else
        snprintf(msg, sizeof msg, "The CD image (WORMS.GOG, or worms.bin of the Steam release) was not found in %s.",
                 dir);
    return msg;
}

/* run one DOS command line ("D:\FMV\PLAY.EXE /modex D:\FMV\LOGO1.AVI") from C:\ */
static int run_command(const char *cmd)
{
    char prog[256], canon[300], *sp, *c;
    const RtModuleDef *def;
    snprintf(prog, sizeof prog, "%s", cmd);
    sp = strchr(prog, ' ');
    if (sp) *sp = '\0';
    if (prog[1] == ':')
        snprintf(canon, sizeof canon, "%s", prog);
    else
        snprintf(canon, sizeof canon, "C:\\%s", prog);
    for (c = canon; *c; c++) *c = (char)(*c == '/' ? '\\' : toupper((unsigned char)*c));
    def = game_find_module(canon);
    if (def == NULL) {
        rt_log("no recompiled program %s", canon);
        return 1;
    }
    return rt_run_module(def, canon, sp ? cmd + (sp - prog) : "");
}

int game_main(const GameOptions *opt)
{
    char cd[1100];
    int rc = 0;
    rt_verbose = opt->verbose;
#ifdef RT_TRACE_CALLS
    {
        extern uint32_t rt_watch_fn, rt_watch_lo, rt_watch_hi;
        extern int rt_watch_left;
        const char *e = getenv("RT_WATCH_FN"), *m = getenv("RT_WATCH_MEM");
        if (e) rt_watch_fn = (uint32_t)strtoul(e, NULL, 16), rt_watch_left = getenv("RT_WATCH_N") ? atoi(getenv("RT_WATCH_N")) : 6;
        if (m) {
            char *q;
            rt_watch_lo = (uint32_t)strtoul(m, &q, 16);
            rt_watch_hi = (uint32_t)strtoul(q + 1, NULL, 16) - rt_watch_lo;
        }
    }
#endif
    rt_fixed_clock = opt->fixed_clock;
    /* without a game folder: the original files built into the program, when it has them */
    if (opt->game_dir == NULL || opt->game_dir[0] == '\0') {
        size_t size = 0;
        const uint8_t *pack = host_game_pack(&size);
        if (pack == NULL || !vfs_set_pack(pack, size)) {
            rt_log("no game folder given and no game files built in");
            return 1;
        }
        snprintf(rt_game_dir, sizeof rt_game_dir, "%s", VFS_PACK_ROOT);
        snprintf(rt_cd_dir, sizeof rt_cd_dir, "%s", VFS_PACK_ROOT);
        rt_log("game files: built in (%u KB)", (unsigned)(size / 1024));
    } else if (game_find_dirs(opt->game_dir, rt_game_dir, sizeof rt_game_dir, rt_cd_dir, sizeof rt_cd_dir)) {
        if (strcmp(rt_game_dir, rt_cd_dir) != 0) rt_log("game files: %s, CD image and music: %s", rt_game_dir, rt_cd_dir);
    } else {
        snprintf(rt_game_dir, sizeof rt_game_dir, "%s", opt->game_dir);
        snprintf(rt_cd_dir, sizeof rt_cd_dir, "%s", opt->game_dir);
    }
    if (!find_cd_image(rt_cd_dir, cd, sizeof cd) || !vfs_mount_cd(cd)) {
        rt_log("the CD image (WORMS.GOG or worms.bin) is missing or cannot be read");
        return 1;
    }
    snprintf(rt_user_dir, sizeof rt_user_dir, "%s", opt->user_dir);
    host_mkdir(rt_user_dir);
    dos_init();
    vga_init();
    pit_init();
    kbd_init();
    audio_init();
    cd_init();
    if (opt->start != NULL && opt->start[0]) return run_command(opt->start);
    if (!opt->no_intro) {
        /* WORMS.BAT's introduction: the two logos, the film, "arm up" */
        static const char *const videos[] = {"LOGO2", "LOGO1", "CINADD", "ARMUP"};
        size_t i;
        for (i = 0; i < sizeof videos / sizeof videos[0] && !host_should_quit(); i++) {
            char cmd[128];
            snprintf(cmd, sizeof cmd, "D:\\FMV\\PLAY.EXE /modex D:\\FMV\\%s.AVI", videos[i]);
            run_command(cmd);
        }
    }
    if (!host_should_quit()) rc = run_command("C:\\BIN\\WRMS.EXE");
    return rc;
}
