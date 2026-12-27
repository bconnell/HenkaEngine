#ifndef SANDBOX3D_NATIVE_SCENE_RELOAD_H
#define SANDBOX3D_NATIVE_SCENE_RELOAD_H
#include "object_authoring_tools.h"

/* An isolated candidate owner and its previous owner. The caller owns
 * registration slots and retires previous owners only after publication. */
typedef struct sandbox3d_native_reload_slot
{
    sandbox3d_authoring_object* previous;
    sandbox3d_authoring_object* prepared;
    size_t object_index,physics_index;
} sandbox3d_native_reload_slot;

static inline henka_result sandbox3d_native_reload_prepare_owner(
    henka_engine* engine,henka_scene* live_scene,henka_scene* candidate_scene,
    henka_physics_world* world,const char* root,const henka_scene_document_object* document_object,
    henka_physics_body_id body,sandbox3d_native_reload_slot* slot,henka_physics_editor_box_checkpoint* box)
{
    if (!engine || !live_scene || !candidate_scene || !world || !root || !document_object ||
        !slot || !slot->previous || slot->prepared || !box ||
        sandbox3d_authoring_object_has_preview(slot->previous)) return HENKA_ERROR_INVALID_STATE;
    const henka_entity entity=sandbox3d_authoring_object_get_entity(slot->previous);
    henka_result r=sandbox3d_authoring_object_restore_scene_geometry(engine,candidate_scene,entity,root,
        document_object,0U,&slot->prepared);
    if (r!=HENKA_SUCCESS) return r;
    box->body=body;box->entity=entity;
    r=sandbox3d_authoring_object_prepare_existing_box_binding(slot->prepared,world,body,live_scene);
    if (r==HENKA_SUCCESS) r=henka_scene_get_entity_transform(candidate_scene,entity,&box->transform);
    if (r==HENKA_SUCCESS) r=henka_scene_get_entity_local_bounds(candidate_scene,entity,&box->bounds);
    return r;
}

static inline void sandbox3d_native_reload_discard_owners(sandbox3d_native_reload_slot* slots,size_t count)
{
    for (size_t i=0;i<count;++i)
    {
        sandbox3d_authoring_object_unbind_physics(slots[i].prepared);
        sandbox3d_authoring_object_destroy(slots[i].prepared);
        slots[i].prepared=NULL;
    }
}

/* After the coordinator swaps scenes, verify all owner destinations and the
 * entire physics batch before any external state mutation. On success the
 * caller must update registry pointers and destroy previous owners while the
 * retired scene is still alive. No allocation or fallible call follows the
 * validated physics publication here. */
static inline henka_result sandbox3d_native_reload_publish_owners(
    henka_physics_world* world,henka_scene* live_scene,henka_scene* retired_scene,
    sandbox3d_native_reload_slot* slots,const henka_physics_editor_box_checkpoint* boxes,size_t count)
{
    if (!world || !live_scene || !retired_scene || (count && (!slots || !boxes)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
        if (!sandbox3d_authoring_object_can_retarget_scene(slots[i].previous,retired_scene) ||
            !sandbox3d_authoring_object_can_retarget_scene(slots[i].prepared,live_scene))
            return HENKA_ERROR_INVALID_STATE;
    henka_result r=henka_physics_world_apply_editor_box_checkpoints(world,live_scene,boxes,count);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0;i<count;++i)
    {
        sandbox3d_authoring_object_retarget_scene_prevalidated(slots[i].previous,retired_scene);
        sandbox3d_authoring_object_retarget_scene_prevalidated(slots[i].prepared,live_scene);
        sandbox3d_authoring_object_unbind_physics(slots[i].previous);
    }
    return HENKA_SUCCESS;
}
#endif
