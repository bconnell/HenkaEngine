#include <henka/skeletal_player.h>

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
        henka_skeletal_rigs_match(henka_skeletal_clip_get_skeleton(player->active),
            henka_skeletal_clip_get_skeleton(player->incoming));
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
    henka_skeleton_pose candidate={0};
    henka_result r=henka_skeletal_clip_sample(player->active,player->active_phase,
        player->active_mode,&candidate);
    if (r==HENKA_SUCCESS && player->incoming)
    {
        henka_skeleton_pose incoming={0};
        r=henka_skeletal_clip_sample(player->incoming,player->incoming_phase,
            player->incoming_mode,&incoming);
        if (r==HENKA_SUCCESS)
        {
            const float weight=(float)((double)player->fade_elapsed/(double)player->fade_duration);
            r=henka_skeletal_pose_blend(henka_skeletal_clip_get_skeleton(player->active),
                &candidate,&incoming,weight,NULL,0U,&candidate);
        }
        henka_skeleton_pose_destroy(&incoming);
    }
    if (r==HENKA_SUCCESS)
    {
        henka_skeleton_pose_destroy(out);
        *out=candidate;
    }
    else henka_skeleton_pose_destroy(&candidate);
    return r;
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
        !henka_skeletal_rigs_match(henka_skeletal_clip_get_skeleton(player->active),
            henka_skeletal_clip_get_skeleton(incoming))) return HENKA_ERROR_INVALID_ARGUMENT;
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
    if (!out || !player_valid(player)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeletal_player candidate=*player;
    if (candidate.playing && elapsed)
    {
        candidate.active_phase=player_next_phase(candidate.active,candidate.active_mode,
            candidate.active_phase,elapsed);
        if (candidate.incoming)
        {
            candidate.incoming_phase=player_next_phase(candidate.incoming,candidate.incoming_mode,
                candidate.incoming_phase,elapsed);
            if (elapsed>=candidate.fade_duration-candidate.fade_elapsed)
            {
                candidate.active=candidate.incoming;
                candidate.active_mode=candidate.incoming_mode;
                candidate.active_phase=candidate.incoming_phase;
                candidate.incoming=NULL;candidate.incoming_mode=HENKA_SKELETAL_CLAMP;
                candidate.incoming_phase=0U;candidate.fade_duration=0U;candidate.fade_elapsed=0U;
            }
            else candidate.fade_elapsed+=elapsed;
        }
        player_pause_at_end(&candidate);
    }
    return player_publish(player,&candidate,out);
}
