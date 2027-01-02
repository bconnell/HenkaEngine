#ifndef HENKA_SKELETAL_ANIMATION_H
#define HENKA_SKELETAL_ANIMATION_H

#include <henka/skeleton.h>

#define HENKA_SKELETAL_TICKS_PER_SECOND 1000U

typedef struct henka_skeletal_clip henka_skeletal_clip;

typedef enum henka_skeletal_interpolation
{
    HENKA_SKELETAL_STEP=0,
    HENKA_SKELETAL_LINEAR
} henka_skeletal_interpolation;

typedef enum henka_skeletal_playback
{
    HENKA_SKELETAL_CLAMP=0,
    HENKA_SKELETAL_LOOP,
    HENKA_SKELETAL_PING_PONG
} henka_skeletal_playback;

typedef struct henka_skeletal_key
{
    uint32_t bone;
    uint32_t tick;
    henka_transform local;
    /* Interpolation to the following key on this bone's track. */
    henka_skeletal_interpolation interpolation;
} henka_skeletal_key;

/* Owned immutable rest skeleton and ordered sparse key tracks. The duration
 * is a positive number of milliseconds. Bone IDs refer to this exact rig.
 * Empty tracks use rest; outside a keyed interval hold its nearest key.
 * Changing duration never silently removes keys. */
henka_result henka_skeletal_clip_create(const henka_skeleton* skeleton,
    uint32_t duration,henka_skeletal_clip** out);
void henka_skeletal_clip_destroy(henka_skeletal_clip* clip);
const henka_skeleton* henka_skeletal_clip_get_skeleton(const henka_skeletal_clip* clip);
uint32_t henka_skeletal_clip_get_duration(const henka_skeletal_clip* clip);
size_t henka_skeletal_clip_get_key_count(const henka_skeletal_clip* clip);
/* Sorted half-open track interval and lower-bound search, independent of the
 * number of keys on the track. Empty tracks return equal endpoints. */
henka_result henka_skeletal_clip_get_track_range(const henka_skeletal_clip* clip,
    uint32_t bone,size_t* first,size_t* end);
henka_result henka_skeletal_clip_lower_bound(const henka_skeletal_clip* clip,
    uint32_t bone,uint32_t tick,size_t* index);
henka_result henka_skeletal_clip_get_key(const henka_skeletal_clip* clip,size_t index,henka_skeletal_key* out);
henka_result henka_skeletal_clip_set_duration(henka_skeletal_clip* clip,uint32_t duration);
/* Insert or replace one bone/tick key atomically. */
henka_result henka_skeletal_clip_set_key(henka_skeletal_clip* clip,const henka_skeletal_key* key);
henka_result henka_skeletal_clip_remove_key(henka_skeletal_clip* clip,uint32_t bone,uint32_t tick);
/* Move one key; reject collisions instead of overwriting another key. */
henka_result henka_skeletal_clip_move_key(henka_skeletal_clip* clip,uint32_t bone,uint32_t from,uint32_t to);
/* Authored contact intent only; it does not constrain playback. Intervals
 * use the same millisecond clip clock, half-open [start,end). The effector
 * and strict ancestor root identify the limb; sole is in effector-local
 * coordinates, not a model/world point. Disjoint intervals on each effector
 * may meet at an endpoint. No contact is inferred from a bone name or pose. */
typedef struct henka_skeletal_contact
{
    uint32_t root,effector,start,end;
    henka_vec3 sole;
    float weight;
} henka_skeletal_contact;
size_t henka_skeletal_clip_get_contact_count(const henka_skeletal_clip* clip);
henka_result henka_skeletal_clip_get_contact(const henka_skeletal_clip* clip,
    size_t index,henka_skeletal_contact* out);
/* Insert only; reject overlaps and invalid chain/phase/weight atomically. */
henka_result henka_skeletal_clip_add_contact(henka_skeletal_clip* clip,
    const henka_skeletal_contact* contact);
henka_result henka_skeletal_clip_remove_contact(henka_skeletal_clip* clip,
    uint32_t effector,uint32_t start);
/* Exact rig compatibility (joint order, names, parent, length, rest TRS).
 * Does not compare padding, trailing name bytes or addresses. */
bool henka_skeletal_rigs_match(const henka_skeleton* a,const henka_skeleton* b);
/* Samples a 64-bit clock without overflowing the loop/ping-pong period.
 * Translation is linear and rotation uses normalized shortest-arc slerp.
 * No interpolation across loop wrap; author matching endpoints if needed.
 * Initialize pose outputs to zero before first use and destroy them when
 * finished. Matching-sized output storage is reused without allocation.
 * Output is unchanged on failure. */
henka_result henka_skeletal_clip_sample(const henka_skeletal_clip* clip,uint64_t tick,
    henka_skeletal_playback playback,henka_skeleton_pose* out);
/* Blend two compatible local poses. Optional per-bone mask has exactly
 * skeleton->count finite values in [0,1]; NULL requires mask_count==0.
 * Weight and mask combine multiplicatively. Output may alias either pose. */
henka_result henka_skeletal_pose_blend(const henka_skeleton* skeleton,
    const henka_skeleton_pose* a,const henka_skeleton_pose* b,float weight,
    const float* mask,size_t mask_count,henka_skeleton_pose* out);

#endif
