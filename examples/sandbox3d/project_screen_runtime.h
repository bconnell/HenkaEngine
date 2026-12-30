#ifndef SANDBOX3D_PROJECT_SCREEN_RUNTIME_H
#define SANDBOX3D_PROJECT_SCREEN_RUNTIME_H
#include "screen_binding.h"
#include <henka/henka.h>

typedef struct sandbox3d_screen_entry sandbox3d_screen_entry;
typedef struct sandbox3d_screen_runtime
{
    sandbox3d_screen_entry* entries;
    size_t count;
} sandbox3d_screen_runtime;

henka_result sandbox3d_screen_toggle(sandbox3d_screen_runtime* runtime,henka_engine* engine,
    henka_scene* scene,henka_audio_system* mixer,const char* root,
    const sandbox3d_screen_binding* binding,henka_entity entity,bool* out_on);
henka_result sandbox3d_screen_update(sandbox3d_screen_runtime* runtime,double elapsed,bool diagnostics);
/* Call only after the scene's rendering and entity resources have retired.
 * The mixer must still be alive so voices can release borrowed streams. */
void sandbox3d_screen_retire(sandbox3d_screen_runtime* runtime);
#endif
