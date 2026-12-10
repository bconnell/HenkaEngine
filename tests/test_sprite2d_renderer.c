#include <stdio.h>
#include <stdlib.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>
#include <henka/engine.h>
#include <henka/sprite2d_renderer.h>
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
    if (henka_scene_create(&scene)!=HENKA_SUCCESS ||
        henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS) goto cleanup;
    for (size_t i=0U;i<3U;++i)
    {
        henka_entity entity=henka_scene_create_entity(scene);
        henka_scene_sprite2d sprite={items[i].region,items[i].tint,items[i].texture_key,
            items[i].material_key,items[i].layer,items[i].order};
        if (entity==HENKA_INVALID_ENTITY ||
            henka_scene_set_entity_transform(scene,entity,items[i].world)!=HENKA_SUCCESS ||
            henka_scene_set_entity_sprite2d(scene,entity,&sprite)!=HENKA_SUCCESS) goto cleanup;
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
