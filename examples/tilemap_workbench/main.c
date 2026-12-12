#include <henka/engine.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/sprite2d_renderer.h>
#include <henka/tilemap2d_atlas.h>
#include <henka/tileset2d_asset.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tile_history.h"
#include "rectangle_selection.h"
#include "navigation_preview.h"
#include "../scene2d_preview/frame_limit.h"
#include "../scene2d_preview/preview_navigation.h"

/* A bounded single-layer asset tool, not a second scene-document owner. */
#define TILE_TOOL_CHUNKS 256U
#define TILE_TOOL_DRAWS 4096U
#define TILE_TOOL_BYTES (12U+TILE_TOOL_CHUNKS*HENKA_TILEMAP2D_CHUNK_CELLS*16U)
#define TILE_TOOL_WORLD 1000000.0

typedef struct tile_tool {
    const char* root;
    const char* path;
    const char* atlas;
    const char* tileset_path;
    henka_tileset2d_loaded* tileset;
    bool collision_overlay;
    uint32_t tile_width,tile_height,frames,submitted;
    bool new_file;
    henka_result failure;
    henka_tilemap2d live,candidate;
    henka_tilemap2d_chunk *storage,*candidate_storage;
    uint8_t *scratch,*saved;
    size_t saved_size,definition_count;
    henka_tilemap2d_definition* definitions;
    henka_sprite2d_texture_binding textures[2];
    henka_sprite2d_region navigation_region;
    henka_tilemap2d_navigation_node* navigation_work;
    henka_tilemap2d_point* navigation_path;
    henka_tilemap2d_point navigation_start,navigation_goal;
    size_t navigation_count;
    bool navigation_has_start,navigation_has_goal;
    henka_result navigation_result;
    henka_sprite2d_item* items;
    henka_sprite2d_draw* draws;
    henka_sprite2d_batch* batches;
    tile_history* history;
    henka_tile2d_id selected;
    uint32_t brush;
    bool rectangle_pending;
    int32_t anchor_x,anchor_y;
    henka_tile2d_id rectangle_tile;
    henka_camera camera;
    henka_camera2d_viewport viewport;
    double cx,cy;
    float height;
} tile_tool;

static const henka_tilemap2d_layout layout={{0,0},{1,1},1U};

static bool parse_dimension(const char* text,uint32_t* out)
{
    uint32_t n=0;
    if (!text || !*text) return false;
    for (size_t i=0;text[i];++i)
    {
        if (i>=5U || text[i]<'0' || text[i]>'9') return false;
        const uint32_t d=(uint32_t)(text[i]-'0');
        if (n>(UINT32_C(16384)-d)/10U) return false;
        n=n*10U+d;
    }
    if (!n) return false;
    *out=n;return true;
}

static void status(const tile_tool* s)
{
    printf("Tile %llu/%zu | brush %ux%u | %s%s\n",(unsigned long long)s->selected,
        s->definition_count,(unsigned)s->brush,(unsigned)s->brush,
        tile_history_dirty(s->history)?"unsaved changes":"clean",s->new_file?" (new layer)":"");
    if (s->tileset)
    {
        const henka_tilemap2d_definition* def=&s->definitions[(size_t)s->selected-1U];
        printf("Tileset: collision mask 0x%08lx (%s); overlay %s.\n",
            (unsigned long)def->collision_layer,def->trigger?"trigger":def->one_way?"one-way":
                def->collision_layer?"solid":"passable",s->collision_overlay?"on":"off");
    }
    if (s->rectangle_pending)
        printf("Rectangle %s anchored at (%d,%d); Shift + same button commits, Backspace cancels.\n",
            s->rectangle_tile?"fill":"erase",(int)s->anchor_x,(int)s->anchor_y);
    if (s->navigation_has_start)
        printf("Route start (%d,%d).\n",(int)s->navigation_start.x,(int)s->navigation_start.y);
    if (s->navigation_has_goal)
        printf("Route goal (%d,%d).\n",(int)s->navigation_goal.x,(int)s->navigation_goal.y);
    if (s->navigation_has_start && s->navigation_has_goal)
    {
        if (s->navigation_result!=HENKA_SUCCESS)
            printf("Route unavailable: %s.\n",henka_result_to_string(s->navigation_result));
        else if (!s->navigation_count) puts("No route in the bounded search area.");
        else printf("Route: %zu steps (%s).\n",s->navigation_count-1U,
            s->tileset?"authored collision, all layers":"occupied tiles block");
    }
    fflush(stdout);
}

