#ifndef SANDBOX3D_DOOR_STATE_BINDING_H
#define SANDBOX3D_DOOR_STATE_BINDING_H
#include <henka/scene_document.h>
#include <henka/script_state.h>
#include <henka/script.h>
/* Project-owned native Boolean. The scene document retains motion authority,
 * and this explicit persistent projection never grants scripts the write. */
typedef struct sandbox3d_door_state_binding
{
    henka_scene_document_id door_id;
    henka_script_state_identity project;
    uint32_t key;
} sandbox3d_door_state_binding;
static inline bool sandbox3d_door_state_key_matches(const sandbox3d_door_state_binding* b,
    henka_script_state_identity id,uint32_t key)
{
    return b->project.entity_id==id.entity_id&&b->project.behavior_id==id.behavior_id&&b->key==key;
}
/* Shared admission for coordinator and Play, not a second store. */
static inline henka_result sandbox3d_door_states_validate(const henka_scene_document* document,
    const henka_script_state_store* store,const henka_script_project_state_grant* grants,size_t grant_count,
    const sandbox3d_door_state_binding* bindings,size_t count)
{
    if(!document||(count&&(!bindings||!store))||(grant_count&&!grants))return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<count;++i)
    {
        const sandbox3d_door_state_binding* b=&bindings[i];
        henka_scene_document_object object;
        if(!b->door_id||!b->project.entity_id||!b->project.behavior_id||!b->key||
           henka_scene_document_get_object(document,b->door_id,&object)!=HENKA_SUCCESS||
           !object.hinged_door.enabled)return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t k=0;k<i;++k)
            if(bindings[k].door_id==b->door_id||sandbox3d_door_state_key_matches(
                b,bindings[k].project,bindings[k].key))return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t k=0;k<grant_count;++k)
        {
            const henka_script_project_state_grant* g=&grants[k];
            if(sandbox3d_door_state_key_matches(b,g->project,g->project_key)&&
                (g->write||g->type!=HENKA_SCRIPT_STATE_VALUE_BOOL))return HENKA_ERROR_INVALID_ARGUMENT;
        }
        henka_script_state_value v;bool present;
        const henka_result r=henka_script_state_store_get(store,b->project,b->key,&v,&present);
        if(r!=HENKA_SUCCESS)return r;
        if(present&&v.type!=HENKA_SCRIPT_STATE_VALUE_BOOL)return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}
#endif
