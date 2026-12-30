#ifndef SANDBOX3D_PROJECT_STATE_HUD_H
#define SANDBOX3D_PROJECT_STATE_HUD_H

#include <henka/memory.h>
#include <henka/ui.h>
#include "project_routes.h"
#include <stdio.h>
#include <string.h>

/* Presentation scratch only. Current values are read from the player's
 * sole authoritative typed project State on every submitted frame. */
typedef struct sandbox3d_project_hud_observation
{
    char decimal[12]; /* full int32 including sign and terminator */
    bool present,last_present;
    int32_t scalar,last_scalar;
    size_t row_index;
    bool notice_seen,notice_pending,notice_submitted,notice_logged;
    double notice_seconds_remaining;
} sandbox3d_project_hud_observation;

typedef struct sandbox3d_project_hud_runtime
{
    const sandbox3d_runtime_scene* scene;
    henka_ui_overlay_value* rows;
    sandbox3d_project_hud_observation* observations;
    size_t count,row_count;
    bool displayed,error_reported;
} sandbox3d_project_hud_runtime;

static inline void sandbox3d_project_hud_release(sandbox3d_project_hud_runtime* hud)
{
    henka_free(hud->rows);
    henka_free(hud->observations);
    *hud=(sandbox3d_project_hud_runtime){0};
}

static inline henka_result sandbox3d_project_hud_prepare(sandbox3d_project_hud_runtime* hud,
    const sandbox3d_runtime_scene* scene,const henka_script_state_store* store)
{
    if (!hud || !scene || !store || !scene->hud_count) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t count=scene->hud_count;
    if (count>SIZE_MAX/sizeof(*hud->rows) || count>SIZE_MAX/sizeof(*hud->observations))
        return HENKA_ERROR_LIMIT;
    const bool initial=hud->scene!=scene || hud->count!=count;
    if (initial)
    {
        henka_ui_overlay_value* new_rows=henka_calloc(count,sizeof(*new_rows));
        sandbox3d_project_hud_observation* new_observations=henka_calloc(count,sizeof(*new_observations));
        if (!new_rows || !new_observations)
        {
            henka_free(new_rows);henka_free(new_observations);
            return HENKA_ERROR_OUT_OF_MEMORY;
        }
        sandbox3d_project_hud_release(hud);
        hud->scene=scene;hud->count=count;hud->rows=new_rows;hud->observations=new_observations;
        /* A scene switch always republishes only that scene's own fields. */
    }
    hud->row_count=0U;
    for (size_t i=0U;i<count;++i)
    {
        const sandbox3d_project_hud_field* field=&scene->hud[i];
        sandbox3d_project_hud_observation* observation=&hud->observations[i];
        henka_script_state_value value={0};
        henka_result result=henka_script_state_store_get(store,field->project,field->key,&value,&observation->present);
        if (result!=HENKA_SUCCESS) return result;
        if (observation->present && value.type!=field->type) return HENKA_ERROR_INVALID_STATE;
        observation->scalar=0;
        observation->row_index=SIZE_MAX;
        const char* text=field->missing;
        if (observation->present && field->type==HENKA_SCRIPT_STATE_VALUE_BOOL)
        {
            observation->scalar=value.as.boolean?1:0;
            text=value.as.boolean?field->when_true:field->when_false;
        }
        else if (observation->present && field->type==HENKA_SCRIPT_STATE_VALUE_I32)
        {
            observation->scalar=value.as.i32;
            const int written=snprintf(observation->decimal,sizeof(observation->decimal),"%ld",(long)value.as.i32);
            if (written<=0 || (size_t)written>=sizeof(observation->decimal)) return HENKA_ERROR_NUMERIC_RANGE;
            text=observation->decimal;
        }
        if (field->edge_notice)
        {
            if (field->type!=HENKA_SCRIPT_STATE_VALUE_BOOL) return HENKA_ERROR_INVALID_ARGUMENT;
            const bool unlocked=observation->present && observation->scalar!=0;
            /* Initial true comes from the existing authoritative project state
             * (including cold restore/route reentry): it is not a new event. */
            if (initial) observation->notice_seen=unlocked;
            else if (unlocked && !observation->notice_seen)
            {
                observation->notice_seen=true;
                observation->notice_pending=true;
                observation->notice_seconds_remaining=4.5;
            }
            if (!observation->notice_pending) continue;
            text=field->when_true;
        }
        observation->row_index=hud->row_count;
        hud->rows[hud->row_count++]=(henka_ui_overlay_value){field->label,text};
    }
    return HENKA_SUCCESS;
}

/* A solitary earned notice uses the existing two-line passive hint surface,
 * anchored opposite the persistent top-left HUD. Mixed or narrow layouts
 * reuse the measured multi-value overlay; no labels are clipped to fit. */
