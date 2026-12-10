#ifndef HENKA_PREVIEW_EDIT_HISTORY_H
#define HENKA_PREVIEW_EDIT_HISTORY_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <henka/result.h>

#define PREVIEW_HISTORY_CAPACITY 32U

typedef struct preview_edit_value
{
    uint64_t id;
    float x, y;
    int32_t layer, order;
    bool visible;
} preview_edit_value;

typedef struct preview_edit_record
{
    preview_edit_value before, after;
    uint64_t before_revision, after_revision;
} preview_edit_record;

typedef struct preview_edit_history
{
    preview_edit_record records[PREVIEW_HISTORY_CAPACITY];
    size_t count, cursor;
    uint64_t revision, saved_revision, last_revision;
} preview_edit_history;

typedef henka_result (*preview_edit_apply_fn)(void*, const preview_edit_value*);

static inline bool preview_edit_valid(const preview_edit_value* v)
{
    return v && v->id != 0U && isfinite(v->x) && isfinite(v->y) &&
        fabsf(v->x) <= 1000000.0f && fabsf(v->y) <= 1000000.0f;
}

static inline bool preview_edit_equal(const preview_edit_value* a, const preview_edit_value* b)
{
    return a->id == b->id && a->x == b->x && a->y == b->y &&
        a->layer == b->layer && a->order == b->order && a->visible == b->visible;
}

static inline bool preview_history_dirty(const preview_edit_history* h)
{
    return h->revision != h->saved_revision;
}

static inline void preview_history_saved(preview_edit_history* h)
{
    h->saved_revision = h->revision;
}

/* The callback is the transaction authority: on failure it must preserve
 * the live document and projection. The history changes only after success. */
static inline henka_result preview_history_edit(preview_edit_history* h,
    const preview_edit_value* before, const preview_edit_value* after,
    preview_edit_apply_fn apply, void* context)
{
    if (!h || !apply || !preview_edit_valid(before) || !preview_edit_valid(after) || before->id != after->id)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (preview_edit_equal(before, after)) return HENKA_SUCCESS;
    if (h->last_revision == UINT64_MAX) return HENKA_ERROR_LIMIT;
    const preview_edit_record record = {*before, *after, h->revision, h->last_revision + 1U};
    const henka_result result = apply(context, &record.after);
    if (result != HENKA_SUCCESS) return result;
    h->count = h->cursor;
    if (h->count == PREVIEW_HISTORY_CAPACITY)
    {
        memmove(h->records, h->records + 1U, (PREVIEW_HISTORY_CAPACITY - 1U) * sizeof(h->records[0]));
        --h->count;
    }
    h->records[h->count++] = record;
    h->cursor = h->count;
    h->revision = h->last_revision = record.after_revision;
    return HENKA_SUCCESS;
}

static inline henka_result preview_history_step(preview_edit_history* h, bool redo,
    preview_edit_apply_fn apply, void* context)
{
    if (!h || !apply) return HENKA_ERROR_INVALID_ARGUMENT;
    if (redo ? h->cursor == h->count : h->cursor == 0U) return HENKA_ERROR_INVALID_STATE;
    const preview_edit_record record = h->records[redo ? h->cursor : h->cursor - 1U];
    const henka_result result = apply(context, redo ? &record.after : &record.before);
    if (result != HENKA_SUCCESS) return result;
    if (redo) ++h->cursor;
    else --h->cursor;
    h->revision = redo ? record.after_revision : record.before_revision;
    return HENKA_SUCCESS;
}

#endif
