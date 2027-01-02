#include "scene_module_form.h"
#include "editor_numeric_fields.h"
#include <henka/memory.h>

#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const sandbox3d_scene_module_field stairs_fields[] = {
    {"width","Width (m)","1.0"},{"rise","Step rise (m)","0.18"},
    {"run","Step run (m)","0.28"},{"steps","Steps","12"}};
static const sandbox3d_scene_module_field wall_fields[] = {
    {"length","Length (m)","3.0"},{"height","Height (m)","2.7"},{"thickness","Thickness (m)","0.18"}};
static const sandbox3d_scene_module_field doorway_fields[] = {
    {"length","Length (m)","3.0"},{"height","Height (m)","2.7"},{"thickness","Thickness (m)","0.18"},
    {"opening_left","Opening left (m)","1.05"},{"opening_width","Opening width (m)","0.90"},
    {"opening_height","Opening height (m)","2.10"}};
static const sandbox3d_scene_module_field window_fields[] = {
    {"length","Length (m)","3.0"},{"height","Height (m)","2.7"},{"thickness","Thickness (m)","0.18"},
    {"opening_left","Opening left (m)","0.90"},{"opening_width","Opening width (m)","1.20"},
    {"opening_height","Opening height (m)","1.20"},{"sill","Sill (m)","0.90"}};
static const sandbox3d_scene_module_field curb_fields[] = {
    {"length","Length (m)","8.0"},{"road","Road width (m)","3.5"},{"curb","Curb width (m)","0.20"},
    {"walk","Walk width (m)","1.5"},{"curb_height","Curb height (m)","0.15"},
    {"foundation","Foundation (m)","0.25"},{"walk_rise","Walk rise (m)","0.03"}};
static const sandbox3d_scene_module_field sweep_fields[] = {
    {"up_x","Guide X","0"},{"up_y","Guide Y","1"},{"up_z","Guide Z","0"}};

