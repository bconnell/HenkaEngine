/* Exercise the actual project player callback with a real bounded SDL
 * audio output queue and native Play coordinator. No synthetic audio or
 * renderer results are substituted. */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <henka/engine.h>
#include <henka/camera.h>
#include <henka/input.h>
#include <henka/memory.h>
#include <henka/persistence.h>
#include "../examples/sandbox3d/game_authoring.h"
#include "../examples/sandbox3d/audio_runtime.h"
#if defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif

/* The production include borrows only the editor's standard input query and
 * sensitivity; this isolated test does not inject interaction inputs. */
static const float g_default_mouse_look_sensitivity = 0.0025f;
static bool sandbox3d_query_game_authoring_input(void* input, uint32_t action)
{
    return input && action > (uint32_t)HENKA_INPUT_ACTION_UNKNOWN &&
        action < (uint32_t)HENKA_INPUT_ACTION_COUNT &&
        henka_input_action_is_down(input, (henka_input_action)action);
}
static bool sandbox3d_automation_input_is_owned(void) { return false; }

#include "../examples/sandbox3d/project_player.inc"

static void wait_for_audio_device(void)
{
#if defined(_WIN32)
    Sleep(1000U);
#else
    const struct timespec delay={1,0};
    (void)nanosleep(&delay,NULL);
#endif
}

int main(int argc,char** argv)
{
    /* Also exercise the native hidden player check on an owner-supplied
     * project without loading editor UI or changing the project. */
    if (argc==3 && !strcmp(argv[1],"--check-project"))
        return sandbox3d_run_project(argv[2],true);
    assert(argc==1);
    assert(!sandbox3d_automation_input_is_owned());
    const size_t baseline=henka_memory_get_allocation_count();
    sandbox3d_project_player player={0};
    henka_engine_config config={0};
    henka_engine* engine=NULL;
    config.application_name="Native project player bounded audio";
    config.window_width=320;
    config.window_height=240;
    config.window_start_hidden=true;
    assert(henka_engine_create(&config,&engine)==HENKA_SUCCESS);
    assert(henka_scene_create(&player.edit)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_create_with_engine(player.edit,"",engine,&player.coordinator)==HENKA_SUCCESS);
    henka_camera camera=henka_camera_create_perspective(1.0f,4.0f/3.0f,0.1f,100.0f);
    camera.position=(henka_vec3){0.0f,0.0f,5.0f};
    assert(henka_camera_look_at(&camera,(henka_vec3){0.0f,0.0f,0.0f}));
    assert(henka_scene_set_camera(player.edit,&camera)==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_create(player.edit,&player.audio)==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_is_output_available(player.audio));
    assert(sandbox3d_game_authoring_set_audio_system(player.coordinator,
        sandbox3d_audio_runtime_get_system_if_available(player.audio))==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_set_audio_asset_manager(player.coordinator,
        henka_engine_get_asset_manager(engine))==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_start_play(player.coordinator)==HENKA_SUCCESS);
    assert(henka_engine_set_scene(engine,sandbox3d_game_authoring_get_play_scene(player.coordinator))==HENKA_SUCCESS);
    /* Pump faster than device consumption, but always through the real
     * runtime's default bounded queue. The OS audio thread may consume
     * between setup and player frame, so require an observed rejection in
     * the player frame itself rather than assume queue pressure persists. */
    bool observed=false;
    for (unsigned attempt=0U;attempt<16U && !observed;++attempt)
    {
        bool saturated=false;
        for (unsigned i=0U;i<200U;++i)
        {
            const henka_result r=sandbox3d_audio_runtime_pump(player.audio,0.25);
            if (r==HENKA_ERROR_LIMIT) {saturated=true;break;}
            assert(r==HENKA_SUCCESS);
        }
        assert(saturated);
        henka_audio_output_info before={0},after={0};
        assert(sandbox3d_audio_runtime_get_output_info(player.audio,&before)==HENKA_SUCCESS);
        sandbox3d_project_player_frame(engine,0.25,&player);
        assert(sandbox3d_audio_runtime_get_output_info(player.audio,&after)==HENKA_SUCCESS);
        observed=after.rejected_frames>before.rejected_frames;
        /* In particular the old implementation fails here on LIMIT. */
        assert(player.result==HENKA_SUCCESS);
        assert(player.submitted);
        assert(sandbox3d_game_authoring_get_play_state(player.coordinator)==SANDBOX3D_PLAY_SESSION_RUNNING);
    }
    assert(observed);
    wait_for_audio_device();
    henka_audio_output_info before={0},after={0};
    assert(sandbox3d_audio_runtime_get_output_info(player.audio,&before)==HENKA_SUCCESS);
    sandbox3d_project_player_frame(engine,0.001,&player);
    assert(player.result==HENKA_SUCCESS);
    assert(sandbox3d_audio_runtime_get_output_info(player.audio,&after)==HENKA_SUCCESS);
    assert(after.pumped_frames>before.pumped_frames && after.rejected_frames==before.rejected_frames);
    /* Negative control: a genuine simulation contract failure remains
     * fatal rather than being misclassified as optional audio pressure. */
    sandbox3d_project_player_frame(engine,-1.0,&player);
    assert(player.result==HENKA_ERROR_INVALID_ARGUMENT);
    assert(henka_engine_set_scene(engine,NULL)==HENKA_SUCCESS);
    assert(sandbox3d_game_authoring_stop_play(player.coordinator)==HENKA_SUCCESS);
    sandbox3d_game_authoring_destroy(player.coordinator);
    sandbox3d_audio_runtime_destroy(player.audio);
    henka_scene_destroy(player.edit);
    henka_engine_destroy(engine);
    assert(henka_memory_get_allocation_count()==baseline);
    puts("Project player real audio backpressure, recovery and fatal simulation control PASS");
    return 0;
}
