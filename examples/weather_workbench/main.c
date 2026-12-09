#include <henka/engine.h>
#include <henka/input.h>
#include <henka/ui.h>
#include <henka/weather_track.h>
#include "timeline_view.h"
#include "celestial_fields.h"
#include "celestial_preview.h"
#include <henka/celestial_geometry.h>
#include <henka/celestial_asset.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define PANEL_WIDTH 290.0f
#define WEATHER_CONTENT 760.0
#define CELESTIAL_CONTENT 850.0
#define CONTENT_TOP 74.0f
#define CONTENT_BOTTOM 54.0f
typedef struct weather_workbench {
    henka_scene* scene;
    henka_ui_context* ui;
    henka_camera camera;
    henka_weather_track track,candidate,scratch,undo;
    henka_weather_player player;
    henka_celestial_clock clock;
    celestial_fields clock_draft;
    bool celestial_tab,clock_active;
    unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
    uint64_t undo_tick;
    bool has_undo,running,warning;
    double remainder_ticks;
    float scroll;
    char status[120];
} weather_workbench;
static weather_workbench state;

static void report(weather_workbench* s,const char* action,henka_result r)
{
    s->warning=r!=HENKA_SUCCESS;
    if (s->warning) (void)snprintf(s->status,sizeof(s->status),"%s: %s",action,henka_result_to_string(r));
    else (void)snprintf(s->status,sizeof(s->status),"%s",action);
}
static void pause(weather_workbench* s) { s->running=false; s->remainder_ticks=0.0; }
static void seek(weather_workbench* s,uint64_t tick)
{
    henka_result r=henka_weather_player_seek(s->scene,&s->track,&s->player,tick);
    pause(s); report(s,"Seek",r);
}
static void publish_candidate(weather_workbench* s,const char* action)
{
    henka_weather_player next=s->player;
    henka_result r=henka_weather_player_seek(s->scene,&s->candidate,&next,next.tick);
    if (r==HENKA_SUCCESS)
    {
        s->undo=s->track; s->undo_tick=s->player.tick; s->has_undo=true;
        s->track=s->candidate; s->player=next; pause(s);
    }
    report(s,action,r);
}
static void undo(weather_workbench* s)
{
    henka_weather_player next=s->player;
    henka_result r;
    if (!s->has_undo) { report(s,"No undo entry",HENKA_ERROR_INVALID_STATE); return; }
    r=henka_weather_player_seek(s->scene,&s->undo,&next,s->undo_tick);
    if (r==HENKA_SUCCESS)
    {
        /* Swap the previous authored track and playhead: repeated Undo/Redo
         * toggles between the two committed editor states. */
        s->candidate=s->track; s->track=s->undo; s->undo=s->candidate;
        s->undo_tick=s->player.tick; s->player=next; pause(s);
    }
    report(s,"Undo / redo",r);
}
static henka_scene_weather_key at_cursor(const weather_workbench* s)
{
    henka_scene_weather_key k={0};
    k.tick=s->player.tick; k.curve=HENKA_SCENE_WEATHER_LINEAR;
    for (size_t i=0U;i<s->track.count;++i)
        if (s->track.keys[i].tick==k.tick) return s->track.keys[i];
    /* The committed scene is the current sampled view, not a second track. */
    (void)henka_scene_get_weather(s->scene,&k.state);
    return k;
}
static float cycle(float value,float step,float max)
{
    return value>=max-step*0.01f ? 0.0f : fminf(max,value+step);
}
typedef enum change_kind { INSERT,ERASE,RAIN,SNOW,STORM,CLOUD,HAZE,CURVE,PHASE } change_kind;
static void edit(weather_workbench* s,change_kind change)
{
    henka_weather_edit e={0};
    henka_scene_weather_key k=at_cursor(s);
    henka_result r;
    e.tick=k.tick; e.erase=change==ERASE;
    switch (change)
    {
        case RAIN: k.state.precipitation.rain=cycle(k.state.precipitation.rain,0.25f,1.0f); break;
        case SNOW: k.state.precipitation.snow=cycle(k.state.precipitation.snow,0.25f,1.0f); break;
        case STORM:
            k.state.precipitation.storm_strength=cycle(k.state.precipitation.storm_strength,0.25f,1.0f);
            k.state.precipitation.storm_phase=4.3f; break;
        case CLOUD:
            if (k.state.clouds.horizontal_scale==0.0f) k.state.clouds=henka_scene_cloud_default();
            k.state.clouds.enabled=true;
            k.state.clouds.coverage=cycle(k.state.clouds.coverage,0.25f,1.0f);
            break;
        case HAZE: k.state.aerial_perspective_density=cycle(k.state.aerial_perspective_density,0.005f,0.05f); break;
        case CURVE:
            k.curve=(henka_scene_weather_curve)(((unsigned int)k.curve+1U)%3U); break;
        case PHASE:
            k.state.precipitation.rain_offset.y=(float)fmod((double)k.state.precipitation.rain_offset.y+0.25,256.0);
            k.state.precipitation.snow_offset.y=(float)fmod((double)k.state.precipitation.snow_offset.y+0.25,256.0);
            if (k.state.clouds.horizontal_scale>0.0f)
                k.state.clouds.offset.x=(float)fmod((double)k.state.clouds.offset.x+1.0,256.0);
            break;
        case INSERT: case ERASE: break;
    }
    e.key=k; s->candidate=s->track;
    r=henka_weather_track_edit(&s->candidate,&s->scratch,&e,1);
    if (r!=HENKA_SUCCESS) { report(s,"Key edit",r); return; }
    publish_candidate(s,e.erase ? "Key removed" : "Key authored");
}
static void adjacent_key(weather_workbench* s,bool forward)
{
    if (forward)
    {
        for (size_t i=0U;i<s->track.count;++i)
            if (s->track.keys[i].tick>s->player.tick) { seek(s,s->track.keys[i].tick); return; }
        seek(s,s->track.loop_period ? 0U : s->track.keys[s->track.count-1U].tick);
    }
    else
    {
        for (size_t i=s->track.count;i>0U;--i)
            if (s->track.keys[i-1U].tick<s->player.tick) { seek(s,s->track.keys[i-1U].tick); return; }
        seek(s,0U);
    }
}
static void toggle_loop(weather_workbench* s)
{
    const uint64_t last=s->track.keys[s->track.count-1U].tick;
    s->candidate=s->track;
    if (s->candidate.loop_period) s->candidate.loop_period=0U;
    else
    {
        if (last>UINT64_MAX-s->candidate.ticks_per_second)
        { report(s,"Loop period exhausted",HENKA_ERROR_LIMIT); return; }
        s->candidate.loop_period=last+s->candidate.ticks_per_second;
    }
    publish_candidate(s,"Loop mode changed");
}
static henka_result setup(henka_engine* engine,void* data)
{
    weather_workbench* s=data;
    henka_scene_environment_desc env=henka_scene_environment_default();
    henka_result r=henka_scene_create(&s->scene);
    if (r!=HENKA_SUCCESS) return r;
    env.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    env.time_of_day_hours=12; env.time_of_day_enabled=false;
    s->clock=(henka_celestial_clock){2451545.0,0.0,0.0,3.0f,0.2f,0};
    celestial_fields_format(&s->clock_draft,&s->clock);
    r=henka_scene_set_environment(s->scene,env);
    if (r!=HENKA_SUCCESS) return r;
    s->camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,1.0f,0.1f,1000.0f);
    s->camera.pitch_radians=0.25f;
    r=henka_scene_set_camera(s->scene,&s->camera);
    if (r!=HENKA_SUCCESS) return r;
    s->track.ticks_per_second=60U; s->track.count=3U; s->track.loop_period=1200U;
    s->track.keys[0].curve=HENKA_SCENE_WEATHER_SMOOTH;
    s->track.keys[1].tick=300U; s->track.keys[1].curve=HENKA_SCENE_WEATHER_LINEAR;
    s->track.keys[1].state.clouds=henka_scene_cloud_default();
    s->track.keys[1].state.clouds.enabled=true; s->track.keys[1].state.clouds.coverage=0.95f;
    s->track.keys[1].state.precipitation.rain=1.0f;
    s->track.keys[1].state.precipitation.storm_strength=0.5f;
    s->track.keys[1].state.precipitation.storm_phase=4.3f;
    s->track.keys[1].state.aerial_perspective_density=0.005f;
    s->track.keys[2]=s->track.keys[1]; s->track.keys[2].tick=900U;
    s->track.keys[2].curve=HENKA_SCENE_WEATHER_SMOOTH;
    s->track.keys[2].state.precipitation.rain=0;
    s->track.keys[2].state.precipitation.snow=0.7f;
    s->track.keys[2].state.precipitation.storm_strength=0;
    s->track.keys[2].state.precipitation.rain_offset.y=8;
    s->track.keys[2].state.precipitation.snow_offset.y=4;
    s->track.keys[2].state.clouds.offset.x=6;
    r=henka_weather_player_seek(s->scene,&s->track,&s->player,0);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_ui_create(&s->ui);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_engine_set_scene(engine,s->scene);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_engine_set_ui_context(engine,s->ui);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED);
    if (r==HENKA_SUCCESS) report(s,"Paused. Select or author a key.",r);
    return r;
}
static bool button(weather_workbench* s,float y,float height,const char* id,const char* label)
{
    const float top=y-s->scroll;
    return top>=CONTENT_TOP && top+24.0f<=height-CONTENT_BOTTOM &&
        henka_ui_button(s->ui,id,(henka_ui_rect){10,top,PANEL_WIDTH-20,24},label);
}
static void label(weather_workbench* s,float y,float height,const char* value)
{
    const float top=y-s->scroll;
    if (top>=CONTENT_TOP && top+18<=height-CONTENT_BOTTOM) (void)henka_ui_label(s->ui,10,top,1,value);
}
static void timeline(weather_workbench* s,float y,float height)
{
    const float top = y - s->scroll;
    const henka_ui_rect bar = {10.0f,top,PANEL_WIDTH-20.0f,30.0f};
    const bool visible = top >= CONTENT_TOP && top + bar.height <= height - CONTENT_BOTTOM;
    const henka_vec2 pointer = henka_ui_get_mouse_position(s->ui);
    henka_ui_interaction_state interaction = {0};
    if (henka_ui_custom_interaction(s->ui,"weather_timeline_scrub",
            visible && henka_ui_rect_contains(bar,pointer),true,&interaction) != HENKA_SUCCESS ||
        !visible || s->track.count == 0U)
        return;
    const uint64_t last = weather_timeline_last_tick(
        s->track.keys[s->track.count-1U].tick,s->track.loop_period);
    if ((interaction.pressed || interaction.held || interaction.released) && isfinite(pointer.x))
    {
        const double fraction = fmax(0.0,fmin(1.0,((double)pointer.x-bar.x)/bar.width));
        const uint32_t step = (uint32_t)floor(fraction * WEATHER_TIMELINE_STEPS + 0.5);
        const uint64_t tick = weather_timeline_tick(last,step);
        if (interaction.pressed || tick != s->player.tick) seek(s,tick);
    }
    (void)henka_ui_overlay_rect(s->ui,bar,(henka_vec4){0.13f,0.17f,0.22f,1.0f});
    (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){bar.x+2.0f,top+14.0f,bar.width-4.0f,2.0f},
        (henka_vec4){0.39f,0.46f,0.54f,1.0f});
    for (size_t i=0U;i<s->track.count;++i)
    {
        const double fraction = last ? (double)s->track.keys[i].tick/(double)last : 0.0;
        const float x = bar.x+2.0f+(bar.width-4.0f)*(float)fraction;
        (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){x-1.0f,top+8.0f,2.0f,14.0f},
            (henka_vec4){0.82f,0.83f,0.85f,1.0f});
    }
    const double fraction = last ? fmin(1.0,(double)s->player.tick/(double)last) : 0.0;
    const float x = bar.x+2.0f+(bar.width-4.0f)*(float)fraction;
    (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){x-2.0f,top+2.0f,4.0f,26.0f},
        (henka_vec4){0.30f,0.72f,1.0f,1.0f});
}

