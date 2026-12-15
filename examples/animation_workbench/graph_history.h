#ifndef HENKA_ANIMATION_WORKBENCH_GRAPH_HISTORY_H
#define HENKA_ANIMATION_WORKBENCH_GRAPH_HISTORY_H
#include "graph_draft.h"

#define GRAPH_HISTORY_DEPTH 8U

typedef struct graph_history_entry {
    graph_draft draft;
    size_t active, selected, rule_index;
    uint64_t tick;
} graph_history_entry;

typedef struct graph_history_stack {
    graph_history_entry entries[GRAPH_HISTORY_DEPTH];
    size_t start, count;
} graph_history_stack;

typedef struct graph_history {
    graph_history_stack undo, redo;
} graph_history;

/* Fixed capacity; overwrite the oldest entry only when full. */
static inline void graph_history_push(graph_history_stack* stack, const graph_history_entry* entry)
{
    const size_t index=(stack->start+stack->count)%GRAPH_HISTORY_DEPTH;
    stack->entries[index]=*entry;
    if (stack->count==GRAPH_HISTORY_DEPTH) stack->start=(stack->start+1U)%GRAPH_HISTORY_DEPTH;
    else ++stack->count;
}

static inline const graph_history_entry* graph_history_peek(const graph_history_stack* stack)
{
    return stack->count ? &stack->entries[(stack->start+stack->count-1U)%GRAPH_HISTORY_DEPTH] : NULL;
}

static inline void graph_history_pop(graph_history_stack* stack)
{
    if (stack->count) --stack->count;
}

/* Record only after candidate preview succeeds. A new edit invalidates redo. */
static inline void graph_history_record(graph_history* history, const graph_history_entry* entry)
{
    graph_history_push(&history->undo,entry);
    history->redo.start=0U;
    history->redo.count=0U;
}

/* Caller previews the peeked entry before moving history. */
static inline bool graph_history_move(graph_history* history, bool redo, const graph_history_entry* current)
{
    graph_history_stack* source=redo ? &history->redo : &history->undo;
    graph_history_stack* destination=redo ? &history->undo : &history->redo;
    if (!graph_history_peek(source)) return false;
    graph_history_push(destination,current);
    graph_history_pop(source);
    return true;
}
#endif
