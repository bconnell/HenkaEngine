#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif
#include <GL/gl.h>

#include <henka/engine.h>
#include <henka/memory.h>
#include <henka/mesh.h>
#include <henka/scene.h>
#include <henka/texture.h>
#include "../engine/src/henka_internal.h"

enum { TEST_SIDE = 16, TEST_BYTES = TEST_SIDE * TEST_SIDE * 4 };

static bool capture(henka_renderer* renderer,const henka_scene* scene,
    unsigned char pixels[TEST_BYTES])
{
    for(unsigned frame=0;frame<3U;++frame)
    {
        if(henka_renderer_begin_frame(renderer)!=HENKA_SUCCESS) return false;
        henka_renderer_clear_frame(renderer);
        if(henka_renderer_draw_scene(renderer,scene)!=HENKA_SUCCESS)
        {
            (void)henka_renderer_abort_frame(renderer);
            return false;
        }
        if(frame==2U)
        {
            GLint prior=GL_BACK;
            glGetIntegerv(GL_READ_BUFFER,&prior);
            glReadBuffer(GL_BACK);
            glReadPixels((renderer->framebuffer_width-TEST_SIDE)/2,
                (renderer->framebuffer_height-TEST_SIDE)/2,
                TEST_SIDE,TEST_SIDE,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
            glReadBuffer((GLenum)prior);
            if(glGetError()!=GL_NO_ERROR)
            {
                (void)henka_renderer_abort_frame(renderer);
                return false;
            }
        }
        if(henka_renderer_end_frame(renderer)!=HENKA_SUCCESS) return false;
    }
    return true;
}

static int max_difference(const unsigned char a[TEST_BYTES],
    const unsigned char b[TEST_BYTES])
{
    int maximum=0;
    for(size_t pixel=0;pixel<TEST_SIDE*TEST_SIDE;++pixel)
        for(size_t channel=0;channel<3U;++channel)
        {
            const int delta=abs((int)a[pixel*4U+channel]-(int)b[pixel*4U+channel]);
            if(delta>maximum) maximum=delta;
        }
    return maximum;
}

#define CHECK(x) do{if(!(x)){fprintf(stderr,"material dielectric partition regression line %d: %s\n",__LINE__,#x);goto cleanup;}}while(0)
int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    henka_scene* scene=NULL;
    henka_mesh* mesh=NULL;
    henka_shader* shader=NULL;
    henka_texture* metal_texture=NULL;
    henka_texture* dielectric_channel_texture=NULL;
    henka_texture* mixed_channel_texture=NULL;
    henka_camera camera=henka_camera_create_orthographic(3.f,1.f,.1f,100.f);
    henka_material material=henka_material_default();
    unsigned char zero[TEST_BYTES],one[TEST_BYTES];
    const unsigned char metal_pixel[]={0,255,255,255};
    const unsigned char dielectric_pixel[]={0,255,0,255};
    const unsigned char mixed_pixel[]={0,255,128,255};
    henka_texture_descriptor texture_desc=henka_texture_descriptor_default_data();
    texture_desc.usage=HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS;
    int result=1;
    config.application_name="Material dielectric partition regression";
    config.window_width=128;config.window_height=128;
    config.window_start_hidden=true;config.asset_base_path=".";
    CHECK(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    CHECK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    CHECK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),
        "assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    CHECK(henka_texture_create_from_rgba8_with_descriptor(engine,1,1,metal_pixel,
        &texture_desc,&metal_texture)==HENKA_SUCCESS);
    CHECK(henka_texture_create_from_rgba8_with_descriptor(engine,1,1,dielectric_pixel,
        &texture_desc,&dielectric_channel_texture)==HENKA_SUCCESS);
    CHECK(henka_texture_create_from_rgba8_with_descriptor(engine,1,1,mixed_pixel,
        &texture_desc,&mixed_channel_texture)==HENKA_SUCCESS);
    camera.position=(henka_vec3){0,0,4};
    CHECK(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    CHECK(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    const henka_entity entity=henka_scene_create_entity_named(scene,"Material specimen");
    CHECK(entity!=HENKA_INVALID_ENTITY);
    CHECK(henka_scene_set_entity_mesh(scene,entity,mesh)==HENKA_SUCCESS);
    material.shader=shader;
    material.base_color=(henka_vec4){.35f,.45f,.55f,1};
    material.roughness=.4f;material.ior=1.5f;material.specular_factor=1.f;
    material.specular_color=(henka_vec3){1,1,1};
    material.attenuation_distance=1.f;material.attenuation_color=(henka_vec3){1,1,1};
    material.cast_shadows=false;material.receive_shadows=false;
    henka_scene_set_ambient_color(scene,(henka_vec3){0,0,0});
    for(unsigned mode=0;mode<3U;++mode)
    {
        henka_scene_environment_desc env=henka_scene_environment_default();
        env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;
        env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.5f,.5f,.5f};
        env.intensity=mode==2U?1.f:0.f;
        CHECK(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
        henka_scene_set_light_direction(scene,(henka_vec3){0,0,1});
        henka_scene_set_light_color(scene,(henka_vec3){1,1,1});
        henka_scene_set_light_intensity(scene,mode==0U?2.f:0.f);
        uint32_t local=0U;
        if(mode==1U)
        {
            henka_scene_light_desc light={0};
            light.type=HENKA_SCENE_LIGHT_POINT;light.position=(henka_vec3){0,0,-2};
            light.direction=(henka_vec3){0,-1,0};light.color=(henka_vec3){1,1,1};
            light.intensity=4.f;light.range=10.f;light.enabled=true;
            CHECK(henka_scene_add_light(scene,light,&local)==HENKA_SUCCESS);
        }
        for(unsigned variant=0;variant<3U;++variant)
        {
            material.metallic=variant==0U?0.f:1.f;
            material.metallic_roughness_texture=variant==2U?metal_texture:NULL;
            material.transmission=0.f;
            CHECK(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
            CHECK(capture(engine->renderer,scene,zero));
            material.transmission=1.f;
            CHECK(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
            CHECK(capture(engine->renderer,scene,one));
            const int delta=max_difference(zero,one);
            printf("transmission lighting=%u material=%u max RGB difference=%d\n",mode,variant,delta);
            CHECK(variant==0U?delta>4:delta<=1);
        }
        if(mode==1U) CHECK(henka_scene_remove_light(scene,local)==HENKA_SUCCESS);
    }
    /* SSS is the bounded redistribution of dielectric diffuse energy.
     * Even back-lit metallic texels must not gain a second diffuse term;
     * the sampled metallic channel must determine the dielectric fraction. */
    material.transmission=0.f;
    material.thickness=.7f;
    material.subsurface_color=(henka_vec3){.8f,.6f,.4f};
    for(unsigned mode=0;mode<4U;++mode)
    {
        henka_scene_environment_desc env=henka_scene_environment_default();
        env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;
        env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.5f,.5f,.5f};
        env.intensity=mode==2U?1.f:0.f;
        if(mode==3U)
        {
            env.moon.enabled=true;env.moon.manual_direction=true;
            env.moon.direction=(henka_vec3){0,-.6f,.8f};
            env.moon.color=(henka_vec3){1,1,1};env.moon.intensity=1.f;
            env.moon_dark_fraction=0.f;
        }
        CHECK(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
        henka_scene_set_light_direction(scene,(henka_vec3){0,0,1});
        henka_scene_set_light_color(scene,(henka_vec3){1,1,1});
        henka_scene_set_light_intensity(scene,mode==0U?1.f:0.f);
        uint32_t local=0U;
        if(mode==1U)
        {
            henka_scene_light_desc light={0};
            light.type=HENKA_SCENE_LIGHT_POINT;light.position=(henka_vec3){0,0,-2};
            light.direction=(henka_vec3){0,-1,0};light.color=(henka_vec3){1,1,1};
            light.intensity=4.f;light.range=10.f;light.enabled=true;
            CHECK(henka_scene_add_light(scene,light,&local)==HENKA_SUCCESS);
        }
        unsigned char dielectric_off[TEST_BYTES],dielectric_on[TEST_BYTES];
        unsigned char mixed_off[TEST_BYTES],mixed_on[TEST_BYTES];
        bool mode_pass=true;
        for(unsigned variant=0;variant<6U;++variant)
        {
            material.metallic=variant==0U?0.f:(variant==4U?.5f:1.f);
            material.metallic_roughness_texture=variant==2U?metal_texture:
                (variant==3U?dielectric_channel_texture:
                    (variant==5U?mixed_channel_texture:NULL));
            material.subsurface=0.f;
            CHECK(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
            CHECK(capture(engine->renderer,scene,zero));
            material.subsurface=1.f;
            CHECK(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
            CHECK(capture(engine->renderer,scene,one));
            const int delta=max_difference(zero,one);
            printf("subsurface lighting=%u material=%u max RGB difference=%d\n",mode,variant,delta);
            if(variant==0U)
            {
                memcpy(dielectric_off,zero,sizeof(zero));memcpy(dielectric_on,one,sizeof(one));
                if(delta<=4) mode_pass=false;
            }
            else if(variant==1U||variant==2U)
            {
                if(delta>1) mode_pass=false;
            }
            else if(variant==3U)
            {
                if(max_difference(dielectric_off,zero)>1 ||
                    max_difference(dielectric_on,one)>1) mode_pass=false;
            }
            else if(variant==4U)
            {
                memcpy(mixed_off,zero,sizeof(zero));memcpy(mixed_on,one,sizeof(one));
                if(delta<=2) mode_pass=false;
            }
            else if(max_difference(mixed_off,zero)>2 ||
                max_difference(mixed_on,one)>2) mode_pass=false;
        }
        if(mode==1U) CHECK(henka_scene_remove_light(scene,local)==HENKA_SUCCESS);
        if(!mode_pass) result=2;
    }
    if(result==2) goto cleanup;
    result=0;
cleanup:
    if(scene)henka_scene_destroy(scene);
    if(mesh)henka_mesh_destroy(mesh);
    if(metal_texture)henka_texture_destroy(metal_texture);
    if(dielectric_channel_texture)henka_texture_destroy(dielectric_channel_texture);
    if(mixed_channel_texture)henka_texture_destroy(mixed_channel_texture);
    if(engine)henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=before) return 1;
    return result;
}
