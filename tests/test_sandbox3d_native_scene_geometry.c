#include "../examples/sandbox3d/native_scene_metadata.h"
#include <henka/authoring_modeling.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "../examples/sandbox3d/project_save_transaction.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <direct.h>
#include <process.h>
#include <windows.h>
#define CREATE_DIRECTORY(p) _mkdir(p)
#define REMOVE_DIRECTORY(p) _rmdir(p)
#define PROCESS_ID() _getpid()
#else
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define CREATE_DIRECTORY(p) mkdir(p,0700)
#define REMOVE_DIRECTORY(p) rmdir(p)
#define PROCESS_ID() getpid()
#endif

#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
/* GNU-compatible linker wrapping is a test-only seam. All real allocations
 * remain under Henka's existing memory owner. */
static size_t fault_index = SIZE_MAX, fault_calls;
void* __real_henka_malloc(size_t size);
void* __real_henka_calloc(size_t count,size_t size);
void* __real_henka_realloc(void* ptr,size_t size);
void* __wrap_henka_malloc(size_t size)
{
    return fault_calls++ == fault_index ? NULL : __real_henka_malloc(size);
}
void* __wrap_henka_calloc(size_t count,size_t size)
{
    return fault_calls++ == fault_index ? NULL : __real_henka_calloc(count,size);
}
void* __wrap_henka_realloc(void* ptr,size_t size)
{
    return fault_calls++ == fault_index ? NULL : __real_henka_realloc(ptr,size);
}
#endif

static size_t count_native_files(const char* root)
{
    size_t count = 0;
#ifdef _WIN32
    char pattern[256];
    WIN32_FIND_DATAA data;
    assert(snprintf(pattern,sizeof(pattern),"%s/henka_native_*.*",root)>0);
    HANDLE search=FindFirstFileA(pattern,&data);
    if (search==INVALID_HANDLE_VALUE) return 0;
    do { ++count; } while (FindNextFileA(search,&data));
    assert(FindClose(search));
#else
    DIR* directory=opendir(root);
    assert(directory);
    struct dirent* entry;
    while ((entry=readdir(directory))!=NULL)
        if (strncmp(entry->d_name,"henka_native_",13)==0 ) ++count;
    assert(closedir(directory)==0);
#endif
    return count;
}

static void verify_source(const char* root,const henka_scene_document* doc,
    henka_scene_document_id id,size_t vertices,size_t faces,char* path,size_t path_size)
{
    henka_scene_document_object object;
    henka_authoring_mesh* mesh=NULL;
    char* resolved=NULL;
    assert(henka_scene_document_get_object(doc,id,&object)==HENKA_SUCCESS);
    assert(object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_AUTHORING_MESH);
    assert(henka_path_resolve_confined(root,object.source.path,&resolved)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_load_file_new(resolved,&mesh)==HENKA_SUCCESS);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    assert(counts.vertices==vertices && counts.faces==faces);
    assert(henka_authoring_mesh_validate(mesh));
    assert(strlen(resolved)<path_size);
    memcpy(path,resolved,strlen(resolved)+1U);
    henka_authoring_mesh_destroy(mesh);
    henka_free(resolved);
}

static void rewrite_scene_version_27(const char* root,const char* relative)
{
    char* path=NULL; FILE* file=NULL;
    const unsigned char version[4]={27U,0U,0U,0U};
    assert(henka_path_resolve_confined(root,relative,&path)==HENKA_SUCCESS);
#ifdef _WIN32
    assert(fopen_s(&file,path,"r+b")==0 && file);
#else
    file=fopen(path,"r+b");assert(file);
#endif
    assert(fseek(file,4L,SEEK_SET)==0 && fwrite(version,1,4,file)==4 && fclose(file)==0);
    henka_free(path);
}