static void weather_panel(henka_engine* engine,weather_workbench* s,float height)
{
    float y=CONTENT_TOP;
    char value[128];
    henka_scene_weather_state sample;
    label(s,y,height,"Drag playhead to seek"); y+=20;
    timeline(s,y,height); y+=36;
    if (button(s,y,height,"run",s->running ? "Pause" : "Play")) { s->running=!s->running; s->remainder_ticks=0; }
    y+=27;
    if (button(s,y,height,"start","Go to start")) seek(s,0);
    y+=27;
    if (button(s,y,height,"prev","Previous key")) adjacent_key(s,false);
    y+=27;
    if (button(s,y,height,"next","Next key")) adjacent_key(s,true);
    y+=27;
    if (button(s,y,height,"back","Back one second"))
        seek(s,s->player.tick>s->track.ticks_per_second ? s->player.tick-s->track.ticks_per_second : 0U);
    y+=27;
    if (button(s,y,height,"forward","Forward one second"))
    {
        pause(s); report(s,"Seek",henka_weather_player_advance(s->scene,&s->track,&s->player,s->track.ticks_per_second));
    }
    y+=27;
    if (button(s,y,height,"loop",s->track.loop_period ? "Loop: on" : "Loop: off")) toggle_loop(s);
    y+=27;
    if (button(s,y,height,"insert","Add / update key here")) edit(s,INSERT);
    y+=27;
    if (button(s,y,height,"erase","Remove key here")) edit(s,ERASE);
    y+=27;
    if (button(s,y,height,"rain","Cycle rain")) edit(s,RAIN);
    y+=27;
    if (button(s,y,height,"snow","Cycle snow")) edit(s,SNOW);
    y+=27;
    if (button(s,y,height,"storm","Cycle storm")) edit(s,STORM);
    y+=27;
    if (button(s,y,height,"cloud","Cycle cloud coverage")) edit(s,CLOUD);
    y+=27;
    if (button(s,y,height,"haze","Cycle atmospheric haze")) edit(s,HAZE);
    y+=27;
    if (button(s,y,height,"curve","Cycle outgoing interpolation")) edit(s,CURVE);
    y+=27;
    if (button(s,y,height,"phase","Advance authored weather phase")) edit(s,PHASE);
    y+=27;
    if (button(s,y,height,"undo","Undo / redo last edit")) undo(s);
    y+=27;
    if (button(s,y,height,"save","Save weather asset"))
        report(s,"Save",henka_weather_track_save(&s->track,henka_engine_get_user_data_base_path(engine),
            "weather/workbench.hwtk",s->bytes,sizeof(s->bytes)));
    y+=27;
    if (button(s,y,height,"load","Load weather asset"))
    {
        henka_result r=henka_weather_track_load(henka_engine_get_user_data_base_path(engine),
            "weather/workbench.hwtk",s->bytes,sizeof(s->bytes),&s->candidate,&s->scratch);
        if (r==HENKA_SUCCESS) publish_candidate(s,"Weather asset loaded");
        else report(s,"Load",r);
    }
    y+=30;
    (void)snprintf(value,sizeof(value),"Time %.3f s   Keys %zu",(double)s->player.tick/s->track.ticks_per_second,s->track.count);
    label(s,y,height,value); y+=20;
    if (henka_scene_get_weather(s->scene,&sample)==HENKA_SUCCESS)
    {
        (void)snprintf(value,sizeof(value),"Rain %.2f  Snow %.2f  Storm %.2f",
            (double)sample.precipitation.rain,(double)sample.precipitation.snow,(double)sample.precipitation.storm_strength);
        label(s,y,height,value); y+=20;
        (void)snprintf(value,sizeof(value),"Cloud %.2f  Haze %.4f",
            (double)sample.clouds.coverage,(double)sample.aerial_perspective_density);
        label(s,y,height,value); y+=20;
    }
}

