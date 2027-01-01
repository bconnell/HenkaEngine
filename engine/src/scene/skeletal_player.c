#include <henka/skeletal_player.h>
#include <math.h>
#include "skeletal_animation_internal.h"

static bool player_mode_valid(henka_skeletal_playback mode)
{
    return mode==HENKA_SKELETAL_CLAMP || mode==HENKA_SKELETAL_LOOP ||
        mode==HENKA_SKELETAL_PING_PONG;
}

static uint64_t player_phase(const henka_skeletal_clip* clip,henka_skeletal_playback mode,uint64_t tick)
{
    const uint64_t duration=henka_skeletal_clip_get_duration(clip);
    if (mode==HENKA_SKELETAL_CLAMP) return tick>duration?duration:tick;
    const uint64_t period=mode==HENKA_SKELETAL_LOOP?duration:2U*duration;
    return tick%period;
}

static uint64_t player_next_phase(const henka_skeletal_clip* clip,henka_skeletal_playback mode,
    uint64_t phase,uint64_t elapsed)
{
    const uint64_t duration=henka_skeletal_clip_get_duration(clip);
    if (mode==HENKA_SKELETAL_CLAMP)
        return elapsed>=duration-phase?duration:phase+elapsed;
    const uint64_t period=mode==HENKA_SKELETAL_LOOP?duration:2U*duration;
    return (phase+elapsed%period)%period;
}

static bool player_clock_valid(const henka_skeletal_clip* clip,henka_skeletal_playback mode,uint64_t phase)
{
    return clip && henka_skeletal_clip_get_duration(clip)>0U &&
        player_mode_valid(mode) && player_phase(clip,mode,phase)==phase;
}

static bool player_valid(const henka_skeletal_player* player)
{
    if (!player || !player_clock_valid(player->active,player->active_mode,player->active_phase))
        return false;
    if (!player->incoming)
        return !player->incoming_phase && !player->fade_duration && !player->fade_elapsed;
    return player_clock_valid(player->incoming,player->incoming_mode,player->incoming_phase) &&
        player->fade_duration>0U && player->fade_elapsed<player->fade_duration &&
        henka_skeletal_clips_match_owned(player->active,player->incoming);
}

static void player_pause_at_end(henka_skeletal_player* player)
{
    if (!player->incoming && player->active_mode==HENKA_SKELETAL_CLAMP &&
        player->active_phase==henka_skeletal_clip_get_duration(player->active))
        player->playing=false;
}

henka_result henka_skeletal_player_sample(const henka_skeletal_player* player,henka_skeleton_pose* out)
{
    if (!out || !player_valid(player)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!player->incoming)
        return henka_skeletal_clip_sample(player->active,player->active_phase,
            player->active_mode,out);
    return henka_skeletal_sample_pair_owned(player->active,player->active_phase,player->active_mode,
        player->incoming,player->incoming_phase,player->incoming_mode,
        0.0,0.0,player->fade_elapsed,player->fade_duration,out);
}

static henka_result player_publish(henka_skeletal_player* player,
    const henka_skeletal_player* candidate,henka_skeleton_pose* out)
{
    const henka_result r=henka_skeletal_player_sample(candidate,out);
    if (r==HENKA_SUCCESS) *player=*candidate;
    return r;
}

