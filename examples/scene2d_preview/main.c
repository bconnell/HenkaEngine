#include <henka/engine.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/scene_document2d.h>

#include <stdio.h>
#include <string.h>

#include "frame_limit.h"

typedef struct preview_view
{
    henka_scene_document2d* projection;
    henka_sprite2d_item* items;
    henka_sprite2d_draw* draws;
    henka_sprite2d_batch* batches;
    size_t capacity;
    henka_camera2d_viewport viewport;
} preview_view;

typedef struct preview_state
{
    const char* root;
    const char* relative_path;
    preview_view view;
    uint32_t frame_limit, submitted;
    henka_result failure;
} preview_state;

static void view_destroy(preview_view* v)
{
    henka_scene_document2d_destroy(v->projection);
    henka_free(v->batches);
    henka_free(v->draws);
    henka_free(v->items);
    *v = (preview_view){0};
}

static henka_result reload_view(henka_engine* engine, preview_state* s, henka_camera2d_viewport viewport)
{
    henka_scene_document* document = NULL;
    preview_view next = {0};
    henka_result r = henka_scene_document_create(&document);
    if (r == HENKA_SUCCESS) r = henka_scene_document_load_file(document, s->root, s->relative_path);
    if (r == HENKA_SUCCESS) r = henka_scene_document2d_create(document,
        henka_engine_get_asset_manager(engine), viewport, &next.projection);
    if (r == HENKA_SUCCESS) r = henka_scene_collect_sprite2d(henka_scene_document2d_scene(next.projection),
        NULL, 0U, &next.capacity);
    henka_scene_document_destroy(document);
    if (r == HENKA_SUCCESS && next.capacity > HENKA_SCENE_DOCUMENT_MAX_OBJECTS) r = HENKA_ERROR_LIMIT;
    if (r == HENKA_SUCCESS && next.capacity != 0U)
    {
        next.items = henka_calloc(next.capacity, sizeof(*next.items));
        next.draws = henka_calloc(next.capacity, sizeof(*next.draws));
        next.batches = henka_calloc(next.capacity, sizeof(*next.batches));
        if (!next.items || !next.draws || !next.batches) r = HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (r == HENKA_SUCCESS) r = henka_engine_submit_sprites2d(engine, NULL);
    if (r == HENKA_SUCCESS)
    {
        next.viewport = viewport;
        view_destroy(&s->view);
        s->view = next;
        printf("Loaded %zu sprite objects from %s\n", s->view.capacity, s->relative_path);
        fflush(stdout);
    }
    else view_destroy(&next);
    return r;
}

static henka_result setup(henka_engine* engine, void* user_data)
{
    preview_state* s = user_data;
    int width, height;
    henka_result r = henka_engine_get_framebuffer_size(engine, &width, &height);
    if (r == HENKA_SUCCESS && (width <= 0 || height <= 0)) r = HENKA_ERROR_INVALID_STATE;
    if (r == HENKA_SUCCESS) r = henka_engine_set_scene_viewport(engine, (henka_viewport){0, 0, width, height});
    if (r == HENKA_SUCCESS) r = reload_view(engine, s, (henka_camera2d_viewport){width, height});
    return r;
}

static void select_at_cursor(henka_engine* engine, preview_state* s)
{
    int ww, wh;
    if (henka_engine_get_window_size(engine, &ww, &wh) != HENKA_SUCCESS || ww <= 0 || wh <= 0) return;
    const henka_vec2 mouse = henka_input_get_mouse_position(engine);
    const henka_vec2 screen = {(float)((double)mouse.x * s->view.viewport.width / ww),
        (float)((double)mouse.y * s->view.viewport.height / wh)};
    const henka_scene* scene = henka_scene_document2d_scene(s->view.projection);
    henka_entity entity;
    size_t required;
    henka_result r = henka_scene_pick_sprite2d(scene, s->view.viewport, screen,
        s->view.items, s->view.draws, s->view.batches, s->view.capacity, &required, &entity);
    if (r == HENKA_SUCCESS && entity != HENKA_INVALID_ENTITY)
    {
        henka_scene_document_id id;
        r = henka_scene_document2d_object(s->view.projection, entity, &id);
        if (r == HENKA_SUCCESS)
        {
            const char* name = henka_scene_get_entity_name(scene, entity);
            printf("Selected object %llu (%s)\n", (unsigned long long)id, name ? name : "");
        }
    }
    else if (r == HENKA_SUCCESS) puts("No sprite selected");
    if (r != HENKA_SUCCESS) fprintf(stderr, "Selection failed: %s\n", henka_result_to_string(r));
    fflush(stdout);
}

static void update(henka_engine* engine, double elapsed, void* user_data)
{
    preview_state* s = user_data;
    int width, height;
    size_t required;
    (void)elapsed;
    /* The prior queued frame has completed before the next update. */
    if (s->frame_limit != 0U && s->submitted == s->frame_limit)
    {
        henka_engine_request_exit(engine);
        return;
    }
    henka_result r = henka_engine_get_framebuffer_size(engine, &width, &height);
    if (r == HENKA_SUCCESS && (width <= 0 || height <= 0))
    {
        if (s->frame_limit == 0U) return;
        r = HENKA_ERROR_INVALID_STATE;
    }
    if (r == HENKA_SUCCESS &&
        (s->view.viewport.width != width || s->view.viewport.height != height))
    {
        r = henka_engine_set_scene_viewport(engine, (henka_viewport){0, 0, width, height});
        if (r == HENKA_SUCCESS) r = henka_scene_document2d_resize(s->view.projection,
            (henka_camera2d_viewport){width, height});
        if (r == HENKA_SUCCESS) s->view.viewport = (henka_camera2d_viewport){width, height};
    }
    if (r == HENKA_SUCCESS && s->frame_limit == 0U)
    {
        if (henka_input_was_key_pressed(engine, HENKA_KEY_F5))
        {
            const henka_result reload = reload_view(engine, s, s->view.viewport);
            if (reload != HENKA_SUCCESS)
                fprintf(stderr, "Reload rejected; retaining existing scene: %s\n", henka_result_to_string(reload));
        }
        if (henka_input_was_mouse_button_pressed(engine, HENKA_MOUSE_BUTTON_LEFT))
            select_at_cursor(engine, s);
    }
    if (r == HENKA_SUCCESS) r = henka_scene_document2d_submit(engine, s->view.projection,
        s->view.items, s->view.draws, s->view.batches, s->view.capacity, &required);
    if (r != HENKA_SUCCESS)
    {
        s->failure = r;
        henka_engine_request_exit(engine);
        return;
    }
    if (s->frame_limit != 0U) ++s->submitted;
}

int main(int argc, char** argv)
{
    preview_state state = {0};
    henka_engine* engine = NULL;
    henka_engine_config config = {0};
    if ((argc != 3 && argc != 5) || !argv[1][0] || !argv[2][0] ||
        (argc == 5 && (strcmp(argv[3], "--frames") != 0 ||
            !preview_parse_frame_limit(argv[4], &state.frame_limit))))
    {
        fprintf(stderr, "Usage: henka_scene2d_preview <project-root> <relative.hscene> [--frames 1..100000]\n");
        return 2;
    }
    state.root = argv[1];
    state.relative_path = argv[2];
    config.application_name = "Henka 2D Scene Preview";
    config.window_width = 1000;
    config.window_height = 720;
    config.enable_vsync = true;
    config.asset_base_path = state.root;
    config.on_initialize = setup;
    config.on_update = update;
    config.user_data = &state;
    puts("Read-only scene preview. Click a sprite to inspect its object ID in this console; F5 reloads; Escape closes.");
    henka_result r = henka_engine_create(&config, &engine);
    if (r == HENKA_SUCCESS) r = henka_engine_run(engine);
    if (r == HENKA_SUCCESS && state.failure != HENKA_SUCCESS) r = state.failure;
    if (r == HENKA_SUCCESS && state.frame_limit != 0U && state.submitted != state.frame_limit)
        r = HENKA_ERROR_INVALID_STATE;
    if (engine) (void)henka_engine_submit_sprites2d(engine, NULL);
    view_destroy(&state.view);
    if (engine) henka_engine_destroy(engine);
    if (r != HENKA_SUCCESS) fprintf(stderr, "Preview failed: %s\n", henka_result_to_string(r));
    return r == HENKA_SUCCESS ? 0 : 1;
}