int main(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    char root[96];
    unsigned int attempt=0;
    for (;attempt<128U;++attempt)
    {
        assert(snprintf(root,sizeof(root),"native-scene-geometry-%lu-%u",(unsigned long)PROCESS_ID(),attempt)>0);
        if (CREATE_DIRECTORY(root)==0) break;
    }
    assert(attempt<128U);
    henka_scene_document *input=NULL,*saved=NULL,*disk=NULL,*next=NULL;
    henka_settings* manifest=NULL;
    henka_authoring_mesh *box=NULL,*plane=NULL;
    const henka_authoring_mesh_desc desc={16,32,16,4};
    assert(henka_scene_document_create(&input)==HENKA_SUCCESS);
    assert(henka_scene_document_create(&disk)==HENKA_SUCCESS);
    assert(henka_settings_create(&manifest)==HENKA_SUCCESS);
    assert(henka_settings_set_int(manifest,"schema_version",1)==HENKA_SUCCESS);
    assert(henka_settings_set_string(manifest,"startup_scene","scene.hscene")==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_box(&desc,2,3,4,&box)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_create_plane(&desc,5,6,&plane)==HENKA_SUCCESS);
    henka_scene_document_object object=henka_scene_document_object_default();
    henka_scene_document_id first=0,second=0;
    memcpy(object.name,"Wall",5);
    assert(henka_scene_document_add_object(input,&object,&first)==HENKA_SUCCESS);
    memcpy(object.name,"Floor",6);
    object.transform.position.x=4;
    assert(henka_scene_document_add_object(input,&object,&second)==HENKA_SUCCESS);
    const sandbox3d_project_native_geometry source[]={{first,box,NULL},{second,plane,NULL}};
    /* Existing asset ownership must not silently become a native source. */
    henka_scene_document_object prior;
    assert(henka_scene_document_get_object(input,first,&prior)==HENKA_SUCCESS);
    object=prior;
    object.source.kind=HENKA_SCENE_DOCUMENT_SOURCE_ASSET;
    object.source.asset_kind=HENKA_SCENE_DOCUMENT_ASSET_MESH;
    memcpy(object.source.path,"existing.obj",13);
    assert(henka_scene_document_set_object(input,&object)==HENKA_SUCCESS);
    assert(sandbox3d_project_save_native_geometry_transaction(input,manifest,root,
        "scene.hscene","henka.project",false,source,2,&saved)!=HENKA_SUCCESS);
    assert(!saved && count_native_files(root)==0);
    assert(henka_scene_document_set_object(input,&prior)==HENKA_SUCCESS);
    assert(sandbox3d_project_save_native_geometry_transaction(input,manifest,root,
        "scene.hscene","henka.project",false,source,2,&saved)==HENKA_SUCCESS);
    assert(count_native_files(root)==2);
    assert(henka_scene_document_get_object(input,first,&object)==HENKA_SUCCESS);
    assert(object.source.kind==HENKA_SCENE_DOCUMENT_SOURCE_NONE);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    bool equal=false;
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    char old_wall[1024],old_floor[1024],new_wall[1024];
    verify_source(root,disk,first,8,6,old_wall,sizeof(old_wall));
    verify_source(root,disk,second,4,1,old_floor,sizeof(old_floor));
    assert(strcmp(old_wall,old_floor)!=0);
    bool mesh_matches=false;
    assert(henka_authoring_mesh_matches_file(box,old_wall,&mesh_matches)==HENKA_SUCCESS && mesh_matches);
    assert(henka_authoring_mesh_matches_file(plane,old_wall,&mesh_matches)==HENKA_SUCCESS && !mesh_matches);
    henka_authoring_mesh* same_mesh=NULL;
    assert(henka_authoring_mesh_load_file_new(old_wall,&same_mesh)==HENKA_SUCCESS);
    assert(henka_authoring_mesh_matches_file(same_mesh,old_wall,&mesh_matches)==HENKA_SUCCESS && mesh_matches);
    henka_authoring_mesh_destroy(same_mesh);
    char compare_path[256];
    assert(snprintf(compare_path,sizeof(compare_path),"%s/compare.hams",root)>0);
    assert(henka_authoring_mesh_save_file_new(box,compare_path)==HENKA_SUCCESS);
    FILE* trailing=NULL;
#ifdef _WIN32
    assert(fopen_s(&trailing,compare_path,"ab")==0 && trailing);
#else
    trailing=fopen(compare_path,"ab");assert(trailing);
#endif
    assert(fputc(7,trailing)!=EOF && fclose(trailing)==0);
    assert(henka_authoring_mesh_matches_file(box,compare_path,&mesh_matches)==HENKA_SUCCESS && !mesh_matches);
    assert(remove(compare_path)==0);

    assert(henka_scene_document_save_file(saved,root,"legacy.hscene")==HENKA_SUCCESS);
    rewrite_scene_version_27(root,"legacy.hscene");
    assert(henka_scene_document_load_file(disk,root,"legacy.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(disk,first,&object)==HENKA_SUCCESS && !object.source.native_metadata_path[0]);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    char legacy_path[256];assert(snprintf(legacy_path,sizeof(legacy_path),"%s/legacy.hscene",root)>0);
    assert(remove(legacy_path)==0);

    assert(henka_scene_document_get_object(disk,second,&object)==HENKA_SUCCESS);
    assert(object.transform.position.x==4);
    /* A manifest alias must not overwrite the authoritative scene. */
    char scene_file[256], alias_file[256];
    assert(snprintf(scene_file,sizeof(scene_file),"%s/scene.hscene",root)>0);
    assert(snprintf(alias_file,sizeof(alias_file),"%s/alias.project",root)>0);
#ifdef _WIN32
    assert(CreateHardLinkA(alias_file,scene_file,NULL));
#else
    assert(link(scene_file,alias_file)==0);
#endif
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","alias.project",true,source,2,&next)!=HENKA_SUCCESS);
    assert(!next && count_native_files(root)==2 && remove(alias_file)==0);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    /* A rejected overwrite must retire only its newly staged files. */
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",false,source,2,&next)!=HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t boundaries=fault_calls;
    for (size_t i=0; i<boundaries; ++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0; fault_index=i;
        const henka_result result=sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
            "scene.hscene","henka.project",false,source,2,&next);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !next);
        assert(henka_memory_get_allocation_count()==before);
        assert(count_native_files(root)==2);
        assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
        assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    }
    printf("Fault injection boundaries: %zu\n",boundaries);
#endif
    assert(!next && count_native_files(root)==2);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    const sandbox3d_project_native_geometry duplicate[]={{first,box,NULL},{first,plane,NULL}};
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",true,duplicate,2,&next)!=HENKA_SUCCESS);
    assert(!next && count_native_files(root)==2);
    /* A pre-existing manifest stage is not owned by this attempt. Refuse
     * to overwrite it, keep the old scene, and retire new geometry. */
    char blocked_stage[256];
    assert(snprintf(blocked_stage,sizeof(blocked_stage),"%s/.henka-save",root)>0);
    FILE* sentinel=NULL;
#ifdef _WIN32
    assert(fopen_s(&sentinel,blocked_stage,"wb")==0 && sentinel);
#else
    sentinel=fopen(blocked_stage,"wb"); assert(sentinel);
#endif
    assert(fputs("preserve me",sentinel)>=0 && fclose(sentinel)==0);
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",true,source,2,&next)!=HENKA_SUCCESS);
    assert(!next && count_native_files(root)==2);
#ifdef _WIN32
    assert(fopen_s(&sentinel,blocked_stage,"rb")==0 && sentinel);
#else
    sentinel=fopen(blocked_stage,"rb"); assert(sentinel);
#endif
    char sentinel_bytes[16]={0};
    assert(fread(sentinel_bytes,1,11,sentinel)==11 && fclose(sentinel)==0);
    assert(strcmp(sentinel_bytes,"preserve me")==0 && remove(blocked_stage)==0);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(saved,disk,&equal)==HENKA_SUCCESS && equal);
    /* Change one object; preserve the other source and both previous files. */
    const sandbox3d_project_native_geometry changed={first,plane,NULL};
    assert(sandbox3d_project_save_native_geometry_transaction(saved,manifest,root,
        "scene.hscene","henka.project",true,&changed,1,&next)==HENKA_SUCCESS);
    assert(count_native_files(root)==3);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    verify_source(root,disk,first,4,1,new_wall,sizeof(new_wall));
    assert(strcmp(new_wall,old_wall)!=0);
    char retained[1024];
    verify_source(root,saved,first,8,6,retained,sizeof(retained));
    assert(strcmp(retained,old_wall)==0);
    verify_source(root,disk,second,4,1,retained,sizeof(retained));
    assert(strcmp(retained,old_floor)==0);
    /* Save As under a missing, confined parent retains old project-relative
     * sources and stages changed geometry beside the new scene. */
    henka_scene_document* nested=NULL;
    assert(sandbox3d_project_save_native_geometry_transaction(next,manifest,root,
        "nested/scene.hscene","henka.project",false,&changed,1,&nested)==HENKA_SUCCESS);
    assert(henka_scene_document_load_file(disk,root,"nested/scene.hscene")==HENKA_SUCCESS);
    char nested_mesh[1024]; verify_source(root,disk,first,4,1,nested_mesh,sizeof(nested_mesh));
    verify_source(root,disk,second,4,1,retained,sizeof(retained));
    assert(strcmp(retained,old_floor)==0 && remove(nested_mesh)==0);
    char nested_path[256];
    assert(snprintf(nested_path,sizeof(nested_path),"%s/nested/scene.hscene",root)>0);
    assert(remove(nested_path)==0);
    assert(snprintf(nested_path,sizeof(nested_path),"%s/nested",root)>0);
    assert(REMOVE_DIRECTORY(nested_path)==0);
    henka_scene_document_destroy(nested);nested=NULL;
    /* Optional metadata is a distinct immutable generation bound to the same
     * HAMS source by HSCN v28. A geometry-only replacement must not drop it. */
    henka_settings* metadata=NULL;
    henka_settings* loaded_metadata=NULL;
    henka_scene_document* rich=NULL;
    henka_authoring_modifier_recipe recipe={0};
    sandbox3d_paint working={0};
    working.image.pixel[0][0]=7U;
    assert(sandbox3d_scene_metadata_encode(&recipe,&working,NULL,&metadata)==HENKA_SUCCESS);
    assert(henka_settings_create(&loaded_metadata)==HENKA_SUCCESS);
    /* The applied image is independent of the current working pixels. */
    sandbox3d_tile applied={0};
    applied.pixel[0][0]=9U;
    henka_settings* rendered_metadata=NULL;
    sandbox3d_native_scene_metadata decoded={0};
    /* A damaged mode flag must never silently flatten a hidden layer. */
    working.base_hidden=true;
    assert(sandbox3d_scene_metadata_encode(&recipe,&working,NULL,&rendered_metadata)==HENKA_SUCCESS);
    assert(henka_settings_set_string(rendered_metadata,"native_scene.layered","invalid")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_bool(rendered_metadata,"native_scene.layered",false)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_remove(rendered_metadata,"native_scene.layered")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    henka_settings_destroy(rendered_metadata);
    rendered_metadata=NULL;
    working.base_hidden=false;
    assert(sandbox3d_scene_metadata_encode(&recipe,&working,&applied,&rendered_metadata)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
    assert(decoded.paint.image.pixel[0][0]==7U && decoded.applied_tile.pixel[0][0]==9U && decoded.applied);
    henka_scene_document_renderer renderer=henka_scene_document_object_default().renderer;
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)!=HENKA_SUCCESS);
    renderer.material_override=true;
    renderer.texture_override_mask=HENKA_SCENE_DOCUMENT_TEXTURE_OVERRIDE_BASE_COLOR;
    memcpy(renderer.material_path,"fixture.material",sizeof("fixture.material"));
    sandbox3d_paint_identity(&applied,renderer.base_color_texture_path,sizeof(renderer.base_color_texture_path));
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)==HENKA_SUCCESS);
    renderer.base_color_texture_path[strlen(renderer.base_color_texture_path)-1U]='z';
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)!=HENKA_SUCCESS);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(rendered_metadata);
    /* HMeta v3 preserves the native material codec's entries as a separate
     * definition map; this headless test is structural, not GPU acceptance. */
    henka_settings* definition=NULL;
    assert(henka_settings_create(&definition)==HENKA_SUCCESS);
    assert(henka_settings_set_int(definition,"material.file_version",2)==HENKA_SUCCESS);
    assert(henka_settings_set_string(definition,"part.0.material.roughness","0.25")==HENKA_SUCCESS);
    const char *definition_key=NULL,*definition_value=NULL;
    assert(henka_settings_get_entry_at(definition,1U,&definition_key,&definition_value)==HENKA_SUCCESS);
    assert(!strcmp(definition_key,"part.0.material.roughness") && !strcmp(definition_value,"0.25"));
    assert(henka_settings_get_entry_at(definition,2U,&definition_key,&definition_value)!=HENKA_SUCCESS);
    rendered_metadata=NULL;
    const char definition_identity[]="runtime/native-authoring/fixture/material";
    assert(sandbox3d_scene_metadata_encode_full(&recipe,&working,&applied,definition,definition_identity,&rendered_metadata)==HENKA_SUCCESS);
    assert(henka_settings_set_string(rendered_metadata,"native_scene.applied","invalid")==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_bool(rendered_metadata,"native_scene.applied",false)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_ERROR_ASSET_SOURCE);
    assert(henka_settings_set_bool(rendered_metadata,"native_scene.applied",true)==HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t definition_boundaries=fault_calls;
#endif
    assert(henka_settings_equal(definition,decoded.definition) && decoded.applied && decoded.applied_tile.pixel[0][0]==9U);
    memcpy(renderer.material_path,definition_identity,sizeof(definition_identity));
    sandbox3d_paint_identity(&applied,renderer.base_color_texture_path,sizeof(renderer.base_color_texture_path));
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_validate_material_file(root,&decoded,&renderer)==HENKA_SUCCESS);
    renderer.material_path[sizeof(definition_identity)-3U]='x';
    assert(sandbox3d_scene_metadata_validate_renderer(&decoded,&renderer)!=HENKA_SUCCESS);
    sandbox3d_scene_metadata_destroy(&decoded);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    for (size_t i=0;i<definition_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode(rendered_metadata,&decoded);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !decoded.definition && !decoded.paint.layers);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Runtime definition metadata decode allocation boundaries: %zu\n",definition_boundaries);
