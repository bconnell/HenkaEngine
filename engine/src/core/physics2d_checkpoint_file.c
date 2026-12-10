#include <henka/physics2d_world.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

static FILE* checkpoint_open(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* file=NULL;
    if (fopen_s(&file,path,mode)!=0) return NULL;
    return file;
#else
    return fopen(path,mode);
#endif
}
henka_result henka_world2d_checkpoint_save_file(const henka_world2d* world,
    const henka_world2d_config* config,const char* root,const char* relative_path,
    void* bytes,size_t capacity)
{
    static const char suffix[]=".h2pw-tmp";
    char* path=NULL;
    char* temporary=NULL;
    char* relative_temp=NULL;
    FILE* file=NULL;
    bool owns_temp=false;
    size_t size=0U,length;
    henka_result result;
    if (!root || !relative_path || !relative_path[0] || !bytes || !capacity)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result=henka_world2d_checkpoint_encode(world,config,bytes,capacity,&size);
    if (result!=HENKA_SUCCESS) return result;
    result=henka_path_resolve_confined(root,relative_path,&path);
    if (result!=HENKA_SUCCESS) goto cleanup;
    length=strlen(relative_path);
    if (length>SIZE_MAX-sizeof(suffix)) { result=HENKA_ERROR_LIMIT; goto cleanup; }
    relative_temp=henka_malloc(length+sizeof(suffix));
    if (!relative_temp) { result=HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
    memcpy(relative_temp,relative_path,length);
    memcpy(relative_temp+length,suffix,sizeof(suffix));
    result=henka_path_resolve_confined(root,relative_temp,&temporary);
    if (result!=HENKA_SUCCESS) goto cleanup;
    result=henka_path_ensure_parent_directory(path);
    if (result!=HENKA_SUCCESS) goto cleanup;
    /* C11 exclusive-create mode. Fail closed if an older platform does
     * not support it, or another writer owns the sibling temp file. */
    file=checkpoint_open(temporary,"wbx");
    if (!file) { result=HENKA_ERROR_PLATFORM; goto cleanup; }
    owns_temp=true;
    if (fwrite(bytes,1U,size,file)!=size || fflush(file)!=0)
    { result=HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file)!=0) { file=NULL; result=HENKA_ERROR_PLATFORM; goto cleanup; }
    file=NULL;
    result=henka_file_atomic_replace(temporary,path);
    if (result==HENKA_SUCCESS) owns_temp=false;
cleanup:
    if (file) (void)fclose(file);
    if (owns_temp) (void)remove(temporary);
    henka_free(relative_temp); henka_free(temporary); henka_free(path);
    return result;
}
henka_result henka_world2d_checkpoint_load_file(const char* root,const char* relative_path,
    void* bytes,size_t capacity,henka_world2d* world,henka_world2d* scratch,
    henka_world2d_config* config)
{
    char* path=NULL;
    FILE* file=NULL;
    size_t limit,size;
    int extra;
    henka_result result;
    if (!root || !relative_path || !relative_path[0] || !bytes || !capacity ||
        !world || !scratch || world==scratch || !config) return HENKA_ERROR_INVALID_ARGUMENT;
    result=henka_path_resolve_confined(root,relative_path,&path);
    if (result!=HENKA_SUCCESS) { henka_free(path); return result; }
    file=checkpoint_open(path,"rb");
    henka_free(path);
    if (!file) return HENKA_ERROR_PLATFORM;
    limit=capacity<HENKA_WORLD2D_CHECKPOINT_MAX_BYTES ? capacity : HENKA_WORLD2D_CHECKPOINT_MAX_BYTES;
    size=fread(bytes,1U,limit,file);
    extra=fgetc(file);
    result=ferror(file) ? HENKA_ERROR_PLATFORM : extra!=EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file)!=0) result=HENKA_ERROR_PLATFORM;
    if (result!=HENKA_SUCCESS) return result;
    return henka_world2d_checkpoint_decode(bytes,size,world,scratch,config);
}
