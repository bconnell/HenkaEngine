#ifndef HENKA_SCRIPT_STATE_INTERNAL_H
#define HENKA_SCRIPT_STATE_INTERNAL_H
#include <henka/script_state.h>

/* Publish an already-owned, validated candidate into the existing State
 * store identity without further allocation. */
henka_result henka_script_state_store_commit_candidate(
    henka_script_state_store* destination,const henka_script_state_store* candidate);
#endif
