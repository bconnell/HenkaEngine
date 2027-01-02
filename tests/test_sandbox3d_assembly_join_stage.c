#include "../examples/sandbox3d/assembly_root_recipe.h"
#include "../examples/sandbox3d/project_save_transaction.h"
#include "../examples/sandbox3d/project_path.h"
#include "../engine/src/core/memory_internal.h"
#include <henka/authoring_architecture.h>
#include <henka/authoring_curbside.h>
#include <henka/memory.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <windows.h>
#define MAKE_DIR(p) _mkdir(p)
#define DROP_DIR(p) _rmdir(p)
#else
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#define MAKE_DIR(p) mkdir(p,0700)
#define DROP_DIR(p) rmdir(p)
#endif
#define CHECK(x) do{if(!(x)){fprintf(stderr,"assembly stage line %d: %s\n",__LINE__,#x);abort();}}while(0)
static const char* folder;
static void absolute(char* output,size_t cap,const char* name)
{const int n=snprintf(output,cap,"%s/%s",folder,name);CHECK(n>0&&(size_t)n<cap);}
static size_t count_files(void)
{
    size_t count=0;
#ifdef _WIN32
    char wildcard[1024];absolute(wildcard,sizeof(wildcard),"*");
    WIN32_FIND_DATAA data;HANDLE search=FindFirstFileA(wildcard,&data);
    CHECK(search!=INVALID_HANDLE_VALUE);
    do {if(strcmp(data.cFileName,".")&&strcmp(data.cFileName,".."))++count;} while(FindNextFileA(search,&data));
    CHECK(FindClose(search));
#else
    DIR* directory=opendir(folder);CHECK(directory);
    struct dirent* entry;
    while ((entry=readdir(directory))!=NULL)
        if(strcmp(entry->d_name,".")&&strcmp(entry->d_name,".."))++count;
    CHECK(closedir(directory)==0);
#endif
    return count;
}
static void mesh_source(const char* path,float length,bool curb,henka_authoring_mesh** out)
{
    const henka_authoring_mesh_desc reserve={128,256,128,4};
    if(curb)
    {
        const henka_authoring_curbside_desc desc={length,4,.25f,2,.15f,.4f,.025f};
        CHECK(henka_authoring_mesh_create_curbside(&reserve,&desc,out)==HENKA_SUCCESS);
    }
    else
    {
        const henka_authoring_wall_desc desc={length,3,.25f,HENKA_AUTHORING_WALL_SOLID,0,0,0,0};
        CHECK(henka_authoring_mesh_create_wall(&reserve,&desc,out)==HENKA_SUCCESS);
    }
    char file[1024];absolute(file,sizeof(file),path);
    CHECK(henka_authoring_mesh_save_file_new(*out,file)==HENKA_SUCCESS);
}
static henka_scene_document_id add_source(henka_scene_document* doc,const char* name,const char* source,henka_vec3 position,bool visible)
{
    henka_scene_document_object object=henka_scene_document_object_default();
    (void)snprintf(object.name,sizeof(object.name),"%s",name);
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH;
    (void)snprintf(object.source.path,sizeof(object.source.path),"%s",source);
    object.transform.position=position;object.visible=visible;
    object.physics.enabled=true;object.physics.shape=HENKA_PHYSICS_SHAPE_BOX;
    henka_scene_document_id id=0;CHECK(henka_scene_document_add_object(doc,&object,&id)==HENKA_SUCCESS);
    return id;
}
static void verify_source(const char* relative,const henka_authoring_mesh* expected)
{
    char path[1024];absolute(path,sizeof(path),relative);bool equal=false;
    CHECK(henka_authoring_mesh_matches_file(expected,path,&equal)==HENKA_SUCCESS&&equal);
}
static void expect_file(const char* relative,bool exists)
{
    char path[1024];absolute(path,sizeof(path),relative);bool present=false,regular=false;
    CHECK(sandbox3d_project_path_get_file_state(path,&present,&regular)==HENKA_SUCCESS&&present==exists);
    CHECK(!exists||regular);
}
static void same_document(const henka_scene_document* expected,const char* path)
{
    henka_scene_document* saved=NULL;bool equal=false;
    CHECK(henka_scene_document_create(&saved)==HENKA_SUCCESS);
    CHECK(henka_scene_document_load_file(saved,folder,path)==HENKA_SUCCESS);
    CHECK(henka_scene_document_content_equal(expected,saved,&equal)==HENKA_SUCCESS&&equal);
    henka_scene_document_destroy(saved);
}
static void remove_owned(const char* relative)
{
    char path[1024];absolute(path,sizeof(path),relative);CHECK(remove(path)==0);
}
static void exercise(bool curb,bool retain)
{
    folder=curb?"native-assembly-stage-curb":"native-assembly-stage-wall";
    CHECK(MAKE_DIR(folder)==0);
    const size_t baseline=henka_memory_get_allocation_count();
    henka_authoring_mesh *a=NULL,*b=NULL,*edit=NULL;
    mesh_source("first.hams",4.0f,curb,&a);mesh_source("second.hams",curb?6.0f:3.0f,curb,&b);mesh_source("alternate.hams",curb?8.0f:5.0f,curb,&edit);
    henka_scene_document *original=NULL,*candidate=NULL,*prepared=NULL,*detached=NULL;
    henka_settings *manifest=NULL,*metadata=NULL;
    henka_authoring_mesh* evaluated=NULL;
    sandbox3d_project_native_geometry_stage* stage=NULL;
    CHECK(henka_scene_document_create(&original)==HENKA_SUCCESS);
    const henka_scene_document_id first=add_source(original,"A","first.hams",(henka_vec3){0},true);
    const henka_scene_document_id second=add_source(original,"B","second.hams",curb?(henka_vec3){0,0,5}:(henka_vec3){4,0,0},!curb);
    CHECK(henka_scene_document_save_file(original,folder,"scene.hscene")==HENKA_SUCCESS);
    if(retain) CHECK(henka_scene_document_save_file(original,folder,"original.hscene")==HENKA_SUCCESS);
    CHECK(henka_settings_create(&manifest)==HENKA_SUCCESS);
    CHECK(henka_settings_set_int(manifest,"schema_version",1)==HENKA_SUCCESS);
    CHECK(henka_settings_set_string(manifest,"startup_scene","scene.hscene")==HENKA_SUCCESS);
    char path[1024];absolute(path,sizeof(path),"henka.project");CHECK(henka_settings_save_file_new(manifest,path)==HENKA_SUCCESS);
    const henka_authoring_module_region_map map[]={{0,0},{1,1},{2,2},{3,3}};
    const size_t stable=henka_memory_get_allocation_count();
    size_t failures=0;
    for (;;++failures)
    {
        henka_memory_test_fail_after(failures);
        henka_result result=sandbox3d_assembly_root_prepare_join(original,folder,first,second,"Joined",
            "pending.hams","pending.hmeta",curb?2U:0U,curb?2.0f:4.0f,map,4,&candidate,&evaluated,&metadata);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS)break;
        CHECK(!candidate&&!evaluated&&!metadata&&henka_memory_get_allocation_count()==stable);
        CHECK(failures<5000);
    }
    same_document(original,"scene.hscene");expect_file("pending.hams",false);expect_file("pending.hmeta",false);
    CHECK(henka_scene_document_get_object_count(candidate)==3U&&henka_scene_document_get_object_count(original)==2U);
    sandbox3d_assembly_root_recipe recipe={0};
    CHECK(sandbox3d_assembly_root_metadata_read(metadata,&recipe)==HENKA_SUCCESS);
    CHECK(recipe.root>second&&recipe.first==first&&recipe.second==second);
    sandbox3d_project_native_geometry source={recipe.root,evaluated,metadata,NULL};
    CHECK(sandbox3d_project_prepare_native_geometry(candidate,folder,"scene.hscene","henka.project",&source,1,&prepared,&stage)!=HENKA_SUCCESS&&!prepared&&!stage);
    /* Exhaustively fail each tracked allocation during actual native
       generation prepare; no owned generation or authoritative file may
       be left behind on any rejected call. */
    const size_t stage_stable=henka_memory_get_allocation_count();
    const size_t initial_files=count_files();
    size_t stage_failures=0;
    for (;;++stage_failures)
    {
        henka_memory_test_fail_after(stage_failures);
        henka_result result=sandbox3d_project_prepare_assembly_geometry(candidate,folder,"scene.hscene","henka.project",&source,&prepared,&stage);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS)break;
        CHECK(!prepared&&!stage&&henka_memory_get_allocation_count()==stage_stable);
        CHECK(count_files()==initial_files&&stage_failures<10000U);
        same_document(original,"scene.hscene");
    }
    henka_scene_document_object root_object;
    CHECK(henka_scene_document_get_object(prepared,recipe.root,&root_object)==HENKA_SUCCESS);
    expect_file(root_object.source.path,true);expect_file(root_object.source.native_metadata_path,true);
    same_document(original,"scene.hscene");
    sandbox3d_project_destroy_native_geometry_stage(stage);stage=NULL;
    expect_file(root_object.source.path,false);expect_file(root_object.source.native_metadata_path,false);
    henka_scene_document_destroy(prepared);prepared=NULL;
    /* Rejected dependency substitution must never publish the staged files. */
    CHECK(sandbox3d_project_prepare_assembly_geometry(candidate,folder,"scene.hscene","henka.project",&source,&prepared,&stage)==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object(prepared,recipe.root,&root_object)==HENKA_SUCCESS);
    henka_scene_document_object modified;
    CHECK(henka_scene_document_get_object(prepared,second,&modified)==HENKA_SUCCESS);
    (void)snprintf(modified.source.path,sizeof(modified.source.path),"alternate.hams");
    CHECK(henka_scene_document_set_object(prepared,&modified)==HENKA_SUCCESS);
    CHECK(sandbox3d_project_publish_native_geometry(stage,prepared,manifest,true)!=HENKA_SUCCESS);
    same_document(original,"scene.hscene");
    sandbox3d_project_destroy_native_geometry_stage(stage);stage=NULL;
    expect_file(root_object.source.path,false);expect_file(root_object.source.native_metadata_path,false);
    henka_scene_document_destroy(prepared);prepared=NULL;
    /* Even an altered saved generation at the same logical path is
       rejected. The test owns both files and restores the original fixture
       explicitly after observing the failed publication. */
    CHECK(sandbox3d_project_prepare_assembly_geometry(candidate,folder,"scene.hscene","henka.project",&source,&prepared,&stage)==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object(prepared,recipe.root,&root_object)==HENKA_SUCCESS);
    absolute(path,sizeof(path),"second.hams");
    CHECK(henka_authoring_mesh_save_file(edit,path)==HENKA_SUCCESS);
    CHECK(sandbox3d_project_publish_native_geometry(stage,prepared,manifest,true)!=HENKA_SUCCESS);
    same_document(original,"scene.hscene");
    sandbox3d_project_destroy_native_geometry_stage(stage);stage=NULL;
    expect_file(root_object.source.path,false);expect_file(root_object.source.native_metadata_path,false);
    henka_scene_document_destroy(prepared);prepared=NULL;
    CHECK(henka_authoring_mesh_save_file(b,path)==HENKA_SUCCESS);
    /* Commit exactly one root through canonical existing publication. */
    CHECK(sandbox3d_project_prepare_assembly_geometry(candidate,folder,"scene.hscene","henka.project",&source,&prepared,&stage)==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object(prepared,recipe.root,&root_object)==HENKA_SUCCESS);
    CHECK(sandbox3d_project_publish_native_geometry(stage,prepared,manifest,true)==HENKA_SUCCESS);
    sandbox3d_project_destroy_native_geometry_stage(stage);stage=NULL;
    same_document(prepared,"scene.hscene");
    if(retain) CHECK(henka_scene_document_save_file(prepared,folder,"joined.hscene")==HENKA_SUCCESS);
    expect_file(root_object.source.path,true);expect_file(root_object.source.native_metadata_path,true);
    verify_source("first.hams",a);verify_source("second.hams",b);verify_source("alternate.hams",edit);
    CHECK(sandbox3d_assembly_root_prepare_detach(prepared,folder,&recipe,&detached)==HENKA_SUCCESS);
    CHECK(henka_scene_document_get_object_count(detached)==2U);
    CHECK(henka_scene_document_get_object(detached,first,&modified)==HENKA_SUCCESS&&modified.id==first&&!modified.parent_id&&modified.visible&&modified.physics.enabled&&modified.renderer.enabled);
    CHECK(henka_scene_document_get_object(detached,second,&modified)==HENKA_SUCCESS&&modified.id==second&&!modified.parent_id&&modified.visible==!curb&&modified.physics.enabled&&modified.renderer.enabled);
    /* Normalize only the intentionally consumed monotonic root identity
       via canonical add/remove on a disposable copy; every other encoded
       original record and project property after Detach must be exact. */
    henka_scene_document* normalized=NULL;
    CHECK(henka_scene_document_create(&normalized)==HENKA_SUCCESS);
    CHECK(henka_scene_document_copy(normalized,original)==HENKA_SUCCESS);
    henka_scene_document_object throwaway=henka_scene_document_object_default();
    henka_scene_document_id used_id=0;
    CHECK(henka_scene_document_add_object(normalized,&throwaway,&used_id)==HENKA_SUCCESS&&used_id==recipe.root);
    CHECK(henka_scene_document_remove_object(normalized,used_id)==HENKA_SUCCESS);
    bool equal=false;
    CHECK(henka_scene_document_content_equal(normalized,detached,&equal)==HENKA_SUCCESS&&equal);
    henka_scene_document_destroy(normalized);
    CHECK(sandbox3d_project_save_transaction(detached,manifest,folder,"scene.hscene","henka.project",true)==HENKA_SUCCESS);
    same_document(detached,"scene.hscene");
    verify_source("first.hams",a);verify_source("second.hams",b);verify_source("alternate.hams",edit);
    expect_file(root_object.source.path,true);expect_file(root_object.source.native_metadata_path,true);
    printf("%s: actual unassembled source Join candidate + canonical native generation prepare/cancel/stale rejection/commit + Detach candidate persist passed; %zu candidate and %zu generation allocation failures retained original document/files\n",curb?"curb":"wall",failures,stage_failures);
    if(!retain)
    {
        remove_owned(root_object.source.path);remove_owned(root_object.source.native_metadata_path);
        remove_owned("first.hams");remove_owned("second.hams");remove_owned("alternate.hams");remove_owned("scene.hscene");remove_owned("henka.project");
        CHECK(DROP_DIR(folder)==0);
    }
    sandbox3d_assembly_root_recipe_destroy(&recipe);
    henka_scene_document_destroy(original);henka_scene_document_destroy(candidate);henka_scene_document_destroy(prepared);henka_scene_document_destroy(detached);
    henka_authoring_mesh_destroy(a);henka_authoring_mesh_destroy(b);henka_authoring_mesh_destroy(edit);henka_authoring_mesh_destroy(evaluated);
    henka_settings_destroy(manifest);henka_settings_destroy(metadata);
    CHECK(henka_memory_get_allocation_count()==baseline);
}
int main(int argc,char** argv)
{
    const bool retain=argc==2&&!strcmp(argv[1],"--retain");
    exercise(false,retain);exercise(true,retain);return 0;
}
