#include <henka/engine.h>
#include <henka/input.h>
#include <henka/scene.h>
#include <locale.h>
#include "preview_catalog.h"

typedef struct catalog_preview {
    star_preview_options options,initial_options;
    star_preview_catalog catalog;
    henka_scene* scene;
    henka_texture* texture;
    henka_camera camera;
    henka_result failure;
    uint32_t submitted;
    bool capture_requested;
} catalog_preview;

static void observation_status(const star_preview_options* o,size_t projected)
{
    printf("TT %.8f | UT1 %.8f | %zu projected entries | magnitude <= %.1f | flux %.1f | twilight %s\n",
        o->tt,o->ut1,projected,(double)o->magnitude,(double)o->flux_scale,o->twilight?"on":"off");
    fflush(stdout);
}

static henka_result make_texture(henka_engine* engine,const star_preview_options* o,
    const star_preview_catalog* catalog,henka_texture** out,size_t* projected)
{
    const size_t capacity=(size_t)STAR_PREVIEW_WIDTH*STAR_PREVIEW_HEIGHT*4U;
    float* pixels=henka_malloc(capacity*sizeof(*pixels));
    if (!pixels) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=star_preview_render_pixels(o,catalog,STAR_PREVIEW_WIDTH,STAR_PREVIEW_HEIGHT,pixels,capacity,projected);
    if (r==HENKA_SUCCESS)
    {
        henka_texture_descriptor descriptor=henka_texture_descriptor_default_data();
        descriptor.wrap_u=HENKA_TEXTURE_WRAP_REPEAT;
        r=henka_texture_create_from_rgba32f_with_descriptor(engine,(int)STAR_PREVIEW_WIDTH,
            (int)STAR_PREVIEW_HEIGHT,pixels,&descriptor,out);
    }
    henka_free(pixels);
    return r;
}

/* Publish the new texture through the existing scene environment first.
 * Retain the current observation and texture if any candidate step fails. */
static henka_result apply_observation(henka_engine* engine,catalog_preview* s,
    const star_preview_options* o,const star_preview_catalog* catalog)
{
    henka_scene_environment_desc env;
    henka_result r=henka_scene_get_environment(s->scene,&env);
    henka_texture* candidate=NULL;
    size_t projected=0U;
    if (r==HENKA_SUCCESS) r=make_texture(engine,o,catalog,&candidate,&projected);
    if (r==HENKA_SUCCESS)
    {
        env.hdr_texture=candidate;
        r=henka_scene_set_environment(s->scene,env);
    }
    if (r==HENKA_SUCCESS)
    {
        henka_texture* old=s->texture;
        s->texture=candidate;s->options=*o;
        henka_texture_destroy(old);
        observation_status(&s->options,projected);
    }
    else henka_texture_destroy(candidate);
    return r;
}

static henka_result reload_catalog(henka_engine* engine,catalog_preview* s)
{
    star_preview_catalog next={0};
    henka_result r=star_preview_catalog_load(&s->options,&next);
    if (r==HENKA_SUCCESS) r=apply_observation(engine,s,&s->options,&next);
    if (r==HENKA_SUCCESS)
    {
        star_preview_catalog_destroy(&s->catalog);
        s->catalog=next;
    }
    else star_preview_catalog_destroy(&next);
    return r;
}

