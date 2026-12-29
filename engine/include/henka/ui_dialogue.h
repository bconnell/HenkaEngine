#ifndef HENKA_UI_DIALOGUE_H
#define HENKA_UI_DIALOGUE_H

#include <henka/dialogue.h>
#include <henka/ui.h>

/* Presentation-only navigation state. Zero-initialize before first use.
 * The dialogue remains the only authority for active node, choices and
 * revisions. Reset before replacing/destroying a bound dialogue instance. */
typedef struct henka_ui_dialogue
{
    const henka_dialogue* owner;
    uint64_t revision;
    uint64_t scope_epoch;
    size_t first_item;
    henka_ui_rect layout_bounds;
    const void* layout_font_profile;
    float layout_output_scale;
    uint16_t layout_app_scale;
    bool active;
    bool layout_ready;
    /* Transient presentation-only projection of the current node's eligible
     * choice indices; freed by Reset. No graph or State values are copied. */
    size_t* eligible_indices;
    size_t eligible_capacity,eligible_count;
    bool eligible_snapshot_valid,eligible_error;
    const void* summary_owner;
    uint64_t summary_revision;
    bool summary_available;
} henka_ui_dialogue;

/* The host checks this BEFORE gameplay input dispatch, even if the widget
 * cannot be drawn. While true, suppress underlying gameplay/UI activation,
 * route Escape to cancel_pressed, and draw this widget as the exclusive
 * pointer and keyboard navigation scope. Do not enroll background controls.
 * Use a dedicated UI context if other windows need their own focus. */
bool henka_ui_dialogue_captures_input(const henka_dialogue* dialogue);

void henka_ui_dialogue_reset(henka_ui_dialogue* widget, henka_ui_context* context);

/* Render a measured, paged dialogue inside maximum safe logical bounds.
 * The current page uses its natural height, anchored to the lower edge.
 * Width and available page capacity remain stable within the supplied bounds.
 * Presentation uses the caller's existing UI context theme; games may select
 * a Light or Dark theme with henka_ui_set_theme, independently of editor UI.
 * Back/More are
 * presentation-only; Cancel/Escape explicitly cancel the runtime dialogue.
 * Each successful choice or cancel returns exactly one runtime event.
 * No transition is made on a render/layout failure or a stale press/release.
 * Input/output match the shared UI renderer text bound; an oversized item or
 * unusably small viewport returns an explicit error instead of clipping it.
 * Escape works even when layout fails. Host retains game capture until the
 * authoritative runtime view is no longer ACTIVE. */
henka_result henka_ui_dialogue_draw(
    henka_ui_context* context,
    henka_ui_dialogue* widget,
    henka_dialogue* dialogue,
    henka_ui_rect bounds,
    bool cancel_pressed,
    henka_dialogue_event* out_event);

/* Optional measured, paged, read-only content between dialogue body and
 * choices. The host provides only approved display labels/values. The
 * owner/revision pair must change whenever the exact ordered rows, values,
 * availability, or title changes. The borrowed view lives through Draw. */
typedef struct henka_ui_dialogue_summary_row
{
    const char* label;
    const char* value;
    bool emphasis;
} henka_ui_dialogue_summary_row;
typedef struct henka_ui_dialogue_summary
{
    const void* owner;
    uint64_t revision;
    const char* title;
    const char* prefix;
    const henka_ui_dialogue_summary_row* rows;
    size_t row_count;
    bool available;
} henka_ui_dialogue_summary;
henka_result henka_ui_dialogue_draw_with_summary(
    henka_ui_context* context,henka_ui_dialogue* widget,henka_dialogue* dialogue,
    henka_ui_rect bounds,const henka_ui_dialogue_summary* summary,
    bool cancel_pressed,henka_dialogue_event* out_event);

#endif
