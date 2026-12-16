#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>
#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/sprite2d_renderer.h>
#include <henka/scene_document2d.h>
#include <henka/tilemap2d_atlas.h>
#include <henka/tileset2d_asset.h>
#include <henka/animation2d_asset.h>
#include <math.h>
#include <henka/physics2d_tools.h>
#include "../engine/src/henka_internal.h"

static bool read_rgb(int x, int y, unsigned char* pixel)
{
    GLint previous=GL_BACK;
    glGetIntegerv(GL_READ_BUFFER,&previous);
    glReadBuffer(GL_BACK);
    glReadPixels(x,y,1,1,GL_RGBA,GL_UNSIGNED_BYTE,pixel);
    glReadBuffer((GLenum)previous);
    return glGetError()==GL_NO_ERROR;
}

static bool check_document2d(henka_engine* engine, const henka_camera* camera, henka_viewport viewport)
{
    henka_scene_document* document = NULL;
    henka_scene_document* loaded = NULL;
    henka_scene_document2d* projection = NULL;
    henka_scene_document2d* rejected = NULL;
    henka_asset_manager* assets = henka_engine_get_asset_manager(engine);
    henka_scene_document_object object = henka_scene_document_object_default();
    henka_scene_document_id group, first, second, resolved;
    henka_texture* atlas = NULL;
    henka_texture_info info;
    henka_entity root, child, parent, other;
    henka_scene_sprite2d a, b;
    henka_sprite2d_item items[2];
    henka_sprite2d_draw draws[2];
    henka_sprite2d_batch batches[2];
    size_t count;
    bool equal = false, ok = false, owns_path = false;
    FILE* reserved = NULL;
    const henka_camera2d_viewport size = {viewport.width, viewport.height};
    const char* path = "sprite-document-projection.regression.hscene";
    const henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();
    if (!assets || henka_scene_document_create(&document) != HENKA_SUCCESS ||
        henka_scene_document_create(&loaded) != HENKA_SUCCESS ||
        henka_scene_document_set_camera(document, camera) != HENKA_SUCCESS ||
        henka_assets_load_texture_with_descriptor(assets, "assets/textures/cube_albedo.png",
            &descriptor, &atlas) != HENKA_SUCCESS ||
        henka_texture_get_info(atlas, &info) != HENKA_SUCCESS ||
        !info.backend_ready || info.fallback_alias || info.width <= 0 || info.height <= 0)
        goto cleanup;
    /* Reserve only a new fixture; never overwrite a caller-owned file. */
    if (fopen_s(&reserved,path,"wbx")!=0 || !reserved) goto cleanup;
    owns_path=true;
    { const int status=fclose(reserved);reserved=NULL;if (status!=0) goto cleanup; }
    (void)snprintf(object.name, sizeof(object.name), "%s", "Group");
    if (henka_scene_document_add_object(document, &object, &group) != HENKA_SUCCESS) goto cleanup;
    object.parent_id = group;
    object.sprite2d.enabled = true;
    object.sprite2d.descriptor = descriptor;
    (void)snprintf(object.sprite2d.atlas_path, sizeof(object.sprite2d.atlas_path), "%s", "assets/textures/cube_albedo.png");
    object.sprite2d.region = (henka_sprite2d_region){(uint32_t)info.width, (uint32_t)info.height, 0U, 0U,
        (uint32_t)info.width, (uint32_t)info.height, (float)info.width,
        {0.5f, 0.5f}, false, false, descriptor.vertical_flip};
    object.sprite2d.tint = (henka_vec4){1, 1, 1, 1};
    object.transform.position.x = -0.5f;
    (void)snprintf(object.name, sizeof(object.name), "%s", "First sprite");
    if (henka_scene_document_add_object(document, &object, &first) != HENKA_SUCCESS) goto cleanup;
    object.transform.position.x = 0.5f;
    object.visible = false;
    (void)snprintf(object.name, sizeof(object.name), "%s", "Hidden sprite");
    if (henka_scene_document_add_object(document, &object, &second) != HENKA_SUCCESS ||
        henka_scene_document_save_file(document, ".", path) != HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded, ".", path) != HENKA_SUCCESS ||
        henka_scene_document2d_create(loaded, assets, size, &projection) != HENKA_SUCCESS ||
        henka_scene_document_content_equal(document, loaded, &equal) != HENKA_SUCCESS || !equal)
        goto cleanup;
    const henka_scene* scene = henka_scene_document2d_scene(projection);
    if (!scene || henka_scene_get_entity_count(scene) != 3U ||
        henka_scene_document2d_entity(projection, group, &root) != HENKA_SUCCESS ||
        henka_scene_document2d_entity(projection, first, &child) != HENKA_SUCCESS ||
        henka_scene_document2d_entity(projection, second, &other) != HENKA_SUCCESS ||
        henka_scene_document2d_object(projection, child, &resolved) != HENKA_SUCCESS || resolved != first ||
        henka_scene_get_entity_parent(scene, child, &parent) != HENKA_SUCCESS || parent != root ||
        henka_scene_get_entity_sprite2d(scene, child, &a) != HENKA_SUCCESS ||
        henka_scene_get_entity_sprite2d(scene, other, &b) != HENKA_SUCCESS || a.texture_key != b.texture_key ||
        henka_scene_is_entity_visible(scene, other) ||
        henka_scene_document2d_textures(projection, &count) == NULL || count != 1U ||
        henka_scene_document2d_submit(engine, projection, items, draws, batches, 1U, &count) != HENKA_ERROR_LIMIT ||
        count != 2U || engine->sprite2d_pending ||
        henka_scene_document2d_submit(engine, projection, items, draws, batches, 2U, &count) != HENKA_SUCCESS ||
        count != 2U || engine->sprite2d_submission.draw_count != 1U ||
        henka_engine_submit_sprites2d(engine, NULL) != HENKA_SUCCESS)
        goto cleanup;
    if (henka_scene_document_get_object(loaded, second, &object) != HENKA_SUCCESS) goto cleanup;
    (void)snprintf(object.sprite2d.atlas_path, sizeof(object.sprite2d.atlas_path), "%s", "assets/textures/__missing_document2d__.png");
    if (henka_scene_document_set_object(loaded, &object) != HENKA_SUCCESS ||
        henka_scene_document2d_create(loaded, assets, size, &rejected) == HENKA_SUCCESS || rejected != NULL ||
        henka_scene_document2d_entity(projection, first, &other) != HENKA_SUCCESS || other != child ||
        henka_scene_document2d_resize(projection, (henka_camera2d_viewport){0, 0}) == HENKA_SUCCESS)
        goto cleanup;
    ok = true;
cleanup:
    (void)henka_engine_submit_sprites2d(engine, NULL);
    henka_scene_document2d_destroy(rejected);
    henka_scene_document2d_destroy(projection);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
    if (reserved) (void)fclose(reserved);
    if (owns_path && remove(path)!=0) ok=false;
    return ok;
}