static inline henka_result sandbox3d_project_hud_draw(
    const sandbox3d_project_hud_runtime* hud,henka_ui_context* ui,henka_ui_rect area)
{
    if (!hud || !ui || !hud->row_count) return HENKA_ERROR_INVALID_ARGUMENT;
    if (hud->row_count==1U)
    {
        for (size_t i=0U;i<hud->count;++i)
        {
            if (!hud->scene->hud[i].edge_notice || hud->observations[i].row_index!=0U) continue;
            int title_width=0,title_height=0,label_width=0,label_height=0;
            henka_result result=henka_ui_measure_text_for_context(ui,hud->rows[0].value,
                1.0f,&title_width,&title_height);
            if (result==HENKA_SUCCESS)
                result=henka_ui_measure_text_for_context(ui,hud->rows[0].label,
                    1.0f,&label_width,&label_height);
            const float width=(float)(title_width>label_width?title_width:label_width)+24.0f;
            if (result==HENKA_SUCCESS && title_height<=16 && label_height<=16 &&
                width<=area.width && 48.0f<=area.height)
            {
                const henka_ui_rect bounds={area.x+area.width-width,area.y,width,48.0f};
                return henka_ui_overlay_hint(ui,bounds,hud->rows[0].value,hud->rows[0].label);
            }
            break;
        }
    }
    /* Status changes should not make persistent cards jump or resize.
     * Measure the declared value alternatives at the active font scale;
     * integer values reserve the widest signed ten-digit representation.
     * The shared overlay can fall back to content-fit on a narrow display. */
    float reserve=0.0f;
    bool integer_width_measured=false;
    for (size_t i=0U;i<hud->count;++i)
    {
        const sandbox3d_project_hud_field* field=&hud->scene->hud[i];
        if (hud->observations[i].row_index==SIZE_MAX || field->edge_notice) continue;
        const char* values[]={field->missing,field->when_false,field->when_true};
        const size_t count=field->type==HENKA_SCRIPT_STATE_VALUE_BOOL?3U:1U;
        for (size_t j=0U;j<count;++j)
        {
            int width=0,height=0;
            if (values[j] && henka_ui_measure_text_for_context(ui,values[j],1.0f,&width,&height)==HENKA_SUCCESS &&
                (float)width>reserve) reserve=(float)width;
        }
        if (field->type==HENKA_SCRIPT_STATE_VALUE_I32 && !integer_width_measured)
        {
            integer_width_measured=true;
            for (char digit='0';digit<='9';++digit)
            {
                char sample[12];
                sample[0]='-';memset(sample+1,digit,10U);sample[11]='\0';
                int width=0,height=0;
                if (henka_ui_measure_text_for_context(ui,sample,1.0f,&width,&height)==HENKA_SUCCESS &&
                    (float)width>reserve) reserve=(float)width;
            }
        }
    }
    return henka_ui_overlay_values_with_reserve(ui,area,hud->rows,hud->row_count,reserve);
}

/* Advance only after the next successful engine frame, not on an attempted
 * UI submission. Modal/hidden frames do not consume viewing time. */
static inline void sandbox3d_project_hud_advance(sandbox3d_project_hud_runtime* hud,
    double elapsed,bool diagnostics)
{
    if (!hud || !hud->scene) return;
    for (size_t i=0U;i<hud->count;++i)
    {
        sandbox3d_project_hud_observation* observed=&hud->observations[i];
        if (!observed->notice_submitted) continue;
        observed->notice_submitted=false;
        if (!observed->notice_logged)
        {
            observed->notice_logged=true;
            if (diagnostics)
            {
                printf("HENKA_AUTOMATION_DIAGNOSTIC project_achievement_notice field=%s value=%s rendered=1.\n",
                    hud->scene->hud[i].token,hud->scene->hud[i].when_true);
                fflush(stdout);
            }
        }
        if (elapsed>0.0 && elapsed<observed->notice_seconds_remaining)
            observed->notice_seconds_remaining-=elapsed;
        else if (elapsed>=observed->notice_seconds_remaining)
        {
            observed->notice_seconds_remaining=0.0;
            observed->notice_pending=false;
        }
    }
}

/* Diagnostics are an observation of successful submitted display, not an
 * alternative State source. Only explicitly authored visible values appear. */
static inline void sandbox3d_project_hud_report(sandbox3d_project_hud_runtime* hud,bool displayed,bool diagnostics)
{
    if (!displayed)
    {
        if (hud->displayed && diagnostics)
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_state_hud visible=0.\n");
            fflush(stdout);
        }
        hud->displayed=false;
        return;
    }
    for (size_t i=0U;i<hud->count;++i)
    {
        sandbox3d_project_hud_observation* observed=&hud->observations[i];
        if (hud->scene->hud[i].edge_notice)
        {
            observed->notice_submitted=observed->notice_pending && observed->row_index!=SIZE_MAX;
            continue;
        }
        if (observed->row_index==SIZE_MAX) continue;
        if (diagnostics && (!hud->displayed || observed->present!=observed->last_present ||
            observed->scalar!=observed->last_scalar))
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_state_hud field=%s visible=1 present=%u value=%s\n",
                hud->scene->hud[i].token,observed->present?1U:0U,hud->rows[observed->row_index].value);
            fflush(stdout);
        }
        observed->last_present=observed->present;observed->last_scalar=observed->scalar;
    }
    hud->displayed=true;
}
#endif
