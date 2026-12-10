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
#endif
