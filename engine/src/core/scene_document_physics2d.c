#include <henka/scene_document2d.h>
#include <henka/memory.h>
#include <string.h>

static henka_result physics_authoring_leaf(const henka_scene_document* document,
    const henka_scene_document_object* o,bool unit_scale)
{
    henka_scene2d_transform pose;
    if (!o->sprite2d.enabled || o->audio.enabled || o->interaction.enabled || o->parallax2d_enabled || o->particle2d_enabled ||
        o->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene2d_transform_decode(&o->transform,&pose)!=HENKA_SUCCESS ||
        (unit_scale && (pose.scale.x!=1 || pose.scale.y!=1))) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<henka_scene_document_get_object_count(document);++i)
    {
        henka_scene_document_object child;
        henka_result r=henka_scene_document_get_object_at(document,i,&child);
        if (r!=HENKA_SUCCESS) return r;
        if (child.parent_id==o->id) return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_prepare_initial_physics(const henka_scene_document* document,
    const char* root,henka_world2d* initial,henka_world2d_config* config,bool* has_world)
{
    if (!document || !root || !*root || !initial || !config || !has_world)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_document_validate(document);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene_document_object player={0};
    size_t controllers=0,coupled_controllers=0;
    for (size_t i=0;i<henka_scene_document_get_object_count(document);++i)
    {
        henka_scene_document_object o;
        r=henka_scene_document_get_object_at(document,i,&o);
        if (r!=HENKA_SUCCESS) return r;
        if (o.player2d.enabled)
        {
            if (player.player2d.enabled) return HENKA_ERROR_INVALID_STATE;
            player=o;
        }
        if (o.controller2d.enabled)
        {
            if (++controllers>HENKA_PLAY2D_MAX_CONTROLLERS) return HENKA_ERROR_LIMIT;
            if (o.controller2d.collision_layer) ++coupled_controllers;
            r=physics_authoring_leaf(document,&o,false);
            if (r!=HENKA_SUCCESS) return r;
        }
    }
    if (controllers && !player.player2d.enabled) return HENKA_ERROR_INVALID_STATE;
    const bool coupled=player.player2d.collision_layer!=0U;
    if (coupled_controllers!=(coupled?controllers:0U)) return HENKA_ERROR_INVALID_STATE;
    if (player.player2d.enabled)
    {
        r=physics_authoring_leaf(document,&player,false);
        if (r!=HENKA_SUCCESS) return r;
    }
    if (!player.player2d.physics_world_path[0])
    {
        memset(initial,0,sizeof(*initial));*config=(henka_world2d_config){0};*has_world=false;
        return HENKA_SUCCESS;
    }
    henka_world2d* candidate=henka_calloc(1U,sizeof(*candidate));
    henka_world2d* scratch=henka_calloc(1U,sizeof(*scratch));
    void* bytes=henka_malloc(HENKA_WORLD2D_CHECKPOINT_MAX_BYTES);
    henka_world2d_config next={0};
    r=HENKA_ERROR_OUT_OF_MEMORY;
    if (!candidate || !scratch || !bytes) goto cleanup;
    r=henka_world2d_checkpoint_load_file(root,player.player2d.physics_world_path,bytes,
        HENKA_WORLD2D_CHECKPOINT_MAX_BYTES,candidate,scratch,&next);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (candidate->tick || candidate->contact_count || candidate->event_count || candidate->warm_count ||
        candidate->warm_dt!=0 || next.dt!=1.0f/(float)HENKA_PLAY2D_HZ)
    {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
    if (coupled && candidate->body_count+controllers+1U>HENKA_WORLD2D_MAX_BODIES)
    {r=HENKA_ERROR_LIMIT;goto cleanup;}
    for (size_t i=0;i<candidate->body_count;++i)
    {
        henka_world2d_body* b=&candidate->bodies[i];
        henka_scene_document_object o;
        if (b->asleep || b->quiet_ticks || b->force.x!=0 || b->force.y!=0 || b->torque!=0 ||
            henka_scene_document_get_object(document,b->id,&o)!=HENKA_SUCCESS ||
            o.player2d.enabled || o.controller2d.enabled)
        {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
        r=physics_authoring_leaf(document,&o,true);
        if (r!=HENKA_SUCCESS) goto cleanup;
        henka_scene2d_transform pose;
        r=henka_scene2d_transform_decode(&o.transform,&pose);
        if (r!=HENKA_SUCCESS) goto cleanup;
        b->position=pose.position;b->angle=pose.rotation_radians;
    }
    r=henka_world2d_validate(candidate,&next);
    if (r==HENKA_SUCCESS) {*initial=*candidate;*config=next;*has_world=true;}
cleanup:
    henka_free(bytes);henka_free(scratch);henka_free(candidate);
    return r;
}