#endif
    henka_settings_destroy(rendered_metadata);
    rendered_metadata=NULL;
    henka_skeleton rig={0};
    henka_skeleton_bone joint={0};
    joint.parent=HENKA_SKELETON_NO_PARENT;
    joint.rest=henka_transform_identity();
    joint.length=1.0f;
    memcpy(joint.name,"root",sizeof("root"));
    uint32_t joint_id;
    assert(henka_skeleton_append(&rig,&joint,&joint_id)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&working,&applied,definition,
        definition_identity,&rig,&rendered_metadata)==HENKA_SUCCESS);
    henka_skeleton_destroy(&rig);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_scene_metadata_decode(rendered_metadata,&decoded)==HENKA_SUCCESS);
    assert(decoded.rig.count==1 && !strcmp(decoded.rig.bones[0].name,"root"));
    assert(henka_settings_equal(definition,decoded.definition) && decoded.applied && decoded.applied_tile.pixel[0][0]==9U);
    sandbox3d_scene_metadata_destroy(&decoded);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t rig_boundaries=fault_calls;
    for (size_t i=0;i<rig_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode(rendered_metadata,&decoded);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !decoded.rig.bones && !decoded.definition && !decoded.paint.layers);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Rig metadata decode allocation boundaries: %zu\n",rig_boundaries);
