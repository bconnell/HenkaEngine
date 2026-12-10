#include <henka/engine.h>
#include <henka/input.h>
#include <henka/scene.h>
#include <locale.h>
#include "preview_catalog.h"

typedef struct catalog_preview {
    star_preview_options options;
    henka_scene* scene;
    henka_texture* texture;
    henka_camera camera;
    henka_result failure;
    uint32_t submitted;
} catalog_preview;

static henka_result setup(henka_engine* engine,void* data)
{
    catalog_preview* s=data;
    const size_t capacity=(size_t)STAR_PREVIEW_WIDTH*STAR_PREVIEW_HEIGHT*4U;
    float* pixels=henka_malloc(capacity*sizeof(*pixels));
    if (!pixels) return HENKA_ERROR_OUT_OF_MEMORY;
    size_t visible=0U;
    henka_result r=star_preview_load_pixels(&s->options,STAR_PREVIEW_WIDTH,STAR_PREVIEW_HEIGHT,pixels,capacity,&visible);
    if (r==HENKA_SUCCESS)
    {
        henka_texture_descriptor descriptor=henka_texture_descriptor_default_data();
        descriptor.wrap_u=HENKA_TEXTURE_WRAP_REPEAT;
        r=henka_texture_create_from_rgba32f_with_descriptor(engine,(int)STAR_PREVIEW_WIDTH,
            (int)STAR_PREVIEW_HEIGHT,pixels,&descriptor,&s->texture);
    }
    henka_free(pixels);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_scene_create(&s->scene);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene_environment_desc env=henka_scene_environment_default();
    env.mode=HENKA_SCENE_ENVIRONMENT_HDRI;
    env.hdr_texture=s->texture;env.hdr_rotation=0;env.intensity=1;
    env.sun.enabled=false;env.moon.enabled=false;env.stars.enabled=false;
    env.clouds.enabled=false;env.time_of_day_enabled=false;env.aerial_perspective_density=0;
    r=henka_scene_set_environment(s->scene,env);
    s->camera=henka_camera_create_perspective(60.0f*HENKA_DEG_TO_RAD,1.0f,0.1f,100.0f);
    s->camera.pitch_radians=0.5f;
    if (r==HENKA_SUCCESS) r=henka_scene_set_camera(s->scene,&s->camera);
    if (r==HENKA_SUCCESS) r=henka_engine_set_scene(engine,s->scene);
    if (r==HENKA_SUCCESS) r=henka_engine_set_viewport_shading_mode(engine,HENKA_VIEWPORT_SHADING_RENDERED);
    if (r==HENKA_SUCCESS) r=henka_engine_set_mouse_capture(engine,false);
    if (r==HENKA_SUCCESS) {printf("Projected %zu above-horizon catalog entries (magnitude <= 8).\n",visible);fflush(stdout);}
    return r;
}

static void update(henka_engine* engine,double elapsed,void* data)
{
    catalog_preview* s=data;
    (void)elapsed;
    if (s->options.frames && s->submitted==s->options.frames)
    {
        henka_engine_request_exit(engine);return;
    }
    int w,h;
    henka_result r=henka_engine_get_framebuffer_size(engine,&w,&h);
    if (r==HENKA_SUCCESS && (w<=0 || h<=0))
    {
        if (!s->options.frames) return;
        r=HENKA_ERROR_INVALID_STATE;
    }
    if (r==HENKA_SUCCESS)
    {
        henka_camera next=s->camera;
        if (!s->options.frames)
        {
            const float step=5.0f*HENKA_DEG_TO_RAD;
            if (henka_input_was_key_pressed(engine,HENKA_KEY_LEFT)) next.yaw_radians-=step;
            if (henka_input_was_key_pressed(engine,HENKA_KEY_RIGHT)) next.yaw_radians+=step;
            if (henka_input_was_key_pressed(engine,HENKA_KEY_UP)) next.pitch_radians+=step;
            if (henka_input_was_key_pressed(engine,HENKA_KEY_DOWN)) next.pitch_radians-=step;
            next.yaw_radians=remainderf(next.yaw_radians,360.0f*HENKA_DEG_TO_RAD);
            next.pitch_radians=henka_camera_clamp_pitch(next.pitch_radians);
        }
        const float aspect=(float)w/(float)h;
        if (aspect!=s->camera.aspect_ratio)
        {
            henka_camera_set_aspect_ratio(&next,aspect);
            r=henka_engine_set_scene_viewport(engine,(henka_viewport){0,0,w,h});
        }
        if (r==HENKA_SUCCESS && (next.yaw_radians!=s->camera.yaw_radians ||
            next.pitch_radians!=s->camera.pitch_radians || next.aspect_ratio!=s->camera.aspect_ratio))
        {
            r=henka_scene_set_camera(s->scene,&next);
            if (r==HENKA_SUCCESS) s->camera=next;
        }
    }
    if (r!=HENKA_SUCCESS) {s->failure=r;henka_engine_request_exit(engine);return;}
    if (s->options.frames) ++s->submitted;
}

int main(int argc,char** argv)
{
    catalog_preview s={0};
    if (!setlocale(LC_NUMERIC,"C") || !star_preview_parse(argc,argv,&s.options))
    {
        fputs("Usage: henka_star_catalog_preview <root> <catalog.hstr> <TT-JD> <UT1-JD> <latitude> <east-longitude> [--frames N]\n",stderr);
        return 2;
    }
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    config.application_name="Henka Astronomical Catalog Preview";
    config.window_width=1024;config.window_height=640;config.enable_vsync=true;
    config.asset_base_path=s.options.root;
    config.on_initialize=setup;config.on_update=update;config.user_data=&s;
    puts("Fixed astronomical epoch HDR preview. Arrow keys look around; Escape closes.");
    henka_result r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (r==HENKA_SUCCESS && s.failure!=HENKA_SUCCESS) r=s.failure;
    if (r==HENKA_SUCCESS && s.options.frames && s.submitted!=s.options.frames) r=HENKA_ERROR_INVALID_STATE;
    if (engine) (void)henka_engine_set_scene(engine,NULL);
    henka_scene_destroy(s.scene);
    henka_texture_destroy(s.texture);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Catalog preview: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
