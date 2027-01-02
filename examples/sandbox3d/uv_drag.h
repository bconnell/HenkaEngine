#ifndef SANDBOX3D_UV_DRAG_H
#define SANDBOX3D_UV_DRAG_H

#include <henka/authoring_mesh.h>
#include <henka/ui.h>
#include <stdint.h>
#include <math.h>

typedef struct sandbox3d_uv_drag
{
    bool captured;
    uint64_t frame, owner, revision;
    uintptr_t paint_owner;
    uint64_t paint_revision;
    size_t paint_layer;
    unsigned int mode;
    bool split, island;
    henka_authoring_face_id selected, hit;
    size_t corner;
    henka_ui_rect rect;
    henka_vec2 start;
} sandbox3d_uv_drag;

typedef enum sandbox3d_uv_gesture
{
    SANDBOX3D_UV_IDLE,
    SANDBOX3D_UV_GUIDE,
    SANDBOX3D_UV_PICK,
    SANDBOX3D_UV_MOVE
} sandbox3d_uv_gesture;

/* UV-guide rendering may fall back to the selected face on dense meshes.
 * That display budget is independent of the editable atlas pixels. */
static inline bool sandbox3d_uv_atlas_accepts_input(bool preview, bool operator_active,
    bool partial_guides, bool painting, bool component_mode)
{
    return !preview && !operator_active && (!partial_guides || painting || component_mode);
}

/* Never recompute the target from the release point. Any gap in capture,
 * layout change or source revision change invalidates the original hit. */
static inline sandbox3d_uv_gesture sandbox3d_uv_drag_step(sandbox3d_uv_drag* drag,
    sandbox3d_uv_drag now, henka_ui_interaction_state input, bool inside, henka_vec2* delta)
{
    *delta=(henka_vec2){0,0};
    if (input.pressed)
    {
        *drag=now;
        drag->captured=inside && now.hit!=HENKA_AUTHORING_INVALID_ID;
    }
    if (!drag->captured || !input.active || !inside || !isfinite(now.start.x) ||
        !isfinite(now.start.y) || !(now.rect.width>0 && now.rect.height>0) ||
        (!input.pressed && (now.frame<=drag->frame || now.frame-drag->frame!=1U)) ||
        now.owner!=drag->owner || now.revision!=drag->revision || now.selected!=drag->selected ||
        now.paint_owner!=drag->paint_owner || now.paint_revision!=drag->paint_revision ||
        now.paint_layer!=drag->paint_layer ||
        now.mode!=drag->mode || now.split!=drag->split || now.island!=drag->island ||
        now.rect.x!=drag->rect.x || now.rect.y!=drag->rect.y ||
        now.rect.width!=drag->rect.width || now.rect.height!=drag->rect.height)
    {
        drag->captured=false;
        return SANDBOX3D_UV_IDLE;
    }
    drag->frame=now.frame;
    const float dx=now.start.x-drag->start.x, dy=now.start.y-drag->start.y;
    const bool moved=dx*dx+dy*dy>=9.0f;
    if (moved) *delta=(henka_vec2){dx/now.rect.width,-dy/now.rect.height};
    if (!input.released) return moved ? SANDBOX3D_UV_GUIDE : SANDBOX3D_UV_IDLE;
    drag->captured=false;
    return moved ? SANDBOX3D_UV_MOVE : SANDBOX3D_UV_PICK;
}
#endif