static void clear_navigation(tile_tool* s)
{
    s->navigation_has_start=false;s->navigation_has_goal=false;
    s->navigation_count=0U;s->navigation_result=HENKA_SUCCESS;
}

static void refresh_navigation(tile_tool* s)
{
    s->navigation_count=0U;s->navigation_result=HENKA_SUCCESS;
    if (!s->navigation_has_start || !s->navigation_has_goal) return;
    henka_tilemap2d_rect bounds;
    if (!tile_nav_preview_bounds(s->navigation_start,s->navigation_goal,&bounds))
    {
        s->navigation_result=HENKA_ERROR_LIMIT;return;
    }
    /* Grid-generated atlas definitions have no authored collision metadata.
     * This explicit occupancy-only diagnostic is not a physics/nav asset. */
    const henka_tilemap2d_navigation_policy policy=s->tileset?
        (henka_tilemap2d_navigation_policy){UINT32_MAX,false,false}:
        (henka_tilemap2d_navigation_policy){0,true,false};
    s->navigation_result=henka_tilemap2d_find_path(&s->live,bounds,s->definitions,
        s->definition_count,policy,s->navigation_start,s->navigation_goal,
        s->navigation_work,TILE_NAV_PREVIEW_MAX_CELLS,s->navigation_path,
        TILE_NAV_PREVIEW_MAX_CELLS,&s->navigation_count);
    if (s->navigation_result!=HENKA_SUCCESS) s->navigation_count=0U;
}

static void reset_history(tile_tool* s)
{
    memset(s->history,0,sizeof(*s->history));
    s->rectangle_pending=false;
    clear_navigation(s);
}

static henka_result reload(tile_tool* s)
{
    if (s->new_file)
    {
        const henka_result r=henka_tilemap2d_init(&s->live,s->live.chunks,TILE_TOOL_CHUNKS);
        if (r==HENKA_SUCCESS) reset_history(s);
        return r;
    }
    henka_result r=henka_tilemap2d_load_file(&s->candidate,s->root,s->path,s->scratch,TILE_TOOL_BYTES);
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_validate_definitions(&s->candidate,s->definitions,s->definition_count);
    size_t size=0;
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_encode(&s->candidate,s->saved,TILE_TOOL_BYTES,&size);
    if (r==HENKA_SUCCESS)
    {
        const henka_tilemap2d old=s->live;
        s->live=s->candidate;s->candidate=old;
        s->saved_size=size;reset_history(s);
    }
    return r;
}

static henka_result save(tile_tool* s)
{
    if (!s->new_file && !tile_history_dirty(s->history)) return HENKA_SUCCESS;
    size_t size=0;
    henka_result r=HENKA_SUCCESS;
    if (!s->new_file)
    {
        r=henka_tilemap2d_load_file(&s->candidate,s->root,s->path,s->scratch,TILE_TOOL_BYTES);
        if (r==HENKA_SUCCESS) r=henka_tilemap2d_encode(&s->candidate,NULL,0,&size);
        if (r==HENKA_SUCCESS && (size!=s->saved_size || memcmp(s->scratch,s->saved,size)!=0))
            r=HENKA_ERROR_INVALID_STATE;
    }
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_encode(&s->live,NULL,0,&size);
    if (r==HENKA_SUCCESS)
        r=s->new_file?henka_tilemap2d_create_file(&s->live,s->root,s->path,s->scratch,TILE_TOOL_BYTES):
            henka_tilemap2d_save_file(&s->live,s->root,s->path,s->scratch,TILE_TOOL_BYTES);
    if (r==HENKA_SUCCESS)
    {
        memcpy(s->saved,s->scratch,size);s->saved_size=size;
        s->new_file=false;tile_history_saved(s->history);
    }
    return r;
}