#endif
    henka_settings_destroy(rendered_metadata);
    henka_settings_destroy(definition);
    const sandbox3d_project_native_geometry rich_source={first,box,metadata};
    assert(sandbox3d_project_save_native_geometry_transaction(next,manifest,root,
        "scene.hscene","henka.project",true,&rich_source,1,&rich)==HENKA_SUCCESS);
    assert(count_native_files(root)==5);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
#endif
    assert(sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
        "scene.hscene","henka.project",false,&rich_source,1,&nested)!=HENKA_SUCCESS && !nested);
    assert(count_native_files(root)==5);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    const size_t rich_boundaries=fault_calls;
    for (size_t i=0;i<rich_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
            "scene.hscene","henka.project",false,&rich_source,1,&nested);
        fault_index=SIZE_MAX;
        assert(result!=HENKA_SUCCESS && !nested && count_native_files(root)==5);
        assert(henka_memory_get_allocation_count()==before);
        assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
        assert(henka_scene_document_content_equal(rich,disk,&equal)==HENKA_SUCCESS && equal);
    }
    printf("Rich metadata fault injection boundaries: %zu\n",rich_boundaries);
#endif
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(disk,first,&object)==HENKA_SUCCESS);
    char* metadata_path=NULL;
    assert(object.source.native_metadata_path[0] && strcmp(object.source.native_metadata_path,object.source.path)!=0);
    assert(henka_path_resolve_confined(root,object.source.native_metadata_path,&metadata_path)==HENKA_SUCCESS);
    assert(henka_settings_load_file(loaded_metadata,metadata_path)==HENKA_SUCCESS);
    assert(henka_settings_equal(loaded_metadata,metadata));
    assert(henka_settings_set_string(metadata,"example.state","do not clobber")==HENKA_SUCCESS);
    assert(henka_settings_save_file_new(metadata,metadata_path)!=HENKA_SUCCESS);
    assert(henka_settings_load_file(loaded_metadata,metadata_path)==HENKA_SUCCESS);
    assert(!henka_settings_has_key(loaded_metadata,"example.state"));
    assert(sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
        "scene.hscene","henka.project",true,&changed,1,&nested)!=HENKA_SUCCESS && !nested);
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(rich,disk,&equal)==HENKA_SUCCESS && equal);
    assert(henka_scene_document_save_file(rich,root,"legacy.hscene")==HENKA_SUCCESS);
    rewrite_scene_version_27(root,"legacy.hscene");
    assert(henka_scene_document_load_file(disk,root,"legacy.hscene")!=HENKA_SUCCESS);
    assert(henka_scene_document_content_equal(rich,disk,&equal)==HENKA_SUCCESS && equal);
    assert(remove(legacy_path)==0);
    char rich_mesh[1024];verify_source(root,disk,first,8,6,rich_mesh,sizeof(rich_mesh));
    /* Publish the bound rest source through the real generation transaction,
     * then reopen using only the on-disk HSCN and its referenced files. */
    assert(henka_skeleton_append(&rig,&joint,&joint_id)==HENKA_SUCCESS);
    henka_skin_binding* binding=NULL;
    assert(henka_skin_binding_create(box,&rig,1U,&binding)==HENKA_SUCCESS);
    henka_settings* bound_settings=NULL;
    assert(sandbox3d_scene_metadata_encode_rig(&recipe,&working,NULL,NULL,NULL,&rig,&bound_settings)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_binding(bound_settings,binding)==HENKA_SUCCESS);
    henka_skeletal_clip* slots[2]={NULL,NULL};
    assert(henka_skeletal_clip_create(&rig,20U,&slots[1])==HENKA_SUCCESS);
    henka_skeletal_key sample={0};
    sample.local=henka_transform_identity();
    sample.local.position.y=2.0f;
    sample.tick=10U;
    assert(henka_skeletal_clip_set_key(slots[1],&sample)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_attach_clips(bound_settings,slots,2U,1U)==HENKA_SUCCESS);
    henka_skeletal_clip_destroy(slots[1]);
