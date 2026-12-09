#ifndef HENKA_CELESTIAL_ASSET_H
#define HENKA_CELESTIAL_ASSET_H

#include <henka/celestial_clock.h>

#define HENKA_CELESTIAL_ASSET_VERSION 1U
#define HENKA_CELESTIAL_ASSET_BYTES 52U

/* HCLK v1: little-endian IEEE binary64/binary32, signed two's-complement
 * offset seconds and CRC32. The entire clock, including its current cursor,
 * must be valid. Failed encode/decode leaves the destination unchanged.
 * CRC detects accidental corruption; it is not authentication. */
henka_result henka_celestial_asset_encode(const henka_celestial_clock* clock,
    void* bytes, size_t capacity);
henka_result henka_celestial_asset_decode(const void* bytes, size_t size,
    henka_celestial_clock* clock);

/* Explicit file operations confined lexically to a trusted root. Save uses
 * exclusive sibling temporary creation and atomic replacement. Load never
 * applies a scene change; the caller may seek the decoded clock explicitly. */
henka_result henka_celestial_asset_save(const henka_celestial_clock* clock,
    const char* root, const char* relative);
henka_result henka_celestial_asset_load(const char* root, const char* relative,
    henka_celestial_clock* clock);

#endif
