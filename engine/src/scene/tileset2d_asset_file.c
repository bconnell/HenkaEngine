#include <henka/tileset2d_asset.h>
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
henka_result henka_tileset2d_asset_read_file(const char* root,const char* relative,
    void* bytes,size_t capacity,size_t* out_size,henka_tileset2d_header* out_header)
{
    char* path=NULL;
    FILE* file;
    size_t size;
    int extra;
    henka_tileset2d_header header;
    const size_t limit=capacity<HENKA_TILESET2D_ASSET_MAX_BYTES ? capacity : HENKA_TILESET2D_ASSET_MAX_BYTES;
    if (!root || !relative || !*relative || !bytes || !limit || !out_size || !out_header ||
        overlap(bytes,limit,out_size,sizeof(*out_size)) || overlap(bytes,limit,out_header,sizeof(*out_header)) ||
        overlap(out_size,sizeof(*out_size),out_header,sizeof(*out_header))) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_path_resolve_confined(root,relative,&path);
    if (r!=HENKA_SUCCESS) { henka_free(path); return r; }
    file=open_file(path,"rb"); henka_free(path);
    if (!file) return HENKA_ERROR_PLATFORM;
    size=fread(bytes,1U,limit,file);
    extra=fgetc(file);
    r=ferror(file) ? HENKA_ERROR_PLATFORM : extra!=EOF ? HENKA_ERROR_LIMIT : HENKA_SUCCESS;
    if (fclose(file)!=0) r=HENKA_ERROR_PLATFORM;
    if (r!=HENKA_SUCCESS) return r;
    r=henka_tileset2d_asset_inspect(bytes,size,&header);
    if (r==HENKA_SUCCESS) { *out_size=size; *out_header=header; }
    return r;
}
static henka_result save_file(const henka_tileset2d_asset* asset,
    const char* root,const char* relative,void* bytes,size_t capacity,bool replace)
{
    static const char suffix[]=".h2ts-tmp";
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
    r=henka_tileset2d_asset_encode(asset,bytes,capacity,&size);
    if (r!=HENKA_SUCCESS) goto cleanup;
    r=henka_path_ensure_parent_directory(path);
    if (r!=HENKA_SUCCESS) goto cleanup;
    file=open_file(temporary,"wbx");
    if (!file) { r=HENKA_ERROR_PLATFORM; goto cleanup; }
    owns=true;
    if (fwrite(bytes,1U,size,file)!=size || fflush(file)!=0) { r=HENKA_ERROR_PLATFORM; goto cleanup; }
    if (fclose(file)!=0) { file=NULL; r=HENKA_ERROR_PLATFORM; goto cleanup; }
    file=NULL;
    r=replace?henka_file_atomic_replace(temporary,path):henka_file_publish_new(temporary,path);
    if (r==HENKA_SUCCESS && replace) owns=false;
cleanup:
    if (file) (void)fclose(file);
    if (owns) (void)remove(temporary);
    henka_free(relative_temp); henka_free(temporary); henka_free(path);
    return r;
}

henka_result henka_tileset2d_asset_save_file(const henka_tileset2d_asset* asset,
    const char* root,const char* relative,void* bytes,size_t capacity)
{
    return save_file(asset,root,relative,bytes,capacity,true);
}
henka_result henka_tileset2d_asset_create_file(const henka_tileset2d_asset* asset,
    const char* root,const char* relative,void* bytes,size_t capacity)
{
    return save_file(asset,root,relative,bytes,capacity,false);
}

struct henka_tileset2d_loaded
{
    henka_tileset2d_asset asset;
    henka_tileset2d_collision* collisions;
    henka_tilemap2d_rule* rules;
};

void henka_tileset2d_close(henka_tileset2d_loaded* loaded)
{
    if (!loaded) return;
    henka_free(loaded->rules);
    henka_free(loaded->collisions);
    henka_free(loaded);
}

const henka_tileset2d_asset* henka_tileset2d_view(const henka_tileset2d_loaded* loaded)
{
    return loaded?&loaded->asset:NULL;
}

henka_result henka_tileset2d_open(const char* root,const char* relative,henka_tileset2d_loaded** out)
{
    if (!root || !relative || !*relative || !out || *out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_tileset2d_loaded* loaded=NULL;
    unsigned char* bytes=henka_malloc(HENKA_TILESET2D_ASSET_MAX_BYTES);
    if (!bytes) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_tileset2d_header header;
    size_t size;
    henka_result r=henka_tileset2d_asset_read_file(root,relative,bytes,HENKA_TILESET2D_ASSET_MAX_BYTES,&size,&header);
    if (r!=HENKA_SUCCESS) goto cleanup;
    loaded=henka_calloc(1U,sizeof(*loaded));
    if (!loaded) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    if (header.collision_count) loaded->collisions=henka_calloc(header.collision_count,sizeof(*loaded->collisions));
    if (header.rule_count) loaded->rules=henka_calloc(header.rule_count,sizeof(*loaded->rules));
    if ((header.collision_count && !loaded->collisions) || (header.rule_count && !loaded->rules))
    {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    const henka_tileset2d_storage storage={loaded->collisions,loaded->rules,header.collision_count,header.rule_count};
    r=henka_tileset2d_asset_decode(bytes,size,&storage,&loaded->asset);
    if (r==HENKA_SUCCESS) {*out=loaded;loaded=NULL;}
cleanup:
    henka_tileset2d_close(loaded);
    henka_free(bytes);
    return r;
}