#if defined(HENKA_NATIVE_SCENE_FAULT_INJECTION)
    fault_calls=0;
    assert(sandbox3d_scene_metadata_decode_mesh(bound_settings,box,&decoded)==HENKA_SUCCESS);
    const size_t animated_boundaries=fault_calls;
    sandbox3d_scene_metadata_destroy(&decoded);
    size_t fallback_count=0;
    for (size_t i=0;i<animated_boundaries;++i)
    {
        const size_t before=henka_memory_get_allocation_count();
        fault_calls=0;fault_index=i;
        const henka_result result=sandbox3d_scene_metadata_decode_mesh(bound_settings,box,&decoded);
        fault_index=SIZE_MAX;
        if (result==HENKA_SUCCESS)
        {
            /* Optional spatial index allocation can fall back to exact scanning. */
            assert(decoded.binding && decoded.rig.count==1U && decoded.slots==2U && decoded.clips[1]);
            assert(henka_skeletal_clip_get_key_count(decoded.clips[1])==1U);
            henka_settings* verification=NULL;
            assert(sandbox3d_scene_metadata_encode_rig(&decoded.recipe,&decoded.paint,NULL,NULL,NULL,
                &decoded.rig,&verification)==HENKA_SUCCESS);
            assert(sandbox3d_scene_metadata_attach_binding(verification,decoded.binding)==HENKA_SUCCESS);
            assert(sandbox3d_scene_metadata_attach_clips(verification,decoded.clips,decoded.slots,decoded.active_slot)==HENKA_SUCCESS);
            assert(henka_settings_equal(bound_settings,verification));
            henka_settings_destroy(verification);
            ++fallback_count;
            sandbox3d_scene_metadata_destroy(&decoded);
        }
        else assert(!decoded.binding && !decoded.rig.bones && !decoded.clips && !decoded.paint.layers);
        assert(henka_memory_get_allocation_count()==before);
    }
    printf("Animated metadata boundaries: %zu, complete fallback results: %zu\n",animated_boundaries,fallback_count);
