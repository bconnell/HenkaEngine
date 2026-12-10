#ifndef HENKA_CONTROLLER2D_SCENE_H
#define HENKA_CONTROLLER2D_SCENE_H

#include <henka/physics2d.h>
#include <henka/scene.h>

/* Steps a root planar entity using the canonical scene transform. Collider
 * half extents are already world units and remain axis aligned. Reject
 * locked entities, nonplanar transforms and any scene with linked 3D
 * physics, until per-entity transform-writer ownership is available.
 * State and motion are published only after successful scene mutation. */
henka_result henka_controller2d_step_scene(henka_scene* scene, henka_entity entity,
    const henka_controller2d_config* config, const henka_physics2d_box* boxes, size_t count,
    henka_controller2d_input input, float dt, henka_controller2d_state* state,
    henka_physics2d_motion* out_motion);

#endif
