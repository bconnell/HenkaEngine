#ifndef SANDBOX3D_PROJECT_DIALOGUE_RUNTIME_H
#define SANDBOX3D_PROJECT_DIALOGUE_RUNTIME_H

#include <math.h>
#include <stdio.h>
#include <henka/engine.h>
#include <henka/input.h>
#include <henka/ui_dialogue.h>
#include <henka/workspace.h>
#include "game_authoring.h"

/* One transient Play-owned conversation set. Both hosts borrow the same
 * typed delivery and widget authority; neither writes authored HDLG data.
 * The host owns the UI context/font and the Play session's lifetime. */
typedef struct sandbox3d_project_dialogue_runtime
{
    sandbox3d_game_dialogue_binding* bindings;
    size_t binding_count;
    henka_dialogue* active;
    henka_scene_document_id target;
    henka_scene_document_id actor;
    henka_dialogue_event last_event;
    henka_scene_document_id last_target;
    henka_ui_dialogue widget;
} sandbox3d_project_dialogue_runtime;

static inline bool sandbox3d_project_dialogue_captures(const sandbox3d_project_dialogue_runtime* runtime)
{
    return runtime && henka_ui_dialogue_captures_input(runtime->active);
}

static inline henka_result sandbox3d_project_dialogue_load(sandbox3d_project_dialogue_runtime* runtime,
    const sandbox3d_game_authoring* authoring,bool editor_preview)
{
    if(!runtime || runtime->bindings || runtime->binding_count || runtime->active) return HENKA_ERROR_INVALID_ARGUMENT;
    return editor_preview ? sandbox3d_game_authoring_load_dialogue_bindings_preview(authoring,
        &runtime->bindings,&runtime->binding_count) : sandbox3d_game_authoring_load_dialogue_bindings(authoring,
        &runtime->bindings,&runtime->binding_count);
}

static inline void sandbox3d_project_dialogue_release(sandbox3d_project_dialogue_runtime* runtime,henka_ui_context* ui)
{
    if(!runtime) return;
    henka_ui_dialogue_reset(&runtime->widget,ui);
    sandbox3d_game_authoring_destroy_dialogue_bindings(runtime->bindings,runtime->binding_count);
    *runtime=(sandbox3d_project_dialogue_runtime){0};
}

static inline bool sandbox3d_project_dialogue_has_target(const sandbox3d_project_dialogue_runtime* runtime,
    henka_scene_document_id target)
{
    if(!runtime) return false;
    for(size_t i=0U;i<runtime->binding_count;++i)
        if(!runtime->bindings[i].automatic_only && runtime->bindings[i].document_id==target) return true;
    return false;
}

static inline void sandbox3d_project_dialogue_record(sandbox3d_project_dialogue_runtime* runtime,
    henka_dialogue_event event,bool diagnostics,const char* prefix)
{
    runtime->last_event=event;
    runtime->last_target=runtime->target;
    if(diagnostics)
    {
        printf("HENKA_AUTOMATION_DIAGNOSTIC %s event=%d target=%llu graph=%llu revision=%llu from=%llu choice=%llu to=%llu.\n",
            prefix,(int)event.kind,(unsigned long long)runtime->target,(unsigned long long)event.graph_id,
            (unsigned long long)event.revision,(unsigned long long)event.from_node,
            (unsigned long long)event.choice_id,(unsigned long long)event.to_node);
        fflush(stdout);
    }
}

static inline henka_result sandbox3d_project_dialogue_event(sandbox3d_project_dialogue_runtime* runtime,
    sandbox3d_game_authoring* authoring,henka_dialogue_event event,bool diagnostics,const char* prefix)
{
    if(event.kind==HENKA_DIALOGUE_EVENT_NONE) return HENKA_SUCCESS;
    sandbox3d_game_dialogue_binding* binding=NULL;
    for(size_t i=0U;i<runtime->binding_count;++i)
        if(runtime->bindings[i].document_id==runtime->target && runtime->bindings[i].dialogue==runtime->active)
        {binding=&runtime->bindings[i];break;}
    if(!binding) return HENKA_ERROR_INVALID_STATE;
    const henka_result result=sandbox3d_game_authoring_dispatch_dialogue(authoring,binding,runtime->actor,&event);
    sandbox3d_project_dialogue_record(runtime,event,diagnostics,prefix);
    if(!sandbox3d_project_dialogue_captures(runtime))
    {
        runtime->active=NULL;
        runtime->target=HENKA_INVALID_SCENE_DOCUMENT_ID;
        runtime->actor=HENKA_INVALID_SCENE_DOCUMENT_ID;
    }
    return result;
}

static inline henka_result sandbox3d_project_dialogue_open(sandbox3d_project_dialogue_runtime* runtime,
    sandbox3d_game_authoring* authoring,henka_scene_document_id target,henka_scene_document_id actor,
    bool diagnostics,const char* prefix)
{
    for(size_t i=0U;i<runtime->binding_count;++i)
    {
        if(runtime->bindings[i].automatic_only || runtime->bindings[i].document_id!=target) continue;
        if(runtime->active) return HENKA_ERROR_INVALID_STATE;
        henka_dialogue_event event;
        henka_result result=henka_dialogue_start(runtime->bindings[i].dialogue,&event);
        if(result==HENKA_SUCCESS)
        {
            runtime->active=runtime->bindings[i].dialogue;
            runtime->target=target;runtime->actor=actor;
            result=sandbox3d_project_dialogue_event(runtime,authoring,event,diagnostics,prefix);
        }
        return result;
    }
    return HENKA_SUCCESS;
}

