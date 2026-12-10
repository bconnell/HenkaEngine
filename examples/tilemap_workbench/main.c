#include <henka/engine.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include <henka/sprite2d_renderer.h>
#include <henka/tilemap2d_atlas.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "tile_history.h"
#include "../scene2d_preview/frame_limit.h"

/* A bounded single-layer asset tool, not a second scene-document owner. */
#define TILE_TOOL_CHUNKS 256U
#define TILE_TOOL_DRAWS 4096U
#define TILE_TOOL_BYTES (12U+TILE_TOOL_CHUNKS*HENKA_TILEMAP2D_CHUNK_CELLS*16U)
#define TILE_TOOL_WORLD 1000000.0

typedef struct tile_tool {
    const char* root;
    const char* path;
    const char* atlas;
    uint32_t tile_width,tile_height,frames,submitted;
    bool new_file;
    henka_result failure;
    henka_tilemap2d live,candidate;
    henka_tilemap2d_chunk *storage,*candidate_storage;
    uint8_t *scratch,*saved;
    size_t saved_size,definition_count;
    henka_tilemap2d_definition* definitions;
    henka_sprite2d_texture_binding texture;
    henka_sprite2d_item* items;
    henka_sprite2d_draw* draws;
    henka_sprite2d_batch* batches;
    tile_history* history;
    henka_tile2d_id selected;
    uint32_t brush;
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
    fflush(stdout);
}

