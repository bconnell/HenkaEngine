#include <henka/engine.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/scene_document2d.h>
#include <stdio.h>
#include <string.h>
#include "frame_limit.h"
#include "play_clock.h"

typedef struct play_view {
    henka_play2d* session;
    henka_sprite2d_item* items;
    henka_sprite2d_draw* draws;
    henka_sprite2d_batch* batches;
    size_t capacity;
} play_view;
typedef struct play_app {
    const char* root;
    const char* path;
    play_view view;
    play2d_clock clock;
    henka_camera2d_viewport viewport;
    uint32_t frames,submitted;
    henka_result failure;
} play_app;

static void destroy_view(play_view* v)
{
    henka_play2d_destroy(v->session);
    henka_free(v->batches);henka_free(v->draws);henka_free(v->items);
    *v=(play_view){0};
}

static henka_result restart(henka_engine* engine,play_app* app)
{
    henka_scene_document* doc=NULL;
    play_view next={0};
    henka_result r=henka_scene_document_create(&doc);
    if (r==HENKA_SUCCESS) r=henka_scene_document_load_file(doc,app->root,app->path);
    if (r==HENKA_SUCCESS) r=henka_play2d_create(doc,henka_engine_get_asset_manager(engine),app->root,app->viewport,&next.session);
    henka_scene_document_destroy(doc);
    if (r==HENKA_SUCCESS) r=henka_scene_document2d_collect(henka_play2d_projection(next.session),NULL,0U,&next.capacity);
    if (r==HENKA_SUCCESS && next.capacity)
    {
        next.items=henka_calloc(next.capacity,sizeof(*next.items));
        next.draws=henka_calloc(next.capacity,sizeof(*next.draws));
        next.batches=henka_calloc(next.capacity,sizeof(*next.batches));
        if (!next.items || !next.draws || !next.batches) r=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (r!=HENKA_SUCCESS) {destroy_view(&next);return r;}
    destroy_view(&app->view);
    app->view=next;app->clock=(play2d_clock){0};
    return HENKA_SUCCESS;
}

static henka_result initialize(henka_engine* engine,void* data)
{
    play_app* app=data;
    int width,height;
    henka_result r=henka_engine_get_framebuffer_size(engine,&width,&height);
    if (r==HENKA_SUCCESS && (width<=0 || height<=0)) r=HENKA_ERROR_INVALID_STATE;
    if (r==HENKA_SUCCESS) r=henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,width,height});
    if (r==HENKA_SUCCESS) r=henka_engine_set_mouse_capture(engine,false);
    if (r==HENKA_SUCCESS)
    {
        app->viewport=(henka_camera2d_viewport){width,height};
        r=restart(engine,app);
    }
    return r;
}

static void print_events(const henka_play2d* p)
{
    size_t count;
    const henka_play2d_trigger_event* events=henka_play2d_trigger_events(p,&count);
    for (size_t i=0U;i<count;++i)
    {
        if (events[i].kind==HENKA_PLAY2D_TRIGGER_STAY) continue;
        henka_scene_document_id owner;
        int32_t x,y;
        if (henka_scene_document2d_tile_cell(henka_play2d_projection(p),events[i].cell_id,&owner,&x,&y)==HENKA_SUCCESS)
            printf("Trigger %s: layer %llu (%d,%d)\n",events[i].kind==HENKA_PLAY2D_TRIGGER_BEGIN?"begin":"end",
                (unsigned long long)owner,(int)x,(int)y);
    }
}

