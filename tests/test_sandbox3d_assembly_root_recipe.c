#include "../examples/sandbox3d/assembly_root_recipe.h"
#include "../examples/sandbox3d/native_scene_metadata.h"
#include "../engine/src/core/memory_internal.h"
#include <henka/authoring_architecture.h>
#include <henka/authoring_curbside.h>
#include <henka/memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#define CREATE_DIR(p) _mkdir(p)
#define REMOVE_DIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIR(p) mkdir(p,0700)
#define REMOVE_DIR(p) rmdir(p)
#endif
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"assembly root line %d: %s\n",__LINE__,#x);abort();}} while(0)

static const char* folder;
static void path(char result[256],const char* name)
{
    const int n=snprintf(result,256,"%s/%s",folder,name);
    CHECK(n>0 && n<256);
}
static void create_module(const char* name,float length,bool curb,henka_authoring_mesh** out)
{
    const henka_authoring_wall_desc wall={length,3,.25f,HENKA_AUTHORING_WALL_SOLID,0,0,0,0};
    const henka_authoring_mesh_desc reserve={128,256,128,4};
    if (curb)
    {
        const henka_authoring_curbside_desc d={length,4,.25f,2,.15f,.4f,.025f};
        CHECK(henka_authoring_mesh_create_curbside(&reserve,&d,out)==HENKA_SUCCESS);
    }
    else CHECK(henka_authoring_mesh_create_wall(&reserve,&wall,out)==HENKA_SUCCESS);
    char p[256];path(p,name);CHECK(henka_authoring_mesh_save_file_new(*out,p)==HENKA_SUCCESS);
}
static henka_scene_document_id add_native(henka_scene_document* doc,const char* name,const char* source,
    henka_scene_document_id parent,henka_vec3 position,bool cache)
{
    henka_scene_document_object o=henka_scene_document_object_default();
    (void)snprintf(o.name,sizeof(o.name),"%s",name);
    o.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(o.source.path,sizeof(o.source.path),"%s",source);
    o.parent_id=parent;o.transform.position=position;
    o.physics.enabled=true;
    o.physics.shape=cache?HENKA_PHYSICS_SHAPE_TRIANGLE_MESH:HENKA_PHYSICS_SHAPE_BOX;
    if (cache) (void)snprintf(o.source.native_metadata_path,sizeof(o.source.native_metadata_path),"root.hmeta");
    henka_scene_document_id id=0;
    CHECK(henka_scene_document_add_object(doc,&o,&id)==HENKA_SUCCESS && id);
    return id;
}
static void verify_source(const char* name,const henka_authoring_mesh* m)
{
    char p[256];path(p,name);bool equal=false;
    CHECK(henka_authoring_mesh_matches_file(m,p,&equal)==HENKA_SUCCESS && equal);
}
static void same_saved_cache(const henka_authoring_mesh* m)
{
    char p[256];path(p,"root.hams");bool equal=false;
    CHECK(henka_authoring_mesh_matches_file(m,p,&equal)==HENKA_SUCCESS && equal);
}
static void close_fixture(bool retain)
{
    if(retain)return;
    const char* files[]={"first.hams","second.hams","second_edit.hams","root.hams","root.hmeta","scene.hscene"};
    for(size_t i=0;i<sizeof(files)/sizeof(files[0]);++i){char p[256];path(p,files[i]);CHECK(remove(p)==0);}
    CHECK(REMOVE_DIR(folder)==0);
}
static void exercise(bool curb,bool retain)
{
    folder=curb?"assembly-root-curb-contract-fixture":"assembly-root-wall-contract-fixture";
    const unsigned axis=curb?2U:0U;
    const float plane=curb?2.0f:4.0f;
    const henka_vec3 second_position=curb?(henka_vec3){0,0,5}:(henka_vec3){4,0,0};
    const size_t before=henka_memory_get_allocation_count();
    CHECK(CREATE_DIR(folder)==0);
    henka_authoring_mesh *first=NULL,*second=NULL,*edited=NULL,*result=NULL;
    create_module("first.hams",4.f,curb,&first);
    create_module("second.hams",curb?6.f:3.f,curb,&second);
    create_module("second_edit.hams",curb?8.f:5.f,curb,&edited);
    henka_scene_document* doc=NULL;CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS);
    const henka_scene_document_id root=add_native(doc,"Assembly Root","root.hams",0,(henka_vec3){0},true);
    const henka_scene_document_id a=add_native(doc,"Original A","first.hams",root,(henka_vec3){0},false);
    const henka_scene_document_id b=add_native(doc,"Original B","second.hams",root,second_position,false);
    if (curb)
    {
        henka_scene_document_object hidden;
        CHECK(henka_scene_document_get_object(doc,b,&hidden)==HENKA_SUCCESS);
        hidden.visible=false;
        CHECK(henka_scene_document_set_object(doc,&hidden)==HENKA_SUCCESS);
    }
    henka_authoring_module_region_map regions[]={{0,0},{1,1},{2,2},{3,3}};
    const sandbox3d_assembly_root_recipe recipe={root,a,b,axis,plane,regions,4};
    /* Pure staged evaluation. The native cache path and metadata path are
     * absent, but every source operand already exists. Nothing is published. */
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&recipe,false,&result)==HENKA_SUCCESS);
    char p[256];path(p,"root.hams");CHECK(henka_authoring_mesh_save_file_new(result,p)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(result);result=NULL;
    henka_settings* settings=NULL;
    CHECK(sandbox3d_assembly_root_metadata_encode(&recipe,&settings)==HENKA_SUCCESS);
    path(p,"root.hmeta");CHECK(henka_settings_save_file_new(settings,p)==HENKA_SUCCESS);
    /* Older ordinary scene loader MUST reject newly active assembly metadata,
     * otherwise root and source children could both be rendered. This is an
     * isolated contract fixture, not a playable scene publication. */
    sandbox3d_native_scene_metadata previous={0};
    CHECK(sandbox3d_scene_metadata_decode(settings,&previous)==HENKA_ERROR_ASSET_SOURCE);
    sandbox3d_scene_metadata_destroy(&previous);
    CHECK(henka_scene_document_save_file(doc,folder,"scene.hscene")==HENKA_SUCCESS);
    henka_scene_document_destroy(doc);doc=NULL;
    henka_settings_destroy(settings);settings=NULL;
    CHECK(henka_scene_document_create(&doc)==HENKA_SUCCESS && henka_scene_document_load_file(doc,folder,"scene.hscene")==HENKA_SUCCESS);
    CHECK(henka_settings_create(&settings)==HENKA_SUCCESS && henka_settings_load_file_unique(settings,p)==HENKA_SUCCESS);
    sandbox3d_assembly_root_recipe loaded={0};
    CHECK(sandbox3d_assembly_root_metadata_read(settings,&loaded)==HENKA_SUCCESS);
    CHECK(loaded.root==root && loaded.first==a && loaded.second==b && loaded.axis==axis && loaded.plane==plane && loaded.region_count==4);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,true,&result)==HENKA_SUCCESS);
    same_saved_cache(result);henka_authoring_mesh_destroy(result);result=NULL;
    verify_source("first.hams",first);verify_source("second.hams",second);
    henka_scene_document_object ro,ao,bo;
    CHECK(henka_scene_document_get_object(doc,root,&ro)==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object(doc,a,&ao)==HENKA_SUCCESS && ao.visible && ao.renderer.enabled && ao.physics.enabled);
    CHECK(henka_scene_document_get_object(doc,b,&bo)==HENKA_SUCCESS && bo.visible==!curb && bo.renderer.enabled && bo.physics.enabled);
    /* Canonical parent transaction must supply all world records; this
     * fixture applies those three staged records directly, NOT a UI drag. */
    henka_scene_document_object moved=ro;moved.transform.position.x=10;
    CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    moved=ao;moved.transform.position.x=10;CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    moved=bo;moved.transform.position.x+=10;CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,true,&result)==HENKA_SUCCESS);
    same_saved_cache(result);henka_authoring_mesh_destroy(result);result=NULL;
    /* Incorrect parent record or stale child generation must not permit a
     * previously valid root cache to be accepted. Valid changed source can
     * produce a NEW candidate, while old cache and originals remain intact. */
    moved.parent_id=0;CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,true,&result)!=HENKA_SUCCESS && !result);
    moved.parent_id=root;if (curb) moved.transform.position.z=6;
    (void)snprintf(moved.source.path,sizeof(moved.source.path),"second_edit.hams");
    CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,true,&result)==HENKA_ERROR_INVALID_STATE && !result);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,false,&result)==HENKA_SUCCESS);
    path(p,"root.hams");bool matches=true;CHECK(henka_authoring_mesh_matches_file(result,p,&matches)==HENKA_SUCCESS && !matches);
    henka_authoring_mesh_destroy(result);result=NULL;
    verify_source("second_edit.hams",edited);
    CHECK(henka_scene_document_set_object(doc,&ro)==HENKA_SUCCESS);
    CHECK(henka_scene_document_set_object(doc,&ao)==HENKA_SUCCESS);
    CHECK(henka_scene_document_set_object(doc,&bo)==HENKA_SUCCESS);
    /* A differing active material default cannot be disguised by slot map. */
    moved=bo;moved.renderer.base_color.x=.5f;
    CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,false,&result)==HENKA_ERROR_INVALID_STATE && !result);
    CHECK(henka_scene_document_set_object(doc,&bo)==HENKA_SUCCESS);
    sandbox3d_assembly_root_recipe bad=loaded;bad.plane=plane-1;
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&bad,true,&result)==HENKA_ERROR_INVALID_STATE && !result);
    moved=ro;(void)snprintf(moved.source.path,sizeof(moved.source.path),"first.hams");
    CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,false,&result)!=HENKA_SUCCESS && !result);
    CHECK(henka_scene_document_set_object(doc,&ro)==HENKA_SUCCESS);
    moved=ro;(void)snprintf(moved.source.path,sizeof(moved.source.path),"second_edit.hams");
    CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,true,&result)==HENKA_ERROR_INVALID_STATE && !result);
    CHECK(henka_scene_document_set_object(doc,&ro)==HENKA_SUCCESS);
    moved=bo;moved.physics.enabled=false;
    CHECK(henka_scene_document_set_object(doc,&moved)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,false,&result)==HENKA_ERROR_INVALID_STATE && !result);
    CHECK(henka_scene_document_set_object(doc,&bo)==HENKA_SUCCESS);
    /* Canonical namespace rejects unrelated keys and missing expected fields. */
    CHECK(henka_settings_set_int(settings,"assembly.unknown",1)==HENKA_SUCCESS);
    sandbox3d_assembly_root_recipe invalid={0};
    CHECK(sandbox3d_assembly_root_recipe_read(settings,&invalid)==HENKA_ERROR_ASSET_SOURCE && !invalid.regions);
    CHECK(henka_settings_remove(settings,"assembly.unknown")==HENKA_SUCCESS);
    CHECK(henka_settings_remove(settings,"assembly.region.1")==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_recipe_read(settings,&invalid)==HENKA_ERROR_ASSET_SOURCE && !invalid.regions);
    henka_settings_destroy(settings);settings=NULL;
    CHECK(sandbox3d_assembly_root_metadata_encode(&loaded,&settings)==HENKA_SUCCESS);
    CHECK(henka_settings_set_int(settings,"unrelated.root.override",1)==HENKA_SUCCESS);
    CHECK(sandbox3d_assembly_root_metadata_read(settings,&invalid)==HENKA_ERROR_ASSET_SOURCE && !invalid.regions);
    const size_t stable=henka_memory_get_allocation_count();size_t failed=0U;
    for (;;++failed)
    {
        henka_memory_test_fail_after(failed);
        henka_result r=sandbox3d_assembly_root_evaluate_saved(doc,folder,&loaded,true,&result);
        henka_memory_test_disable_failures();
        if (r==HENKA_SUCCESS) break;
        CHECK(!result && henka_memory_get_allocation_count()==stable && failed<3000U);
        verify_source("first.hams",first);verify_source("second.hams",second);
    }
    same_saved_cache(result);henka_authoring_mesh_destroy(result);
    henka_scene_document_object final_a,final_b;
    CHECK(henka_scene_document_get_object(doc,a,&final_a)==HENKA_SUCCESS &&
        final_a.visible==ao.visible && final_a.renderer.enabled==ao.renderer.enabled &&
        final_a.physics.enabled==ao.physics.enabled && !strcmp(final_a.source.path,ao.source.path));
    CHECK(henka_scene_document_get_object(doc,b,&final_b)==HENKA_SUCCESS &&
        final_b.visible==bo.visible && final_b.renderer.enabled==bo.renderer.enabled &&
        final_b.physics.enabled==bo.physics.enabled && !strcmp(final_b.source.path,bo.source.path));
    verify_source("first.hams",first);verify_source("second.hams",second);
    printf("%s root recipe cold reopen: stable IDs %llu/%llu/%llu, cache exact before/after root translation; stale child/reparent/alias/material/recipe rejected; allocation rollback boundaries=%zu\n",
        curb?"curb":"wall",(unsigned long long)root,(unsigned long long)a,(unsigned long long)b,failed);
    henka_settings_destroy(settings);sandbox3d_assembly_root_recipe_destroy(&loaded);
    henka_scene_document_destroy(doc);henka_authoring_mesh_destroy(first);henka_authoring_mesh_destroy(second);henka_authoring_mesh_destroy(edited);
    CHECK(henka_memory_get_allocation_count()==before);
    close_fixture(retain);
}
int main(int argc,char** argv)
{
    const bool retain=argc==2 && !strcmp(argv[1],"--retain");
    exercise(false,retain);exercise(true,retain);return 0;
}
