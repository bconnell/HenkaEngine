#ifndef SANDBOX3D_SCREEN_BINDING_H
#define SANDBOX3D_SCREEN_BINDING_H
#include <henka/scene_document.h>

/* An explicit authored local-media authority for one inline screen.
 * No URLs, browser, arbitrary filesystem paths, discovery or autoplay. */
typedef struct sandbox3d_screen_binding
{
    henka_scene_document_id screen;
    char video[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    char audio[HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES];
    bool looping,loop_declared;
} sandbox3d_screen_binding;

#endif
