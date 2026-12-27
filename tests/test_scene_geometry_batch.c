#include <henka/scene.h>
#include <henka/memory.h>
#include "../engine/src/scene/scene_internal.h"
#include <stdint.h>
#include <math.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"geometry batch line %d: %s\n",__LINE__,#x); goto cleanup; } } while(0)

int main(void)
{
    henka_scene* scene=NULL;
    henka_entity a=0,b=0;
    henka_mesh* first=(henka_mesh*)(uintptr_t)1U;
    henka_mesh* second=(henka_mesh*)(uintptr_t)2U;
    henka_mesh* current=NULL;
    henka_bounds original={{0,0,0},{1,1,1}},changed={{1,2,3},{2,3,4}},read={0};
    const size_t allocations=henka_memory_get_allocation_count();
    bool success=false;
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK((a=henka_scene_create_entity_named(scene,"A"))!=0);
    CHECK((b=henka_scene_create_entity_named(scene,"B"))!=0 && a<b);
    CHECK(henka_scene_set_entity_mesh(scene,a,first)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_mesh(scene,b,first)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_local_bounds(scene,a,original)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_local_bounds(scene,b,original)==HENKA_SUCCESS);
    const uint64_t rev=henka_scene_get_render_revision(scene);
    const uint64_t content=scene->content_revision;
    henka_scene_geometry_change changes[]={{a,second,changed},{b,second,changed}};
    changes[1].bounds.extents.y=NAN;
    CHECK(henka_scene_set_geometry_batch(scene,changes,2)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_scene_get_entity_mesh(scene,a,&current)==HENKA_SUCCESS && current==first);
    CHECK(henka_scene_get_entity_local_bounds(scene,a,&read)==HENKA_SUCCESS && read.extents.y==1);
    CHECK(henka_scene_get_render_revision(scene)==rev && scene->content_revision==content);
    changes[1].bounds=changed; changes[1].entity=a;
    CHECK(henka_scene_set_geometry_batch(scene,changes,2)==HENKA_ERROR_INVALID_ARGUMENT);
    changes[1].entity=b; changes[0].entity=b;
    CHECK(henka_scene_set_geometry_batch(scene,changes,2)==HENKA_ERROR_INVALID_ARGUMENT);
    changes[0].entity=a;
    CHECK(henka_scene_set_geometry_batch(scene,changes,2)==HENKA_SUCCESS);
    CHECK(henka_scene_get_render_revision(scene)==rev+1 && scene->content_revision==content+1);
    CHECK(henka_scene_get_entity_mesh(scene,a,&current)==HENKA_SUCCESS && current==second);
    CHECK(henka_scene_get_entity_mesh(scene,b,&current)==HENKA_SUCCESS && current==second);
    CHECK(henka_scene_get_entity_local_bounds(scene,b,&read)==HENKA_SUCCESS && read.center.y==2 && read.extents.y==3);
    CHECK(henka_scene_set_geometry_batch(scene,NULL,0)==HENKA_SUCCESS);
    CHECK(henka_scene_get_render_revision(scene)==rev+1);
    henka_scene_destroy_entity(scene,b);
    changes[0].mesh=first;
    CHECK(henka_scene_set_geometry_batch(scene,changes,2)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_scene_get_entity_mesh(scene,a,&current)==HENKA_SUCCESS && current==second);
    scene->content_revision=UINT64_MAX;
    CHECK(henka_scene_set_geometry_batch(scene,changes,1)==HENKA_ERROR_LIMIT);
    CHECK(henka_scene_get_entity_mesh(scene,a,&current)==HENKA_SUCCESS && current==second);
    success=true;
cleanup:
    henka_scene_destroy(scene);
    if(henka_memory_get_allocation_count()!=allocations)return 2;
    return success?0:1;
}
