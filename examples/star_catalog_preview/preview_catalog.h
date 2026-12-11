#ifndef HENKA_STAR_PREVIEW_CATALOG_H
#define HENKA_STAR_PREVIEW_CATALOG_H
#include <henka/star_catalog_asset.h>
#include <henka/memory.h>
#include "preview_observation.h"

typedef struct star_preview_catalog {
    henka_star_catalog_entry* entries;
    size_t count;
} star_preview_catalog;

static inline void star_preview_catalog_destroy(star_preview_catalog* catalog)
{
    if (!catalog) return;
    henka_free(catalog->entries);
    *catalog=(star_preview_catalog){0};
}

/* A validated immutable snapshot, loaded once for an interactive session.
 * The output must be empty. Failure leaves it unchanged. */
static inline henka_result star_preview_catalog_load(const star_preview_options* options,star_preview_catalog* out)
{
    if (!options || !out || out->entries || out->count) return HENKA_ERROR_INVALID_ARGUMENT;
    star_preview_catalog next={0};
    next.entries=henka_malloc(HENKA_STAR_CATALOG_MAX_ENTRIES*sizeof(*next.entries));
    void* bytes=henka_malloc(HENKA_STAR_CATALOG_ASSET_MAX_BYTES);
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    if (next.entries && bytes)
        r=henka_star_catalog_asset_load(options->root,options->path,bytes,HENKA_STAR_CATALOG_ASSET_MAX_BYTES,
            next.entries,HENKA_STAR_CATALOG_MAX_ENTRIES,&next.count);
    henka_free(bytes);
    if (r==HENKA_SUCCESS) *out=next;
    else star_preview_catalog_destroy(&next);
    return r;
}

/* Project a stable snapshot at an explicit epoch. All pixel and catalog
 * storage must be disjoint. No source mutation or renderer ownership. */
static inline henka_result star_preview_render_pixels(const star_preview_options* options,
    const star_preview_catalog* catalog,uint32_t width,uint32_t height,float* pixels,size_t capacity,size_t* visible)
{
    if (!options || !catalog || !visible || !pixels ||
        catalog->count>HENKA_STAR_CATALOG_MAX_ENTRIES || (catalog->count && !catalog->entries))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_star_raster_atmosphere atmosphere;
    henka_result r=star_preview_atmosphere(options,&atmosphere);
    if (r!=HENKA_SUCCESS) return r;
    henka_star_catalog_sample* samples=NULL;
    if (catalog->count)
    {
        samples=henka_malloc(catalog->count*sizeof(*samples));
        if (!samples) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    size_t used=0U;
    r=henka_star_catalog_project(options->tt,options->ut1,options->latitude,options->longitude,
        catalog->entries,catalog->count,0.0f,options->magnitude,samples,catalog->count,&used);
    if (r==HENKA_SUCCESS)
    {
        if (options->atmospheric || options->twilight)
            r=henka_star_catalog_rasterize_atmospheric(samples,used,width,height,
                STAR_PREVIEW_BACKGROUND,options->flux_scale,atmosphere,pixels,capacity);
        else r=henka_star_catalog_rasterize(samples,used,width,height,
                STAR_PREVIEW_BACKGROUND,options->flux_scale,pixels,capacity);
    }
    if (r==HENKA_SUCCESS) *visible=used;
    henka_free(samples);
    return r;
}

/* Convenience for bounded single-use callers and the file regression. */
static inline henka_result star_preview_load_pixels(const star_preview_options* options,
    uint32_t width,uint32_t height,float* pixels,size_t capacity,size_t* visible)
{
    if (!options || !pixels || !visible) return HENKA_ERROR_INVALID_ARGUMENT;
    star_preview_catalog catalog={0};
    henka_result r=star_preview_catalog_load(options,&catalog);
    if (r==HENKA_SUCCESS) r=star_preview_render_pixels(options,&catalog,width,height,pixels,capacity,visible);
    star_preview_catalog_destroy(&catalog);
    return r;
}
#endif
