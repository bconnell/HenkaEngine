#ifndef HENKA_SKELETON_H
#define HENKA_SKELETON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <henka/math.h>
#include <henka/result.h>

#define HENKA_SKELETON_MAX_BONES 128U
#define HENKA_SKELETON_NAME_BYTES 48U
#define HENKA_SKELETON_NO_PARENT UINT32_MAX

/* Ordered rigid-joint hierarchy. Bone indices remain stable on append,
 * replacement and tail removal. Every parent precedes its child. Names
 * are unique ASCII identifiers, 1-47 bytes. Local +Y is the bone axis.
 * Rest and pose transforms require unit scale and unit quaternions. */
typedef struct henka_skeleton_bone
{
    char name[HENKA_SKELETON_NAME_BYTES];
    uint32_t parent;
    henka_transform rest;
    float length;
} henka_skeleton_bone;

typedef struct henka_skeleton
{
    size_t count;
    henka_skeleton_bone bones[HENKA_SKELETON_MAX_BONES];
} henka_skeleton;

typedef struct henka_skeleton_pose
{
    size_t count;
    henka_transform local[HENKA_SKELETON_MAX_BONES];
} henka_skeleton_pose;

typedef struct henka_skeleton_palette
{
    size_t count;
    henka_mat4 rest_global[HENKA_SKELETON_MAX_BONES];
    henka_mat4 pose_global[HENKA_SKELETON_MAX_BONES];
    henka_mat4 skin[HENKA_SKELETON_MAX_BONES];
} henka_skeleton_palette;

/* Zero initialization is a valid empty authoring skeleton. Evaluation
 * requires at least one joint. Edits are transactional. Callers own any
 * dependent binding/clip migration before changing a referenced skeleton. */
bool henka_skeleton_transform_valid(henka_transform transform);
bool henka_skeleton_validate(const henka_skeleton* skeleton);
henka_result henka_skeleton_append(henka_skeleton* skeleton,
    const henka_skeleton_bone* bone,uint32_t* out_index);
henka_result henka_skeleton_replace(henka_skeleton* skeleton,uint32_t index,
    const henka_skeleton_bone* bone);
henka_result henka_skeleton_remove_last(henka_skeleton* skeleton);
henka_result henka_skeleton_rest_pose(const henka_skeleton* skeleton,henka_skeleton_pose* out);
bool henka_skeleton_pose_validate(const henka_skeleton* skeleton,const henka_skeleton_pose* pose);
/* Column-major model-space palette: posed global * inverse rest global.
 * Output is unchanged on failure. A NULL pose evaluates the rest pose.
 * Skeleton, pose and output storage must not overlap. */
henka_result henka_skeleton_evaluate(const henka_skeleton* skeleton,
    const henka_skeleton_pose* pose,henka_skeleton_palette* out);

/* Model-space joint origin and local +Y bone tip, evaluated from the
 * same hierarchy as the skin palette. No output mutation on failure. */
typedef struct henka_skeleton_segment
{
    henka_vec3 origin;
    henka_vec3 tip;
} henka_skeleton_segment;
typedef struct henka_skeleton_segments
{
    size_t count;
    henka_skeleton_segment bones[HENKA_SKELETON_MAX_BONES];
} henka_skeleton_segments;
henka_result henka_skeleton_evaluate_segments(const henka_skeleton* skeleton,
    const henka_skeleton_pose* pose,henka_skeleton_segments* out);

/* Caller-budgeted cyclic coordinate descent, targeting the model-space +Y tip of
 * an effector. The root must be an ancestor (or the effector itself).
 * Only local rotations on that chain change. Optional limits are indexed
 * by bone, one maximum shortest-arc deviation from rest in [0, pi].
 * Zero locks a joint at rest. No heap allocation. A reachable target is
 * not guaranteed; success returns the best valid constrained pose and
 * a measured residual. Iterations are a caller-selected positive effort
 * budget, not an engine ceiling; no-improvement passes stop early.
 * Invalid input or range error preserves outputs. The output pose may
 * alias the input pose, permitting further refinement. */
typedef struct henka_skeleton_ik_desc
{
    uint32_t root;
    uint32_t effector;
    henka_vec3 target;
    float tolerance;
    uint32_t iterations;
    const float* max_rest_angle;
    size_t limit_count;
} henka_skeleton_ik_desc;
typedef enum henka_skeleton_ik_stop_reason
{
    HENKA_SKELETON_IK_REACHED=0,
    HENKA_SKELETON_IK_STAGNATED,
    HENKA_SKELETON_IK_EFFORT_EXHAUSTED,
    HENKA_SKELETON_IK_OUTPUT_PRECISION
} henka_skeleton_ik_stop_reason;

typedef struct henka_skeleton_ik_report
{
    bool reached;
    uint32_t iterations;
    double residual;
    henka_skeleton_ik_stop_reason stop_reason;
} henka_skeleton_ik_report;
henka_result henka_skeleton_solve_ik(const henka_skeleton* skeleton,
    const henka_skeleton_pose* input,const henka_skeleton_ik_desc* desc,
    henka_skeleton_pose* out,henka_skeleton_ik_report* report);

/* Absolute model-space position and/or model-space rotation delta on
 * one joint, converted through the actual posed parent. All other local
 * transforms are preserved. Output may alias input; failure preserves it. */
henka_result henka_skeleton_pose_transform_joint(const henka_skeleton* skeleton,
    const henka_skeleton_pose* input,uint32_t bone,const henka_vec3* model_position,
    const henka_quat* model_rotation_delta,henka_skeleton_pose* out);

#endif
