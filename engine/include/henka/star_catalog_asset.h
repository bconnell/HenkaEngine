#ifndef HENKA_STAR_CATALOG_ASSET_H
#define HENKA_STAR_CATALOG_ASSET_H
#include <henka/star_catalog.h>
#define HENKA_STAR_CATALOG_ASSET_VERSION 1U
#define HENKA_STAR_CATALOG_ASSET_MAX_BYTES (16U + 28U * HENKA_STAR_CATALOG_MAX_ENTRIES)
/* HSTR v1: magic, LE u32 version/count, sorted 28-byte records (u64 ID,
 * binary64 RA/declination, binary32 magnitude), CRC32 of all preceding bytes.
 * No native padding. Count-only uses NULL/0. LIMIT reports required size
 * or count; other failures preserve outputs. All storage must be disjoint.
 * CRC detects accidental corruption, not authenticity. */
henka_result henka_star_catalog_asset_encode(const henka_star_catalog_entry* entries,
    size_t count, void* bytes, size_t capacity, size_t* out_size);
henka_result henka_star_catalog_asset_decode(const void* bytes, size_t size,
    henka_star_catalog_entry* entries, size_t capacity, size_t* out_count);
/* Caller-owned disjoint scratch; trusted root with confined relative path.
 * Save uses exclusive temporary creation and atomic replacement. Load only
 * publishes decoded entries on success, and may change scratch on failure. */
henka_result henka_star_catalog_asset_save(const henka_star_catalog_entry* entries,
    size_t count, const char* root, const char* relative, void* scratch, size_t capacity);
/* Create-only publication; fails if the destination exists or the filesystem
 * cannot atomically publish a new link. No partially written destination. */
henka_result henka_star_catalog_asset_create(const henka_star_catalog_entry* entries,
    size_t count, const char* root, const char* relative, void* scratch, size_t capacity);
henka_result henka_star_catalog_asset_load(const char* root, const char* relative,
    void* scratch, size_t scratch_capacity, henka_star_catalog_entry* entries,
    size_t capacity, size_t* out_count);
#endif