henka_result henka_skeletal_player_start(henka_skeletal_player* player,
    const henka_skeletal_clip* clip,henka_skeletal_playback mode,uint64_t tick,
    bool playing,henka_skeleton_pose* out)
{
    if (!player || !out || !clip || !henka_skeletal_clip_get_duration(clip) ||
        !player_mode_valid(mode)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeletal_player candidate={0};
    candidate.active=clip;candidate.active_mode=mode;
    candidate.active_phase=player_phase(clip,mode,tick);candidate.playing=playing;
    player_pause_at_end(&candidate);
    return player_publish(player,&candidate,out);
}

henka_result henka_skeletal_player_set_playing(henka_skeletal_player* player,bool playing)
{
    if (!player_valid(player)) return HENKA_ERROR_INVALID_ARGUMENT;
    player->playing=playing;
    player_pause_at_end(player);
    return HENKA_SUCCESS;
}

henka_result henka_skeletal_player_seek(henka_skeletal_player* player,uint64_t tick,henka_skeleton_pose* out)
{
    if (!out || !player_valid(player)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (player->incoming) return HENKA_ERROR_INVALID_STATE;
    henka_skeletal_player candidate=*player;
    candidate.active_phase=player_phase(candidate.active,candidate.active_mode,tick);
    player_pause_at_end(&candidate);
    return player_publish(player,&candidate,out);
}

henka_result henka_skeletal_player_transition(henka_skeletal_player* player,
    const henka_skeletal_clip* incoming,henka_skeletal_playback mode,uint64_t tick,
    uint64_t fade_duration,henka_skeleton_pose* out)
{
    if (!out || !player_valid(player) || !incoming ||
        !henka_skeletal_clip_get_duration(incoming) || !player_mode_valid(mode) || !fade_duration ||
        !henka_skeletal_clips_match_owned(player->active,incoming)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (player->incoming) return HENKA_ERROR_INVALID_STATE;
    henka_skeletal_player candidate=*player;
    candidate.incoming=incoming;candidate.incoming_mode=mode;
    candidate.incoming_phase=player_phase(incoming,mode,tick);
    candidate.fade_duration=fade_duration;candidate.fade_elapsed=0U;
    return player_publish(player,&candidate,out);
}

henka_result henka_skeletal_player_advance(henka_skeletal_player* player,uint64_t elapsed,
    henka_skeleton_pose* out)
{
    return henka_skeletal_player_advance_clocks(player,elapsed,elapsed,elapsed,out);
}

henka_result henka_skeletal_player_advance_clocks(henka_skeletal_player* player,
    uint64_t active_ticks,uint64_t incoming_ticks,uint64_t fade_ticks,henka_skeleton_pose* out)
{
    return henka_skeletal_player_advance_subticks(player,active_ticks,incoming_ticks,fade_ticks,0.0,0.0,out);
}

henka_result henka_skeletal_player_advance_subticks(henka_skeletal_player* player,
    uint64_t active_ticks,uint64_t incoming_ticks,uint64_t fade_ticks,
    double active_fraction,double incoming_fraction,henka_skeleton_pose* out)
{
    if (!out || !player_valid(player)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!isfinite(active_fraction) || active_fraction<0.0 || active_fraction>=1.0 ||
        (active_fraction!=0.0 && player->active_mode!=HENKA_SKELETAL_LOOP))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeletal_player candidate=*player;
    if (candidate.playing && (active_ticks || (candidate.incoming && (incoming_ticks || fade_ticks))))
    {
        candidate.active_phase=player_next_phase(candidate.active,candidate.active_mode,
            candidate.active_phase,active_ticks);
        if (candidate.incoming)
        {
            candidate.incoming_phase=player_next_phase(candidate.incoming,candidate.incoming_mode,
                candidate.incoming_phase,incoming_ticks);
            if (fade_ticks>=candidate.fade_duration-candidate.fade_elapsed)
            {
                candidate.active=candidate.incoming;
                candidate.active_mode=candidate.incoming_mode;
                candidate.active_phase=candidate.incoming_phase;
                active_fraction=incoming_fraction;
                incoming_fraction=0.0;
                candidate.incoming=NULL;candidate.incoming_mode=HENKA_SKELETAL_CLAMP;
                candidate.incoming_phase=0U;candidate.fade_duration=0U;candidate.fade_elapsed=0U;
            }
            else candidate.fade_elapsed+=fade_ticks;
        }
        player_pause_at_end(&candidate);
    }
    const henka_result result=henka_skeletal_sample_pair_owned(candidate.active,candidate.active_phase,
        candidate.active_mode,candidate.incoming,candidate.incoming_phase,candidate.incoming_mode,
        active_fraction,incoming_fraction,candidate.fade_elapsed,candidate.fade_duration,out);
    if (result==HENKA_SUCCESS) *player=candidate;
    return result;
}
