#ifndef HENKA_SKELETON_ASSET_H
#define HENKA_SKELETON_ASSET_H

#include <henka/skeleton.h>
#include <henka/persistence.h>

#define HENKA_SKELETON_ASSET_VERSION 1U

/* Versioned native skeleton settings. Writes target caller-owned candidate
 * settings; reads publish only a complete validated, evaluable hierarchy.
 * Read/load destinations must be initialized owning skeletons; failure preserves
 * the destination. Binary32 fields use locale-independent fixed-width hexadecimal encoding.
 * File paths are trusted caller-selected asset paths, not sandboxed input. */
henka_result henka_skeleton_write_settings(const henka_skeleton* skeleton,
    henka_settings* settings);
henka_result henka_skeleton_read_settings(const henka_settings* settings,
    henka_skeleton* out);
henka_result henka_skeleton_save_file(const henka_skeleton* skeleton,const char* path);
henka_result henka_skeleton_load_file(const char* path,henka_skeleton* out);

#endif
