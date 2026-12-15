#ifndef HENKA_PREVIEW_EDIT_HISTORY_H
#define HENKA_PREVIEW_EDIT_HISTORY_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>
#include <henka/scene2d.h>

#define PREVIEW_HISTORY_CAPACITY 32U
#define PREVIEW_EDIT_PI 3.14159265358979323846

typedef struct preview_edit_value
{
    uint64_t id;
    henka_transform transform;
    henka_vec2 pivot;
    float opacity;
    int32_t layer, order;
    bool visible, flip_x, flip_y;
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

static inline bool preview_edit_unit(float v)
{
    return isfinite(v) && v>=0.0f && v<=1.0f;
}

static inline bool preview_edit_valid(const preview_edit_value* v)
{
    henka_scene2d_transform planar;
    return v && v->id != 0U &&
        henka_scene2d_transform_decode(&v->transform,&planar)==HENKA_SUCCESS &&
        preview_edit_unit(v->pivot.x) && preview_edit_unit(v->pivot.y) && preview_edit_unit(v->opacity);
}

/* Preserve exact canonical quaternion representation on nonrotation edits.
 * Rotation wraps; scale saturates at the existing planar transform bounds. */
static inline henka_result preview_edit_adjust_pose(preview_edit_value* v,
    float angle_delta,float factor_x,float factor_y)
{
    if (!preview_edit_valid(v) || !isfinite(angle_delta) ||
        !isfinite(factor_x) || factor_x<=0.0f || !isfinite(factor_y) || factor_y<=0.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (angle_delta==0.0f && factor_x==1.0f && factor_y==1.0f) return HENKA_SUCCESS;
    henka_scene2d_transform planar;
    henka_result r=henka_scene2d_transform_decode(&v->transform,&planar);
    if (r!=HENKA_SUCCESS) return r;
    planar.rotation_radians=(float)remainder((double)planar.rotation_radians+angle_delta,2.0*PREVIEW_EDIT_PI);
    planar.scale.x=(float)fmax(0.0001,fmin(10000.0,(double)planar.scale.x*factor_x));
    planar.scale.y=(float)fmax(0.0001,fmin(10000.0,(double)planar.scale.y*factor_y));
    henka_transform next;
    r=henka_scene2d_transform_encode(&planar,&next);
    if (r!=HENKA_SUCCESS) return r;
    if (angle_delta==0.0f) next.rotation=v->transform.rotation;
    v->transform=next;
    return HENKA_SUCCESS;
}

static inline bool preview_edit_equal(const preview_edit_value* a, const preview_edit_value* b)
{
    const henka_transform* x=&a->transform;
    const henka_transform* y=&b->transform;
    return a->id == b->id && x->position.x==y->position.x && x->position.y==y->position.y &&
        x->position.z==y->position.z && x->rotation.x==y->rotation.x && x->rotation.y==y->rotation.y &&
        x->rotation.z==y->rotation.z && x->rotation.w==y->rotation.w && x->scale.x==y->scale.x &&
        x->scale.y==y->scale.y && x->scale.z==y->scale.z &&
        a->pivot.x==b->pivot.x && a->pivot.y==b->pivot.y && a->opacity==b->opacity &&
        a->layer == b->layer && a->order == b->order && a->visible == b->visible &&
        a->flip_x==b->flip_x && a->flip_y==b->flip_y;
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