static void update(henka_engine* engine,double elapsed,void* data)
{
    play_app* app=data;
    if (app->frames && app->submitted==app->frames) {henka_engine_request_exit(engine);return;}
    int width,height;
    henka_result r=henka_engine_get_framebuffer_size(engine,&width,&height);
    if (r==HENKA_SUCCESS && (width<=0 || height<=0))
    {
        if (!app->frames) return;
        r=HENKA_ERROR_INVALID_STATE;
    }
    if (r==HENKA_SUCCESS && (width!=app->viewport.width || height!=app->viewport.height))
    {
        r=henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,width,height});
        if (r==HENKA_SUCCESS) r=henka_play2d_resize(app->view.session,(henka_camera2d_viewport){width,height});
        if (r==HENKA_SUCCESS) app->viewport=(henka_camera2d_viewport){width,height};
    }
    if (r==HENKA_SUCCESS && !app->frames && henka_input_was_key_pressed(engine,HENKA_KEY_ESCAPE))
    {henka_engine_request_exit(engine);return;}
    if (r==HENKA_SUCCESS && !app->frames && henka_input_was_key_pressed(engine,HENKA_KEY_F5))
    {
        const henka_result reset=restart(engine,app);
        if (reset!=HENKA_SUCCESS) fprintf(stderr,"Restart rejected; retaining current session: %s\n",henka_result_to_string(reset));
    }
    if (r==HENKA_SUCCESS && app->frames)
    {
        /* Fixed automation input, independent of host frame time. */
        const henka_controller2d_input input={{1,0},false,false};
        r=henka_play2d_step(app->view.session,input);
        if (r==HENKA_SUCCESS) print_events(app->view.session);
    }
    else if (r==HENKA_SUCCESS)
    {
        henka_controller2d_input input={
            {(float)((int)henka_input_is_key_down(engine,HENKA_KEY_RIGHT)-(int)henka_input_is_key_down(engine,HENKA_KEY_LEFT)),
             (float)((int)henka_input_is_key_down(engine,HENKA_KEY_UP)-(int)henka_input_is_key_down(engine,HENKA_KEY_DOWN))},
            false,henka_input_is_key_down(engine,HENKA_KEY_DOWN)};
        double dropped;
        if (!play2d_clock_offer(&app->clock,elapsed,henka_input_was_key_pressed(engine,HENKA_KEY_UP),&dropped))
            r=HENKA_ERROR_INVALID_ARGUMENT;
        if (r==HENKA_SUCCESS && dropped>0.0) fprintf(stderr,"Play catch-up discarded %.3f seconds\n",dropped);
        for (unsigned i=0U;r==HENKA_SUCCESS && i<PLAY2D_MAX_CATCHUP && play2d_clock_ready(&app->clock);++i)
        {
            input.jump_pressed=app->clock.jump_pending;
            r=henka_play2d_step(app->view.session,input);
            if (r==HENKA_SUCCESS) {play2d_clock_commit(&app->clock);print_events(app->view.session);}
        }
    }
    if (r==HENKA_SUCCESS)
    {
        size_t required;
        r=henka_scene_document2d_submit(engine,henka_play2d_projection(app->view.session),
            app->view.items,app->view.draws,app->view.batches,app->view.capacity,&required);
    }
    if (r!=HENKA_SUCCESS) {app->failure=r;henka_engine_request_exit(engine);return;}
    if (app->frames) ++app->submitted;
}

int main(int argc,char** argv)
{
    play_app app={0};
    if ((argc!=3 && argc!=5) || !argv[1][0] || !argv[2][0] ||
        (argc==5 && (strcmp(argv[3],"--frames")!=0 || !preview_parse_frame_limit(argv[4],&app.frames))))
    {
        fputs("Usage: henka_scene2d_play <root> <scene.hscene> [--frames N]\n",stderr);return 2;
    }
    app.root=argv[1];app.path=argv[2];
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    config.application_name="Henka 2D Play";config.window_width=1000;config.window_height=720;
    config.enable_vsync=true;config.asset_base_path=app.root;config.user_data=&app;
    config.on_initialize=initialize;config.on_update=update;
    puts("Arrows move; Up jumps in platformer mode, Down drops through one-way platforms. F5 restarts from saved scene; Escape exits. No authored writes.");
    henka_result r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (r==HENKA_SUCCESS && app.failure!=HENKA_SUCCESS) r=app.failure;
    if (r==HENKA_SUCCESS && app.frames && app.submitted!=app.frames) r=HENKA_ERROR_INVALID_STATE;
    if (app.view.session)
    {
        henka_play2d_status status;
        if (henka_play2d_get_status(app.view.session,&status)==HENKA_SUCCESS)
            printf("Play ended at tick %llu, position %.3f %.3f\n",(unsigned long long)status.tick,
                (double)status.motion.position.x,(double)status.motion.position.y);
    }
    if (engine) (void)henka_engine_submit_sprites2d(engine,NULL);
    destroy_view(&app.view);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"2D Play: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
