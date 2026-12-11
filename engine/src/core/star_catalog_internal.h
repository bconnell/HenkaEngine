#ifndef HENKA_STAR_CATALOG_INTERNAL_H
#define HENKA_STAR_CATALOG_INTERNAL_H
#include <henka/star_catalog.h>
#include <math.h>
#include <stdbool.h>
static inline bool catalog_range(double x, double lo, double hi)
{
    return isfinite(x) && x >= lo && x <= hi;
}
static inline bool catalog_overlap(const void* a, size_t n, const void* b, size_t m)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n && m && (x<=y ? y-x<n : x-y<m);
}
static inline bool catalog_entry_valid(const henka_star_catalog_entry* e, uint64_t previous)
{
    return e->id>previous && catalog_range(e->right_ascension_degrees,0,360) &&
        catalog_range(e->declination_degrees,-90,90) && catalog_range(e->magnitude,-30,30);
}
#endif