static void clock_publish(weather_workbench* s,henka_celestial_clock candidate,int64_t step)
{
    const henka_result r=henka_celestial_clock_advance(s->scene,&candidate,step);
    if (r==HENKA_SUCCESS)
    {
        s->clock=candidate;
        s->clock_active=true;
        celestial_fields_format(&s->clock_draft,&s->clock);
    }
    report(s,"Celestial preview",r);
}

static void clock_apply_draft(weather_workbench* s,int64_t step)
{
    henka_celestial_clock candidate;
    const henka_result r=celestial_fields_parse(&s->clock_draft,&candidate);
    if (r==HENKA_SUCCESS) clock_publish(s,candidate,step);
    else report(s,"Invalid celestial fields",r);
}

static void lunar_diagram(weather_workbench* s,float y,float height,double fraction)
{
    const float top=y-s->scroll;
    const float center=PANEL_WIDTH*0.5f;
    const float radius=32.0f;
    if (top<CONTENT_TOP || top+64.0f>height-CONTENT_BOTTOM) return;
    /* A bounded diagram: at most 64 rectangles, no per-pixel drawing.
     * The bright limb points right; this is not the local sky orientation. */
    for (unsigned int i=0U;i<32U;++i)
    {
        celestial_preview_row row;
        const double py=((double)i+0.5)/16.0-1.0;
        if (!celestial_preview_lunar_row(py,fraction,&row)) return;
        const float left=center+radius*(float)row.left;
        const float right=center+radius*(float)row.right;
        const float lit=center+radius*(float)row.lit_left;
        const float line=top+2.0f*(float)i;
        if (right>left)
            (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){left,line,right-left,2.0f},
                (henka_vec4){0.23f,0.25f,0.30f,1.0f});
        if (right>lit)
            (void)henka_ui_overlay_rect(s->ui,(henka_ui_rect){lit,line,right-lit,2.0f},
                (henka_vec4){0.86f,0.89f,0.96f,1.0f});
    }
}

