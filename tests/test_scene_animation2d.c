#include <henka/scene2d_runtime.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)

int main(void)
{
    const henka_sprite2d_frame frames[]={{10,2},{20,3},{30,1}};
    const henka_animation2d_state_def defs[]={{1,frames,2,HENKA_SPRITE2D_LOOP},{2,frames+2,1,HENKA_SPRITE2D_ONCE}};
    const henka_animation2d_transition rules[]={{1,2,0,1,0,1,false},{2,1,0,0,0,0,true}};
    const henka_animation2d_graph graph={defs,2,rules,2};
    const henka_animation2d_region_binding bindings[]={
        {10,1,{64,64,0,0,16,16,16,{0.5f,0.5f},false,false,false}},
        {20,1,{64,64,16,0,16,16,16,{0.5f,0.5f},false,false,false}},
        {30,2,{64,64,32,0,16,16,16,{0.5f,0.5f},false,false,false}}};
    const henka_scene_sprite2d initial={ {64,64,48,0,16,16,16,{0.5f,0.5f},false,false,false},
        {0.25f,0.5f,0.75f,1.0f},3,0,2,3};
    henka_scene* scene=NULL;
    henka_animation2d_state state={99,99};
    henka_sprite2d_sample sample={0};
    henka_sprite2d_event scratch[16];
    henka_animation2d_step_result step={0};
    uint64_t count=99,revision;
    henka_scene_sprite2d sprite;
    int result=1;
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity(scene);
    CHECK(entity!=HENKA_INVALID_ENTITY);
    CHECK(henka_scene_set_entity_sprite2d(scene,entity,&initial)==HENKA_SUCCESS);
    revision=henka_scene_get_render_revision(scene);
    CHECK(henka_scene_start_sprite2d_animation(scene,entity,&graph,1,bindings,2,&state,&sample)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(state.state_id==99 && state.elapsed_ticks==99 && sample.region_id==0 &&
        henka_scene_get_render_revision(scene)==revision);
    CHECK(henka_scene_start_sprite2d_animation(scene,entity,&graph,1,bindings,3,&state,&sample)==HENKA_SUCCESS);
    CHECK(state.state_id==1 && sample.region_id==10);
    CHECK(henka_scene_get_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS && sprite.region.x==0);
    revision=henka_scene_get_render_revision(scene);
    CHECK(henka_scene_step_sprite2d_animation(scene,entity,&graph,&state,0,10,bindings,3,scratch,1,&count,&step)==HENKA_ERROR_LIMIT);
    CHECK(count==4 && state.elapsed_ticks==0 && henka_scene_get_render_revision(scene)==revision);
    for (unsigned int i=0;i<10000U;++i)
    {
        henka_animation2d_state expected;
        henka_animation2d_step_result expected_step;
        uint64_t expected_count;
        const uint32_t flags=i%3U==0U?1U:0U;
        CHECK(henka_animation2d_step(&graph,&state,flags,1,NULL,0,&expected_count,&expected,&expected_step)==HENKA_SUCCESS);
        const henka_animation2d_state prior=state;
        const uint64_t prior_count=count;
        const uint64_t prior_step_id=step.current_id;
        revision=henka_scene_get_render_revision(scene);
        CHECK(henka_scene_step_sprite2d_animation(scene,HENKA_INVALID_ENTITY,&graph,&state,flags,1,bindings,3,scratch,16,&count,&step)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(state.state_id==prior.state_id && state.elapsed_ticks==prior.elapsed_ticks && count==prior_count &&
            step.current_id==prior_step_id && henka_scene_get_render_revision(scene)==revision);
        CHECK(henka_scene_step_sprite2d_animation(scene,entity,&graph,&state,flags,1,bindings,3,scratch,16,&count,&step)==HENKA_SUCCESS);
        CHECK(state.state_id==expected.state_id && state.elapsed_ticks==expected.elapsed_ticks &&
            step.sample.region_id==expected_step.sample.region_id && count==expected_count);
        CHECK(henka_scene_get_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS);
        CHECK(sprite.region.x==(uint32_t)((step.sample.region_id/10U-1U)*16U) &&
            sprite.texture_key==(step.sample.region_id==30U?2U:1U) &&
            sprite.tint.x==initial.tint.x && sprite.tint.y==initial.tint.y &&
            sprite.tint.z==initial.tint.z && sprite.tint.w==initial.tint.w &&
            sprite.material_key==initial.material_key && sprite.layer==initial.layer && sprite.order==initial.order);
    }
    CHECK(henka_scene_step_sprite2d_animation(scene,entity,&graph,&state,0,1,bindings,3,
        (henka_sprite2d_event*)(void*)&state,1,&count,&step)==HENKA_ERROR_INVALID_ARGUMENT);
    for (uint64_t i=0U;i<10000U;++i)
    {
        const uint64_t ticks=(i&1U) ? UINT64_MAX-i : 10000U-i;
        const uint64_t id=1U+(i%2U);
        henka_sprite2d_sample expected;
        CHECK(henka_sprite2d_sample_clip(defs[id-1U].frames,defs[id-1U].frame_count,defs[id-1U].playback,ticks,&expected)==HENKA_SUCCESS);
        CHECK(henka_scene_seek_sprite2d_animation(scene,entity,&graph,id,ticks,bindings,3,&state,&sample)==HENKA_SUCCESS);
        CHECK(state.state_id==id && state.elapsed_ticks==ticks && sample.region_id==expected.region_id &&
            sample.frame_index==expected.frame_index && sample.elapsed_ticks==expected.elapsed_ticks &&
            sample.finished==expected.finished && sample.reverse==expected.reverse);
        CHECK(henka_scene_get_entity_sprite2d(scene,entity,&sprite)==HENKA_SUCCESS &&
            sprite.region.x==(uint32_t)((sample.region_id/10U-1U)*16U));
    }
    {
        const henka_animation2d_state prior=state;
        const uint64_t prior_region=sample.region_id;
        revision=henka_scene_get_render_revision(scene);
        CHECK(henka_scene_seek_sprite2d_animation(scene,HENKA_INVALID_ENTITY,&graph,1,42,bindings,3,&state,&sample)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(state.state_id==prior.state_id && state.elapsed_ticks==prior.elapsed_ticks &&
            sample.region_id==prior_region && henka_scene_get_render_revision(scene)==revision);
    }
    puts("canonical sprite animation: 10000 steps, failed updates, 10000 seeks, region and capacity checks");
    result=0;
cleanup:
    henka_scene_destroy(scene);
    return result;
}
