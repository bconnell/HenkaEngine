#include <henka/star_catalog.h>
#include <math.h>
#include <stdbool.h>

#include "star_catalog_internal.h"

static henka_vec3 direction(const henka_star_frame* frame, const henka_star_catalog_entry* e)
{
    const double rad = 0.017453292519943295769;
    const double ra = e->right_ascension_degrees * rad, dec = e->declination_degrees * rad;
    const double x = cos(dec)*cos(ra), y = cos(dec)*sin(ra), z = sin(dec);
    const double wx = x*frame->equatorial_x.x + y*frame->equatorial_y.x + z*frame->equatorial_z.x;
    const double wy = x*frame->equatorial_x.y + y*frame->equatorial_y.y + z*frame->equatorial_z.y;
    const double wz = x*frame->equatorial_x.z + y*frame->equatorial_y.z + z*frame->equatorial_z.z;
    const double norm = sqrt(wx*wx + wy*wy + wz*wz);
    return (henka_vec3){(float)(wx/norm), (float)(wy/norm), (float)(wz/norm)};
}
henka_result henka_star_catalog_project(double tt, double ut1, double latitude, double longitude,
    const henka_star_catalog_entry* entries, size_t count, float minimum, float magnitude,
    henka_star_catalog_sample* samples, size_t capacity, size_t* out_count)
{
    if (count > HENKA_STAR_CATALOG_MAX_ENTRIES || capacity > HENKA_STAR_CATALOG_MAX_ENTRIES ||
        (!entries && count) || (!samples && capacity) || !out_count ||
        !catalog_range(minimum,-1,1) || !catalog_range(magnitude,-30,30) ||
        catalog_overlap(entries,count*sizeof(*entries),samples,capacity*sizeof(*samples)) ||
        catalog_overlap(entries,count*sizeof(*entries),out_count,sizeof(*out_count)) ||
        catalog_overlap(samples,capacity*sizeof(*samples),out_count,sizeof(*out_count)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_star_frame frame;
    const henka_result result = henka_star_j2000_frame_evaluate(tt,ut1,latitude,longitude,&frame);
    if (result != HENKA_SUCCESS) return result;
    for (size_t i=0U; i<count; ++i)
    {
        const henka_star_catalog_entry* e = &entries[i];
        if (!catalog_entry_valid(e,i ? entries[i-1U].id : 0U)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    size_t needed = 0U;
    for (size_t i=0U; i<count; ++i)
        if (entries[i].magnitude <= magnitude && direction(&frame,&entries[i]).y >= minimum) ++needed;
    *out_count = needed;
    if (!samples) return HENKA_SUCCESS;
    if (capacity < needed) return HENKA_ERROR_LIMIT;
    size_t used = 0U;
    for (size_t i=0U; i<count; ++i)
    {
        const henka_star_catalog_entry* e = &entries[i];
        if (e->magnitude > magnitude) continue;
        const henka_vec3 ray = direction(&frame,e);
        if (ray.y < minimum) continue;
        samples[used++] = (henka_star_catalog_sample){e->id,ray,(float)pow(10.0,-0.4*(double)e->magnitude)};
    }
    return HENKA_SUCCESS;
}
