#ifndef SANDBOX3D_EDITOR_WEATHER_PRECISION_H
#define SANDBOX3D_EDITOR_WEATHER_PRECISION_H

#include <henka/scene.h>

enum { SANDBOX3D_WEATHER_PRECISION_FIELDS = 12, SANDBOX3D_WEATHER_PRECISION_TEXT = 32 };

typedef struct sandbox3d_weather_precision
{
    const henka_scene* owner;
    henka_scene_precipitation_desc original;
    char text[SANDBOX3D_WEATHER_PRECISION_FIELDS][SANDBOX3D_WEATHER_PRECISION_TEXT];
    bool open;
} sandbox3d_weather_precision;

const char* sandbox3d_weather_precision_label(size_t field);
henka_result sandbox3d_weather_precision_begin(sandbox3d_weather_precision* draft,
    const henka_scene* scene);
void sandbox3d_weather_precision_cancel(sandbox3d_weather_precision* draft);
henka_result sandbox3d_weather_precision_apply(sandbox3d_weather_precision* draft,
    henka_scene* scene);

#endif
