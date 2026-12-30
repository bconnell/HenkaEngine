#ifndef HENKA_PERSISTENCE_H
#define HENKA_PERSISTENCE_H

#include <stdbool.h>
#include <stddef.h>

#include <henka/math.h>
#include <henka/result.h>

typedef struct henka_settings henka_settings;
typedef struct henka_save_data henka_save_data;

typedef struct henka_settings_int_update
{
    const char* key;
    int value;
} henka_settings_int_update;

/* Generic joining preserves absolute inputs and absolute base roots.
 * Success returns a caller-owned path; allocation failure returns NULL. */
henka_result henka_path_resolve(const char* base_path, const char* relative_path, char** out_path);

/*
 * Confined resolution accepts only safe relative segments and normalizes
 * separators to '/'. It rejects absolute paths, traversal, reserved device
 * names, control characters, and invalid Windows path characters.
 * This is lexical confinement, not a filesystem sandbox: callers must trust
 * the root and enforce any required symlink/reparse-point policy separately.
 */
henka_result henka_path_resolve_confined(const char* base_path, const char* relative_path, char** out_path);
/* Confined regular-file path for runtime asset I/O. Existing descendants of
 * the caller-trusted root must be real directories, and the final file must
 * be regular, not a symlink/reparse point. allow_missing supports new files
 * and directories. This is a preflight on the current filesystem, not a
 * sandbox against concurrent path replacement; the caller must own the root.
 * On success returns a caller-owned normalized path, otherwise NULL. */
henka_result henka_path_resolve_confined_file(const char* root, const char* relative,
    bool allow_missing, char** out_path);

/* The same regular-file preflight distinguishes an absent file from a
 * present file that is unreadable or otherwise invalid. */
henka_result henka_path_probe_confined_file(const char* root, const char* relative,
    char** out_path, bool* exists);

/* Preserves a filesystem root as the parent of its direct children. */
henka_result henka_path_parent_directory(const char* path, char** out_parent_directory);
/* Creates the parent directory tree when a path has one. */
henka_result henka_path_ensure_parent_directory(const char* path);

henka_result henka_settings_create(henka_settings** out_settings);
void henka_settings_destroy(henka_settings* settings);

/* Loads are transactional. Saves replace the destination only after success. */
henka_result henka_settings_load_file(henka_settings* settings, const char* path);
/* Same syntax and transactional parser, but duplicate keys (including
 * whitespace-normalized aliases) are rejected rather than overwritten. */
henka_result henka_settings_load_file_unique(henka_settings* settings,const char* path);
henka_result henka_settings_save_file(const henka_settings* settings, const char* path);
/* Immutable settings generation; never replace an existing destination. */
henka_result henka_settings_save_file_new(const henka_settings* settings,const char* path);
/*
 * Atomically moves a prepared file over its destination. Both paths must be
 * on the same filesystem; the source path is consumed only on success.
 */
henka_result henka_file_atomic_replace(
    const char* prepared_path,
    const char* destination_path);
/* Publish a complete, closed, caller-owned regular file at a new path
 * without replacing an existing destination. Uses same-filesystem hard
 * link creation; unsupported filesystems fail closed. The prepared name
 * remains caller-owned on both success and failure; remove it after use,
 * never modify its contents after publication. Not a durability guarantee. */
henka_result henka_file_publish_new(const char* prepared_path,const char* destination_path);
/*
 * Applies a caller-sized batch of distinct integer keys to a candidate settings map, saves
 * it atomically, then publishes the in-memory map only after the file commit.
 * Entry and batch counts grow with available resources; individual key and
 * value validation remains unchanged.
 */
henka_result henka_settings_update_ints_and_save_file(
    henka_settings* settings,
    const char* path,
    const henka_settings_int_update* updates,
    size_t update_count);

/* Number of distinct stored keys, not the number of source file lines. */
size_t henka_settings_get_entry_count(const henka_settings* settings);
/* Borrowed entries in insertion order, valid until settings mutation. */
henka_result henka_settings_get_entry_at(const henka_settings* settings,size_t index,
    const char** out_key,const char** out_value);
/* Compare exact key/value content, independent of insertion order. */
bool henka_settings_equal(const henka_settings* left, const henka_settings* right);
bool henka_settings_has_key(const henka_settings* settings, const char* key);
const char* henka_settings_get_string(const henka_settings* settings, const char* key, const char* default_value);
int henka_settings_get_int(const henka_settings* settings, const char* key, int default_value);
float henka_settings_get_float(const henka_settings* settings, const char* key, float default_value);
bool henka_settings_try_get_bool(const henka_settings* settings, const char* key, bool* out_value);
bool henka_settings_get_bool(const henka_settings* settings, const char* key, bool default_value);

henka_result henka_settings_set_string(henka_settings* settings, const char* key, const char* value);
henka_result henka_settings_set_int(henka_settings* settings, const char* key, int value);
henka_result henka_settings_set_float(henka_settings* settings, const char* key, float value);
henka_result henka_settings_set_bool(henka_settings* settings, const char* key, bool value);
henka_result henka_settings_remove(henka_settings* settings, const char* key);

/* Slot names use 1-64 ASCII letters, digits, '_' or '-'. */
henka_result henka_save_data_build_slot_path(const char* user_data_base_path, const char* slot_name, char** out_path);
henka_result henka_save_data_create(henka_save_data** out_save_data);
void henka_save_data_destroy(henka_save_data* save_data);
int henka_save_data_get_version(const henka_save_data* save_data);
const char* henka_save_data_get_scene_id(const henka_save_data* save_data);
henka_result henka_save_data_set_scene_id(henka_save_data* save_data, const char* scene_id);
henka_result henka_save_data_set_camera_pose(henka_save_data* save_data, henka_vec3 position, float yaw_radians, float pitch_radians);
henka_result henka_save_data_get_camera_pose(
    const henka_save_data* save_data,
    henka_vec3* out_position,
    float* out_yaw_radians,
    float* out_pitch_radians);
henka_result henka_save_data_set_flag_bool(henka_save_data* save_data, const char* key, bool value);
bool henka_save_data_get_flag_bool(const henka_save_data* save_data, const char* key, bool default_value);
henka_result henka_save_data_load_file(henka_save_data* save_data, const char* path);
henka_result henka_save_data_save_file(const henka_save_data* save_data, const char* path);

#endif
