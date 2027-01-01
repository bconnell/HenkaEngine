#ifndef HENKA_SKELETAL_ANIMATION_INTERNAL_H
#define HENKA_SKELETAL_ANIMATION_INTERNAL_H

#include <henka/skeletal_animation.h>

/* Only immutable, validated clip owners may use this comparison path. */
bool henka_skeletal_clips_match_owned(const henka_skeletal_clip* a,const henka_skeletal_clip* b);
henka_result henka_skeletal_sample_pair_owned(const henka_skeletal_clip* a,uint64_t tick_a,
    henka_skeletal_playback mode_a,const henka_skeletal_clip* b,uint64_t tick_b,
    henka_skeletal_playback mode_b,double fraction_a,double fraction_b,
    uint64_t elapsed,uint64_t duration,henka_skeleton_pose* out);

#endif
