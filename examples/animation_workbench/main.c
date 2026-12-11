#include <henka/engine.h>
#include <henka/input.h>
#include <henka/ui.h>
#include <henka/sprite2d_renderer.h>
#include "graph_history.h"
#include <henka/animation2d_asset.h>
#include "numeric_fields.h"
#include <inttypes.h>
#include <math.h>
#include <stdio.h>

#define PANEL_WIDTH 320.0f
#define MIN_HEIGHT 620.0f
#define TICK_RATE 60.0

typedef enum workbench_page { PAGE_CLIP, PAGE_RULES, PAGE_PLAYBACK } workbench_page;
typedef struct workbench {
    workbench_page page;
    size_t rule_index;
    char rule_fields[6][24];
    bool rule_finished,rule_dirty;
    henka_animation2d_state playback_cursor;
    henka_sprite2d_sample playback_sample;
    uint64_t playback_steps,playback_transitions,playback_events;
    uint32_t playback_flags;
    char flags_text[16];
    bool flags_dirty;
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
    graph_draft draft;
    graph_history history;
    size_t active,selected;
    unsigned char asset_bytes[GRAPH_DRAFT_MAX_BYTES];
    uint64_t tick;
    double fraction;
    bool running,warning;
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
    (void)snprintf(s->duration_text,sizeof(s->duration_text),"%" PRIu32,s->draft.states[s->active].clip.frames[s->selected].duration_ticks);
}
static henka_result preview_graph(workbench* s,const graph_draft* candidate,size_t active,uint64_t tick)
{
    henka_animation2d_state_def defs[GRAPH_DRAFT_MAX_STATES];
    henka_animation2d_graph graph;
    henka_animation2d_state cursor;
    henka_sprite2d_sample sample;
    if (!graph_draft_valid(candidate,4U) || active>=candidate->count) return HENKA_ERROR_INVALID_ARGUMENT;
    graph_draft_view(candidate,defs,&graph);
    return henka_scene_seek_sprite2d_animation(s->scene,s->entity,&graph,candidate->states[active].id,
        tick,s->regions,4,&cursor,&sample);
}
static uint64_t frame_start(const clip_draft* d,size_t index)
{
    uint64_t tick=0U;
    for (size_t i=0U;i<index;++i) tick+=d->frames[i].duration_ticks;
    return tick;
}
static bool seek(workbench* s,uint64_t tick,bool select_frame)
{
    const uint64_t last=clip_draft_last(&s->draft.states[s->active].clip);
    if (tick>last) tick=last;
    henka_sprite2d_sample sample;
    henka_result r=henka_sprite2d_sample_clip(s->draft.states[s->active].clip.frames,s->draft.states[s->active].clip.count,s->draft.states[s->active].clip.playback,tick,&sample);
    if (r==HENKA_SUCCESS) r=preview_graph(s,&s->draft,s->active,tick);
    if (r==HENKA_SUCCESS)
    {
        s->tick=tick;
        if (select_frame) { s->selected=sample.frame_index; fields(s); }
        else (void)snprintf(s->tick_text,sizeof(s->tick_text),"%" PRIu64,s->tick);
    }
    else { pause_preview(s); report(s,"Preview failed",r); }
    return r==HENKA_SUCCESS;
}
static void record_history(workbench* s)
{
    const graph_history_entry entry={s->draft,s->active,s->selected,s->rule_index,s->tick};
    graph_history_record(&s->history,&entry);
}
static bool publish_graph(workbench* s,const graph_draft* candidate,size_t active,size_t selected,const char* label)
{
    if (!graph_draft_valid(candidate,4U) || active>=candidate->count || selected>=candidate->states[active].clip.count)
    { report(s,"Invalid graph edit",HENKA_ERROR_INVALID_ARGUMENT); return false; }
    const uint64_t tick=frame_start(&candidate->states[active].clip,selected);
    const henka_result r=preview_graph(s,candidate,active,tick);
    if (r==HENKA_SUCCESS)
    {
        record_history(s);
        s->draft=*candidate; s->active=active; s->selected=selected; s->tick=tick; pause_preview(s); fields(s);
    }
    report(s,label,r);
    return r==HENKA_SUCCESS;
}
static void publish(workbench* s,const clip_draft* candidate,size_t selected,const char* label)
{
    graph_draft graph=s->draft;
    graph.states[s->active].clip=*candidate;
    publish_graph(s,&graph,s->active,selected,label);
}
static void read_rule_fields(workbench* s);
static void move_history(workbench* s,bool redo)
{
    const graph_history_entry* entry=graph_history_peek(redo?&s->history.redo:&s->history.undo);
    if (!entry) { report(s,redo?"No redo entry":"No undo entry",HENKA_ERROR_INVALID_STATE); return; }
    const henka_result r=preview_graph(s,&entry->draft,entry->active,entry->tick);
    if (r==HENKA_SUCCESS)
    {
        const graph_history_entry current={s->draft,s->active,s->selected,s->rule_index,s->tick};
        (void)graph_history_move(&s->history,redo,&current);
        s->draft=entry->draft; s->active=entry->active; s->selected=entry->selected;
        s->rule_index=entry->rule_index; s->tick=entry->tick;
        pause_preview(s); fields(s); read_rule_fields(s);
    }
    report(s,redo?"Redo graph":"Undo graph",r);
}
static void select_state(workbench* s,size_t active)
{
    const henka_result r=preview_graph(s,&s->draft,active,0U);
    if (r==HENKA_SUCCESS)
    { s->active=active; s->selected=0U; s->tick=0U; pause_preview(s); fields(s); }
    report(s,"State selected",r);
}
static void save_graph(henka_engine* engine,workbench* s)
{
    henka_animation2d_state_def defs[GRAPH_DRAFT_MAX_STATES];
    henka_animation2d_graph graph;
    graph_draft_view(&s->draft,defs,&graph);
    report(s,"Save graph",henka_animation2d_asset_save_file(&graph,
        henka_engine_get_user_data_base_path(engine),"animation/workbench.hag2",s->asset_bytes,sizeof(s->asset_bytes)));
}
static void load_graph(henka_engine* engine,workbench* s)
{
    henka_animation2d_state_def defs[GRAPH_DRAFT_MAX_STATES];
    henka_sprite2d_frame frames[GRAPH_DRAFT_MAX_FRAMES];
    henka_animation2d_transition rules[GRAPH_DRAFT_MAX_RULES];
    const henka_animation2d_asset_storage storage={defs,frames,rules,{GRAPH_DRAFT_MAX_STATES,GRAPH_DRAFT_MAX_FRAMES,GRAPH_DRAFT_MAX_RULES}};
    henka_animation2d_asset_counts counts;
    henka_animation2d_graph graph;
    graph_draft candidate;
    size_t size;
    henka_result r=henka_animation2d_asset_read_file(henka_engine_get_user_data_base_path(engine),
        "animation/workbench.hag2",s->asset_bytes,sizeof(s->asset_bytes),&size,&counts);
    if (r==HENKA_SUCCESS) r=henka_animation2d_asset_decode(s->asset_bytes,size,&storage,&graph);
    if (r==HENKA_SUCCESS && !graph_draft_import(&graph,4U,&candidate)) r=HENKA_ERROR_ASSET_SOURCE;
    if (r==HENKA_SUCCESS) publish_graph(s,&candidate,0U,0U,"Graph loaded");
    else report(s,"Load graph",r);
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
        pause_preview(s); (void)seek(s,clip_draft_tick(&s->draft.states[s->active].clip,(uint32_t)floor(f*CLIP_TIMELINE_STEPS+0.5)),true);
    }
    const uint64_t period=clip_draft_period(&s->draft.states[s->active].clip),last=clip_draft_last(&s->draft.states[s->active].clip);
    uint64_t start=0U;
    const size_t steps=s->draft.states[s->active].clip.playback==HENKA_SPRITE2D_PING_PONG && s->draft.states[s->active].clip.count>2U ?
        2U*s->draft.states[s->active].clip.count-2U : s->draft.states[s->active].clip.count;
    (void)henka_ui_overlay_rect(s->ui,bar,(henka_vec4){0.12f,0.15f,0.19f,1});
    for (size_t i=0U;i<steps;++i)
    {
        const size_t index=i<s->draft.states[s->active].clip.count ? i : 2U*s->draft.states[s->active].clip.count-2U-i;
        const uint64_t end=start+s->draft.states[s->active].clip.frames[index].duration_ticks;
        const float x=bar.x+(float)((double)start/(double)period*bar.width);
        const float right=bar.x+(float)((double)end/(double)period*bar.width);
        const uint64_t id=s->draft.states[s->active].clip.frames[index].region_id;
        henka_vec4 color=id>=1U && id<=4U ? colors[id-1U] : (henka_vec4){0.5f,0.5f,0.5f,1};
        if (index!=s->selected) color.w=0.65f;
        if (right>x) (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){x,bar.y+4,right-x,24},color);
        start=end;
    }
    const float marker=bar.x+(last ? (float)((double)s->tick/(double)last*bar.width) : 0.0f);
    (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){marker-1,bar.y,2,bar.height},(henka_vec4){1,1,1,1});
}
static void clip_panel(henka_engine* engine,workbench* s)
{
    char label[96];
    bool changed=false;
    (void)snprintf(label,sizeof(label),"Frame %zu / %zu  |  60 ticks/sec",s->selected+1U,s->draft.states[s->active].clip.count);
    (void)henka_ui_label(s->ui,12,39,1,label);
    (void)henka_ui_label(s->ui,12,61,1,"Drag timeline to preview");
    timeline(s);
    if (button(s,12,124,144,"play",s->running?"Pause":"Play"))
    {
        if (s->running) pause_preview(s);
        else if (s->tick!=clip_draft_last(&s->draft.states[s->active].clip) || seek(s,0,true))
        { s->running=true; s->fraction=0.0; }
    }
    if (button(s,164,124,144,"mode",s->draft.states[s->active].clip.playback==HENKA_SPRITE2D_ONCE?"Mode: Once":
        s->draft.states[s->active].clip.playback==HENKA_SPRITE2D_LOOP?"Mode: Loop":"Mode: Ping pong"))
    {
        clip_draft c=s->draft.states[s->active].clip;
        c.playback=(henka_sprite2d_playback)(((unsigned int)c.playback+1U)%3U);
        publish(s,&c,s->selected,"Playback mode changed");
    }
    (void)henka_ui_label(s->ui,12,157,1,"Exact tick");
    (void)henka_ui_text_field(s->ui,"tick_field",(henka_ui_rect){12,179,212,24},s->tick_text,sizeof(s->tick_text),&changed);
    if (changed) pause_preview(s);
    if (button(s,232,179,76,"seek","Seek"))
    {
        uint64_t tick;
        if (clip_parse_uint(s->tick_text,sizeof(s->tick_text),clip_draft_last(&s->draft.states[s->active].clip),&tick))
        { pause_preview(s); if (seek(s,tick,true)) report(s,"Tick selected",HENKA_SUCCESS); }
        else report(s,"Tick outside clip",HENKA_ERROR_INVALID_ARGUMENT);
    }
    if (button(s,12,212,144,"prev","Previous frame") && s->selected)
    { pause_preview(s); (void)seek(s,frame_start(&s->draft.states[s->active].clip,s->selected-1U),true); }
    if (button(s,164,212,144,"next","Next frame") && s->selected+1U<s->draft.states[s->active].clip.count)
    { pause_preview(s); (void)seek(s,frame_start(&s->draft.states[s->active].clip,s->selected+1U),true); }
    (void)snprintf(label,sizeof(label),"Atlas region %" PRIu64,s->draft.states[s->active].clip.frames[s->selected].region_id);
    (void)henka_ui_label(s->ui,12,245,1,label);
    if (button(s,12,267,144,"region","Cycle region"))
    {
        clip_draft c=s->draft.states[s->active].clip; c.frames[s->selected].region_id=c.frames[s->selected].region_id%4U+1U;
        publish(s,&c,s->selected,"Region changed");
    }
    if (button(s,164,267,144,"duplicate","Duplicate frame"))
    {
        clip_draft c=s->draft.states[s->active].clip;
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
        if (clip_parse_uint(s->duration_text,sizeof(s->duration_text),UINT32_MAX,&ticks) && ticks)
        { clip_draft c=s->draft.states[s->active].clip; c.frames[s->selected].duration_ticks=(uint32_t)ticks; publish(s,&c,s->selected,"Duration changed"); }
        else report(s,"Invalid duration",HENKA_ERROR_INVALID_ARGUMENT);
    }
    if (button(s,12,355,144,"left","Move earlier") && s->selected)
    { clip_draft c=s->draft.states[s->active].clip; if (clip_draft_move(&c,s->selected,s->selected-1U)) publish(s,&c,s->selected-1U,"Frame moved"); }
    if (button(s,164,355,144,"right","Move later") && s->selected+1U<s->draft.states[s->active].clip.count)
    { clip_draft c=s->draft.states[s->active].clip; if (clip_draft_move(&c,s->selected,s->selected+1U)) publish(s,&c,s->selected+1U,"Frame moved"); }
    if (button(s,12,388,112,"remove","Remove frame"))
    {
        clip_draft c=s->draft.states[s->active].clip;
        if (clip_draft_erase(&c,s->selected)) publish(s,&c,s->selected<c.count?s->selected:c.count-1U,"Frame removed");
        else report(s,"At least one frame required",HENKA_ERROR_INVALID_STATE);
    }
    if (button(s,132,388,84,"undo","Undo")) move_history(s,false);
    if (button(s,224,388,84,"redo","Redo")) move_history(s,true);
    (void)snprintf(label,sizeof(label),"State %" PRIu64 " (%zu/%zu), rules %zu",
        s->draft.states[s->active].id,s->active+1U,s->draft.count,s->draft.rule_count);
    (void)henka_ui_label(s->ui,12,424,1,label);
    if (button(s,12,446,144,"state_prev","Previous state") && s->active)
        select_state(s,s->active-1U);
    if (button(s,164,446,144,"state_next","Next state") && s->active+1U<s->draft.count)
        select_state(s,s->active+1U);
    if (button(s,12,479,144,"state_duplicate","Duplicate state"))
    {
        graph_draft c=s->draft;
        if (graph_draft_duplicate(&c,s->active,4U)) publish_graph(s,&c,c.count-1U,0U,"State duplicated");
        else report(s,"State capacity or ID limit",HENKA_ERROR_LIMIT);
    }
    if (button(s,164,479,144,"state_remove","Remove state"))
    {
        graph_draft c=s->draft;
        if (graph_draft_remove(&c,s->active,4U)) publish_graph(s,&c,s->active<c.count?s->active:c.count-1U,0U,"State removed");
        else report(s,"State referenced or last state",HENKA_ERROR_INVALID_STATE);
    }
    if (button(s,12,512,144,"graph_save","Save graph")) save_graph(engine,s);
    if (button(s,164,512,144,"graph_load","Load graph")) load_graph(engine,s);
}

