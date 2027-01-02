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

#define CHECK(x) do{if(!(x)){fprintf(stderr,"optical texture binding regression line %d: %s\n",__LINE__,#x);goto cleanup;}}while(0)
int main(void)
{
    const size_t before=henka_memory_get_allocation_count();
    henka_engine_config config={0};henka_engine* engine=NULL;henka_scene* scene=NULL;
    henka_mesh* mesh=NULL;henka_shader* shader=NULL;henka_texture* textures[3]={NULL,NULL,NULL};
    henka_material material=henka_material_default();
    henka_camera camera=henka_camera_create_orthographic(3.f,1.f,.1f,100.f);
    henka_texture_descriptor desc=henka_texture_descriptor_default_data();
    const unsigned char levels[]={0U,128U,255U};
    const char* names[]={"transmission","thickness"};
    unsigned char scalar[3][TEST_BYTES],mapped[3][TEST_BYTES];
    bool accepted=true;int result=1;
    config.application_name="Native optical texture binding regression";
    config.window_width=128;config.window_height=128;config.window_start_hidden=true;config.asset_base_path=".";
    CHECK(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    CHECK(henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED)==HENKA_SUCCESS);
    CHECK(henka_scene_create(&scene)==HENKA_SUCCESS);
    CHECK(henka_mesh_create_cube(engine,&mesh)==HENKA_SUCCESS);
    CHECK(henka_assets_load_shader(henka_engine_get_asset_manager(engine),"assets/shaders/basic_lit.vert","assets/shaders/basic_lit.frag",&shader)==HENKA_SUCCESS);
    for(size_t i=0;i<3U;++i)
    {
        const unsigned char rgba[]={levels[i],levels[i],levels[i],255U};
        CHECK(henka_texture_create_from_rgba8_with_descriptor(engine,1,1,rgba,&desc,&textures[i])==HENKA_SUCCESS);
    }
    camera.position=(henka_vec3){0,0,4};CHECK(henka_camera_look_at(&camera,(henka_vec3){0,0,0}));
    CHECK(henka_scene_set_camera(scene,&camera)==HENKA_SUCCESS);
    henka_entity entity=henka_scene_create_entity_named(scene,"Optical texture sample");CHECK(entity!=HENKA_INVALID_ENTITY);
    CHECK(henka_scene_set_entity_mesh(scene,entity,mesh)==HENKA_SUCCESS);
    material.shader=shader;material.base_color=(henka_vec4){.35f,.45f,.55f,1.f};material.metallic=0.f;
    material.roughness=.4f;material.ior=1.5f;material.specular_factor=1.f;
    material.specular_color=(henka_vec3){1,1,1};material.cast_shadows=false;material.receive_shadows=false;
    material.attenuation_distance=1.f;material.attenuation_color=(henka_vec3){.1f,.4f,.8f};
    henka_scene_set_ambient_color(scene,(henka_vec3){0,0,0});
    henka_scene_environment_desc env=henka_scene_environment_default();
    env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;
    env.ground_color=env.horizon_color=env.zenith_color=(henka_vec3){.5f,.5f,.5f};env.intensity=1.f;
    CHECK(henka_scene_set_environment(scene,env)==HENKA_SUCCESS);
    for(unsigned field=0U;field<2U;++field)
    {
        for(unsigned value=0U;value<3U;++value)
        {
            material.transmission_texture=NULL;material.thickness_texture=NULL;
            material.transmission=field==0U?(float)levels[value]/255.f:1.f;
            material.thickness=field==0U?0.f:(float)levels[value]/255.f;
            CHECK(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
            CHECK(capture(engine->renderer,scene,scalar[value]));
            material.transmission=1.f;material.thickness=field==0U?0.f:1.f;
            if(field==0U)material.transmission_texture=textures[value];
            else material.thickness_texture=textures[value];
            CHECK(henka_scene_set_entity_material(scene,entity,material)==HENKA_SUCCESS);
            CHECK(capture(engine->renderer,scene,mapped[value]));
            int error=max_difference(mapped[value],scalar[value]);
            printf("%s map %u vs scalar: max RGB error=%d %s\n",names[field],(unsigned)levels[value],error,error<=2?"PASS":"FAIL");
            if(error>2)accepted=false;
        }
        const int range=max_difference(scalar[0],scalar[2]);
        printf("%s scalar endpoint max RGB delta=%d\n",names[field],range);
        CHECK(range>4);
    }
    result=accepted?0:1;
cleanup:
    if(scene)henka_scene_destroy(scene);
    if(mesh)henka_mesh_destroy(mesh);
    for(size_t i=0;i<3U;++i)if(textures[i])henka_texture_destroy(textures[i]);
    if(engine)henka_engine_destroy(engine);
    if(henka_memory_get_allocation_count()!=before)return 1;
    return result;
}
