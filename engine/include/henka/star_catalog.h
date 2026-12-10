#ifndef HENKA_STAR_CATALOG_H
#define HENKA_STAR_CATALOG_H
#include <henka/star_precession.h>
#include <stdint.h>
#include <stddef.h>
#define HENKA_STAR_CATALOG_MAX_ENTRIES 65536U

typedef struct henka_star_catalog_entry {
    uint64_t id;
    double right_ascension_degrees, declination_degrees;
    float magnitude;
} henka_star_catalog_entry;
typedef struct henka_star_catalog_sample {
    uint64_t id;
    henka_vec3 direction;
    float relative_flux;
} henka_star_catalog_sample;

/* Fixed J2000 mean-equator/equinox catalog, ascending unique nonzero IDs.
 * Magnitudes [-30,30]; flux relative to a magnitude-zero star. Filter by
 * minimum geometric elevation sine [-1,1] and maximum magnitude [-30,30].
 * All entries are checked, even filtered ones. NULL/0 measures. On LIMIT
 * only the required count is written. Other failures preserve outputs.
 * Arrays and count must be disjoint. No allocation, proper motion,
 * atmospheric extinction, spectral color or renderer ownership. */
henka_result henka_star_catalog_project(double tt_julian_date, double ut1_julian_date,
    double latitude_degrees, double longitude_degrees,
    const henka_star_catalog_entry* entries, size_t count,
    float minimum_elevation_sine, float maximum_magnitude,
    henka_star_catalog_sample* samples, size_t capacity, size_t* out_count);
#endif
