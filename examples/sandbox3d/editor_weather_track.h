#ifndef SANDBOX3D_EDITOR_WEATHER_TRACK_H
#define SANDBOX3D_EDITOR_WEATHER_TRACK_H
#include <henka/weather_track.h>
#include <henka/scene_document.h>

/* A draft asset is separate from the scene; only an explicit Seek publishes
 * a sample, or explicit preview Play authorizes bounded elapsed-time samples.
 * Loading, capturing and saving never advance or apply weather. */
typedef struct sandbox3d_editor_weather_track {
    const henka_scene* owner;
    henka_weather_track track,scratch;
    henka_weather_player player;
    bool dirty;
    bool running;
    double remainder_ticks;
    char path[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char tick[21];
    unsigned char bytes[HENKA_WEATHER_TRACK_MAX_BYTES];
} sandbox3d_editor_weather_track;
void sandbox3d_editor_weather_track_reset(sandbox3d_editor_weather_track* draft);
henka_result sandbox3d_editor_weather_track_new(sandbox3d_editor_weather_track* draft,const henka_scene* scene);
henka_result sandbox3d_editor_weather_track_load(sandbox3d_editor_weather_track* draft,const henka_scene* scene,const char* root);
henka_result sandbox3d_editor_weather_track_save(sandbox3d_editor_weather_track* draft,const henka_scene* scene,const char* root);
henka_result sandbox3d_editor_weather_track_capture(sandbox3d_editor_weather_track* draft,const henka_scene* scene);
henka_result sandbox3d_editor_weather_track_seek(sandbox3d_editor_weather_track* draft,henka_scene* scene);
void sandbox3d_editor_weather_track_pause(sandbox3d_editor_weather_track* draft);
henka_result sandbox3d_editor_weather_track_play(sandbox3d_editor_weather_track* draft,henka_scene* scene);
/* Caller supplies nonnegative engine frame delta. No application when paused.
 * Errors pause without publishing a new tick or a partial scene. */
henka_result sandbox3d_editor_weather_track_update(sandbox3d_editor_weather_track* draft,henka_scene* scene,double delta_seconds);
#endif
