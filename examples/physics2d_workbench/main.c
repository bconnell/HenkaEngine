#include <henka/engine.h>
#include <henka/input.h>
#include <henka/physics2d_tools.h>
#include <henka/sprite2d_renderer.h>
#include <henka/ui.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define WORKBENCH_LINES HENKA_WORLD2D_DEBUG_MAX_LINES
#define WORKBENCH_PANEL_CONTENT_HEIGHT 1060.0
typedef struct workbench {
    henka_world2d world,scratch;
    henka_world2d_config config;
    henka_camera camera;
    henka_ui_context* ui;
    henka_texture* white;
    henka_sprite2d_texture_binding binding;
    henka_world2d_debug_line lines[WORKBENCH_LINES];
    henka_sprite2d_item items[WORKBENCH_LINES];
    henka_sprite2d_draw draws[WORKBENCH_LINES];
    henka_sprite2d_batch batches[WORKBENCH_LINES];
    unsigned char undo[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES],redo[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES];
    unsigned char pending[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES],file_bytes[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES];
    size_t undo_size,redo_size;
    uint64_t selected,anchor,next_body,next_joint;
    double accumulator;
    float panel_scroll;
    bool running,warning;
    char status[128];
} workbench;
static workbench state;
static void report(workbench* s,const char* message,henka_result result)
{
    s->warning=result!=HENKA_SUCCESS;
    if (s->warning) (void)snprintf(s->status,sizeof(s->status),"%s: %s",message,henka_result_to_string(result));
    else (void)snprintf(s->status,sizeof(s->status),"%s",message);
}
static henka_world2d_body* find_body(workbench* s,uint64_t id)
{
    for (size_t i=0U;i<s->world.body_count;++i)
        if (s->world.bodies[i].id==id) return &s->world.bodies[i];
    return NULL;
}
static void fix_selection(workbench* s)
{
    if (!find_body(s,s->selected)) s->selected=0;
    if (!find_body(s,s->anchor)) s->anchor=0;
    for (size_t i=0U;i<s->world.body_count;++i)
        if (s->world.bodies[i].id>=s->next_body)
            s->next_body=s->world.bodies[i].id==UINT64_MAX ? UINT64_MAX : s->world.bodies[i].id+1U;
    for (size_t i=0U;i<s->world.joint_count;++i)
        if (s->world.joints[i].id>=s->next_joint)
            s->next_joint=s->world.joints[i].id==UINT64_MAX ? UINT64_MAX : s->world.joints[i].id+1U;
}
static henka_result capture(workbench* s,size_t* size)
{
    return henka_world2d_checkpoint_encode(&s->world,&s->config,s->pending,sizeof(s->pending),size);
}
static void commit_history(workbench* s,size_t size)
{
    memcpy(s->undo,s->pending,size); s->undo_size=size; s->redo_size=0U;
}
static void edit(workbench* s,const henka_world2d_edit* edits,size_t count,const char* message)
{
    size_t size=0U;
    henka_result r=capture(s,&size);
    if (r==HENKA_SUCCESS) r=henka_world2d_apply_edits(&s->world,&s->scratch,&s->config,edits,count);
    if (r==HENKA_SUCCESS)
    {
        commit_history(s,size); s->running=false; s->accumulator=0; fix_selection(s);
    }
    report(s,message,r);
}
static void history(workbench* s,bool redo)
{
    size_t size=0U;
    size_t source_size=redo ? s->redo_size : s->undo_size;
    unsigned char* source=redo ? s->redo : s->undo;
    unsigned char* destination=redo ? s->undo : s->redo;
    henka_result r;
    if (!source_size) { report(s,"No history entry",HENKA_ERROR_INVALID_STATE); return; }
    r=capture(s,&size);
    if (r==HENKA_SUCCESS) r=henka_world2d_checkpoint_decode(source,source_size,&s->world,&s->scratch,&s->config);
    if (r==HENKA_SUCCESS)
    {
        memcpy(destination,s->pending,size);
        if (redo) { s->undo_size=size; s->redo_size=0; }
        else { s->redo_size=size; s->undo_size=0; }
        s->running=false; s->accumulator=0; fix_selection(s);
    }
    report(s,redo ? "Redo" : "Undo",r);
}
static henka_world2d_body make_body(uint64_t id,henka_vec2 position)
{
    henka_world2d_body b={0};
    b.id=id; b.position=position; b.shape.kind=HENKA_WORLD2D_CIRCLE; b.shape.radius=0.5f;
    b.inverse_mass=b.inverse_inertia=1; b.layer=b.mask=1; b.gravity_scale=1; b.friction=0.5f;
    return b;
}
static bool calculate_mass(henka_world2d_body* b)
{
    henka_world2d_mass_properties m;
    if (henka_world2d_shape_mass(&b->shape,1,&m)!=HENKA_SUCCESS) return false;
    b->inverse_mass=(float)(1.0/m.mass); b->inverse_inertia=(float)(1.0/m.inertia_origin);
    return b->inverse_mass>=0.0001f && b->inverse_mass<=10000.0f && b->inverse_inertia<=10000.0f;
}
static void add_body(workbench* s,bool box)
{
    henka_world2d_edit e={0};
    if (!s->next_body || s->next_body==UINT64_MAX)
    { report(s,"Body ID budget exhausted",HENKA_ERROR_LIMIT); return; }
    e.kind=HENKA_WORLD2D_BODY_UPSERT; e.id=s->next_body;
    e.value.body=make_body(e.id,(henka_vec2){s->camera.position.x,s->camera.position.y+2});
    if ((box && henka_world2d_box((henka_vec2){0.6f,0.4f},&e.value.body.shape)!=HENKA_SUCCESS) ||
        !calculate_mass(&e.value.body)) { report(s,"Shape mass",HENKA_ERROR_INVALID_ARGUMENT); return; }
    edit(s,&e,1,box ? "Box added" : "Circle added");
    if (!s->warning) s->selected=e.id;
}
static void update_body(workbench* s,henka_world2d_body value,const char* label)
{
    henka_world2d_edit e={0};
    e.kind=HENKA_WORLD2D_BODY_UPSERT; e.id=value.id; e.value.body=value;
    edit(s,&e,1,label);
}
static void remove_selected(workbench* s)
{
    henka_world2d_edit edits[1U+HENKA_WORLD2D_MAX_JOINTS]={0};
    size_t n=1U;
    if (!find_body(s,s->selected)) { report(s,"Select a body first",HENKA_ERROR_INVALID_STATE); return; }
    edits[0].kind=HENKA_WORLD2D_BODY_ERASE; edits[0].id=s->selected;
    for (size_t i=0U;i<s->world.joint_count;++i)
    {
        const henka_world2d_joint* j=&s->world.joints[i];
        if (j->first_id==s->selected || j->second_id==s->selected)
        { edits[n].kind=HENKA_WORLD2D_JOINT_ERASE; edits[n++].id=j->id; }
    }
    edit(s,edits,n,"Body and its joints deleted");
}
static void remove_linked_joint(workbench* s)
{
    for (size_t i=s->world.joint_count;i>0U;--i)
    {
        const henka_world2d_joint* joint=&s->world.joints[i-1U];
        if (joint->first_id==s->selected || joint->second_id==s->selected)
        {
            henka_world2d_edit e={0};
            e.kind=HENKA_WORLD2D_JOINT_ERASE; e.id=joint->id;
            edit(s,&e,1,"Newest linked joint deleted");
            return;
        }
    }
    report(s,"Selected body has no joint",HENKA_ERROR_INVALID_STATE);
}
static void toggle_warm_start(workbench* s)
{
    size_t size=0U;
    henka_result r=capture(s,&size);
    if (r==HENKA_SUCCESS) r=henka_world2d_set_warm_start(&s->world,!s->world.warm_enabled);
    if (r==HENKA_SUCCESS)
    {
        commit_history(s,size); s->running=false; s->accumulator=0;
    }
    report(s,s->world.warm_enabled ? "Warm start enabled" : "Warm start disabled",r);
}
static void cycle_material(workbench* s,bool restitution)
{
    henka_world2d_body* body=find_body(s,s->selected);
    if (!body) { report(s,"Select a body first",HENKA_ERROR_INVALID_STATE); return; }
    henka_world2d_body next=*body;
    float* value=restitution ? &next.restitution : &next.friction;
    *value=*value>=0.999f ? 0.0f : fminf(1.0f,*value+0.25f);
    next.asleep=false; next.quiet_ticks=0U;
    update_body(s,next,restitution ? "Restitution changed" : "Friction changed");
}
static void add_joint(workbench* s,henka_world2d_joint_kind kind)
{
    henka_world2d_body* a=find_body(s,s->anchor),*b=find_body(s,s->selected);
    henka_world2d_edit e={0};
    henka_world2d_joint* j=&e.value.joint;
    double dx,dy,cosine,sine;
    if (!a || !b || a==b || s->next_joint==UINT64_MAX)
    { report(s,"Mark an anchor, then select another body",HENKA_ERROR_INVALID_STATE); return; }
    e.kind=HENKA_WORLD2D_JOINT_UPSERT; e.id=s->next_joint;
    j->id=e.id; j->first_id=a->id; j->second_id=b->id; j->kind=kind;
    dx=(double)a->position.x-b->position.x; dy=(double)a->position.y-b->position.y;
    if (kind==HENKA_WORLD2D_DISTANCE)
        j->min_distance=j->max_distance=(float)hypot(dx,dy);
    else
    {
        cosine=cos(b->angle); sine=sin(b->angle);
        j->second_anchor=(henka_vec2){(float)(cosine*dx+sine*dy),(float)(-sine*dx+cosine*dy)};
        j->reference_angle=(float)remainder((double)b->angle-a->angle,6.28318530717958647692);
        if (kind==HENKA_WORLD2D_PRISMATIC)
        { j->local_axis=(henka_vec2){1,0}; j->min_distance=-2; j->max_distance=2; }
        if (kind==HENKA_WORLD2D_REVOLUTE)
        { j->angle_limit=true; j->min_angle=-1.0f; j->max_angle=1.0f; }
    }
    edit(s,&e,1,"Joint added");
}
static henka_result setup(henka_engine* engine,void* data)
{
    workbench* s=data;
    const unsigned char pixels[4]={255,255,255,255};
    henka_texture_descriptor td=henka_texture_descriptor_default_data();
    henka_result r;
    s->config=(henka_world2d_config){{0,-10},1.0f/120.0f,0.5f,0.01f,0.01f,2,16,60};
    s->camera=henka_camera_create_orthographic(12,1,0.1f,100);
    s->camera.position.z=10;
    r=henka_camera2d_configure(&s->camera,(henka_camera2d_viewport){1,1},(henka_vec2){0,0},12);
    if (r!=HENKA_SUCCESS) return r;
    s->next_body=4; s->next_joint=1; s->world.body_count=3;
    s->world.bodies[0]=make_body(1,(henka_vec2){0,-3});
    s->world.bodies[0].inverse_mass=s->world.bodies[0].inverse_inertia=0;
    r=henka_world2d_box((henka_vec2){8,0.25f},&s->world.bodies[0].shape);
    if (r!=HENKA_SUCCESS) return r;
    s->world.bodies[1]=make_body(2,(henka_vec2){-1,0});
    s->world.bodies[2]=make_body(3,(henka_vec2){1,1});
    r=henka_world2d_box((henka_vec2){0.6f,0.4f},&s->world.bodies[2].shape);
    if (r!=HENKA_SUCCESS || !calculate_mass(&s->world.bodies[1]) || !calculate_mass(&s->world.bodies[2]))
        return HENKA_ERROR_INVALID_ARGUMENT;
    td.min_filter=td.mag_filter=HENKA_TEXTURE_FILTER_NEAREST; td.vertical_flip=false;
    r=henka_texture_create_from_rgba8_with_descriptor(engine,1,1,pixels,&td,&s->white);
    if (r!=HENKA_SUCCESS) return r;
    s->binding=(henka_sprite2d_texture_binding){1,s->white};
    r=henka_ui_create(&s->ui);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_engine_set_ui_context(engine,s->ui);
    if (r!=HENKA_SUCCESS) return r;
    report(s,"Paused. Click a body to select.",HENKA_SUCCESS);
    return henka_world2d_validate(&s->world,&s->config);
}
static void single_step(workbench* s)
{
    henka_result r=henka_world2d_step(&s->world,&s->scratch,&s->config);
    if (r!=HENKA_SUCCESS) { s->running=false; s->accumulator=0; report(s,"Simulation paused",r); }
}
static bool button(workbench* s,float y,float height,const char* id,const char* label)
{
    float top=y-s->panel_scroll;
    if (top<40.0f || top+24.0f>height-28.0f) return false;
    return henka_ui_button(s->ui,id,(henka_ui_rect){10,top,240,24},label);
}
static void panel_label(workbench* s,float y,float height,const char* text,henka_ui_semantic_color color)
{
    float top=y-s->panel_scroll;
    if (top>=40.0f && top+18.0f<=height-28.0f)
        (void)henka_ui_label_colored(s->ui,10,top,1,text,color);
}
static void change_kinematic_velocity(workbench* s,float x,float y,float angular,bool stop)
{
    henka_world2d_body* body=find_body(s,s->selected);
    if (!body || !body->kinematic) {report(s,"Select a kinematic body",HENKA_ERROR_INVALID_STATE);return;}
    henka_world2d_body next=*body;
    next.velocity=stop?(henka_vec2){0,0}:(henka_vec2){next.velocity.x+x,next.velocity.y+y};
    next.angular_velocity=stop?0:next.angular_velocity+angular;
    update_body(s,next,"Prescribed velocity changed");
}