static void reset_history(tile_tool* s)
{
    memset(s->history,0,sizeof(*s->history));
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

static FILE* open_exclusive(const char* path)
{
#if defined(_WIN32)
    FILE* f=NULL;
    if (fopen_s(&f,path,"wbx")!=0) return NULL;
    return f;
#else
    return fopen(path,"wbx");
#endif
}

/* First save is exclusive: a named existing asset is never replaced in new
 * mode. A process/power failure during creation can leave an incomplete
 * new file; ordinary saves use the existing atomic replacement primitive. */
static henka_result create_new(tile_tool* s,size_t size)
{
    char* path=NULL;
    henka_result r=henka_path_resolve_confined(s->root,s->path,&path);
    if (r==HENKA_SUCCESS) r=henka_path_ensure_parent_directory(path);
    if (r==HENKA_SUCCESS)
    {
        FILE* f=open_exclusive(path);
        if (!f) r=HENKA_ERROR_PLATFORM;
        else
        {
            if (fwrite(s->scratch,1U,size,f)!=size || fflush(f)!=0) r=HENKA_ERROR_PLATFORM;
            if (fclose(f)!=0) r=HENKA_ERROR_PLATFORM;
            if (r!=HENKA_SUCCESS) (void)remove(path);
        }
    }
    henka_free(path);return r;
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
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_encode(&s->live,s->scratch,TILE_TOOL_BYTES,&size);
    if (r==HENKA_SUCCESS)
        r=s->new_file?create_new(s,size):henka_tilemap2d_save_file(&s->live,s->root,s->path,s->scratch,TILE_TOOL_BYTES);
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
    if (tile_history_dirty(s->history))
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
    if (!s->storage || !s->candidate_storage || !s->scratch || !s->saved ||
        !s->items || !s->draws || !s->batches || !s->history) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=henka_tilemap2d_init(&s->live,s->storage,TILE_TOOL_CHUNKS);
    if (r==HENKA_SUCCESS) r=henka_tilemap2d_init(&s->candidate,s->candidate_storage,TILE_TOOL_CHUNKS);
    if (r!=HENKA_SUCCESS) return r;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.min_filter=descriptor.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    henka_texture* atlas=NULL;
    henka_texture_info info;
    r=henka_assets_load_texture_with_descriptor(assets,s->atlas,&descriptor,&atlas);
    if (r==HENKA_SUCCESS) r=henka_texture_get_info(atlas,&info);
    if (r!=HENKA_SUCCESS) return r;
    if (info.width<=0 || info.height<=0 || info.fallback_alias ||
        (uint32_t)info.width%s->tile_width || (uint32_t)info.height%s->tile_height)
        return HENKA_ERROR_ASSET_SOURCE;
    const henka_tilemap2d_atlas_grid grid={(uint32_t)info.width,(uint32_t)info.height,0,0,
        s->tile_width,s->tile_height,(uint32_t)info.width/s->tile_width,(uint32_t)info.height/s->tile_height,
        0,0,16.0f,descriptor.vertical_flip};
    r=henka_tilemap2d_grid_definitions(&grid,1,NULL,0,&s->definition_count);
    if (r!=HENKA_SUCCESS) return r;
    s->definitions=henka_calloc(s->definition_count,sizeof(*s->definitions));
    if (!s->definitions) return HENKA_ERROR_OUT_OF_MEMORY;
    r=henka_tilemap2d_grid_definitions(&grid,1,s->definitions,s->definition_count,&s->definition_count);
    if (r==HENKA_SUCCESS) r=henka_assets_resolve_sprite2d_atlas(assets,s->atlas,&descriptor,
        &s->definitions[0].region,1,&s->texture);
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
    const henka_vec2 screen={(float)((double)m.x*s->viewport.width/w),(float)((double)m.y*s->viewport.height/h)};
    if (!(screen.x>=0 && screen.y>=0 && (double)screen.x<s->viewport.width && (double)screen.y<s->viewport.height))
        return false;
    henka_vec2 world;
    return henka_camera2d_screen_to_world(&s->camera,s->viewport,screen,&world)==HENKA_SUCCESS &&
        henka_tilemap2d_world_to_cell(world,layout.origin,layout.cell_size,x,y)==HENKA_SUCCESS;
}

static void controls(henka_engine* engine,tile_tool* s)
{
    henka_result r=HENKA_SUCCESS;
    const bool ctrl=henka_input_is_key_down(engine,HENKA_KEY_LEFT_CTRL);
    if (henka_input_was_key_pressed(engine,HENKA_KEY_F2)) r=save(s);
    else if (ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_F3)) r=reload(s);
    else if (henka_input_was_key_pressed(engine,HENKA_KEY_F5))
        r=tile_history_dirty(s->history)?HENKA_ERROR_INVALID_STATE:reload(s);
    else if (ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_Z)) r=tile_history_step(s->history,&s->live,false);
    else if (ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_Y)) r=tile_history_step(s->history,&s->live,true);
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_Q))
        s->selected=s->selected==1?(uint64_t)s->definition_count:s->selected-1U;
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_E))
        s->selected=s->selected==(uint64_t)s->definition_count?1U:s->selected+1U;
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_R))
        s->brush=s->brush==1?3U:s->brush==3?5U:s->brush==5?9U:s->brush==9?15U:1U;
    else if (!ctrl && (henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_LEFT) ||
        henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_RIGHT)))
    {
        int32_t x,y;
        if (!cursor_cell(engine,s,&x,&y)) return;
        const int32_t half=(int32_t)(s->brush/2U);
        const henka_tilemap2d_rect rect={x-half,y-half,s->brush,s->brush};
        if (rect.x < -HENKA_TILEMAP2D_COORD_LIMIT || rect.y < -HENKA_TILEMAP2D_COORD_LIMIT ||
            (int64_t)rect.x+rect.width>HENKA_TILEMAP2D_COORD_LIMIT ||
            (int64_t)rect.y+rect.height>HENKA_TILEMAP2D_COORD_LIMIT) r=HENKA_ERROR_NUMERIC_RANGE;
        else r=tile_history_paint(s->history,&s->live,rect,
            henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_RIGHT)?0U:s->selected);
    }
    else return;
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Tile operation rejected: %s\n",henka_result_to_string(r));
    else status(s);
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
    henka_result r=henka_tilemap2d_build_sprites(&s->live,rect,s->definitions,s->definition_count,
        layout,0,0,0,s->items,TILE_TOOL_DRAWS,&count);
    if (r!=HENKA_SUCCESS) return r;
    /* A transient center-cell ghost communicates the selected tile. It is
     * never inserted into the map or encoded by the persistence path. */
    int32_t x,y;
    if (!s->frames && count<TILE_TOOL_DRAWS && cursor_cell(engine,s,&x,&y) &&
        x<HENKA_TILEMAP2D_COORD_LIMIT && y<HENKA_TILEMAP2D_COORD_LIMIT)
    {
        henka_sprite2d_item ghost={0};
        ghost.region=s->definitions[(size_t)(s->selected-1U)].region;
        ghost.tint=(henka_vec4){1,1,1,0.45f};
        ghost.entity_id=UINT64_MAX;ghost.texture_key=1;ghost.visible=true;ghost.layer=INT32_MAX;
        const henka_scene2d_transform tr={{(float)((double)x+0.5),(float)((double)y+0.5)},0,
            {16.0f/(float)ghost.region.width,16.0f/(float)ghost.region.height},0};
        r=henka_scene2d_transform_encode(&tr,&ghost.world);
        if (r!=HENKA_SUCCESS) return r;
        s->items[count++]=ghost;
    }
    henka_sprite2d_submission frame={0};
    frame.camera=s->camera;frame.draws=s->draws;frame.batches=s->batches;
    frame.textures=&s->texture;frame.texture_count=1;
    r=henka_sprite2d_prepare(&s->camera,s->viewport,s->items,count,s->draws,s->batches,
        TILE_TOOL_DRAWS,&frame.draw_count,&frame.batch_count);
    return r==HENKA_SUCCESS?henka_engine_submit_sprites2d(engine,&frame):r;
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
    if ((argc!=6 && argc!=7 && argc!=8) || !argv[1][0] || !argv[2][0] || !argv[3][0] ||
        !parse_dimension(argv[4],&s.tile_width) || !parse_dimension(argv[5],&s.tile_height) ||
        (argc==7 && strcmp(argv[6],"--new")!=0) ||
        (argc==8 && (strcmp(argv[6],"--frames")!=0 || !preview_parse_frame_limit(argv[7],&s.frames))))
    {
        fputs("Usage: henka_tilemap_workbench <root> <layer.h2tm> <atlas> <tile-width> <tile-height> [--new | --frames N]\n",stderr);
        return 2;
    }
    s.root=argv[1];s.path=argv[2];s.atlas=argv[3];s.new_file=argc==7;
    config.application_name="Henka Tilemap Workbench";
    config.window_width=960;config.window_height=720;config.enable_vsync=true;config.asset_base_path=s.root;
    config.on_initialize=setup;config.on_update=update;config.on_close_requested=close_requested;config.user_data=&s;
    puts("Arrows pan, wheel zooms, Q/E select tile, R cycles brush, left paints, right erases, Ctrl+Z/Y undo/redo, F2 save, F5 reload, Ctrl+F3 discard.");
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
    henka_free(s.history);henka_free(s.batches);henka_free(s.draws);henka_free(s.items);
    henka_free(s.definitions);henka_free(s.saved);henka_free(s.scratch);
    henka_free(s.candidate_storage);henka_free(s.storage);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Tilemap workbench: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