static bool close_requested(henka_engine* engine,void* data)
{
    const tile_tool* s=data;
    (void)engine;
    if (s->history && tile_history_dirty(s->history))
    {
        fputs("Unsaved tile changes. F2 saves; Ctrl+F3 discards. Close again when clean.\n",stderr);
        return false;
    }
    return true;
}

static henka_result camera_update(tile_tool* s,henka_camera2d_viewport v)
{
    /* Limit both visible axes, not only height, to bound sprite scratch
     * even on very wide windows. The small guard accounts for float rounding. */
    const double aspect=(double)v.width/v.height;
    const double max_height=fmin(32.0,32.0/aspect);
    if (max_height<0.01) return HENKA_ERROR_LIMIT;
    s->height=(float)fmin(max_height,fmax(fmin(2.0,max_height),s->height));
    const double hx=(double)s->height*aspect*0.5,hy=(double)s->height*0.5;
    s->cx=fmax(-TILE_TOOL_WORLD+hx+1.0,fmin(TILE_TOOL_WORLD-hx-1.0,s->cx));
    s->cy=fmax(-TILE_TOOL_WORLD+hy+1.0,fmin(TILE_TOOL_WORLD-hy-1.0,s->cy));
    return henka_camera2d_configure(&s->camera,v,(henka_vec2){(float)s->cx,(float)s->cy},s->height);
}

static henka_result setup(henka_engine* engine,void* data)
{
    tile_tool* s=data;
    s->storage=henka_calloc(TILE_TOOL_CHUNKS,sizeof(*s->storage));
    s->candidate_storage=henka_calloc(TILE_TOOL_CHUNKS,sizeof(*s->candidate_storage));
    s->scratch=henka_malloc(TILE_TOOL_BYTES);s->saved=henka_malloc(TILE_TOOL_BYTES);
    s->items=henka_calloc(TILE_TOOL_DRAWS,sizeof(*s->items));
    s->draws=henka_calloc(TILE_TOOL_DRAWS,sizeof(*s->draws));
    s->batches=henka_calloc(TILE_TOOL_DRAWS,sizeof(*s->batches));
    s->history=henka_calloc(1U,sizeof(*s->history));
    s->navigation_work=henka_calloc(TILE_NAV_PREVIEW_MAX_CELLS,sizeof(*s->navigation_work));
    s->navigation_path=henka_calloc(TILE_NAV_PREVIEW_MAX_CELLS,sizeof(*s->navigation_path));
    if (!s->storage || !s->candidate_storage || !s->scratch || !s->saved ||
        !s->items || !s->draws || !s->batches || !s->history ||
        !s->navigation_work || !s->navigation_path) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=henka_tilemap2d_init(&s->live,s->storage,TILE_TOOL_CHUNKS);
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_init(&s->candidate,s->candidate_storage,TILE_TOOL_CHUNKS);
    if (r!=HENKA_SUCCESS) return r;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.min_filter=descriptor.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    henka_texture* atlas=NULL;
    henka_texture_info info={0};
    r=henka_assets_load_texture_with_descriptor(assets,s->atlas,&descriptor,&atlas);
    if (r==HENKA_SUCCESS) r=henka_texture_get_info(atlas,&info);
    if (r!=HENKA_SUCCESS) return r;
    if (info.width<=0 || info.height<=0 || info.fallback_alias ||
        (uint32_t)info.width%s->tile_width || (uint32_t)info.height%s->tile_height)
        return HENKA_ERROR_ASSET_SOURCE;
    const henka_tilemap2d_atlas_grid grid={(uint32_t)info.width,(uint32_t)info.height,0,0,
        s->tile_width,s->tile_height,(uint32_t)info.width/s->tile_width,(uint32_t)info.height/s->tile_height,
        0,0,16.0f,descriptor.vertical_flip};
    if (s->tileset_path)
    {
        r=henka_tileset2d_open(s->root,s->tileset_path,&s->tileset);
        if (r!=HENKA_SUCCESS) return r;
    }
    const henka_tileset2d_asset* tileset=henka_tileset2d_view(s->tileset);
    r=tileset?henka_tileset2d_asset_definitions(tileset,&grid,1,NULL,0,&s->definition_count):
        henka_tilemap2d_grid_definitions(&grid,1,NULL,0,&s->definition_count);
    if (r!=HENKA_SUCCESS) return r;
    s->definitions=henka_calloc(s->definition_count,sizeof(*s->definitions));
    if (!s->definitions) return HENKA_ERROR_OUT_OF_MEMORY;
    r=tileset?henka_tileset2d_asset_definitions(tileset,&grid,1,s->definitions,s->definition_count,&s->definition_count):
        henka_tilemap2d_grid_definitions(&grid,1,s->definitions,s->definition_count,&s->definition_count);
    if (r==HENKA_SUCCESS) r=henka_assets_resolve_sprite2d_atlas(assets,s->atlas,&descriptor,
        &s->definitions[0].region,1,&s->textures[0]);
    const unsigned char white[4]={255,255,255,255};
    henka_texture_descriptor marker=henka_texture_descriptor_default_data();
    marker.min_filter=marker.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    if (r==HENKA_SUCCESS)
        r=henka_texture_create_from_rgba8_with_descriptor(engine,1,1,white,&marker,&s->textures[1].texture);
    s->textures[1].key=2U;
    s->navigation_region=(henka_sprite2d_region){1,1,0,0,1,1,1,{0.5f,0.5f},false,false,marker.vertical_flip};
    if (r==HENKA_SUCCESS) r=reload(s);
    if (r!=HENKA_SUCCESS) return r;
    s->camera=henka_camera_create_orthographic(16,1,0.1f,100);
    s->camera.position.z=10;
    s->height=16;s->selected=1;s->brush=1;
    r=henka_engine_set_mouse_capture(engine,false);
    if (r==HENKA_SUCCESS) status(s);
    return r;
}

