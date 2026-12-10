#ifndef HENKA_STAR_CATALOG_RASTER_H
#define HENKA_STAR_CATALOG_RASTER_H
#include <henka/star_catalog.h>
#define HENKA_STAR_RASTER_MAX_WIDTH 2048U
/* Linear RGBA32F, 2:1 equirectangular dimensions, rows from the north pole.
 * Matches Henka HDRI sampling: u=atan2(z,x)/(2*pi)+0.5, v=acos(y)/pi.
 * Bilinear flux deposits wrap longitude and clamp latitude. This is an
 * artistic star preview, not solid-angle-calibrated radiometry. Accumulated
 * RGB is saturated to the finite binary16 maximum; alpha is one.
 * Caller owns disjoint samples and pixel storage, capacity in floats.
 * All input is validated before writes; failures preserve pixels. */
henka_result henka_star_catalog_rasterize(const henka_star_catalog_sample* samples,
    size_t count,uint32_t width,uint32_t height,float background,float flux_scale,
    float* pixels,size_t capacity);

/* Explicit artistic visibility controls, not a physical atmosphere solver.
 * Above-horizon transmission uses exp(-depth/max(sin(elevation),0.05)).
 * Horizon fade is smoothstep from zero to the specified elevation sine.
 * A zero fade width disables the smoothstep, not below-horizon rejection.
 * Visibility scales star flux only; the HDR background is unchanged. */
typedef struct henka_star_raster_atmosphere {
    float zenith_optical_depth; /* [0,8] */
    float horizon_fade_sine;    /* [0,1] */
    float visibility;           /* [0,1] */
} henka_star_raster_atmosphere;

/* Same storage, validation and output contract as the unfiltered raster.
 * The atmosphere is passed by value; all settings are checked even for
 * an empty catalog. No hidden time, renderer state or allocation. */
henka_result henka_star_catalog_rasterize_atmospheric(const henka_star_catalog_sample* samples,
    size_t count,uint32_t width,uint32_t height,float background,float flux_scale,
    henka_star_raster_atmosphere atmosphere,float* pixels,size_t capacity);
#endif
