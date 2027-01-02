#ifndef HENKA_SCRIPT_STATE_H
#define HENKA_SCRIPT_STATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/math.h>
#include <henka/result.h>

#define HENKA_SCRIPT_STATE_FORMAT_VERSION UINT32_C(1)
#define HENKA_SCRIPT_STATE_HOST_TIME_FORMAT_VERSION UINT32_C(2)
#define HENKA_SCRIPT_STATE_HOST_FLOAT64_FORMAT_VERSION UINT32_C(3)
#define HENKA_SCRIPT_STATE_WEATHER_FORMAT_VERSION UINT32_C(4)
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
    HENKA_SCRIPT_STATE_VALUE_VEC3,
    HENKA_SCRIPT_STATE_VALUE_HOST_TIME_NS, /* native reserved project scope only */
    HENKA_SCRIPT_STATE_VALUE_HOST_FLOAT64 /* finite exact native physical state */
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
        uint32_t time_ns_words[2]; /* low/high: preserves legacy union alignment */
        uint32_t float64_words[2]; /* low/high binary64 bits, same alignment */
    } as;
} henka_script_state_value;

henka_result henka_script_state_store_create(
    henka_script_state_store** out_store);
/* Creates an independent bounded copy. The source remains unchanged and the
 * returned store has no shared ownership with it. */
henka_result henka_script_state_store_clone(
    const henka_script_state_store* source,
    henka_script_state_store** out_store);
/* Publish an independently cloned and validated candidate into the
 * existing native host-owned State identity; no additional allocation.
 * This operation does not grant script-level access to another identity. */
henka_result henka_script_state_store_commit_candidate(
    henka_script_state_store* destination,const henka_script_state_store* candidate);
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

/* Native host-only exact project residence time. No script grant exposes
 * this type, and only an opted-in HCP3 project payload may serialize it.
 * Ordinary local State and HCP1/HCP2 scene payloads reject the type. */
henka_result henka_script_state_store_set_host_time_ns(henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,uint64_t nanoseconds);
henka_result henka_script_state_store_get_host_time_ns(const henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,uint64_t* nanoseconds,bool* present);
size_t henka_script_state_store_get_host_time_count(const henka_script_state_store* store);
/* Native host-only exact finite binary64 state (e.g. physical energy or
 * temperature). HKS1 v3 is admitted only within opted-in HCP3 project
 * payloads; no ordinary State or script grants expose this type. Unlike
 * monotonic residence time, physical quantities may increase or decrease. */
henka_result henka_script_state_store_set_host_float64(henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,double value);
henka_result henka_script_state_store_get_host_float64(const henka_script_state_store* store,
    henka_script_state_identity identity,uint32_t key,double* value,bool* present);
size_t henka_script_state_store_get_host_float64_count(const henka_script_state_store* store);


/* Host-only scene checkpoint metadata, not a script key, not a project-global
 * value, and never serialized by editor HKS1 sidecar APIs. Empty path means
 * absent. The digest is uppercase SHA256 of canonical native HWTK bytes. */
typedef struct henka_script_weather_checkpoint {
    char relative_path[512U];
    char sha256[65U];
    uint64_t initial_tick,tick;
    uint32_t ticks_per_second,sub_tick_numerator,sub_tick_denominator;
} henka_script_weather_checkpoint;
henka_result henka_script_state_store_get_weather_checkpoint(
    const henka_script_state_store* store,henka_script_weather_checkpoint* out);
henka_result henka_script_state_store_set_weather_checkpoint(
    henka_script_state_store* store,const henka_script_weather_checkpoint* value);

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

/* Multi-scene progress is a collection of owned scene-local HKS1 snapshots,
 * not a new script State domain. The caller admits scene_limit from its
 * validated project/runtime resource policy; no allocation is made for
 * unseen entries. Paths must be canonical project-relative scene paths.
 * A live scene host remains the authority until it supplies a snapshot. */
typedef struct henka_script_progress henka_script_progress;
henka_result henka_script_progress_create(size_t scene_limit,henka_script_progress** out_progress);
void henka_script_progress_destroy(henka_script_progress* progress);
size_t henka_script_progress_get_scene_count(const henka_script_progress* progress);
/* Borrowed canonical paths, invalidated by collection mutation. Ordered by
 * exact path bytes; callers can validate all keys against the project catalog. */
const char* henka_script_progress_get_scene_at(const henka_script_progress* progress,size_t index);
const char* henka_script_progress_get_active_scene(const henka_script_progress* progress);
henka_result henka_script_progress_set_active_scene(henka_script_progress* progress,const char* scene);
henka_result henka_script_progress_put_scene(henka_script_progress* progress,const char* scene,
    const henka_script_state_store* store);
/* Replace a previously staged exact scene snapshot without allocating.
 * Intended for final State capture after successful source Stop; no scene
 * may be created or reinterpreted by this operation. */
henka_result henka_script_progress_replace_existing_scene(henka_script_progress* progress,
    const char* scene,const henka_script_state_store* store);
/* Missing scene succeeds with no clone, present=false. Neither store shares
 * mutable ownership with the caller. */
henka_result henka_script_progress_clone_scene(const henka_script_progress* progress,const char* scene,
    henka_script_state_store** out_store,bool* present);
/* Opt-in project-scoped typed State is an independent authority from every
 * scene snapshot. Its identities are assigned by the authenticated project
 * host; opting in grants no access to scene scripts. An absent scope remains
 * absent and serializes exact HCP2 bytes. A present scope (even when empty)
 * serializes HCP3 in the same atomic slot, using the existing HKS1 codec.
 * Ordinary callers without this explicit opt-in refuse HCP3. */
henka_result henka_script_progress_enable_project_state(henka_script_progress* progress);
henka_result henka_script_progress_put_project_state(henka_script_progress* progress,
    const henka_script_state_store* store);
henka_result henka_script_progress_replace_existing_project_state(henka_script_progress* progress,
    const henka_script_state_store* store);
henka_result henka_script_progress_clone_project_state(const henka_script_progress* progress,
    henka_script_state_store** out_store,bool* present);
/* HCP2/HCP3 slot: one atomic envelope, existing typed payloads, active scene.
 * A non-NULL legacy_scene deliberately permits HCP1 migration only from
 * the exact project and scene; NULL never interprets HCP1 as multi-scene.
 * Save refuses to silently drop any previously persisted scene or project scope. Existing
 * HCP1 APIs never interpret HCP2. Missing load leaves collection unchanged. */
henka_result henka_script_progress_load(henka_script_progress* progress,const char* user_data_root,
    const char* slot,const char* project_id,const char* legacy_scene,bool* present);
henka_result henka_script_progress_save(const henka_script_progress* progress,const char* user_data_root,
    const char* slot,const char* project_id,const char* legacy_scene);

#endif