static bool cursor_cell(henka_engine* engine,const tile_tool* s,int32_t* x,int32_t* y)
{
    int w,h;
    if (henka_engine_get_window_size(engine,&w,&h)!=HENKA_SUCCESS || w<=0 || h<=0) return false;
    const henka_vec2 m=henka_input_get_mouse_position(engine);
    preview_pointer pointer;
    if (!preview_scale_pointer(m.x,m.y,w,h,s->viewport.width,s->viewport.height,true,&pointer)) return false;
    const henka_vec2 screen={pointer.x,pointer.y};
    henka_vec2 world;
    return henka_camera2d_screen_to_world(&s->camera,s->viewport,screen,&world)==HENKA_SUCCESS &&
        henka_tilemap2d_world_to_cell(world,layout.origin,layout.cell_size,x,y)==HENKA_SUCCESS;
}

static bool cursor_brush(henka_engine* engine,const tile_tool* s,henka_tilemap2d_rect* out)
{
    int32_t x,y;
    if (!cursor_cell(engine,s,&x,&y)) return false;
    const int32_t half=(int32_t)(s->brush/2U);
    const henka_tilemap2d_rect rect={x-half,y-half,s->brush,s->brush};
    if (rect.x < -HENKA_TILEMAP2D_COORD_LIMIT || rect.y < -HENKA_TILEMAP2D_COORD_LIMIT ||
        (int64_t)rect.x+rect.width>HENKA_TILEMAP2D_COORD_LIMIT ||
        (int64_t)rect.y+rect.height>HENKA_TILEMAP2D_COORD_LIMIT) return false;
    *out=rect;return true;
}

static bool cursor_rectangle(henka_engine* engine,const tile_tool* s,henka_tilemap2d_rect* out)
{
    int32_t x,y;
    tile_selection_rect rectangle;
    if (!cursor_cell(engine,s,&x,&y) ||
        !tile_selection_rectangle(s->anchor_x,s->anchor_y,x,y,
            -HENKA_TILEMAP2D_COORD_LIMIT,HENKA_TILEMAP2D_COORD_LIMIT-1,TILE_BRUSH_MAX_CELLS,&rectangle))
        return false;
    *out=(henka_tilemap2d_rect){rectangle.x,rectangle.y,rectangle.width,rectangle.height};
    return true;
}