static void save_initial_world(henka_engine* engine,workbench* s)
{
    /* Export an initial configuration, not live checkpoint history. The
     * existing checkpoint writer is the only file serialization authority. */
    s->scratch=s->world;
    s->scratch.tick=0;s->scratch.contact_count=0;s->scratch.event_count=0;
    s->scratch.warm_count=0;s->scratch.warm_dt=0;
    for (size_t i=0;i<s->scratch.body_count;++i)
    {
        henka_world2d_body* b=&s->scratch.bodies[i];
        b->asleep=false;b->quiet_ticks=0;b->force=(henka_vec2){0,0};b->torque=0;
    }
    report(s,"Export initial world",henka_world2d_checkpoint_save_file(&s->scratch,&s->config,
        henka_engine_get_user_data_base_path(engine),"physics2d/initial.h2pw",s->file_bytes,sizeof(s->file_bytes)));
}

static void panel(henka_engine* engine,workbench* s,float height)
{
    char value[96];
    float y=46.0f;
    (void)henka_ui_panel(s->ui,(henka_ui_rect){0,0,260,height},"2D Physics Workbench");
    if (button(s,y,height,"run",s->running ? "Pause" : "Run")) { s->running=!s->running; s->accumulator=0; }
    y+=27;
    if (button(s,y,height,"step","Single step")) { s->running=false; s->accumulator=0; single_step(s); }
    y+=27;
    if (button(s,y,height,"circle","Add circle")) add_body(s,false);
    y+=27;
    if (button(s,y,height,"box","Add box")) add_body(s,true);
    y+=27;
    if (button(s,y,height,"remove","Delete body + joints")) remove_selected(s);
    y+=27;
    if (button(s,y,height,"motion","Cycle dynamic / static / kinematic"))
    {
        henka_world2d_body* body=find_body(s,s->selected);
        if (body)
        {
            henka_world2d_body next=*body;
            if (next.inverse_mass)
            {
                next.inverse_mass=next.inverse_inertia=0; next.velocity=(henka_vec2){0,0};
                next.angular_velocity=next.torque=0; next.force=(henka_vec2){0,0}; next.asleep=false; next.quiet_ticks=0;
                update_body(s,next,"Static body");
            }
            else if (!next.kinematic)
            {
                next.one_way=false;next.kinematic=true;
                update_body(s,next,"Kinematic body");
            }
            else
            {
                next.kinematic=false;next.velocity=(henka_vec2){0,0};next.angular_velocity=0;
                if (calculate_mass(&next)) update_body(s,next,"Dynamic body");
                else report(s,"Mass outside solver range",HENKA_ERROR_LIMIT);
            }
        }
    }
    y+=27;
    if (button(s,y,height,"trigger","Toggle trigger"))
    {
        henka_world2d_body* body=find_body(s,s->selected);
        if (body) { henka_world2d_body next=*body; next.trigger=!next.trigger; update_body(s,next,"Trigger changed"); }
    }
    y+=27;
    if (button(s,y,height,"one_way","Toggle static top-only platform"))
    {
        henka_world2d_body* body=find_body(s,s->selected);
        if (body)
        {
            henka_world2d_body next=*body;next.one_way=!next.one_way;
            update_body(s,next,"One-way surface changed");
        }
    }
    y+=27;
    if (button(s,y,height,"velocity_x_plus","Kinematic velocity X +2")) change_kinematic_velocity(s,2,0,0,false);
    y+=27;
    if (button(s,y,height,"velocity_x_minus","Kinematic velocity X -2")) change_kinematic_velocity(s,-2,0,0,false);
    y+=27;
    if (button(s,y,height,"velocity_y_plus","Kinematic velocity Y +2")) change_kinematic_velocity(s,0,2,0,false);
    y+=27;
    if (button(s,y,height,"velocity_y_minus","Kinematic velocity Y -2")) change_kinematic_velocity(s,0,-2,0,false);
    y+=27;
    if (button(s,y,height,"angular_plus","Kinematic angular rate +0.5")) change_kinematic_velocity(s,0,0,0.5f,false);
    y+=27;
    if (button(s,y,height,"angular_minus","Kinematic angular rate -0.5")) change_kinematic_velocity(s,0,0,-0.5f,false);
    y+=27;
    if (button(s,y,height,"velocity_stop","Stop kinematic movement")) change_kinematic_velocity(s,0,0,0,true);
    y+=27;
    if (button(s,y,height,"anchor","Mark selected as joint anchor")) s->anchor=s->selected;
    y+=27;
    if (button(s,y,height,"distance","Add distance joint")) add_joint(s,HENKA_WORLD2D_DISTANCE);
    y+=27;
    if (button(s,y,height,"hinge","Add hinge joint")) add_joint(s,HENKA_WORLD2D_REVOLUTE);
    y+=27;
    if (button(s,y,height,"weld","Add weld joint")) add_joint(s,HENKA_WORLD2D_WELD);
    y+=27;
    if (button(s,y,height,"slider","Add slider joint")) add_joint(s,HENKA_WORLD2D_PRISMATIC);
    y+=27;
    if (button(s,y,height,"remove_joint","Delete newest linked joint")) remove_linked_joint(s);
    y+=27;
    if (button(s,y,height,"warm",s->world.warm_enabled ? "Warm start: on" : "Warm start: off")) toggle_warm_start(s);
    y+=27;
    if (button(s,y,height,"friction","Cycle selected friction")) cycle_material(s,false);
    y+=27;
    if (button(s,y,height,"restitution","Cycle selected restitution")) cycle_material(s,true);
    y+=27;
    if (button(s,y,height,"undo","Undo edit")) history(s,false);
    y+=27;
    if (button(s,y,height,"redo","Redo edit")) history(s,true);
    y+=27;
    if (button(s,y,height,"save","Save checkpoint"))
        report(s,"Save checkpoint",henka_world2d_checkpoint_save_file(&s->world,&s->config,
            henka_engine_get_user_data_base_path(engine),"physics2d/workbench.h2pw",s->file_bytes,sizeof(s->file_bytes)));
    y+=27;
    if (button(s,y,height,"load","Load checkpoint"))
    {
        size_t size;
        henka_result r=capture(s,&size);
        if (r==HENKA_SUCCESS) r=henka_world2d_checkpoint_load_file(henka_engine_get_user_data_base_path(engine),
            "physics2d/workbench.h2pw",s->file_bytes,sizeof(s->file_bytes),&s->world,&s->scratch,&s->config);
        if (r==HENKA_SUCCESS)
        { commit_history(s,size); s->running=false; s->accumulator=0; fix_selection(s); }
        report(s,"Load checkpoint",r);
    }
    y+=27;
    if (button(s,y,height,"export_initial","Export initial physics world")) save_initial_world(engine,s);
    y+=30;
    (void)snprintf(value,sizeof(value),"Bodies %zu / %u   Joints %zu",s->world.body_count,
        (unsigned int)HENKA_WORLD2D_MAX_BODIES,s->world.joint_count);
    panel_label(s,y,height,value,HENKA_UI_COLOR_NORMAL); y+=19;
    (void)snprintf(value,sizeof(value),"Selected %llu  Anchor %llu",(unsigned long long)s->selected,(unsigned long long)s->anchor);
    panel_label(s,y,height,value,HENKA_UI_COLOR_NORMAL); y+=19;
    {
        const henka_world2d_body* body=find_body(s,s->selected);
        if (body) (void)snprintf(value,sizeof(value),"Friction %.2f  Bounce %.2f",(double)body->friction,(double)body->restitution);
        else (void)snprintf(value,sizeof(value),"No body selected");
        panel_label(s,y,height,value,HENKA_UI_COLOR_NORMAL); y+=19;
        if (body)
        {
            (void)snprintf(value,sizeof(value),"%s%s v %.2f %.2f w %.2f",
                body->one_way?"One-way":body->kinematic?"Kinematic":body->inverse_mass>0?"Dynamic":"Static",
                body->trigger?" trigger":"",(double)body->velocity.x,(double)body->velocity.y,(double)body->angular_velocity);
            panel_label(s,y,height,value,HENKA_UI_COLOR_NORMAL);y+=19;
        }
    }
    panel_label(s,y,height,"Left: select   Right: move",HENKA_UI_COLOR_NORMAL); y+=19;
    panel_label(s,y,height,"Wheel: zoom   W/A/S/D: pan",HENKA_UI_COLOR_NORMAL); y+=19;
    panel_label(s,y,height,"E: push selected   Q: torque",HENKA_UI_COLOR_NORMAL); y+=22;
    panel_label(s,y,height,s->status,s->warning ? HENKA_UI_COLOR_WARNING : HENKA_UI_COLOR_NORMAL);
    (void)henka_ui_label(s->ui,10,height-20.0f,1,"Wheel over panel to scroll");
}
static void update(henka_engine* engine,double elapsed,void* data)
{
    workbench* s=data;
    henka_ui_frame_desc ui={0};
    henka_viewport viewport;
    henka_camera2d_viewport size;
    henka_vec2 mouse,logical,local,point,wheel;
    henka_sprite2d_submission frame={0};
    henka_world2d_debug_config debug={HENKA_WORLD2D_DEBUG_ALL,24,0.1f,0.25f};
    henka_world2d_overlay_config overlay={1,1000,0.02f,0,100,0,false};
    size_t lines=0U,items=0U;
    int width,height,window_width,window_height,panel_pixels;
    henka_result r;
    if (henka_engine_get_framebuffer_size(engine,&width,&height)!=HENKA_SUCCESS ||
        henka_engine_get_window_size(engine,&window_width,&window_height)!=HENKA_SUCCESS ||
        width<300 || height<100 || window_width<=0 || window_height<=0) return;
    mouse=henka_input_get_mouse_position(engine);
    mouse=(henka_vec2){(float)((double)mouse.x*width/window_width),(float)((double)mouse.y*height/window_height)};
    ui.framebuffer_width=width; ui.framebuffer_height=height; ui.mouse_position=mouse;
    ui.mouse_left_down=henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.mouse_left_pressed=henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT);
    ui.mouse_left_released=henka_input_was_mouse_button_released(engine,HENKA_MOUSE_BUTTON_LEFT);
    if (henka_ui_begin_frame(s->ui,&ui)!=HENKA_SUCCESS) return;
    if (henka_ui_framebuffer_to_logical(s->ui,(henka_vec2){(float)width,(float)height},&logical)!=HENKA_SUCCESS ||
        logical.x<=280.0f || logical.y<100.0f)
    { (void)henka_ui_end_frame(s->ui); return; }
    panel_pixels=(int)ceil(260.0*width/logical.x);
    if (panel_pixels>=width-16) { (void)henka_ui_end_frame(s->ui); return; }
    viewport=(henka_viewport){panel_pixels,0,width-panel_pixels,height};
    size=(henka_camera2d_viewport){viewport.width,viewport.height};
    r=henka_engine_set_scene_viewport(engine,viewport);
    if (r==HENKA_SUCCESS) r=henka_camera2d_resize(&s->camera,size);
    if (r!=HENKA_SUCCESS)
    { report(s,"Viewport",r); (void)henka_ui_end_frame(s->ui); return; }
    /* The viewport owns its own input rectangle. UI clicks cannot edit
     * bodies, and authoring always pauses the simulation. */
    local=(henka_vec2){mouse.x-(float)panel_pixels,mouse.y};
    if (local.x>=0 && local.x<(float)size.width && local.y>=0 && local.y<(float)size.height &&
        henka_camera2d_screen_to_world(&s->camera,size,local,&point)==HENKA_SUCCESS)
    {
        if (ui.mouse_left_pressed)
        {
            uint64_t ids[HENKA_WORLD2D_MAX_BODIES]; size_t count;
            if (henka_world2d_pick(&s->world,point,UINT32_MAX,true,ids,HENKA_WORLD2D_MAX_BODIES,&count)==HENKA_SUCCESS)
                s->selected=count ? ids[0] : 0;
        }
        if (henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_RIGHT))
        {
            henka_world2d_body* body=find_body(s,s->selected);
            if (body)
            {
                henka_world2d_body next=*body; next.position=point; next.asleep=false; next.quiet_ticks=0;
                update_body(s,next,"Body moved");
            }
        }
        wheel=henka_input_get_mouse_wheel_delta(engine);
        if (wheel.y!=0)
            (void)henka_camera2d_zoom_at(&s->camera,size,local,(float)exp(-0.12*fmax(-5.0,fmin(5.0,wheel.y))),2,100);
    }
    {
        henka_vec2 pan={0,0};
        if (henka_input_is_key_down(engine,HENKA_KEY_A)) pan.x=5;
        if (henka_input_is_key_down(engine,HENKA_KEY_D)) pan.x=-5;
        if (henka_input_is_key_down(engine,HENKA_KEY_W)) pan.y=5;
        if (henka_input_is_key_down(engine,HENKA_KEY_S)) pan.y=-5;
        (void)henka_camera2d_pan(&s->camera,size,pan);
        if (henka_input_was_key_pressed(engine,HENKA_KEY_E) && s->selected)
            report(s,"Impulse",henka_world2d_add_impulse(&s->world,s->selected,(henka_vec2){3,2},(henka_vec2){0,0}));
        if (henka_input_was_key_pressed(engine,HENKA_KEY_Q) && s->selected)
            report(s,"Angular impulse",henka_world2d_add_angular_impulse(&s->world,s->selected,1));
    }
    if (mouse.x>=0.0f && mouse.x<(float)panel_pixels)
    {
        wheel=henka_input_get_mouse_wheel_delta(engine);
        if (isfinite(wheel.y))
            s->panel_scroll=(float)fmax(0.0,fmin(fmax(0.0,WORKBENCH_PANEL_CONTENT_HEIGHT-logical.y),
                (double)s->panel_scroll-30.0*wheel.y));
    }
    else s->panel_scroll=(float)fmin(s->panel_scroll,fmax(0.0,WORKBENCH_PANEL_CONTENT_HEIGHT-logical.y));
    panel(engine,s,logical.y);
    (void)henka_ui_end_frame(s->ui);
    if (s->running)
    {
        s->accumulator+=isfinite(elapsed) ? fmax(0.0,fmin(elapsed,0.25)) : 0.0;
        for (unsigned int i=0U;i<8U && s->running && s->accumulator>=s->config.dt;++i)
        { s->accumulator-=s->config.dt; single_step(s); }
        if (s->accumulator>=s->config.dt) s->accumulator=fmod(s->accumulator,s->config.dt);
    }
    overlay.thickness=(float)fmax(0.0001,2.0*s->camera.orthographic_height/size.height);
    r=henka_world2d_debug_collect(&s->world,&s->config,&debug,s->lines,WORKBENCH_LINES,&lines);
    if (r==HENKA_SUCCESS)
    {
        henka_world2d_body* body=find_body(s,s->selected);
        if (body && lines+2U<=WORKBENCH_LINES)
        {
            henka_vec2 p=body->position;
            s->lines[lines++]=(henka_world2d_debug_line){{p.x-0.2f,p.y},{p.x+0.2f,p.y},body->id,0,HENKA_WORLD2D_DEBUG_CONTACT};
            s->lines[lines++]=(henka_world2d_debug_line){{p.x,p.y-0.2f},{p.x,p.y+0.2f},body->id,0,HENKA_WORLD2D_DEBUG_CONTACT};
        }
        r=henka_world2d_debug_sprites(s->lines,lines,&overlay,s->items,WORKBENCH_LINES,&items);
    }
    if (r==HENKA_SUCCESS) r=henka_sprite2d_prepare(&s->camera,size,s->items,items,s->draws,s->batches,
        WORKBENCH_LINES,&frame.draw_count,&frame.batch_count);
    if (r==HENKA_SUCCESS)
    {
        frame.camera=s->camera; frame.draws=s->draws; frame.batches=s->batches;
        frame.textures=&s->binding; frame.texture_count=1;
        r=henka_engine_submit_sprites2d(engine,&frame);
    }
    if (r!=HENKA_SUCCESS) { s->running=false; report(s,"Debug rendering",r); }
}
int main(void)
{
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    henka_result r;
    config.application_name="Henka Physics 2D Workbench";
    config.window_width=1160; config.window_height=820; config.enable_vsync=true;
    config.on_initialize=setup; config.on_update=update; config.user_data=&state;
    r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (engine)
    {
        (void)henka_engine_submit_sprites2d(engine,NULL);
        (void)henka_engine_set_ui_context(engine,NULL);
    }
    if (state.ui) henka_ui_destroy(state.ui);
    if (state.white) henka_texture_destroy(state.white);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Physics workbench: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS ? 0 : 1;
}