const char* sandbox3d_scene_module_name(sandbox3d_scene_module_kind kind)
{
    switch (kind)
    {
    case SANDBOX3D_SCENE_MODULE_STAIRS: return "Stairs";
    case SANDBOX3D_SCENE_MODULE_WALL: return "Wall";
    case SANDBOX3D_SCENE_MODULE_DOORWAY: return "Doorway";
    case SANDBOX3D_SCENE_MODULE_WINDOW: return "Window opening";
    case SANDBOX3D_SCENE_MODULE_CURBSIDE: return "Curbside";
    case SANDBOX3D_SCENE_MODULE_SWEEP: return "Profile sweep";
    default: return "Module";
    }
}
const sandbox3d_scene_module_field* sandbox3d_scene_module_fields(
    sandbox3d_scene_module_kind kind, size_t* count)
{
    if (!count) return NULL;
#define FIELDS(array) do { *count=sizeof(array)/sizeof((array)[0]); return array; } while(0)
    switch (kind)
    {
    case SANDBOX3D_SCENE_MODULE_STAIRS: FIELDS(stairs_fields);
    case SANDBOX3D_SCENE_MODULE_WALL: FIELDS(wall_fields);
    case SANDBOX3D_SCENE_MODULE_DOORWAY: FIELDS(doorway_fields);
    case SANDBOX3D_SCENE_MODULE_WINDOW: FIELDS(window_fields);
    case SANDBOX3D_SCENE_MODULE_CURBSIDE: FIELDS(curb_fields);
    case SANDBOX3D_SCENE_MODULE_SWEEP: FIELDS(sweep_fields);
    default: *count=0U;return NULL;
    }
#undef FIELDS
}
static void load_point(sandbox3d_scene_module_form* f)
{
    const henka_vec3 p=f->editing_path?f->path[f->path_index]:
        (henka_vec3){f->profile[f->profile_index].x,f->profile[f->profile_index].y,0.0f};
    const float values[]={p.x,p.y,p.z};
    for(size_t i=0U;i<3U;++i)
        (void)snprintf(f->point[i],sizeof(f->point[i]),"%.9g",(double)values[i]);
}
bool sandbox3d_scene_module_begin(sandbox3d_scene_module_form* f,sandbox3d_scene_module_kind kind)
{
    if(!f||f->kind!=SANDBOX3D_SCENE_MODULE_NONE)return false;
    sandbox3d_scene_module_form candidate={0};
    size_t count=0U;
    const sandbox3d_scene_module_field* fields=sandbox3d_scene_module_fields(kind,&count);
    if(!fields||count>SANDBOX3D_MODULE_FIELD_COUNT)return false;
    candidate.kind=kind;
    for(size_t i=0U;i<count;++i)
        (void)snprintf(candidate.values[i],sizeof(candidate.values[i]),"%s",fields[i].initial);
    if(kind==SANDBOX3D_SCENE_MODULE_SWEEP)
    {
        const henka_vec2 initial_profile[]={{-.15f,-.15f},{.15f,-.15f},{.15f,.15f},{-.15f,.15f}};
        const henka_vec3 initial_path[]={{0,0,0},{0,0,1},{1,0,2}};
        candidate.profile=henka_malloc(sizeof(initial_profile));
        candidate.path=henka_malloc(sizeof(initial_path));
        if(!candidate.profile||!candidate.path)
        {henka_free(candidate.profile);henka_free(candidate.path);return false;}
        memcpy(candidate.profile,initial_profile,sizeof(initial_profile));
        memcpy(candidate.path,initial_path,sizeof(initial_path));
        candidate.profile_count=sizeof(initial_profile)/sizeof(initial_profile[0]);
        candidate.path_count=sizeof(initial_path)/sizeof(initial_path[0]);
        candidate.capped=true;candidate.smooth=false;
        load_point(&candidate);
    }
    *f=candidate;
    return true;
}
void sandbox3d_scene_module_close(sandbox3d_scene_module_form* f)
{
    if(!f)return;
    henka_free(f->profile);henka_free(f->path);
    *f=(sandbox3d_scene_module_form){0};
}
static bool parse_fields(const sandbox3d_scene_module_form* f,float* values,size_t count)
{
    if(!f||!values||count>SANDBOX3D_MODULE_FIELD_COUNT)return false;
    for(size_t i=0U;i<count;++i)
        if(!sandbox3d_parse_finite_float(f->values[i],&values[i]))return false;
    return true;
}
static bool parse_count(const char* text,size_t* out)
{
    if(!text||!out||text[0]<'0'||text[0]>'9')return false;
    char* end=NULL;errno=0;
    const unsigned long long value=strtoull(text,&end,10);
    if(errno||!end||*end||value==0U||(unsigned long long)(size_t)value!=value)return false;
    *out=(size_t)value;return true;
}
bool sandbox3d_scene_module_stairs(const sandbox3d_scene_module_form* f,henka_authoring_stairs_desc* out)
{
    float v[3];size_t count;
    if(!f||!out||f->kind!=SANDBOX3D_SCENE_MODULE_STAIRS||
        !parse_fields(f,v,3U)||!parse_count(f->values[3],&count))return false;
    *out=(henka_authoring_stairs_desc){v[0],v[1],v[2],count,0U};return true;
}
bool sandbox3d_scene_module_wall(const sandbox3d_scene_module_form* f,henka_authoring_wall_desc* out)
{
    float v[7]={0};
    if(!f||!out||f->kind<SANDBOX3D_SCENE_MODULE_WALL||f->kind>SANDBOX3D_SCENE_MODULE_WINDOW)return false;
    const size_t count=f->kind==SANDBOX3D_SCENE_MODULE_WALL?3U:f->kind==SANDBOX3D_SCENE_MODULE_DOORWAY?6U:7U;
    if(!parse_fields(f,v,count))return false;
    const henka_authoring_wall_opening opening=f->kind==SANDBOX3D_SCENE_MODULE_WALL?
        HENKA_AUTHORING_WALL_SOLID:f->kind==SANDBOX3D_SCENE_MODULE_DOORWAY?HENKA_AUTHORING_WALL_DOORWAY:HENKA_AUTHORING_WALL_WINDOW;
    *out=(henka_authoring_wall_desc){v[0],v[1],v[2],opening,v[3],v[4],v[6],v[5]};return true;
}
bool sandbox3d_scene_module_curbside(const sandbox3d_scene_module_form* f,henka_authoring_curbside_desc* out)
{
    float v[7];
    if(!f||!out||f->kind!=SANDBOX3D_SCENE_MODULE_CURBSIDE||!parse_fields(f,v,7U))return false;
    *out=(henka_authoring_curbside_desc){v[0],v[1],v[2],v[3],v[4],v[5],v[6]};return true;
}
bool sandbox3d_scene_module_store_point(sandbox3d_scene_module_form* f)
{
    float v[3]={0};
    if(!f||f->kind!=SANDBOX3D_SCENE_MODULE_SWEEP||!f->profile||!f->path)return false;
    const size_t count=f->editing_path?3U:2U;
    for(size_t i=0U;i<count;++i)
        if(!sandbox3d_parse_finite_float(f->point[i],&v[i]))return false;
    if(f->editing_path)f->path[f->path_index]=(henka_vec3){v[0],v[1],v[2]};
    else f->profile[f->profile_index]=(henka_vec2){v[0],v[1]};
    return true;
}
bool sandbox3d_scene_module_switch_points(sandbox3d_scene_module_form* f,bool path)
{
    if(!sandbox3d_scene_module_store_point(f))return false;
    f->editing_path=path;load_point(f);return true;
}
bool sandbox3d_scene_module_move_point(sandbox3d_scene_module_form* f,int direction)
{
    if(!sandbox3d_scene_module_store_point(f))return false;
    size_t* index=f->editing_path?&f->path_index:&f->profile_index;
    const size_t count=f->editing_path?f->path_count:f->profile_count;
    if(direction<0&&*index>0U)--*index;
    if(direction>0&&*index+1U<count)++*index;
    load_point(f);return true;
}
bool sandbox3d_scene_module_add_point(sandbox3d_scene_module_form* f)
{
    if(!sandbox3d_scene_module_store_point(f))return false;
    if(f->editing_path)
    {
        if(f->path_count>=SIZE_MAX/sizeof(*f->path))return false;
        henka_vec3* points=henka_realloc(f->path,(f->path_count+1U)*sizeof(*points));
        if(!points)return false;
        const size_t at=f->path_index+1U;
        memmove(points+at+1U,points+at,(f->path_count-at)*sizeof(*points));
        points[at]=points[at-1U];f->path=points;++f->path_count;f->path_index=at;
    }
    else
    {
        if(f->profile_count>=SIZE_MAX/sizeof(*f->profile))return false;
        henka_vec2* points=henka_realloc(f->profile,(f->profile_count+1U)*sizeof(*points));
        if(!points)return false;
        const size_t at=f->profile_index+1U;
        memmove(points+at+1U,points+at,(f->profile_count-at)*sizeof(*points));
        points[at]=points[at-1U];f->profile=points;++f->profile_count;f->profile_index=at;
    }
    load_point(f);return true;
}
bool sandbox3d_scene_module_remove_point(sandbox3d_scene_module_form* f)
{
    if(!sandbox3d_scene_module_store_point(f))return false;
    if(f->editing_path)
    {
        if(f->path_count<=2U)return false;
        const size_t at=f->path_index;
        memmove(f->path+at,f->path+at+1U,(f->path_count-at-1U)*sizeof(*f->path));
        --f->path_count;if(f->path_index==f->path_count)--f->path_index;
    }
    else
    {
        if(f->profile_count<=3U)return false;
        const size_t at=f->profile_index;
        memmove(f->profile+at,f->profile+at+1U,(f->profile_count-at-1U)*sizeof(*f->profile));
        --f->profile_count;if(f->profile_index==f->profile_count)--f->profile_index;
    }
    load_point(f);return true;
}
bool sandbox3d_scene_module_sweep(sandbox3d_scene_module_form* f,uint64_t bytes,sandbox3d_authoring_sweep_desc* out)
{
    float guide[3];size_t pairs=0U;henka_authoring_mesh_desc needed;
    if(!f||!out||f->kind!=SANDBOX3D_SCENE_MODULE_SWEEP||!bytes||
        !sandbox3d_scene_module_store_point(f)||!parse_fields(f,guide,3U)||
        henka_authoring_profile_sweep_requirements(f->profile_count,f->path_count,f->capped,&needed,&pairs)!=HENKA_SUCCESS)
        return false;
    *out=(sandbox3d_authoring_sweep_desc){f->profile,f->profile_count,f->path,f->path_count,
        {guide[0],guide[1],guide[2]},pairs,bytes,f->capped,f->smooth};
    return true;
}