static henka_result rectangle_click(henka_engine* engine,tile_tool* s,bool erase)
{
    if (s->rectangle_pending)
    {
        if (erase!=(s->rectangle_tile==0U)) return HENKA_ERROR_INVALID_STATE;
        henka_tilemap2d_rect rect;
        if (!cursor_rectangle(engine,s,&rect)) return HENKA_ERROR_LIMIT;
        const henka_result r=tile_history_paint(s->history,&s->live,rect,s->rectangle_tile);
        if (r==HENKA_SUCCESS) s->rectangle_pending=false;
        return r;
    }
    int32_t x,y;
    if (!cursor_cell(engine,s,&x,&y) || x < -HENKA_TILEMAP2D_COORD_LIMIT ||
        y < -HENKA_TILEMAP2D_COORD_LIMIT || x>=HENKA_TILEMAP2D_COORD_LIMIT || y>=HENKA_TILEMAP2D_COORD_LIMIT)
        return HENKA_ERROR_NUMERIC_RANGE;
    s->anchor_x=x;s->anchor_y=y;
    s->rectangle_tile=erase?0U:s->selected;
    s->rectangle_pending=true;
    return HENKA_SUCCESS;
}

static void controls(henka_engine* engine,tile_tool* s)
{
    henka_result r=HENKA_SUCCESS;
    bool navigation_changed=false;
    const bool ctrl=henka_input_is_key_down(engine,HENKA_KEY_LEFT_CTRL);
    const bool shift=henka_input_is_key_down(engine,HENKA_KEY_LEFT_SHIFT);
    if (henka_input_was_key_pressed(engine,HENKA_KEY_BACKSPACE) && s->rectangle_pending)
        s->rectangle_pending=false;
    else if (henka_input_was_key_pressed(engine,HENKA_KEY_F1) && s->tileset)
        s->collision_overlay=!s->collision_overlay;
    else if (henka_input_was_key_pressed(engine,HENKA_KEY_F2)) r=save(s);
    else if (ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_F3)) r=reload(s);
    else if (henka_input_was_key_pressed(engine,HENKA_KEY_F5))
        r=tile_history_dirty(s->history)?HENKA_ERROR_INVALID_STATE:reload(s);
    else if (ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_Z))
    {
        r=tile_history_step(s->history,&s->live,false);
        if (r==HENKA_SUCCESS) {s->rectangle_pending=false;navigation_changed=true;}
    }
    else if (ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_Y))
    {
        r=tile_history_step(s->history,&s->live,true);
        if (r==HENKA_SUCCESS) {s->rectangle_pending=false;navigation_changed=true;}
    }
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_G))
        clear_navigation(s);
    else if (!ctrl && (henka_input_was_key_pressed(engine,HENKA_KEY_H) ||
        henka_input_was_key_pressed(engine,HENKA_KEY_F)))
    {
        int32_t x,y;
        if (!cursor_cell(engine,s,&x,&y)) return;
        if (henka_input_was_key_pressed(engine,HENKA_KEY_H))
        {
            s->navigation_start=(henka_tilemap2d_point){x,y};s->navigation_has_start=true;
        }
        else
        {
            s->navigation_goal=(henka_tilemap2d_point){x,y};s->navigation_has_goal=true;
        }
        navigation_changed=true;
    }
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_Q))
        s->selected=s->selected==1?(uint64_t)s->definition_count:s->selected-1U;
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_E))
        s->selected=s->selected==(uint64_t)s->definition_count?1U:s->selected+1U;
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_R))
        s->brush=s->brush==1?3U:s->brush==3?5U:s->brush==5?9U:s->brush==9?15U:1U;
    else if (!ctrl && henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_MIDDLE))
    {
        int32_t x,y;henka_tile2d_id tile;
        if (!cursor_cell(engine,s,&x,&y)) return;
        r=henka_tilemap2d_get(&s->live,x,y,&tile);
        if (r==HENKA_SUCCESS && tile) s->selected=tile;
    }
    else if (!ctrl && (henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT) ||
        henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_RIGHT)))
    {
        const bool erase=henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_RIGHT);
        henka_tilemap2d_rect rect;
        if (shift) r=rectangle_click(engine,s,erase);
        else if (s->rectangle_pending) r=HENKA_ERROR_INVALID_STATE;
        else if (!cursor_brush(engine,s,&rect)) r=HENKA_ERROR_NUMERIC_RANGE;
        else r=tile_history_paint(s->history,&s->live,rect,erase?0U:s->selected);
        if (r==HENKA_SUCCESS) navigation_changed=true;
    }
    else return;
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Tile operation rejected: %s\n",henka_result_to_string(r));
    else
    {
        if (navigation_changed) refresh_navigation(s);
        status(s);
    }
}

