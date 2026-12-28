#ifndef SANDBOX3D_NATIVE_SCENE_RELOAD_H
#define SANDBOX3D_NATIVE_SCENE_RELOAD_H
#include "object_authoring_tools.h"

/* A persistent panel preference holds no mesh reference. Pending input
 * and queued deformation work still belong to the outgoing owner. */
static inline bool sandbox3d_native_surface_busy(
    const sandbox3d_sculpt_capture* sculpt, const sandbox3d_projection_stroke* projection,
    bool projection_armed, bool skin_active, bool skin_closing)
{
    return sculpt->armed || sculpt->active || projection_armed ||
        projection->active || skin_active || skin_closing;
}

/* A persisted native render owner is independent of simulation. Only a
 * deliberately authored, contact-free static root BOX that exactly tracks
 * the editable mesh bounds participates in the editor's box-physics bridge.
 * Other authored body shapes/configurations belong to the independent Play
 * coordinator; visual-only owners never acquire a hidden physical proxy.
 * No padding is added to a valid zero-thickness render mesh. */
static inline henka_result sandbox3d_native_editor_attach_saved_box(
    henka_scene* scene,henka_physics_world* world,sandbox3d_authoring_object* owner,
    const henka_scene_document_object* object,henka_physics_body_id* out_body)
{
    if (!scene || !world || !owner || !object || !out_body)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out_body=HENKA_INVALID_PHYSICS_BODY_ID;
    if (!object->physics.enabled || object->physics.body_type!=HENKA_PHYSICS_BODY_STATIC ||
        object->physics.shape!=HENKA_PHYSICS_SHAPE_BOX || object->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        object->physics.is_trigger)
        return HENKA_SUCCESS;
    henka_bounds bounds;
    henka_transform transform;
    const henka_entity entity=sandbox3d_authoring_object_get_entity(owner);
    if (henka_scene_get_entity_local_bounds(scene,entity,&bounds)!=HENKA_SUCCESS ||
        henka_scene_get_entity_world_transform(scene,entity,&transform)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_STATE;
    /* Custom offsets or collider sizes are intentionally not replaced by
     * mesh bounds. They still remain in the persisted Play document. */
    if (bounds.center.x!=object->physics.collider_offset.x ||
        bounds.center.y!=object->physics.collider_offset.y ||
        bounds.center.z!=object->physics.collider_offset.z ||
        bounds.extents.x!=object->physics.box_half_extents.x ||
        bounds.extents.y!=object->physics.box_half_extents.y ||
        bounds.extents.z!=object->physics.box_half_extents.z)
        return HENKA_SUCCESS;
    henka_physics_body_desc desc={0};
    desc.type=object->physics.body_type;
    desc.transform=transform;
    desc.mass=object->physics.mass;
    desc.material=object->physics.material;
    desc.collider=henka_physics_collider_box(object->physics.box_half_extents);
    desc.collider.offset=object->physics.collider_offset;
    desc.collider.layer=object->physics.layer;
    desc.collider.mask=object->physics.mask;
    desc.linked_scene=scene;
    desc.linked_entity=entity;
    if (henka_physics_collider_validate(desc.collider,transform)!=HENKA_SUCCESS)
        return HENKA_SUCCESS;
    henka_result result=henka_physics_body_create(world,&desc,out_body);
    if (result==HENKA_SUCCESS)
    {
        result=sandbox3d_authoring_object_bind_physics(owner,world,*out_body);
        if (result!=HENKA_SUCCESS)
        {
            (void)henka_physics_body_destroy(world,*out_body);
            *out_body=HENKA_INVALID_PHYSICS_BODY_ID;
        }
    }
    return result;
}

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
    /* No editor body was requested. Restore the editable render owner
     * without silently creating or requiring a physics binding. */
    if (body==HENKA_INVALID_PHYSICS_BODY_ID) return HENKA_SUCCESS;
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
    sandbox3d_native_reload_slot* slots,const henka_physics_editor_box_checkpoint* boxes,size_t count,size_t box_count)
{
    if (!world || !live_scene || !retired_scene || (count && !slots) ||
        (box_count && !boxes) || box_count>count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
        if (!sandbox3d_authoring_object_can_retarget_scene(slots[i].previous,retired_scene) ||
            !sandbox3d_authoring_object_can_retarget_scene(slots[i].prepared,live_scene))
            return HENKA_ERROR_INVALID_STATE;
    henka_result r=henka_physics_world_apply_editor_box_checkpoints(world,live_scene,boxes,box_count);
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
