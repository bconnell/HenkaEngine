#include <henka/animation2d_asset.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

static bool overlap(const void* a,size_t n,const void* b,size_t m)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n && m && (x<=y ? y-x<n : x-y<m);
}
static FILE* open_file(const char* path,const char* mode)
{
#if defined(_WIN32)
    FILE* file=NULL;
    if (fopen_s(&file,path,mode)!=0) return NULL;
    return file;
#else
    return fopen(path,mode);
#endif
}
henka_result henka_animation2d_asset_read_file(const char* root,const char* relative,
    void* bytes,size_t capacity,size_t* out_size,henka_animation2d_asset_counts* out_counts)
{
    char* path=NULL;
    FILE* file;
    size_t size;
    int extra;
    henka_animation2d_asset_counts counts;
    const size_t limit=capacity<HENKA_ANIMATION2D_ASSET_MAX_BYTES ? capacity : HENKA_ANIMATION2D_ASSET_MAX_BYTES;
    if (!root || !relative || !*relative || !bytes || !limit || !out_size || !out_counts ||
        overlap(bytes,limit,out_size,sizeof(*out_size)) || overlap(bytes,limit,out_counts,sizeof(*out_counts)) ||
        overlap(out_size,sizeof(*out_size),out_counts,sizeof(*out_counts))) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_path_resolve_confined(root,relative,&path);
    if (r!=HENKA_SUCCESS) { henka_free(path); return r; }
    file=open_file(path,"rb"); henka_free(path);
    if (!file) return HENKA_ERROR_PLATFORM;
    size=fread(bytes,1U,limit,file);
    extra=fgetc(file);
    r=ferror(file) ? HENKA_ERROR_PLATFORM : extra!=EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file)!=0) r=HENKA_ERROR_PLATFORM;
    if (r!=HENKA_SUCCESS) return r;
    r=henka_animation2d_asset_inspect(bytes,size,&counts);
    if (r==HENKA_SUCCESS) { *out_size=size; *out_counts=counts; }
    return r;
}
henka_result henka_animation2d_asset_save_file(const henka_animation2d_graph* graph,
    const char* root,const char* relative,void* bytes,size_t capacity)
{
    static const char suffix[]=".hag2-tmp";
    char *path=NULL,*temporary=NULL,*relative_temp=NULL;
    FILE* file=NULL;
    size_t size=0U,length;
    bool owns=false;
    if (!root || !relative || !*relative || !bytes || !capacity) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_path_resolve_confined(root,relative,&path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    length=strlen(relative);
    if (length>SIZE_MAX-sizeof(suffix)) { r=HENKA_ERROR_LIMIT; goto cleanup; }
    relative_temp=henka_malloc(length+sizeof(suffix));
    if (!relative_temp) { r=HENKA_ERROR_OUT_OF_MEMORY; goto cleanup; }
    memcpy(relative_temp,relative,length); memcpy(relative_temp+length,suffix,sizeof(suffix));
    r=henka_path_resolve_confined(root,relative_temp,&temporary);
    if (r!=HENKA_SUCCESS) goto cleanup;
    r=henka_animation2d_asset_encode(graph,bytes,capacity,&size);
    if (r!=HENKA_SUCCESS) goto cleanup;
    r=henka_path_ensure_parent_directory(path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    file=open_file(temporary,"wbx");
    if (!file) { r=HENKA_ERROR_PLATFORM; goto cleanup; }
    owns=true;
    if (fwrite(bytes,1U,size,file)!=size || fflush(file)!=0) { r=HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file)!=0) { file=NULL; r=HENKA_ERROR_PLATFORM; goto cleanup; }
    file=NULL;
    r=henka_file_atomic_replace(temporary,path);
    if (r==HENKA_SUCCESS) owns=false;
cleanup:
    if (file) (void)fclose(file);
    if (owns) (void)remove(temporary);
    henka_free(relative_temp); henka_free(temporary); henka_free(path);
    return r;
}