static henka_result route_marker(tile_tool* s,henka_tilemap2d_rect visible,
    henka_tilemap2d_point p,henka_vec4 tint,float scale,uint64_t id,size_t* count)
{
    if (p.x<visible.x || p.y<visible.y || (int64_t)p.x-visible.x>=visible.width ||
        (int64_t)p.y-visible.y>=visible.height) return HENKA_SUCCESS;
    if (*count>=TILE_TOOL_DRAWS) return HENKA_ERROR_LIMIT;
    henka_sprite2d_item item={0};
    item.region=s->navigation_region;item.tint=tint;item.entity_id=id;
    item.texture_key=2U;item.visible=true;item.layer=INT32_MAX;item.order=1;
    const henka_scene2d_transform tr={{(float)((double)p.x+0.5),(float)((double)p.y+0.5)},
        0,{scale,scale},0};
    const henka_result r=henka_scene2d_transform_encode(&tr,&item.world);
    if (r==HENKA_SUCCESS) s->items[(*count)++]=item;
    return r;
}

static henka_result render(henka_engine* engine,tile_tool* s)
{
    const double hy=(double)s->camera.orthographic_height*0.5;
    const double hx=hy*s->viewport.width/s->viewport.height;
    const int32_t x0=(int32_t)fmax(-TILE_TOOL_WORLD,floor((double)s->camera.position.x-hx));
    const int32_t y0=(int32_t)fmax(-TILE_TOOL_WORLD,floor((double)s->camera.position.y-hy));
    const int32_t x1=(int32_t)fmin(TILE_TOOL_WORLD-1.0,floor((double)s->camera.position.x+hx));
    const int32_t y1=(int32_t)fmin(TILE_TOOL_WORLD-1.0,floor((double)s->camera.position.y+hy));
    if (x1<x0 || y1<y0) return HENKA_ERROR_INVALID_STATE;
    const henka_tilemap2d_rect rect={x0,y0,(uint32_t)(x1-x0+1),(uint32_t)(y1-y0+1)};
    size_t count;
    const henka_tileset2d_asset* tileset=henka_tileset2d_view(s->tileset);
    henka_result r=tileset?henka_tilemap2d_build_terrain_sprites(&s->live,rect,s->definitions,s->definition_count,
        tileset->rules,tileset->header.rule_count,tileset->header.seed,layout,0,0,0,s->items,TILE_TOOL_DRAWS,&count):
        henka_tilemap2d_build_sprites(&s->live,rect,s->definitions,s->definition_count,
            layout,0,0,0,s->items,TILE_TOOL_DRAWS,&count);
    if (r!=HENKA_SUCCESS) return r;
    /* Show the complete brush footprint using the same validated rectangle
     * as the edit command. Transient ghosts never enter map persistence. */
    henka_tilemap2d_rect brush;
    if (!s->frames && (s->rectangle_pending?cursor_rectangle(engine,s,&brush):cursor_brush(engine,s,&brush)))
    {
        const bool erase=s->rectangle_pending && s->rectangle_tile==0U;
        const henka_tile2d_id ghost_tile=s->rectangle_pending && !erase?s->rectangle_tile:s->selected;
        const size_t ghosts=(size_t)brush.width*brush.height;
        if (ghosts>TILE_TOOL_DRAWS-count) return HENKA_ERROR_LIMIT;
        for (uint32_t dy=0;dy<brush.height;++dy)
            for (uint32_t dx=0;dx<brush.width;++dx)
            {
                henka_sprite2d_item ghost={0};
                ghost.region=s->definitions[(size_t)(ghost_tile-1U)].region;
                ghost.tint=erase?(henka_vec4){1,0.2f,0.2f,0.45f}:(henka_vec4){1,1,1,0.45f};
                ghost.entity_id=UINT64_MAX-(uint64_t)dy*brush.width-dx;
                ghost.texture_key=1;ghost.visible=true;ghost.layer=INT32_MAX;
                const henka_scene2d_transform tr={{(float)((double)brush.x+dx+0.5),(float)((double)brush.y+dy+0.5)},0,
                    {16.0f/(float)ghost.region.width,16.0f/(float)ghost.region.height},0};
                r=henka_scene2d_transform_encode(&tr,&ghost.world);
                if (r!=HENKA_SUCCESS) return r;
                s->items[count++]=ghost;
            }
    }
    if (s->collision_overlay)
    {
        /* Show the original terrain's collision attributes, not the
         * chosen artwork variant. This is a metadata overlay, not physics. */
        for (int32_t y=y0;y<=y1;++y)
            for (int32_t x=x0;x<=x1;++x)
            {
                henka_tile2d_id tile;
                r=henka_tilemap2d_get(&s->live,x,y,&tile);
                if (r!=HENKA_SUCCESS) return r;
                if (!tile) continue;
                if (tile>s->definition_count) return HENKA_ERROR_ASSET_SOURCE;
                const henka_tilemap2d_definition* def=&s->definitions[(size_t)tile-1U];
                if (!def->collision_layer) continue;
                const henka_vec4 tint=def->trigger?(henka_vec4){1,0.8f,0.1f,0.35f}:
                    def->one_way?(henka_vec4){0.2f,0.6f,1,0.35f}:(henka_vec4){1,0.2f,0.2f,0.35f};
                const uint64_t id=UINT64_MAX-8192U-(uint64_t)(y-y0)*rect.width-(uint64_t)(x-x0);
                r=route_marker(s,rect,(henka_tilemap2d_point){x,y},tint,0.9f,id,&count);
                if (r!=HENKA_SUCCESS) return r;
                s->items[count-1U].order=0;
            }
    }
    if (!s->frames)
    {
        /* Distinct marker IDs and a 1x1 white RGBA8 texture keep the path
         * legible regardless of the selected atlas artwork. */
        for (size_t i=1U;i+1U<s->navigation_count;++i)
        {
            r=route_marker(s,rect,s->navigation_path[i],(henka_vec4){0.2f,0.85f,1,0.9f},
                0.30f,UINT64_MAX-1024U-i,&count);
            if (r!=HENKA_SUCCESS) return r;
        }
        if (s->navigation_has_start)
            r=route_marker(s,rect,s->navigation_start,(henka_vec4){0.2f,1,0.3f,1},
                0.65f,UINT64_MAX-512U,&count);
        if (r==HENKA_SUCCESS && s->navigation_has_goal)
            r=route_marker(s,rect,s->navigation_goal,(henka_vec4){1,0.55f,0.1f,1},
                0.45f,UINT64_MAX-513U,&count);
        if (r!=HENKA_SUCCESS) return r;
    }
    return henka_engine_submit_sprite_items2d(engine,&s->camera,s->items,count,
        s->draws,s->batches,TILE_TOOL_DRAWS,s->textures,2U);
}

