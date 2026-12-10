#ifndef HENKA_STAR_PREVIEW_CATALOG_H
#define HENKA_STAR_PREVIEW_CATALOG_H
#include <henka/star_catalog_asset.h>
#include <henka/star_catalog_raster.h>
#include <henka/memory.h>
#include "../star_catalog_import/star_catalog_csv.h"

#define STAR_PREVIEW_WIDTH 1024U
#define STAR_PREVIEW_HEIGHT (STAR_PREVIEW_WIDTH/2U)
#define STAR_PREVIEW_BACKGROUND 0.001f
#define STAR_PREVIEW_FLUX_SCALE 12.0f

typedef struct star_preview_options {
    const char* root;
    const char* path;
    double tt,ut1,latitude,longitude;
    uint32_t frames;
} star_preview_options;

/* C numeric locale is selected by the standalone tool, not by the engine. */
static inline bool star_preview_parse(int argc,char* const* argv,star_preview_options* out)
{
    if (!out || !argv || (argc!=7 && argc!=9)) return false;
    for (int i=1;i<argc;++i) if (!argv[i] || !*argv[i]) return false;
    star_preview_options next={0};
    next.root=argv[1];next.path=argv[2];
    for (int i=3;i<=6;++i) if (strlen(argv[i])>64U) return false;
    if (!csv_number(argv[3],&next.tt) || !csv_number(argv[4],&next.ut1) ||
        !csv_number(argv[5],&next.latitude) || !csv_number(argv[6],&next.longitude)) return false;
    henka_star_frame frame;
    if (henka_star_j2000_frame_evaluate(next.tt,next.ut1,next.latitude,next.longitude,&frame)!=HENKA_SUCCESS)
        return false;
    if (argc==9)
    {
        uint64_t frames;
        if (strcmp(argv[7],"--frames")!=0 || strlen(argv[8])>6U || !csv_id(argv[8],&frames) || frames>100000U)
            return false;
        next.frames=(uint32_t)frames;
    }
    *out=next;return true;
}

/* Catalog and projection storage are temporary. The caller owns the image.
 * No source mutation, runtime texture ownership or per-frame allocation. */
static inline henka_result star_preview_load_pixels(const star_preview_options* options,
    uint32_t width,uint32_t height,float* pixels,size_t capacity,size_t* visible)
{
    if (!options || !visible || !pixels) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_star_catalog_entry* entries=henka_malloc(HENKA_STAR_CATALOG_MAX_ENTRIES*sizeof(*entries));
    void* bytes=henka_malloc(HENKA_STAR_CATALOG_ASSET_MAX_BYTES);
    henka_star_catalog_sample* samples=NULL;
    size_t count=0U,used=0U;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    if (!entries || !bytes) goto cleanup;
    r=henka_star_catalog_asset_load(options->root,options->path,bytes,HENKA_STAR_CATALOG_ASSET_MAX_BYTES,
        entries,HENKA_STAR_CATALOG_MAX_ENTRIES,&count);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (count)
    {
        samples=henka_malloc(count*sizeof(*samples));
        if (!samples) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    }
    r=henka_star_catalog_project(options->tt,options->ut1,options->latitude,options->longitude,
        entries,count,0.0f,8.0f,samples,count,&used);
    if (r==HENKA_SUCCESS) r=henka_star_catalog_rasterize(samples,used,width,height,
        STAR_PREVIEW_BACKGROUND,STAR_PREVIEW_FLUX_SCALE,pixels,capacity);
    if (r==HENKA_SUCCESS) *visible=used;
cleanup:
    henka_free(samples);henka_free(bytes);henka_free(entries);
    return r;
}
#endif