static void read_rule_fields(workbench* s)
{
    if (s->rule_index>=s->draft.rule_count)
        s->rule_index=s->draft.rule_count ? s->draft.rule_count-1U : 0U;
    henka_animation2d_transition rule={0};
    if (s->draft.rule_count) rule=s->draft.rules[s->rule_index];
    else if (s->draft.count>=2U)
    {
        rule.from_id=s->draft.states[s->active].id;
        rule.to_id=s->draft.states[(s->active+1U)%s->draft.count].id;
    }
    (void)snprintf(s->rule_fields[0],sizeof(s->rule_fields[0]),"%" PRIu64,rule.from_id);
    (void)snprintf(s->rule_fields[1],sizeof(s->rule_fields[1]),"%" PRIu64,rule.to_id);
    (void)snprintf(s->rule_fields[2],sizeof(s->rule_fields[2]),"%" PRIu64,rule.minimum_ticks);
    (void)snprintf(s->rule_fields[3],sizeof(s->rule_fields[3]),"%" PRIu32,rule.required_flags);
    (void)snprintf(s->rule_fields[4],sizeof(s->rule_fields[4]),"%" PRIu32,rule.forbidden_flags);
    (void)snprintf(s->rule_fields[5],sizeof(s->rule_fields[5]),"%" PRId32,rule.priority);
    s->rule_finished=rule.require_finished;
    s->rule_dirty=false;
}
static bool parse_rule(const workbench* s,henka_animation2d_transition* out)
{
    uint64_t a[5];
    int32_t priority;
    for (size_t i=0U;i<5U;++i)
        if (!clip_parse_uint(s->rule_fields[i],sizeof(s->rule_fields[i]),i<3U?UINT64_MAX:UINT32_MAX,&a[i]))
            return false;
    if (!clip_parse_int32(s->rule_fields[5],sizeof(s->rule_fields[5]),&priority)) return false;
    *out=(henka_animation2d_transition){a[0],a[1],a[2],(uint32_t)a[3],(uint32_t)a[4],priority,s->rule_finished};
    return true;
}
static bool clean_rules(workbench* s)
{
    if (!s->rule_dirty) return true;
    report(s,"Apply, add or revert pending rule",HENKA_ERROR_INVALID_STATE);
    return false;
}
static bool publish_rules(workbench* s,const graph_draft* candidate,size_t selected,const char* label)
{
    /* Rule-only edits preserve the exact clip cursor. */
    const henka_result r=preview_graph(s,candidate,s->active,s->tick);
    if (r!=HENKA_SUCCESS) { report(s,label,r); return false; }
    record_history(s);
    s->draft=*candidate; s->rule_index=selected;
    pause_preview(s); read_rule_fields(s); report(s,label,HENKA_SUCCESS);
    return true;
}
static void rules_panel(workbench* s)
{
    static const char* const names[]={"From state ID","To state ID","Minimum elapsed ticks",
        "Required flags (decimal)","Forbidden flags (decimal)","Priority (signed)"};
    static const char* const ids[]={"rule_from","rule_to","rule_min","rule_required","rule_forbidden","rule_priority"};
    char label[96];
    (void)snprintf(label,sizeof(label),"Rule %zu / %zu | %s",s->draft.rule_count?s->rule_index+1U:0U,
        s->draft.rule_count,s->rule_dirty?"Pending":"Committed");
    (void)henka_ui_label(s->ui,12,39,1,label);
    if (button(s,12,61,144,"rule_prev","Previous rule") && clean_rules(s) && s->rule_index)
    { --s->rule_index; read_rule_fields(s); }
    if (button(s,164,61,144,"rule_next","Next rule") && clean_rules(s) && s->rule_index+1U<s->draft.rule_count)
    { ++s->rule_index; read_rule_fields(s); }
    for (size_t i=0U;i<6U;++i)
    {
        const float y=94.0f+44.0f*(float)i;
        bool changed=false;
        (void)henka_ui_label(s->ui,12,y,1,names[i]);
        (void)henka_ui_text_field(s->ui,ids[i],(henka_ui_rect){12,y+17,296,24},
            s->rule_fields[i],sizeof(s->rule_fields[i]),&changed);
        if (changed) s->rule_dirty=true;
    }
    if (button(s,12,362,296,"rule_finished",s->rule_finished?"Require finished: Yes":"Require finished: No"))
    { s->rule_finished=!s->rule_finished; s->rule_dirty=true; }
    const bool apply=button(s,12,395,144,"rule_apply","Apply rule");
    const bool add=button(s,164,395,144,"rule_add","Add rule");
    if (apply || add)
    {
        henka_animation2d_transition rule;
        graph_draft c=s->draft;
        const size_t index=add?c.rule_count:s->rule_index;
        if (!parse_rule(s,&rule) || !(add?graph_draft_insert_rule(&c,index,rule,4U):graph_draft_replace_rule(&c,index,rule,4U)))
            report(s,"Invalid rule or capacity",HENKA_ERROR_INVALID_ARGUMENT);
        else (void)publish_rules(s,&c,index,add?"Rule added":"Rule applied");
    }
    if (button(s,12,428,144,"rule_revert","Revert fields")) read_rule_fields(s);
    if (button(s,164,428,144,"rule_remove","Remove rule") && clean_rules(s))
    {
        graph_draft c=s->draft;
        if (graph_draft_erase_rule(&c,s->rule_index,4U)) (void)publish_rules(s,&c,s->rule_index,"Rule removed");
        else report(s,"No rule to remove",HENKA_ERROR_INVALID_STATE);
    }
    if (button(s,12,461,144,"rule_earlier","Move earlier") && clean_rules(s) && s->rule_index)
    {
        graph_draft c=s->draft;
        if (graph_draft_move_rule(&c,s->rule_index,s->rule_index-1U,4U))
            (void)publish_rules(s,&c,s->rule_index-1U,"Rule reordered");
    }
    if (button(s,164,461,144,"rule_later","Move later") && clean_rules(s) && s->rule_index+1U<s->draft.rule_count)
    {
        graph_draft c=s->draft;
        if (graph_draft_move_rule(&c,s->rule_index,s->rule_index+1U,4U))
            (void)publish_rules(s,&c,s->rule_index+1U,"Rule reordered");
    }
    if (button(s,12,494,144,"rule_undo","Undo graph") && clean_rules(s)) move_history(s,false);
    if (button(s,164,494,144,"rule_redo","Redo graph") && clean_rules(s)) move_history(s,true);
}
static bool start_playback(workbench* s)
{
    henka_animation2d_state_def defs[GRAPH_DRAFT_MAX_STATES];
    henka_animation2d_graph graph;
    graph_draft_view(&s->draft,defs,&graph);
    const henka_result r=henka_scene_start_sprite2d_animation(s->scene,s->entity,&graph,
        s->draft.states[s->active].id,s->regions,4,&s->playback_cursor,&s->playback_sample);
    pause_preview(s);
    if (r==HENKA_SUCCESS)
    { s->playback_steps=0U; s->playback_transitions=0U; s->playback_events=0U; }
    report(s,"Graph reset",r);
    return r==HENKA_SUCCESS;
}
static void playback_step(workbench* s)
{
    henka_animation2d_state_def defs[GRAPH_DRAFT_MAX_STATES];
    henka_animation2d_graph graph;
    henka_animation2d_step_result result;
    uint64_t required=0U;
    if (s->playback_steps==UINT64_MAX || s->playback_transitions==UINT64_MAX || s->playback_events>UINT64_MAX-4U)
    { pause_preview(s); report(s,"Reset graph counters",HENKA_ERROR_LIMIT); return; }
    graph_draft_view(&s->draft,defs,&graph);
    henka_sprite2d_event events[4];
    const henka_result r=henka_scene_step_sprite2d_animation(s->scene,s->entity,&graph,
        &s->playback_cursor,s->playback_flags,1U,s->regions,4,events,4,&required,&result);
    if (r!=HENKA_SUCCESS) { pause_preview(s); report(s,"Graph step failed",r); return; }
    s->playback_sample=result.sample;
    ++s->playback_steps;
    if (result.transitioned) ++s->playback_transitions;
    s->playback_events+=required;
}
static void playback_panel(workbench* s)
{
    char label[96];
    (void)snprintf(label,sizeof(label),"State %" PRIu64 " | tick %" PRIu64,
        s->playback_cursor.state_id,s->playback_cursor.elapsed_ticks);
    (void)henka_ui_label(s->ui,12,39,1,label);
    (void)snprintf(label,sizeof(label),"Region %" PRIu64 " | %s",s->playback_sample.region_id,
        s->playback_sample.finished?"Finished":"Playing clip");
    (void)henka_ui_label(s->ui,12,63,1,label);
    (void)snprintf(label,sizeof(label),"Steps: %" PRIu64,s->playback_steps);
    (void)henka_ui_label(s->ui,12,87,1,label);
    (void)snprintf(label,sizeof(label),"Transitions: %" PRIu64,s->playback_transitions);
    (void)henka_ui_label(s->ui,12,111,1,label);
    (void)snprintf(label,sizeof(label),"Clip events: %" PRIu64,s->playback_events);
    (void)henka_ui_label(s->ui,12,135,1,label);
    (void)snprintf(label,sizeof(label),"Applied flags: %" PRIu32,s->playback_flags);
    (void)henka_ui_label(s->ui,12,159,1,label);
    (void)henka_ui_label(s->ui,12,183,1,"Pending flags (decimal)");
    bool changed=false;
    (void)henka_ui_text_field(s->ui,"preview_flags",(henka_ui_rect){12,205,296,24},
        s->flags_text,sizeof(s->flags_text),&changed);
    if (changed) { s->flags_dirty=true; pause_preview(s); }
    if (button(s,12,238,144,"preview_apply","Apply flags"))
    {
        uint64_t flags;
        if (clip_parse_uint(s->flags_text,sizeof(s->flags_text),UINT32_MAX,&flags))
        { s->playback_flags=(uint32_t)flags; s->flags_dirty=false; report(s,"Flags applied",HENKA_SUCCESS); }
        else report(s,"Invalid flags",HENKA_ERROR_INVALID_ARGUMENT);
    }
    if (button(s,164,238,144,"preview_revert","Revert flags"))
    { (void)snprintf(s->flags_text,sizeof(s->flags_text),"%" PRIu32,s->playback_flags); s->flags_dirty=false; }
    if (button(s,12,271,144,"preview_run",s->running?"Pause":"Run graph"))
    {
        if (s->running) pause_preview(s);
        else if (!s->flags_dirty) { s->running=true; s->fraction=0.0; }
        else report(s,"Apply or revert flags",HENKA_ERROR_INVALID_STATE);
    }
    if (button(s,164,271,144,"preview_step","Single tick"))
    {
        pause_preview(s);
        if (!s->flags_dirty) playback_step(s);
        else report(s,"Apply or revert flags",HENKA_ERROR_INVALID_STATE);
    }
    if (button(s,12,304,296,"preview_reset","Reset to selected state")) (void)start_playback(s);
    (void)henka_ui_label(s->ui,12,342,1,"60 fixed ticks per second");
    (void)henka_ui_label(s->ui,12,366,1,"Preview does not edit graph");
}
static void change_page(workbench* s,workbench_page page)
{
    if (page==s->page || (s->page==PAGE_RULES && !clean_rules(s))) return;
    if (s->page==PAGE_PLAYBACK && s->flags_dirty)
    { report(s,"Apply or revert flags",HENKA_ERROR_INVALID_STATE); return; }
    pause_preview(s);
    if (s->page==PAGE_PLAYBACK)
    {
        const henka_result r=preview_graph(s,&s->draft,s->active,s->tick);
        if (r!=HENKA_SUCCESS) { report(s,"Restore clip preview",r); return; }
    }
    if (page==PAGE_PLAYBACK && !start_playback(s)) return;
    if (page==PAGE_RULES) read_rule_fields(s);
    if (page==PAGE_PLAYBACK)
    { (void)snprintf(s->flags_text,sizeof(s->flags_text),"%" PRIu32,s->playback_flags); s->flags_dirty=false; }
    s->page=page;
}
static void panel(henka_engine* engine,workbench* s,float height)
{
    (void)henka_ui_panel(s->ui,(henka_ui_rect){0,0,PANEL_WIDTH,height},"2D Animation Workbench");
    if (s->page==PAGE_RULES) rules_panel(s);
    else if (s->page==PAGE_PLAYBACK) playback_panel(s);
    else clip_panel(engine,s);
    if (button(s,12,543,92,"page_clip","Clips")) change_page(s,PAGE_CLIP);
    if (button(s,114,543,92,"page_rules","Rules")) change_page(s,PAGE_RULES);
    if (button(s,216,543,92,"page_play","Graph")) change_page(s,PAGE_PLAYBACK);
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
    s->draft.count=1U; s->draft.states[0].id=1U;
    s->draft.states[0].clip=(clip_draft){{{1,15},{2,15},{3,15},{4,15}},4,HENKA_SPRITE2D_LOOP};
    r=preview_graph(s,&s->draft,0U,0U); if (r!=HENKA_SUCCESS) return r;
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
        if (ticks && s->page==PAGE_PLAYBACK)
        {
            for (uint64_t i=0U;i<ticks && s->running;++i) playback_step(s);
        }
        else if (ticks)
        {
            const uint64_t period=clip_draft_period(&s->draft.states[s->active].clip);
            uint64_t next=s->tick+ticks;
            if (s->draft.states[s->active].clip.playback==HENKA_SPRITE2D_ONCE) { if (next>=period) { next=period; pause_preview(s); } }
            else next%=period;
            (void)seek(s,next,false);
        }
    }
    panel(engine,s,logical.y); (void)henka_ui_end_frame(s->ui);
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
