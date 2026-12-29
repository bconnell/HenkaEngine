#include <henka/scene.h>
#include <henka/scene_document.h>
#include <henka/scene2d_runtime.h>
#include <henka/authoring_mesh.h>
#include <henka/authoring_modeling.h>
#include <henka/terrain_storage.h>
#include <henka/persistence.h>
#include <henka/texture.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include "fixtures/legacy_thin_pose_hscene.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); goto cleanup; } } while (0)
static henka_transform pose(float x)
{
    return (henka_transform){.position={x,0,0},.rotation={0,0,0,1},.scale={1,1,1}};
}
static henka_scene_entity_presentation_update update(const char* name, float x)
{
    return (henka_scene_entity_presentation_update){.name=name,.transform=pose(x),.visible=true};
}
static int test_hierarchy(bool local, bool reverse)
{
    int passed = 0;
    henka_scene* s = NULL;
    CHECK(henka_scene_create(&s) == HENKA_SUCCESS);
    const henka_entity p = henka_scene_create_entity_named(s,"parent");
    const henka_entity c = henka_scene_create_entity_named(s,"child");
    const henka_entity g = henka_scene_create_entity_named(s,"grandchild");
    CHECK(p && c && g);
    CHECK(henka_scene_set_entity_transform(s,c,pose(1)) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_transform(s,g,pose(3)) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_parent(s,c,p,HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_parent(s,g,c,HENKA_SCENE_PARENT_KEEP_WORLD) == HENKA_SUCCESS);
    const henka_scene_entity_presentation_update a = update("parent",10);
    const henka_scene_entity_presentation_update b = update("child",local ? 2.0f : 20.0f);
    henka_entity ids[2] = {reverse?c:p,reverse?p:c};
    henka_scene_entity_presentation_update u[2] = {reverse?b:a,reverse?a:b};
    henka_result r = local ? henka_scene_apply_entity_local_presentation_batch(s,ids,u,2) :
        henka_scene_apply_entity_presentation_batch(s,ids,u,2);
    CHECK(r == HENKA_SUCCESS);
    henka_transform parent,child,rel,grand;
    CHECK(henka_scene_get_entity_world_transform(s,p,&parent) == HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_world_transform(s,c,&child) == HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_local_transform(s,c,&rel) == HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_world_transform(s,g,&grand) == HENKA_SUCCESS);
    CHECK(parent.position.x == 10 && child.position.x == (local?12:20) &&
          rel.position.x == (local?2:10) && grand.position.x == child.position.x+2);
    const uint64_t rev = henka_scene_get_render_revision(s);
    const henka_entity duplicate[2] = {p,p};
    CHECK(henka_scene_apply_entity_presentation_batch(s,duplicate,u,2) != HENKA_SUCCESS);
    CHECK(henka_scene_get_render_revision(s)==rev);
    /* Allocation failure must not publish a partly resolved hierarchy. */
    u[0].transform = pose(50);
    henka_memory_test_fail_after(0U);
    r = henka_scene_apply_entity_presentation_batch(s,ids,u,2);
    henka_memory_test_disable_failures();
    CHECK(r != HENKA_SUCCESS && henka_scene_get_render_revision(s)==rev);
    CHECK(henka_scene_get_entity_world_transform(s,c,&child)==HENKA_SUCCESS &&
        child.position.x==(local?12:20));
    CHECK(henka_scene_set_entity_transform(s,p,pose(30))==HENKA_SUCCESS);
    CHECK(henka_scene_get_entity_world_transform(s,c,&child)==HENKA_SUCCESS &&
        child.position.x==(local?32:40));
    passed=1;
cleanup:
    henka_memory_test_disable_failures();
    henka_scene_destroy(s);
    return passed;
}

static int test_planar(void)
{
    int passed=0;
    henka_scene* s=NULL;
    henka_scene_document* d=NULL;
    CHECK(henka_scene_create(&s)==HENKA_SUCCESS);
    CHECK(henka_scene_document_create(&d)==HENKA_SUCCESS);
    const henka_entity p=henka_scene_create_entity_named(s,"parent");
    const henka_entity c=henka_scene_create_entity_named(s,"sprite");
    CHECK(p && c);
    const float scales[]={0.0001f,0.001f,0.01f,1.0f};
    for (size_t i=0U;i<sizeof(scales)/sizeof(scales[0]);++i)
    {
        henka_scene2d_transform planar={{0,0},0,{scales[i],scales[i]},0};
        henka_transform t;
        CHECK(henka_scene2d_transform_encode(&planar,&t)==HENKA_SUCCESS);
        henka_scene_document_object object=henka_scene_document_object_default();
        object.transform=t;
        henka_scene_document_id id;
        CHECK(henka_scene_document_add_object(d,&object,&id)==HENKA_SUCCESS);
        CHECK(henka_scene_set_entity_transform(s,c,t)==HENKA_SUCCESS);
    }
    const henka_scene_sprite2d sprite={.region={.texture_width=16,.texture_height=16,
        .width=16,.height=16,.pixels_per_unit=16,.pivot={0.5f,0.5f}},
        .tint={1,1,1,1},.texture_key=1,.material_key=0};
    CHECK(henka_scene_set_entity_sprite2d(s,c,&sprite)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_parent(s,c,p,HENKA_SCENE_PARENT_KEEP_WORLD)==HENKA_SUCCESS);
    size_t count=0;
    CHECK(henka_scene_collect_sprite2d(s,NULL,0,&count)==HENKA_SUCCESS && count==1U);
    henka_transform invalid=pose(0);
    invalid.rotation=(henka_quat){0.70710678f,0,0,0.70710678f};
    const uint64_t rev=henka_scene_get_render_revision(s);
    CHECK(henka_scene_set_entity_transform(s,c,invalid)!=HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_local_transform(s,c,invalid)!=HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_transform(s,p,invalid)!=HENKA_SUCCESS);
    henka_scene_entity_presentation_update u=update("parent",0);
    u.transform=invalid;
    CHECK(henka_scene_apply_entity_presentation_batch(s,&p,&u,1U)!=HENKA_SUCCESS);
    CHECK(henka_scene_get_render_revision(s)==rev);
    CHECK(henka_scene_collect_sprite2d(s,NULL,0,&count)==HENKA_SUCCESS && count==1U);
    passed=1;
cleanup:
    henka_scene_document_destroy(d);
    henka_scene_destroy(s);
    return passed;
}


static int test_document_runtime_pose_admission(void)
{
    int passed=0;
    henka_scene* scene=NULL;
    henka_scene_document* document=NULL;
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK(henka_scene_document_create(&document)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"thin geometry");
    CHECK(entity!=HENKA_INVALID_ENTITY);
    henka_scene_document_object object=henka_scene_document_object_default();
    object.transform.scale=(henka_vec3){0.075f,0.005f,0.22f};
    henka_scene_document_id id=UINT64_MAX;
    CHECK(henka_scene_set_entity_transform(scene,entity,object.transform)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_scene_document_add_object(document,&object,&id)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(id==UINT64_MAX && henka_scene_document_get_object_count(document)==0U);
    /* Real sub-centimeter geometry remains admissible without fake scale. */
    object.transform=pose(0);
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    object.source.primitive_dimensions=(henka_vec3){0.075f,0.005f,0.22f};
    CHECK(henka_scene_document_add_object(document,&object,&id)==HENKA_SUCCESS && id==1U);
    CHECK(henka_scene_document_get_object(document,id,&object)==HENKA_SUCCESS);
    henka_scene_document_object before=object,after={0};
    object.transform.scale=(henka_vec3){0.075f,0.005f,0.22f};
    CHECK(henka_scene_document_set_object(document,&object)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_scene_document_get_object(document,id,&after)==HENKA_SUCCESS);
    CHECK(memcmp(&before.transform,&after.transform,sizeof(before.transform))==0);
    /* The existing planar exception is an intentional supported domain. */
    henka_scene2d_transform planar={{0,0},0,{0.001f,0.001f},0};
    CHECK(henka_scene2d_transform_encode(&planar,&object.transform)==HENKA_SUCCESS);
    CHECK(henka_scene_set_entity_transform(scene,entity,object.transform)==HENKA_SUCCESS);
    CHECK(henka_scene_document_set_object(document,&object)==HENKA_SUCCESS);
    passed=1;
cleanup:
    henka_scene_document_destroy(document);
    henka_scene_destroy(scene);
    return passed;
}


static int test_legacy_pose_recovery(void)
{
    const char* path="henka-system-integrity-legacy-thin-pose.hscene";
    FILE* file=NULL;
    bool owns=false;
    int passed=0;
    henka_scene_document *document=NULL,*reopened=NULL;
    unsigned char bytes[sizeof(henka_legacy_thin_pose_hscene)];
    henka_scene_document_object object;
    bool equal=false;
#ifdef _WIN32
    CHECK(fopen_s(&file,path,"wbx")==0 && file!=NULL);
#else
    file=fopen(path,"wbx"); CHECK(file!=NULL);
#endif
    owns=true;
    CHECK(fwrite(henka_legacy_thin_pose_hscene,1,sizeof(bytes),file)==sizeof(bytes));
    {const int closed=fclose(file);file=NULL;CHECK(closed==0);}
    CHECK(henka_scene_document_create(&document)==HENKA_SUCCESS);
    CHECK(henka_scene_document_load_file(document,".",path)==HENKA_SUCCESS);
    CHECK(henka_scene_document_save_file(document,".",path)==HENKA_ERROR_INVALID_ARGUMENT);
#ifdef _WIN32
    CHECK(fopen_s(&file,path,"rb")==0 && file!=NULL);
#else
    file=fopen(path,"rb"); CHECK(file!=NULL);
#endif
    CHECK(fread(bytes,1,sizeof(bytes),file)==sizeof(bytes));
    CHECK(fgetc(file)==EOF && !ferror(file) &&
        memcmp(bytes,henka_legacy_thin_pose_hscene,sizeof(bytes))==0);
    {const int closed=fclose(file);file=NULL;CHECK(closed==0);}
    CHECK(henka_scene_document_get_object(document,1U,&object)==HENKA_SUCCESS);
    CHECK(object.transform.scale.y==0.005f);
    object.transform.scale=(henka_vec3){1,1,1};
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_PRIMITIVE;
    object.source.primitive=HENKA_SCENE_DOCUMENT_PRIMITIVE_BOX;
    object.source.primitive_dimensions=(henka_vec3){0.075f,0.005f,0.22f};
    CHECK(henka_scene_document_set_object(document,&object)==HENKA_SUCCESS);
    CHECK(henka_scene_document_save_file(document,".",path)==HENKA_SUCCESS);
    CHECK(henka_scene_document_create(&reopened)==HENKA_SUCCESS);
    CHECK(henka_scene_document_load_file(reopened,".",path)==HENKA_SUCCESS);
    CHECK(henka_scene_document_content_equal(document,reopened,&equal)==HENKA_SUCCESS && equal);
    passed=1;
cleanup:
    if(file)(void)fclose(file);
    if(owns && remove(path)!=0)passed=0;
    henka_scene_document_destroy(reopened);
    henka_scene_document_destroy(document);
    return passed;
}

static int test_extrusion(float scale, bool collinear)
{
    int passed=0;
    henka_authoring_mesh* mesh=NULL;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_desc_default();
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    const henka_vec3 positions[5]={{0,0,0},{scale,0,0},{2*scale,0,0},{2*scale,scale,0},{0,scale,0}};
    henka_authoring_vertex_id ids[5];
    const size_t count=collinear?5U:3U;
    for(size_t i=0;i<count;++i)
    {
        const henka_vec3 pt=!collinear && i==2U?(henka_vec3){0,scale,0}:positions[i];
        CHECK(henka_authoring_mesh_add_vertex(mesh,pt,(henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
    }
    henka_authoring_face_id face,out;
    CHECK(henka_authoring_mesh_add_face(mesh,ids,count,0,false,&face)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_vec3 normal={0,0,0};
    CHECK(henka_authoring_mesh_get_face_normal(mesh,face,&normal)==HENKA_SUCCESS && normal.z==1.0f);
    CHECK(henka_authoring_mesh_extrude_face(mesh,face,1.0f,&out)==HENKA_SUCCESS);
    const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,out);
    CHECK(f && f->corner_count==count);
    for(size_t i=0;i<count;++i)
        CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh,f->vertices[i])->position.z-1.0f)<1e-6f);
    CHECK(henka_authoring_mesh_validate(mesh));
    passed=1;
cleanup:
    henka_authoring_mesh_destroy(mesh);
    return passed;
}

static int test_storage(void)
{
    const char* path="henka-system-integrity-regular-file";
    const char* child="henka-system-integrity-regular-file/child";
    FILE* file=NULL;
    bool owns=false;
    int passed=0;
    henka_terrain_storage* storage=NULL;
#ifdef _WIN32
    CHECK(fopen_s(&file,path,"wbx")==0 && file!=NULL);
#else
    file=fopen(path,"wbx");CHECK(file);
#endif
    owns=true;
    CHECK(fputc(73,file)==73);
    {const int closed=fclose(file);file=NULL;CHECK(closed==0);}
    const henka_terrain_world_desc terrain=henka_terrain_world_desc_default();
    CHECK(henka_path_ensure_parent_directory(child)!=HENKA_SUCCESS);
    CHECK(henka_terrain_storage_create(&terrain,path,&storage)!=HENKA_SUCCESS && storage==NULL);
#ifdef _WIN32
    CHECK(fopen_s(&file,path,"rb")==0 && file!=NULL);
#else
    file=fopen(path,"rb");CHECK(file);
#endif
    CHECK(fgetc(file)==73 && fgetc(file)==EOF && !ferror(file));
    passed=1;
cleanup:
    if(file) (void)fclose(file);
    if(owns && remove(path)!=0) passed=0;
    henka_terrain_storage_destroy(storage);
    return passed;
}

static int test_identity(void)
{
    int passed=0;
    const henka_texture_descriptor a=henka_texture_descriptor_default_color();
    henka_texture_descriptor b=a;
    CHECK(henka_texture_descriptor_equal(&a,&b));
    b.vertical_flip=!b.vertical_flip;
    CHECK(!henka_texture_descriptor_equal(&a,&b));
    henka_scene_document_object object=henka_scene_document_object_default();
    memcpy(object.renderer.thickness_texture_path,"example.png",sizeof("example.png"));
    CHECK(strcmp(henka_scene_document_renderer_texture_path(&object.renderer,
        HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_THICKNESS),"example.png")==0);
    CHECK(henka_scene_document_renderer_texture_path(&object.renderer,UINT32_C(128))==NULL);
    passed=1;
cleanup:
    return passed;
}

int main(void)
{
    int passed=1;
    for(unsigned local=0;local<2U;++local)
        for(unsigned reverse=0;reverse<2U;++reverse)
            if(!test_hierarchy(local!=0,reverse!=0)) passed=0;
    if(!test_planar()) passed=0;
    if(!test_document_runtime_pose_admission()) passed=0;
    if(!test_legacy_pose_recovery()) passed=0;
    if(!test_extrusion(1.0f,false)) passed=0;
    if(!test_extrusion(0.0001f,false)) passed=0;
    if(!test_extrusion(0.0001f,true)) passed=0;
    if(!test_storage()) passed=0;
    if(!test_identity()) passed=0;
    if(passed) puts("System integrity: all 12 independent cases passed.");
    return passed?0:1;
}