static void update(henka_engine* engine,double elapsed,void* data)
{
    tile_tool* s=data;
    (void)elapsed;
    if (s->frames && s->submitted==s->frames) {henka_engine_request_exit(engine);return;}
    int w,h;
    henka_result r=henka_engine_get_framebuffer_size(engine,&w,&h);
    if (r==HENKA_SUCCESS && (w<=0 || h<=0))
    {
        if (!s->frames) return;
        r=HENKA_ERROR_INVALID_STATE;
    }
    if (r==HENKA_SUCCESS)
    {
        if (s->viewport.width!=w || s->viewport.height!=h)
            r=henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,w,h});
        if (r==HENKA_SUCCESS) s->viewport=(henka_camera2d_viewport){w,h};
    }
    if (r==HENKA_SUCCESS && !s->frames)
    {
        const double step=(double)s->height*0.25;
        if (henka_input_was_key_pressed(engine,HENKA_KEY_LEFT)) s->cx-=step;
        if (henka_input_was_key_pressed(engine,HENKA_KEY_RIGHT)) s->cx+=step;
        if (henka_input_was_key_pressed(engine,HENKA_KEY_UP)) s->cy+=step;
        if (henka_input_was_key_pressed(engine,HENKA_KEY_DOWN)) s->cy-=step;
        const float wheel=henka_input_get_mouse_wheel_delta(engine).y;
        if (wheel>0) s->height*=0.8f;
        if (wheel<0) s->height*=1.25f;
    }
    if (r==HENKA_SUCCESS) r=camera_update(s,s->viewport);
    if (r==HENKA_SUCCESS && !s->frames) controls(engine,s);
    if (r==HENKA_SUCCESS) r=render(engine,s);
    if (r!=HENKA_SUCCESS) {s->failure=r;henka_engine_request_exit(engine);}
    else if (s->frames) ++s->submitted;
}