static void celestial_panel(henka_engine* engine,weather_workbench* s,float height)
{
    static const char* const names[CELESTIAL_FIELD_COUNT]={
        "UT Julian date (epoch)","Latitude (degrees)","Longitude (east positive)",
        "Peak sun intensity","Full moon intensity","Offset seconds (signed)"};
    static const char* const ids[CELESTIAL_FIELD_COUNT]={
        "clock_epoch","clock_lat","clock_lon","clock_sun","clock_moon","clock_offset"};
    float y=CONTENT_TOP;
    char value[128];
    for (size_t i=0U;i<CELESTIAL_FIELD_COUNT;++i)
    {
        label(s,y,height,names[i]); y+=20.0f;
        const float top=y-s->scroll;
        if (top>=CONTENT_TOP && top+24.0f<=height-CONTENT_BOTTOM)
        {
            bool changed=false;
            (void)henka_ui_text_field(s->ui,ids[i],(henka_ui_rect){10,top,PANEL_WIDTH-20,24},
                s->clock_draft.value[i],CELESTIAL_FIELD_CAPACITY,&changed);
        }
        y+=27.0f;
    }
    if (button(s,y,height,"clock_apply","Apply celestial preview")) clock_apply_draft(s,0);
    y+=27.0f;
    if (button(s,y,height,"clock_revert","Revert draft fields"))
    {
        celestial_fields_format(&s->clock_draft,&s->clock);
        report(s,"Draft reverted",HENKA_SUCCESS);
    }
    y+=27.0f;
    if (button(s,y,height,"clock_hour_back","Apply and step back 1 hour")) clock_apply_draft(s,-3600);
    y+=27.0f;
    if (button(s,y,height,"clock_hour_forward","Apply and step forward 1 hour")) clock_apply_draft(s,3600);
    y+=27.0f;
    if (button(s,y,height,"clock_day_back","Apply and step back 1 day")) clock_apply_draft(s,-86400);
    y+=27.0f;
    if (button(s,y,height,"clock_day_forward","Apply and step forward 1 day")) clock_apply_draft(s,86400);
    y+=27.0f;
    if (button(s,y,height,"clock_save","Save applied celestial asset"))
        report(s,"Save celestial asset",s->clock_active ?
            henka_celestial_asset_save(&s->clock,henka_engine_get_user_data_base_path(engine),
                "weather/workbench.hclk") : HENKA_ERROR_INVALID_STATE);
    y+=27.0f;
    if (button(s,y,height,"clock_load","Load and preview celestial asset"))
    {
        henka_celestial_clock candidate;
        const henka_result r=henka_celestial_asset_load(henka_engine_get_user_data_base_path(engine),
            "weather/workbench.hclk",&candidate);
        if (r==HENKA_SUCCESS) clock_publish(s,candidate,0);
        else report(s,"Load celestial asset",r);
    }
    y+=27.0f;
    label(s,y,height,s->clock_active ? "Astronomical preview applied" : "Artistic sky; apply draft to switch");
    y+=20.0f;
    if (s->clock_active)
    {
        henka_celestial_sample sample;
        if (henka_celestial_clock_sample(&s->clock,s->clock.offset_seconds,&sample)==HENKA_SUCCESS)
        {
            (void)snprintf(value,sizeof(value),"Moon illuminated %.1f%%",(double)sample.moon.illuminated_fraction*100.0);
            label(s,y,height,value); y+=20.0f;
            lunar_diagram(s,y,height,(double)sample.moon.illuminated_fraction); y+=68.0f;
            label(s,y,height,"Phase diagram (bright limb right)"); y+=20.0f;
            const double radians=0.017453292519943295769;
            const double sun_alt=asin(fmax(-1.0,fmin(1.0,-(double)sample.sun.direction.y)))/radians;
            const double moon_alt=asin(fmax(-1.0,fmin(1.0,-(double)sample.moon.direction.y)))/radians;
            (void)snprintf(value,sizeof(value),"Sun %.1f / Moon %.1f deg elevation",sun_alt,moon_alt);
            label(s,y,height,value); y+=20.0f;
            henka_star_frame frame;
            const double jd=s->clock.epoch_julian_date+(double)s->clock.offset_seconds/86400.0;
            if (henka_star_frame_evaluate(jd,s->clock.latitude_degrees,s->clock.longitude_degrees,&frame)==HENKA_SUCCESS)
            {
                (void)snprintf(value,sizeof(value),"Local mean sidereal time %.4f h",frame.sidereal_degrees/15.0);
                label(s,y,height,value); y+=20.0f;
                const double pole_alt=asin(fmax(-1.0,fmin(1.0,(double)frame.equatorial_z.y)))/radians;
                (void)snprintf(value,sizeof(value),"North celestial pole %.1f deg",pole_alt);
                label(s,y,height,value);
            }
        }
    }
}

