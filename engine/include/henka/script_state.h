#ifndef HENKA_SCRIPT_STATE_H
#define HENKA_SCRIPT_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/result.h>

#define HENKA_SCRIPT_STATE_FORMAT_VERSION UINT32_C(1)
#define HENKA_SCRIPT_STATE_MAX_VALUES 512U
#define HENKA_SCRIPT_STATE_MAX_FILE_BYTES (64U * 1024U)

typedef struct henka_script_state_store henka_script_state_store;

typedef struct henka_script_state_identity
{
    uint64_t entity_id;
    uint64_t behavior_id;
} henka_script_state_identity;

typedef enum henka_script_state_value_type
{
    HENKA_SCRIPT_STATE_VALUE_NONE = 0,
    HENKA_SCRIPT_STATE_VALUE_BOOL,
    HENKA_SCRIPT_STATE_VALUE_I32,
    HENKA_SCRIPT_STATE_VALUE_FLOAT32,
    HENKA_SCRIPT_STATE_VALUE_VEC3
} henka_script_state_value_type;

typedef struct henka_script_state_value
{
    henka_script_state_value_type type;
    union
    {
        bool boolean;
        int32_t i32;
        float f32;
        henka_vec3 vec3;
    } as;
} henka_script_state_value;

henka_result henka_script_state_store_create(
    henka_script_state_store** out_store);
/* Creates an independent bounded copy. The source remains unchanged and the
 * returned store has no shared ownership with it. */
henka_result henka_script_state_store_clone(
    const henka_script_state_store* source,
    henka_script_state_store** out_store);
void henka_script_state_store_destroy(
    henka_script_state_store* store);
void henka_script_state_store_clear(
    henka_script_state_store* store);

henka_result henka_script_state_store_set(
    henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value value);
henka_result henka_script_state_store_get(
    const henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key,
    henka_script_state_value* out_value,
    bool* out_present);
henka_result henka_script_state_store_remove(
    henka_script_state_store* store,
    henka_script_state_identity identity,
    uint32_t key);
size_t henka_script_state_store_get_count(
    const henka_script_state_store* store);

/* relative_path is confined beneath project_root. Loads are candidate-based;
 * malformed input leaves the existing store unchanged. Saves use a bounded,
 * unique sibling temporary file and atomic replacement. */
henka_result henka_script_state_store_load_file(
    henka_script_state_store* store,
    const char* project_root,
    const char* relative_path);
henka_result henka_script_state_store_save_file(
    const henka_script_state_store* store,
    const char* project_root,
    const char* relative_path);

/* Explicit restart checkpoint in a caller-owned user_data_root/saves slot.
 * project_id is a stable caller-assigned lowercase ASCII identity (1-64
 * letters, digits, '-' or '_'); scene_path is the exact confined canonical
 * project-relative path, using '/' and at most 511 bytes. Slot names follow
 * the ordinary save-data slot contract. Neither operation touches project
 * files. A missing slot succeeds with out_present=false and leaves store
 * unchanged; wrong identity/version or malformed data fails closed. Save
 * never replaces an existing malformed or differently identified slot.
 * Single owner: concurrent writers/path substitution are not supported. */
henka_result henka_script_state_checkpoint_save(
    const henka_script_state_store* store, const char* user_data_root,
    const char* slot, const char* project_id, const char* scene_path);
henka_result henka_script_state_checkpoint_load(
    henka_script_state_store* store, const char* user_data_root,
    const char* slot, const char* project_id, const char* scene_path,
    bool* out_present);

#endif
