#ifndef HENKA_CAMERA_PATH_H
#define HENKA_CAMERA_PATH_H

#include <henka/scene.h>

typedef struct henka_camera_path henka_camera_path;

typedef enum henka_camera_path_curve
{
    HENKA_CAMERA_PATH_LINEAR = 0,
    HENKA_CAMERA_PATH_EASE_IN_OUT,
    HENKA_CAMERA_PATH_CONTINUOUS
} henka_camera_path_curve;

typedef struct henka_camera_path_key
{
    double seconds;
    henka_vec3 position;
    float yaw_radians;
    float pitch_radians;
    float roll_radians;
    /* Curve leaving this key (unused for the last key). */
    henka_camera_path_curve outgoing;
} henka_camera_path_key;

/* Copies the complete authored sequence. Time starts at zero, then increases
 * strictly. One key is a valid stationary path. No fixed key count limit.
 * On failure, *out_path is unchanged; on success the caller owns the path. */
henka_result henka_camera_path_create(const henka_camera_path_key* keys,
    size_t count, henka_camera_path** out_path);
void henka_camera_path_destroy(henka_camera_path* path);

/* Samples absolute elapsed seconds (clamped at the endpoints); nonfinite
 * times fail. Linear/ease position follows a straight segment with the selected
 * timing curve; yaw/roll use shortest angular arcs and pitch is direct.
 * At a corner, linear timing has a velocity discontinuity; easing stops at
 * each key. Angles at keys are exact, and intermediate orientations are
 * continuous modulo full turns. Continuous segments use shape-preserving
 * cubic Hermite interpolation with shared velocity at adjacent continuous
 * keys, zero at endpoints and ease boundaries. A mixed linear boundary can
 * still have a velocity discontinuity. Each coordinate stays in its key
 * interval (angular channels use their shortest arc). Projection and movement settings remain
 * unchanged. The camera is never changed on failure. No sample allocations. */
henka_result henka_camera_path_sample(const henka_camera_path* path,
    double seconds, henka_camera* camera);

/* Analytic instantaneous derivative of the same timing and angular arcs.
 * Translation is in scene units per second, angular rates in radians per
 * second. Interior keys use the outgoing segment; clamped endpoints and
 * stationary paths report zero. Nonfinite results reject without publication.
 * No frame-time estimates, sampling error, or allocation. */
typedef struct henka_camera_path_motion
{
    double x,y,z;
    double yaw_radians_per_second,pitch_radians_per_second,roll_radians_per_second;
} henka_camera_path_motion;
henka_result henka_camera_path_sample_motion(const henka_camera_path* path,
    double seconds,henka_camera_path_motion* out);

/* Samples and atomically updates the existing scene-owned camera through
 * its authoritative setter, without mutating authored path data. */
henka_result henka_camera_path_apply(const henka_camera_path* path,
    double seconds, henka_scene* scene);

/* Playback is a caller-owned runtime lease, not an input handler or a
 * persisted project condition. The immutable path and scene must outlive it; callers must serialize
 * camera authority (one playback owner per scene). */
typedef struct henka_camera_path_player henka_camera_path_player;
typedef enum henka_camera_path_player_state
{
    HENKA_CAMERA_PATH_PLAYING = 0,
    HENKA_CAMERA_PATH_PAUSED,
    HENKA_CAMERA_PATH_COMPLETED,
    HENKA_CAMERA_PATH_COMMITTED,
    HENKA_CAMERA_PATH_CANCELLED,
    HENKA_CAMERA_PATH_ABANDONED
} henka_camera_path_player_state;

/* Captures the scene pose before applying the first key; failure leaves the
 * scene and output unchanged. Stationary zero-duration paths immediately
 * complete. A caller should suppress ordinary camera movement while playing,
 * paused or complete, and leave the existing application input authority in
 * charge of Escape/cancel. This API never advances project routes. */
typedef struct henka_camera_path_pose
{
    henka_vec3 position;
    float yaw_radians,pitch_radians,roll_radians;
} henka_camera_path_pose;
/* Optional pure deterministic presentation transform. The immutable
 * context must outlive the player. Only the pose can change, never lens,
 * movement settings, path clock or scene authority. */
typedef henka_result (*henka_camera_path_pose_filter)(const void* context,double elapsed,
    const henka_camera* base,henka_camera_path_pose* out);
henka_result henka_camera_path_player_begin_filtered(const henka_camera_path* path,
    henka_scene* scene,henka_camera_path_pose_filter filter,const void* context,
    henka_camera_path_player** out_player);
/* Prepare one pose without publishing or advancing time. The owner can
 * preflight/update coordinated visual state, then commit the exact
 * prepared pose without reevaluating a filter. The live camera pose is
 * checked again at commit and its current lens remains authoritative. */
henka_result henka_camera_path_player_prepare_advance(henka_camera_path_player* player,
    double delta_seconds,henka_camera* out_camera,double* out_elapsed);
henka_result henka_camera_path_player_commit_advance(henka_camera_path_player* player);
henka_result henka_camera_path_player_discard_advance(henka_camera_path_player* player);

henka_result henka_camera_path_player_begin(const henka_camera_path* path,
    henka_scene* scene, henka_camera_path_player** out_player);
henka_result henka_camera_path_player_get(const henka_camera_path_player* player,
    henka_camera_path_player_state* state, double* elapsed, double* duration);
/* Read-only ownership preflight for a coordinated visual rig transaction.
 * Expected pose is the existing lease authority; lens changes are allowed. */
henka_result henka_camera_path_player_validate_pose(const henka_camera_path_player* player);

/* Monotonic, finite nonnegative delta; elapsed only advances if the complete
 * candidate camera validates. Delta after pause/completion is rejected, not
 * silently accumulated. */
henka_result henka_camera_path_player_advance(henka_camera_path_player* player, double delta_seconds);
henka_result henka_camera_path_player_pause(henka_camera_path_player* player, bool paused);
/* Cancel restores the original pose (not lens settings). Commit requires the
 * final pose, and is separate from any authoritative project arrival grant.
 * Both refuse to clobber a pose externally modified since playback began. */
henka_result henka_camera_path_player_cancel(henka_camera_path_player* player);
henka_result henka_camera_path_player_commit(henka_camera_path_player* player);
/* Explicitly relinquish the lease without scene mutation (for external edit
 * conflicts). No action is implied by deletion; active leases cannot be
 * destroyed until committed, cancelled, or explicitly abandoned. */
henka_result henka_camera_path_player_abandon(henka_camera_path_player* player);
henka_result henka_camera_path_player_destroy(henka_camera_path_player* player);

#endif