static void panel(henka_engine* engine,weather_workbench* s,float height)
{
    (void)henka_ui_panel(s->ui,(henka_ui_rect){0,0,PANEL_WIDTH,height},"Sky and weather authoring");
    if (henka_ui_selectable(s->ui,"weather_tab",(henka_ui_rect){10,38,132,28},"Weather",!s->celestial_tab)
        && s->celestial_tab) { s->celestial_tab=false; s->scroll=0; }
    if (henka_ui_selectable(s->ui,"celestial_tab",(henka_ui_rect){148,38,132,28},"Celestial",s->celestial_tab)
        && !s->celestial_tab) { s->celestial_tab=true; s->scroll=0; }
    if (s->celestial_tab) celestial_panel(engine,s,height);
    else weather_panel(engine,s,height);
    (void)henka_ui_status_chip(s->ui,(henka_ui_rect){10,height-50,PANEL_WIDTH-20,24},s->status,s->warning);
    (void)henka_ui_label(s->ui,10,height-20,1,"Wheel over panel to scroll");
}
static void update(henka_engine* engine,double elapsed,void* data)
{
    weather_workbench* s=data;
    henka_ui_frame_desc ui={0};
    henka_vec2 mouse,logical,wheel;
    henka_viewport viewport;
    int width,height,window_width,window_height,panel_pixels;
    if (henka_engine_get_framebuffer_size(engine,&width,&height)!=HENKA_SUCCESS ||
        henka_engine_get_window_size(engine,&window_width,&window_height)!=HENKA_SUCCESS ||
        width<=0 || height<=0 || window_width<=0 || window_height<=0) return;
    mouse=henka_input_get_mouse_position(engine);
    ui.framebuffer_width=width; ui.framebuffer_height=height;
    ui.mouse_position=(henka_vec2){(float)((double)mouse.x*width/window_width),
        (float)((double)mouse.y*height/window_height)};
    ui.mouse_left_down=henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.mouse_left_pressed=henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.mouse_left_released=henka_input_was_mouse_button_released(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.text_backspace_pressed=henka_input_was_key_pressed(engine,HENKA_KEY_BACKSPACE);
    ui.text_input=henka_input_get_text_input(engine);
    ui.text_input_size=henka_input_get_text_input_size(engine);
    if (henka_ui_begin_frame(s->ui,&ui)!=HENKA_SUCCESS) return;
    if (henka_ui_framebuffer_to_logical(s->ui,(henka_vec2){(float)width,(float)height},&logical)!=HENKA_SUCCESS ||
        logical.x<=PANEL_WIDTH+40 || logical.y<160)
    { (void)henka_ui_end_frame(s->ui); return; }
    panel_pixels=(int)ceil((double)PANEL_WIDTH*width/logical.x);
    if (panel_pixels>=width-16) { (void)henka_ui_end_frame(s->ui); return; }
    viewport=(henka_viewport){panel_pixels,0,width-panel_pixels,height};
    (void)henka_engine_set_scene_viewport(engine,viewport);
    {
        float aspect=(float)viewport.width/(float)viewport.height;
        if (aspect!=s->camera.aspect_ratio)
        {
            henka_camera candidate=s->camera;
            henka_camera_set_aspect_ratio(&candidate,aspect);
            if (henka_scene_set_camera(s->scene,&candidate)==HENKA_SUCCESS) s->camera=candidate;
        }
    }
    wheel=henka_input_get_mouse_wheel_delta(engine);
    const double content=s->celestial_tab ? CELESTIAL_CONTENT : WEATHER_CONTENT;
    if (ui.mouse_position.x>=0 && ui.mouse_position.x<(float)panel_pixels && isfinite(wheel.y))
        s->scroll=(float)fmax(0.0,fmin(fmax(0.0,content-logical.y),(double)s->scroll-36.0*wheel.y));
    else s->scroll=(float)fmin(s->scroll,fmax(0.0,content-logical.y));
    panel(engine,s,logical.y);
    (void)henka_ui_end_frame(s->ui);
    if (s->running && isfinite(elapsed) && elapsed>0.0)
    {
        /* Explicit wall-to-tick conversion for preview only; bounded to a
         * quarter second of elapsed time, never an unbounded catch-up loop. */
        double pending=s->remainder_ticks+fmin(elapsed,0.25)*s->track.ticks_per_second;
        uint64_t ticks=(uint64_t)floor(pending);
        if (ticks)
        {
            henka_result r=henka_weather_player_advance(s->scene,&s->track,&s->player,ticks);
            if (r!=HENKA_SUCCESS) { pause(s); report(s,"Playback paused",r); }
            else
            {
                s->remainder_ticks=pending-(double)ticks;
                if (!s->track.loop_period && s->player.tick==s->track.keys[s->track.count-1U].tick) pause(s);
            }
        }
        else s->remainder_ticks=pending;
    }
}
int main(void)
{
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    henka_result r;
    config.application_name="Henka Weather Workbench";
    config.window_width=1200; config.window_height=840; config.enable_vsync=true;
    config.on_initialize=setup; config.on_update=update; config.user_data=&state;
    r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (engine)
    {
        (void)henka_engine_set_ui_context(engine,NULL);
        (void)henka_engine_set_scene(engine,NULL);
    }
    if (state.ui) henka_ui_destroy(state.ui);
    if (state.scene) henka_scene_destroy(state.scene);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Weather workbench: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS ? 0 : 1;
}
