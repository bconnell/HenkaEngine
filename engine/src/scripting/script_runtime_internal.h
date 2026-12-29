#ifndef HENKA_SCRIPT_RUNTIME_INTERNAL_H
#define HENKA_SCRIPT_RUNTIME_INTERNAL_H
#include <henka/script_runtime.h>

bool henka_script_behavior_runtime_has_started_lua(const henka_script_behavior_runtime* runtime,
    henka_script_state_identity identity);

/* Scene dialogue bridge owns the event claim and State transaction. */
henka_result henka_script_behavior_runtime_dispatch_dialogue_for_entity(
    henka_script_behavior_runtime* runtime,uint64_t target_id,uint64_t actor_id,
    const henka_dialogue_event* event,uint64_t frame_index,henka_script_behavior_batch_report* out_report);
#endif
