#include <henka/scene_document2d.h>
#include <henka/scene_behavior_runtime.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/tilemap2d_atlas.h>
#include <henka/tileset2d_asset.h>
#include <henka/animation2d_asset.h>
#include "scene_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct document2d_entry
{
    henka_scene_document_id id, parent;
    henka_entity entity;
    bool parallax;
    henka_vec2 factor;
    bool repeat_x,repeat_y;
} document2d_entry;

typedef struct document2d_layer
{
    henka_scene_document_id id;
    uint64_t base;
    size_t first,count;
} document2d_layer;

typedef struct document2d_emitter
{
    size_t entry;
    henka_particle2d_config config;
    size_t maximum;
    henka_particle2d_activation activation;
    uint64_t event_id;
    uint64_t epoch;
    bool active;
    henka_particle2d_birth_origin* history;
    size_t history_capacity;
} document2d_emitter;

typedef struct document2d_graph_asset
{
    char path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    henka_animation2d_asset_storage storage;
    henka_animation2d_graph graph;
} document2d_graph_asset;

typedef struct document2d_actor
{
    henka_scene_document_id id;
    henka_entity entity;
    const document2d_graph_asset* asset;
    henka_scene_sprite2d original;
    uint64_t initial_state;
    uint32_t flags;
    henka_document2d_animation_status status;
} document2d_actor;

struct henka_scene_document2d
{
    henka_scene* scene;
    henka_asset_manager* assets;
    size_t count, texture_count;
    bool has_parallax,lighting_enabled;
    henka_light2d_frame* lighting;
    henka_scene_document_id point_ids[HENKA_LIGHT2D_MAX_POINTS];
    henka_scene_document_id occluder_ids[HENKA_LIGHT2D_MAX_OCCLUDERS];
    size_t repeat_count;
    document2d_emitter* emitters;
    size_t emitter_count,particle_maximum;
    uint64_t particle_tick;
    bool particle_play_mode;
    document2d_graph_asset* graphs;
    size_t graph_capacity,graph_count,graph_frames,graph_transitions;
    document2d_actor* actors;
    size_t actor_count;
    henka_vec2 authored_camera_center;
    document2d_entry* entries;
    henka_sprite2d_texture_binding* textures;
    document2d_layer* layers;
    henka_sprite2d_item* tile_items;
    size_t layer_count,tile_count;
    henka_physics2d_box* tile_boxes;
    size_t tile_box_count;
};

#include "scene_document2d_tile_layers.inc"
#include "scene_document2d_graph.inc"

static size_t find_id(const henka_scene_document2d* p, henka_scene_document_id id)
{
    for (size_t i = 0U; i < p->count; ++i)
        if (p->entries[i].id == id) return i;
    return SIZE_MAX;
}

void henka_scene_document2d_destroy(henka_scene_document2d* p)
{
    if (p == NULL) return;
    henka_scene_destroy(p->scene);
    henka_free(p->lighting);
    for (size_t i=0;i<p->emitter_count;++i) henka_free(p->emitters[i].history);
    henka_free(p->emitters);
    for (size_t i=0;i<p->graph_count;++i) document2d_graph_release(&p->graphs[i]);
    henka_free(p->graphs);henka_free(p->actors);
    henka_free(p->tile_boxes);
    henka_free(p->tile_items);
    henka_free(p->layers);
    henka_free(p->textures);
    henka_free(p->entries);
    henka_free(p);
}

static bool supported(const henka_scene_document_object* o,bool allow_behaviors)
{
    henka_scene2d_transform planar;
    return o->source.kind == HENKA_SCENE_DOCUMENT_SOURCE_NONE &&
        !o->renderer.material_override && o->renderer.material_path[0] == '\0' &&
        o->renderer.texture_override_mask == 0U && !o->physics.enabled &&
        !o->character_controller.enabled && !o->audio.enabled &&
        !o->interaction.enabled && (allow_behaviors || o->behavior_count == 0U) &&
        henka_scene2d_transform_decode(&o->transform, &planar) == HENKA_SUCCESS;
}

