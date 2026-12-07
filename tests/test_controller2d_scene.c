#include <henka/controller2d_scene.h>
#include <henka/scene2d.h>
#include "../engine/src/scene/scene_internal.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); goto cleanup; } } while (0)
int main(void)
{
    henka_scene* scene=NULL;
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
    code=0;
cleanup:
    if (linked) henka_scene_release_physics_link(scene);
    if (scene) henka_scene_destroy(scene);
    return code;
}
