#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <GL/gl.h>

#include <henka/engine.h>
#include <henka/scene.h>
#include <henka/weather_track.h>
#include <henka/star_catalog_raster.h>

#include "../engine/src/henka_internal.h"

typedef struct sky_test_context
{
    int passed;
} sky_test_context;

static bool render_sky_sample(
    henka_renderer* renderer,
    const henka_scene* scene,
    unsigned char rgba[4],
    bool* ibl_ready)
{
    GLint previous_read_buffer = GL_BACK;
    henka_result result = henka_renderer_begin_frame(renderer);
    if (result != HENKA_SUCCESS)
    {
        return false;
    }
    henka_renderer_clear_frame(renderer);
    result = henka_renderer_draw_scene(renderer, scene);
    if (result != HENKA_SUCCESS ||
        renderer->framebuffer_width <= 0 || renderer->framebuffer_height <= 0)
    {
        (void)henka_renderer_abort_frame(renderer);
        return false;
    }
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    glReadBuffer(GL_BACK);
    glReadPixels(
        renderer->framebuffer_width / 2,
        renderer->framebuffer_height / 2,
        1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glReadBuffer((GLenum)previous_read_buffer);
    if (glGetError() != GL_NO_ERROR)
    {
        (void)henka_renderer_abort_frame(renderer);
        return false;
    }
    henka_opengl_renderer_get_ibl_diagnostics(renderer, ibl_ready, NULL, 0U);
    return henka_renderer_end_frame(renderer) == HENKA_SUCCESS;
}

/* Poison only the inherited pack state during the draw, not the test's
 * own framebuffer read. The production BRDF readback must preserve it. */
static bool render_sky_bake_with_pack_state(henka_renderer* renderer,
    const henka_scene* scene,bool* ibl_ready)
{
    static const GLenum fields[] = {GL_PACK_ALIGNMENT,GL_PACK_ROW_LENGTH,
        GL_PACK_SKIP_ROWS,GL_PACK_SKIP_PIXELS,GL_PACK_SWAP_BYTES};
    static const GLint poisoned[] = {8,32,2,3,GL_TRUE};
    GLint original[sizeof(fields)/sizeof(fields[0])];
    bool valid = true;
    if (henka_renderer_begin_frame(renderer) != HENKA_SUCCESS) return false;
    henka_renderer_clear_frame(renderer);
    for (size_t i=0U;i<sizeof(fields)/sizeof(fields[0]);++i)
    {
        glGetIntegerv(fields[i], &original[i]);
        glPixelStorei(fields[i], poisoned[i]);
    }
    const henka_result result = henka_renderer_draw_scene(renderer, scene);
    for (size_t i=0U;i<sizeof(fields)/sizeof(fields[0]);++i)
    {
        GLint actual=0;
        glGetIntegerv(fields[i], &actual);
        if (actual != poisoned[i]) valid=false;
        glPixelStorei(fields[i], original[i]);
    }
    if (!valid || result!=HENKA_SUCCESS || glGetError()!=GL_NO_ERROR)
    {
        (void)henka_renderer_abort_frame(renderer);
        return false;
    }
    henka_opengl_renderer_get_ibl_diagnostics(renderer, ibl_ready, NULL, 0U);
    return henka_renderer_end_frame(renderer)==HENKA_SUCCESS;
}

#define HENKA_WEATHER_TEST_SIDE 64
#define HENKA_WEATHER_TEST_BYTES (HENKA_WEATHER_TEST_SIDE * HENKA_WEATHER_TEST_SIDE * 4)

static bool render_weather_patch(
    henka_renderer* renderer, const henka_scene* scene,
    unsigned char rgba[HENKA_WEATHER_TEST_BYTES])
{
    GLint previous_read_buffer = GL_BACK;
    if (henka_renderer_begin_frame(renderer) != HENKA_SUCCESS)
        return false;
    henka_renderer_clear_frame(renderer);
    if (henka_renderer_draw_scene(renderer, scene) != HENKA_SUCCESS ||
        renderer->framebuffer_width < HENKA_WEATHER_TEST_SIDE ||
        renderer->framebuffer_height < HENKA_WEATHER_TEST_SIDE)
    {
        (void)henka_renderer_abort_frame(renderer);
        return false;
    }
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    glReadBuffer(GL_BACK);
    glReadPixels((renderer->framebuffer_width - HENKA_WEATHER_TEST_SIDE) / 2,
        (renderer->framebuffer_height - HENKA_WEATHER_TEST_SIDE) / 2,
        HENKA_WEATHER_TEST_SIDE, HENKA_WEATHER_TEST_SIDE,
        GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    glReadBuffer((GLenum)previous_read_buffer);
    if (glGetError() != GL_NO_ERROR)
    {
        (void)henka_renderer_abort_frame(renderer);
        return false;
    }
    return henka_renderer_end_frame(renderer) == HENKA_SUCCESS;
}

static size_t changed_weather_pixels(
    const unsigned char left[HENKA_WEATHER_TEST_BYTES],
    const unsigned char right[HENKA_WEATHER_TEST_BYTES])
{
    size_t changed = 0U;
    for (size_t index = 0U; index < HENKA_WEATHER_TEST_BYTES; index += 4U)
    {
        if (abs((int)left[index] - (int)right[index]) > 4 ||
            abs((int)left[index + 1U] - (int)right[index + 1U]) > 4 ||
            abs((int)left[index + 2U] - (int)right[index + 2U]) > 4)
            ++changed;
    }
    return changed;
}

static henka_result sky_test_initialize(henka_engine* engine, void* user_data)
{
    sky_test_context* context = user_data;
    henka_scene* scene = NULL;
    henka_texture* catalog_texture=NULL;
    henka_scene_environment_desc environment = henka_scene_environment_default();
    henka_camera camera = henka_camera_create_perspective(
        60.0f * HENKA_DEG_TO_RAD, 1.0f, 0.1f, 100.0f);
    unsigned char sky_up[4] = {0};
    unsigned char sky_down[4] = {0};
    unsigned char translated[4] = {0};
    unsigned char sample[4] = {0};
    bool ibl_ready = false;
    const char* failure = "engine/scene creation";
    float previous_anisotropy;
    size_t channel;

    if (engine == NULL || context == NULL ||
        henka_scene_create(&scene) != HENKA_SUCCESS)
    {
        goto cleanup;
    }
    environment.mode = HENKA_SCENE_ENVIRONMENT_GRADIENT;
    environment.ground_color = (henka_vec3){1.0f, 0.0f, 0.0f};
    environment.horizon_color = (henka_vec3){0.0f, 1.0f, 0.0f};
    environment.zenith_color = (henka_vec3){0.0f, 0.0f, 1.0f};
    environment.intensity = 1.0f;
    environment.sun.enabled = false;
    environment.moon.enabled = false;
    environment.stars.enabled = false;
    failure = "upward sky camera";
    camera.pitch_radians = 1.2f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        henka_renderer_set_viewport_shading_mode(
            engine->renderer, HENKA_VIEWPORT_SHADING_RENDERED) != HENKA_SUCCESS ||
        henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sky_up, &ibl_ready) ||
        ibl_ready || sky_up[2] <= sky_up[0] + 40U)
    {
        goto cleanup;
    }
    failure = "translation invariance";
    camera.position = (henka_vec3){15.0f, 4.0f, -7.0f};
    if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, translated, &ibl_ready))
    {
        goto cleanup;
    }
    for (channel = 0U; channel < 3U; ++channel)
    {
        if (abs((int)sky_up[channel] - (int)translated[channel]) > 2)
        {
            goto cleanup;
        }
    }
    failure = "downward sky camera";
    camera.pitch_radians = -1.2f;
    if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sky_down, &ibl_ready) ||
        sky_down[0] <= sky_down[2] + 40U)
    {
        goto cleanup;
    }

    /* Orthographic projection keeps temporal jitter disabled so this checks
     * the lighting publication itself, not a coincident camera reset. */
    henka_engine_diagnostics before_ibl_promotion = {0}, after_ibl_promotion = {0};
    const henka_camera ibl_camera = henka_camera_create_orthographic(8.0f,1.0f,0.1f,100.0f);
    if (henka_scene_set_camera(scene, &ibl_camera) != HENKA_SUCCESS)
        goto cleanup;
    failure = "paused procedural IBL immediately publishes live lighting with inherited pack state";
    {
        bool live_ready = false;
        uint64_t updates = 0U, after = 0U;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &updates);
        environment.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
        if (live_ready || henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_bake_with_pack_state(engine->renderer, scene, &ibl_ready) || ibl_ready)
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates + 1U ||
            henka_engine_get_diagnostics(engine,&before_ibl_promotion) != HENKA_SUCCESS ||
            !before_ibl_promotion.rendered_temporal_history_valid ||
            before_ibl_promotion.rendered_temporal_jitter_enabled) goto cleanup;
    }
    /* The production debounce is 250 ms; no polling loop or retry storm. */
    Sleep(300U);
    failure = "paused procedural IBL bake with inherited pixel-pack state";
    if (!render_sky_bake_with_pack_state(engine->renderer, scene, &ibl_ready) ||
        !ibl_ready)
    {
        goto cleanup;
    }
    {
        bool live_ready = true;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, NULL);
        if (live_ready) goto cleanup;
    }
    failure = "paused static IBL publication invalidates presentation history once";
    if (henka_engine_get_diagnostics(engine,&after_ibl_promotion) != HENKA_SUCCESS ||
        !after_ibl_promotion.rendered_temporal_history_valid ||
        after_ibl_promotion.rendered_temporal_invalidation_count !=
            before_ibl_promotion.rendered_temporal_invalidation_count + 1U ||
        !render_sky_sample(engine->renderer,scene,sample,&ibl_ready) || !ibl_ready ||
        henka_engine_get_diagnostics(engine,&before_ibl_promotion) != HENKA_SUCCESS ||
        before_ibl_promotion.rendered_temporal_invalidation_count !=
            after_ibl_promotion.rendered_temporal_invalidation_count ||
        henka_scene_set_camera(scene,&camera) != HENKA_SUCCESS)
        goto cleanup;
    failure = "intensity-only cache reuse";
    environment.intensity = 0.5f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        !ibl_ready)
    {
        goto cleanup;
    }
    failure = "paused IBL ignores dormant cloud authoring";
    environment.clouds = henka_scene_cloud_default();
    environment.clouds.offset = (henka_vec2){17.0f, 31.0f};
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        !ibl_ready)
        goto cleanup;
    environment.clouds.enabled = true;
    environment.clouds.coverage = 0.0f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        !ibl_ready)
        goto cleanup;
    failure = "changed optics must not use stale IBL";
    previous_anisotropy = environment.atmosphere.mie_anisotropy;
    environment.atmosphere.mie_anisotropy = -0.4f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        ibl_ready)
    {
        goto cleanup;
    }
    failure = "restore matching prior IBL";
    environment.atmosphere.mie_anisotropy = previous_anisotropy;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        !ibl_ready)
    {
        goto cleanup;
    }
    failure = "vacuum procedural sky preserves upward gradient";
    {
        const float density = environment.atmosphere.density;
        const float intensity = environment.intensity;
        environment.atmosphere.density = 0.0f;
        environment.intensity = 1.0f;
        camera.pitch_radians = 1.2f;
        if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
            henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) || ibl_ready)
            goto cleanup;
        for (channel = 0U; channel < 3U; ++channel)
            if (abs((int)sky_up[channel] - (int)sample[channel]) > 2)
                goto cleanup;
        failure = "restoring optical depth restores exact paused IBL";
        environment.atmosphere.density = density;
        environment.intensity = intensity;
        camera.pitch_radians = -1.2f;
        if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
            henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) || !ibl_ready)
            goto cleanup;
    }
    failure = "weather animation with paused solar time selects live IBL";
    {
        henka_scene_weather_state original, weather;
        bool live_ready = false;
        uint64_t updates = 0U, after = 0U;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &updates);
        if (live_ready || henka_scene_get_weather(scene, &original) != HENKA_SUCCESS)
            goto cleanup;
        weather = original;
        weather.clouds = henka_scene_cloud_default();
        weather.clouds.enabled = true;
        weather.clouds.coverage = 0.35f;
        if (henka_scene_apply_weather(scene, &weather) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) || ibl_ready)
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates + 1U)
            goto cleanup;
        /* Allow the existing bounded live refresh interval before changing the key. */
        Sleep(300U);
        weather.clouds.coverage = 0.65f;
        if (henka_scene_apply_weather(scene, &weather) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) || ibl_ready)
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates + 2U)
            goto cleanup;
        failure = "weather restore releases live resources and reuses exact static IBL";
        if (henka_scene_apply_weather(scene, &original) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) || !ibl_ready)
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (live_ready || after != updates + 2U)
            goto cleanup;
    }
    failure = "advancing sky releases paused IBL";
    environment.sun.manual_direction = false;
    environment.time_of_day_enabled = true;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        ibl_ready)
    {
        goto cleanup;
    }
    {
        bool live_ready = false;
        uint64_t updates = 0U;
        uint64_t after = 0U;
        ULONGLONG refresh_window_start_ms;
        failure = "live IBL initial publication";
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &updates);
        if (!live_ready || updates == 0U ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        failure = "live IBL exact-key reuse";
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates)
            goto cleanup;
        failure = "live IBL intensity-only reuse";
        environment.intensity = 0.75f;
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates)
            goto cleanup;
        failure = "live IBL publishes a changed time-of-day";
        environment.time_of_day_hours = 7.0f;
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS)
            goto cleanup;
        Sleep(300U);
        if (!render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates + 1U || ibl_ready)
            goto cleanup;
        updates = after;
        refresh_window_start_ms = GetTickCount64();
        failure = "live IBL bounds refreshes while environment advances every frame";
        for (int frame = 0; frame < 12; ++frame)
        {
            if (henka_scene_advance_environment_time(scene, 1.0f / 60.0f) != HENKA_SUCCESS ||
                !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
                goto cleanup;
            henka_opengl_renderer_get_dynamic_ibl_diagnostics(
                engine->renderer, &live_ready, &after);
            {
                const ULONGLONG elapsed_ms = GetTickCount64() - refresh_window_start_ms;
                const uint64_t allowed_updates = (uint64_t)((elapsed_ms + 20U) / 250U);
                if (!live_ready || after < updates || after - updates > allowed_updates || ibl_ready)
                    goto cleanup;
            }
        }
        updates = after;
        failure = "live IBL eventually publishes the latest environment";
        if (henka_scene_advance_environment_time(scene, 1.0f / 60.0f) != HENKA_SUCCESS)
            goto cleanup;
        Sleep(300U);
        if (!render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates + 1U || ibl_ready)
            goto cleanup;
        updates = after;
        failure = "live IBL reuses a stable refreshed environment";
        if (!render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates || ibl_ready)
            goto cleanup;
        if (henka_scene_get_environment(scene, &environment) != HENKA_SUCCESS)
            goto cleanup;
        failure = "live IBL ignores disabled cloud parameters";
        environment.clouds = henka_scene_cloud_default();
        environment.clouds.offset = (henka_vec2){31.0f, 47.0f};
        Sleep(300U);
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates)
            goto cleanup;
        failure = "live IBL ignores enabled empty clouds";
        environment.clouds.enabled = true;
        environment.clouds.coverage = 0.0f;
        Sleep(300U);
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates)
            goto cleanup;
        failure = "live IBL invalidates when clouds contribute radiance";
        environment.clouds.coverage = 0.65f;
        Sleep(300U);
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, &after);
        if (!live_ready || after != updates + 1U)
            goto cleanup;
    }
    failure = "animated volumetric sky coverage";
    camera.position = (henka_vec3){0.0f, 0.0f, 0.0f};
    camera.pitch_radians = 1.2f;
    environment.intensity = 1.0f;
    environment.clouds = henka_scene_cloud_default();
    environment.clouds.enabled = true;
    environment.clouds.coverage = 0.0f;
    environment.clouds.base_height = 100.0f;
    environment.clouds.thickness = 100.0f;
    environment.clouds.horizontal_scale = 100.0f;
    environment.clouds.density = 8.0f;
    if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sky_up, &ibl_ready) || ibl_ready)
    {
        goto cleanup;
    }
    environment.clouds.coverage = 1.0f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        ibl_ready || sky_up[2] <= sample[2] + 10U)
    {
        goto cleanup;
    }
    /* A shallow upward ray still enters the authored world-space layer.
     * At 2 degrees, a 100 m base lies beyond the old 8*100 m
     * observer-relative cutoff, which incorrectly yielded clear sky. */
    failure = "grazing cloud slab intersects above the horizon";
    {
        unsigned char grazing_clear[4] = {0};
        unsigned char grazing_covered[4] = {0};
        camera.pitch_radians = 0.034906585f;
        environment.clouds.coverage = 0.0f;
        if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
            henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, grazing_clear, &ibl_ready) || ibl_ready)
            goto cleanup;
        environment.clouds.coverage = 1.0f;
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, grazing_covered, &ibl_ready) || ibl_ready ||
            (abs((int)grazing_clear[0] - (int)grazing_covered[0]) +
             abs((int)grazing_clear[1] - (int)grazing_covered[1]) +
             abs((int)grazing_clear[2] - (int)grazing_covered[2])) <= 10)
            goto cleanup;
        camera.pitch_radians = 1.2f;
    }
    failure = "camera above cloud layer";
    camera.position.y = 1000.0f;
    if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, translated, &ibl_ready) || ibl_ready)
    {
        goto cleanup;
    }
    for (channel = 0U; channel < 3U; ++channel)
    {
        if (abs((int)sky_up[channel] - (int)translated[channel]) > 2)
        {
            goto cleanup;
        }
    }
    failure = "moon owns night directional shadows";
    environment.clouds.enabled = false;
    environment.sun.enabled = true;
    environment.sun.manual_direction = false;
    environment.sun.intensity = 3.0f;
    environment.moon.enabled = true;
    environment.moon.manual_direction = false;
    environment.moon.intensity = 0.2f;
    environment.time_of_day_hours = 0.0f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        !henka_opengl_renderer_moon_shadow_active(engine->renderer))
        goto cleanup;
    failure = "new moon releases directional shadow ownership";
    environment.moon_dark_fraction = 1.0f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        henka_opengl_renderer_moon_shadow_active(engine->renderer))
        goto cleanup;
    environment.moon_dark_fraction = 0.0f;
    failure = "sun owns daytime directional shadows";
    environment.time_of_day_hours = 12.0f;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        henka_opengl_renderer_moon_shadow_active(engine->renderer))
        goto cleanup;
    failure = "disabled moon cannot own directional shadows";
    environment.time_of_day_hours = 0.0f;
    environment.moon.enabled = false;
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready) ||
        henka_opengl_renderer_moon_shadow_active(engine->renderer))
        goto cleanup;
    failure = "storm presentation and reset";
    {
        henka_scene_precipitation_desc weather = {0};
        unsigned char clear_pixel[4] = {0};
        unsigned char flash_pixel[4] = {0};
        weather.storm_strength = 1.0f;
        weather.storm_phase = 4.3f;
        if (!render_sky_sample(engine->renderer, scene, clear_pixel, &ibl_ready) ||
            henka_scene_set_precipitation(scene, weather) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, flash_pixel, &ibl_ready) ||
            flash_pixel[0] <= clear_pixel[0] + 5U ||
            henka_scene_set_precipitation(scene, (henka_scene_precipitation_desc){0}) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
            goto cleanup;
        for (channel = 0U; channel < 3U; ++channel)
            if (abs((int)clear_pixel[channel] - (int)sample[channel]) > 2)
                goto cleanup;
    }
    environment.mode = HENKA_SCENE_ENVIRONMENT_GRADIENT;
    failure = "live IBL mode switch release";
    if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
        !render_sky_sample(engine->renderer, scene, sample, &ibl_ready))
        goto cleanup;
    {
        bool live_ready = true;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &live_ready, NULL);
        if (live_ready || ibl_ready) goto cleanup;
    }
    failure = "visible precipitation and motion";
    {
        unsigned char clear[HENKA_WEATHER_TEST_BYTES];
        unsigned char rain[HENKA_WEATHER_TEST_BYTES];
        unsigned char moved[HENKA_WEATHER_TEST_BYTES];
        unsigned char snow[HENKA_WEATHER_TEST_BYTES];
        henka_scene_precipitation_desc weather = {0};
        camera.position = (henka_vec3){0.0f, 0.0f, 0.0f};
        camera.pitch_radians = 0.0f;
        environment.mode = HENKA_SCENE_ENVIRONMENT_GRADIENT;
        environment.ground_color = (henka_vec3){0.05f, 0.05f, 0.05f};
        environment.horizon_color = environment.ground_color;
        environment.zenith_color = environment.ground_color;
        if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
            henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, clear))
            goto cleanup;
        weather.rain = 1.0f;
        if (henka_scene_set_precipitation(scene, weather) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, rain) ||
            changed_weather_pixels(clear, rain) < 8U ||
            henka_scene_advance_precipitation(scene, 0.013f) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, moved) ||
            changed_weather_pixels(rain, moved) < 8U)
            goto cleanup;
        weather.rain = 0.0f;
        weather.snow = 1.0f;
        if (henka_scene_set_precipitation(scene, weather) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, snow) ||
            changed_weather_pixels(clear, snow) < 8U ||
            changed_weather_pixels(rain, snow) < 8U ||
            henka_scene_set_precipitation(scene, (henka_scene_precipitation_desc){0}) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, moved) ||
            changed_weather_pixels(clear, moved) != 0U)
            goto cleanup;
    }
    failure = "decoded weather track native rendering and loop replay";
    {
        static henka_weather_track track,decoded,scratch;
        static unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
        static unsigned char clear[HENKA_WEATHER_TEST_BYTES],storm[HENKA_WEATHER_TEST_BYTES],
            replay[HENKA_WEATHER_TEST_BYTES];
        henka_weather_player player={0};
        size_t size=0U;
        uint64_t revision;
        environment.mode=HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
        environment.time_of_day_enabled=true;
        environment.time_of_day_hours=0.0f;
        environment.sun.enabled=false; environment.moon.enabled=false;
        environment.stars.enabled=false;
        environment.clouds=(henka_scene_cloud_desc){0};
        if (henka_scene_set_environment(scene,environment)!=HENKA_SUCCESS) goto cleanup;
        track.ticks_per_second=60U; track.count=2U; track.loop_period=120U;
        track.keys[0].curve=HENKA_SCENE_WEATHER_LINEAR;
        track.keys[1].tick=60U; track.keys[1].curve=HENKA_SCENE_WEATHER_SMOOTH;
        track.keys[1].state.precipitation.rain=1.0f;
        track.keys[1].state.precipitation.storm_strength=1.0f;
        track.keys[1].state.precipitation.storm_phase=4.3f;
        if (henka_weather_track_encode(&track,bytes,sizeof(bytes),&size)!=HENKA_SUCCESS ||
            henka_weather_track_decode(bytes,size,&decoded,&scratch)!=HENKA_SUCCESS ||
            henka_weather_player_seek(scene,&decoded,&player,0U)!=HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer,scene,clear) ||
            henka_weather_player_advance(scene,&decoded,&player,60U)!=HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer,scene,storm) ||
            changed_weather_pixels(clear,storm)<8U)
            goto cleanup;
        revision=henka_scene_get_render_revision(scene);
        if (henka_weather_player_seek(scene,&decoded,&player,60U)!=HENKA_SUCCESS ||
            henka_scene_get_render_revision(scene)!=revision ||
            !render_weather_patch(engine->renderer,scene,replay) ||
            changed_weather_pixels(storm,replay)!=0U ||
            henka_weather_player_advance(scene,&decoded,&player,60U)!=HENKA_SUCCESS ||
            player.tick!=0U ||
            !render_weather_patch(engine->renderer,scene,replay) ||
            changed_weather_pixels(clear,replay)!=0U)
            goto cleanup;
    }
    failure = "lunar phase framebuffer response and live IBL identity";
    {
        unsigned char full[HENKA_WEATHER_TEST_BYTES];
        unsigned char half[HENKA_WEATHER_TEST_BYTES];
        unsigned char dark[HENKA_WEATHER_TEST_BYTES];
        bool ready = false;
        uint64_t updates = 0U, after = 0U;
        camera.pitch_radians = 0.7f;
        environment.mode = HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
        environment.time_of_day_enabled = true;
        environment.sun.enabled = true;
        environment.sun.manual_direction = true;
        environment.sun.direction = (henka_vec3){-0.5f, 0.5f, 0.5f};
        environment.sun.intensity = 0.0f;
        environment.moon.enabled = true;
        environment.moon.manual_direction = true;
        environment.moon.direction = henka_vec3_scale(henka_camera_get_forward(&camera), -1.0f);
        environment.moon.color = (henka_vec3){1.0f, 1.0f, 1.0f};
        environment.moon.intensity = 2.0f;
        environment.moon.angular_radius = 0.16f;
        environment.moon_dark_fraction = 0.0f;
        if (henka_scene_set_camera(scene, &camera) != HENKA_SUCCESS ||
            henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, full))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &ready, &updates);
        if (!ready) goto cleanup;
        environment.moon_dark_fraction = 0.5f;
        Sleep(300U);
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, half) ||
            changed_weather_pixels(full, half) < 8U)
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &ready, &after);
        if (!ready || after != updates + 1U) goto cleanup;
        environment.moon_dark_fraction = 1.0f;
        Sleep(300U);
        if (henka_scene_set_environment(scene, environment) != HENKA_SUCCESS ||
            !render_weather_patch(engine->renderer, scene, dark) ||
            changed_weather_pixels(half, dark) < 8U ||
            henka_opengl_renderer_moon_shadow_active(engine->renderer))
            goto cleanup;
        henka_opengl_renderer_get_dynamic_ibl_diagnostics(engine->renderer, &ready, &after);
        if (!ready || after != updates + 2U) goto cleanup;
    }
    failure="HDR catalog raster through native sky environment";
    {
        const henka_star_catalog_sample star={1U,{1,0,0},16.0f};
        float pixels[64U*32U*4U];
        unsigned char bright[4]={0},dark[4]={0};
        henka_texture_descriptor descriptor=henka_texture_descriptor_default_data();
        descriptor.wrap_u=HENKA_TEXTURE_WRAP_REPEAT;
        if (henka_star_catalog_rasterize(&star,1U,64U,32U,0.0f,64.0f,pixels,
                sizeof(pixels)/sizeof(*pixels))!=HENKA_SUCCESS ||
            henka_texture_create_from_rgba32f_with_descriptor(engine,64,32,pixels,&descriptor,&catalog_texture)!=HENKA_SUCCESS)
            goto cleanup;
        environment=henka_scene_environment_default();
        environment.mode=HENKA_SCENE_ENVIRONMENT_HDRI;
        environment.hdr_texture=catalog_texture;
        environment.hdr_rotation=0;environment.intensity=1;
        environment.sun.enabled=false;environment.moon.enabled=false;environment.stars.enabled=false;
        environment.clouds.enabled=false;environment.time_of_day_enabled=false;
        camera.position=(henka_vec3){0,0,0};camera.pitch_radians=0;camera.yaw_radians=0;
        if (henka_scene_set_environment(scene,environment)!=HENKA_SUCCESS ||
            henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer,scene,bright,&ibl_ready)) goto cleanup;
        camera.yaw_radians=180.0f*HENKA_DEG_TO_RAD;
        if (henka_scene_set_camera(scene,&camera)!=HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer,scene,dark,&ibl_ready) ||
            bright[0]<=dark[0]+40U || bright[1]<=dark[1]+40U || bright[2]<=dark[2]+40U)
            goto cleanup;
    }
    failure = "reflection probe publication owns one presentation invalidation";
    {
        henka_engine_diagnostics previous = {0}, current = {0};
        uint32_t probe_ids[4] = {0};
        henka_scene_reflection_probe_desc probe = {
            {0.0f,0.0f,-4.0f},{5.0f,5.0f,5.0f},1.0f,true,true};
        /* The actual HDR sky above supplies the capture source. Warm the
         * current camera before adding the four probes in one scene change. */
        if (!render_sky_sample(engine->renderer,scene,sample,&ibl_ready) ||
            !render_sky_sample(engine->renderer,scene,sample,&ibl_ready) ||
            !ibl_ready || henka_engine_get_diagnostics(engine,&previous) != HENKA_SUCCESS ||
            !previous.rendered_temporal_history_valid)
            goto cleanup;
        for (size_t i=0U;i<sizeof(probe_ids)/sizeof(probe_ids[0]);++i)
        {
            probe.position.x=(float)i*0.6f-1.0f;
            if (henka_scene_add_reflection_probe(scene,probe,&probe_ids[i]) != HENKA_SUCCESS)
                goto cleanup;
        }
        for (size_t i=0U;i<sizeof(probe_ids)/sizeof(probe_ids[0]);++i)
        {
            if (!render_sky_sample(engine->renderer,scene,sample,&ibl_ready) ||
                henka_engine_get_diagnostics(engine,&current) != HENKA_SUCCESS ||
                !ibl_ready || current.rendered_reflection_probe_capture_generation !=
                    previous.rendered_reflection_probe_capture_generation+1U ||
                current.rendered_reflection_probe_capture_failure_count != 0U ||
                current.rendered_temporal_invalidation_count <= previous.rendered_temporal_invalidation_count ||
                current.rendered_temporal_invalidation_count-previous.rendered_temporal_invalidation_count >
                    (i==0U?2U:1U))
                goto cleanup;
            previous=current;
        }
        /* No recapture on a stable scene. The real jitter path can resume
         * once and its subsequent history resolves must stay available. */
        if (!render_sky_sample(engine->renderer,scene,sample,&ibl_ready) ||
            henka_engine_get_diagnostics(engine,&current) != HENKA_SUCCESS ||
            current.rendered_reflection_probe_capture_generation != previous.rendered_reflection_probe_capture_generation ||
            current.rendered_temporal_invalidation_count-previous.rendered_temporal_invalidation_count > 1U)
            goto cleanup;
        previous=current;
        if (!render_sky_sample(engine->renderer,scene,sample,&ibl_ready) ||
            henka_engine_get_diagnostics(engine,&current) != HENKA_SUCCESS ||
            current.rendered_reflection_probe_capture_generation != previous.rendered_reflection_probe_capture_generation ||
            current.rendered_temporal_invalidation_count != previous.rendered_temporal_invalidation_count ||
            current.rendered_temporal_resolve_count <= previous.rendered_temporal_resolve_count)
            goto cleanup;
        previous=current;
        /* A real authored probe edit must still invalidate presentation and
         * recapture; recursive faces alone cannot inflate the reset count. */
        probe.position.x=0.25f;
        if (henka_scene_update_reflection_probe(scene,probe_ids[0],probe) != HENKA_SUCCESS ||
            !render_sky_sample(engine->renderer,scene,sample,&ibl_ready) ||
            henka_engine_get_diagnostics(engine,&current) != HENKA_SUCCESS ||
            current.rendered_reflection_probe_capture_generation != previous.rendered_reflection_probe_capture_generation+1U ||
            current.rendered_reflection_probe_capture_failure_count != 0U ||
            current.rendered_temporal_invalidation_count <= previous.rendered_temporal_invalidation_count ||
            current.rendered_temporal_invalidation_count-previous.rendered_temporal_invalidation_count > 2U)
            goto cleanup;
    }
    context->passed = 1;

cleanup:
    if (context == NULL || !context->passed)
    {
        fprintf(stderr, "Sky environment regression failed: %s\n", failure);
    }
    henka_scene_destroy(scene);
    henka_texture_destroy(catalog_texture);
    if (engine != NULL)
    {
        henka_engine_request_exit(engine);
    }
    return HENKA_SUCCESS;
}

int main(void)
{
    sky_test_context context = {0};
    henka_engine_config config = {0};
    henka_engine* engine = NULL;
    henka_result result;

    config.application_name = "Renderer Sky Environment Test";
    config.window_width = 128;
    config.window_height = 128;
    config.enable_vsync = false;
    config.asset_base_path = ".";
    config.on_initialize = sky_test_initialize;
    config.user_data = &context;
    result = henka_engine_create(&config, &engine);
    if (result == HENKA_SUCCESS)
    {
        result = henka_engine_run(engine);
        henka_engine_destroy(engine);
    }
    return result == HENKA_SUCCESS && context.passed ? 0 : 1;
}
