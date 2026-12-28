#ifndef HENKA_DIALOGUE_H
#define HENKA_DIALOGUE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <henka/result.h>

/* Shared authored display-text UTF-8 scalar validation. Single-line
 * consumers additionally reject allowed newline/tab controls. */
bool henka_dialogue_text_is_valid(const char* text,bool allow_empty);
typedef struct henka_dialogue henka_dialogue;
typedef uint64_t henka_dialogue_id;

/* Zero is reserved for absent identity / an explicit terminal choice. */
typedef struct henka_dialogue_choice
{
    henka_dialogue_id id;
    const char* label;
    henka_dialogue_id target_node;
} henka_dialogue_choice;

typedef struct henka_dialogue_node
{
    henka_dialogue_id id;
    const char* speaker;
    const char* text;
    const henka_dialogue_choice* choices;
    size_t choice_count;
} henka_dialogue_node;

typedef struct henka_dialogue_graph
{
    henka_dialogue_id id;
    henka_dialogue_id entry_node;
    const henka_dialogue_node* nodes;
    size_t node_count;
} henka_dialogue_graph;

typedef enum henka_dialogue_state
{
    HENKA_DIALOGUE_IDLE = 0,
    HENKA_DIALOGUE_ACTIVE,
    HENKA_DIALOGUE_ENDED,
    HENKA_DIALOGUE_CANCELLED
} henka_dialogue_state;

typedef enum henka_dialogue_event_kind
{
    HENKA_DIALOGUE_EVENT_NONE = 0,
    HENKA_DIALOGUE_EVENT_STARTED,
    HENKA_DIALOGUE_EVENT_CHOICE,
    HENKA_DIALOGUE_EVENT_ENDED,
    HENKA_DIALOGUE_EVENT_CANCELLED
} henka_dialogue_event_kind;

typedef struct henka_dialogue_event
{
    henka_dialogue_event_kind kind;
    henka_dialogue_id graph_id;
    uint64_t revision;
    henka_dialogue_id from_node;
    henka_dialogue_id choice_id;
    henka_dialogue_id to_node;
} henka_dialogue_event;

typedef struct henka_dialogue_view
{
    henka_dialogue_state state;
    henka_dialogue_id graph_id;
    uint64_t revision;
    const henka_dialogue_node* node; /* borrowed; NULL outside ACTIVE */
} henka_dialogue_view;

/* Captures an immutable, independent snapshot of the game-authored graph.
 * NUL-terminated UTF-8 input is copied. Empty speaker is allowed (narration);
 * text and labels must be nonempty. IDs must be nonzero and unique within
 * their respective graph namespaces. Every node must be reached from entry
 * and have a possible explicit terminal choice (cycles with exits allowed).
 * Choices preserve authored order. No file or persistent state is modified.
 * Output must be initialized to NULL; rejected creation preserves an
 * existing live output. An ended/cancelled instance can be reused. */
henka_result henka_dialogue_create(const henka_dialogue_graph* graph, henka_dialogue** out_dialogue);
void henka_dialogue_destroy(henka_dialogue* dialogue);
/* A caller-owned consumer receipt starts at zero for this instance.
 * Claim only the exact latest unmodified event, in adjacent revision order.
 * A successful claim advances the receipt once, even if a downstream
 * consequence fails; rejected claims leave it unchanged. */
henka_result henka_dialogue_claim_event(const henka_dialogue* dialogue,
    const henka_dialogue_event* event,uint64_t* delivered_revision);

/* Optional immutable native choice authority installed before the first
 * Start. The trusted host callback is a read-only predicate borrowing its
 * context; it must neither mutate nor destroy the dialogue. The caller owns
 * that context until dialogue destruction. Unbound graphs retain legacy
 * availability. Core Choose always rechecks the predicate at the exact
 * active revision, including selections not originating from the UI. */
typedef henka_result (*henka_dialogue_choice_gate)(void* context,henka_dialogue_id graph,
    henka_dialogue_id node,henka_dialogue_id choice,bool* available);
henka_result henka_dialogue_set_choice_gate(henka_dialogue* dialogue,
    henka_dialogue_choice_gate gate,void* context);
bool henka_dialogue_has_choice_gate(const henka_dialogue* dialogue);
henka_result henka_dialogue_choice_available_at(henka_dialogue* dialogue,
    uint64_t expected_revision,size_t choice_index,bool* available);

/* All transitions are allocation-free and produce one value event only on
 * success. An inactive view has no node, but retains state and revision.
 * Borrowed graph data remains valid until the instance is destroyed.
 * The revision belongs to this instance (not a persisted identity). */
henka_result henka_dialogue_get_view(const henka_dialogue* dialogue, henka_dialogue_view* out_view);
henka_result henka_dialogue_start(henka_dialogue* dialogue, henka_dialogue_event* out_event);
/* Caller supplies the current view revision: stale selections, even the
 * same choice after reentry, are rejected without mutating the instance.
 * Game code may consume the event to update its existing authoritative
 * script/campaign state; the dialogue runtime never performs those effects. */
henka_result henka_dialogue_choose(henka_dialogue* dialogue, uint64_t expected_revision,
    henka_dialogue_id choice_id, henka_dialogue_event* out_event);
henka_result henka_dialogue_cancel(henka_dialogue* dialogue, uint64_t expected_revision,
    henka_dialogue_event* out_event);

#endif
