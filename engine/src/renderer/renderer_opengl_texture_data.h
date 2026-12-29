#ifndef HENKA_RENDERER_OPENGL_TEXTURE_DATA_H
#define HENKA_RENDERER_OPENGL_TEXTURE_DATA_H

#include <stdint.h>
#include <SDL3/SDL_opengl.h>

/* Private backend object layout, shared by the renderer and its actual
 * driver-readback regression. This is not an engine/public texture API. */
typedef struct henka_opengl_texture_data
{
    GLuint texture_id;
    uint64_t tracked_gpu_bytes;
} henka_opengl_texture_data;

#endif
