#ifndef HENKA_SCENE_BEHAVIOR_RUNTIME_H
#define HENKA_SCENE_BEHAVIOR_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#include <henka/result.h>
#include <henka/dialogue.h>
#include <henka/scene_document.h>
#include <henka/script_runtime.h>
#include <henka/script_source.h>

typedef struct henka_scene_behavior_runtime henka_scene_behavior_runtime;

/* Builds an owned, bounded behavior runtime from persisted Scene Document
 * attachments. The document and project root are borrowed only during
 * creation; no renderer or authoring-state pointer is retained. The optional
 * host is borrowed until the returned runtime is destroyed. */
henka_result henka_scene_behavior_runtime_create(
    const henka_scene_document* document,
    const char* project_root,
    uint32_t instruction_budget,
    henka_scene_behavior_runtime** out_runtime);
henka_result henka_scene_behavior_runtime_create_with_host(
    const henka_scene_document* document,
    const char* project_root,
    uint32_t instruction_budget,
    henka_script_host* host,
    henka_scene_behavior_runtime** out_runtime);
void henka_scene_behavior_runtime_destroy(
    henka_scene_behavior_runtime* runtime);

henka_result henka_scene_behavior_runtime_dispatch(
    henka_scene_behavior_runtime* runtime,
    henka_script_lifecycle_event event,
    float delta_seconds,
    uint64_t frame_index,
    henka_script_behavior_batch_report* out_report);
/* Dispatches the bounded event queue entries that existed when this call
 * began. Events emitted by handlers remain queued for the next drain, which
 * prevents same-batch event recursion from becoming unbounded. */
henka_result henka_scene_behavior_runtime_dispatch_events(
    henka_scene_behavior_runtime* runtime,
    henka_script_behavior_batch_report* out_report);
henka_result henka_scene_behavior_runtime_dispatch_signal_for_entity(
    henka_scene_behavior_runtime* runtime,
    uint64_t entity_id,
    henka_script_lifecycle_event event,
    float delta_seconds,
    uint64_t frame_index,
    uint32_t event_id,
    uint64_t source_entity,
    uint64_t other_entity,
    uint32_t event_type,
    henka_script_behavior_batch_report* out_report);

/* Claims the exact native dialogue event once via its caller-owned receipt.
 * START claims without script execution; CHOICE/ENDED/CANCELLED dispatch
 * OnDialogue only to the target's attached behaviors. The existing typed
 * State store commits transactionally across the whole callback batch.
 * Other host APIs/event emission are prohibited in this lifecycle. */
henka_result henka_scene_behavior_runtime_dispatch_dialogue(
    henka_scene_behavior_runtime* runtime,uint64_t target_id,uint64_t actor_id,
    const henka_dialogue* dialogue,const henka_dialogue_event* event,
    uint64_t* delivered_revision,uint64_t frame_index,
    henka_script_behavior_batch_report* out_report);

/* Explicit host-owned, once-only automatic START. Keys are requester-local
 * bool grant keys of the exact authored owner. The claim key must be a
 * read-only grant and must not alias any condition. No modal is opened when
 * the threshold is unmet; an eligible start and dual-store commit are one
 * transaction. A failed claimed callback faults the owning Play session. */
typedef struct henka_automatic_dialogue_trigger
{
    henka_script_state_identity requester;
    const uint32_t* condition_keys;
    size_t condition_count,threshold;
    uint32_t once_key;
    bool dispatch_started;
    /* Optional exact native host residence threshold. Zero disables time;
     * timer-only triggers then require a nonzero clock threshold. */
    henka_script_state_identity clock_identity;
    uint32_t clock_key;
    uint64_t after_nanoseconds;
} henka_automatic_dialogue_trigger;

henka_result henka_scene_behavior_runtime_try_automatic_dialogue(
    henka_scene_behavior_runtime* runtime,uint64_t target_id,uint64_t actor_id,
    henka_dialogue* dialogue,uint64_t* delivered_revision,uint64_t frame_index,
    const henka_automatic_dialogue_trigger* trigger,henka_dialogue_event* out_event);

/* Builds a replacement backend from the persisted behavior source and
 * rebinds the matching generation-checked slot only after the candidate is
 * valid. The current callback and asset remain active on every failure path. */
henka_result henka_scene_behavior_runtime_reload_behavior(
    henka_scene_behavior_runtime* runtime,
    const char* project_root,
    const henka_scene_document_behavior* behavior,
    uint64_t entity_id);
henka_result henka_scene_behavior_runtime_reload_behavior_with_diagnostic(
    henka_scene_behavior_runtime* runtime,
    const char* project_root,
    const henka_scene_document_behavior* behavior,
    uint64_t entity_id,
    henka_script_source_diagnostic* out_diagnostic);

size_t henka_scene_behavior_runtime_get_behavior_count(
    const henka_scene_behavior_runtime* runtime);

#endif