static henka_result document2d_create_internal(const henka_scene_document* document,
    henka_asset_manager* assets,const char* project_root,henka_camera2d_viewport viewport,
    bool allow_behaviors,henka_scene_document2d** out)
{
    henka_camera camera;
    henka_scene_document2d* p = NULL;
    henka_result result;
    size_t count, sprite_count = 0U, layer_count = 0U, actual_count;
    size_t ambient_count=0U,point_count=0U,blocker_count=0U,emitter_count=0U,actor_count=0U;
    bool player_graph=false;
    if (document == NULL || assets == NULL || out == NULL || *out != NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_scene_document_validate(document);
    if (result != HENKA_SUCCESS) return result;
    if (!henka_scene_document_has_camera(document)) return HENKA_ERROR_INVALID_STATE;
    result = henka_scene_document_get_camera(document, &camera);
    if (result != HENKA_SUCCESS) return result;
    result = henka_camera2d_resize(&camera, viewport);
    if (result != HENKA_SUCCESS) return result;
    count = henka_scene_document_get_object_count(document);
    if (count > HENKA_SCENE_DOCUMENT_MAX_OBJECTS) return HENKA_ERROR_LIMIT;
    for (size_t i = 0U; i < count; ++i)
    {
        henka_scene_document_object o;
        result = henka_scene_document_get_object_at(document, i, &o);
        if (result != HENKA_SUCCESS) return result;
        if (!supported(&o,allow_behaviors)) return HENKA_ERROR_INVALID_STATE;
        if (o.sprite2d.enabled) ++sprite_count;
        if (o.particle2d_enabled) ++emitter_count;
        if (o.animation2d_enabled) ++actor_count;
        if (o.player2d.enabled && o.player2d.animation_path[0]) player_graph=true;
        if (o.tilemap2d.enabled) ++layer_count;
        if (o.light2d.kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT) ++ambient_count;
        if (o.light2d.kind==HENKA_DOCUMENT_LIGHT2D_POINT) ++point_count;
        if (o.light2d.kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER) ++blocker_count;
    }
    if (layer_count>HENKA_SCENE_DOCUMENT2D_MAX_TILE_LAYERS || point_count>HENKA_LIGHT2D_MAX_POINTS ||
        blocker_count>HENKA_LIGHT2D_MAX_OCCLUDERS || emitter_count>HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS ||
        actor_count>HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES) return HENKA_ERROR_LIMIT;
    if (ambient_count>1U || ((point_count || blocker_count) && !ambient_count)) return HENKA_ERROR_INVALID_STATE;
    if ((layer_count || actor_count) && (!project_root || !*project_root)) return HENKA_ERROR_INVALID_ARGUMENT;
    p = henka_calloc(1U, sizeof(*p));
    if (p == NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    p->assets = assets;
    p->authored_camera_center=(henka_vec2){camera.position.x,camera.position.y};
    p->count = count;
    p->graph_capacity=actor_count+(player_graph?1U:0U);
    if (p->graph_capacity) p->graphs=henka_calloc(p->graph_capacity,sizeof(*p->graphs));
    if (actor_count) p->actors=henka_calloc(actor_count,sizeof(*p->actors));
    if ((p->graph_capacity && !p->graphs) || (actor_count && !p->actors))
    {result=HENKA_ERROR_OUT_OF_MEMORY;goto fail;}
    if (emitter_count) p->emitters=henka_calloc(emitter_count,sizeof(*p->emitters));
    if (emitter_count && !p->emitters) {result=HENKA_ERROR_OUT_OF_MEMORY;goto fail;}
    if (ambient_count) p->lighting=henka_calloc(1U,sizeof(*p->lighting));
    if (ambient_count && !p->lighting) {result=HENKA_ERROR_OUT_OF_MEMORY;goto fail;}
    if (count != 0U) p->entries = henka_calloc(count, sizeof(*p->entries));
    if (sprite_count+layer_count != 0U) p->textures = henka_calloc(sprite_count+layer_count, sizeof(*p->textures));
    if (layer_count)
    {
        p->layers=henka_calloc(layer_count,sizeof(*p->layers));
        p->tile_items=henka_calloc(HENKA_SCENE_DOCUMENT2D_MAX_TILE_DRAWS,sizeof(*p->tile_items));
    }
    if ((count != 0U && p->entries == NULL) || (sprite_count+layer_count != 0U && p->textures == NULL) ||
        (layer_count && (!p->layers || !p->tile_items)))
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto fail;
    }
    result = henka_scene_create(&p->scene);
    if (result != HENKA_SUCCESS) goto fail;
    result = henka_scene_set_camera(p->scene, &camera);
    if (result != HENKA_SUCCESS) goto fail;
    for (size_t i = 0U; i < count; ++i)
    {
        henka_scene_document_object o;
        result = henka_scene_document_get_object_at(document, i, &o);
        if (result != HENKA_SUCCESS) goto fail;
        if (p->lighting && o.light2d.kind!=HENKA_DOCUMENT_LIGHT2D_NONE)
        {
            const henka_scene_document_light2d* l=&o.light2d;
            const henka_vec2 position={o.transform.position.x,o.transform.position.y};
            if (l->kind==HENKA_DOCUMENT_LIGHT2D_AMBIENT)
            {
                p->lighting->ambient=l->color;
                p->lighting->minimum_layer=l->minimum_layer;p->lighting->maximum_layer=l->maximum_layer;
                p->lighting_enabled=o.visible;
            }
            else if (o.visible && l->kind==HENKA_DOCUMENT_LIGHT2D_POINT)
            {
                p->point_ids[p->lighting->point_count]=o.id;
                p->lighting->points[p->lighting->point_count++]=(henka_light2d_point){
                    position,l->radius,l->intensity,l->color,l->minimum_layer,l->maximum_layer,l->mask};
            }
            else if (o.visible && l->kind==HENKA_DOCUMENT_LIGHT2D_OCCLUDER)
            {
                p->occluder_ids[p->lighting->occluder_count]=o.id;
                p->lighting->occluders[p->lighting->occluder_count++]=(henka_light2d_occluder){
                    {position.x-l->half.x,position.y-l->half.y},{position.x+l->half.x,position.y+l->half.y},l->mask};
            }
        }
        const henka_entity entity = henka_scene_create_entity_named(p->scene, o.name);
        if (entity == HENKA_INVALID_ENTITY) { result = HENKA_ERROR_OUT_OF_MEMORY; goto fail; }
        if ((uint64_t)entity>=DOCUMENT2D_TILE_BASE) {result=HENKA_ERROR_INVALID_STATE;goto fail;}
        p->entries[i] = (document2d_entry){o.id,o.parent_id,entity,o.parallax2d_enabled,o.parallax2d_factor,
            o.parallax2d_repeat_x,o.parallax2d_repeat_y};
        if (o.parallax2d_enabled) p->has_parallax=true;
        if (o.particle2d_enabled)
        {
            size_t maximum;
            result=henka_particle2d_validate(&o.particle2d,&maximum);
            if (result!=HENKA_SUCCESS) goto fail;
            p->emitters[p->emitter_count++]=(document2d_emitter){.entry=i,.config=o.particle2d,.maximum=maximum,
                .activation=o.particle2d_activation,.event_id=o.particle2d_event_id};
            p->particle_maximum+=maximum;
        }
        if (o.parallax2d_enabled && (o.parallax2d_repeat_x || o.parallax2d_repeat_y))
        {
            if (++p->repeat_count>HENKA_SCENE_DOCUMENT2D_MAX_REPEAT_SPRITES)
            { result=HENKA_ERROR_LIMIT;goto fail; }
        }
        result = henka_scene_set_entity_transform(p->scene, entity, o.transform);
        if (result == HENKA_SUCCESS) result = henka_scene_set_entity_visible(p->scene, entity, o.visible);
        if (result == HENKA_SUCCESS) result = henka_scene_set_entity_renderer_enabled(p->scene, entity, o.renderer.enabled);
        if (result != HENKA_SUCCESS) goto fail;
    }
    /* The document stores world transforms. Parenting preserves them. */
    for (size_t i = 0U; i < count; ++i)
    {
        if (p->entries[i].parent == HENKA_INVALID_SCENE_DOCUMENT_ID) continue;
        const size_t parent = find_id(p, p->entries[i].parent);
        if (parent == SIZE_MAX) { result = HENKA_ERROR_INVALID_ARGUMENT; goto fail; }
        result = henka_scene_set_entity_parent(p->scene, p->entries[i].entity,
            p->entries[parent].entity, HENKA_SCENE_PARENT_KEEP_WORLD);
        if (result != HENKA_SUCCESS) goto fail;
    }
    for (size_t i = 0U; i < count; ++i)
    {
        henka_scene_document_object o;
        henka_scene_sprite2d sprite;
        henka_sprite2d_texture_binding binding = {0};
        result = henka_scene_document_get_object_at(document, i, &o);
        if (result != HENKA_SUCCESS) goto fail;
        if (!o.sprite2d.enabled) continue;
        result = henka_scene_document_sprite2d_component(&o, (uint64_t)p->texture_count + 1U, &sprite);
        if (result == HENKA_SUCCESS)
            result = henka_assets_apply_sprite2d_atlas(assets, p->scene, p->entries[i].entity,
                o.sprite2d.atlas_path, &o.sprite2d.descriptor, &sprite, &binding);
        if (result != HENKA_SUCCESS) goto fail;
        size_t existing = 0U;
        while (existing < p->texture_count && p->textures[existing].texture != binding.texture) ++existing;
        if (existing == p->texture_count) p->textures[p->texture_count++] = binding;
        else
        {
            sprite.texture_key = p->textures[existing].key;
            result = henka_scene_set_entity_sprite2d(p->scene, p->entries[i].entity, &sprite);
            if (result != HENKA_SUCCESS) goto fail;
        }
        if (o.animation2d_enabled)
        {
            result=document2d_actor_create(p,&o,p->entries[i].entity,project_root);
            if (result!=HENKA_SUCCESS) goto fail;
        }
    }
    for (size_t i=0U;i<count;++i)
    {
        henka_scene_document_object o;
        result=henka_scene_document_get_object_at(document,i,&o);
        if (result!=HENKA_SUCCESS) goto fail;
        if (!o.tilemap2d.enabled) continue;
        result=append_document_layer(p,&o,project_root);
        if (result!=HENKA_SUCCESS) goto fail;
    }
    result = henka_scene_collect_sprite2d(p->scene, NULL, 0U, &actual_count);
    if (result != HENKA_SUCCESS) goto fail;
    if (actual_count != sprite_count) { result = HENKA_ERROR_INVALID_STATE; goto fail; }
    if (p->lighting)
    {
        result=henka_light2d_validate(p->lighting);
        if (result!=HENKA_SUCCESS) goto fail;
    }
    result=henka_scene_document2d_max_items(p,&actual_count);
    if (result!=HENKA_SUCCESS) goto fail;
    result=henka_scene_document2d_collect(p,NULL,0U,&actual_count);
    if (result!=HENKA_SUCCESS) goto fail;
    *out = p;
    return HENKA_SUCCESS;
fail:
    henka_scene_document2d_destroy(p);
    return result;
}

henka_result henka_scene_document2d_create_with_root(const henka_scene_document* document,
    henka_asset_manager* assets,const char* project_root,henka_camera2d_viewport viewport,
    henka_scene_document2d** out)
{
    return document2d_create_internal(document,assets,project_root,viewport,false,out);
}

henka_result henka_scene_document2d_create(const henka_scene_document* document,
    henka_asset_manager* assets,henka_camera2d_viewport viewport,henka_scene_document2d** out)
{
    return henka_scene_document2d_create_with_root(document,assets,NULL,viewport,out);
}

const henka_scene* henka_scene_document2d_scene(const henka_scene_document2d* p)
{
    return p == NULL ? NULL : p->scene;
}

henka_result henka_scene_document2d_entity(const henka_scene_document2d* p,
    henka_scene_document_id id, henka_entity* out)
{
    if (p == NULL || out == NULL || id == HENKA_INVALID_SCENE_DOCUMENT_ID)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t index = find_id(p, id);
    if (index == SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
    *out = p->entries[index].entity;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_object(const henka_scene_document2d* p,
    henka_entity entity, henka_scene_document_id* out)
{
    if (p == NULL || out == NULL || entity == HENKA_INVALID_ENTITY)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0U; i < p->count; ++i)
        if (p->entries[i].entity == entity) { *out = p->entries[i].id; return HENKA_SUCCESS; }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

const henka_sprite2d_texture_binding* henka_scene_document2d_textures(
    const henka_scene_document2d* p, size_t* count)
{
    if (count == NULL) return NULL;
    *count = p == NULL ? 0U : p->texture_count;
    return p == NULL ? NULL : p->textures;
}

size_t henka_scene_document2d_tile_count(const henka_scene_document2d* p)
{
    return p?p->tile_count:0U;
}

const henka_physics2d_box* henka_scene_document2d_tile_collision(const henka_scene_document2d* p,size_t* count)
{
    if (!count) return NULL;
    *count=p?p->tile_box_count:0U;
    return p?p->tile_boxes:NULL;
}

const henka_light2d_frame* henka_scene_document2d_lighting(const henka_scene_document2d* p)
{
    return p && p->lighting_enabled?p->lighting:NULL;
}

bool henka_scene_document2d_has_parallax(const henka_scene_document2d* p)
{
    return p && p->has_parallax;
}

static henka_result document2d_offset(const henka_scene_document2d* p,const document2d_entry* entry,
    const henka_camera* camera,henka_sprite2d_item* item)
{
    const henka_vec2 delta={camera->position.x-p->authored_camera_center.x,camera->position.y-p->authored_camera_center.y};
    henka_vec2 offset;
    henka_result r=henka_camera2d_parallax(delta,entry->factor,&offset);
    if (r!=HENKA_SUCCESS) return r;
    item->world.position.x+=offset.x;item->world.position.y+=offset.y;
    return henka_sprite2d_validate_item(item);
}

static henka_result document2d_source_item(const henka_scene_document2d* p,const document2d_entry* entry,
    henka_sprite2d_item* out)
{
    henka_scene_sprite2d sprite;
    henka_sprite2d_item item={0};
    henka_result r=henka_scene_get_entity_sprite2d(p->scene,entry->entity,&sprite);
    if (r==HENKA_SUCCESS) r=henka_scene_get_entity_transform(p->scene,entry->entity,&item.world);
    if (r!=HENKA_SUCCESS) return r;
    item.region=sprite.region;item.tint=sprite.tint;item.entity_id=entry->entity;
    item.texture_key=sprite.texture_key;item.material_key=sprite.material_key;
    item.layer=sprite.layer;item.order=sprite.order;
    item.visible=henka_scene_is_entity_visible(p->scene,entry->entity) &&
        henka_scene_is_entity_renderer_enabled(p->scene,entry->entity);
    *out=item;return HENKA_SUCCESS;
}

bool henka_scene_document2d_has_particles(const henka_scene_document2d* p)
{
    return p && p->emitter_count!=0U;
}

uint64_t henka_scene_document2d_particle_tick(const henka_scene_document2d* p)
{
    return p?p->particle_tick:0U;
}

static uint64_t document2d_particle_age(const henka_scene_document2d* p,const document2d_emitter* emitter,uint64_t tick)
{
    if (!p->particle_play_mode || emitter->activation==HENKA_PARTICLE2D_AUTOSTART) return tick;
    return emitter->active && tick>=emitter->epoch?tick-emitter->epoch:0U;
}

static henka_result document2d_sample_particles(const document2d_emitter* emitter,
    const henka_sprite2d_item* source,uint64_t age,henka_sprite2d_item* items,size_t capacity,size_t* count)
{
    if (emitter->history)
        return henka_particle2d_sample_history(&emitter->config,source,age,emitter->history,
            emitter->history_capacity,items,capacity,count);
    return henka_particle2d_sample(&emitter->config,source,age,items,capacity,count);
}

static henka_result document2d_preflight_particles(const henka_scene_document2d* p,uint64_t tick,size_t* count)
{
    size_t total=0;
    for (size_t i=0;i<p->emitter_count;++i)
    {
        const document2d_emitter* emitter=&p->emitters[i];
        henka_sprite2d_item source;
        henka_result r=document2d_source_item(p,&p->entries[emitter->entry],&source);
        size_t n=0;
        if (r==HENKA_SUCCESS) r=document2d_sample_particles(emitter,&source,
            document2d_particle_age(p,emitter,tick),NULL,0,&n);
        if (r!=HENKA_SUCCESS) return r;
        if (n>emitter->maximum) return HENKA_ERROR_INVALID_STATE;
        total+=n;
    }
    *count=total;return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_set_particle_tick(henka_scene_document2d* p,uint64_t tick)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->particle_play_mode || (p->actor_count && tick!=p->particle_tick)) return HENKA_ERROR_INVALID_STATE;
    size_t n;
    const henka_result r=document2d_preflight_particles(p,tick,&n);
    if (r==HENKA_SUCCESS) p->particle_tick=tick;
    return r;
}

static henka_result document2d_preview_frame(henka_scene_document2d* p,bool reset)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->particle_play_mode) return HENKA_ERROR_INVALID_STATE;
    if (!reset && p->particle_tick==UINT64_MAX) return HENKA_ERROR_LIMIT;
    const uint64_t tick=reset?0U:p->particle_tick+1U;
    size_t count;
    henka_result r=document2d_preflight_particles(p,tick,&count);
    henka_document2d_animation_status statuses[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES];
    henka_scene_frame2d_sprite_update updates[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES];
    if (r==HENKA_SUCCESS) r=document2d_prepare_actors(p,reset,NULL,0U,statuses,updates);
    if (r==HENKA_SUCCESS) r=henka_scene_apply_2d_frame(p->scene,HENKA_INVALID_ENTITY,NULL,NULL,NULL,updates,p->actor_count);
    if (r!=HENKA_SUCCESS) return r;
    document2d_publish_actors(p,statuses);p->particle_tick=tick;
    return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_step_preview(henka_scene_document2d* p)
{
    return document2d_preview_frame(p,false);
}

henka_result henka_scene_document2d_reset_preview(henka_scene_document2d* p)
{
    return document2d_preview_frame(p,true);
}

henka_result henka_scene_document2d_restore_preview(henka_scene_document2d* p,const henka_scene_document2d* prior)
{
    if (!p || !prior || p==prior) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->particle_play_mode || prior->particle_play_mode || p->actor_count!=prior->actor_count)
        return HENKA_ERROR_INVALID_STATE;
    henka_document2d_animation_status statuses[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES];
    henka_scene_frame2d_sprite_update updates[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES];
    for (size_t i=0;i<p->actor_count;++i)
    {
        const document2d_actor* a=&p->actors[i];
        size_t j=0;
        while (j<prior->actor_count && prior->actors[j].id!=a->id) ++j;
        if (j==prior->actor_count) return HENKA_ERROR_INVALID_STATE;
        const document2d_actor* old=&prior->actors[j];
        if (a->initial_state!=old->initial_state || a->flags!=old->flags ||
            !document2d_graph_equal(a->asset,old->asset)) return HENKA_ERROR_INVALID_STATE;
        henka_scene_sprite2d sprite=a->original;
        const henka_result r=document2d_graph_region(&a->original,old->status.step.sample.region_id,&sprite);
        if (r!=HENKA_SUCCESS) return r;
        statuses[i]=old->status;updates[i]=(henka_scene_frame2d_sprite_update){a->entity,sprite};
    }
    size_t count;
    henka_result r=document2d_preflight_particles(p,prior->particle_tick,&count);
    if (r==HENKA_SUCCESS) r=henka_scene_apply_2d_frame(p->scene,HENKA_INVALID_ENTITY,NULL,NULL,NULL,updates,p->actor_count);
    if (r!=HENKA_SUCCESS) return r;
    document2d_publish_actors(p,statuses);p->particle_tick=prior->particle_tick;
    return HENKA_SUCCESS;
}

