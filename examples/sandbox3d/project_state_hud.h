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
} sandbox3d_project_hud_observation;

typedef struct sandbox3d_project_hud_runtime
{
    const sandbox3d_runtime_scene* scene;
    henka_ui_overlay_value* rows;
    sandbox3d_project_hud_observation* observations;
    size_t count;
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
    if (hud->scene!=scene || hud->count!=count)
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
    for (size_t i=0U;i<count;++i)
    {
        const sandbox3d_project_hud_field* field=&scene->hud[i];
        sandbox3d_project_hud_observation* observation=&hud->observations[i];
        henka_script_state_value value={0};
        henka_result result=henka_script_state_store_get(store,field->project,field->key,&value,&observation->present);
        if (result!=HENKA_SUCCESS) return result;
        if (observation->present && value.type!=field->type) return HENKA_ERROR_INVALID_STATE;
        hud->rows[i].label=field->label;
        observation->scalar=0;
        if (!observation->present) hud->rows[i].value=field->missing;
        else if (field->type==HENKA_SCRIPT_STATE_VALUE_BOOL)
        {
            observation->scalar=value.as.boolean?1:0;
            hud->rows[i].value=value.as.boolean?field->when_true:field->when_false;
        }
        else if (field->type==HENKA_SCRIPT_STATE_VALUE_I32)
        {
            observation->scalar=value.as.i32;
            const int written=snprintf(observation->decimal,sizeof(observation->decimal),"%ld",(long)value.as.i32);
            if (written<=0 || (size_t)written>=sizeof(observation->decimal)) return HENKA_ERROR_NUMERIC_RANGE;
            hud->rows[i].value=observation->decimal;
        }
        else return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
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
        if (diagnostics && (!hud->displayed || observed->present!=observed->last_present ||
            observed->scalar!=observed->last_scalar))
        {
            printf("HENKA_AUTOMATION_DIAGNOSTIC project_state_hud field=%s visible=1 present=%u value=%s\n",
                hud->scene->hud[i].token,observed->present?1U:0U,hud->rows[i].value);
            fflush(stdout);
        }
        observed->last_present=observed->present;observed->last_scalar=observed->scalar;
    }
    hud->displayed=true;
}
#endif
