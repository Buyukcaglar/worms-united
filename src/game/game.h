/* game.h - the Worms United program: which recompiled DOS programs it contains and how it starts. */
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GameOptions {
    const char *game_dir;  /* the installed game: the folder with BIN, DATA and the CD image WORMS.GOG, or the
                              Steam release's folder (see game_find_dirs) */
    const char *user_dir;  /* writable folder (saves, setup, files the game writes) */
    const char *start;     /* NULL: the introduction videos, then the game; else one DOS command line to run */
    int no_intro;          /* skip the introduction videos */
    int verbose;
    int fixed_clock;       /* the guest's date and time start at a fixed point (repeatable test runs) */
} GameOptions;

/* run the game on the calling thread until it exits or the host asks to quit; returns the exit code */
int game_main(const GameOptions *opt);

/* check that `dir` holds the original game files this program was built from; returns NULL when it does,
 * else a sentence describing what is missing or different */
const char *game_check_dir(const char *dir);

/* the folders of the installed game `dir` (the folder the player chose): `game` gets the game as installed (BIN,
 * DATA: the C: drive), `cd` the folder of the CD image and the music.  The GOG.com release keeps them in one
 * folder; the Steam release's folder (steamapps\common\Worms) has the image and the music, and the game in
 * DriveC\WORMS below it (either folder may be chosen).  Returns 0 when `dir` is neither. */
int game_find_dirs(const char *dir, char *game, size_t ng, char *cd, size_t nc);

#ifdef __cplusplus
}
#endif
