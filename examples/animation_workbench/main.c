#include <henka/engine.h>
#include <henka/input.h>
#include <henka/ui.h>
#include <henka/sprite2d_renderer.h>
#include "clip_draft.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

#define PANEL_WIDTH 320.0f
#define MIN_HEIGHT 520.0f
#define TICK_RATE 60.0

typedef struct workbench {
    henka_scene* scene;
    henka_entity entity;
    henka_texture* atlas;
    henka_ui_context* ui;
    henka_camera camera;
    henka_animation2d_region_binding regions[4];
    henka_sprite2d_texture_binding texture;
    henka_sprite2d_item item;
    henka_sprite2d_draw draw;
    henka_sprite2d_batch batch;
    clip_draft clip,undo;
    size_t selected,undo_selected;
    uint64_t tick,undo_tick;
    double fraction;
    bool running,has_undo,warning;
    int view_width,view_height;
    char status[128],tick_text[32],duration_text[16];
} workbench;
static workbench state;
static const henka_vec4 colors[]={{0.86f,0.24f,0.24f,1},{0.20f,0.75f,0.35f,1},
    {0.22f,0.48f,0.95f,1},{0.95f,0.77f,0.18f,1}};

static void report(workbench* s,const char* message,henka_result r)
{
    s->warning=r!=HENKA_SUCCESS;
    if (s->warning) (void)snprintf(s->status,sizeof(s->status),"%s: %s",message,henka_result_to_string(r));
    else (void)snprintf(s->status,sizeof(s->status),"%s",message);
}
static void pause_preview(workbench* s) { s->running=false; s->fraction=0.0; }
static void fields(workbench* s)
{
    (void)snprintf(s->tick_text,sizeof(s->tick_text),"%" PRIu64,s->tick);
    (void)snprintf(s->duration_text,sizeof(s->duration_text),"%" PRIu32,s->clip.frames[s->selected].duration_ticks);
}
static bool parse_uint(const char* text,size_t capacity,uint64_t maximum,uint64_t* out)
{
    uint64_t n=0U;
    if (!text[0]) return false;
    for (size_t i=0U;i<capacity;++i)
    {
        const char c=text[i];
        if (!c) { *out=n; return true; }
        if (c<'0' || c>'9') return false;
        const uint64_t digit=(uint64_t)(c-'0');
        if (digit>maximum || n>(maximum-digit)/10U) return false;
        n=n*10U+digit;
    }
    return false;
}
static henka_result preview(workbench* s,const clip_draft* candidate,uint64_t tick)
{
    const henka_animation2d_state_def def={1,candidate->frames,candidate->count,candidate->playback};
    const henka_animation2d_graph graph={&def,1,NULL,0};
    henka_animation2d_state cursor;
    henka_sprite2d_sample sample;
    return henka_scene_seek_sprite2d_animation(s->scene,s->entity,&graph,1,tick,s->regions,4,&cursor,&sample);
}
static uint64_t frame_start(const clip_draft* d,size_t index)
{
    uint64_t tick=0U;
    for (size_t i=0U;i<index;++i) tick+=d->frames[i].duration_ticks;
    return tick;
}
static bool seek(workbench* s,uint64_t tick,bool select_frame)
{
    const uint64_t last=clip_draft_last(&s->clip);
    if (tick>last) tick=last;
    henka_sprite2d_sample sample;
    henka_result r=henka_sprite2d_sample_clip(s->clip.frames,s->clip.count,s->clip.playback,tick,&sample);
    if (r==HENKA_SUCCESS) r=preview(s,&s->clip,tick);
    if (r==HENKA_SUCCESS)
    {
        s->tick=tick;
        if (select_frame) { s->selected=sample.frame_index; fields(s); }
        else (void)snprintf(s->tick_text,sizeof(s->tick_text),"%" PRIu64,s->tick);
    }
    else { pause_preview(s); report(s,"Preview failed",r); }
    return r==HENKA_SUCCESS;
}
static void publish(workbench* s,const clip_draft* candidate,size_t selected,const char* label)
{
    if (!clip_draft_valid(candidate) || selected>=candidate->count)
    { report(s,"Invalid clip edit",HENKA_ERROR_INVALID_ARGUMENT); return; }
    const uint64_t tick=frame_start(candidate,selected);
    const henka_result r=preview(s,candidate,tick);
    if (r==HENKA_SUCCESS)
    {
        s->undo=s->clip; s->undo_selected=s->selected; s->undo_tick=s->tick; s->has_undo=true;
        s->clip=*candidate; s->selected=selected; s->tick=tick; pause_preview(s); fields(s);
    }
    report(s,label,r);
}
static void undo_edit(workbench* s)
{
    if (!s->has_undo) { report(s,"No history entry",HENKA_ERROR_INVALID_STATE); return; }
    const henka_result r=preview(s,&s->undo,s->undo_tick);
    if (r==HENKA_SUCCESS)
    {
        const clip_draft prior=s->clip; const size_t index=s->selected; const uint64_t tick=s->tick;
        s->clip=s->undo; s->selected=s->undo_selected; s->tick=s->undo_tick;
        s->undo=prior; s->undo_selected=index; s->undo_tick=tick; pause_preview(s); fields(s);
    }
    report(s,"Undo / redo",r);
}
static bool button(workbench* s,float x,float y,float width,const char* id,const char* label)
{
    return henka_ui_button(s->ui,id,(henka_ui_rect){x,y,width,24},label);
}
static void timeline(workbench* s)
{
    const henka_ui_rect bar={12,82,PANEL_WIDTH-24,32};
    const henka_vec2 p=henka_ui_get_mouse_position(s->ui);
    henka_ui_interaction_state interaction={0};
    if (henka_ui_custom_interaction(s->ui,"clip_scrub",henka_ui_rect_contains(bar,p),true,&interaction)==HENKA_SUCCESS &&
        (interaction.pressed || interaction.held || interaction.released) && isfinite(p.x))
    {
        const double f=fmax(0.0,fmin(1.0,((double)p.x-bar.x)/bar.width));
        pause_preview(s); (void)seek(s,clip_draft_tick(&s->clip,(uint32_t)floor(f*CLIP_TIMELINE_STEPS+0.5)),true);
    }
    const uint64_t period=clip_draft_period(&s->clip),last=clip_draft_last(&s->clip);
    uint64_t start=0U;
    const size_t steps=s->clip.playback==HENKA_SPRITE2D_PING_PONG && s->clip.count>2U ?
        2U*s->clip.count-2U : s->clip.count;
    (void)henka_ui_overlay_rect(s->ui,bar,(henka_vec4){0.12f,0.15f,0.19f,1});
    for (size_t i=0U;i<steps;++i)
    {
        const size_t index=i<s->clip.count ? i : 2U*s->clip.count-2U-i;
        const uint64_t end=start+s->clip.frames[index].duration_ticks;
        const float x=bar.x+(float)((double)start/(double)period*bar.width);
        const float right=bar.x+(float)((double)end/(double)period*bar.width);
        const uint64_t id=s->clip.frames[index].region_id;
        henka_vec4 color=id>=1U && id<=4U ? colors[id-1U] : (henka_vec4){0.5f,0.5f,0.5f,1};
        if (index!=s->selected) color.w=0.65f;
        if (right>x) (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){x,bar.y+4,right-x,24},color);
        start=end;
    }
    const float marker=bar.x+(last ? (float)((double)s->tick/(double)last*bar.width) : 0.0f);
    (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){marker-1,bar.y,2,bar.height},(henka_vec4){1,1,1,1});
}
static void panel(workbench* s,float height)
{
    char label[96];
    bool changed=false;
    (void)henka_ui_panel(s->ui,(henka_ui_rect){0,0,PANEL_WIDTH,height},"2D Animation Workbench");
    (void)snprintf(label,sizeof(label),"Frame %zu / %zu  |  60 ticks/sec",s->selected+1U,s->clip.count);
    (void)henka_ui_label(s->ui,12,39,1,label);
    (void)henka_ui_label(s->ui,12,61,1,"Drag timeline to preview");
    timeline(s);
    if (button(s,12,124,144,"play",s->running?"Pause":"Play"))
    {
        if (s->running) pause_preview(s);
        else if (s->tick!=clip_draft_last(&s->clip) || seek(s,0,true))
        { s->running=true; s->fraction=0.0; }
    }
    if (button(s,164,124,144,"mode",s->clip.playback==HENKA_SPRITE2D_ONCE?"Mode: Once":
        s->clip.playback==HENKA_SPRITE2D_LOOP?"Mode: Loop":"Mode: Ping pong"))
    {
        clip_draft c=s->clip;
        c.playback=(henka_sprite2d_playback)(((unsigned int)c.playback+1U)%3U);
        publish(s,&c,s->selected,"Playback mode changed");
    }
    (void)henka_ui_label(s->ui,12,157,1,"Exact tick");
    (void)henka_ui_text_field(s->ui,"tick_field",(henka_ui_rect){12,179,212,24},s->tick_text,sizeof(s->tick_text),&changed);
    if (changed) pause_preview(s);
    if (button(s,232,179,76,"seek","Seek"))
    {
        uint64_t tick;
        if (parse_uint(s->tick_text,sizeof(s->tick_text),clip_draft_last(&s->clip),&tick))
        { pause_preview(s); if (seek(s,tick,true)) report(s,"Tick selected",HENKA_SUCCESS); }
        else report(s,"Tick outside clip",HENKA_ERROR_INVALID_ARGUMENT);
    }
    if (button(s,12,212,144,"prev","Previous frame") && s->selected)
    { pause_preview(s); (void)seek(s,frame_start(&s->clip,s->selected-1U),true); }
    if (button(s,164,212,144,"next","Next frame") && s->selected+1U<s->clip.count)
    { pause_preview(s); (void)seek(s,frame_start(&s->clip,s->selected+1U),true); }
    (void)snprintf(label,sizeof(label),"Atlas region %" PRIu64,s->clip.frames[s->selected].region_id);
    (void)henka_ui_label(s->ui,12,245,1,label);
    if (button(s,12,267,144,"region","Cycle region"))
    {
        clip_draft c=s->clip; c.frames[s->selected].region_id=c.frames[s->selected].region_id%4U+1U;
        publish(s,&c,s->selected,"Region changed");
    }
    if (button(s,164,267,144,"duplicate","Duplicate frame"))
    {
        clip_draft c=s->clip;
        if (clip_draft_insert(&c,s->selected+1U,c.frames[s->selected])) publish(s,&c,s->selected+1U,"Frame duplicated");
        else report(s,"Frame capacity reached",HENKA_ERROR_LIMIT);
    }
    (void)henka_ui_label(s->ui,12,300,1,"Frame duration (ticks)");
    changed=false;
    (void)henka_ui_text_field(s->ui,"duration_field",(henka_ui_rect){12,322,212,24},s->duration_text,sizeof(s->duration_text),&changed);
    if (changed) pause_preview(s);
    if (button(s,232,322,76,"duration","Apply"))
    {
        uint64_t ticks;
        if (parse_uint(s->duration_text,sizeof(s->duration_text),UINT32_MAX,&ticks) && ticks)
        { clip_draft c=s->clip; c.frames[s->selected].duration_ticks=(uint32_t)ticks; publish(s,&c,s->selected,"Duration changed"); }
        else report(s,"Invalid duration",HENKA_ERROR_INVALID_ARGUMENT);
    }
    if (button(s,12,355,144,"left","Move earlier") && s->selected)
    { clip_draft c=s->clip; if (clip_draft_move(&c,s->selected,s->selected-1U)) publish(s,&c,s->selected-1U,"Frame moved"); }
    if (button(s,164,355,144,"right","Move later") && s->selected+1U<s->clip.count)
    { clip_draft c=s->clip; if (clip_draft_move(&c,s->selected,s->selected+1U)) publish(s,&c,s->selected+1U,"Frame moved"); }
    if (button(s,12,388,144,"remove","Remove frame"))
    {
        clip_draft c=s->clip;
        if (clip_draft_erase(&c,s->selected)) publish(s,&c,s->selected<c.count?s->selected:c.count-1U,"Frame removed");
        else report(s,"At least one frame required",HENKA_ERROR_INVALID_STATE);
    }
    if (button(s,164,388,144,"undo","Undo / redo")) undo_edit(s);
    (void)henka_ui_label(s->ui,12,424,1,"Preview uses scene sprite renderer");
    (void)henka_ui_status_chip(s->ui,(henka_ui_rect){12,height-48,PANEL_WIDTH-24,24},s->status,s->warning);
}
static henka_result setup(henka_engine* engine,void* data)
{
    workbench* s=data;
    const unsigned char pixels[]={219,61,61,255,51,191,89,255,56,122,242,255,242,196,46,255};
    henka_texture_descriptor td=henka_texture_descriptor_default_data();
    td.min_filter=td.mag_filter=HENKA_TEXTURE_FILTER_NEAREST; td.vertical_flip=false;
    henka_result r=henka_texture_create_from_rgba8_with_descriptor(engine,4,1,pixels,&td,&s->atlas);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_scene_create(&s->scene); if (r!=HENKA_SUCCESS) return r;
    s->entity=henka_scene_create_entity(s->scene); if (s->entity==HENKA_INVALID_ENTITY) return HENKA_ERROR_LIMIT;
    s->texture=(henka_sprite2d_texture_binding){1,s->atlas};
    for (size_t i=0U;i<4U;++i)
        s->regions[i]=(henka_animation2d_region_binding){i+1U,1,{4,1,(uint32_t)i,0,1,1,1.0f,{0.5f,0.5f},false,false,false}};
    const henka_scene_sprite2d sprite={s->regions[0].region,{1,1,1,1},1,0,0,0};
    r=henka_scene_set_entity_sprite2d(s->scene,s->entity,&sprite); if (r!=HENKA_SUCCESS) return r;
    s->camera=henka_camera_create_orthographic(2.0f,1.0f,0.1f,100.0f); s->camera.position.z=10.0f;
    s->clip=(clip_draft){{{1,15},{2,15},{3,15},{4,15}},4,HENKA_SPRITE2D_LOOP};
    r=preview(s,&s->clip,0U); if (r!=HENKA_SUCCESS) return r;
    r=henka_ui_create(&s->ui); if (r!=HENKA_SUCCESS) return r;
    r=henka_engine_set_ui_context(engine,s->ui); if (r!=HENKA_SUCCESS) return r;
    fields(s); report(s,"Paused",HENKA_SUCCESS); return HENKA_SUCCESS;
}
static void update(henka_engine* engine,double elapsed,void* data)
{
    workbench* s=data;
    henka_ui_frame_desc ui={0};
    int w,h,ww,wh;
    if (henka_engine_get_framebuffer_size(engine,&w,&h)!=HENKA_SUCCESS ||
        henka_engine_get_window_size(engine,&ww,&wh)!=HENKA_SUCCESS || w<=0 || h<=0 || ww<=0 || wh<=0) return;
    const henka_vec2 mouse=henka_input_get_mouse_position(engine);
    ui.framebuffer_width=w; ui.framebuffer_height=h;
    ui.mouse_position=(henka_vec2){(float)((double)mouse.x*w/ww),(float)((double)mouse.y*h/wh)};
    ui.mouse_left_down=henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.mouse_left_pressed=henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.mouse_left_released=henka_input_was_mouse_button_released(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.text_backspace_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_BACKSPACE);
    ui.text_input=henka_input_get_text_input(engine); ui.text_input_size=henka_input_get_text_input_size(engine);
    if (henka_ui_begin_frame(s->ui,&ui)!=HENKA_SUCCESS) return;
    henka_vec2 logical;
    if (henka_ui_framebuffer_to_logical(s->ui,(henka_vec2){(float)w,(float)h},&logical)!=HENKA_SUCCESS)
    { (void)henka_ui_end_frame(s->ui); return; }
    if (logical.x<PANEL_WIDTH+80 || logical.y<MIN_HEIGHT)
    {
        pause_preview(s); (void)henka_ui_label(s->ui,8,8,1,"Enlarge window for animation controls");
        (void)henka_ui_end_frame(s->ui); return;
    }
    const int left=(int)ceil((double)PANEL_WIDTH*w/logical.x);
    const henka_viewport v={left,0,w-left,h};
    henka_result r=henka_engine_set_scene_viewport(engine,v);
    if (r==HENKA_SUCCESS && (s->view_width!=v.width || s->view_height!=v.height))
    {
        henka_camera c=s->camera;
        r=henka_camera2d_configure(&c,(henka_camera2d_viewport){v.width,v.height},(henka_vec2){0,0},2.0f);
        if (r==HENKA_SUCCESS) r=henka_scene_set_camera(s->scene,&c);
        if (r==HENKA_SUCCESS) { s->camera=c; s->view_width=v.width; s->view_height=v.height; }
    }
    if (r!=HENKA_SUCCESS) { pause_preview(s); report(s,"Viewport failed",r); }
    if (r==HENKA_SUCCESS && s->running && isfinite(elapsed) && elapsed>0.0)
    {
        const double pending=s->fraction+fmin(elapsed,0.25)*TICK_RATE;
        const uint64_t ticks=(uint64_t)floor(pending);
        s->fraction=pending-(double)ticks;
        if (ticks)
        {
            const uint64_t period=clip_draft_period(&s->clip);
            uint64_t next=s->tick+ticks;
            if (s->clip.playback==HENKA_SPRITE2D_ONCE) { if (next>=period) { next=period; pause_preview(s); } }
            else next%=period;
            (void)seek(s,next,false);
        }
    }
    panel(s,logical.y); (void)henka_ui_end_frame(s->ui);
    if (r==HENKA_SUCCESS)
    {
        size_t required=0U;
        r=henka_engine_submit_scene_sprites2d(engine,s->scene,&s->item,&s->draw,&s->batch,1,&s->texture,1,&required);
        if (r!=HENKA_SUCCESS) { pause_preview(s); report(s,"Sprite submission failed",r); }
    }
}
int main(void)
{
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    config.application_name="Henka Animation Workbench";
    config.window_width=1000; config.window_height=720; config.enable_vsync=true;
    config.on_initialize=setup; config.on_update=update; config.user_data=&state;
    henka_result r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (engine) { (void)henka_engine_submit_sprites2d(engine,NULL); (void)henka_engine_set_ui_context(engine,NULL); }
    if (state.ui) henka_ui_destroy(state.ui);
    if (state.scene) henka_scene_destroy(state.scene);
    if (state.atlas) henka_texture_destroy(state.atlas);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Animation workbench: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS ? 0 : 1;
}