static inline henka_result sandbox3d_project_dialogue_try_automatic(
    sandbox3d_project_dialogue_runtime* runtime,sandbox3d_game_authoring* authoring,
    henka_scene_document_id actor,const henka_automatic_dialogue_trigger* trigger,
    bool diagnostics,const char* prefix)
{
    if(!runtime || !trigger || runtime->active) return HENKA_ERROR_INVALID_STATE;
    for(size_t i=0U;i<runtime->binding_count;++i)
    {
        sandbox3d_game_dialogue_binding* binding=&runtime->bindings[i];
        if(!binding->automatic_only || binding->document_id!=trigger->requester.entity_id) continue;
        henka_dialogue_event event={0};
        const henka_result result=sandbox3d_game_authoring_try_automatic_dialogue(authoring,binding,actor,trigger,&event);
        if(result==HENKA_SUCCESS && event.kind==HENKA_DIALOGUE_EVENT_STARTED)
        {
            runtime->active=binding->dialogue;runtime->target=binding->document_id;runtime->actor=actor;
            sandbox3d_project_dialogue_record(runtime,event,diagnostics,prefix);
        }
        return result;
    }
    return HENKA_ERROR_INVALID_STATE;
}

/* The actual context converts framebuffer metrics to the selected logical
 * app/display scale. Editor preview does not allocate or replace its atlas. */
static inline henka_result sandbox3d_project_dialogue_frame(henka_engine* engine,henka_ui_context* ui,
    int width,int height,henka_ui_frame_desc* frame,henka_ui_rect* bounds)
{
    int native_width=0,native_height=0;
    henka_vec2 logical={0};
    if(!engine || !ui || !frame || !bounds || width<=0 || height<=0) return HENKA_ERROR_LIMIT;
    *frame=(henka_ui_frame_desc){0};*bounds=(henka_ui_rect){0};
    henka_result result=henka_engine_get_window_size(engine,&native_width,&native_height);
    if(result==HENKA_SUCCESS) result=henka_window_point_to_framebuffer_point(native_width,native_height,
        width,height,henka_input_get_mouse_position(engine),&frame->mouse_position);
    if(result==HENKA_SUCCESS) result=henka_ui_framebuffer_to_logical(ui,(henka_vec2){(float)width,(float)height},&logical);
    if(result!=HENKA_SUCCESS) return result;
    frame->framebuffer_width=width;frame->framebuffer_height=height;
    frame->mouse_left_down=henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_LEFT);
    frame->mouse_left_pressed=henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT);
    frame->mouse_left_released=henka_input_was_mouse_button_released(engine,HENKA_MOUSE_BUTTON_LEFT);
    frame->navigation_up_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_UP) ||
        (henka_input_was_key_pressed(engine,HENKA_KEY_TAB) && henka_input_is_shift_down(engine));
    frame->navigation_down_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_DOWN) ||
        (henka_input_was_key_pressed(engine,HENKA_KEY_TAB) && !henka_input_is_shift_down(engine));
    frame->navigation_left_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_LEFT);
    frame->navigation_right_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_RIGHT);
    frame->navigation_enter_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_ENTER);
    const float panel_width=fminf(960.0f,fmaxf(0.0f,logical.x-24.0f));
    const float panel_height=fminf(600.0f,fmaxf(0.0f,logical.y-24.0f));
    *bounds=(henka_ui_rect){(logical.x-panel_width)*0.5f,(logical.y-panel_height)*0.5f,panel_width,panel_height};
    return HENKA_SUCCESS;
}

/* Every event comes from the same runtime/widget revision; Escape remains
 * valid even without an admissible drawing surface. Host dispatches once. */
static inline henka_result sandbox3d_project_dialogue_draw_with_summary(sandbox3d_project_dialogue_runtime* runtime,
    henka_ui_context* ui,const henka_ui_frame_desc* frame,henka_ui_rect bounds,
    const henka_ui_dialogue_summary* summary,bool cancel,henka_dialogue_event* out_event,bool* out_begun)
{
    *out_event=(henka_dialogue_event){0};*out_begun=false;
    henka_result result=HENKA_ERROR_INVALID_STATE;
    if(frame)
    {
        henka_ui_set_visible(ui,true);
        result=henka_ui_begin_frame(ui,frame);
        *out_begun=result==HENKA_SUCCESS;
    }
    if(*out_begun)
    {
        result=henka_ui_dialogue_draw_with_summary(ui,&runtime->widget,runtime->active,bounds,summary,cancel,out_event);
        const henka_result end=henka_ui_end_frame(ui);
        if(result==HENKA_SUCCESS) result=end;
    }
    else if(cancel)
        result=henka_ui_dialogue_draw(ui,&runtime->widget,runtime->active,(henka_ui_rect){0},true,out_event);
    return result;
}
static inline henka_result sandbox3d_project_dialogue_draw(sandbox3d_project_dialogue_runtime* runtime,
    henka_ui_context* ui,const henka_ui_frame_desc* frame,henka_ui_rect bounds,bool cancel,
    henka_dialogue_event* out_event,bool* out_begun)
{
    return sandbox3d_project_dialogue_draw_with_summary(runtime,ui,frame,bounds,NULL,cancel,out_event,out_begun);
}
#endif
