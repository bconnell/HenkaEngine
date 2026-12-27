#include <henka/animation2d_asset.h>
#include <henka/persistence.h>
#include <henka/memory.h>
#include <stdio.h>
#include <string.h>

#include "../core/persistence_stream.h"

henka_result henka_animation2d_asset_read_file(const char* root,const char* relative,
    void* bytes,size_t capacity,size_t* out_size,henka_animation2d_asset_counts* out_counts)
{
    size_t size;
    henka_animation2d_asset_counts counts;
    const size_t limit=capacity<HENKA_ANIMATION2D_ASSET_MAX_BYTES ? capacity : HENKA_ANIMATION2D_ASSET_MAX_BYTES;
    if (!root || !relative || !*relative || !bytes || !limit || !out_size || !out_counts ||
        henka_persistence_ranges_overlap(bytes,limit,out_size,sizeof(*out_size)) ||
        henka_persistence_ranges_overlap(bytes,limit,out_counts,sizeof(*out_counts)) ||
        henka_persistence_ranges_overlap(out_size,sizeof(*out_size),out_counts,sizeof(*out_counts)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_persistence_read_confined_bytes(root,relative,bytes,limit,&size);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_animation2d_asset_inspect(bytes,size,&counts);
    if (r==HENKA_SUCCESS) { *out_size=size; *out_counts=counts; }
    return r;
}
static henka_result encode_asset(const void* source, void* bytes, size_t capacity, size_t* size)
{
    return henka_animation2d_asset_encode((const henka_animation2d_graph*)source,bytes,capacity,size);
}
henka_result henka_animation2d_asset_save_file(const henka_animation2d_graph* graph,
    const char* root,const char* relative,void* bytes,size_t capacity)
{
    return henka_persistence_write_confined_asset(root,relative,".hag2-tmp",graph,
        bytes,capacity,encode_asset,true);
}
