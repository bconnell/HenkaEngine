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
    assert(snprintf(pattern,sizeof(pattern),"%s/henka_native_*.hams",root)>0);
    HANDLE search=FindFirstFileA(pattern,&data);
    if (search==INVALID_HANDLE_VALUE) return 0;
    do { ++count; } while (FindNextFileA(search,&data));
    assert(FindClose(search));
#else
    DIR* directory=opendir(root);
    assert(directory);
    struct dirent* entry;
    while ((entry=readdir(directory))!=NULL)
        if (strncmp(entry->d_name,"henka_native_",13)==0 && strstr(entry->d_name,".hams")) ++count;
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
    const sandbox3d_project_native_geometry source[]={{first,box},{second,plane}};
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
    const sandbox3d_project_native_geometry duplicate[]={{first,box},{first,plane}};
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
    const sandbox3d_project_native_geometry changed={first,plane};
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
    henka_scene_document_destroy(nested);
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
