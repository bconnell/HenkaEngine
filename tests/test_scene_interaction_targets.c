#include <henka/scene.h>
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>

#define VERIFY(v) do {if (!(v)) {fprintf(stderr,"interaction target regression %d: %s\n",__LINE__,#v);goto cleanup;}} while(0)
#define VERIFY_QUERY(ray_value,actor_value,observer_value,expected,target_value) do { \
    const henka_interaction_result full=henka_scene_query_interaction(scene,ray_value,actor_value,observer_value,&hit); \
    VERIFY(full==(expected)&&hit==(target_value)); \
    henka_entity hud=UINT64_MAX; \
    VERIFY(henka_scene_find_available_interaction(scene,ray_value,actor_value,observer_value,&hud)==(full==HENKA_INTERACTION_RESULT_AVAILABLE)); \
    VERIFY(hud==hit); \
} while(0)

int main(void)
{
    henka_scene* scene = NULL;
    henka_entity actor=0,parent=0,target=0,blocker=0,helper=0,hit=0;
    const henka_bounds bounds={{0,0,0},{0.2f,0.2f,0.2f}};
    const henka_ray ray={{0,0,0},{0,0,1}};
    const henka_vec3 near={0,0,0},far={0,0,-3};
    henka_transform t=henka_transform_identity();
    const size_t baseline=henka_memory_get_allocation_count();
    bool success=false;
    VERIFY(henka_scene_create(&scene)==HENKA_SUCCESS);
    VERIFY((actor=henka_scene_create_entity_named(scene,"Actor"))!=0);
    VERIFY((parent=henka_scene_create_entity_named(scene,"Parent"))!=0);
    VERIFY((target=henka_scene_create_entity_named(scene,"Child target"))!=0);
    VERIFY((blocker=henka_scene_create_entity_named(scene,"Opaque prop"))!=0);
    VERIFY((helper=henka_scene_create_entity_named(scene,"Editor helper"))!=0);
    t.position.z=4;VERIFY(henka_scene_set_entity_transform(scene,parent,t)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_parent(scene,target,parent,HENKA_SCENE_PARENT_KEEP_LOCAL)==HENKA_SUCCESS);
    t.position.z=-2;VERIFY(henka_scene_set_entity_local_transform(scene,target,t)==HENKA_SUCCESS);
    t.position.z=1;VERIFY(henka_scene_set_entity_transform(scene,blocker,t)==HENKA_SUCCESS);
    t.position.z=.5f;VERIFY(henka_scene_set_entity_transform(scene,helper,t)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_bounds(scene,actor,bounds)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_bounds(scene,target,bounds)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_bounds(scene,blocker,bounds)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_bounds(scene,helper,bounds)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_flags(scene,helper,HENKA_SCENE_ENTITY_FLAG_HELPER)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_interaction(scene,target,&(henka_interaction_desc){true,3.0f,"Inspect child"})==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_visible(scene,blocker,false)==HENKA_SUCCESS);
    /* Existing unfiltered picker still selects actor at the ray origin. New
     * interaction resolver excludes only the explicit actor and helpers. */
    VERIFY(henka_scene_pick_entity(scene,ray,&hit,NULL)==HENKA_SUCCESS&&hit==actor);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_AVAILABLE,target);
    VERIFY_QUERY(ray,actor,far,HENKA_INTERACTION_RESULT_OUT_OF_RANGE,0);
    VERIFY(henka_scene_set_entity_visible(scene,blocker,true)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_DISABLED,0);
    /* A trigger volume or logic proxy can keep scene visibility enabled
     * while disabling its renderer. A noninteractive invisible proxy
     * must not absorb a ray aimed at a real counter behind it. */
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,blocker,false)==HENKA_SUCCESS);
    VERIFY(henka_scene_pick_entity(scene,(henka_ray){{0,0,.7f},{0,0,1}},&hit,NULL)==HENKA_SUCCESS&&hit==blocker);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_AVAILABLE,target);
    /* Explicit interaction on a renderer-disabled target is intentional. */
    VERIFY(henka_scene_set_entity_interaction(scene,blocker,&(henka_interaction_desc){true,3.0f,"Use proxy"})==HENKA_SUCCESS);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_AVAILABLE,blocker);
    VERIFY(henka_scene_set_entity_interaction(scene,blocker,&(henka_interaction_desc){false,0.0f,""})==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,blocker,true)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_DISABLED,0);
    VERIFY(henka_scene_set_entity_visible(scene,blocker,false)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_visible(scene,target,false)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY(henka_scene_set_entity_visible(scene,target,true)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,actor,((henka_vec3){NAN,0,0}),HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY_QUERY(((henka_ray){{0,0,0},{0,0,0}}),actor,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    henka_scene_destroy_entity(scene,actor);
    VERIFY_QUERY(ray,actor,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_AVAILABLE,target);
    VERIFY_QUERY(((henka_ray){{0,0,0},{0,0,18}}),HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_AVAILABLE,target);
    VERIFY_QUERY(((henka_ray){{4,0,0},{0,0,1}}),HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY(!henka_scene_find_available_interaction(scene,ray,HENKA_INVALID_ENTITY,near,NULL));
    hit=UINT64_MAX;
    VERIFY(!henka_scene_find_available_interaction(NULL,ray,HENKA_INVALID_ENTITY,near,&hit)&&hit==0);
    /* The headless library exposes the public scene interface but cannot
     * claim mesh visibility without a renderer or evaluated mesh buffers. */
    const henka_camera camera=henka_camera_create_perspective(1.0f,1.0f,.1f,100.0f);
    henka_scene_occlusion_sample sample={ray,2.0f,false};
    VERIFY(henka_scene_test_opaque_occlusion(scene,&camera,target,HENKA_INVALID_ENTITY,&sample,1U)==HENKA_ERROR_RENDERER);
    VERIFY(sample.occluded);
    /* Parent assembly bounds need not intersect the hit ray. Only explicit
     * child pinning changes the disabled nearest hit; no ancestry fallback. */
    VERIFY(henka_scene_set_entity_visible(scene,target,false)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_interaction(scene,parent,&(henka_interaction_desc){true,6,"Use parent"})==HENKA_SUCCESS);
    const henka_entity proxy=henka_scene_create_entity_named(scene,"Decorative label");VERIFY(proxy!=0);
    t=henka_transform_identity();t.position.z=2;
    VERIFY(henka_scene_set_entity_transform(scene,proxy,t)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_local_bounds(scene,proxy,bounds)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_parent(scene,proxy,parent,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_DISABLED,0);
    VERIFY(henka_scene_set_entity_interaction_proxy_parent(scene,proxy,blocker)==HENKA_ERROR_INVALID_ARGUMENT);
    VERIFY(henka_scene_set_entity_interaction_proxy_parent(scene,proxy,parent)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_AVAILABLE,parent);
    /* An explicit visible interactive assembly may intentionally have no renderer. */
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,parent,false)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_AVAILABLE,parent);
    VERIFY(henka_scene_set_entity_renderer_enabled(scene,parent,true)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,parent,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,far,HENKA_INTERACTION_RESULT_OUT_OF_RANGE,0);
    VERIFY(henka_scene_set_entity_visible(scene,parent,false)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY(henka_scene_set_entity_visible(scene,parent,true)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_interaction(scene,parent,&(henka_interaction_desc){false,6,"Use parent"})==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_DISABLED,0);
    VERIFY(henka_scene_set_entity_interaction(scene,parent,&(henka_interaction_desc){true,6,"Use parent"})==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_visible(scene,blocker,true)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_DISABLED,0);
    VERIFY(henka_scene_set_entity_visible(scene,blocker,false)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_parent(scene,proxy,blocker,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_set_entity_interaction(scene,proxy,&(henka_interaction_desc){true,6,"Direct"})==HENKA_ERROR_INVALID_ARGUMENT);
    henka_scene* clone=NULL;VERIFY(henka_scene_clone(scene,&clone)==HENKA_SUCCESS);
    bool cloned=henka_scene_find_available_interaction(clone,ray,HENKA_INVALID_ENTITY,near,&hit)&&hit==parent;
    henka_scene_destroy(clone);VERIFY(cloned);
    henka_scene_destroy_entity(scene,parent);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_UNAVAILABLE,0);
    VERIFY(henka_scene_set_entity_parent(scene,proxy,blocker,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_ERROR_INVALID_STATE);
    VERIFY(henka_scene_set_entity_interaction_proxy_parent(scene,proxy,HENKA_INVALID_ENTITY)==HENKA_SUCCESS);
    VERIFY(henka_scene_set_entity_parent(scene,proxy,blocker,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    VERIFY_QUERY(ray,HENKA_INVALID_ENTITY,near,HENKA_INTERACTION_RESULT_DISABLED,0);
    success=true;
cleanup:
    henka_scene_destroy(scene);
    if(henka_memory_get_allocation_count()!=baseline)return 2;
    return success?0:1;
}
