#ifndef HENKA_SKELETAL_PLAYER_H
#define HENKA_SKELETAL_PLAYER_H

#include <henka/skeletal_animation.h>

/* Copyable deterministic playback cursor. Clips are borrowed and must remain
 * alive and unchanged while a cursor references them. Initialize via start;
 * callers may inspect fields but must mutate only through this API.
 * Phases are canonical clamp/loop/ping-pong elapsed ticks, not unbounded sums. */
typedef struct henka_skeletal_player
{
    const henka_skeletal_clip* active;
    const henka_skeletal_clip* incoming;
    henka_skeletal_playback active_mode;
    henka_skeletal_playback incoming_mode;
    uint64_t active_phase;
    uint64_t incoming_phase;
    uint64_t fade_duration;
    uint64_t fade_elapsed;
    bool playing;
} henka_skeletal_player;

/* Start and all cursor mutations publish only after producing a valid pose.
 * A clamp player pauses when its final endpoint is reached, unless it is
 * transitioning. Loop and ping-pong clocks never overflow uint64_t.
 * All pose outputs must be initialized owners; failure preserves both the
 * cursor and the pose. Matching-sized outputs are reused for sampling
 * and crossfades without allocating temporary poses. Destroy the pose
 * when finished. */
henka_result henka_skeletal_player_start(henka_skeletal_player* player,
    const henka_skeletal_clip* clip,henka_skeletal_playback mode,uint64_t tick,
    bool playing,henka_skeleton_pose* out);
henka_result henka_skeletal_player_sample(const henka_skeletal_player* player,henka_skeleton_pose* out);
henka_result henka_skeletal_player_set_playing(henka_skeletal_player* player,bool playing);
/* Explicit seek is rejected during a transition. */
henka_result henka_skeletal_player_seek(henka_skeletal_player* player,uint64_t tick,
    henka_skeleton_pose* out);
/* Begin a positive-duration crossfade. Incoming clip must match the exact
 * active rig. Nested fades are rejected. Paused transitions remain paused. */
henka_result henka_skeletal_player_transition(henka_skeletal_player* player,
    const henka_skeletal_clip* incoming,henka_skeletal_playback mode,uint64_t tick,
    uint64_t fade_duration,henka_skeleton_pose* out);
/* Advance clip phases independently from the blend clock. For example,
 * a planted stride can hold at zero elapsed while idle and its fade advance.
 * Incoming and fade ticks are ignored outside a transition. Pausing freezes
 * all clocks. The ordinary advance operation supplies equal ticks to all. */
henka_result henka_skeletal_player_advance_clocks(henka_skeletal_player* player,
    uint64_t active_ticks,uint64_t incoming_ticks,uint64_t fade_ticks,henka_skeleton_pose* out);
henka_result henka_skeletal_player_advance(henka_skeletal_player* player,uint64_t elapsed,
    henka_skeleton_pose* out);

/* Fractions are caller-owned offsets in [0,1) for the resulting loop phases
 * before fade promotion. Pass zero for absent and non-looping clips. Retain
 * the offsets when paused. Integer sample/seek APIs use whole ticks only. */
henka_result henka_skeletal_player_advance_subticks(henka_skeletal_player* player,
    uint64_t active_ticks,uint64_t incoming_ticks,uint64_t fade_ticks,
    double active_fraction,double incoming_fraction,henka_skeleton_pose* out);

#endif
