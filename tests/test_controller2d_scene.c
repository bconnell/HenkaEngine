#include <henka/controller2d_scene.h>
#include <henka/scene2d.h>
#include <henka/scene2d_runtime.h>
#include "../engine/src/scene/scene_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
int main(void)
{
    henka_scene* scene=NULL;
    henka_scene* clone=NULL;
    henka_entity entity, parent;
    henka_transform transform, after;
    henka_scene2d_transform planar={{0,2},0.3f,{1,1},3};
    henka_physics2d_box floor_box={{0,-1},{20,1},1,1,false,false};
    henka_controller2d_config config={HENKA_CONTROLLER2D_PLATFORMER,{0.5f,0.5f},4,20,20,7,30,1,3,3};
    henka_controller2d_state state={0}, saved;
    henka_physics2d_motion motion={0};
    const henka_controller2d_input idle={{0,0},false,false};
    uint64_t revision;
    bool linked=false;
    int code=1;
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    entity=henka_scene_create_entity(scene); parent=henka_scene_create_entity(scene);
    CHECK(entity!=HENKA_INVALID_ENTITY && parent!=HENKA_INVALID_ENTITY);
    CHECK(henka_scene2d_transform_encode(&planar,&transform)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_local_transform(scene,entity,transform)==HENKA_SUCCESS);
    for (int tick=0;tick<120;++tick)
        CHECK(henka_controller2d_step_scene(scene,entity,&config,&floor_box,1,idle,1.0f/60.0f,&state,&motion)==HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_local_transform(scene,entity,&after)==HENKA_SUCCESS);
    CHECK(state.grounded && fabsf(after.position.y-0.5f)<0.001f && after.position.z==3 &&
        fabsf(after.rotation.z-transform.rotation.z)<0.00001f && after.scale.z==1);
    saved=state; revision=henka_scene_get_render_revision(scene);
    CHECK(henka_scene_acquire_physics_link(scene)==HENKA_SUCCESS);
    linked=true;
    CHECK(henka_controller2d_step_scene(scene,entity,&config,&floor_box,1,idle,1.0f/60.0f,&state,&motion)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_scene_get_render_revision(scene)==revision && memcmp(&saved,&state,sizeof(state))==0);
    henka_scene_release_physics_link(scene); linked=false;
    CHECK(henka_scene_set_entity_parent(scene,entity,parent,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    revision=henka_scene_get_render_revision(scene);
    CHECK(henka_controller2d_step_scene(scene,entity,&config,&floor_box,1,idle,1.0f/60.0f,&state,&motion)==HENKA_ERROR_INVALID_STATE);
    CHECK(henka_scene_get_render_revision(scene)==revision && memcmp(&saved,&state,sizeof(state))==0);
    {
        henka_scene_sprite2d sprite = {{64,64,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},
            {1,1,1,1},42,0,2,3}, read;
        henka_sprite2d_item items[2], saved_items[2];
        henka_sprite2d_draw draws[2];
        henka_sprite2d_batch batches[2];
        henka_camera camera = {0};
        const henka_camera2d_viewport viewport = {640,480};
        size_t n, d, b;
        CHECK(!henka_scene_has_entity_sprite2d(scene,entity));
        revision=henka_scene_get_render_revision(scene);
        CHECK(henka_scene_set_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS);
        CHECK(henka_scene_get_render_revision(scene)==revision+1U);
        CHECK(henka_scene_set_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS);
        CHECK(henka_scene_get_render_revision(scene)==revision+1U);
        CHECK(henka_scene_get_entity_sprite2d(scene,entity,&read)==HENKA_SUCCESS && read.texture_key==42);
        CHECK(henka_scene_collect_sprite2d(scene,NULL,0,&n)==HENKA_SUCCESS && n==1);
        memset(items,0xa5,sizeof(items)); memcpy(saved_items,items,sizeof(items));
        CHECK(henka_scene_collect_sprite2d(scene,items,0,&n)==HENKA_ERROR_LIMIT && n==1);
        CHECK(memcmp(items,saved_items,sizeof(items))==0);
        CHECK(henka_scene_collect_sprite2d(scene,items,2,&n)==HENKA_SUCCESS && n==1);
        CHECK(items[0].entity_id==entity && items[0].world.position.z==3 && items[0].visible);
        camera.position.z=10; camera.near_plane=0.1f; camera.far_plane=100;
        camera.movement_speed=5; camera.fast_movement_multiplier=2;
        CHECK(henka_camera2d_configure(&camera,viewport,(henka_vec2){0,0},6)==HENKA_SUCCESS);
        CHECK(henka_sprite2d_prepare(&camera,viewport,items,n,draws,batches,2,&d,&b)==HENKA_SUCCESS && d==1 && b==1);
        CHECK(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
        henka_entity picked=HENKA_INVALID_ENTITY;
        revision=henka_scene_get_render_revision(scene);
        CHECK(henka_scene_pick_sprite2d(scene,viewport,(henka_vec2){320,200},items,draws,batches,2,&n,&picked)==HENKA_SUCCESS);
        CHECK(n==1U && picked==entity && henka_scene_get_render_revision(scene)==revision);
        CHECK(henka_scene_pick_sprite2d(scene,viewport,(henka_vec2){320,200},NULL,NULL,NULL,0,&n,&picked)==HENKA_ERROR_LIMIT);
        CHECK(n==1U && picked==entity);
        n=77U;
        CHECK(henka_scene_pick_sprite2d(scene,viewport,(henka_vec2){NAN,200},items,draws,batches,2,&n,&picked)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(n==77U && picked==entity);
        henka_scene_sprite2d upper=sprite;
        upper.layer=3;
        CHECK(henka_scene_set_entity_sprite2d(scene,parent,&upper)==HENKA_SUCCESS);
        CHECK(henka_scene_pick_sprite2d(scene,viewport,(henka_vec2){320,220},items,draws,batches,2,&n,&picked)==HENKA_SUCCESS);
        CHECK(n==2U && picked==parent);
        CHECK(henka_scene_set_entity_sprite2d(scene,parent,NULL)==HENKA_SUCCESS);
        CHECK(henka_scene_set_entity_renderer_enabled(scene,entity,false)==HENKA_SUCCESS);
        CHECK(henka_scene_collect_sprite2d(scene,items,2,&n)==HENKA_SUCCESS && !items[0].visible);
        CHECK(henka_scene_pick_sprite2d(scene,viewport,(henka_vec2){320,200},items,draws,batches,2,&n,&picked)==HENKA_SUCCESS);
        CHECK(n==1U && picked==HENKA_INVALID_ENTITY);
        CHECK(henka_scene_set_entity_renderer_enabled(scene,entity,true)==HENKA_SUCCESS);
        CHECK(henka_scene_clone(scene,&clone)==HENKA_SUCCESS);
        CHECK(henka_scene_get_entity_sprite2d(clone,entity,&read)==HENKA_SUCCESS && read.texture_key==42);
        CHECK(henka_scene_set_entity_sprite2d(clone,entity,NULL)==HENKA_SUCCESS);
        CHECK(henka_scene_has_entity_sprite2d(scene,entity) && !henka_scene_has_entity_sprite2d(clone,entity));
        revision=henka_scene_get_render_revision(scene);
        sprite.region.width=0;
        CHECK(henka_scene_set_entity_sprite2d(scene,entity,&sprite)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(henka_scene_get_render_revision(scene)==revision);
        CHECK(henka_scene_get_entity_sprite2d(scene,entity,&read)==HENKA_SUCCESS && read.region.width==16);
        {
            henka_transform nonplanar=henka_transform_identity();
            nonplanar.scale.z=2;
            CHECK(henka_scene_set_entity_local_transform(scene,entity,nonplanar)==HENKA_SUCCESS);
            memcpy(saved_items,items,sizeof(items));
            CHECK(henka_scene_collect_sprite2d(scene,items,2,&n)==HENKA_ERROR_INVALID_ARGUMENT);
            CHECK(memcmp(items,saved_items,sizeof(items))==0);
        }
        henka_scene_destroy_entity(scene,entity);
        CHECK(!henka_scene_has_entity_sprite2d(scene,entity));
        entity=henka_scene_create_entity(scene);
        CHECK(entity!=HENKA_INVALID_ENTITY && !henka_scene_has_entity_sprite2d(scene,entity));
        CHECK(henka_scene_collect_sprite2d(scene,NULL,0,&n)==HENKA_SUCCESS && n==0);
        CHECK(henka_scene_pick_sprite2d(scene,viewport,(henka_vec2){320,200},NULL,NULL,NULL,0,&n,&picked)==HENKA_SUCCESS);
        CHECK(n==0U && picked==HENKA_INVALID_ENTITY);
    }
    {
        /* Exercise allocation growth, unused slots, and a reused slot.
         * None may inherit an optional sprite from earlier heap contents. */
        henka_entity entities[40];
        henka_scene_sprite2d sprite = {{64,64,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false},
            {1,1,1,1},42,0,0,0};
        size_t n=99U;
        for (size_t i=0U;i<40U;++i)
        {
            entities[i]=henka_scene_create_entity(scene);
            CHECK(entities[i]!=HENKA_INVALID_ENTITY);
            CHECK(!henka_scene_has_entity_sprite2d(scene,entities[i]));
        }
        CHECK(henka_scene_collect_sprite2d(scene,NULL,0,&n)==HENKA_SUCCESS && n==0U);
        CHECK(henka_scene_set_entity_sprite2d(scene,entities[8],&sprite)==HENKA_SUCCESS);
        CHECK(henka_scene_collect_sprite2d(scene,NULL,0,&n)==HENKA_SUCCESS && n==1U);
        henka_scene_destroy_entity(scene,entities[8]);
        entity=henka_scene_create_entity(scene);
        CHECK(entity!=HENKA_INVALID_ENTITY && entity!=entities[8]);
        CHECK(!henka_scene_has_entity_sprite2d(scene,entity));
        CHECK(henka_scene_collect_sprite2d(scene,NULL,0,&n)==HENKA_SUCCESS && n==0U);
    }

    {
        const henka_sprite2d_frame idle_frames[]={{10,2}};
        const henka_sprite2d_frame run_frames[]={{20,1},{30,2}};
        const henka_animation2d_state_def states[]={
            {1,idle_frames,1,HENKA_SPRITE2D_LOOP},{2,run_frames,2,HENKA_SPRITE2D_LOOP}};
        const henka_animation2d_transition rules[]={{1,2,0,1,0,5,false}};
        const henka_animation2d_graph graph={states,2,rules,1};
        const henka_animation2d_region_binding bindings[]={
            {10,42,{64,64,0,0,16,16,16.0f,{0.5f,0.5f},false,false,false}},
            {20,42,{64,64,16,0,16,16,16.0f,{0.5f,0.5f},false,false,false}},
            {30,43,{64,64,32,0,16,16,16.0f,{0.5f,0.5f},false,false,false}}};
        henka_scene_sprite2d sprite={bindings[0].region,{0.5f,1,1,1},42,0,2,3}, read;
        henka_animation2d_state current,next;
        henka_animation2d_step_result step;
        henka_sprite2d_sample sample;
        henka_sprite2d_event events[4];
        henka_sprite2d_item items[1];
        uint64_t count;
        size_t n;
        CHECK(henka_scene_set_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS);
        CHECK(henka_animation2d_start(&graph,1,&current,&sample)==HENKA_SUCCESS);
        revision=henka_scene_get_render_revision(scene);
        CHECK(henka_scene_apply_sprite2d_sample(scene,entity,&sample,bindings,3)==HENKA_SUCCESS);
        CHECK(henka_scene_get_render_revision(scene)==revision);
        CHECK(henka_animation2d_step(&graph,&current,1,1,events,4,&count,&next,&step)==HENKA_SUCCESS);
        CHECK(step.transitioned && next.state_id==2 && step.sample.region_id==30 && count==1);
        CHECK(henka_scene_apply_sprite2d_sample(scene,entity,&step.sample,bindings,3)==HENKA_SUCCESS);
        CHECK(henka_scene_get_render_revision(scene)==revision+1U);
        CHECK(henka_scene_get_entity_sprite2d(scene,entity,&read)==HENKA_SUCCESS &&
            read.texture_key==43 && read.region.x==32 && read.tint.x==0.5f && read.layer==2 && read.order==3);
        CHECK(henka_scene_collect_sprite2d(scene,items,1,&n)==HENKA_SUCCESS &&
            n==1U && items[0].texture_key==43 && items[0].region.x==32);
        revision=henka_scene_get_render_revision(scene);
        CHECK(henka_scene_apply_sprite2d_sample(scene,entity,&step.sample,bindings,2)==HENKA_ERROR_ASSET_SOURCE);
        CHECK(henka_scene_get_render_revision(scene)==revision);
        CHECK(henka_scene_get_entity_sprite2d(scene,entity,&read)==HENKA_SUCCESS && read.texture_key==43);
        CHECK(henka_scene_set_entity_sprite2d(scene,entity,NULL)==HENKA_SUCCESS);
    }
    code=0;
cleanup:
    if (clone) henka_scene_destroy(clone);
    if (linked) henka_scene_release_physics_link(scene);
    if (scene) henka_scene_destroy(scene);
    return code;
}
