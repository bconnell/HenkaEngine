#include <henka/tileset2d_asset.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

#include "../core/persistence_stream.h"

henka_result henka_tileset2d_asset_read_file(const char* root,const char* relative,
    void* bytes,size_t capacity,size_t* out_size,henka_tileset2d_header* out_header)
{
    size_t size;
    henka_tileset2d_header header;
    const size_t limit=capacity<HENKA_TILESET2D_ASSET_MAX_BYTES ? capacity : HENKA_TILESET2D_ASSET_MAX_BYTES;
    if (!root || !relative || !*relative || !bytes || !limit || !out_size || !out_header ||
        henka_persistence_ranges_overlap(bytes,limit,out_size,sizeof(*out_size)) ||
        henka_persistence_ranges_overlap(bytes,limit,out_header,sizeof(*out_header)) ||
        henka_persistence_ranges_overlap(out_size,sizeof(*out_size),out_header,sizeof(*out_header)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_persistence_read_confined_bytes(root,relative,bytes,limit,&size);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_tileset2d_asset_inspect(bytes,size,&header);
    if (r==HENKA_SUCCESS) { *out_size=size; *out_header=header; }
    return r;
}
static henka_result encode_asset(const void* source, void* bytes, size_t capacity, size_t* size)
{
    return henka_tileset2d_asset_encode((const henka_tileset2d_asset*)source,bytes,capacity,size);
}
static henka_result save_file(const henka_tileset2d_asset* asset,
    const char* root,const char* relative,void* bytes,size_t capacity,bool replace)
{
    return henka_persistence_write_confined_asset(root,relative,".h2ts-tmp",asset,
        bytes,capacity,encode_asset,replace);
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
