#ifndef HENKA_WEATHER_TRACK_H
#define HENKA_WEATHER_TRACK_H
#include <henka/scene.h>

/* Portable authored asset; no pointers, native handles or ABI padding.
 * Tick rate is explicit and is never interpreted as wall-clock time. */
#define HENKA_WEATHER_TRACK_VERSION 1U
#define HENKA_WEATHER_TRACK_MAX_BYTES (28U+108U*HENKA_SCENE_MAX_WEATHER_KEYS)
typedef struct henka_weather_track {
    uint32_t ticks_per_second;
    uint64_t loop_period;
    size_t count;
    henka_scene_weather_key keys[HENKA_SCENE_MAX_WEATHER_KEYS];
} henka_weather_track;
henka_result henka_weather_track_validate(const henka_weather_track* track);
/* Sorted unique tick edits. Erasures precede upserts, so replacing a key
 * in a full track is permitted. The final track must start at tick zero.
 * Loop period and tick rate belong to the existing track.
 * Scratch must be disjoint from the track and edit array. */
typedef struct henka_weather_edit {
    uint64_t tick;
    bool erase;
    henka_scene_weather_key key;
} henka_weather_edit;
henka_result henka_weather_track_edit(henka_weather_track* track,henka_weather_track* scratch,
    const henka_weather_edit* edits,size_t count);
/* Explicit integer-tick playback; cursor is caller-owned. No accumulated
 * floating point time error or hidden clock. A seek/advance commits the
 * cursor only after the canonical scene weather update succeeds. */
typedef struct henka_weather_player {
    uint64_t tick;
} henka_weather_player;
henka_result henka_weather_player_seek(henka_scene* scene,const henka_weather_track* track,
    henka_weather_player* player,uint64_t tick);
henka_result henka_weather_player_advance(henka_scene* scene,const henka_weather_track* track,
    henka_weather_player* player,uint64_t delta_ticks);
/* HWTK v1: little-endian binary32/uint fields, exact length, CRC32.
 * NULL/0 returns required bytes. Track, output, required-size storage
 * and decode scratch must be disjoint for their accessed spans.
 * Destination unchanged on invalid data. CRC is not authentication. */
henka_result henka_weather_track_encode(const henka_weather_track* track,void* bytes,
    size_t capacity,size_t* required);
henka_result henka_weather_track_decode(const void* bytes,size_t size,
    henka_weather_track* track,henka_weather_track* scratch);
/* Explicit trusted-root file I/O using confined relative paths and exclusive
 * sibling temporary creation. Preexisting temporary files are preserved.
 * Load rejects overlap of the bounded read buffer, track and scratch
 * before opening the file. Caller owns valid buffers and path strings. */
henka_result henka_weather_track_save(const henka_weather_track* track,const char* root,
    const char* relative,void* bytes,size_t capacity);
henka_result henka_weather_track_load(const char* root,const char* relative,void* bytes,
    size_t capacity,henka_weather_track* track,henka_weather_track* scratch);
#endif