/* Persisted composition must use real H2TM bytes and the existing atlas cache. */
static bool check_parallax2d(henka_engine* engine,const henka_camera* camera,henka_viewport viewport)
{
    henka_scene_document *document=NULL,*loaded=NULL;
    henka_scene_document2d* projection=NULL;
    henka_scene_document2d* repeated=NULL;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_scene_document_object object=henka_scene_document_object_default();
    henka_scene_document_id first,second;
    henka_entity entity;
    henka_texture* atlas=NULL;
    henka_texture_info info;
    henka_sprite2d_item items[2];
    henka_sprite2d_draw draws[2];
    henka_sprite2d_batch batches[2];
    henka_transform canonical;
    henka_camera shifted=*camera;
    const henka_camera2d_viewport size={viewport.width,viewport.height};
    size_t count;
    bool owned=false,ok=false,equal=false;
    const char* path="parallax2d-regression.hscene";
    FILE* f=NULL;
    const henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    if (!assets || henka_scene_document_create(&document)!=HENKA_SUCCESS ||
        henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_set_camera(document,camera)!=HENKA_SUCCESS ||
        henka_assets_load_texture_with_descriptor(assets,"assets/textures/cube_albedo.png",&descriptor,&atlas)!=HENKA_SUCCESS ||
        henka_texture_get_info(atlas,&info)!=HENKA_SUCCESS || !info.backend_ready || info.fallback_alias ||
        info.width<=0 || info.height<=0) goto cleanup;
    object.sprite2d.enabled=true;object.sprite2d.descriptor=descriptor;
    (void)snprintf(object.sprite2d.atlas_path,sizeof(object.sprite2d.atlas_path),"%s","assets/textures/cube_albedo.png");
    object.sprite2d.region=(henka_sprite2d_region){(uint32_t)info.width,(uint32_t)info.height,0,0,
        (uint32_t)info.width,(uint32_t)info.height,(float)info.width,{0.5f,0.5f},false,false,descriptor.vertical_flip};
    object.sprite2d.tint=(henka_vec4){1,1,1,1};
    object.parallax2d_enabled=true;object.parallax2d_factor=(henka_vec2){0.25f,0};
    if (henka_scene_document_add_object(document,&object,&first)!=HENKA_SUCCESS) goto cleanup;
    object.parallax2d_enabled=false;
    if (henka_scene_document_add_object(document,&object,&second)!=HENKA_SUCCESS) goto cleanup;
    if (fopen_s(&f,path,"wbx")!=0 || !f) goto cleanup;
    owned=true;
    {const int closed=fclose(f);f=NULL;if (closed!=0) goto cleanup;}
    if (henka_scene_document_save_file(document,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document2d_create(loaded,assets,size,&projection)!=HENKA_SUCCESS ||
        !henka_scene_document2d_has_parallax(projection) ||
        henka_scene_document2d_entity(projection,first,&entity)!=HENKA_SUCCESS) goto cleanup;
    shifted.position.x+=4;shifted.position.y+=2;
    if (henka_scene_document2d_set_view_camera(projection,&shifted,size)!=HENKA_SUCCESS ||
        henka_scene_document2d_collect(projection,items,2,&count)!=HENKA_SUCCESS || count!=2 ||
        items[0].world.position.x!=3 || items[0].world.position.y!=2 ||
        items[1].world.position.x!=0 || items[1].world.position.y!=0 ||
        henka_scene_get_entity_local_transform(henka_scene_document2d_scene(projection),entity,&canonical)!=HENKA_SUCCESS ||
        canonical.position.x!=0 || canonical.position.y!=0 ||
        henka_scene_document_content_equal(document,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    if (henka_scene_document2d_submit(engine,projection,items,draws,batches,2,&count)!=HENKA_SUCCESS) goto cleanup;
    count=99;items[0].entity_id=UINT64_MAX;
    if (henka_scene_document2d_submit(engine,projection,items,draws,batches,2,&count)!=HENKA_ERROR_INVALID_STATE ||
        count!=99 || items[0].entity_id!=UINT64_MAX ||
        henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS) goto cleanup;
    if (henka_scene_document2d_set_view_camera(projection,camera,size)!=HENKA_SUCCESS ||
        henka_scene_document2d_collect(projection,items,2,&count)!=HENKA_SUCCESS ||
        items[0].world.position.x!=0 || items[0].world.position.y!=0) goto cleanup;
    if (henka_scene_document_get_object(loaded,first,&object)!=HENKA_SUCCESS) goto cleanup;
    object.parallax2d_factor=(henka_vec2){1,1};
    object.parallax2d_repeat_x=true;object.parallax2d_repeat_y=true;
    if (henka_scene_document_set_object(loaded,&object)!=HENKA_SUCCESS ||
        henka_scene_document2d_create(loaded,assets,size,&repeated)!=HENKA_SUCCESS ||
        henka_scene_document2d_max_items(repeated,&count)!=HENKA_SUCCESS ||
        count!=2U+HENKA_SPRITE2D_MAX_REPEAT_COPIES) goto cleanup;
    shifted=*camera;shifted.position.x=20;
    if (henka_scene_document2d_set_view_camera(repeated,&shifted,size)!=HENKA_SUCCESS ||
        henka_scene_document2d_collect(repeated,NULL,0,&count)!=HENKA_SUCCESS || count<=2) goto cleanup;
    henka_sprite2d_item repeated_items[2U+HENKA_SPRITE2D_MAX_REPEAT_COPIES];
    if (henka_scene_document2d_collect(repeated,repeated_items,2U+HENKA_SPRITE2D_MAX_REPEAT_COPIES,&count)!=HENKA_SUCCESS ||
        henka_scene_document2d_entity(repeated,first,&entity)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=2;i<count;++i)
        if (repeated_items[i].entity_id!=entity || repeated_items[i].texture_key!=repeated_items[0].texture_key)
            goto cleanup;
    shifted.orthographic_height=10000;
    if (henka_scene_document2d_set_view_camera(repeated,&shifted,size)!=HENKA_ERROR_LIMIT) goto cleanup;
    henka_camera retained;
    if (henka_scene_get_camera(henka_scene_document2d_scene(repeated),&retained)!=HENKA_SUCCESS ||
        retained.orthographic_height!=camera->orthographic_height || retained.position.x!=20) goto cleanup;
    ok=true;
cleanup:
    (void)henka_engine_submit_sprites2d(engine,NULL);
    henka_scene_document2d_destroy(repeated);
    henka_scene_document2d_destroy(projection);
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(document);
    if (f) (void)fclose(f);
    if (owned && remove(path)!=0) ok=false;
    return ok;
}

static bool check_document2d_layers(henka_engine* engine,const henka_camera* camera,henka_viewport viewport)
{
    const char* layer_path="tile-document-projection.regression.h2tm";
    const char* metadata_path="tile-document-projection.regression.h2ts";
    const char* scene_path="tile-document-projection.regression.hscene";
    const char* atlas_path="assets/textures/cube_albedo.png";
    henka_scene_document* document=NULL;
    henka_scene_document* loaded=NULL;
    henka_scene_document2d* projection=NULL;
    henka_scene_document2d* rejected=NULL;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture* atlas=NULL;
    henka_texture_info info;
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.min_filter=descriptor.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    henka_tilemap2d map;
    henka_tilemap2d_chunk chunks[1];
    uint8_t wire[64];
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_scene_document_id first,second,sprite,owner;
    henka_sprite2d_item items[5];
    henka_sprite2d_draw draws[5];
    henka_sprite2d_batch batches[5];
    size_t count=0U;
    int32_t x,y;
    bool owns_layer=false,owns_scene=false,owns_metadata=false,ok=false,equal=false;
    FILE* reserved=NULL;
    const henka_camera2d_viewport size={viewport.width,viewport.height};
    if (!assets || henka_tilemap2d_init(&map,chunks,1U)!=HENKA_SUCCESS ||
        henka_tilemap2d_set(&map,0,0,1U)!=HENKA_SUCCESS ||
        henka_tilemap2d_set(&map,1,0,1U)!=HENKA_SUCCESS ||
        henka_tilemap2d_create_file(&map,".",layer_path,wire,sizeof(wire))!=HENKA_SUCCESS)
        goto cleanup;
    owns_layer=true;
    if (fopen_s(&reserved,scene_path,"wbx")!=0 || !reserved) goto cleanup;
    owns_scene=true;
    {const int status=fclose(reserved);reserved=NULL;if (status!=0) goto cleanup;}
    if (henka_scene_document_create(&document)!=HENKA_SUCCESS ||
        henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_set_camera(document,camera)!=HENKA_SUCCESS ||
        henka_assets_load_texture_with_descriptor(assets,atlas_path,&descriptor,&atlas)!=HENKA_SUCCESS ||
        henka_texture_get_info(atlas,&info)!=HENKA_SUCCESS || !info.backend_ready ||
        info.fallback_alias || info.width<2 || info.height<=0) goto cleanup;
    const henka_tileset2d_collision collision={1,1,false,false};
    const henka_tilemap2d_rule rule={1,2,0,0,1,1};
    const henka_tileset2d_asset tileset={{(uint32_t)info.width,(uint32_t)info.height,1U,(uint32_t)info.height,42,1,1},&collision,&rule};
    uint8_t metadata[76];
    if (henka_tileset2d_asset_create_file(&tileset,".",metadata_path,metadata,sizeof(metadata))!=HENKA_SUCCESS) goto cleanup;
    owns_metadata=true;
    o.tilemap2d.enabled=true;
    (void)snprintf(o.tilemap2d.layer_path,sizeof(o.tilemap2d.layer_path),"%s",layer_path);
    (void)snprintf(o.tilemap2d.atlas_path,sizeof(o.tilemap2d.atlas_path),"%s",atlas_path);
    (void)snprintf(o.tilemap2d.tileset_path,sizeof(o.tilemap2d.tileset_path),"%s",metadata_path);
    o.tilemap2d.texture_width=(uint32_t)info.width;o.tilemap2d.tile_width=1U;
    o.tilemap2d.tile_height=o.tilemap2d.texture_height=(uint32_t)info.height;
    o.transform.position.x=-1.0f;o.transform.position.y=-0.5f;
    if (henka_scene_document_add_object(document,&o,&first)!=HENKA_SUCCESS) goto cleanup;
    o.visible=false;o.tilemap2d.layer=1;
    if (henka_scene_document_add_object(document,&o,&second)!=HENKA_SUCCESS) goto cleanup;
    o=henka_scene_document_object_default();
    o.sprite2d.enabled=true;o.sprite2d.descriptor=descriptor;
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s",atlas_path);
    o.sprite2d.region=(henka_sprite2d_region){(uint32_t)info.width,(uint32_t)info.height,0U,0U,
        (uint32_t)info.width,(uint32_t)info.height,(float)info.width,
        {0.5f,0.5f},false,false,descriptor.vertical_flip};
    o.sprite2d.tint=(henka_vec4){1,1,1,1};o.sprite2d.layer=2;
    if (henka_scene_document_add_object(document,&o,&sprite)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(document,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(document,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document2d_create(loaded,assets,size,&rejected)==HENKA_SUCCESS || rejected ||
        henka_scene_document2d_create_with_root(loaded,assets,".",size,&projection)!=HENKA_SUCCESS ||
        henka_scene_document2d_tile_count(projection)!=4U ||
        henka_scene_document2d_textures(projection,&count)==NULL || count!=1U ||
        henka_scene_document2d_collect(projection,NULL,0U,&count)!=HENKA_SUCCESS || count!=5U)
        goto cleanup;
    items[0].entity_id=UINT64_MAX;
    if (henka_scene_document2d_collect(projection,items,4U,&count)!=HENKA_ERROR_LIMIT ||
        count!=5U || items[0].entity_id!=UINT64_MAX ||
        henka_scene_document2d_collect(projection,items,5U,&count)!=HENKA_SUCCESS || count!=5U)
        goto cleanup;
    for (size_t i=1U;i<5U;++i)
    {
        if (items[i].texture_key!=items[0].texture_key || items[i].region.x!=1U ||
            items[i].visible!=(i<3U) ||
            henka_scene_document2d_tile_cell(projection,items[i].entity_id,&owner,&x,&y)!=HENKA_SUCCESS ||
            owner!=(i<3U?first:second) || x!=(int32_t)((i-1U)%2U) || y!=0)
            goto cleanup;
        for (size_t j=0U;j<i;++j) if (items[i].entity_id==items[j].entity_id) goto cleanup;
    }
    const henka_physics2d_box* boxes=henka_scene_document2d_tile_collision(projection,&count);
    if (!boxes || count!=4U) goto cleanup;
    for (size_t i=0U;i<count;++i)
        if (boxes[i].id!=items[i+1U].entity_id || boxes[i].layer!=1U || boxes[i].trigger ||
            boxes[i].center.x!=items[i+1U].world.position.x) goto cleanup;
    henka_physics2d_motion motion;
    if (henka_physics2d_move_box(boxes,count,(henka_vec2){-1.5f,0},(henka_vec2){0.2f,0.2f},
        (henka_vec2){2,0},1U,false,&motion)!=HENKA_SUCCESS || !motion.blocked_x || motion.position.x>=-1.0f)
        goto cleanup;
    if (henka_scene_document2d_submit(engine,projection,items,draws,batches,4U,&count)!=HENKA_ERROR_LIMIT ||
        count!=5U || engine->sprite2d_pending ||
        henka_scene_document2d_submit(engine,projection,items,draws,batches,5U,&count)!=HENKA_SUCCESS ||
        count!=5U || engine->sprite2d_submission.draw_count!=3U)
        goto cleanup;
    henka_sprite2d_item untouched[5]={0};untouched[0].entity_id=123U;
    count=99U;
    if (henka_scene_document2d_submit(engine,projection,untouched,draws,batches,5U,&count)!=HENKA_ERROR_INVALID_STATE ||
        count!=99U || untouched[0].entity_id!=123U ||
        henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS) goto cleanup;
    if (henka_scene_document_get_object(loaded,first,&o)!=HENKA_SUCCESS) goto cleanup;
    (void)snprintf(o.tilemap2d.tileset_path,sizeof(o.tilemap2d.tileset_path),"%s","assets/__missing_tileset__.h2ts");
    if (henka_scene_document_set_object(loaded,&o)!=HENKA_SUCCESS ||
        henka_scene_document2d_create_with_root(loaded,assets,".",size,&rejected)==HENKA_SUCCESS || rejected ||
        henka_scene_document2d_tile_count(projection)!=4U) goto cleanup;
    (void)snprintf(o.tilemap2d.tileset_path,sizeof(o.tilemap2d.tileset_path),"%s",metadata_path);
    (void)snprintf(o.tilemap2d.layer_path,sizeof(o.tilemap2d.layer_path),"%s","assets/__missing_layer__.h2tm");
    if (henka_scene_document_set_object(loaded,&o)!=HENKA_SUCCESS ||
        henka_scene_document2d_create_with_root(loaded,assets,".",size,&rejected)==HENKA_SUCCESS || rejected ||
        henka_scene_document2d_tile_count(projection)!=4U) goto cleanup;
    ok=true;
cleanup:
    (void)henka_engine_submit_sprites2d(engine,NULL);
    henka_scene_document2d_destroy(rejected);
    henka_scene_document2d_destroy(projection);
    henka_scene_document_destroy(loaded);
    henka_scene_document_destroy(document);
    if (reserved) (void)fclose(reserved);
    if (owns_scene && remove(scene_path)!=0) ok=false;
    if (owns_layer && remove(layer_path)!=0) ok=false;
    if (owns_metadata && remove(metadata_path)!=0) ok=false;
    return ok;
}

/* 34 layers of 600 cells spread across 300 chunks each exceed all
 * three legacy projection quotas without exceeding the shared frame contract. */
static bool check_large_document2d_layers(henka_engine* engine,const henka_camera* camera,henka_viewport viewport)
{
    const char* path="tile-document-large.regression.h2tm";
    const char* scene_path="tile-document-large.regression.hscene";
    const char* atlas_path="assets/textures/cube_albedo.png";
    const size_t layers=34U,chunks_count=300U,cells=600U,wire_size=12U+16U*cells;
    henka_tilemap2d_chunk* chunks=henka_calloc(chunks_count,sizeof(*chunks));
    uint8_t* wire=henka_malloc(wire_size);
    henka_sprite2d_item* items=NULL;
    henka_scene_document* document=NULL;
    henka_scene_document* reopened=NULL;
    FILE* reserved=NULL;
    henka_scene_document2d* projection=NULL;
    henka_tilemap2d map;
    henka_scene_document_id ids[34],owner;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture* atlas=NULL;
    henka_texture_info info={0};
    henka_texture_descriptor desc=henka_texture_descriptor_default_color();
    desc.min_filter=desc.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    bool owned=false,owned_scene=false,ok=false,equal=false;
    int32_t x,y;
    size_t count=0U;
    if (!assets || !chunks || !wire || henka_tilemap2d_init(&map,chunks,chunks_count)!=HENKA_SUCCESS) goto done;
    for (size_t i=0U;i<chunks_count;++i)
    {
        if (henka_tilemap2d_set(&map,(int32_t)i*32,0,1U)!=HENKA_SUCCESS ||
            henka_tilemap2d_set(&map,(int32_t)i*32+1,0,1U)!=HENKA_SUCCESS) goto done;
    }
    if (henka_tilemap2d_create_file(&map,".",path,wire,wire_size)!=HENKA_SUCCESS) goto done;
    owned=true;
    if (henka_scene_document_create(&document)!=HENKA_SUCCESS ||
        henka_scene_document_set_camera(document,camera)!=HENKA_SUCCESS ||
        henka_assets_load_texture_with_descriptor(assets,atlas_path,&desc,&atlas)!=HENKA_SUCCESS ||
        henka_texture_get_info(atlas,&info)!=HENKA_SUCCESS || info.width<=0 || info.height<=0 || info.fallback_alias) goto done;
    henka_scene_document_object object=henka_scene_document_object_default();
    object.tilemap2d.enabled=true;
    (void)snprintf(object.tilemap2d.layer_path,sizeof(object.tilemap2d.layer_path),"%s",path);
    (void)snprintf(object.tilemap2d.atlas_path,sizeof(object.tilemap2d.atlas_path),"%s",atlas_path);
    object.tilemap2d.texture_width=object.tilemap2d.tile_width=(uint32_t)info.width;
    object.tilemap2d.texture_height=object.tilemap2d.tile_height=(uint32_t)info.height;
    for (size_t i=0U;i<layers;++i)
    {
        object.tilemap2d.layer=(int32_t)i;
        if (henka_scene_document_add_object(document,&object,&ids[i])!=HENKA_SUCCESS) goto done;
    }
    if (fopen_s(&reserved,scene_path,"wbx")!=0 || !reserved) goto done;
    owned_scene=true;
    {const int status=fclose(reserved);reserved=NULL;if (status!=0) goto done;}
    if (henka_scene_document_create(&reopened)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(document,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(reopened,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(document,reopened,&equal)!=HENKA_SUCCESS || !equal) goto done;
    if (henka_scene_document2d_create_with_root(reopened,assets,".",
        (henka_camera2d_viewport){viewport.width,viewport.height},&projection)!=HENKA_SUCCESS ||
        henka_scene_document2d_tile_count(projection)!=layers*cells ||
        henka_scene_document2d_max_items(projection,&count)!=HENKA_SUCCESS || count!=layers*cells) goto done;
    items=henka_calloc(count,sizeof(*items));
    if (!items) goto done;
    items[0].entity_id=UINT64_MAX;
    if (henka_scene_document2d_collect(projection,items,count-1U,&count)!=HENKA_ERROR_LIMIT ||
        count!=layers*cells || items[0].entity_id!=UINT64_MAX ||
        henka_scene_document2d_collect(projection,items,count,&count)!=HENKA_SUCCESS ||
        count!=layers*cells) goto done;
    for (size_t i=0U;i<layers;++i)
    {
        const size_t last=(i+1U)*cells-1U;
        if (henka_scene_document2d_tile_cell(projection,items[last].entity_id,&owner,&x,&y)!=HENKA_SUCCESS ||
            owner!=ids[i] || x!=(int32_t)(chunks_count-1U)*32+1 || y!=0 ||
            (i!=0U && items[last].entity_id==items[last-cells].entity_id)) goto done;
    }
    ok=true;
done:
    henka_free(items);
    henka_scene_document2d_destroy(projection);
    henka_scene_document_destroy(reopened);
    henka_scene_document_destroy(document);
    if (reserved) (void)fclose(reserved);
    if (owned_scene && remove(scene_path)!=0) ok=false;
    henka_free(wire);henka_free(chunks);
    if (owned && remove(path)!=0) ok=false;
    return ok;
}

/* A real persisted Play fixture: authored map, tileset, graph and player.
 * All temporary files are exclusively acquired and only owned files removed. */
typedef struct play_behavior_probe {
    size_t fixed,trigger_enter,trigger_stay,trigger_exit,collision_enter;
    uint64_t last_tick,other;
} play_behavior_probe;
static henka_script_behavior_callback_result play_probe_callback(
    const henka_script_behavior_context* context,void* user,uint32_t* used)
{
    play_behavior_probe* probe=user;*used=1;
    if (context->event==HENKA_SCRIPT_LIFECYCLE_FIXED_UPDATE)
    {++probe->fixed;probe->last_tick=context->frame_index;}
    else if (context->event==HENKA_SCRIPT_LIFECYCLE_TRIGGER_ENTER) {++probe->trigger_enter;probe->other=context->event_other_entity;}
    else if (context->event==HENKA_SCRIPT_LIFECYCLE_TRIGGER_STAY) {++probe->trigger_stay;probe->other=context->event_other_entity;}
    else if (context->event==HENKA_SCRIPT_LIFECYCLE_TRIGGER_EXIT) {++probe->trigger_exit;probe->other=context->event_other_entity;}
    else if (context->event==HENKA_SCRIPT_LIFECYCLE_COLLISION_ENTER) {++probe->collision_enter;probe->other=context->event_other_entity;}
    return HENKA_SCRIPT_CALLBACK_COMPLETED;
}

static bool check_play2d(henka_engine* engine,const henka_camera* camera,henka_viewport viewport)
{
    const char* map_path="play2d-regression.h2tm";
    const char* wav_path="play2d-regression.wav";
    const char* script_path="play2d-owned-behavior.hks";
    henka_play2d* scripted=NULL;
    henka_script_host* script_host=NULL;
    henka_script_state_store* script_store=NULL;
    bool own_script=false;
    henka_audio_system* audio=NULL;
    henka_audio_clip* clip=NULL;
    henka_script_behavior_runtime* behaviors=NULL;
    bool own_wav=false;
    play_behavior_probe probe={0},body_probe={0};
    henka_world2d* body_world=NULL;
    const char* tileset_path="play2d-regression.h2ts";
    const char* graph_path="play2d-regression.hag2";
    const char* scene_path="play2d-regression.hscene";
    const char* atlas_path="assets/textures/cube_albedo.png";
    henka_scene_document *d=NULL,*loaded=NULL;
    henka_play2d *play=NULL,*restart=NULL,*rejected=NULL;
    henka_scene_document2d* preview=NULL;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture* atlas=NULL;
    henka_texture_info info;
    henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    descriptor.min_filter=descriptor.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    henka_tilemap2d map;
    henka_tilemap2d_chunk chunks[1];
    uint8_t wire[256];
    bool own_map=false,own_tileset=false,own_graph=false,own_scene=false,ok=false,equal=false;
    bool began=false,stayed=false,ended=false,blocked=false,walking=false;
    FILE* reserved=NULL;
    henka_scene_document_id layer,player,owner,tile_emitter,graph_emitter;
    henka_entity tile_effect,graph_effect;
    uint64_t last_tile_tick=0,last_graph_tick=0;
    bool saw_tile_effect=false,saw_graph_effect=false;
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_play2d_status status,prior;
    henka_camera2d_viewport size={viewport.width,viewport.height};
    henka_sprite2d_item items[8];
    henka_sprite2d_draw draws[8];
    henka_sprite2d_batch batches[8];
    size_t count=0U;
    int32_t x,y;
    if (!assets || henka_assets_load_texture_with_descriptor(assets,atlas_path,&descriptor,&atlas)!=HENKA_SUCCESS ||
        henka_texture_get_info(atlas,&info)!=HENKA_SUCCESS || info.width<2 || info.width%2 || info.height<=0 ||
        info.fallback_alias || !info.backend_ready) goto cleanup;
    const uint32_t width=(uint32_t)info.width,height=(uint32_t)info.height,tw=width/2U;
    const henka_tileset2d_collision collisions[]={{1,1,true,false},{2,1,false,false}};
    const henka_tileset2d_asset metadata={{width,height,tw,height,0,2,0},collisions,NULL};
    if (henka_tilemap2d_init(&map,chunks,1)!=HENKA_SUCCESS ||
        henka_tilemap2d_set(&map,1,0,1)!=HENKA_SUCCESS ||
        henka_tilemap2d_set(&map,3,0,2)!=HENKA_SUCCESS ||
        henka_tilemap2d_create_file(&map,".",map_path,wire,sizeof(wire))!=HENKA_SUCCESS) goto cleanup;
    own_map=true;
    if (henka_tileset2d_asset_create_file(&metadata,".",tileset_path,wire,sizeof(wire))!=HENKA_SUCCESS) goto cleanup;
    own_tileset=true;
    const henka_sprite2d_frame frames[]={{1,1},{2,1}};
    const henka_animation2d_state_def states[]={{1,frames,1,HENKA_SPRITE2D_LOOP},{2,frames+1,1,HENKA_SPRITE2D_LOOP}};
    const henka_animation2d_transition transitions[]={{1,2,0,HENKA_PLAY2D_MOVING,0,0,false},
        {2,1,0,0,HENKA_PLAY2D_MOVING,0,false}};
    const henka_animation2d_graph graph={states,2,transitions,2};
    if (fopen_s(&reserved,graph_path,"wbx")!=0 || !reserved) goto cleanup;
    own_graph=true;
    {const int closed=fclose(reserved);reserved=NULL;if (closed!=0) goto cleanup;}
    if (henka_animation2d_asset_save_file(&graph,".",graph_path,wire,sizeof(wire))!=HENKA_SUCCESS) goto cleanup;
    if (fopen_s(&reserved,scene_path,"wbx")!=0 || !reserved) goto cleanup;
    own_scene=true;
    {const int closed=fclose(reserved);reserved=NULL;if (closed!=0) goto cleanup;}
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_set_camera(d,camera)!=HENKA_SUCCESS) goto cleanup;
    o.tilemap2d.enabled=true;
    (void)snprintf(o.tilemap2d.layer_path,sizeof(o.tilemap2d.layer_path),"%s",map_path);
    (void)snprintf(o.tilemap2d.atlas_path,sizeof(o.tilemap2d.atlas_path),"%s",atlas_path);
    (void)snprintf(o.tilemap2d.tileset_path,sizeof(o.tilemap2d.tileset_path),"%s",tileset_path);
    o.tilemap2d.texture_width=width;o.tilemap2d.texture_height=height;
    o.tilemap2d.tile_width=tw;o.tilemap2d.tile_height=height;
    if (henka_scene_document_add_object(d,&o,&layer)!=HENKA_SUCCESS) goto cleanup;
    o=henka_scene_document_object_default();
    o.sprite2d.enabled=true;o.sprite2d.descriptor=descriptor;
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s",atlas_path);
    o.sprite2d.region=(henka_sprite2d_region){width,height,0,0,tw,height,(float)height,
        {0.5f,0.5f},false,false,descriptor.vertical_flip};
    o.sprite2d.tint=(henka_vec4){1,1,1,1};o.sprite2d.layer=1;
    o.transform.position=(henka_vec3){-0.5f,0.5f,0};
    o.player2d.enabled=true;o.player2d.follow_camera=true;
    o.player2d.controller=(henka_controller2d_config){HENKA_CONTROLLER2D_TOP_DOWN,{0.2f,0.2f},6,60,0,0,10,1,0,0};
    o.player2d.initial_state=1;
    (void)snprintf(o.player2d.animation_path,sizeof(o.player2d.animation_path),"%s",graph_path);
    if (henka_scene_document_add_object(d,&o,&player)!=HENKA_SUCCESS) goto cleanup;
    o.player2d=(henka_scene_document_player2d){0};
    o.particle2d_enabled=true;
    o.particle2d=(henka_particle2d_config){.seed=77,.interval_ticks=1,.burst_count=2,
        .lifetime_ticks=8,.duration_ticks=1,.velocity_min={-1,1},.velocity_max={1,3},
        .start_scale=0.25f,.end_scale=0.5f,.end_alpha=0,.additive=true};
    o.particle2d_activation=HENKA_PARTICLE2D_TRIGGER_BEGIN;o.particle2d_event_id=layer;
    o.transform.position=(henka_vec3){1.5f,0.5f,0};o.sprite2d.layer=2;
    if (henka_scene_document_add_object(d,&o,&tile_emitter)!=HENKA_SUCCESS) goto cleanup;
    o.particle2d.burst_count=1;o.particle2d.additive=false;
    o.particle2d_activation=HENKA_PARTICLE2D_GRAPH_ENTRY;o.particle2d_event_id=2U;
    o.transform.position.x=-0.5f;
    if (henka_scene_document_add_object(d,&o,&graph_emitter)!=HENKA_SUCCESS ||
        henka_scene_document_save_file(d,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document2d_create_with_root(loaded,assets,".",size,&preview)!=HENKA_SUCCESS ||
        henka_scene_document2d_set_particle_tick(preview,1U)!=HENKA_SUCCESS ||
        henka_scene_document2d_collect(preview,items,8,&count)!=HENKA_SUCCESS || count!=8U ||
        henka_scene_document2d_set_particle_tick(preview,9U)!=HENKA_SUCCESS ||
        henka_scene_document2d_collect(preview,items,8,&count)!=HENKA_SUCCESS || count!=5U ||
        henka_scene_document2d_set_particle_tick(preview,0U)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    henka_scene_document2d_destroy(preview);preview=NULL;
    if (henka_play2d_create(loaded,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick || status.player!=player ||
        status.animation.state_id!=1U || status.motion.position.x!=-0.5f ||
        henka_scene_document2d_particle_tick(henka_play2d_projection(play))!=0 ||
        henka_scene_document2d_max_items(henka_play2d_projection(play),&count)!=HENKA_SUCCESS || count!=8 ||
        henka_scene_document2d_entity(henka_play2d_projection(play),tile_emitter,&tile_effect)!=HENKA_SUCCESS ||
        henka_scene_document2d_entity(henka_play2d_projection(play),graph_emitter,&graph_effect)!=HENKA_SUCCESS ||
        henka_scene_document2d_collect(henka_play2d_projection(play),items,8,&count)!=HENKA_SUCCESS ||
        count!=5 || items[1].visible || items[2].visible) goto cleanup;
    for (unsigned i=0U;i<120U;++i)
    {
        if (henka_play2d_step(play,(henka_controller2d_input){{1,0},false,false})!=HENKA_SUCCESS ||
            henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=(uint64_t)i+1U) goto cleanup;
        if (status.animation_event_count!=1U || status.animation_event.region_id!=status.animation_step.sample.region_id)
            goto cleanup;
        if (status.animation.state_id==2U) walking=true;
        if (status.animation_step.transitioned && status.animation_step.current_id==2U) last_graph_tick=status.tick;
        if (status.motion.blocked_x) blocked=true;
        const henka_play2d_trigger_event* events=henka_play2d_trigger_events(play,&count);
        for (size_t j=0U;j<count;++j)
        {
            if (henka_scene_document2d_tile_cell(henka_play2d_projection(play),events[j].cell_id,&owner,&x,&y)!=HENKA_SUCCESS ||
                owner!=layer || x!=1 || y!=0) goto cleanup;
            if (events[j].kind==HENKA_PLAY2D_TRIGGER_BEGIN) {began=true;last_tile_tick=status.tick;}
            if (events[j].kind==HENKA_PLAY2D_TRIGGER_STAY) stayed=true;
            if (events[j].kind==HENKA_PLAY2D_TRIGGER_END) ended=true;
        }
        const size_t expected_tile=last_tile_tick && status.tick-last_tile_tick<8U?2U:0U;
        const size_t expected_graph=last_graph_tick && status.tick-last_graph_tick<8U?1U:0U;
        if (henka_scene_document2d_particle_tick(henka_play2d_projection(play))!=status.tick ||
            henka_scene_document2d_collect(henka_play2d_projection(play),items,8,&count)!=HENKA_SUCCESS ||
            count!=5U+expected_tile+expected_graph || items[1].visible || items[2].visible) goto cleanup;
        size_t actual_tile=0,actual_graph=0;
        for (size_t k=3;k<count-2U;++k)
        {
            if (items[k].entity_id==tile_effect && items[k].material_key==HENKA_SPRITE2D_MATERIAL_ADDITIVE) ++actual_tile;
            else if (items[k].entity_id==graph_effect && items[k].material_key==HENKA_SPRITE2D_MATERIAL_ALPHA) ++actual_graph;
            else goto cleanup;
        }
        if (actual_tile!=expected_tile || actual_graph!=expected_graph) goto cleanup;
        if ((actual_tile && !saw_tile_effect) || (actual_graph && !saw_graph_effect))
        {
            if (henka_scene_document2d_submit(engine,henka_play2d_projection(play),items,draws,batches,8,&count)!=HENKA_SUCCESS ||
                !henka_engine_sprites2d_pending(engine) || henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS)
                goto cleanup;
        }
        saw_tile_effect=saw_tile_effect || actual_tile!=0U;
        saw_graph_effect=saw_graph_effect || actual_graph!=0U;
    }
    if (!began || !stayed || !ended || !blocked || !walking || !saw_tile_effect || !saw_graph_effect ||
        fabsf(status.motion.position.x-2.8f)>0.001f || status.animation.state_id!=1U)
        goto cleanup;
    henka_camera following;
    if (henka_scene_get_camera(henka_scene_document2d_scene(henka_play2d_projection(play)),&following)!=HENKA_SUCCESS ||
        following.position.x<=camera->position.x ||
        henka_scene_document2d_collect(henka_play2d_projection(play),items,8,&count)!=HENKA_SUCCESS || count!=5U ||
        fabsf(items[0].world.position.x-status.motion.position.x)>0.001f ||
        henka_scene_document2d_submit(engine,henka_play2d_projection(play),items,draws,batches,8,&count)!=HENKA_SUCCESS ||
        henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS) goto cleanup;
    prior=status;
    if (henka_play2d_step(play,(henka_controller2d_input){{2,0},false,false})==HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=prior.tick ||
        status.motion.position.x!=prior.motion.position.x || status.animation.elapsed_ticks!=prior.animation.elapsed_ticks ||
        henka_scene_document2d_particle_tick(henka_play2d_projection(play))!=prior.tick ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_play2d_create(loaded,assets,".",size,&restart)!=HENKA_SUCCESS ||
        henka_play2d_get_status(restart,&status)!=HENKA_SUCCESS || status.tick || status.motion.position.x!=-0.5f ||
        henka_scene_document2d_particle_tick(henka_play2d_projection(restart))!=0 ||
        henka_scene_document2d_collect(henka_play2d_projection(restart),items,8,&count)!=HENKA_SUCCESS || count!=5)
        goto cleanup;
    henka_play2d_destroy(restart);restart=NULL;
    henka_scene_document_id agent,body,ambient,point,blocker;
    if (henka_scene_document_get_object(d,player,&o)!=HENKA_SUCCESS) goto cleanup;
    o.id=HENKA_INVALID_SCENE_DOCUMENT_ID;
    o.player2d=(henka_scene_document_player2d){0};
    o.transform.position=(henka_vec3){2.5f,0.5f,0};
    if (henka_scene_document_add_object(d,&o,&agent)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){0.5f,0.5f,0};
    if (henka_scene_document_add_object(d,&o,&body)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,graph_emitter,&o)!=HENKA_SUCCESS) goto cleanup;
    o.particle2d_activation=HENKA_PARTICLE2D_AUTOSTART;o.particle2d_event_id=0;
    o.particle2d.duration_ticks=0;o.particle2d.interval_ticks=1;o.particle2d.burst_count=1;
    o.particle2d.velocity_min=o.particle2d.velocity_max=(henka_vec2){0,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS) goto cleanup;
    o=henka_scene_document_object_default();
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_AMBIENT,
        .color={0.1f,0.1f,0.1f},.minimum_layer=0,.maximum_layer=3};
    if (henka_scene_document_add_object(d,&o,&ambient)!=HENKA_SUCCESS) goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_POINT,
        .color={1,1,1},.radius=2,.intensity=1,.minimum_layer=0,.maximum_layer=3,.mask=1};
    if (henka_scene_document_add_object(d,&o,&point)!=HENKA_SUCCESS) goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_OCCLUDER,.mask=1,.half={0.1f,0.2f}};
    if (henka_scene_document_add_object(d,&o,&blocker)!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&restart)!=HENKA_SUCCESS) goto cleanup;
    body_world=calloc(1U,sizeof(*body_world));
    if (!body_world) goto cleanup;
    body_world->body_count=1U;
    body_world->bodies[0]=(henka_world2d_body){.id=body,.shape={.kind=HENKA_WORLD2D_CIRCLE,.radius=0.1f},
        .inverse_mass=1,.inverse_inertia=1,.layer=1U,.mask=1U,.velocity={6,0}};
    const henka_world2d_config body_config={{0,0},1.0f/(float)HENKA_PLAY2D_HZ,0.1f,0.01f,0.01f,1U,8U,0U};
    if (henka_play2d_bind_world(restart,body_world,&body_config)!=HENKA_SUCCESS) goto cleanup;
    const henka_controller2d_config nav_config={HENKA_CONTROLLER2D_TOP_DOWN,{0.2f,0.2f},
        6.0f,60.0f,0,0,20.0f,1U,0,0};
    henka_play2d_nav_grid nav_grid={{2.5f,0.5f},1.0f,3U,1U};
    henka_play2d_controller_status agent_status;
    if (henka_play2d_bind_controller(restart,agent,&nav_config)!=HENKA_SUCCESS ||
        henka_play2d_navigate(restart,agent,&nav_grid,2U,0U)!=HENKA_SUCCESS ||
        henka_play2d_get_controller(restart,agent,&agent_status)!=HENKA_SUCCESS ||
        agent_status.navigation.state!=HENKA_PLAY2D_NAV_UNREACHABLE) goto cleanup;
    nav_grid.height=2U;
    const henka_play2d_controller_input manual={agent,{{0,1},false,false}};
    if (henka_play2d_navigate(restart,agent,&nav_grid,2U,0U)!=HENKA_SUCCESS ||
        henka_play2d_navigate(restart,agent,&nav_grid,3U,0U)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_get_controller(restart,agent,&agent_status)!=HENKA_SUCCESS ||
        agent_status.navigation.state!=HENKA_PLAY2D_NAV_FOLLOWING || agent_status.navigation.count!=5U ||
        henka_play2d_step_with_inputs(restart,(henka_controller2d_input){0},&manual,1,NULL,0)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_get_status(restart,&status)!=HENKA_SUCCESS || status.tick) goto cleanup;
    const unsigned char wav[]={
        'R','I','F','F',44,0,0,0,'W','A','V','E','f','m','t',' ',16,0,0,0,
        1,0,1,0,128,187,0,0,0,119,1,0,2,0,16,0,'d','a','t','a',8,0,0,0,
        0,64,0,64,0,64,0,64};
    if (fopen_s(&reserved,wav_path,"wbx")!=0 || !reserved) goto cleanup;
    own_wav=true;
    if (fwrite(wav,1,sizeof(wav),reserved)!=sizeof(wav)) goto cleanup;
    {const int closed=fclose(reserved);reserved=NULL;if (closed!=0) goto cleanup;}
    const henka_audio_system_config audio_config={0};
    if (henka_audio_system_create(&audio_config,&audio)!=HENKA_SUCCESS ||
        henka_audio_clip_load_file(".",wav_path,&clip)!=HENKA_SUCCESS ||
        henka_script_behavior_runtime_create(&behaviors)!=HENKA_SUCCESS) goto cleanup;
    henka_script_behavior_handle handle;
    const henka_script_behavior_desc behavior={.entity_id=agent,.language=HENKA_SCRIPT_LANGUAGE_HENKASCRIPT,
        .enabled=true,.instruction_budget=32,.callback=play_probe_callback,.user_data=&probe,.behavior_id=1};
    henka_script_behavior_report behavior_report;
    if (henka_script_behavior_runtime_add(behaviors,&behavior,&handle)!=HENKA_SUCCESS ||
        henka_script_behavior_runtime_dispatch(behaviors,handle,HENKA_SCRIPT_LIFECYCLE_CREATE,0,0,&behavior_report)!=HENKA_SUCCESS ||
        henka_script_behavior_runtime_dispatch(behaviors,handle,HENKA_SCRIPT_LIFECYCLE_START,0,0,&behavior_report)!=HENKA_SUCCESS)
        goto cleanup;
    henka_script_behavior_desc body_behavior=behavior;
    body_behavior.entity_id=body;body_behavior.behavior_id=2;body_behavior.user_data=&body_probe;
    if (henka_script_behavior_runtime_add(behaviors,&body_behavior,&handle)!=HENKA_SUCCESS ||
        henka_script_behavior_runtime_dispatch(behaviors,handle,HENKA_SCRIPT_LIFECYCLE_CREATE,0,0,&behavior_report)!=HENKA_SUCCESS ||
        henka_script_behavior_runtime_dispatch(behaviors,handle,HENKA_SCRIPT_LIFECYCLE_START,0,0,&behavior_report)!=HENKA_SUCCESS ||
        henka_play2d_bind_behaviors(restart,behaviors)!=HENKA_SUCCESS) goto cleanup;
    henka_play2d_audio_cue cue={.source=agent,.emitter=agent,.event=HENKA_PLAY2D_AUDIO_NAV_ARRIVAL,
        .clip=clip,.voice=henka_audio_voice_desc_default()};
    cue.voice.looping=false;cue.voice.spatial=false;
    henka_play2d_audio_cue cues[4]={cue,cue,cue,cue};
    cues[1].source=body;cues[1].emitter=body;
    cues[1].event=HENKA_PLAY2D_AUDIO_BODY_CONTACT;cues[1].event_id=layer;
    cues[2]=cues[1];cues[2].event=HENKA_PLAY2D_AUDIO_BODY_TRIGGER;
    cues[3].event=HENKA_PLAY2D_AUDIO_CONTROLLER_TRIGGER;
    henka_play2d_audio_cue invalid_cue=cue;invalid_cue.voice.pitch=0.01f;
    if (henka_play2d_bind_audio_cues(restart,audio,&invalid_cue,1)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_bind_audio_cues(restart,audio,cues,4)!=HENKA_SUCCESS ||
        henka_play2d_step_with_inputs(restart,(henka_controller2d_input){0},&manual,1,NULL,0)!=HENKA_ERROR_INVALID_STATE ||
        probe.fixed || henka_audio_system_get_active_voice_count(audio)) goto cleanup;
    if (henka_play2d_attach_presentation(restart,graph_emitter,agent,(henka_vec2){0,0.25f})!=HENKA_SUCCESS ||
        henka_play2d_attach_presentation(restart,graph_emitter,agent,(henka_vec2){0,0})!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_particle_world_space(restart,graph_emitter)!=HENKA_SUCCESS ||
        henka_play2d_particle_world_space(restart,graph_emitter)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_attach_presentation(restart,point,agent,(henka_vec2){0.2f,0})!=HENKA_SUCCESS ||
        henka_play2d_attach_presentation(restart,blocker,agent,(henka_vec2){0.4f,0})!=HENKA_SUCCESS ||
        henka_play2d_light_softness(restart,point,3)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_light_softness(restart,point,0.5f)!=HENKA_SUCCESS)
        goto cleanup;
    const henka_camera2d_effect camera_effect={123U,8U,4U,{8,6},0.25f};
    if (henka_play2d_camera_effect(restart,&camera_effect)!=HENKA_SUCCESS) goto cleanup;
    bool detoured=false,saw_trail=false,saw_zoom=false;
    size_t audio_events=0;
    henka_entity trail_entity;
    if (henka_scene_document2d_entity(henka_play2d_projection(restart),graph_emitter,&trail_entity)!=HENKA_SUCCESS)
        goto cleanup;
    henka_sprite2d_item presentation_items[16];
    henka_sprite2d_draw presentation_draws[16];
    henka_sprite2d_batch presentation_batches[16];
    for (size_t i=0;i<60U;++i)
    {
        if (henka_play2d_step(restart,(henka_controller2d_input){0})!=HENKA_SUCCESS ||
            henka_play2d_get_controller(restart,agent,&agent_status)!=HENKA_SUCCESS) goto cleanup;
        detoured=detoured || agent_status.motion.position.y>1.4f;
        const henka_scene_document2d* live=henka_play2d_projection(restart);
        const henka_light2d_frame* lights=henka_scene_document2d_lighting(live);
        const henka_vec2 position=agent_status.motion.position;
        if (!lights || lights->point_count!=1 || lights->occluder_count!=1 ||
            fabsf(lights->points[0].position.x-position.x-0.2f)>0.001f ||
            fabsf(lights->points[0].position.y-position.y)>0.001f ||
            fabsf(lights->occluders[0].minimum.x-position.x-0.3f)>0.001f ||
            lights->soft_radius[0]!=0.5f) goto cleanup;
        henka_camera effect_view;
        if (henka_scene_get_camera(henka_scene_document2d_scene(live),&effect_view)!=HENKA_SUCCESS)
            goto cleanup;
        saw_zoom=saw_zoom || effect_view.orthographic_height>camera->orthographic_height+0.01f;
        if (i==10U && effect_view.orthographic_height!=camera->orthographic_height) goto cleanup;
        if (henka_scene_document2d_collect(live,presentation_items,16,&count)!=HENKA_SUCCESS) goto cleanup;
        size_t trail_count=0;
        for (size_t j=0;j<count;++j)
            if (presentation_items[j].entity_id==trail_entity && presentation_items[j].visible)
            {
                ++trail_count;
                if (presentation_items[j].world.position.y<position.y+0.25f-0.05f) saw_trail=true;
            }
        if (trail_count!=(i<7U?i+1U:8U)) goto cleanup;
        if (i==7U)
        {
            if (henka_scene_document2d_submit(engine,live,presentation_items,presentation_draws,
                presentation_batches,16,&count)!=HENKA_SUCCESS ||
                henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS) goto cleanup;
        }
        henka_play2d_gameplay_report gameplay;
        if (henka_play2d_get_gameplay_report(restart,&gameplay)!=HENKA_SUCCESS ||
            gameplay.tick!=i+1U || gameplay.behavior_failed || gameplay.audio_failed ||
            gameplay.first_error!=HENKA_SUCCESS || probe.fixed!=i+1U || probe.last_tick!=i+1U) goto cleanup;
        audio_events+=gameplay.audio_attempted;
    }
    float pcm[8]={0};
    if (!body_probe.trigger_enter || !body_probe.trigger_exit || !body_probe.collision_enter ||
        body_probe.other!=layer || body_probe.fixed!=60U ||
        audio_events<3U || henka_audio_system_get_active_voice_count(audio)!=3U ||
        henka_audio_system_mix(audio,pcm,4U)!=HENKA_SUCCESS || fabsf(pcm[0])<0.01f) goto cleanup;
    henka_entity agent_entity,attached_entity;
    henka_transform agent_transform,attached_transform;
    if (henka_scene_document2d_entity(henka_play2d_projection(restart),graph_emitter,&attached_entity)!=HENKA_SUCCESS ||
        henka_scene_get_entity_local_transform(henka_scene_document2d_scene(henka_play2d_projection(restart)),
            attached_entity,&attached_transform)!=HENKA_SUCCESS ||
        fabsf(attached_transform.position.x-4.5f)>0.001f || fabsf(attached_transform.position.y-0.75f)>0.001f) goto cleanup;
    if (!detoured || !saw_trail || !saw_zoom || agent_status.navigation.state!=HENKA_PLAY2D_NAV_ARRIVED ||
        fabsf(agent_status.motion.position.x-4.5f)>0.001f ||
        fabsf(agent_status.motion.position.y-0.5f)>0.001f ||
        henka_scene_document2d_entity(henka_play2d_projection(restart),agent,&agent_entity)!=HENKA_SUCCESS ||
        henka_scene_get_entity_local_transform(henka_scene_document2d_scene(henka_play2d_projection(restart)),
            agent_entity,&agent_transform)!=HENKA_SUCCESS ||
        fabsf(agent_transform.position.x-4.5f)>0.001f ||
        henka_play2d_cancel_navigation(restart,agent)!=HENKA_SUCCESS ||
        henka_play2d_step_with_inputs(restart,(henka_controller2d_input){0},&manual,1,NULL,0)!=HENKA_SUCCESS ||
        henka_play2d_get_controller(restart,agent,&agent_status)!=HENKA_SUCCESS ||
        agent_status.navigation.state!=HENKA_PLAY2D_NAV_IDLE || agent_status.motion.position.y<=0.5f) goto cleanup;
    henka_play2d_nav_grid return_grid={{1.5f,0.5f},1.0f,4U,2U};
    if (henka_play2d_navigate(restart,agent,&return_grid,0U,0U)!=HENKA_SUCCESS) goto cleanup;
    bool agent_entered=false,agent_stayed=false;
    for (size_t j=0;j<80U;++j)
    {
        if (henka_play2d_step(restart,(henka_controller2d_input){0})!=HENKA_SUCCESS) goto cleanup;
        const henka_play2d_trigger_event* actor_events=henka_play2d_controller_trigger_events(restart,agent,&count);
        for (size_t k=0;k<count;++k)
        {
            if (henka_scene_document2d_tile_cell(henka_play2d_projection(restart),actor_events[k].cell_id,
                &owner,&x,&y)!=HENKA_SUCCESS || owner!=layer || x!=1 || y!=0) goto cleanup;
            agent_entered=agent_entered || actor_events[k].kind==HENKA_PLAY2D_TRIGGER_BEGIN;
            agent_stayed=agent_stayed || actor_events[k].kind==HENKA_PLAY2D_TRIGGER_STAY;
        }
    }
    if (!agent_entered || !agent_stayed ||
        henka_play2d_get_controller(restart,agent,&agent_status)!=HENKA_SUCCESS ||
        agent_status.navigation.state!=HENKA_PLAY2D_NAV_ARRIVED) goto cleanup;
    const henka_play2d_trigger_event* actor_events=henka_play2d_controller_trigger_events(restart,agent,&count);
    if (!actor_events || count!=1U || actor_events[0].kind!=HENKA_PLAY2D_TRIGGER_STAY ||
        henka_play2d_step_with_inputs(restart,(henka_controller2d_input){0},&manual,1,NULL,0)!=HENKA_ERROR_INVALID_STATE)
        goto cleanup;
    actor_events=henka_play2d_controller_trigger_events(restart,agent,&count);
    if (!actor_events || count!=1U || actor_events[0].kind!=HENKA_PLAY2D_TRIGGER_STAY ||
        henka_play2d_cancel_navigation(restart,agent)!=HENKA_SUCCESS) goto cleanup;
    bool agent_exited=false;
    for (size_t j=0;j<20U;++j)
    {
        if (henka_play2d_step_with_inputs(restart,(henka_controller2d_input){0},&manual,1,NULL,0)!=HENKA_SUCCESS) goto cleanup;
        actor_events=henka_play2d_controller_trigger_events(restart,agent,&count);
        for (size_t k=0;k<count;++k) agent_exited=agent_exited || actor_events[k].kind==HENKA_PLAY2D_TRIGGER_END;
    }
    if (!agent_exited || !probe.trigger_enter || !probe.trigger_stay || !probe.trigger_exit || probe.other!=layer) goto cleanup;
    /* Authored behavior loading is explicit: creation cannot execute scripts,
     * and stepping before successful lifecycle startup is rejected. */
    if (fopen_s(&reserved,script_path,"wbx")!=0 || !reserved) goto cleanup;
    own_script=true;
    {
        const char source[]=
            "fn OnCreate() { state_set_i32(80, 1); } "
            "fn OnStart() { state_set_i32(81, 2); } "
            "fn OnFixedUpdate() { state_set_i32(82, 3); emit(7); } "
            "fn OnEvent() { state_set_i32(83, event_id()); } "
            "fn OnDestroy() { state_set_i32(84, 4); } "
            "fn OnStop() { state_set_i32(85, 5); }";
        if (fwrite(source,1,sizeof(source)-1U,reserved)!=sizeof(source)-1U) goto cleanup;
        const int closed=fclose(reserved);reserved=NULL;
        if (closed!=0) goto cleanup;
    }
    henka_scene_document_behavior authored=henka_scene_document_behavior_default();
    authored.enabled=true;authored.language=HENKA_SCRIPT_LANGUAGE_HENKASCRIPT;
    (void)snprintf(authored.asset_path,sizeof(authored.asset_path),"%s",script_path);
    henka_scene_document_behavior_id script_id;
    if (henka_scene_document_add_behavior(d,agent,&authored,&script_id)!=HENKA_SUCCESS ||
        henka_script_host_create(&script_host)!=HENKA_SUCCESS ||
        henka_script_state_store_create(&script_store)!=HENKA_SUCCESS ||
        henka_script_host_set_state_store(script_host,script_store)!=HENKA_SUCCESS ||
        henka_script_host_bind_api(script_host,HENKA_SCRIPT_API_EVENTS_EMIT,&(size_t){0U})!=HENKA_SUCCESS ||
        henka_script_host_bind_api(script_host,HENKA_SCRIPT_API_STATE_SET_I32,&(size_t){0U})!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&scripted)==HENKA_SUCCESS || scripted ||
        henka_play2d_create_with_behaviors(d,assets,".",size,script_host,128U,&scripted)!=HENKA_SUCCESS ||
        henka_script_state_store_get_count(script_store)!=0U ||
        henka_play2d_step(scripted,(henka_controller2d_input){0})!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_start_behaviors(scripted)!=HENKA_SUCCESS ||
        henka_play2d_start_behaviors(scripted)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_bind_behaviors(scripted,behaviors)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_step(scripted,(henka_controller2d_input){0})!=HENKA_SUCCESS) goto cleanup;
    {
        henka_play2d_gameplay_report report;
        if (henka_play2d_get_gameplay_report(scripted,&report)!=HENKA_SUCCESS ||
            report.tick!=1U || report.behavior_failed || report.first_error!=HENKA_SUCCESS ||
            henka_script_host_get_pending_event_count(script_host)!=0U) goto cleanup;
        henka_play2d_destroy(scripted);scripted=NULL;
        const int32_t expected[]={1,2,3,7,4,5};
        for (size_t k=0;k<sizeof(expected)/sizeof(expected[0]);++k)
        {
            henka_script_state_value value;bool present=false;
            if (henka_script_state_store_get(script_store,(henka_script_state_identity){agent,script_id},
                80U+(uint32_t)k,&value,&present)!=HENKA_SUCCESS || !present ||
                value.type!=HENKA_SCRIPT_STATE_VALUE_I32 || value.as.i32!=expected[k]) goto cleanup;
        }
    }
    if (henka_scene_document_get_object(loaded,graph_emitter,&o)!=HENKA_SUCCESS) goto cleanup;
    o.particle2d_event_id=UINT64_MAX;
    if (henka_scene_document_set_object(loaded,&o)!=HENKA_SUCCESS ||
        henka_play2d_create(loaded,assets,".",size,&rejected)==HENKA_SUCCESS || rejected) goto cleanup;
    o.particle2d_event_id=2U;
    if (henka_scene_document_set_object(loaded,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(loaded,player,&o)!=HENKA_SUCCESS) goto cleanup;
    (void)snprintf(o.player2d.animation_path,sizeof(o.player2d.animation_path),"%s","assets/__missing_player__.hag2");
    if (henka_scene_document_set_object(loaded,&o)!=HENKA_SUCCESS ||
        henka_play2d_create(loaded,assets,".",size,&rejected)==HENKA_SUCCESS || rejected) goto cleanup;
    ok=true;
cleanup:
    (void)henka_engine_submit_sprites2d(engine,NULL);
    henka_scene_document2d_destroy(preview);
    henka_play2d_destroy(scripted);
    henka_script_host_destroy(script_host);henka_script_state_store_destroy(script_store);
    henka_play2d_destroy(rejected);henka_play2d_destroy(restart);henka_play2d_destroy(play);
    henka_script_behavior_runtime_destroy(behaviors);
    free(body_world);
    henka_audio_clip_destroy(clip);henka_audio_system_destroy(audio);
    if (reserved) {(void)fclose(reserved);reserved=NULL;}
    if (own_script && remove(script_path)!=0) ok=false;
    if (own_wav && remove(wav_path)!=0) ok=false;
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    if (reserved) (void)fclose(reserved);
    if (own_scene && remove(scene_path)!=0) ok=false;
    if (own_graph && remove(graph_path)!=0) ok=false;
    if (own_tileset && remove(tileset_path)!=0) ok=false;
    if (own_map && remove(map_path)!=0) ok=false;
    if (!ok) fputs("Persisted 2D Play fixture failed\n",stderr);
    return ok;
}

/* Independent actors and the player share a real HAG2 resource but not
 * their cursors. Verify authoring isolation, preview restoration and the
 * sparse runtime condition transaction using an actual saved document. */
static bool check_passive_animation(henka_engine* engine,const henka_camera* camera,henka_viewport viewport)
{
    const char* graph_path="passive-animation-regression.hag2";
    const char* scene_path="passive-animation-regression.hscene";
    const char* atlas_path="assets/textures/cube_albedo.png";
    henka_scene_document *d=NULL,*loaded=NULL,*edited=NULL;
    henka_scene_document2d *preview=NULL,*candidate=NULL,*mismatch=NULL;
    henka_play2d *play=NULL,*restart=NULL;
    henka_world2d* initial_world=NULL;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture* atlas=NULL;
    henka_texture_info info;
    const henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_scene_document_id group,first,second,player;
    henka_document2d_animation_status a,b,prior_a,prior_b;
    henka_play2d_status prior,after;
    henka_entity entity;
    henka_scene_sprite2d sprite;
    henka_sprite2d_item items[3];
    henka_sprite2d_draw draws[3];
    henka_sprite2d_batch batches[3];
    size_t draw_count;
    bool frame_active=false;
    const henka_camera2d_viewport size={viewport.width,viewport.height};
    uint8_t wire[256];
    FILE* f=NULL;
    bool own_graph=false,own_scene=false,ok=false,equal=false;
    if (!assets || henka_assets_load_texture_with_descriptor(assets,atlas_path,&descriptor,&atlas)!=HENKA_SUCCESS ||
        henka_texture_get_info(atlas,&info)!=HENKA_SUCCESS || !info.backend_ready || info.fallback_alias ||
        info.width<2 || info.width%2 || info.height<=0) goto cleanup;
    const uint32_t w=(uint32_t)info.width,h=(uint32_t)info.height;
    const henka_sprite2d_frame frames[]={{1,2},{2,2},{2,3}};
    const henka_animation2d_state_def states[]={{1,frames,2,HENKA_SPRITE2D_LOOP},{2,frames+2,1,HENKA_SPRITE2D_LOOP}};
    const henka_animation2d_transition transitions[]={{1,2,0,HENKA_PLAY2D_MOVING,0,0,false},
        {2,1,0,0,HENKA_PLAY2D_MOVING,0,false}};
    const henka_animation2d_graph graph={states,2,transitions,2};
    if (fopen_s(&f,graph_path,"wbx")!=0 || !f) goto cleanup;
    own_graph=true;
    {const int closed=fclose(f);f=NULL;if (closed!=0) goto cleanup;}
    if (henka_animation2d_asset_save_file(&graph,".",graph_path,wire,sizeof(wire))!=HENKA_SUCCESS ||
        henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_create(&edited)!=HENKA_SUCCESS || henka_scene_document_set_camera(d,camera)!=HENKA_SUCCESS)
        goto cleanup;
    if (henka_scene_document_add_object(d,&o,&group)!=HENKA_SUCCESS) goto cleanup;
    o.sprite2d.enabled=true;o.sprite2d.descriptor=descriptor;o.sprite2d.tint=(henka_vec4){1,1,1,1};
    o.sprite2d.region=(henka_sprite2d_region){w,h,0,0,w/2U,h,(float)h,{0.5f,0.5f},false,false,descriptor.vertical_flip};
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s",atlas_path);
    o.animation2d_enabled=true;o.animation2d_initial_state=1;
    (void)snprintf(o.animation2d_path,sizeof(o.animation2d_path),"%s",graph_path);
    o.parent_id=group;o.transform.position.x=-0.5f;
    if (henka_scene_document_add_object(d,&o,&first)!=HENKA_SUCCESS) goto cleanup;
    o.parent_id=HENKA_INVALID_SCENE_DOCUMENT_ID;o.transform.position.x=0.5f;
    o.animation2d_initial_state=2;o.animation2d_flags=HENKA_PLAY2D_MOVING;
    if (henka_scene_document_add_object(d,&o,&second)!=HENKA_SUCCESS) goto cleanup;
    o.animation2d_enabled=false;o.player2d.enabled=true;o.player2d.initial_state=1;
    o.player2d.controller=(henka_controller2d_config){HENKA_CONTROLLER2D_TOP_DOWN,{0.2f,0.2f},6,60,0,0,10,1,0,0};
    (void)snprintf(o.player2d.animation_path,sizeof(o.player2d.animation_path),"%s",graph_path);
    o.transform.position=(henka_vec3){0,-0.5f,0};
    if (henka_scene_document_add_object(d,&o,&player)!=HENKA_SUCCESS) goto cleanup;
    if (fopen_s(&f,scene_path,"wbx")!=0 || !f) goto cleanup;
    own_scene=true;
    {const int closed=fclose(f);f=NULL;if (closed!=0) goto cleanup;}
    if (henka_scene_document_save_file(d,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document2d_create_with_root(loaded,assets,".",size,&preview)!=HENKA_SUCCESS ||
        henka_scene_document2d_animation_count(preview)!=2 || henka_scene_document2d_graph_count(preview)!=1 ||
        henka_scene_document2d_animation_status(preview,first,&a)!=HENKA_SUCCESS || a.animation.state_id!=1 ||
        henka_scene_document2d_animation_status(preview,second,&b)!=HENKA_SUCCESS || b.animation.state_id!=2 ||
        henka_scene_document2d_step_preview(preview)!=HENKA_SUCCESS ||
        henka_scene_document2d_step_preview(preview)!=HENKA_SUCCESS ||
        henka_scene_document2d_particle_tick(preview)!=2 ||
        henka_scene_document2d_animation_status(preview,first,&a)!=HENKA_SUCCESS || a.step.sample.region_id!=2 ||
        a.event_count!=1 || henka_scene_document2d_set_particle_tick(preview,7)!=HENKA_ERROR_INVALID_STATE)
        goto cleanup;
    if (henka_scene_document_copy(edited,loaded)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(edited,first,&o)!=HENKA_SUCCESS) goto cleanup;
    o.sprite2d.tint.w=0.5f;
    if (henka_scene_document_set_object(edited,&o)!=HENKA_SUCCESS ||
        henka_scene_document2d_create_with_root(edited,assets,".",size,&candidate)!=HENKA_SUCCESS ||
        henka_scene_document2d_restore_preview(candidate,preview)!=HENKA_SUCCESS ||
        henka_scene_document2d_particle_tick(candidate)!=2 ||
        henka_scene_document2d_animation_status(candidate,first,&b)!=HENKA_SUCCESS ||
        b.animation.elapsed_ticks!=a.animation.elapsed_ticks ||
        henka_scene_document2d_entity(candidate,first,&entity)!=HENKA_SUCCESS ||
        henka_scene_get_entity_sprite2d(henka_scene_document2d_scene(candidate),entity,&sprite)!=HENKA_SUCCESS ||
        sprite.region.x!=w/2U || sprite.tint.w!=0.5f) goto cleanup;
    o.animation2d_initial_state=2;
    if (henka_scene_document_set_object(edited,&o)!=HENKA_SUCCESS ||
        henka_scene_document2d_create_with_root(edited,assets,".",size,&mismatch)!=HENKA_SUCCESS ||
        henka_scene_document2d_restore_preview(mismatch,preview)!=HENKA_ERROR_INVALID_STATE ||
        henka_scene_document2d_particle_tick(mismatch)!=0 ||
        henka_scene_document2d_reset_preview(candidate)!=HENKA_SUCCESS ||
        henka_scene_document2d_particle_tick(candidate)!=0 ||
        henka_scene_document2d_animation_status(candidate,first,&a)!=HENKA_SUCCESS || a.step.sample.region_id!=1)
        goto cleanup;
    if (henka_play2d_create(loaded,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_scene_document2d_graph_count(henka_play2d_projection(play))!=1) goto cleanup;
    initial_world=calloc(1U,sizeof(*initial_world));
    if (!initial_world) goto cleanup;
    const henka_world2d_config world_config={{0,0},1.0f/(float)HENKA_PLAY2D_HZ,0.1f,0.01f,0.01f,1U,8U,0U};
    initial_world->body_count=1U;
    initial_world->bodies[0]=(henka_world2d_body){.id=first,.shape={.kind=HENKA_WORLD2D_CIRCLE,.radius=0.1f},
        .inverse_mass=1,.inverse_inertia=1,.layer=1U,.mask=1U,.velocity={0.6f,0}};
    if (henka_play2d_bind_world(play,initial_world,&world_config)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_world(play)) goto cleanup;
    initial_world->bodies[0].id=second;
    if (henka_play2d_bind_world(play,initial_world,&world_config)!=HENKA_SUCCESS ||
        !henka_play2d_world(play) || henka_play2d_world(play)->bodies[0].position.x!=0.5f ||
        henka_play2d_bind_world(play,initial_world,&world_config)!=HENKA_ERROR_INVALID_STATE)
        goto cleanup;
    const henka_play2d_animation_input inputs[]={{first,HENKA_PLAY2D_MOVING},{second,0}};
    const henka_controller2d_input move={{1,0},false,false};
    if (henka_play2d_step_with_animation_inputs(play,move,inputs,2)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&prior)!=HENKA_SUCCESS || prior.tick!=1 ||
        henka_scene_document2d_animation_status(henka_play2d_projection(play),first,&prior_a)!=HENKA_SUCCESS ||
        henka_scene_document2d_animation_status(henka_play2d_projection(play),second,&prior_b)!=HENKA_SUCCESS ||
        prior_a.animation.state_id!=2 || prior_b.animation.state_id!=1 ||
        !prior_a.step.transitioned || !prior_b.step.transitioned ||
        prior_a.flags!=HENKA_PLAY2D_MOVING || prior_b.flags!=0 ||
        henka_play2d_world(play)->tick!=1U ||
        fabsf(henka_play2d_world(play)->bodies[0].position.x-0.51f)>0.0001f ||
        henka_scene_document2d_entity(henka_play2d_projection(play),second,&entity)!=HENKA_SUCCESS)
        goto cleanup;
    henka_transform body_pose;
    if (henka_scene_get_entity_local_transform(henka_scene_document2d_scene(henka_play2d_projection(play)),
        entity,&body_pose)!=HENKA_SUCCESS || fabsf(body_pose.position.x-0.51f)>0.0001f) goto cleanup;
    if (henka_scene_document2d_submit(engine,henka_play2d_projection(play),items,draws,batches,3,&draw_count)!=HENKA_SUCCESS ||
        draw_count!=3 || engine->sprite2d_submission.draw_count!=3) goto cleanup;
    const henka_sprite2d_submission queued=engine->sprite2d_submission;
    if (henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS ||
        henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
    frame_active=true;henka_renderer_clear_frame(engine->renderer);
    if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&queued)!=HENKA_SUCCESS ||
        henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
    frame_active=false;
    const uint64_t revision=henka_scene_get_render_revision(henka_scene_document2d_scene(henka_play2d_projection(play)));
    const henka_play2d_animation_input duplicate[]={{first,0},{first,HENKA_PLAY2D_MOVING}},unknown={player,0};
    if (henka_play2d_step_with_animation_inputs(play,move,duplicate,2)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_step_with_animation_inputs(play,move,&unknown,1)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_get_status(play,&after)!=HENKA_SUCCESS || after.tick!=prior.tick ||
        after.motion.position.x!=prior.motion.position.x ||
        henka_scene_get_render_revision(henka_scene_document2d_scene(henka_play2d_projection(play)))!=revision ||
        henka_scene_document2d_animation_status(henka_play2d_projection(play),first,&a)!=HENKA_SUCCESS ||
        henka_scene_document2d_animation_status(henka_play2d_projection(play),second,&b)!=HENKA_SUCCESS ||
        a.animation.elapsed_ticks!=prior_a.animation.elapsed_ticks || b.animation.elapsed_ticks!=prior_b.animation.elapsed_ticks ||
        henka_play2d_world(play)->tick!=1U ||
        fabsf(henka_play2d_world(play)->bodies[0].position.x-0.51f)>0.0001f)
        goto cleanup;
    if (henka_play2d_step(play,move)!=HENKA_SUCCESS ||
        henka_scene_document2d_animation_status(henka_play2d_projection(play),first,&a)!=HENKA_SUCCESS ||
        a.flags!=HENKA_PLAY2D_MOVING || a.animation.state_id!=2 ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_play2d_create(loaded,assets,".",size,&restart)!=HENKA_SUCCESS ||
        henka_scene_document2d_animation_status(henka_play2d_projection(restart),first,&a)!=HENKA_SUCCESS ||
        a.flags || a.animation.state_id!=1 || a.animation.elapsed_ticks ||
        henka_play2d_world(restart) || henka_play2d_world(play)->tick!=2U ||
        fabsf(henka_play2d_world(play)->bodies[0].position.x-0.52f)>0.0001f) goto cleanup;
    const henka_controller2d_config other={HENKA_CONTROLLER2D_TOP_DOWN,{0.1f,0.1f},6,360,0,0,10,1,0,0};
    if (henka_play2d_bind_controller(restart,first,&other)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_bind_controller(restart,second,&other)!=HENKA_SUCCESS ||
        henka_play2d_bind_controller(restart,second,&other)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_bind_world(restart,initial_world,&world_config)!=HENKA_ERROR_INVALID_STATE ||
        henka_play2d_world(restart)) goto cleanup;
    const henka_play2d_controller_input other_input={second,{{-1,0},false,false}};
    const henka_play2d_controller_input duplicates[]={other_input,other_input};
    const henka_play2d_animation_input custom={second,UINT32_C(256)};
    henka_play2d_controller_status controller;
    if (henka_play2d_step_with_inputs(restart,move,&other_input,1U,&custom,1U)!=HENKA_SUCCESS ||
        henka_play2d_get_controller(restart,second,&controller)!=HENKA_SUCCESS ||
        fabsf(controller.motion.position.x-0.4f)>0.0001f || !controller.controller.facing_left ||
        henka_scene_document2d_animation_status(henka_play2d_projection(restart),second,&b)!=HENKA_SUCCESS ||
        b.flags!=(UINT32_C(256)|HENKA_PLAY2D_MOVING|HENKA_PLAY2D_FACING_LEFT) ||
        henka_scene_document2d_entity(henka_play2d_projection(restart),second,&entity)!=HENKA_SUCCESS ||
        henka_scene_get_entity_local_transform(henka_scene_document2d_scene(henka_play2d_projection(restart)),
            entity,&body_pose)!=HENKA_SUCCESS || fabsf(body_pose.position.x-0.4f)>0.0001f ||
        henka_play2d_step_with_inputs(restart,move,duplicates,2U,NULL,0U)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_get_status(restart,&after)!=HENKA_SUCCESS || after.tick!=1U ||
        henka_play2d_get_controller(restart,second,&controller)!=HENKA_SUCCESS ||
        fabsf(controller.motion.position.x-0.4f)>0.0001f ||
        henka_play2d_step(restart,move)!=HENKA_SUCCESS ||
        henka_play2d_get_controller(restart,second,&controller)!=HENKA_SUCCESS ||
        controller.controller.velocity.x!=0.0f ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal) goto cleanup;
    ok=true;
cleanup:
    free(initial_world);
    (void)henka_engine_submit_sprites2d(engine,NULL);
    if (frame_active) (void)henka_renderer_end_frame(engine->renderer);
    henka_play2d_destroy(restart);henka_play2d_destroy(play);
    henka_scene_document2d_destroy(mismatch);henka_scene_document2d_destroy(candidate);henka_scene_document2d_destroy(preview);
    henka_scene_document_destroy(edited);henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    if (f) (void)fclose(f);
    if (own_scene && remove(scene_path)!=0) ok=false;
    if (own_graph && remove(graph_path)!=0) ok=false;
    return ok;
}

static const henka_world2d_body* coupled_test_body(const henka_play2d* play,henka_scene_document_id id)
{
    const henka_world2d* world=henka_play2d_world(play);
    if (!world) return NULL;
    for (size_t i=0;i<world->body_count;++i)
        if (world->bodies[i].id==id) return &world->bodies[i];
    return NULL;
}

static bool check_coupled_physics(henka_engine* engine,const henka_camera* camera,henka_viewport viewport)
{
    const char* atlas_path="assets/textures/cube_albedo.png";
    henka_scene_document* d=NULL;
    henka_play2d* play=NULL;
    henka_world2d* initial=calloc(1U,sizeof(*initial));
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_texture* atlas=NULL;
    henka_texture_info info;
    const henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
    const henka_camera2d_viewport size={viewport.width,viewport.height};
    const henka_controller2d_config config={HENKA_CONTROLLER2D_TOP_DOWN,{0.25f,0.25f},6,360,0,0,20,1,0,0};
    const henka_world2d_config world_config={{0,0},1.0f/(float)HENKA_PLAY2D_HZ,0.1f,0.01f,0.01f,1,24,0};
    henka_scene_document_id player,agent,body,wall;
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_scene_document* loaded=NULL;
    const char* world_path="henka_coupled_physics_regression.h2pw";
    const char* scene_path="henka_coupled_physics_regression.hscene";
    void* bytes=NULL;
    FILE* reserved=NULL;
    bool owns_world=false,owns_scene=false,equal=false,ok=false;
    if (!initial || !assets || henka_assets_load_texture_with_descriptor(assets,atlas_path,&descriptor,&atlas)!=HENKA_SUCCESS ||
        henka_texture_get_info(atlas,&info)!=HENKA_SUCCESS || info.width<1 || info.height<1 ||
        info.fallback_alias || !info.backend_ready ||
        henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_set_camera(d,camera)!=HENKA_SUCCESS)
        goto cleanup;
    o.sprite2d.enabled=true;o.sprite2d.descriptor=descriptor;o.sprite2d.tint=(henka_vec4){1,1,1,1};
    o.sprite2d.region=(henka_sprite2d_region){(uint32_t)info.width,(uint32_t)info.height,0,0,
        (uint32_t)info.width,(uint32_t)info.height,(float)info.height,{0.5f,0.5f},false,false,descriptor.vertical_flip};
    (void)snprintf(o.sprite2d.atlas_path,sizeof(o.sprite2d.atlas_path),"%s",atlas_path);
    o.transform.position=(henka_vec3){-2,0,0};o.player2d.enabled=true;o.player2d.controller=config;
    if (henka_scene_document_add_object(d,&o,&player)!=HENKA_SUCCESS) goto cleanup;
    o.player2d=(henka_scene_document_player2d){0};o.transform.position=(henka_vec3){2,2,0};
    if (henka_scene_document_add_object(d,&o,&agent)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){-1,0,0};
    if (henka_scene_document_add_object(d,&o,&body)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){2,0,0};
    if (henka_scene_document_add_object(d,&o,&wall)!=HENKA_SUCCESS) goto cleanup;
    initial->body_count=2;
    initial->bodies[0]=(henka_world2d_body){.id=body,.shape={.kind=HENKA_WORLD2D_CIRCLE,.radius=0.25f},
        .inverse_mass=1,.inverse_inertia=1,.layer=1,.mask=1};
    initial->bodies[1]=(henka_world2d_body){.id=wall,.layer=1,.mask=1};
    if (henka_world2d_box((henka_vec2){0.25f,1},&initial->bodies[1].shape)!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_bind_world(play,initial,&world_config)!=HENKA_SUCCESS ||
        henka_play2d_bind_controller(play,agent,&config)!=HENKA_SUCCESS) goto cleanup;
    const henka_play2d_collision_binding bindings[]={{agent,1,0.5f},{player,1,0.5f}};
    const henka_play2d_collision_binding duplicate[]={{agent,1,0},{agent,1,0}};
    if (henka_play2d_enable_coupled_physics(play,duplicate,2)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_world(play)->body_count!=2U ||
        henka_play2d_enable_coupled_physics(play,bindings,2)!=HENKA_SUCCESS ||
        henka_play2d_world(play)->body_count!=4U ||
        henka_play2d_world_set_kinematic_velocity(play,player,(henka_vec2){2,0},0)!=HENKA_ERROR_INVALID_STATE)
        goto cleanup;
    const henka_controller2d_input right={{1,0},false,false};
    bool pushed=false;
    for (size_t i=0;i<12;++i)
    {
        if (henka_play2d_step(play,right)!=HENKA_SUCCESS) goto cleanup;
        const henka_world2d* world=henka_play2d_world(play);
        for (size_t j=0;j<world->event_count;++j)
            if (world->events[j].contact.first_id==player && world->events[j].contact.second_id==body &&
                !world->events[j].contact.trigger) pushed=true;
    }
    const henka_world2d_body* dynamic=coupled_test_body(play,body);
    const henka_world2d_body* proxy=coupled_test_body(play,player);
    henka_play2d_status status;
    if (!pushed || !dynamic || !proxy || dynamic->position.x< -0.8f ||
        dynamic->velocity.x<5.0f || !proxy->kinematic ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=12 ||
        proxy->position.x!=status.motion.position.x) goto cleanup;
    const uint64_t revision=henka_scene_get_render_revision(henka_scene_document2d_scene(henka_play2d_projection(play)));
    const henka_play2d_controller_input bad[]={{agent,right},{agent,right}};
    if (henka_play2d_step_with_inputs(play,right,bad,2,NULL,0)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_play2d_world(play)->tick!=12 ||
        henka_scene_get_render_revision(henka_scene_document2d_scene(henka_play2d_projection(play)))!=revision)
        goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    /* Body pinned against a wall: the prescribed push must stop or the
     * entire tick must fail. The normal retry must make progress. */
    if (henka_scene_document_get_object(d,player,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position.x=-0.5f;
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,body,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position.x=0;
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,wall,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position.x=0.5f;
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_bind_world(play,initial,&world_config)!=HENKA_SUCCESS ||
        henka_play2d_bind_controller(play,agent,&config)!=HENKA_SUCCESS ||
        henka_play2d_enable_coupled_physics(play,bindings,2)!=HENKA_SUCCESS ||
        henka_play2d_step(play,right)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=1 ||
        !status.motion.blocked_x || fabsf(status.motion.position.x+0.5f)>0.002f) goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    /* Opposing controllers use the same simultaneous sweep even with no
     * independently authored rigid body. */
    if (henka_scene_document_get_object(d,player,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position.x=-1;
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,agent,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){1,0,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&play)!=HENKA_SUCCESS) goto cleanup;
    memset(initial,0,sizeof(*initial));
    if (henka_play2d_bind_world(play,initial,&world_config)!=HENKA_SUCCESS ||
        henka_play2d_bind_controller(play,agent,&config)!=HENKA_SUCCESS ||
        henka_play2d_enable_coupled_physics(play,bindings,2)!=HENKA_SUCCESS) goto cleanup;
    const henka_play2d_controller_input left={agent,{{-1,0},false,false}};
    henka_play2d_controller_status other;
    bool contact=false;
    for (size_t i=0;i<30;++i)
    {
        if (henka_play2d_step_with_inputs(play,right,&left,1,NULL,0)!=HENKA_SUCCESS ||
            henka_play2d_get_status(play,&status)!=HENKA_SUCCESS ||
            henka_play2d_get_controller(play,agent,&other)!=HENKA_SUCCESS ||
            other.motion.position.x-status.motion.position.x<0.4999f) goto cleanup;
        const henka_world2d* world=henka_play2d_world(play);
        for (size_t j=0;j<world->event_count;++j)
            if (world->events[j].contact.first_id==player && world->events[j].contact.second_id==agent &&
                !world->events[j].contact.trigger) contact=true;
    }
    if (!contact || !status.motion.blocked_x || !other.motion.blocked_x ||
        fabsf(status.motion.position.x+0.25f)>0.002f || fabsf(other.motion.position.x-0.25f)>0.002f)
        goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    /* Ride a translating support, then jump from its actual current pose. */
    const henka_controller2d_config platformer={HENKA_CONTROLLER2D_PLATFORMER,{0.25f,0.25f},
        6,360,18,5,20,1,4,4};
    const henka_play2d_collision_binding solo={player,1,0.5f};
    if (henka_scene_document_get_object(d,player,&o)!=HENKA_SUCCESS) goto cleanup;
    o.player2d.controller=platformer;o.transform.position=(henka_vec3){0,0.5f,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,body,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){0,0,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS) goto cleanup;
    memset(initial,0,sizeof(*initial));initial->body_count=1;
    initial->bodies[0]=(henka_world2d_body){.id=body,.kinematic=true,.layer=1,.mask=1,.velocity={1.2f,0.6f}};
    if (henka_world2d_box((henka_vec2){2,0.25f},&initial->bodies[0].shape)!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_bind_world(play,initial,&world_config)!=HENKA_SUCCESS ||
        henka_play2d_enable_coupled_physics(play,&solo,1)!=HENKA_SUCCESS) goto cleanup;
    const henka_controller2d_input neutral={{0,0},false,false},jump={{0,0},true,false},drop={{0,0},false,true};
    for (size_t i=0;i<20;++i)
    {
        if (henka_play2d_step(play,neutral)!=HENKA_SUCCESS ||
            henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || !status.controller.grounded ||
            status.motion.ground_id!=body || fabsf(status.controller.velocity.x)>0.0001f) goto cleanup;
        const henka_world2d_body* platform=coupled_test_body(play,body);
        if (!platform || fabsf(status.motion.position.x-platform->position.x)>0.002f ||
            fabsf(status.motion.position.y-platform->position.y-0.5f)>0.002f) goto cleanup;
    }
    if (fabsf(status.motion.position.x-0.4f)>0.002f || fabsf(status.motion.position.y-0.7f)>0.002f ||
        henka_play2d_step(play,jump)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.controller.grounded ||
        status.controller.velocity.y<4 || status.motion.position.y<0.77f) goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    /* A static authored one-way face supports the controller until an
     * explicit drop. Neither the proxy postcheck nor CCD blocks passage. */
    initial->bodies[0].kinematic=false;initial->bodies[0].one_way=true;
    initial->bodies[0].velocity=(henka_vec2){0,0};
    if (henka_play2d_create(d,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_bind_world(play,initial,&world_config)!=HENKA_SUCCESS ||
        henka_play2d_enable_coupled_physics(play,&solo,1)!=HENKA_SUCCESS ||
        henka_play2d_step(play,neutral)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || !status.controller.grounded)
        goto cleanup;
    for (size_t i=0;i<30;++i)
        if (henka_play2d_step(play,drop)!=HENKA_SUCCESS) goto cleanup;
    if (henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.controller.grounded ||
        status.motion.position.y>=-0.5f) goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    /* Incompatible prescribed lift/ceiling trajectories refuse a tick
     * without publishing a player or platform pose. */
    initial->bodies[0].one_way=false;initial->bodies[0].kinematic=true;
    initial->bodies[0].velocity=(henka_vec2){0,6};
    initial->body_count=2;
    initial->bodies[1]=(henka_world2d_body){.id=wall,.layer=1,.mask=1};
    if (henka_world2d_box((henka_vec2){2,0.25f},&initial->bodies[1].shape)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,wall,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){0,1,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_play2d_create(d,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_bind_world(play,initial,&world_config)!=HENKA_SUCCESS ||
        henka_play2d_enable_coupled_physics(play,&solo,1)!=HENKA_SUCCESS ||
        henka_play2d_step(play,neutral)==HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=0 ||
        status.motion.position.y!=0.5f || henka_play2d_world(play)->tick!=0 ||
        coupled_test_body(play,body)->position.y!=0) goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    memset(initial,0,sizeof(*initial));
    /* Restore the top-down authored persistence fixture. */
    if (henka_scene_document_get_object(d,player,&o)!=HENKA_SUCCESS) goto cleanup;
    o.player2d.controller=config;o.transform.position=(henka_vec3){-1,0,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS) goto cleanup;
    /* Persist controller settings and a fresh initial world. Deliberately
     * different asset poses prove that the document remains authoritative. */
    if (henka_scene_document_get_object(d,player,&o)!=HENKA_SUCCESS) goto cleanup;
    o.player2d.collision_layer=1;o.player2d.collision_friction=0.5f;
    (void)snprintf(o.player2d.physics_world_path,sizeof(o.player2d.physics_world_path),"%s",world_path);
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,agent,&o)!=HENKA_SUCCESS) goto cleanup;
    o.controller2d=(henka_scene_document_controller2d){true,config,1,0.5f};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS ||
        henka_scene_document_get_object(d,body,&o)!=HENKA_SUCCESS) goto cleanup;
    o.transform.position=(henka_vec3){0,3,0};
    if (henka_scene_document_set_object(d,&o)!=HENKA_SUCCESS) goto cleanup;
    initial->body_count=1;
    initial->bodies[0]=(henka_world2d_body){.id=body,.shape={.kind=HENKA_WORLD2D_CIRCLE,.radius=0.25f},
        .inverse_mass=1,.inverse_inertia=1,.layer=1,.mask=1};
    bytes=malloc(HENKA_WORLD2D_CHECKPOINT_MAX_BYTES);
    if (!bytes || fopen_s(&reserved,world_path,"wbx")!=0 || !reserved) goto cleanup;
    owns_world=true;fclose(reserved);reserved=NULL;
    if (fopen_s(&reserved,scene_path,"wbx")!=0 || !reserved) goto cleanup;
    owns_scene=true;fclose(reserved);reserved=NULL;
    if (henka_world2d_checkpoint_save_file(initial,&world_config,".",world_path,bytes,HENKA_WORLD2D_CHECKPOINT_MAX_BYTES)!=HENKA_SUCCESS ||
        henka_scene_document_create(&loaded)!=HENKA_SUCCESS || henka_scene_document_save_file(d,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",scene_path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_play2d_create(loaded,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_world(play)->body_count!=3U || !coupled_test_body(play,body) ||
        coupled_test_body(play,body)->position.y!=3 ||
        henka_play2d_get_controller(play,agent,&other)!=HENKA_SUCCESS ||
        henka_play2d_step_with_inputs(play,right,&left,1,NULL,0)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=1) goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    if (henka_play2d_create(loaded,assets,".",size,&play)!=HENKA_SUCCESS ||
        henka_play2d_get_status(play,&status)!=HENKA_SUCCESS || status.tick!=0 || status.motion.position.x!=-1) goto cleanup;
    henka_play2d_destroy(play);play=NULL;
    /* An invalid initial snapshot must never publish a Play session. */
    initial->tick=1;
    if (henka_world2d_checkpoint_save_file(initial,&world_config,".",world_path,bytes,HENKA_WORLD2D_CHECKPOINT_MAX_BYTES)!=HENKA_SUCCESS ||
        henka_play2d_create(loaded,assets,".",size,&play)==HENKA_SUCCESS || play) goto cleanup;
    if (remove(world_path)!=0) goto cleanup;
    owns_world=false;
    if (henka_play2d_create(loaded,assets,".",size,&play)==HENKA_SUCCESS || play) goto cleanup;
    ok=true;
cleanup:
    if (reserved) fclose(reserved);
    henka_play2d_destroy(play);henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);free(initial);free(bytes);
    if (owns_world) (void)remove(world_path);
    if (owns_scene) (void)remove(scene_path);
    if (!ok) fputs("Coupled 2D physics Play regression failed\n",stderr);
    return ok;
}

/* Sample real particle geometry and render it on the native sprite path.
 * A known white atlas and red tint permit position/expiry readback rather
 * than just counting emitted draws. */
static bool check_particle_pixels(henka_engine* engine,const henka_camera* camera,henka_viewport viewport,henka_texture* white)
{
    henka_sprite2d_item source={0},item;
    source.world=henka_transform_identity();source.world.position.x=-0.5f;
    source.region=(henka_sprite2d_region){1,1,0,0,1,1,1,{0.5f,0.5f},false,false,false};
    source.entity_id=1;source.texture_key=1;source.tint=(henka_vec4){1,0,0,1};source.visible=true;
    const henka_particle2d_config config={.seed=3,.interval_ticks=1,.burst_count=1,
        .lifetime_ticks=20,.duration_ticks=1,.velocity_min={6,0},.velocity_max={6,0},
        .start_scale=0.3f,.end_scale=0.3f,.end_alpha=1};
    henka_sprite2d_draw draw;
    henka_sprite2d_batch batch;
    const henka_sprite2d_texture_binding binding={1,white};
    size_t count;
    int width,height;
    bool active=false,ok=false;
    if (henka_engine_get_framebuffer_size(engine,&width,&height)!=HENKA_SUCCESS || width<=0 || height<=0) return false;
    const int y=height-viewport.y-viewport.height/2;
    const int x[2]={viewport.x+viewport.width/4,viewport.x+3*viewport.width/4};
    const uint64_t ticks[]={1,11,21};
    for (unsigned pass=0;pass<3U;++pass)
    {
        if (henka_particle2d_sample(&config,&source,ticks[pass],&item,1,&count)!=HENKA_SUCCESS ||
            count!=(pass==2U?0U:1U) ||
            henka_engine_submit_sprite_items2d(engine,camera,&item,count,&draw,&batch,1,&binding,1)!=HENKA_SUCCESS)
            goto cleanup;
        const henka_sprite2d_submission queued=engine->sprite2d_submission;
        if (queued.draw_count!=count || henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS ||
            henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        active=true;henka_renderer_clear_frame(engine->renderer);
        unsigned char before[2][4],after[2][4];
        if (!read_rgb(x[0],y,before[0]) || !read_rgb(x[1],y,before[1]) ||
            henka_opengl_renderer_draw_sprites2d(engine->renderer,&queued)!=HENKA_SUCCESS ||
            !read_rgb(x[0],y,after[0]) || !read_rgb(x[1],y,after[1])) goto cleanup;
        for (unsigned j=0;j<2U;++j)
        {
            if (pass==j)
            {
                if (after[j][0]<245 || after[j][1]>5 || after[j][2]>5) goto cleanup;
            }
            else if (memcmp(before[j],after[j],3)!=0) goto cleanup;
        }
        if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        active=false;
    }
    ok=true;
cleanup:
    (void)henka_engine_submit_sprites2d(engine,NULL);
    if (active) (void)henka_renderer_end_frame(engine->renderer);
    return ok;
}

/* Exercise the actual fragment shader with lighting obtained from a saved
 * canonical scene, not a CPU-only substitute. White runtime texture
 * isolates the illumination and the shadow from atlas artwork. */
static bool check_light2d(henka_engine* engine,const henka_camera* camera,henka_viewport viewport,
    henka_texture* white)
{
    const char* path="light2d-renderer-regression.hscene";
    henka_scene_document *d=NULL,*loaded=NULL;
    henka_scene_document2d* projection=NULL;
    henka_scene_document2d* rejected=NULL;
    henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
    henka_scene_document_object o=henka_scene_document_object_default();
    henka_scene_document_id ambient,point,blocker;
    FILE* f=NULL;
    bool owned=false,active=false,ok=false,equal=false;
    const henka_camera2d_viewport size={viewport.width,viewport.height};
    const int cx=viewport.x+viewport.width/2;
    int framebuffer_width,framebuffer_height;
    if (henka_engine_get_framebuffer_size(engine,&framebuffer_width,&framebuffer_height)!=HENKA_SUCCESS ||
        !assets || !white || viewport.width<32 || viewport.height<32) goto cleanup;
    const int cy=framebuffer_height-viewport.y-viewport.height/2;
    if (henka_scene_document_create(&d)!=HENKA_SUCCESS || henka_scene_document_create(&loaded)!=HENKA_SUCCESS ||
        henka_scene_document_set_camera(d,camera)!=HENKA_SUCCESS) goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_POINT,.color={1,1,1},
        .radius=2,.intensity=2,.minimum_layer=0,.maximum_layer=0,.mask=UINT32_C(0x80000000)};
    o.transform.position.x=-0.5f;
    if (henka_scene_document_add_object(d,&o,&point)!=HENKA_SUCCESS ||
        henka_scene_document2d_create(d,assets,size,&rejected)==HENKA_SUCCESS || rejected) goto cleanup;
    o=henka_scene_document_object_default();
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_AMBIENT,.color={0.04f,0.04f,0.04f},
        .minimum_layer=0,.maximum_layer=0};
    if (henka_scene_document_add_object(d,&o,&ambient)!=HENKA_SUCCESS) goto cleanup;
    o.light2d=(henka_scene_document_light2d){.kind=HENKA_DOCUMENT_LIGHT2D_OCCLUDER,
        .mask=UINT32_C(0x80000000),.half={0.15f,0.25f}};
    if (henka_scene_document_add_object(d,&o,&blocker)!=HENKA_SUCCESS) goto cleanup;
    if (fopen_s(&f,path,"wbx")!=0 || !f) goto cleanup;
    owned=true;
    {const int closed=fclose(f);f=NULL;if (closed!=0) goto cleanup;}
    if (henka_scene_document_save_file(d,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_load_file(loaded,".",path)!=HENKA_SUCCESS ||
        henka_scene_document_content_equal(d,loaded,&equal)!=HENKA_SUCCESS || !equal ||
        henka_scene_document2d_create(loaded,assets,size,&projection)!=HENKA_SUCCESS) goto cleanup;
    const henka_light2d_frame* lighting=henka_scene_document2d_lighting(projection);
    if (!lighting || lighting->point_count!=1U || lighting->occluder_count!=1U ||
        lighting->points[0].shadow_mask!=UINT32_C(0x80000000)) goto cleanup;
    henka_sprite2d_item item={0};
    item.world=henka_transform_identity();
    item.world.scale=(henka_vec3){2,2,1};
    item.region=(henka_sprite2d_region){1,1,0,0,1,1,1,{0.5f,0.5f},false,false,false};
    item.entity_id=1;item.texture_key=1;item.tint=(henka_vec4){1,1,1,1};item.visible=true;
    henka_sprite2d_draw draw;
    henka_sprite2d_batch batch;
    henka_sprite2d_texture_binding binding={1,white};
    unsigned char lit[4],shadow[4],unmasked[4],unlit[4],soft[4];
    henka_light2d_frame altered=*lighting;
    altered.occluders[0].mask=1U;
    henka_light2d_frame softened=*lighting;
    softened.soft_radius[0]=1.0f;
    for (unsigned pass=0;pass<4U;++pass)
    {
        item.layer=pass==2U?1:0;
        const henka_light2d_frame* selected=pass==3U?&softened:pass==1U?&altered:lighting;
        if (henka_engine_submit_sprite_items2d_lit(engine,camera,&item,1,&draw,&batch,1,&binding,1,selected)!=HENKA_SUCCESS)
            goto cleanup;
        const henka_sprite2d_submission queued=engine->sprite2d_submission;
        if (queued.lighting!=selected || queued.draw_count!=1U ||
            henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS ||
            henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        active=true;henka_renderer_clear_frame(engine->renderer);
        if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&queued)!=HENKA_SUCCESS) goto cleanup;
        if (pass==0)
        {
            if (!read_rgb(cx-viewport.width/4,cy,lit) || !read_rgb(cx+viewport.width/4,cy,shadow) ||
                lit[0]<235 || shadow[0]>85 || lit[0]<=shadow[0]+120) goto cleanup;
        }
        else if (pass==1)
        {
            if (!read_rgb(cx+viewport.width/4,cy,unmasked) || unmasked[0]<150 ||
                unmasked[0]<=shadow[0]+70) goto cleanup;
        }
        else if (pass==2U)
        {
            if (!read_rgb(cx+viewport.width/4,cy,unlit) || unlit[0]<245) goto cleanup;
        }
        else if (!read_rgb(cx+viewport.width/4,cy,soft) || soft[0]<=shadow[0]+15 ||
            soft[0]>=unmasked[0]-15) goto cleanup;
        if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        active=false;
    }
    /* No extra texture or lighting queue can be published from a bad frame. */
    altered.points[0].radius=0;
    if (henka_engine_submit_sprite_items2d_lit(engine,camera,&item,1,&draw,&batch,1,&binding,1,&altered)!=HENKA_ERROR_INVALID_ARGUMENT ||
        henka_engine_sprites2d_pending(engine)) goto cleanup;
    if (henka_scene_document_get_object(loaded,ambient,&o)!=HENKA_SUCCESS) goto cleanup;
    o.visible=false;
    if (henka_scene_document_set_object(loaded,&o)!=HENKA_SUCCESS ||
        henka_scene_document2d_create(loaded,assets,size,&rejected)!=HENKA_SUCCESS ||
        henka_scene_document2d_lighting(rejected)!=NULL) goto cleanup;
    ok=true;
cleanup:
    (void)henka_engine_submit_sprites2d(engine,NULL);
    if (active) (void)henka_renderer_end_frame(engine->renderer);
    henka_scene_document2d_destroy(rejected);henka_scene_document2d_destroy(projection);
    henka_scene_document_destroy(loaded);henka_scene_document_destroy(d);
    if (f) (void)fclose(f);
    if (owned && remove(path)!=0) ok=false;
    if (!ok) fputs("Persisted 2D lighting framebuffer fixture failed\n",stderr);
    return ok;
}

int main(void)
{
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_texture* atlas=NULL;
    henka_texture* managed_atlas=NULL;
    henka_texture* white=NULL;
    henka_texture_descriptor td=henka_texture_descriptor_default_data();
    const unsigned char pixels[8]={255,0,0,255,0,255,0,255};
    const unsigned char white_pixel[4]={255,255,255,255};
    henka_sprite2d_item items[3]={0};
    henka_sprite2d_draw draws[3];
    henka_sprite2d_batch batches[3];
    henka_sprite2d_texture_binding binding;
    henka_sprite2d_submission frame={0};
    henka_camera camera=henka_camera_create_orthographic(2.0f,1.0f,0.1f,100.0f);
    henka_viewport viewport;
    int width,height;
    unsigned char red[4],green[4],mixed[4],outside[4],outside_before[4];
    int exit_code=1;
    bool frame_active=false;
    const char* failure="create engine";
    config.application_name="Henka native sprite batch regression";
    config.asset_base_path=".";
    config.window_width=160; config.window_height=160;
    if (henka_engine_create(&config,&engine)!=HENKA_SUCCESS) goto cleanup;
    failure="texture";
    td.min_filter=td.mag_filter=HENKA_TEXTURE_FILTER_NEAREST;
    td.vertical_flip=false;
    if (henka_texture_create_from_rgba8_with_descriptor(engine,2,1,pixels,&td,&atlas)!=HENKA_SUCCESS)
        goto cleanup;
    if (henka_texture_create_from_rgba8_with_descriptor(engine,1,1,white_pixel,&td,&white)!=HENKA_SUCCESS)
        goto cleanup;
    if (henka_engine_get_framebuffer_size(engine,&width,&height)!=HENKA_SUCCESS || width<64 || height<64)
        goto cleanup;
    {
        int side=(width<height ? width : height)-16;
        viewport=(henka_viewport){(width-side)/2,(height-side)/2,side,side};
    }
    failure="configure camera";
    camera.position.z=10.0f;
    if (henka_engine_set_scene_viewport(engine,viewport)!=HENKA_SUCCESS ||
        henka_camera2d_configure(&camera,(henka_camera2d_viewport){viewport.width,viewport.height},(henka_vec2){0,0},2.0f)!=HENKA_SUCCESS)
        goto cleanup;
    for (size_t index=0;index<3;++index)
    {
        henka_scene2d_transform planar={{index==1 ? 0.5f : -0.5f,0},0,{1,1},0};
        items[index].region=(henka_sprite2d_region){2,1,index==0 ? 0U : 1U,0,1,1,1.0f,{0.5f,0.5f},false,false,false};
        items[index].entity_id=(uint64_t)index+1U;
        items[index].texture_key=1U; items[index].visible=true;
        items[index].tint=(henka_vec4){1,1,1,index==2 ? 0.5f : 1.0f};
        if (index==2) { planar.scale=(henka_vec2){0.5f,0.5f}; items[index].order=1; }
        if (henka_scene2d_transform_encode(&planar,&items[index].world)!=HENKA_SUCCESS) goto cleanup;
    }
    frame.camera=camera; frame.draws=draws; frame.batches=batches;
    binding=(henka_sprite2d_texture_binding){1,atlas}; frame.textures=&binding; frame.texture_count=1;
    failure="prepare";
    if (henka_sprite2d_prepare(&camera,(henka_camera2d_viewport){viewport.width,viewport.height},
        items,3,draws,batches,3,&frame.draw_count,&frame.batch_count)!=HENKA_SUCCESS ||
        frame.draw_count!=3 || frame.batch_count!=1) goto cleanup;
    failure="canonical scene submission";
    henka_entity entities[3];
    if (henka_scene_create(&scene)!=HENKA_SUCCESS ||
        henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0U;i<3U;++i)
    {
        henka_entity entity=henka_scene_create_entity(scene);
        entities[i]=entity;
        henka_scene_sprite2d sprite={items[i].region,items[i].tint,items[i].texture_key,
            items[i].material_key,items[i].layer,items[i].order};
        if (entity==HENKA_INVALID_ENTITY ||
            henka_scene_set_entity_transform(scene,entity,items[i].world)!=HENKA_SUCCESS ||
            henka_scene_set_entity_sprite2d(scene,entity,&sprite)!=HENKA_SUCCESS) goto cleanup;
    }
    {
        failure="multi-sprite frame validation before mutation";
        henka_scene_frame2d_sprite_update updates[2];
        henka_scene_sprite2d before,after;
        updates[0].entity=entities[0];updates[1].entity=entities[1];
        if (henka_scene_get_entity_sprite2d(scene,entities[0],&before)!=HENKA_SUCCESS ||
            henka_scene_get_entity_sprite2d(scene,entities[1],&updates[1].sprite)!=HENKA_SUCCESS) goto cleanup;
        updates[0].sprite=before;updates[0].sprite.tint.w=0.25f;
        updates[1].sprite.region.width=0;
        const uint64_t revision=henka_scene_get_render_revision(scene);
        if (henka_scene_apply_2d_frame(scene,HENKA_INVALID_ENTITY,NULL,NULL,NULL,updates,2)!=HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_get_render_revision(scene)!=revision ||
            henka_scene_get_entity_sprite2d(scene,entities[0],&after)!=HENKA_SUCCESS || after.tint.w!=before.tint.w)
            goto cleanup;
        updates[1]=updates[0];
        if (henka_scene_apply_2d_frame(scene,HENKA_INVALID_ENTITY,NULL,NULL,NULL,updates,2)!=HENKA_ERROR_INVALID_ARGUMENT ||
            henka_scene_get_render_revision(scene)!=revision) goto cleanup;
    }
    {
        size_t required=0U;
        henka_sprite2d_texture_binding invalid={99,atlas};
        if (henka_engine_submit_scene_sprites2d(engine,scene,items,draws,batches,2,&binding,1,&required)!=HENKA_ERROR_LIMIT ||
            required!=3U || engine->sprite2d_pending ||
            henka_engine_submit_scene_sprites2d(engine,scene,items,draws,batches,3,&invalid,1,&required)!=HENKA_ERROR_ASSET_SOURCE ||
            engine->sprite2d_pending ||
            henka_engine_submit_scene_sprites2d(engine,scene,items,draws,batches,3,&binding,1,&required)!=HENKA_SUCCESS ||
            required!=3U || !engine->sprite2d_pending) goto cleanup;
        frame=engine->sprite2d_submission;
        if (frame.draw_count!=3U || frame.batch_count!=1U ||
            henka_engine_submit_scene_sprites2d(engine,scene,items,draws,batches,3,&binding,1,&required)!=HENKA_ERROR_INVALID_STATE ||
            henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS) goto cleanup;
    }
    failure="queue ownership";
    if (henka_engine_submit_sprites2d(engine,&frame)!=HENKA_SUCCESS ||
        henka_engine_submit_sprites2d(engine,&frame)!=HENKA_ERROR_INVALID_STATE ||
        henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS) goto cleanup;
    failure="begin frame";
    if (henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
    frame_active=true;
    henka_renderer_clear_frame(engine->renderer);
    if (!read_rgb(1,1,outside_before)) goto cleanup;
    failure="invalid batch must not draw";
    batches[0].texture_key=99;
    if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_ERROR_INVALID_ARGUMENT) goto cleanup;
    batches[0].texture_key=1;
    failure="draw";
    if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS) goto cleanup;
    failure="atlas and blend readback";
    {
        int cx=viewport.x+viewport.width/2,cy=height/2;
        int half_height=viewport.height/2;
        if (!read_rgb(cx-half_height/2,cy+half_height*3/8,red) ||
            !read_rgb(cx+half_height/2,cy,green) ||
            !read_rgb(cx-half_height/2,cy,mixed) ||
            !read_rgb(1,1,outside) ||
            red[0]<245 || red[1]>5 || green[1]<245 || green[0]>5 ||
            mixed[0]<115 || mixed[0]>200 || mixed[1]<115 || mixed[1]>200 ||
            abs((int)mixed[0]-(int)mixed[1])>3 ||
            outside[0]!=outside_before[0] || outside[1]!=outside_before[1] || outside[2]!=outside_before[2])
            goto cleanup;
    }
    failure="additive blend readback and alpha restoration";
    /* The upper green sprite overlaps a fully opaque red sprite. Additive
     * preserves red while contributing green, unlike normal alpha. */
    items[2].material_key=HENKA_SPRITE2D_MATERIAL_ADDITIVE;
    if (henka_sprite2d_prepare(&camera,(henka_camera2d_viewport){viewport.width,viewport.height},
        items,3,draws,batches,3,&frame.draw_count,&frame.batch_count)!=HENKA_SUCCESS ||
        frame.draw_count!=3 || frame.batch_count!=2) goto cleanup;
    henka_renderer_clear_frame(engine->renderer);
    if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS ||
        !read_rgb(viewport.x+viewport.width/4,height/2,mixed) ||
        mixed[0]<245 || mixed[1]<115 || mixed[1]>200) goto cleanup;
    items[2].material_key=HENKA_SPRITE2D_MATERIAL_ALPHA;
    if (henka_sprite2d_prepare(&camera,(henka_camera2d_viewport){viewport.width,viewport.height},
        items,3,draws,batches,3,&frame.draw_count,&frame.batch_count)!=HENKA_SUCCESS ||
        frame.batch_count!=1) goto cleanup;
    henka_renderer_clear_frame(engine->renderer);
    if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS ||
        !read_rgb(viewport.x+viewport.width/4,height/2,mixed) ||
        mixed[0]<115 || mixed[0]>200 || mixed[1]<115 || mixed[1]>200) goto cleanup;
    failure="end frame";
    if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
    frame_active=false;
    failure="manager-owned atlas submission and framebuffer readback";
    {
        henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
        henka_texture_residency_diagnostics residency;
        size_t required=0U;
        const henka_sprite2d_texture_binding* const saved_binding=frame.textures;
        if (!assets || henka_assets_adopt_runtime_texture(assets,"runtime/sprite-regression-atlas",
            atlas,&managed_atlas)!=HENKA_SUCCESS || managed_atlas!=atlas) goto cleanup;
        atlas=NULL; /* Ownership transferred to the existing asset manager. */
        binding.texture=managed_atlas;
        if (saved_binding!=&binding ||
            henka_engine_submit_scene_sprites2d(engine,scene,items,draws,batches,3,&binding,1,&required)!=HENKA_SUCCESS ||
            required!=3U || !engine->sprite2d_pending) goto cleanup;
        frame=engine->sprite2d_submission;
        if (henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS ||
            henka_assets_begin_texture_residency_frame(assets,1U)!=HENKA_SUCCESS ||
            henka_assets_pin_texture_for_residency_frame(assets,managed_atlas)!=HENKA_SUCCESS ||
            henka_assets_get_texture_residency_diagnostics(assets,&residency)!=HENKA_SUCCESS ||
            residency.pinned_texture_count!=1U) goto cleanup;
        if (henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=true; henka_renderer_clear_frame(engine->renderer);
        if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS) goto cleanup;
        {
            const int cx=viewport.x+viewport.width/2,cy=height/2;
            const int half_height=viewport.height/2;
            if (!read_rgb(cx-half_height/2,cy+half_height*3/8,red) ||
                !read_rgb(cx+half_height/2,cy,green) ||
                red[0]<245 || red[1]>5 || green[1]<245 || green[0]>5) goto cleanup;
        }
        if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=false;
        if (henka_assets_end_texture_residency_frame(assets)!=HENKA_SUCCESS ||
            henka_assets_get_texture_residency_diagnostics(assets,&residency)!=HENKA_SUCCESS ||
            residency.pinned_texture_count!=0U) goto cleanup;
    }
    failure="file-backed atlas authoring";
    {
        henka_asset_manager* assets=henka_engine_get_asset_manager(engine);
        const henka_texture_descriptor descriptor=henka_texture_descriptor_default_color();
        henka_texture* file_texture=NULL;
        henka_texture_info info;
        const henka_entity entity=henka_scene_create_entity(scene);
        henka_scene_sprite2d sprite={0}, read;
        henka_sprite2d_texture_binding resolved={77U,NULL};
        uint64_t revision;
        if (!assets || entity==HENKA_INVALID_ENTITY ||
            henka_assets_load_texture_with_descriptor(assets,"assets/textures/cube_albedo.png",&descriptor,&file_texture)!=HENKA_SUCCESS ||
            henka_texture_get_info(file_texture,&info)!=HENKA_SUCCESS || !info.backend_ready ||
            info.fallback_alias || info.width<=0 || info.height<=0) goto cleanup;
        sprite.region=(henka_sprite2d_region){(uint32_t)info.width,(uint32_t)info.height,0,0,
            (uint32_t)info.width,(uint32_t)info.height,16.0f,{0.5f,0.5f},false,false,descriptor.vertical_flip};
        sprite.tint=(henka_vec4){1,1,1,1};
        sprite.texture_key=3U;
        revision=henka_scene_get_render_revision(scene);
        if (henka_assets_resolve_sprite2d_atlas(assets,"assets/textures/cube_albedo.png",
                &descriptor,&sprite.region,8U,&resolved)!=HENKA_SUCCESS ||
            resolved.key!=8U || resolved.texture!=file_texture ||
            henka_scene_get_render_revision(scene)!=revision ||
            henka_assets_resolve_sprite2d_atlas(assets,"assets/textures/__sprite_atlas_missing__.png",
                &descriptor,&sprite.region,9U,&resolved)==HENKA_SUCCESS ||
            resolved.key!=8U || resolved.texture!=file_texture) goto cleanup;
        if (henka_assets_apply_sprite2d_atlas(assets,scene,entity,"assets/textures/cube_albedo.png",
                &descriptor,&sprite,&resolved)!=HENKA_SUCCESS ||
            resolved.key!=3U || resolved.texture!=file_texture ||
            henka_scene_get_render_revision(scene)!=revision+1U ||
            henka_scene_get_entity_sprite2d(scene,entity,&read)!=HENKA_SUCCESS || read.texture_key!=3U)
            goto cleanup;
        revision=henka_scene_get_render_revision(scene);
        sprite.region.texture_width+=1U;
        if (henka_assets_apply_sprite2d_atlas(assets,scene,entity,"assets/textures/cube_albedo.png",
                &descriptor,&sprite,&resolved)!=HENKA_ERROR_ASSET_SOURCE ||
            resolved.key!=3U || resolved.texture!=file_texture || henka_scene_get_render_revision(scene)!=revision)
            goto cleanup;
        sprite.region.texture_width-=1U;
        if (henka_assets_apply_sprite2d_atlas(assets,scene,entity,"../outside.png",&descriptor,&sprite,&resolved)==HENKA_SUCCESS ||
            henka_assets_apply_sprite2d_atlas(assets,scene,entity,"assets/textures/__sprite_atlas_missing__.png",
                &descriptor,&sprite,&resolved)==HENKA_SUCCESS ||
            henka_assets_apply_sprite2d_atlas(assets,scene,entity,"runtime/sprite-regression-atlas",
                &descriptor,&sprite,&resolved)==HENKA_SUCCESS ||
            resolved.key!=3U || resolved.texture!=file_texture ||
            henka_scene_get_render_revision(scene)!=revision ||
            henka_scene_get_entity_sprite2d(scene,entity,&read)!=HENKA_SUCCESS || read.texture_key!=3U ||
            read.region.texture_width!=(uint32_t)info.width)
            goto cleanup;
        henka_scene_destroy_entity(scene,entity);
    }
    failure="document2d projection and submission";
    if (!check_document2d(engine, &camera, viewport)) goto cleanup;
    if (!check_document2d_layers(engine, &camera, viewport)) goto cleanup;
    if (!check_large_document2d_layers(engine, &camera, viewport)) goto cleanup;
    if (!check_play2d(engine,&camera,viewport)) goto cleanup;
    if (!check_parallax2d(engine,&camera,viewport)) goto cleanup;
    failure="persisted 2D per-fragment lighting and shadow readback";
    if (!check_light2d(engine,&camera,viewport,white)) goto cleanup;
    failure="particle movement and expiry framebuffer readback";
    if (!check_particle_pixels(engine,&camera,viewport,white)) goto cleanup;
    failure="independent animation graph resource and atomic Play inputs";
    if (!check_passive_animation(engine,&camera,viewport)) goto cleanup;
    failure="coupled controller and convex rigid-body physics";
    if (!check_coupled_physics(engine,&camera,viewport)) goto cleanup;
    failure="persisted tile grid to sprite batches, collision and framebuffer";
    {
        henka_tilemap2d_chunk source_storage[1], loaded_storage[1];
        henka_tilemap2d source, loaded;
        const henka_tilemap2d_atlas_grid grid={2,1,0,0,1,1,2,1,0,0,1.0f,false};
        henka_tilemap2d_definition defs[2];
        const henka_tilemap2d_layout layout={{-1.0f,-0.5f},{1.0f,1.0f},1U};
        const henka_tilemap2d_rect rect={0,0,2,1};
        const henka_camera2d_viewport v={viewport.width,viewport.height};
        henka_physics2d_box boxes[2];
        uint8_t bytes[44];
        size_t n, count, hit;
        if (henka_tilemap2d_grid_definitions(&grid,1U,defs,2U,&count)!=HENKA_SUCCESS || count!=2U ||
            henka_tilemap2d_init(&source,source_storage,1U)!=HENKA_SUCCESS ||
            henka_tilemap2d_init(&loaded,loaded_storage,1U)!=HENKA_SUCCESS ||
            henka_tilemap2d_set(&source,0,0,1U)!=HENKA_SUCCESS ||
            henka_tilemap2d_set(&source,1,0,2U)!=HENKA_SUCCESS ||
            henka_tilemap2d_encode(&source,bytes,sizeof(bytes),&n)!=HENKA_SUCCESS || n!=sizeof(bytes) ||
            henka_tilemap2d_decode(&loaded,bytes,n)!=HENKA_SUCCESS) goto cleanup;
        defs[0].collision_layer=1U;
        defs[1].collision_layer=2U;
        defs[1].trigger=true;
        if (henka_tilemap2d_build_all_sprites(&loaded,defs,2U,layout,0.0f,0,0,items,3U,&count)!=HENKA_SUCCESS ||
            count!=2U ||
            henka_tilemap2d_build_collision(&loaded,rect,defs,2U,layout,boxes,2U,&n)!=HENKA_SUCCESS ||
            n!=2U || boxes[0].id!=items[0].entity_id || boxes[1].id!=items[1].entity_id || !boxes[1].trigger ||
            henka_sprite2d_prepare(&camera,v,items,count,draws,batches,3U,&frame.draw_count,&frame.batch_count)!=HENKA_SUCCESS ||
            frame.draw_count!=2U || frame.batch_count!=1U ||
            henka_sprite2d_pick(&camera,v,(henka_vec2){(float)v.width*0.25f,(float)v.height*0.5f},draws,frame.draw_count,&hit)!=HENKA_SUCCESS ||
            hit==SIZE_MAX || draws[hit].entity_id!=boxes[0].id ||
            henka_sprite2d_pick(&camera,v,(henka_vec2){(float)v.width*0.75f,(float)v.height*0.5f},draws,frame.draw_count,&hit)!=HENKA_SUCCESS ||
            hit==SIZE_MAX || draws[hit].entity_id!=boxes[1].id) goto cleanup;
        binding=(henka_sprite2d_texture_binding){1U,managed_atlas};
        frame.camera=camera; frame.draws=draws; frame.batches=batches;
        frame.textures=&binding; frame.texture_count=1U;
        if (henka_engine_submit_sprites2d(engine,&frame)!=HENKA_SUCCESS ||
            henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS ||
            henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=true; henka_renderer_clear_frame(engine->renderer);
        if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS ||
            !read_rgb(viewport.x+viewport.width/4,height/2,red) ||
            !read_rgb(viewport.x+3*viewport.width/4,height/2,green) ||
            red[0]<245 || red[1]>5 || green[1]<245 || green[0]>5) goto cleanup;
        if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=false;
        /* A canonical sprite snapshot and projected tiles share one
         * checked submission, including stable picking in painter order. */
        items[2]=items[1];
        items[2].entity_id=9U;items[2].layer=1;
        items[2].world.position.x=-0.5f;
        items[2].world.scale.x=0.5f;items[2].world.scale.y=0.5f;
        items[2].tint.w=0.5f;
        if (henka_engine_submit_sprite_items2d(engine,&camera,items,3,draws,batches,2,&binding,1)!=HENKA_ERROR_LIMIT ||
            henka_engine_submit_sprite_items2d(engine,&camera,items,3,draws,batches,3,&binding,1)!=HENKA_SUCCESS ||
            henka_engine_submit_sprite_items2d(engine,&camera,items,3,draws,batches,3,&binding,1)!=HENKA_ERROR_INVALID_STATE)
            goto cleanup;
        frame=engine->sprite2d_submission;
        if (frame.draw_count!=3U || frame.batch_count!=1U ||
            henka_engine_submit_sprites2d(engine,NULL)!=HENKA_SUCCESS ||
            henka_sprite2d_pick(&camera,v,(henka_vec2){(float)v.width*0.25f,(float)v.height*0.5f},
                draws,frame.draw_count,&hit)!=HENKA_SUCCESS || hit==SIZE_MAX || draws[hit].entity_id!=9U)
            goto cleanup;
        ++items[2].region.texture_width;
        if (henka_engine_submit_sprite_items2d(engine,&camera,items,3,draws,batches,3,&binding,1)!=HENKA_ERROR_ASSET_SOURCE ||
            engine->sprite2d_pending) goto cleanup;
        --items[2].region.texture_width;
        if (henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=true;henka_renderer_clear_frame(engine->renderer);
        if (henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS ||
            !read_rgb(viewport.x+viewport.width/4,height/2+viewport.height*3/16,red) ||
            !read_rgb(viewport.x+viewport.width/4,height/2,mixed) ||
            !read_rgb(viewport.x+3*viewport.width/4,height/2,green) ||
            red[0]<245 || red[1]>5 || green[1]<245 || green[0]>5 ||
            mixed[0]<115 || mixed[0]>200 || mixed[1]<115 || mixed[1]>200 ||
            abs((int)mixed[0]-(int)mixed[1])>3) goto cleanup;
        if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=false;
    }
    failure="physics debug overlay native readback";
    {
        const henka_world2d_debug_line line={{-0.6f,0},{0.6f,0},1,2,HENKA_WORLD2D_DEBUG_CONTACT};
        const henka_world2d_overlay_config overlay={2,100,0.12f,0,100,0,false};
        size_t count;
        unsigned char before[4],after[4],off_before[4],off_after[4];
        int cx=viewport.x+viewport.width/2,cy=height/2,off=cy+viewport.height/4;
        if (henka_world2d_debug_sprites(&line,1,&overlay,items,3,&count)!=HENKA_SUCCESS || count!=1U ||
            henka_sprite2d_prepare(&camera,(henka_camera2d_viewport){viewport.width,viewport.height},
                items,count,draws,batches,3,&frame.draw_count,&frame.batch_count)!=HENKA_SUCCESS ||
            frame.draw_count!=1U || frame.batch_count!=1U) goto cleanup;
        binding=(henka_sprite2d_texture_binding){2,white};
        frame.camera=camera; frame.draws=draws; frame.batches=batches;
        frame.textures=&binding; frame.texture_count=1;
        if (henka_renderer_begin_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=true; henka_renderer_clear_frame(engine->renderer);
        if (!read_rgb(cx,cy,before) || !read_rgb(cx,off,off_before) ||
            henka_opengl_renderer_draw_sprites2d(engine->renderer,&frame)!=HENKA_SUCCESS ||
            !read_rgb(cx,cy,after) || !read_rgb(cx,off,off_after) ||
            after[0]<180 || (int)after[0]-(int)after[1]<40 || (int)after[0]-(int)after[2]<40 ||
            (after[0]==before[0] && after[1]==before[1] && after[2]==before[2]) ||
            off_after[0]!=off_before[0] || off_after[1]!=off_before[1] || off_after[2]!=off_before[2])
            goto cleanup;
        if (henka_renderer_end_frame(engine->renderer)!=HENKA_SUCCESS) goto cleanup;
        frame_active=false;
    }
    exit_code=0;
cleanup:
    if (frame_active) (void)henka_renderer_abort_frame(engine->renderer);
    if (engine && henka_engine_get_asset_manager(engine))
        (void)henka_assets_end_texture_residency_frame(henka_engine_get_asset_manager(engine));
    if (scene) henka_scene_destroy(scene);
    if (white) henka_texture_destroy(white);
    if (atlas) henka_texture_destroy(atlas);
    if (engine) henka_engine_destroy(engine);
    if (exit_code) fprintf(stderr,"native sprite batch failed: %s\n",failure);
    return exit_code;
}