static void observation_controls(henka_engine* engine,catalog_preview* s)
{
    henka_result r=HENKA_SUCCESS;
    if (henka_input_was_key_pressed(engine,HENKA_KEY_F5)) r=reload_catalog(engine,s);
    else if (henka_input_was_key_pressed(engine,HENKA_KEY_HOME))
        r=apply_observation(engine,s,&s->initial_options,&s->catalog);
    else
    {
        star_preview_options next=s->options;
        const bool shift=henka_input_is_key_down(engine,HENKA_KEY_LEFT_SHIFT);
        const int hours=(shift?24:1)*((henka_input_was_key_pressed(engine,HENKA_KEY_E)?1:0)-
            (henka_input_was_key_pressed(engine,HENKA_KEY_Q)?1:0));
        if (hours && !star_preview_shift(&next,hours,&next)) r=HENKA_ERROR_NUMERIC_RANGE;
        const int magnitude=(henka_input_was_key_pressed(engine,HENKA_KEY_Y)?1:0)-
            (henka_input_was_key_pressed(engine,HENKA_KEY_X)?1:0);
        const int flux=(henka_input_was_key_pressed(engine,HENKA_KEY_M)?1:0)-
            (henka_input_was_key_pressed(engine,HENKA_KEY_G)?1:0);
        next.magnitude=fmaxf(-30.0f,fminf(30.0f,next.magnitude+(float)magnitude));
        next.flux_scale=fmaxf(0.0f,fminf(65504.0f,next.flux_scale+(float)flux*(shift?10.0f:1.0f)));
        if (henka_input_was_key_pressed(engine,HENKA_KEY_R)) next.twilight=!next.twilight;
        if (r==HENKA_SUCCESS && (hours || next.magnitude!=s->options.magnitude ||
            next.flux_scale!=s->options.flux_scale || next.twilight!=s->options.twilight))
            r=apply_observation(engine,s,&next,&s->catalog);
    }
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Observation rejected; retaining current sky: %s\n",henka_result_to_string(r));
}

static henka_result setup(henka_engine* engine,void* data)
{
    catalog_preview* s=data;
    size_t projected=0U;
    henka_result r=star_preview_catalog_load(&s->options,&s->catalog);
    if (r==HENKA_SUCCESS) r=make_texture(engine,&s->options,&s->catalog,&s->texture,&projected);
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
    if (r==HENKA_SUCCESS) observation_status(&s->options,projected);
    return r;
}

static void update(henka_engine* engine,double elapsed,void* data)
{
    catalog_preview* s=data;
    (void)elapsed;
    if (s->options.frames && s->submitted==s->options.frames)
    {
        if (s->options.capture_path && !s->capture_requested)
        {
            const henka_result capture_result=henka_engine_request_frame_capture(engine,s->options.capture_path);
            if (capture_result!=HENKA_SUCCESS)
            {
                s->failure=capture_result;
                henka_engine_request_exit(engine);
                return;
            }
            s->capture_requested=true;
            return;
        }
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
            observation_controls(engine,s);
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
        fputs("Usage: henka_star_catalog_preview <root> <catalog.hstr> <TT-JD> <UT1-JD> <latitude> <east-longitude> [--frames N] [--capture BMP_PATH] [--magnitude N] [--flux N] [--atmosphere depth fade visibility] [--twilight]\n",stderr);
        return 2;
    }
    s.initial_options=s.options;
    henka_engine* engine=NULL;
    henka_engine_config config={0};
    config.application_name="Henka Astronomical Catalog Preview";
    config.window_width=1024;config.window_height=640;config.enable_vsync=true;
    config.asset_base_path=s.options.root;
    config.on_initialize=setup;config.on_update=update;config.user_data=&s;
    puts("Astronomical HDR preview. Arrows look around; Q/E step one hour (Shift: one day); X/Y magnitude; G/M flux (Shift: ten); R twilight; Home reset; F5 reload; Escape closes.");
    henka_result r=henka_engine_create(&config,&engine);
    if (r==HENKA_SUCCESS) r=henka_engine_run(engine);
    if (r==HENKA_SUCCESS && s.failure!=HENKA_SUCCESS) r=s.failure;
    if (r==HENKA_SUCCESS && s.options.frames && s.submitted!=s.options.frames) r=HENKA_ERROR_INVALID_STATE;
    if (engine) (void)henka_engine_set_scene(engine,NULL);
    henka_scene_destroy(s.scene);
    henka_texture_destroy(s.texture);
    star_preview_catalog_destroy(&s.catalog);
    if (engine) henka_engine_destroy(engine);
    if (r!=HENKA_SUCCESS) fprintf(stderr,"Catalog preview: %s\n",henka_result_to_string(r));
    return r==HENKA_SUCCESS?0:1;
}