/* Camera changes preflight all presentation-only offsets and repetitions
 * before changing the live camera, including the fixed-tick Play commit. */
static henka_result document2d_preflight_presentation(const henka_scene_document2d* p,
    const henka_camera* camera,size_t* extra)
{
    size_t count=0U;
    for (size_t j=0U;j<p->count;++j)
    {
        const document2d_entry* entry=&p->entries[j];
        if (!entry->parallax) continue;
        henka_sprite2d_item item;
        henka_result r=document2d_source_item(p,entry,&item);
        if (r==HENKA_SUCCESS) r=document2d_offset(p,entry,camera,&item);
        if (r!=HENKA_SUCCESS) return r;
        if (entry->repeat_x || entry->repeat_y)
        {
            size_t n=0U;
            r=henka_sprite2d_repeat(camera,&item,entry->repeat_x,entry->repeat_y,NULL,0U,&n);
            if (r!=HENKA_SUCCESS) return r;
            count+=n;
        }
    }
    *extra=count;return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_max_items(const henka_scene_document2d* p,size_t* count)
{
    if (!p || !count) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t sprites=0U;
    henka_result r=henka_scene_collect_sprite2d(p->scene,NULL,0U,&sprites);
    if (r!=HENKA_SUCCESS) return r;
    const size_t total=sprites+p->tile_count+p->repeat_count*HENKA_SPRITE2D_MAX_REPEAT_COPIES+p->particle_maximum;
    if (total>HENKA_SPRITE2D_MAX_DRAWS) return HENKA_ERROR_LIMIT;
    *count=total;return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_collect(const henka_scene_document2d* p,
    henka_sprite2d_item* items,size_t capacity,size_t* required_count)
{
    if (!p || !required_count || (!items && capacity) || capacity>HENKA_SPRITE2D_MAX_DRAWS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t sprites=0U,extra=0U,particles=0U;
    henka_camera camera;
    henka_result r=henka_scene_collect_sprite2d(p->scene,NULL,0U,&sprites);
    if (r!=HENKA_SUCCESS) return r;
    if (p->has_parallax)
    {
        r=henka_scene_get_camera(p->scene,&camera);
        if (r==HENKA_SUCCESS) r=document2d_preflight_presentation(p,&camera,&extra);
        if (r!=HENKA_SUCCESS) return r;
    }
    r=document2d_preflight_particles(p,p->particle_tick,&particles);
    if (r!=HENKA_SUCCESS) return r;
    const size_t total=sprites+extra+particles+p->tile_count;
    if (total>HENKA_SPRITE2D_MAX_DRAWS || (items && capacity<total))
    { *required_count=total;return HENKA_ERROR_LIMIT; }
    if (items)
    {
        r=henka_scene_collect_sprite2d(p->scene,items,sprites,&sprites);
        if (r!=HENKA_SUCCESS) return r;
        size_t at=sprites;
        if (p->has_parallax)
            for (size_t i=0U;i<sprites;++i)
                for (size_t j=0U;j<p->count;++j)
                {
                    const document2d_entry* entry=&p->entries[j];
                    if (!entry->parallax || (uint64_t)entry->entity!=items[i].entity_id) continue;
                    r=document2d_offset(p,entry,&camera,&items[i]);
                    if (r!=HENKA_SUCCESS) return r;
                    if (entry->repeat_x || entry->repeat_y)
                    {
                        size_t n=0U,room=sprites+extra-at;
                        if (room>HENKA_SPRITE2D_MAX_REPEAT_COPIES) room=HENKA_SPRITE2D_MAX_REPEAT_COPIES;
                        r=henka_sprite2d_repeat(&camera,&items[i],entry->repeat_x,entry->repeat_y,items+at,room,&n);
                        if (r!=HENKA_SUCCESS) return r;
                        at+=n;
                    }
                    break;
                }
        if (at!=sprites+extra) return HENKA_ERROR_INVALID_STATE;
        for (size_t j=0;j<p->emitter_count;++j)
        {
            const document2d_emitter* emitter=&p->emitters[j];
            const henka_entity entity=p->entries[emitter->entry].entity;
            size_t i=0;
            while (i<sprites && items[i].entity_id!=entity) ++i;
            if (i==sprites) return HENKA_ERROR_INVALID_STATE;
            size_t n=0,room=sprites+extra+particles-at;
            if (room>emitter->maximum) room=emitter->maximum;
            r=document2d_sample_particles(emitter,&items[i],document2d_particle_age(p,emitter,p->particle_tick),items+at,room,&n);
            if (r!=HENKA_SUCCESS) return r;
            items[i].visible=false;at+=n;
        }
        if (at!=sprites+extra+particles) return HENKA_ERROR_INVALID_STATE;
        if (p->tile_count) memcpy(items+at,p->tile_items,p->tile_count*sizeof(*items));
    }
    *required_count=total;return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_tile_cell(const henka_scene_document2d* p,
    uint64_t cell_key,henka_scene_document_id* object,int32_t* x,int32_t* y)
{
    if (!p || !object || !x || !y || x==y) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<p->layer_count;++i)
    {
        const document2d_layer* layer=&p->layers[i];
        if (cell_key<layer->base || cell_key-layer->base>=DOCUMENT2D_TILE_SPAN) continue;
        for (size_t j=0U;j<layer->count;++j)
            if (p->tile_items[layer->first+j].entity_id==cell_key)
            {
                const uint64_t cell=cell_key-layer->base;
                *object=layer->id;
                *x=(int32_t)(cell%DOCUMENT2D_TILE_SIDE)-HENKA_TILEMAP2D_COORD_LIMIT;
                *y=(int32_t)(cell/DOCUMENT2D_TILE_SIDE)-HENKA_TILEMAP2D_COORD_LIMIT;
                return HENKA_SUCCESS;
            }
        break;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_scene_document2d_set_view_camera(henka_scene_document2d* p,
    const henka_camera* camera, henka_camera2d_viewport viewport)
{
    if (p == NULL || camera == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera next = *camera;
    henka_result result = henka_camera2d_resize(&next, viewport);
    if (result==HENKA_SUCCESS && p->has_parallax)
    {
        size_t extra;
        result=document2d_preflight_presentation(p,&next,&extra);
    }
    if (result == HENKA_SUCCESS) result = henka_scene_set_camera(p->scene, &next);
    return result;
}

henka_result henka_scene_document2d_resize(henka_scene_document2d* p, henka_camera2d_viewport viewport)
{
    henka_camera camera;
    if (p == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result = henka_scene_get_camera(p->scene, &camera);
    if (result == HENKA_SUCCESS) result = henka_scene_document2d_set_view_camera(p, &camera, viewport);
    return result;
}

henka_result henka_scene_document2d_submit(henka_engine* engine, const henka_scene_document2d* p,
    henka_sprite2d_item* items, henka_sprite2d_draw* draws, henka_sprite2d_batch* batches,
    size_t capacity, size_t* required)
{
    if (engine == NULL || p == NULL || henka_engine_get_asset_manager(engine) != p->assets)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->has_parallax || p->lighting_enabled || p->emitter_count)
    {
        if (!required || capacity>HENKA_SPRITE2D_MAX_DRAWS || (capacity && (!items || !draws || !batches)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (henka_engine_sprites2d_pending(engine)) return HENKA_ERROR_INVALID_STATE;
        size_t count=0U;
        henka_result r=henka_scene_document2d_collect(p,NULL,0U,&count);
        if (r!=HENKA_SUCCESS) return r;
        *required=count;
        if (count>capacity) return HENKA_ERROR_LIMIT;
        r=henka_scene_document2d_collect(p,items,capacity,&count);
        henka_camera camera;
        if (r==HENKA_SUCCESS) r=henka_scene_get_camera(p->scene,&camera);
        if (r!=HENKA_SUCCESS) return r;
        return henka_engine_submit_sprite_items2d_lit(engine,&camera,items,count,draws,batches,capacity,p->textures,p->texture_count,
            henka_scene_document2d_lighting(p));
    }
    return henka_engine_submit_scene_and_items2d(engine,p->scene,p->tile_items,p->tile_count,
        items,draws,batches,capacity,p->textures,p->texture_count,required);
}

#include "scene_document2d_play.inc"
