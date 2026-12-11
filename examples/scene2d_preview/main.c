#include <henka/engine.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/scene_document2d.h>

#include <stdio.h>
#include <string.h>

#include "preview_tile_layer.h"
#include "edit_history.h"
#include "preview_navigation.h"
#include "play_clock.h"

typedef struct preview_view
{
    henka_scene_document2d* projection;
    henka_sprite2d_item* items;
    henka_sprite2d_draw* draws;
    henka_sprite2d_batch* batches;
    size_t capacity,scene_count,document_count,texture_count;
    uint64_t external_tile_key;
    henka_sprite2d_texture_binding* textures;
    henka_camera2d_viewport viewport;
    henka_camera authored_camera;
    play2d_clock particle_clock;
    bool particles_paused;
} preview_view;

typedef struct preview_state
{
    const char* root;
    const char* relative_path;
    preview_view view;
    preview_options options;
    preview_tile_layer tiles;
    uint32_t frame_limit, submitted;
    henka_result failure;
    bool editing;
    henka_scene_document* document;
    henka_scene_document* saved;
    henka_scene_document_id selected;
    preview_edit_history history;
} preview_state;

static void view_destroy(preview_view* v)
{
    henka_scene_document2d_destroy(v->projection);
    henka_free(v->textures);
    henka_free(v->batches);
    henka_free(v->draws);
    henka_free(v->items);
    *v = (preview_view){0};
}