#endif
    henka_skin_binding_destroy(binding);
    henka_skeleton_destroy(&rig);
    const sandbox3d_project_native_geometry bound_source={first,box,bound_settings};
    assert(sandbox3d_project_save_native_geometry_transaction(rich,manifest,root,
        "scene.hscene","henka.project",true,&bound_source,1,&nested)==HENKA_SUCCESS);
    henka_settings_destroy(bound_settings);bound_settings=NULL;
    assert(henka_scene_document_load_file(disk,root,"scene.hscene")==HENKA_SUCCESS);
    assert(henka_scene_document_get_object(disk,first,&object)==HENKA_SUCCESS);
    assert(sandbox3d_scene_metadata_load(root,&object,&bound_settings,&decoded)==HENKA_SUCCESS);
    assert(decoded.binding && decoded.rig.count==1 && decoded.paint.image.pixel[0][0]==7U);
    assert(decoded.slots==2U && !decoded.clips[0] && decoded.active_slot==1U);
    assert(henka_skeletal_clip_get_key(decoded.clips[1],0U,&sample)==HENKA_SUCCESS);
    assert(sample.tick==10U && sample.local.position.y==2.0f);
    assert(henka_authoring_mesh_get_counts(henka_skin_binding_get_rest_mesh(decoded.binding)).vertices==8U);
    sandbox3d_scene_metadata_destroy(&decoded);
    henka_settings_destroy(bound_settings);
    char* bound_path=NULL;
    assert(henka_path_resolve_confined(root,object.source.native_metadata_path,&bound_path)==HENKA_SUCCESS);
    char bound_mesh[1024];verify_source(root,disk,first,8,6,bound_mesh,sizeof(bound_mesh));
    assert(remove(bound_mesh)==0 && remove(bound_path)==0);
    henka_free(bound_path);
    henka_scene_document_destroy(nested);nested=NULL;
    assert(remove(rich_mesh)==0 && remove(metadata_path)==0);
    henka_free(metadata_path);
    henka_settings_destroy(loaded_metadata);henka_settings_destroy(metadata);
    henka_scene_document_destroy(rich);
    assert(remove(old_wall)==0 && remove(old_floor)==0 && remove(new_wall)==0);
    char path[256];
    assert(snprintf(path,sizeof(path),"%s/scene.hscene",root)>0); assert(remove(path)==0);
    assert(snprintf(path,sizeof(path),"%s/henka.project",root)>0); assert(remove(path)==0);
    assert(REMOVE_DIRECTORY(root)==0);
    henka_scene_document_destroy(next); henka_scene_document_destroy(disk);
    henka_scene_document_destroy(saved); henka_scene_document_destroy(input);
    henka_authoring_mesh_destroy(box); henka_authoring_mesh_destroy(plane);
    henka_settings_destroy(manifest);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Native scene geometry transaction PASS");
    return 0;
}