int main(int argc,char** argv)
{
    tile_tool s={0};
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    bool valid=argc>=6 && argc<=10 && argv[1][0] && argv[2][0] && argv[3][0] &&
        parse_dimension(argv[4],&s.tile_width) && parse_dimension(argv[5],&s.tile_height);
    for (int i=6;valid && i<argc;++i)
    {
        if (strcmp(argv[i],"--new")==0 && !s.new_file && !s.frames) s.new_file=true;
        else if (strcmp(argv[i],"--frames")==0 && !s.frames && !s.new_file && i+1<argc)
            valid=preview_parse_frame_limit(argv[++i],&s.frames);
        else if (strcmp(argv[i],"--tileset")==0 && !s.tileset_path && i+1<argc && argv[i+1][0])
            s.tileset_path=argv[++i];
        else valid=false;
    }
    if (!valid)
    {
        fputs("Usage: henka_tilemap_workbench <root> <layer.h2tm> <atlas> <tile-width> <tile-height> [--new | --frames N] [--tileset <metadata.h2ts>]\n",stderr);
        return 2;
    }
    s.root=argv[1];s.path=argv[2];s.atlas=argv[3];
    config.application_name="Henka Tilemap Workbench";
    config.window_width=960;config.window_height=720;config.enable_vsync=true;config.asset_base_path=s.root;
    config.on_initialize=setup;config.on_update=update;config.on_close_requested=close_requested;config.user_data=&s;
    puts("Arrows pan, wheel zooms, Q/E select tile, R cycles brush, left paints, right erases, middle samples, Ctrl+Z/Y undo/redo, F2 save, F5 reload, Ctrl+F3 discard.");
    puts("Shift+left or Shift+right twice fills or erases an inclusive rectangle (256 cells max); Backspace cancels.");
    puts("H marks route start, F marks goal, G clears. Route refreshes after edits.");
    if (s.tileset_path) puts("Authored tileset navigation uses collision metadata. F1 toggles collision overlay (red solid, yellow trigger, blue one-way). Restart to reload metadata.");
    else puts("Without tileset metadata, occupied tiles block routes.");
    henka_result r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (r==HENKA_SUCCESS && s.failure!=HENKA_SUCCESS) r=s.failure;
    if (r==HENKA_SUCCESS && s.frames && s.submitted!=s.frames) r=HENKA_ERROR_INVALID_STATE;
    if (s.history && tile_history_dirty(s.history))
    {
        fputs("Unsaved tile editing session ended.\n",stderr);
        if (r==HENKA_SUCCESS) r=HENKA_ERROR_INVALID_STATE;
    }
    if (engine) (void)henka_engine_submit_sprites2d(engine,NULL);
    henka_texture_destroy(s.textures[1].texture);
    henka_free(s.navigation_path);henka_free(s.navigation_work);
    henka_free(s.history);henka_free(s.batches);henka_free(s.draws);henka_free(s.items);
    henka_tileset2d_close(s.tileset);
    henka_free(s.definitions);henka_free(s.saved);henka_free(s.scratch);
    henka_free(s.candidate_storage);henka_free(s.storage);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Tilemap workbench: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
