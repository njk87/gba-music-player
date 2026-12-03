#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "counts.h"

enum Ending { LOOP, NATURAL, TIMED, WAVE };
enum Sort { SOUNDTRACK, ALPHABETICAL, RECENT };
typedef struct {
    const char *title;
    const void *header;
    uint16_t key;
    uint32_t frames;
    uint32_t end_tick;
    enum Ending ending;
} Track;
/* 4bpp tile sheets are packed by tools/covers.py. */
typedef struct {
    uint16_t sky_palette[16], icon_palette[16], hero_palette[16];
    uint16_t scene[28*6*16], icon[3*3*16], poses[][64*16];
} Cover;
enum CoverSlot { RAYQUAZA, CHARIZARD };
typedef struct {
    const char *title;
    uint16_t first, count, accent, slot;
    const Cover *cover;
} Album;
extern const Album albums[ALBUM_COUNT];
extern const Track tracks[TRACK_COUNT];
extern const uint16_t track_alpha[TRACK_COUNT], album_alpha[ALBUM_COUNT];
#define SAVE_KEYS 2048
extern uint8_t likes[SAVE_KEYS / 8];
extern uint16_t recency[SAVE_KEYS];
bool remember_play(unsigned key);
void load_likes(void);
bool toggle_like(unsigned key);
static inline bool liked(unsigned key) { return (likes[key >> 3] >> (key & 7)) & 1; }

#define REG16(a) (*(volatile uint16_t *)(a))
enum { A=1, B=2, SELECT=4, START=8, RIGHT=16, LEFT=32, UP=64, DOWN=128, R=256, L=512 };
enum Screen { HOME, ALBUM_LIST, TRACK_LIST, NOW };
enum { ALL=-2, LIKED=-1 };
typedef struct {
    enum Screen screen, back;
    int home, album, collection, cursor, current, queue_source, position, length;
    unsigned elapsed, notice;
    bool shuffle, paused, save_failed;
    enum Sort track_sort, album_sort;
    bool fading, seeking;
} Player;
extern Player player;
extern uint16_t visible_tracks[TRACK_COUNT];
extern uint16_t visible_albums[ALBUM_COUNT];
extern int visible_count;
void display_init(void);
void cover_frame(void);
void silent_frame(void);
void draw(void);