static henka_result build_view(henka_engine* engine, const henka_scene_document* document,
    const char* root,henka_camera2d_viewport viewport, const preview_tile_layer* tiles, preview_view* out)
{
    preview_view next = {0};
    henka_result r = henka_scene_document2d_create_with_root(document,
        henka_engine_get_asset_manager(engine),root,viewport,&next.projection);
    if (r == HENKA_SUCCESS) r = henka_scene_get_camera(henka_scene_document2d_scene(next.projection), &next.authored_camera);
    if (r == HENKA_SUCCESS) r = henka_scene_collect_sprite2d(henka_scene_document2d_scene(next.projection),
        NULL, 0U, &next.scene_count);
    if (r == HENKA_SUCCESS && next.scene_count > HENKA_SCENE_DOCUMENT_MAX_OBJECTS) r = HENKA_ERROR_LIMIT;
    if (r==HENKA_SUCCESS) r=henka_scene_document2d_collect(next.projection,NULL,0U,&next.document_count);
    if (r==HENKA_SUCCESS) r=henka_scene_document2d_max_items(next.projection,&next.capacity);
    if (r==HENKA_SUCCESS && tiles->count>HENKA_SPRITE2D_MAX_DRAWS-next.capacity) r=HENKA_ERROR_LIMIT;
    if (r==HENKA_SUCCESS) next.capacity+=tiles->count;
    if (r == HENKA_SUCCESS && next.capacity != 0U)
    {
        next.items = henka_calloc(next.capacity, sizeof(*next.items));
        next.draws = henka_calloc(next.capacity, sizeof(*next.draws));
        next.batches = henka_calloc(next.capacity, sizeof(*next.batches));
        if (!next.items || !next.draws || !next.batches) r = HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (r==HENKA_SUCCESS)
    {
        size_t count=0U;
        r=henka_scene_document2d_collect(next.projection,next.items,next.document_count,&count);
        if (r==HENKA_SUCCESS && count!=next.document_count) r=HENKA_ERROR_INVALID_STATE;
    }
    if (r==HENKA_SUCCESS && tiles->texture.texture)
    {
        const henka_scene* scene=henka_scene_document2d_scene(next.projection);
        size_t scene_textures=0U;
        for (size_t i=0U;r==HENKA_SUCCESS && i<next.document_count;++i)
            if (next.items[i].entity_id>=PREVIEW_TILE_ID_BASE) r=HENKA_ERROR_INVALID_STATE;
        const henka_sprite2d_texture_binding* bindings=henka_scene_document2d_textures(next.projection,&scene_textures);
        if (r==HENKA_SUCCESS)
        {
            next.textures=henka_calloc(scene_textures+1U,sizeof(*next.textures));
            if (!next.textures) r=HENKA_ERROR_OUT_OF_MEMORY;
        }
        if (r==HENKA_SUCCESS)
        {
            uint64_t tile_key=tiles->texture.key;
            if (scene_textures) memcpy(next.textures,bindings,scene_textures*sizeof(*bindings));
            next.texture_count=scene_textures;
            for (size_t i=0U;i<scene_textures;++i)
                if (bindings[i].texture==tiles->texture.texture) {tile_key=bindings[i].key;break;}
            if (tile_key==tiles->texture.key) next.textures[next.texture_count++]=tiles->texture;
            next.external_tile_key=tile_key;
            for (size_t i=0U;i<tiles->count;++i)
            {
                next.items[next.document_count+i]=tiles->items[i];
                next.items[next.document_count+i].texture_key=tile_key;
            }
            henka_camera camera;
            size_t draws,batches;
            r=henka_scene_get_camera(scene,&camera);
            if (r==HENKA_SUCCESS) r=henka_sprite2d_prepare(&camera,viewport,next.items,next.document_count+tiles->count,
                next.draws,next.batches,next.capacity,&draws,&batches);
        }
    }
    if (r == HENKA_SUCCESS)
    {
        next.viewport = viewport;
        *out = next;
    }
    else view_destroy(&next);
    return r;
}

static henka_result reload_view(henka_engine* engine, preview_state* s, henka_camera2d_viewport viewport)
{
    henka_scene_document* document = NULL;
    henka_scene_document* saved = NULL;
    preview_view next = {0};
    preview_tile_layer tiles={0};
    henka_result r = henka_scene_document_create(&document);
    if (r == HENKA_SUCCESS) r = henka_scene_document_load_file(document, s->root, s->relative_path);
    if (r == HENKA_SUCCESS && s->editing) r = henka_scene_document_create(&saved);
    if (r == HENKA_SUCCESS && s->editing) r = henka_scene_document_copy(saved, document);
    if (r==HENKA_SUCCESS) r=preview_tile_layer_load(henka_engine_get_asset_manager(engine),s->root,&s->options,&tiles);
    if (r == HENKA_SUCCESS) r = build_view(engine,document,s->root,viewport,&tiles,&next);
    if (r == HENKA_SUCCESS) r = henka_engine_submit_sprites2d(engine, NULL);
    if (r == HENKA_SUCCESS)
    {
        view_destroy(&s->view);
        s->view = next;
        preview_tile_layer_destroy(&s->tiles);
        s->tiles=tiles;
        henka_scene_document_destroy(s->document);
        henka_scene_document_destroy(s->saved);
        s->document = s->editing ? document : NULL;
        s->saved = saved;
        if (!s->editing) henka_scene_document_destroy(document);
        s->selected = HENKA_INVALID_SCENE_DOCUMENT_ID;
        s->history = (preview_edit_history){0};
        printf("Loaded %zu sprite objects, %zu document tiles and %zu preview-only tiles (%s)\n",
            s->view.scene_count,henka_scene_document2d_tile_count(s->view.projection),s->tiles.count,s->relative_path);
        fflush(stdout);
    }
    else
    {
        view_destroy(&next);
        preview_tile_layer_destroy(&tiles);
        henka_scene_document_destroy(saved);
        henka_scene_document_destroy(document);
    }
    return r;
}

typedef struct edit_context { henka_engine* engine; preview_state* state; } edit_context;

static henka_result apply_edit(void* context, const preview_edit_value* value)
{
    edit_context* c = context;
    preview_state* s = c->state;
    henka_scene_document* candidate = NULL;
    henka_scene_document_object object;
    preview_view next = {0};
    henka_result r = henka_scene_document_create(&candidate);
    if (r == HENKA_SUCCESS) r = henka_scene_document_copy(candidate, s->document);
    if (r == HENKA_SUCCESS) r = henka_scene_document_get_object(candidate, value->id, &object);
    if (r == HENKA_SUCCESS && !object.sprite2d.enabled && !object.tilemap2d.enabled) r = HENKA_ERROR_INVALID_STATE;
    if (r == HENKA_SUCCESS)
    {
        object.transform = value->transform;
        if (object.tilemap2d.enabled)
        {
            object.tilemap2d.layer=value->layer;
            object.tilemap2d.order=value->order;
        }
        else
        {
            object.sprite2d.region.pivot = value->pivot;
            object.sprite2d.region.flip_x = value->flip_x;
            object.sprite2d.region.flip_y = value->flip_y;
            object.sprite2d.tint.w = value->opacity;
            object.sprite2d.layer = value->layer;
            object.sprite2d.order = value->order;
        }
        object.visible = value->visible;
        r = henka_scene_document_set_object(candidate, &object);
    }
    if (r == HENKA_SUCCESS) r = build_view(c->engine,candidate,s->root,s->view.viewport,&s->tiles,&next);
    /* Editing must not jump the inspection camera back to its authored pose. */
    henka_camera inspection;
    if (r == HENKA_SUCCESS) r = henka_scene_get_camera(henka_scene_document2d_scene(s->view.projection), &inspection);
    if (r == HENKA_SUCCESS) r = henka_scene_document2d_set_view_camera(next.projection, &inspection, next.viewport);
    if (r == HENKA_SUCCESS) r=henka_scene_document2d_set_particle_tick(next.projection,
        henka_scene_document2d_particle_tick(s->view.projection));
    next.particle_clock=s->view.particle_clock;
    next.particles_paused=s->view.particles_paused;
    if (r == HENKA_SUCCESS) r = henka_engine_submit_sprites2d(c->engine, NULL);
    if (r == HENKA_SUCCESS)
    {
        view_destroy(&s->view);
        s->view = next;
        henka_scene_document_destroy(s->document);
        s->document = candidate;
        s->selected = value->id;
    }
    else
    {
        view_destroy(&next);
        henka_scene_document_destroy(candidate);
    }
    return r;
}

static henka_result save_edits(preview_state* s)
{
    henka_scene_document* disk = NULL;
    henka_scene_document* replacement = NULL;
    bool equal = false;
    henka_result r = henka_scene_document_create(&disk);
    if (r == HENKA_SUCCESS) r = henka_scene_document_load_file(disk, s->root, s->relative_path);
    if (r == HENKA_SUCCESS) r = henka_scene_document_content_equal(s->saved, disk, &equal);
    henka_scene_document_destroy(disk);
    if (r == HENKA_SUCCESS && !equal) return HENKA_ERROR_INVALID_STATE;
    if (r == HENKA_SUCCESS) r = henka_scene_document_create(&replacement);
    if (r == HENKA_SUCCESS) r = henka_scene_document_copy(replacement, s->document);
    if (r == HENKA_SUCCESS) r = henka_scene_document_save_file(s->document, s->root, s->relative_path);
    if (r == HENKA_SUCCESS)
    {
        henka_scene_document_destroy(s->saved);
        s->saved = replacement;
        preview_history_saved(&s->history);
    }
    else henka_scene_document_destroy(replacement);
    return r;
}

static bool close_requested(henka_engine* engine, void* user_data)
{
    preview_state* s = user_data;
    (void)engine;
    if (s->editing && preview_history_dirty(&s->history))
    {
        fputs("Unsaved edits. F2 saves; Ctrl+F3 discards and reloads. Close again when clean.\n", stderr);
        return false;
    }
    return true;
}

/* Keyboard traversal includes hidden sprites, which geometric picking
 * deliberately cannot select. Selection remains a persistent object ID. */
static henka_result select_next(preview_state* s)
{
    const size_t count=henka_scene_document_get_object_count(s->document);
    henka_scene_document_id first=HENKA_INVALID_SCENE_DOCUMENT_ID;
    bool after=s->selected==HENKA_INVALID_SCENE_DOCUMENT_ID;
    for (size_t i=0;i<count;++i)
    {
        henka_scene_document_object o;
        const henka_result r=henka_scene_document_get_object_at(s->document,i,&o);
        if (r!=HENKA_SUCCESS) return r;
        if (!o.sprite2d.enabled && !o.tilemap2d.enabled) continue;
        if (first==HENKA_INVALID_SCENE_DOCUMENT_ID) first=o.id;
        if (after)
        {
            s->selected=o.id;
            printf("Selected object %llu (%s)%s\n",(unsigned long long)o.id,o.name,o.visible?"":" (hidden)");
            return HENKA_SUCCESS;
        }
        if (o.id==s->selected) after=true;
    }
    s->selected=first;
    printf("Selected object %llu\n",(unsigned long long)first);
    return HENKA_SUCCESS;
}

static void edit_controls(henka_engine* engine, preview_state* s)
{
    edit_context context = {engine, s};
    henka_result r = HENKA_SUCCESS;
    const bool ctrl = henka_input_is_key_down(engine, HENKA_KEY_LEFT_CTRL);
    if (henka_input_was_key_pressed(engine, HENKA_KEY_F2))
    {
        if (preview_history_dirty(&s->history)) r = save_edits(s);
    }
    else if (ctrl && henka_input_was_key_pressed(engine, HENKA_KEY_F3))
        r = reload_view(engine, s, s->view.viewport);
    else if (ctrl && henka_input_was_key_pressed(engine, HENKA_KEY_Z))
        r = preview_history_step(&s->history, false, apply_edit, &context);
    else if (ctrl && henka_input_was_key_pressed(engine, HENKA_KEY_Y))
        r = preview_history_step(&s->history, true, apply_edit, &context);
    else if (!ctrl && henka_input_was_key_pressed(engine,HENKA_KEY_TAB)) r=select_next(s);
    else if (!ctrl && s->selected != HENKA_INVALID_SCENE_DOCUMENT_ID)
    {
        henka_scene_document_object o;
        r = henka_scene_document_get_object(s->document, s->selected, &o);
        if (r == HENKA_SUCCESS && (o.sprite2d.enabled || o.tilemap2d.enabled))
        {
            const bool tile=o.tilemap2d.enabled;
            const preview_edit_value before = tile ?
                (preview_edit_value){o.id,o.transform,{0.5f,0.5f},1.0f,o.tilemap2d.layer,o.tilemap2d.order,o.visible,false,false} :
                (preview_edit_value){o.id,o.transform,o.sprite2d.region.pivot,o.sprite2d.tint.w,
                    o.sprite2d.layer,o.sprite2d.order,o.visible,o.sprite2d.region.flip_x,o.sprite2d.region.flip_y};
            preview_edit_value after = before;
            const bool shift=henka_input_is_key_down(engine,HENKA_KEY_LEFT_SHIFT);
            const bool alt=henka_input_is_key_down(engine,HENKA_KEY_LEFT_ALT);
            const float delta=shift?1.0f:0.1f;
            const float dx=(henka_input_was_key_pressed(engine,HENKA_KEY_RIGHT)?1.0f:0.0f)-
                (henka_input_was_key_pressed(engine,HENKA_KEY_LEFT)?1.0f:0.0f);
            const float dy=(henka_input_was_key_pressed(engine,HENKA_KEY_UP)?1.0f:0.0f)-
                (henka_input_was_key_pressed(engine,HENKA_KEY_DOWN)?1.0f:0.0f);
            if (alt && !tile)
            {
                const float pivot_step=shift?0.25f:0.05f;
                after.pivot.x=fmaxf(0.0f,fminf(1.0f,after.pivot.x+dx*pivot_step));
                after.pivot.y=fmaxf(0.0f,fminf(1.0f,after.pivot.y-dy*pivot_step));
            }
            else
            {
                after.transform.position.x+=dx*delta;
                after.transform.position.y+=dy*delta;
            }
            const float rotation=(float)(PREVIEW_EDIT_PI/(shift?4.0:12.0))*
                ((henka_input_was_key_pressed(engine,HENKA_KEY_A)?1.0f:0.0f)-
                 (henka_input_was_key_pressed(engine,HENKA_KEY_D)?1.0f:0.0f));
            const bool grow=henka_input_was_key_pressed(engine,HENKA_KEY_R);
            const bool shrink=henka_input_was_key_pressed(engine,HENKA_KEY_F);
            const float factor=grow==shrink?1.0f:grow?1.25f:0.8f;
            const float sx=shift&&!alt?1.0f:factor,sy=alt&&!shift?1.0f:factor;
            r=preview_edit_adjust_pose(&after,tile?0.0f:rotation,sx,sy);
            if (!tile && henka_input_was_key_pressed(engine,HENKA_KEY_X)) after.flip_x=!after.flip_x;
            if (!tile && henka_input_was_key_pressed(engine,HENKA_KEY_Y)) after.flip_y=!after.flip_y;
            const float opacity_step=(henka_input_was_key_pressed(engine,HENKA_KEY_M)?0.1f:0.0f)-
                (henka_input_was_key_pressed(engine,HENKA_KEY_G)?0.1f:0.0f);
            if (!tile) after.opacity=fmaxf(0.0f,fminf(1.0f,after.opacity+opacity_step));
            if (henka_input_was_key_pressed(engine, HENKA_KEY_Q) && after.layer > INT32_MIN) --after.layer;
            if (henka_input_was_key_pressed(engine, HENKA_KEY_E) && after.layer < INT32_MAX) ++after.layer;
            if (henka_input_was_key_pressed(engine, HENKA_KEY_S) && after.order > INT32_MIN) --after.order;
            if (henka_input_was_key_pressed(engine, HENKA_KEY_W) && after.order < INT32_MAX) ++after.order;
            if (henka_input_was_key_pressed(engine, HENKA_KEY_H)) after.visible = !after.visible;
            if (r == HENKA_SUCCESS) r = preview_history_edit(&s->history, &before, &after, apply_edit, &context);
        }
    }
    if (r != HENKA_SUCCESS) fprintf(stderr, "Edit/save rejected: %s\n", henka_result_to_string(r));
}

static henka_result setup(henka_engine* engine, void* user_data)
{
    preview_state* s = user_data;
    int width, height;
    henka_result r = henka_engine_get_framebuffer_size(engine, &width, &height);
    if (r == HENKA_SUCCESS && (width <= 0 || height <= 0)) r = HENKA_ERROR_INVALID_STATE;
    if (r == HENKA_SUCCESS) r = henka_engine_set_scene_viewport(engine, (henka_viewport){0, 0, width, height});
    if (r == HENKA_SUCCESS) r = henka_engine_set_mouse_capture(engine, false);
    if (r == HENKA_SUCCESS) r = reload_view(engine, s, (henka_camera2d_viewport){width, height});
    return r;
}

/* Refresh only the active item range. Repeated backgrounds may change its
 * count when the camera moves; the external overlay follows that range. */
static henka_result refresh_items(preview_view* v,const preview_tile_layer* tiles)
{
    if (tiles->count>v->capacity) return HENKA_ERROR_INVALID_STATE;
    size_t count=0U;
    henka_result r=henka_scene_document2d_collect(v->projection,v->items,v->capacity-tiles->count,&count);
    if (r!=HENKA_SUCCESS) return r;
    if (count>v->capacity-tiles->count) return HENKA_ERROR_LIMIT;
    for (size_t i=0U;i<tiles->count;++i)
    {
        v->items[count+i]=tiles->items[i];
        v->items[count+i].texture_key=v->external_tile_key;
    }
    v->document_count=count;return HENKA_SUCCESS;
}

static void select_at_cursor(henka_engine* engine, preview_state* s)
{
    int ww, wh;
    if (henka_engine_get_window_size(engine, &ww, &wh) != HENKA_SUCCESS || ww <= 0 || wh <= 0) return;
    const henka_vec2 mouse = henka_input_get_mouse_position(engine);
    preview_pointer pointer;
    if (!preview_scale_pointer(mouse.x,mouse.y,ww,wh,s->view.viewport.width,s->view.viewport.height,true,&pointer)) return;
    const henka_vec2 screen = {pointer.x,pointer.y};
    const henka_scene* scene = henka_scene_document2d_scene(s->view.projection);
    henka_entity entity=HENKA_INVALID_ENTITY;
    size_t required;
    henka_result r;
    if (s->view.textures || henka_scene_document2d_tile_count(s->view.projection) ||
        henka_scene_document2d_has_parallax(s->view.projection) || henka_scene_document2d_has_particles(s->view.projection))
    {
        henka_camera camera;
        size_t draws,batches,hit=SIZE_MAX;
        r=refresh_items(&s->view,&s->tiles);
        if (r==HENKA_SUCCESS) r=henka_scene_get_camera(scene,&camera);
        if (r==HENKA_SUCCESS) r=henka_sprite2d_prepare(&camera,s->view.viewport,s->view.items,s->view.document_count+s->tiles.count,
            s->view.draws,s->view.batches,s->view.capacity,&draws,&batches);
        if (r==HENKA_SUCCESS) r=henka_sprite2d_pick(&camera,s->view.viewport,screen,s->view.draws,draws,&hit);
        if (r==HENKA_SUCCESS && hit!=SIZE_MAX)
        {
            const henka_sprite2d_draw* draw=&s->view.draws[hit];
            if (draw->source_index>=s->view.document_count)
            {
                const uint64_t cell=draw->entity_id-PREVIEW_TILE_ID_BASE;
                const int32_t x=(int32_t)(cell%PREVIEW_TILE_ID_SIDE)-HENKA_TILEMAP2D_COORD_LIMIT;
                const int32_t y=(int32_t)(cell/PREVIEW_TILE_ID_SIDE)-HENKA_TILEMAP2D_COORD_LIMIT;
                s->selected=HENKA_INVALID_SCENE_DOCUMENT_ID;
                printf("Tile (%d,%d), read-only in scene preview\n",(int)x,(int)y);
                fflush(stdout);return;
            }
            henka_scene_document_id resolved;
            if (henka_scene_document2d_object(s->view.projection,(henka_entity)draw->entity_id,&resolved)==HENKA_SUCCESS)
                entity=(henka_entity)draw->entity_id;
            else
            {
                henka_scene_document_id layer;
                int32_t x,y;
                r=henka_scene_document2d_tile_cell(s->view.projection,draw->entity_id,&layer,&x,&y);
                if (r==HENKA_SUCCESS)
                {
                    s->selected=layer;
                    printf("Tile (%d,%d) in layer object %llu\n",(int)x,(int)y,(unsigned long long)layer);
                    fflush(stdout);return;
                }
            }
        }
    }
    else r=henka_scene_pick_sprite2d(scene,s->view.viewport,screen,
        s->view.items,s->view.draws,s->view.batches,s->view.capacity,&required,&entity);
    if (r == HENKA_SUCCESS && entity != HENKA_INVALID_ENTITY)
    {
        henka_scene_document_id id;
        r = henka_scene_document2d_object(s->view.projection, entity, &id);
        if (r == HENKA_SUCCESS)
        {
            s->selected = id;
            const char* name = henka_scene_get_entity_name(scene, entity);
            printf("Selected object %llu (%s)\n", (unsigned long long)id, name ? name : "");
        }
    }
    else if (r == HENKA_SUCCESS) { s->selected = HENKA_INVALID_SCENE_DOCUMENT_ID; puts("No sprite selected"); }
    if (r != HENKA_SUCCESS) fprintf(stderr, "Selection failed: %s\n", henka_result_to_string(r));
    fflush(stdout);
}

static void navigate_view(henka_engine* engine, preview_view* view)
{
    if (henka_input_was_key_pressed(engine,HENKA_KEY_HOME))
    {
        const henka_result reset=henka_scene_document2d_set_view_camera(view->projection,&view->authored_camera,view->viewport);
        if (reset!=HENKA_SUCCESS) fprintf(stderr,"Camera reset rejected: %s\n",henka_result_to_string(reset));
        return;
    }
    const bool pan=henka_input_is_mouse_button_down(engine,HENKA_MOUSE_BUTTON_MIDDLE) &&
        !henka_input_was_mouse_button_pressed(engine,HENKA_MOUSE_BUTTON_MIDDLE);
    const float wheel=henka_input_get_mouse_wheel_delta(engine).y;
    if (!pan && wheel==0.0f) return;
    int ww,wh;
    if (henka_engine_get_window_size(engine,&ww,&wh)!=HENKA_SUCCESS) return;
    const henka_vec2 mouse=henka_input_get_mouse_position(engine);
    preview_pointer anchor;
    if (!preview_scale_pointer(mouse.x,mouse.y,ww,wh,view->viewport.width,view->viewport.height,true,&anchor)) return;
    henka_camera camera;
    henka_result r=henka_scene_get_camera(henka_scene_document2d_scene(view->projection),&camera);
    bool changed=false;
    if (r==HENKA_SUCCESS && pan)
    {
        const henka_vec2 delta=henka_input_get_mouse_delta(engine);
        preview_pointer movement;
        if (preview_scale_pointer(delta.x,delta.y,ww,wh,view->viewport.width,view->viewport.height,false,&movement) &&
            (movement.x!=0.0f || movement.y!=0.0f))
        {
            r=henka_camera2d_pan(&camera,view->viewport,(henka_vec2){movement.x,movement.y});
            changed=r==HENKA_SUCCESS;
        }
    }
    if (r==HENKA_SUCCESS && wheel!=0.0f)
    {
        float factor;
        if (preview_wheel_factor(wheel,&factor) && factor!=1.0f)
        {
            r=henka_camera2d_zoom_at(&camera,view->viewport,(henka_vec2){anchor.x,anchor.y},factor,0.001f,1000000.0f);
            changed=r==HENKA_SUCCESS;
        }
    }
    if (r==HENKA_SUCCESS && changed)
        r=henka_scene_document2d_set_view_camera(view->projection,&camera,view->viewport);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Camera navigation rejected: %s\n",henka_result_to_string(r));
}

static henka_result preview_particles(henka_engine* engine,preview_state* s,double elapsed)
{
    preview_view* v=&s->view;
    if (!henka_scene_document2d_has_particles(v->projection)) return HENKA_SUCCESS;
    uint64_t tick=henka_scene_document2d_particle_tick(v->projection);
    if (s->frame_limit)
        return tick==UINT64_MAX?HENKA_ERROR_LIMIT:henka_scene_document2d_set_particle_tick(v->projection,tick+1U);
    /* F6/F7 are dedicated effect preview controls. Check existing editor
     * controls first; the presentation clock is not authored history. */
    if (henka_input_was_key_pressed(engine,HENKA_KEY_F6))
    {
        v->particles_paused=!v->particles_paused;
        v->particle_clock=(play2d_clock){0};
        printf("Particle preview %s at tick %llu\n",v->particles_paused?"paused":"running",(unsigned long long)tick);
        return HENKA_SUCCESS;
    }
    if (henka_input_was_key_pressed(engine,HENKA_KEY_F7))
    {
        const henka_result r=henka_scene_document2d_set_particle_tick(v->projection,0U);
        if (r==HENKA_SUCCESS) v->particle_clock=(play2d_clock){0};
        return r;
    }
    if (v->particles_paused) return HENKA_SUCCESS;
    double dropped;
    play2d_clock candidate=v->particle_clock;
    if (!play2d_clock_offer(&candidate,elapsed,false,&dropped)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (dropped>0) fprintf(stderr,"Particle preview discarded %.3f seconds of backlog\n",dropped);
    for (unsigned i=0;i<PLAY2D_MAX_CATCHUP && play2d_clock_ready(&candidate);++i)
    {
        if (tick==UINT64_MAX) return HENKA_ERROR_LIMIT;
        ++tick;play2d_clock_commit(&candidate);
    }
    const henka_result r=henka_scene_document2d_set_particle_tick(v->projection,tick);
    if (r==HENKA_SUCCESS) v->particle_clock=candidate;
    return r;
}

static void update(henka_engine* engine, double elapsed, void* user_data)
{
    preview_state* s = user_data;
    int width, height;
    size_t required;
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
            const henka_result reload = s->editing && preview_history_dirty(&s->history) ?
                HENKA_ERROR_INVALID_STATE : reload_view(engine, s, s->view.viewport);
            if (reload != HENKA_SUCCESS)
                fprintf(stderr, "Reload rejected; retaining existing scene: %s\n", henka_result_to_string(reload));
        }
        navigate_view(engine,&s->view);
        if (henka_input_was_mouse_button_pressed(engine, HENKA_MOUSE_BUTTON_LEFT))
            select_at_cursor(engine, s);
        if (s->editing) edit_controls(engine, s);
    }
    if (r==HENKA_SUCCESS) r=preview_particles(engine,s,elapsed);
    if (r==HENKA_SUCCESS && s->view.textures)
    {
        henka_camera camera;
        r=refresh_items(&s->view,&s->tiles);
        if (r==HENKA_SUCCESS) r=henka_scene_get_camera(henka_scene_document2d_scene(s->view.projection),&camera);
        if (r==HENKA_SUCCESS) r=henka_engine_submit_sprite_items2d_lit(engine,&camera,s->view.items,s->view.document_count+s->tiles.count,
            s->view.draws,s->view.batches,s->view.capacity,s->view.textures,s->view.texture_count,
            henka_scene_document2d_lighting(s->view.projection));
    }
    else if (r == HENKA_SUCCESS) r = henka_scene_document2d_submit(engine, s->view.projection,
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
    if (!preview_parse_options(argc,argv,&state.options))
    {
        fprintf(stderr,"Usage: henka_scene2d_preview <project-root> <relative.hscene> [--edit | --frames N] [--tiles <layer.h2tm> <atlas> <tile-width> <tile-height>]\n");
        return 2;
    }
    state.editing=state.options.editing;
    state.frame_limit=state.options.frames;
    state.root = argv[1];
    state.relative_path = argv[2];
    config.application_name = "Henka 2D Scene Preview";
    config.window_width = 1000;
    config.window_height = 720;
    config.enable_vsync = true;
    config.asset_base_path = state.root;
    config.on_initialize = setup;
    config.on_update = update;
    config.on_close_requested = close_requested;
    config.user_data = &state;
    puts(state.editing ? "Edit mode: click/Tab select, arrows move (Shift: 1 unit), Q/E layer, S/W order, H visibility, Ctrl+Z/Y undo/redo, F2 save, Ctrl+F3 discard/reload." :
        "Read-only scene preview. Click a sprite to inspect its object ID in this console; F5 reloads; Escape closes.");
    if (state.editing) puts("A/D rotate sprites (Shift: 45 degrees), R/F scale (Alt: X only, Shift: Y only), Alt+arrows sprite pivot, X/Y sprite flip, G/M sprite opacity. Saved tile layers support movement, cell scale, ordering and visibility.");
    puts("Middle drag pans; wheel zooms at cursor; Home restores the authored camera. Navigation is not saved.");
    henka_result r = henka_engine_create(&config, &engine);
    if (r == HENKA_SUCCESS) r = henka_engine_run(engine);
    if (r == HENKA_SUCCESS && state.failure != HENKA_SUCCESS) r = state.failure;
    if (r == HENKA_SUCCESS && state.frame_limit != 0U && state.submitted != state.frame_limit)
        r = HENKA_ERROR_INVALID_STATE;
    if (engine) (void)henka_engine_submit_sprites2d(engine, NULL);
    view_destroy(&state.view);
    preview_tile_layer_destroy(&state.tiles);
    if (state.editing && preview_history_dirty(&state.history))
    {
        fputs("Unsaved edit session ended without saving.\n", stderr);
        if (r==HENKA_SUCCESS) r=HENKA_ERROR_INVALID_STATE;
    }
    henka_scene_document_destroy(state.document);
    henka_scene_document_destroy(state.saved);
    if (engine) henka_engine_destroy(engine);
    if (r != HENKA_SUCCESS) fprintf(stderr, "Preview failed: %s\n", henka_result_to_string(r));
    return r == HENKA_SUCCESS ? 0 : 1;
}
