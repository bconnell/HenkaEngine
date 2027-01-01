#include "henka_internal.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>

#include <float.h>
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <henka/log.h>
#include <henka/memory.h>
#include <henka/authoring_mesh.h>
#include <henka/persistence.h>

#include "../core/checked.h"
#include "../core/frame_capture_bmp.h"
#include "../ui/ui_internal.h"
#include "reflection_probe_policy.h"
#include "opengl_capability_policy.h"
#include "scene_target_policy.h"
#include "temporal_camera_policy.h"
#include "ktx2_header.h"
#include "renderer_opengl_texture_data.h"

#ifndef GL_TEXTURE_MAX_ANISOTROPY_EXT
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#endif

#ifndef GL_COMPRESSED_RGB_S3TC_DXT1_EXT
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#endif
#ifndef GL_COMPRESSED_RGBA_S3TC_DXT5_EXT
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#endif
#ifndef GL_COMPRESSED_RED_RGTC1
#define GL_COMPRESSED_RED_RGTC1 0x8DBB
#endif
#ifndef GL_COMPRESSED_RG_RGTC2
#define GL_COMPRESSED_RG_RGTC2 0x8DBD
#endif
#ifndef GL_COMPRESSED_RGBA_BPTC_UNORM
#define GL_COMPRESSED_RGBA_BPTC_UNORM 0x8E8C
#endif
#ifndef GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM
#define GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM 0x8E8D
#endif
#ifndef GL_COMPRESSED_RGB8_ETC2
#define GL_COMPRESSED_RGB8_ETC2 0x9274
#endif
#ifndef GL_COMPRESSED_SRGB8_ETC2
#define GL_COMPRESSED_SRGB8_ETC2 0x9275
#endif
#ifndef GL_COMPRESSED_RGBA8_ETC2_EAC
#define GL_COMPRESSED_RGBA8_ETC2_EAC 0x9278
#endif
#ifndef GL_COMPRESSED_RG11_EAC
#define GL_COMPRESSED_RG11_EAC 0x9272
#endif
#ifndef GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC
#define GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC 0x9279
#endif
#ifndef GL_COMPRESSED_RGBA_ASTC_4x4_KHR
#define GL_COMPRESSED_RGBA_ASTC_4x4_KHR 0x93B0
#endif
#ifndef GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR
#define GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR 0x93D0
#endif
#ifndef GL_ANY_SAMPLES_PASSED
#define GL_ANY_SAMPLES_PASSED 0x8C2F
#endif
#ifndef GL_NUM_EXTENSIONS
#define GL_NUM_EXTENSIONS 0x821D
#endif
#ifndef GL_MAX_TEXTURE_IMAGE_UNITS
#define GL_MAX_TEXTURE_IMAGE_UNITS 0x8872
#endif
#ifndef GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS
#define GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS 0x8B4D
#endif
#ifndef GL_MAX_DRAW_BUFFERS
#define GL_MAX_DRAW_BUFFERS 0x8824
#endif
#ifndef GL_MAX_COLOR_ATTACHMENTS
#define GL_MAX_COLOR_ATTACHMENTS 0x8CDF
#endif
#ifndef GL_DEPTH_CLAMP
#define GL_DEPTH_CLAMP 0x864F
#endif
#ifndef GL_MAX_TEXTURE_SIZE
#define GL_MAX_TEXTURE_SIZE 0x0D33
#endif
#ifndef GL_MAX_CUBE_MAP_TEXTURE_SIZE
#define GL_MAX_CUBE_MAP_TEXTURE_SIZE 0x851C
#endif
#ifndef GL_PIXEL_PACK_BUFFER
#define GL_PIXEL_PACK_BUFFER 0x88EB
#endif
#ifndef GL_PIXEL_PACK_BUFFER_BINDING
#define GL_PIXEL_PACK_BUFFER_BINDING 0x88ED
#endif

#define HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY 256U

typedef struct henka_opengl_ui_font_residency
{
    GLuint texture;
    GLuint retired_texture;
    henka_ui_font_atlas_key key;
    uint32_t atlas_width;
    uint32_t atlas_height;
    bool valid;
} henka_opengl_ui_font_residency;

typedef struct henka_opengl_tool_window_target
{
    henka_window_id id;
    SDL_Window* window;
    SDL_GLContext gl_context;
    GLuint ui_program;
    GLuint ui_vertex_array;
    GLuint ui_vertex_buffer;
    henka_opengl_ui_font_residency ui_font;
} henka_opengl_tool_window_target;

typedef struct henka_opengl_ui_font_resource_update_entry
{
    henka_window_id window_id;
    henka_opengl_ui_font_residency* live_residency;
    henka_opengl_ui_font_residency candidate_residency;
    bool replace;
} henka_opengl_ui_font_resource_update_entry;

struct henka_renderer_ui_font_resource_update
{
    struct henka_renderer* renderer;
    size_t binding_count;
    henka_opengl_ui_font_resource_update_entry entries[HENKA_MAX_TOOL_WINDOWS + 1U];
};

#define HENKA_OPENGL_TRANSPARENT_SORT_CAPACITY 4096U
#define HENKA_OPENGL_SCENE_DRAW_BUDGET 8192U
#define HENKA_OPENGL_INSTANCE_CAPACITY 256U

static void henka_opengl_discard_prior_texture_errors(const char* operation);
static henka_result henka_opengl_collect_texture_errors(const char* operation);

typedef struct henka_opengl_transparent_sort_item
{
    size_t entity_index;
    float view_depth;
} henka_opengl_transparent_sort_item;

typedef struct henka_opengl_instance_data
{
    henka_mat4 model;
    henka_mat4 previous_model;
} henka_opengl_instance_data;

typedef struct henka_opengl_shader_data
{
    GLuint program;
    SDL_GLContext context;
    henka_shader_contract_type contract_type;
    uint32_t contract_version;
    uint64_t source_hash;
    uint64_t generation;
    size_t extended_light_capacity;
    size_t spot_cutoff_capacity;
    size_t location_count;
    struct henka_opengl_uniform_location_entry
    {
        char name[64];
        GLint location;
    } locations[144]; /* 130 distinct current material uniform names, plus bounded headroom. */
} henka_opengl_shader_data;

typedef struct henka_opengl_weather_depth_target
{
    GLuint framebuffer, texture;
    int width, height;
    henka_mat4 matrix;
} henka_opengl_weather_depth_target;

typedef struct henka_opengl_renderer_state
{
    SDL_Window* window;
    SDL_GLContext gl_context;
    GLuint ui_program;
    GLuint ui_vertex_array;
    GLuint ui_vertex_buffer;
    GLuint sprite2d_program, sprite2d_vao, sprite2d_buffer;
    henka_sprite2d_vertex* sprite2d_vertices;
    henka_opengl_ui_font_residency ui_font;
    GLuint viewport_program;
    size_t extended_light_capacity;
    GLuint extended_light_buffer;
    GLuint extended_light_binding;
    float* extended_light_staging;
    size_t spot_cutoff_capacity;
    GLuint spot_cutoff_buffer;
    GLuint spot_cutoff_binding;
    float* spot_cutoff_staging;
    henka_opengl_shader_data viewport_shader_data;
    GLuint tone_program;
    henka_opengl_shader_data tone_shader_data;
    GLuint bloom_extract_program;
    henka_opengl_shader_data bloom_extract_shader_data;
    GLuint bloom_blur_program;
    henka_opengl_shader_data bloom_blur_shader_data;
    GLuint ibl_conversion_program;
    henka_opengl_shader_data ibl_conversion_shader_data;
    GLuint ibl_irradiance_program;
    henka_opengl_shader_data ibl_irradiance_shader_data;
    GLuint ibl_prefilter_program;
    henka_opengl_shader_data ibl_prefilter_shader_data;
    GLuint ibl_brdf_program;
    henka_opengl_shader_data ibl_brdf_shader_data;
    GLuint environment_program;
    henka_opengl_shader_data environment_shader_data;
    GLuint tone_vertex_array;
    GLuint hdr_framebuffer;
    GLuint hdr_color_texture;
    GLuint hdr_motion_texture;
    GLuint hdr_reactive_texture;
    GLuint hdr_roughness_texture;
    GLuint hdr_depth_buffer;
    int hdr_width;
    int hdr_height;
    int hdr_requested_width;
    int hdr_requested_height;
    uint64_t hdr_generation;
    bool hdr_framebuffer_complete;
    char hdr_failure_reason[64];
    GLuint bloom_framebuffer;
    GLuint bloom_blur_framebuffer;
    GLuint bloom_color_texture;
    GLuint bloom_blur_texture;
    int bloom_width;
    int bloom_height;
    bool bloom_ready;
    char bloom_failure_reason[64];
    GLuint temporal_history_texture;
    GLuint temporal_history_depth_texture;
    GLuint temporal_history_depth_framebuffer;
    int temporal_history_width;
    int temporal_history_height;
    bool temporal_history_ready;
    bool temporal_history_valid;
    bool temporal_fallback_active;
    uint32_t temporal_invalidation_count;
    char temporal_invalidation_reason[64];
    uint64_t temporal_resolve_count;
    uint64_t temporal_fallback_frame_count;
    uint32_t temporal_history_allocation_failure_count;
    bool temporal_previous_history_retained;
    bool temporal_jitter_enabled;
    uint64_t temporal_jitter_index;
    float temporal_jitter_x;
    float temporal_jitter_y;
    const struct henka_scene* previous_scene;
    uint64_t previous_scene_content_revision;
    bool previous_scene_valid;
    henka_mat4 current_projection;
    henka_mat4 previous_view_projection;
    bool previous_view_projection_valid;
    henka_camera previous_cut_camera;
    bool previous_cut_camera_valid;
    GLuint ibl_framebuffer;
    GLuint ibl_environment_cube;
    GLuint ibl_irradiance_cube;
    GLuint ibl_prefilter_cube;
    GLuint ibl_brdf_lut;
    bool ibl_ready;
    GLuint dynamic_ibl_framebuffer;
    GLuint dynamic_ibl_radiance;
    GLuint dynamic_ibl_irradiance;
    bool dynamic_ibl_ready;
    bool dynamic_ibl_failed;
    uint64_t dynamic_ibl_updates;
    Uint64 dynamic_ibl_last_update_counter;
    float dynamic_ibl_key[50];
    char ibl_failure_reason[64];
    const henka_texture* ibl_source_texture;
    uint64_t ibl_source_revision;
    float ibl_source_rotation;
    const henka_texture* ibl_failed_source_texture;
    uint64_t ibl_failed_source_revision;
    float ibl_failed_source_rotation;
    bool ibl_source_procedural;
    bool ibl_procedural_pending;
    bool ibl_procedural_failed;
    Uint64 ibl_procedural_pending_since;
    float ibl_procedural_source_key[50];
    float ibl_procedural_pending_key[50];
    float ibl_procedural_failed_key[50];
    GLuint reflection_probe_cubes[HENKA_SCENE_MAX_REFLECTION_PROBES];
    bool reflection_probe_capture_ready[HENKA_SCENE_MAX_REFLECTION_PROBES];
    uint64_t reflection_probe_captured_content_revision[HENKA_SCENE_MAX_REFLECTION_PROBES];
    henka_scene_reflection_probe_desc reflection_probe_captured_desc[HENKA_SCENE_MAX_REFLECTION_PROBES];
    GLuint reflection_probe_framebuffer;
    GLuint reflection_probe_depth_buffer;
    uint32_t reflection_probe_capture_cursor;
    bool reflection_probe_capture_active;
    uint32_t reflection_probe_capture_index;
    uint32_t reflection_probe_enabled_count;
    uint32_t reflection_probe_captured_count;
    uint64_t reflection_probe_capture_generation;
    uint32_t reflection_probe_capture_failure_count;
    bool screen_space_reflections_active;
    bool screen_space_indirect_active;
    bool reflection_probe_diffuse_active;
    bool reflection_probe_prefilter_active;
    bool reflection_probe_blend_active;
    bool reflection_fallback_active;
    GLuint shadow_program;
    henka_opengl_shader_data shadow_shader_data;
    henka_opengl_weather_depth_target weather_depth[2];
    GLuint shadow_framebuffer;
    GLuint shadow_depth_texture;
    int shadow_resolution;
    uint64_t shadow_generation;
    bool shadow_framebuffer_complete;
    bool celestial_shadow_moon;
    char shadow_failure_reason[64];
    GLuint cascade_shadow_framebuffer;
    GLuint cascade_shadow_depth_texture;
    int cascade_shadow_resolution;
    uint64_t cascade_shadow_generation;
    bool cascade_shadow_framebuffer_complete;
    char cascade_shadow_failure_reason[64];
    GLuint local_shadow_framebuffer;
    GLuint local_shadow_depth_texture;
    int local_shadow_resolution;
    uint64_t local_shadow_generation;
    bool local_shadow_framebuffer_complete;
    char local_shadow_failure_reason[64];
    GLuint point_shadow_framebuffer;
    GLuint point_shadow_depth_texture;
    int point_shadow_resolution;
    uint64_t point_shadow_generation;
    bool point_shadow_framebuffer_complete;
    char point_shadow_failure_reason[64];
    uint32_t scene_draw_calls;
    uint32_t scene_terrain_draw_calls;
    uint32_t scene_terrain_shadow_draw_calls;
    uint64_t scene_shadow_draw_calls;
    uint64_t scene_point_shadow_draw_calls;
    uint32_t scene_terrain_pass_flags;
    uint32_t scene_visible_entities;
    uint32_t scene_culled_entities;
    uint32_t scene_budget_dropped_entities;
    uint32_t scene_lod_entities;
    uint32_t scene_lod_fallback_entities;
    uint32_t scene_instanced_draw_calls;
    uint32_t scene_instanced_entities;
    uint32_t scene_occlusion_tested_entities;
    uint32_t scene_occlusion_culled_entities;
    uint32_t transparent_sort_overflow_entities;
    double scene_cpu_time_milliseconds;
    double scene_gpu_time_milliseconds;
    bool gpu_timing_available;
    GLuint scene_gpu_query;
    bool scene_gpu_query_pending;
    uint64_t tracked_gpu_bytes;
    uint64_t tracked_gpu_peak_bytes;
    uint64_t tracked_mesh_bytes;
    uint64_t tracked_texture_bytes;
    uint64_t tracked_render_target_bytes;
    bool memory_overflow;
    uint32_t tracked_mesh_count;
    uint32_t tracked_texture_count;
    henka_opengl_transparent_sort_item transparent_sort_items[HENKA_OPENGL_TRANSPARENT_SORT_CAPACITY];
    size_t transparent_sort_count;
    bool transparent_sort_enabled;
    GLuint instance_buffer;
    bool instancing_available;
    henka_opengl_instance_data instance_data[HENKA_OPENGL_INSTANCE_CAPACITY];
    GLuint occlusion_queries[HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY];
    bool occlusion_query_valid[HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY];
    uint64_t occlusion_query_scene_revision[HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY];
    henka_mat4 occlusion_query_view_projection;
    bool occlusion_history_valid;
    henka_opengl_tool_window_target tool_targets[HENKA_MAX_TOOL_WINDOWS];
} henka_opengl_renderer_state;

typedef struct henka_opengl_texture_context_guard
{
    SDL_Window* previous_window;
    SDL_GLContext previous_context;
    bool restore_previous;
} henka_opengl_texture_context_guard;

static henka_result henka_opengl_begin_texture_context(
    henka_opengl_renderer_state* state,
    henka_opengl_texture_context_guard* guard,
    const char* operation);

static henka_result henka_opengl_end_texture_context(
    henka_opengl_renderer_state* state,
    const henka_opengl_texture_context_guard* guard,
    const char* operation);

static bool henka_opengl_scene_target_is_ready(
    const henka_opengl_renderer_state* state,
    henka_viewport viewport);

static bool henka_opengl_memory_add(uint64_t* value, uint64_t amount)
{
    if (value == NULL || UINT64_MAX - *value < amount)
    {
        return false;
    }
    *value += amount;
    return true;
}

static bool henka_opengl_memory_subtract(uint64_t* value, uint64_t amount)
{
    if (value == NULL || *value < amount)
    {
        return false;
    }
    *value -= amount;
    return true;
}

static float henka_opengl_temporal_halton(uint64_t index, uint32_t base)
{
    float fraction = 1.0f;
    float result = 0.0f;

    while (index > 0U)
    {
        fraction /= (float)base;
        result += fraction * (float)(index % (uint64_t)base);
        index /= (uint64_t)base;
    }
    return result;
}

static void henka_opengl_invalidate_temporal_history(
    henka_opengl_renderer_state* state,
    const char* reason)
{
    if (state == NULL)
    {
        return;
    }
    state->temporal_history_valid = false;
    state->previous_view_projection_valid = false;
    state->previous_cut_camera_valid = false;
    state->temporal_fallback_active = true;
    if (state->temporal_invalidation_count < UINT32_MAX)
    {
        ++state->temporal_invalidation_count;
    }
    (void)snprintf(
        state->temporal_invalidation_reason,
        sizeof(state->temporal_invalidation_reason),
        "%s",
        reason != NULL && reason[0] != '\0' ? reason : "history invalidated");
}


static void henka_opengl_memory_refresh(
    henka_opengl_renderer_state* state)
{
    uint64_t total = 0U;

    if (state == NULL || state->memory_overflow ||
        !henka_opengl_memory_add(&total, state->tracked_mesh_bytes) ||
        !henka_opengl_memory_add(&total, state->tracked_texture_bytes) ||
        !henka_opengl_memory_add(&total, state->tracked_render_target_bytes))
    {
        if (state != NULL)
        {
            state->memory_overflow = true;
            state->tracked_gpu_bytes = UINT64_MAX;
        }
        return;
    }
    state->tracked_gpu_bytes = total;
    if (state->tracked_gpu_peak_bytes < total)
    {
        state->tracked_gpu_peak_bytes = total;
    }
}

static void henka_opengl_memory_add_category(
    henka_opengl_renderer_state* state,
    uint64_t* category,
    uint64_t amount)
{
    if (state == NULL || !henka_opengl_memory_add(category, amount))
    {
        if (state != NULL)
        {
            state->memory_overflow = true;
            state->tracked_gpu_bytes = UINT64_MAX;
        }
        return;
    }
    henka_opengl_memory_refresh(state);
}

static void henka_opengl_memory_remove_category(
    henka_opengl_renderer_state* state,
    uint64_t* category,
    uint64_t amount)
{
    if (state == NULL || !henka_opengl_memory_subtract(category, amount))
    {
        if (state != NULL)
        {
            state->memory_overflow = true;
            state->tracked_gpu_bytes = UINT64_MAX;
        }
        return;
    }
    henka_opengl_memory_refresh(state);
}

static bool henka_opengl_calculate_texture_bytes(
    int width,
    int height,
    size_t decoded_bytes,
    bool generate_mipmaps,
    uint64_t* out_bytes)
{
    uint64_t base_pixels;
    uint64_t bytes_per_pixel;
    uint64_t total = 0U;
    int mip_width;
    int mip_height;

    if (width <= 0 || height <= 0 || out_bytes == NULL)
    {
        return false;
    }
    if ((uint64_t)width > UINT64_MAX / (uint64_t)height)
    {
        return false;
    }
    base_pixels = (uint64_t)width * (uint64_t)height;
    if (base_pixels == 0U || (uint64_t)decoded_bytes < base_pixels ||
        (uint64_t)decoded_bytes % base_pixels != 0U)
    {
        return false;
    }
    bytes_per_pixel = (uint64_t)decoded_bytes / base_pixels;
    mip_width = width;
    mip_height = height;
    do
    {
        uint64_t level_pixels;
        uint64_t level_bytes;

        if ((uint64_t)mip_width > UINT64_MAX / (uint64_t)mip_height)
        {
            return false;
        }
        level_pixels = (uint64_t)mip_width * (uint64_t)mip_height;
        if (bytes_per_pixel > UINT64_MAX / level_pixels)
        {
            return false;
        }
        level_bytes = level_pixels * bytes_per_pixel;
        if (!henka_opengl_memory_add(&total, level_bytes))
        {
            return false;
        }
        if (!generate_mipmaps || (mip_width == 1 && mip_height == 1))
        {
            break;
        }
        mip_width = mip_width > 1 ? mip_width / 2 : 1;
        mip_height = mip_height > 1 ? mip_height / 2 : 1;
    } while (true);

    *out_bytes = total;
    return true;
}

typedef struct henka_opengl_functions
{
    PFNGLCREATESHADERPROC CreateShader;
    PFNGLSHADERSOURCEPROC ShaderSource;
    PFNGLCOMPILESHADERPROC CompileShader;
    PFNGLGETSHADERIVPROC GetShaderiv;
    PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog;
    PFNGLDELETESHADERPROC DeleteShader;
    PFNGLCREATEPROGRAMPROC CreateProgram;
    PFNGLATTACHSHADERPROC AttachShader;
    PFNGLLINKPROGRAMPROC LinkProgram;
    PFNGLGETPROGRAMIVPROC GetProgramiv;
    PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog;
    PFNGLDELETEPROGRAMPROC DeleteProgram;
    PFNGLUSEPROGRAMPROC UseProgram;
    PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    PFNGLGETUNIFORMBLOCKINDEXPROC GetUniformBlockIndex;
    PFNGLGETACTIVEUNIFORMBLOCKIVPROC GetActiveUniformBlockiv;
    PFNGLUNIFORMBLOCKBINDINGPROC UniformBlockBinding;
    PFNGLGETUNIFORMINDICESPROC GetUniformIndices;
    PFNGLGETACTIVEUNIFORMSIVPROC GetActiveUniformsiv;
    PFNGLBINDBUFFERBASEPROC BindBufferBase;

    PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv;
    PFNGLUNIFORM4FPROC Uniform4f;
    PFNGLUNIFORM4FVPROC Uniform4fv;
    PFNGLUNIFORM1IVPROC Uniform1iv;
    PFNGLUNIFORM1FVPROC Uniform1fv;
    PFNGLUNIFORM3FPROC Uniform3f;
    PFNGLUNIFORM2FPROC Uniform2f;
    PFNGLUNIFORM1IPROC Uniform1i;
    PFNGLUNIFORM1FPROC Uniform1f;
    PFNGLGENVERTEXARRAYSPROC GenVertexArrays;
    PFNGLGENBUFFERSPROC GenBuffers;
    PFNGLMAPBUFFERRANGEPROC MapBufferRange;
    PFNGLUNMAPBUFFERPROC UnmapBuffer;
    PFNGLBINDVERTEXARRAYPROC BindVertexArray;
    PFNGLBINDBUFFERPROC BindBuffer;
    PFNGLBUFFERDATAPROC BufferData;
    PFNGLBUFFERSUBDATAPROC BufferSubData;
    PFNGLBLENDFUNCSEPARATEPROC BlendFuncSeparate;
    PFNGLBLENDEQUATIONSEPARATEPROC BlendEquationSeparate;
    PFNGLGETFRAMEBUFFERATTACHMENTPARAMETERIVPROC GetFramebufferAttachmentParameteriv;
    PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
    PFNGLDISABLEVERTEXATTRIBARRAYPROC DisableVertexAttribArray;
    PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
    PFNGLVERTEXATTRIBDIVISORPROC VertexAttribDivisor;
    PFNGLDRAWELEMENTSINSTANCEDPROC DrawElementsInstanced;
    PFNGLDELETEBUFFERSPROC DeleteBuffers;
    PFNGLDELETEVERTEXARRAYSPROC DeleteVertexArrays;
    PFNGLGETSTRINGIPROC GetStringi;
    PFNGLACTIVETEXTUREPROC ActiveTexture;
    PFNGLGENERATEMIPMAPPROC GenerateMipmap;
    PFNGLCOMPRESSEDTEXIMAGE2DPROC CompressedTexImage2D;
    PFNGLGENFRAMEBUFFERSPROC GenFramebuffers;
    PFNGLBINDFRAMEBUFFERPROC BindFramebuffer;
    PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D;
    PFNGLBLITFRAMEBUFFERPROC BlitFramebuffer;
    PFNGLDRAWBUFFERSPROC DrawBuffers;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus;
    PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers;
    PFNGLGENRENDERBUFFERSPROC GenRenderbuffers;
    PFNGLBINDRENDERBUFFERPROC BindRenderbuffer;
    PFNGLRENDERBUFFERSTORAGEPROC RenderbufferStorage;
    PFNGLFRAMEBUFFERRENDERBUFFERPROC FramebufferRenderbuffer;
    PFNGLDELETERENDERBUFFERSPROC DeleteRenderbuffers;
    PFNGLGENQUERIESPROC GenQueries;
    PFNGLDELETEQUERIESPROC DeleteQueries;
    PFNGLBEGINQUERYPROC BeginQuery;
    PFNGLENDQUERYPROC EndQuery;
    PFNGLGETQUERYOBJECTIVPROC GetQueryObjectiv;
    PFNGLGETQUERYOBJECTUI64VPROC GetQueryObjectui64v;
} henka_opengl_functions;

/* One exact full-part gameplay ray result. Vertex/index buffers are
 * allocated and uploaded once (GL_STATIC_DRAW), then released with this
 * backend owner; terrain weight updates use a separate buffer. No geometry
 * copy, scene pointer, or persistent global lookup is retained. */
typedef struct henka_opengl_interaction_memo
{
    henka_mat4 model;
    henka_ray ray;
    float maximum_distance;
    float distance;
    int vertex_count;
    int index_count;
    bool hit;
    bool valid;
} henka_opengl_interaction_memo;

typedef struct henka_opengl_mesh_data
{
    GLuint vao;
    GLuint vertex_buffer;
    GLuint index_buffer;
    GLuint terrain_weight_buffer;
    GLsizei terrain_weight_count;
    uint64_t terrain_weight_bytes;
    GLenum primitive_mode;
    GLsizei index_count;
    uint64_t tracked_gpu_bytes;
    size_t stream_vertex_bytes;
    size_t stream_index_bytes;
    henka_opengl_interaction_memo interaction_memo;
} henka_opengl_mesh_data;



static henka_opengl_functions g_gl;

typedef struct henka_opengl_texture_binding_state
{
    GLint previous_active_texture;
    GLint previous_texture_2d;
    GLint previous_cube_texture;
    GLint texture0_2d;
    GLint texture0_cube;
} henka_opengl_texture_binding_state;

static void henka_opengl_capture_texture_binding_state(
    henka_opengl_texture_binding_state* state)
{
    if (state == NULL)
        return;

    glGetIntegerv(GL_ACTIVE_TEXTURE, &state->previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &state->previous_texture_2d);
    glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &state->previous_cube_texture);
    state->texture0_2d = state->previous_texture_2d;
    state->texture0_cube = state->previous_cube_texture;
    if (state->previous_active_texture != GL_TEXTURE0)
    {
        g_gl.ActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &state->texture0_2d);
        glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP, &state->texture0_cube);
        g_gl.ActiveTexture((GLenum)state->previous_active_texture);
    }
}

static void henka_opengl_restore_texture_binding_state(
    const henka_opengl_texture_binding_state* state)
{
    if (state == NULL)
        return;

    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, (GLuint)state->texture0_2d);
    glBindTexture(GL_TEXTURE_CUBE_MAP, (GLuint)state->texture0_cube);
    g_gl.ActiveTexture((GLenum)state->previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)state->previous_texture_2d);
    glBindTexture(GL_TEXTURE_CUBE_MAP, (GLuint)state->previous_cube_texture);
}

#define HENKA_OPENGL_FRAME_TEXTURE_UNIT_COUNT 27U

static void henka_opengl_reset_frame_texture_bindings(void)
{
    size_t unit;

    for (unit = 0U; unit < HENKA_OPENGL_FRAME_TEXTURE_UNIT_COUNT; ++unit)
    {
        g_gl.ActiveTexture(GL_TEXTURE0 + (GLenum)unit);
        switch (unit)
        {
            case 7U:
            case 8U:
            case 10U:
            case 13U:
            case 26U:
                glBindTexture(GL_TEXTURE_CUBE_MAP, 0U);
                break;
            default:
                glBindTexture(GL_TEXTURE_2D, 0U);
                break;
        }
    }
    g_gl.ActiveTexture(GL_TEXTURE0);
}

static bool henka_opengl_extension_supported(const char* name)
{
    GLint extension_count = 0;
    GLuint extension_index;

    if (name == NULL || name[0] == '\0' || g_gl.GetStringi == NULL)
        return false;
    glGetIntegerv(GL_NUM_EXTENSIONS, &extension_count);
    if (extension_count <= 0)
        return false;
    for (extension_index = 0U; extension_index < (GLuint)extension_count; ++extension_index)
    {
        const char* extension = (const char*)g_gl.GetStringi(GL_EXTENSIONS, extension_index);
        if (extension != NULL && strcmp(extension, name) == 0)
            return true;
    }
    return false;
}

#if defined(HENKA_WITH_KTX2_TRANSCODER)
static uint32_t henka_opengl_ktx2_capabilities(void)
{
    uint32_t capabilities = 0U;

    if (henka_opengl_extension_supported("GL_EXT_texture_compression_s3tc") ||
        henka_opengl_extension_supported("GL_EXT_texture_compression_dxt1"))
        capabilities |= HENKA_KTX2_CAPABILITY_BC1_3;
    if (henka_opengl_extension_supported("GL_EXT_texture_compression_s3tc"))
        capabilities |= HENKA_KTX2_CAPABILITY_BC3;
    if (henka_opengl_extension_supported("GL_EXT_texture_compression_rgtc") ||
        henka_opengl_extension_supported("GL_ARB_texture_compression_rgtc"))
        capabilities |= HENKA_KTX2_CAPABILITY_BC5;
    if (henka_opengl_extension_supported("GL_ARB_texture_compression_bptc"))
        capabilities |= HENKA_KTX2_CAPABILITY_BC7;
    if (henka_opengl_extension_supported("GL_ARB_ES3_compatibility") ||
        henka_opengl_extension_supported("GL_OES_compressed_ETC2_RGB8_texture"))
        capabilities |= HENKA_KTX2_CAPABILITY_ETC2;
    if (henka_opengl_extension_supported("GL_KHR_texture_compression_astc_ldr"))
        capabilities |= HENKA_KTX2_CAPABILITY_ASTC_4X4;
    return capabilities;
}
#endif

static GLenum henka_opengl_ktx2_internal_format(
    henka_ktx2_gpu_format format,
    bool is_srgb)
{
    switch (format)
    {
        case HENKA_KTX2_GPU_FORMAT_BC1:
            return is_srgb ? 0x8C4C : GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
        case HENKA_KTX2_GPU_FORMAT_BC1_RGBA:
            return is_srgb ? 0x8C4D : GL_COMPRESSED_RGBA_S3TC_DXT1_EXT;
        case HENKA_KTX2_GPU_FORMAT_BC3:
            return is_srgb ? 0x8C4F : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
        case HENKA_KTX2_GPU_FORMAT_BC5:
            return GL_COMPRESSED_RG_RGTC2;
        case HENKA_KTX2_GPU_FORMAT_BC7:
            return is_srgb ? GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM : GL_COMPRESSED_RGBA_BPTC_UNORM;
        case HENKA_KTX2_GPU_FORMAT_ETC2_RGB:
            return is_srgb ? GL_COMPRESSED_SRGB8_ETC2 : GL_COMPRESSED_RGB8_ETC2;
        case HENKA_KTX2_GPU_FORMAT_ETC2_RGBA:
            return is_srgb ? GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC : GL_COMPRESSED_RGBA8_ETC2_EAC;
        case HENKA_KTX2_GPU_FORMAT_ETC2_RG:
            return GL_COMPRESSED_RG11_EAC;
        case HENKA_KTX2_GPU_FORMAT_ASTC_4X4:
            return is_srgb ? GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR : GL_COMPRESSED_RGBA_ASTC_4x4_KHR;
        default:
            return 0U;
    }
}

static void henka_opengl_apply_texture_anisotropy(
    const henka_texture_descriptor* descriptor)
{
    if (descriptor->anisotropy > 0.0f &&
        henka_opengl_extension_supported("GL_EXT_texture_filter_anisotropic"))
    {
        GLfloat maximum_anisotropy = 1.0f;
        glGetFloatv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &maximum_anisotropy);
        if (isfinite(maximum_anisotropy) && maximum_anisotropy >= 1.0f)
        {
            GLfloat requested_anisotropy = descriptor->anisotropy < maximum_anisotropy ?
                descriptor->anisotropy : maximum_anisotropy;
            if (requested_anisotropy >= 1.0f)
            {
                glTexParameterf(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, requested_anisotropy);
            }
        }
    }
}

static GLint henka_opengl_uniform_location(GLuint program, const char* name)
{
    if (SDL_GL_GetCurrentContext() == NULL || program == 0U || name == NULL || name[0] == '\0')
    {
        return -1;
    }
    return g_gl.GetUniformLocation(program, name);
}

bool henka_opengl_renderer_is_hdr_ready(const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state;
    henka_viewport viewport;

    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return false;
    }
    state = (const henka_opengl_renderer_state*)renderer->backend_state;
    viewport = henka_renderer_get_scene_viewport(renderer);
    return state->hdr_framebuffer != 0U && state->hdr_color_texture != 0U &&
        state->hdr_framebuffer_complete && state->hdr_width > 0 && state->hdr_height > 0 &&
        state->hdr_width == viewport.width && state->hdr_height == viewport.height;
}

bool henka_opengl_renderer_is_shadow_ready(const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state;

    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return false;
    }
    state = (const henka_opengl_renderer_state*)renderer->backend_state;
    return state->shadow_framebuffer != 0U && state->shadow_depth_texture != 0U &&
        state->shadow_framebuffer_complete && state->shadow_resolution > 0;
}

typedef henka_ui_draw_vertex henka_ui_vertex;

static henka_result henka_opengl_restore_main_context(
    henka_opengl_renderer_state* state,
    const char* operation)
{
    if (state == NULL ||
        state->window == NULL ||
        state->gl_context == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!SDL_GL_MakeCurrent(state->window, state->gl_context))
    {
        HENKA_LOG_ERROR(
            "could not restore the main OpenGL context after %s: %s",
            operation != NULL ? operation : "tool-window work",
            SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }

    return HENKA_SUCCESS;
}

SDL_Window* henka_platform_get_sdl_window(struct henka_platform* platform);

static bool henka_compile_shader(GLuint shader, const char* source, const char* label);
static bool henka_compile_shader_parts(GLuint shader, const char* const* sources,GLsizei count,const char* label);
static bool henka_link_program(GLuint program);
static bool henka_validate_shader_contract(
    GLuint program,
    const char* label,
    henka_shader_contract_type contract_type,
    uint32_t contract_version,
    henka_opengl_shader_data* out_shader_data);
static henka_opengl_scene_target_policy henka_opengl_scene_target_get_policy(
    const henka_opengl_renderer_state* state,
    henka_viewport viewport);

static void henka_apply_full_framebuffer_viewport(const struct henka_renderer* renderer)
{
    if (renderer == NULL)
    {
        return;
    }

    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, renderer->framebuffer_width, renderer->framebuffer_height);
}

static void henka_apply_scene_viewport(struct henka_renderer* renderer)
{
    int64_t gl_y_value;
    henka_viewport viewport;

    if (renderer == NULL)
    {
        return;
    }

    viewport = henka_renderer_get_scene_viewport(renderer);
    gl_y_value =
        (int64_t)renderer->framebuffer_height -
        (int64_t)viewport.y -
        (int64_t)viewport.height;
    if (gl_y_value < 0)
    {
        gl_y_value = 0;
    }
    if (gl_y_value > (int64_t)INT_MAX)
    {
        gl_y_value = (int64_t)INT_MAX;
    }

    glEnable(GL_SCISSOR_TEST);
    glViewport(
        (GLint)viewport.x,
        (GLint)gl_y_value,
        (GLsizei)viewport.width,
        (GLsizei)viewport.height);
    glScissor(
        (GLint)viewport.x,
        (GLint)gl_y_value,
        (GLsizei)viewport.width,
        (GLsizei)viewport.height);
}

static void henka_apply_scene_target_viewport(const struct henka_renderer* renderer)
{
    henka_viewport viewport;

    if (renderer == NULL)
    {
        return;
    }

    viewport = henka_renderer_get_scene_viewport(renderer);
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, (GLsizei)viewport.width, (GLsizei)viewport.height);
}

static henka_result henka_renderer_configure_gl_attributes(void)
{
    if (!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3) ||
        !SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) ||
        !SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1) ||
        !SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24))
    {
        HENKA_LOG_ERROR("SDL_GL_SetAttribute failed: %s", SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }

    return HENKA_SUCCESS;
}

static bool henka_opengl_version_is_supported(const char* version)
{
    char* end;
    const char* minor_text;
    unsigned long major;
    unsigned long minor;

    if (version == NULL)
    {
        return false;
    }

    end = NULL;
    major = strtoul(version, &end, 10);
    if (end == version || *end != '.')
    {
        return false;
    }
    minor_text = end + 1;
    end = NULL;
    minor = strtoul(minor_text, &end, 10);
    if (end == minor_text || major > (unsigned long)UINT_MAX ||
        minor > (unsigned long)UINT_MAX)
    {
        return false;
    }

    return major > 3UL || (major == 3UL && minor >= 3UL);
}

static bool henka_opengl_log_capability_probe(henka_graphics_limits* out_limits)
{
    typedef const GLubyte* (APIENTRYP henka_gl_get_string_fn)(GLenum name);
    henka_gl_get_string_fn get_string;
    SDL_FunctionPointer get_string_address;
    SDL_FunctionPointer create_shader_address;
    const char* video_driver;
    const char* version;
    const char* vendor;
    const char* renderer;
    int configured_major;
    int configured_minor;
    int configured_profile;
    int configured_accelerated;
    henka_opengl_capability_limits limits;
    bool context_capability_available;
    bool resource_limits_available;
    bool baseline_available;

    get_string = NULL;
    get_string_address = SDL_GL_GetProcAddress("glGetString");
    memcpy(&get_string, &get_string_address, sizeof(get_string));
    create_shader_address = SDL_GL_GetProcAddress("glCreateShader");
    video_driver = SDL_GetCurrentVideoDriver();
    version = get_string == NULL ? NULL : (const char*)get_string(GL_VERSION);
    vendor = get_string == NULL ? NULL : (const char*)get_string(GL_VENDOR);
    renderer = get_string == NULL ? NULL : (const char*)get_string(GL_RENDERER);
    configured_major = 0;
    configured_minor = 0;
    configured_profile = 0;
    configured_accelerated = 0;
    (void)SDL_GL_GetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, &configured_major);
    (void)SDL_GL_GetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, &configured_minor);
    (void)SDL_GL_GetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, &configured_profile);
    (void)SDL_GL_GetAttribute(SDL_GL_ACCELERATED_VISUAL, &configured_accelerated);
    limits.max_fragment_texture_image_units = 0;
    limits.max_combined_texture_image_units = 0;
    limits.max_draw_buffers = 0;
    limits.max_color_attachments = 0;
    limits.max_texture_size = 0;
    limits.max_cube_map_texture_size = 0;
    glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,
                  &limits.max_fragment_texture_image_units);
    glGetIntegerv(GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS,
                  &limits.max_combined_texture_image_units);
    glGetIntegerv(GL_MAX_DRAW_BUFFERS, &limits.max_draw_buffers);
    glGetIntegerv(GL_MAX_COLOR_ATTACHMENTS, &limits.max_color_attachments);
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &limits.max_texture_size);
    glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE,
                  &limits.max_cube_map_texture_size);
    context_capability_available =
        get_string != NULL &&
        henka_opengl_version_is_supported(version) &&
        create_shader_address != NULL;
    resource_limits_available =
        henka_opengl_capability_limits_are_sufficient(&limits);
    baseline_available = context_capability_available && resource_limits_available;

    HENKA_LOG_INFO(
        "HENKA_OPENGL_CAPABILITY status=%s stage=%s "
        "video_driver=%s context_requested=%d.%d profile_requested=%d "
        "accelerated=%d context_obtained=%s vendor=%s renderer=%s "
        "glCreateShader=%s limits_frag=%d limits_combined=%d "
        "limits_draw_buffers=%d limits_color_attachments=%d "
        "limits_texture_size=%d limits_cube_size=%d",
        baseline_available ? "CONTEXT_READY" : "INFRASTRUCTURE_BLOCKED",
        !context_capability_available ? "context-capability" :
        !resource_limits_available ? "resource-limits" : "context-capability",
        video_driver == NULL ? "<unavailable>" : video_driver,
        configured_major,
        configured_minor,
        configured_profile,
        configured_accelerated,
        version == NULL ? "<unavailable>" : version,
        vendor == NULL ? "<unavailable>" : vendor,
        renderer == NULL ? "<unavailable>" : renderer,
        create_shader_address == NULL ? "missing" : "available",
        limits.max_fragment_texture_image_units,
        limits.max_combined_texture_image_units,
        limits.max_draw_buffers,
        limits.max_color_attachments,
        limits.max_texture_size,
        limits.max_cube_map_texture_size);

    if (baseline_available && out_limits != NULL) *out_limits = limits;
    return baseline_available;
}

static bool henka_opengl_load_functions(void)
{
#define HENKA_GL_LOAD(name)                                                                 \
    do                                                                                      \
    {                                                                                       \
        SDL_FunctionPointer proc_address;                                                   \
        proc_address = SDL_GL_GetProcAddress("gl" #name);                                   \
        if (proc_address == NULL)                                                           \
        {                                                                                   \
            HENKA_LOG_ERROR(                                                                 \
                "HENKA_OPENGL_CAPABILITY status=PRODUCT_FAILURE "                        \
                "stage=required-entrypoints missing=gl%s",                                \
                #name);                                                                      \
            return false;                                                                   \
        }                                                                                   \
        memcpy(&g_gl.name, &proc_address, sizeof(proc_address));                            \
    } while (0)

    HENKA_GL_LOAD(CreateShader);
    HENKA_GL_LOAD(ShaderSource);
    HENKA_GL_LOAD(CompileShader);
    HENKA_GL_LOAD(GetShaderiv);
    HENKA_GL_LOAD(GetShaderInfoLog);
    HENKA_GL_LOAD(DeleteShader);
    HENKA_GL_LOAD(CreateProgram);
    HENKA_GL_LOAD(AttachShader);
    HENKA_GL_LOAD(LinkProgram);
    HENKA_GL_LOAD(GetProgramiv);
    HENKA_GL_LOAD(GetProgramInfoLog);
    HENKA_GL_LOAD(DeleteProgram);
    HENKA_GL_LOAD(UseProgram);
    HENKA_GL_LOAD(GetUniformLocation);
#define HENKA_GL_LOAD_OPTIONAL_LIGHT(name) do { SDL_FunctionPointer address=SDL_GL_GetProcAddress("gl" #name); memcpy(&g_gl.name,&address,sizeof(address)); } while(0)
    HENKA_GL_LOAD_OPTIONAL_LIGHT(GetUniformBlockIndex);
    HENKA_GL_LOAD_OPTIONAL_LIGHT(GetActiveUniformBlockiv);
    HENKA_GL_LOAD_OPTIONAL_LIGHT(UniformBlockBinding);
    HENKA_GL_LOAD_OPTIONAL_LIGHT(GetUniformIndices);
    HENKA_GL_LOAD_OPTIONAL_LIGHT(GetActiveUniformsiv);
    HENKA_GL_LOAD_OPTIONAL_LIGHT(BindBufferBase);
#undef HENKA_GL_LOAD_OPTIONAL_LIGHT

    HENKA_GL_LOAD(UniformMatrix4fv);
    HENKA_GL_LOAD(Uniform4f);
    HENKA_GL_LOAD(Uniform4fv);
    HENKA_GL_LOAD(Uniform1iv);
    HENKA_GL_LOAD(Uniform1fv);
    HENKA_GL_LOAD(Uniform3f);
    HENKA_GL_LOAD(Uniform2f);
    HENKA_GL_LOAD(Uniform1i);
    HENKA_GL_LOAD(Uniform1f);
    HENKA_GL_LOAD(GenVertexArrays);
    HENKA_GL_LOAD(GenBuffers);
    HENKA_GL_LOAD(MapBufferRange);
    HENKA_GL_LOAD(UnmapBuffer);
    HENKA_GL_LOAD(BindVertexArray);
    HENKA_GL_LOAD(BindBuffer);
    HENKA_GL_LOAD(BufferData);
    HENKA_GL_LOAD(BufferSubData);
    HENKA_GL_LOAD(BlendFuncSeparate);
    HENKA_GL_LOAD(BlendEquationSeparate);
    HENKA_GL_LOAD(GetFramebufferAttachmentParameteriv);
    HENKA_GL_LOAD(EnableVertexAttribArray);
    {
        SDL_FunctionPointer proc_address;
        proc_address = SDL_GL_GetProcAddress("glDisableVertexAttribArray");
        memcpy(&g_gl.DisableVertexAttribArray, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glVertexAttribDivisor");
        memcpy(&g_gl.VertexAttribDivisor, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glDrawElementsInstanced");
        memcpy(&g_gl.DrawElementsInstanced, &proc_address, sizeof(proc_address));
    }
    HENKA_GL_LOAD(VertexAttribPointer);
    HENKA_GL_LOAD(DeleteBuffers);
    HENKA_GL_LOAD(DeleteVertexArrays);
    HENKA_GL_LOAD(GetStringi);
    HENKA_GL_LOAD(ActiveTexture);
    HENKA_GL_LOAD(GenerateMipmap);
    HENKA_GL_LOAD(CompressedTexImage2D);
    HENKA_GL_LOAD(GenFramebuffers);
    HENKA_GL_LOAD(BindFramebuffer);
    HENKA_GL_LOAD(FramebufferTexture2D);
    HENKA_GL_LOAD(BlitFramebuffer);
    HENKA_GL_LOAD(DrawBuffers);
    HENKA_GL_LOAD(CheckFramebufferStatus);
    HENKA_GL_LOAD(DeleteFramebuffers);
    HENKA_GL_LOAD(GenRenderbuffers);
    HENKA_GL_LOAD(BindRenderbuffer);
    HENKA_GL_LOAD(RenderbufferStorage);
    HENKA_GL_LOAD(FramebufferRenderbuffer);
    HENKA_GL_LOAD(DeleteRenderbuffers);

    {
        SDL_FunctionPointer proc_address;
        proc_address = SDL_GL_GetProcAddress("glGenQueries");
        memcpy(&g_gl.GenQueries, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glDeleteQueries");
        memcpy(&g_gl.DeleteQueries, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glBeginQuery");
        memcpy(&g_gl.BeginQuery, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glEndQuery");
        memcpy(&g_gl.EndQuery, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glGetQueryObjectiv");
        memcpy(&g_gl.GetQueryObjectiv, &proc_address, sizeof(proc_address));
        proc_address = SDL_GL_GetProcAddress("glGetQueryObjectui64v");
        memcpy(&g_gl.GetQueryObjectui64v, &proc_address, sizeof(proc_address));
    }

#undef HENKA_GL_LOAD
    HENKA_LOG_INFO(
        "HENKA_OPENGL_CAPABILITY status=PASS stage=required-entrypoints");
    return true;
}

static GLenum henka_mesh_primitive_to_gl(henka_mesh_primitive primitive)
{
    switch (primitive)
    {
        case HENKA_MESH_PRIMITIVE_LINES:
            return GL_LINES;
        case HENKA_MESH_PRIMITIVE_POINTS:
            return GL_POINTS;
        case HENKA_MESH_PRIMITIVE_TRIANGLES:
        default:
            return GL_TRIANGLES;
    }
}

static char* henka_read_text_file(const char* path)
{
    char* buffer;
    FILE* file;
    long file_length;
    size_t allocation_size;
    size_t bytes_read;
    size_t length;

    if (path == NULL)
    {
        return NULL;
    }

#if defined(_WIN32)
    if (fopen_s(&file, path, "rb") != 0) return NULL;
#else
    file = fopen(path, "rb");
#endif
    if (file == NULL) return NULL;

    if (fseek(file, 0L, SEEK_END) != 0)
    {
        fclose(file);
        return NULL;
    }

    file_length = ftell(file);
    if (file_length < 0L || (size_t)file_length > HENKA_MAX_SHADER_SOURCE_BYTES)
    {
        fclose(file);
        return NULL;
    }

    if (fseek(file, 0L, SEEK_SET) != 0)
    {
        fclose(file);
        return NULL;
    }

    length = (size_t)file_length;
    if (!henka_checked_size_add(length, 1U, &allocation_size))
    {
        fclose(file);
        return NULL;
    }

    buffer = henka_malloc(allocation_size);
    if (buffer == NULL)
    {
        fclose(file);
        return NULL;
    }

    bytes_read = fread(buffer, 1U, length, file);
    if (bytes_read != length || ferror(file))
    {
        fclose(file);
        henka_free(buffer);
        return NULL;
    }

    if (fclose(file) != 0)
    {
        henka_free(buffer);
        return NULL;
    }

    buffer[length] = '\0';
    return buffer;
}

static bool henka_compile_program_from_source_parts(
    const char* vertex_source,
    const char* const* fragment_sources,
    GLsizei fragment_source_count,
    const char* vertex_label,
    const char* fragment_label,
    GLuint* out_program)
{
    GLuint fragment_shader;
    GLuint program;
    GLuint vertex_shader;

    if (vertex_source == NULL || fragment_sources == NULL || fragment_source_count <= 0 || out_program == NULL)
    {
        return false;
    }

    *out_program = 0U;
    vertex_shader = g_gl.CreateShader(GL_VERTEX_SHADER);
    fragment_shader = g_gl.CreateShader(GL_FRAGMENT_SHADER);
    if (!henka_compile_shader(vertex_shader, vertex_source, vertex_label) ||
        !henka_compile_shader_parts(fragment_shader,fragment_sources,fragment_source_count,fragment_label))
    {
        g_gl.DeleteShader(vertex_shader);
        g_gl.DeleteShader(fragment_shader);
        return false;
    }

    program = g_gl.CreateProgram();
    g_gl.AttachShader(program, vertex_shader);
    g_gl.AttachShader(program, fragment_shader);
    if (!henka_link_program(program))
    {
        g_gl.DeleteProgram(program);
        g_gl.DeleteShader(vertex_shader);
        g_gl.DeleteShader(fragment_shader);
        return false;
    }

    g_gl.DeleteShader(vertex_shader);
    g_gl.DeleteShader(fragment_shader);
    *out_program = program;
    return true;
}

static bool henka_compile_program_from_source(
    const char* vertex_source,const char* fragment_source,
    const char* vertex_label,const char* fragment_label,GLuint* out_program)
{
    if (!fragment_source) return false;
    return henka_compile_program_from_source_parts(vertex_source,&fragment_source,1,vertex_label,fragment_label,out_program);
}

static bool henka_compile_shader_parts(GLuint shader,const char* const* sources,GLsizei count,const char* label)
{
    GLint compile_status;
    char info_log[1024];

    g_gl.ShaderSource(shader,count,sources,NULL);
    g_gl.CompileShader(shader);
    g_gl.GetShaderiv(shader, GL_COMPILE_STATUS, &compile_status);
    if (compile_status == GL_FALSE)
    {
        g_gl.GetShaderInfoLog(shader, (GLsizei)sizeof(info_log), NULL, info_log);
        HENKA_LOG_ERROR("%s compile failed: %s", label, info_log);
        return false;
    }

    return true;
}

static bool henka_compile_shader(GLuint shader,const char* source,const char* label)
{
    return henka_compile_shader_parts(shader,&source,1,label);
}

static bool henka_link_program(GLuint program)
{
    GLint link_status;
    char info_log[1024];

    g_gl.LinkProgram(program);
    g_gl.GetProgramiv(program, GL_LINK_STATUS, &link_status);
    if (link_status == GL_FALSE)
    {
        g_gl.GetProgramInfoLog(program, (GLsizei)sizeof(info_log), NULL, info_log);
        HENKA_LOG_ERROR("shader link failed: %s", info_log);
        return false;
    }

    return true;
}

static uint64_t henka_shader_source_hash(
    const char* vertex_source,
    const char* fragment_source)
{
    const unsigned char* bytes;
    uint64_t hash = UINT64_C(1469598103934665603);

    bytes = (const unsigned char*)vertex_source;
    while (bytes != NULL && *bytes != 0U)
    {
        hash ^= (uint64_t)*bytes++;
        hash *= UINT64_C(1099511628211);
    }
    hash ^= UINT64_C(0xff);
    bytes = (const unsigned char*)fragment_source;
    while (bytes != NULL && *bytes != 0U)
    {
        hash ^= (uint64_t)*bytes++;
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static bool henka_shader_location_table_add(
    henka_opengl_shader_data* shader_data,
    const char* name,
    GLint location)
{
    size_t index;

    if (shader_data == NULL || name == NULL || location < 0)
    {
        return false;
    }
    for (index = 0U; index < shader_data->location_count; ++index)
    {
        if (strcmp(shader_data->locations[index].name, name) == 0)
        {
            return shader_data->locations[index].location == location;
        }
    }
    if (shader_data->location_count >=
        sizeof(shader_data->locations) / sizeof(shader_data->locations[0]) ||
        strlen(name) >= sizeof(shader_data->locations[0].name))
    {
        return false;
    }
    (void)snprintf(
        shader_data->locations[shader_data->location_count].name,
        sizeof(shader_data->locations[shader_data->location_count].name),
        "%s",
        name);
    shader_data->locations[shader_data->location_count].location = location;
    ++shader_data->location_count;
    return true;
}

static bool henka_populate_shader_location_table(
    GLuint program,
    const char* label,
    henka_shader_contract_type contract_type,
    uint32_t contract_version,
    const char* const* names,
    size_t name_count,
    henka_opengl_shader_data* out_shader_data)
{
    size_t index;

    if (program == 0U || out_shader_data == NULL || names == NULL ||
        SDL_GL_GetCurrentContext() == NULL ||
        (contract_version != 1U && !(contract_type==HENKA_SHADER_CONTRACT_MATERIAL && contract_version==2U)))
    {
        return false;
    }
    memset(out_shader_data, 0, sizeof(*out_shader_data));
    out_shader_data->program = program;
    out_shader_data->context = SDL_GL_GetCurrentContext();
    out_shader_data->contract_type = contract_type;
    out_shader_data->contract_version = contract_version;
    for (index = 0U; index < name_count; ++index)
    {
        GLint location;

        if (names[index] == NULL || names[index][0] == '\0')
        {
            HENKA_LOG_ERROR(
                "shader contract rejected for '%s': empty location name",
                label != NULL ? label : "shader");
            return false;
        }
        location = g_gl.GetUniformLocation(program, names[index]);
        if (location < 0 || !henka_shader_location_table_add(
                out_shader_data,
                names[index],
                location))
        {
            HENKA_LOG_ERROR(
                "shader contract rejected for '%s': required uniform '%s' is missing or location table capacity was exceeded",
                label != NULL ? label : "shader",
                names[index]);
            return false;
        }
    }
    return true;
}

/* GL3.3 std140 vec4 array stride is 16 bytes; four lanes contain
 * one canonical packed light. Measured capacity is renderer-specific. */
#define HENKA_EXTENDED_LIGHT_FLOATS 16U
#define HENKA_SPOT_CUTOFF_FLOATS 8U
static void henka_opengl_measure_local_light_capacity(henka_opengl_renderer_state* state)
{
    GLint bytes=0,blocks=0,bindings=0;
    if(g_gl.GetUniformBlockIndex==NULL || g_gl.GetActiveUniformBlockiv==NULL ||
        g_gl.UniformBlockBinding==NULL || g_gl.GetUniformIndices==NULL ||
        g_gl.GetActiveUniformsiv==NULL || g_gl.BindBufferBase==NULL)return;
    glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE,&bytes);
    glGetIntegerv(GL_MAX_FRAGMENT_UNIFORM_BLOCKS,&blocks);
    glGetIntegerv(GL_MAX_UNIFORM_BUFFER_BINDINGS,&bindings);
    if(bytes<64 || blocks<=0 || bindings<=0)return;
    state->extended_light_capacity=(size_t)bytes/(HENKA_EXTENDED_LIGHT_FLOATS*sizeof(float));
    if(state->extended_light_capacity>(size_t)(INT_MAX-4))state->extended_light_capacity=(size_t)(INT_MAX-4);
    state->extended_light_binding=(GLuint)(bindings-1);
    if(blocks>=2 && bindings>=2)
    {
        const size_t supported=(size_t)bytes/(HENKA_SPOT_CUTOFF_FLOATS*sizeof(float));
        const size_t max_lights=state->extended_light_capacity+HENKA_SCENE_MAX_LOCAL_LIGHTS;
        /* Profile indices travel in the otherwise unused float lane of
         * the existing light record; keep them exactly representable. */
        state->spot_cutoff_capacity=supported<max_lights?supported:max_lights;
        if(state->spot_cutoff_capacity>UINT32_C(16777216))
            state->spot_cutoff_capacity=UINT32_C(16777216);
        state->spot_cutoff_binding=(GLuint)(bindings-2);
    }
    HENKA_LOG_INFO("HENKA_LOCAL_LIGHT_CAPACITY max_block_bytes=%d extended=%zu binding=%u",bytes,state->extended_light_capacity,(unsigned int)state->extended_light_binding);
}
static bool henka_opengl_prepare_light_buffer(henka_opengl_renderer_state* state,
    size_t capacity,size_t floats,GLuint* target,float** target_staging)
{
    if(*target)return true;
    const size_t bytes=capacity*floats*sizeof(float);
    if(!bytes)return false;
    float* staging=henka_malloc(bytes);
    if(!staging)return false;
    GLuint buffer=0;GLint previous=0;
    /* Do not silently drain a previous error or spin on context loss. */
    GLenum previous_error=glGetError();
    if(previous_error!=GL_NO_ERROR){
        HENKA_LOG_ERROR("Cannot allocate light buffer with prior GL error 0x%x",(unsigned int)previous_error);
        henka_free(staging);return false;
    }
    glGetIntegerv(GL_UNIFORM_BUFFER_BINDING,&previous);
    g_gl.GenBuffers(1,&buffer);g_gl.BindBuffer(GL_UNIFORM_BUFFER,buffer);
    g_gl.BufferData(GL_UNIFORM_BUFFER,(GLsizeiptr)bytes,NULL,GL_DYNAMIC_DRAW);
    GLenum error=glGetError();g_gl.BindBuffer(GL_UNIFORM_BUFFER,(GLuint)previous);
    if(!buffer||error!=GL_NO_ERROR){
        if(buffer)g_gl.DeleteBuffers(1,&buffer);
        henka_free(staging);return false;
    }
    *target=buffer;*target_staging=staging;
    henka_opengl_memory_add_category(state,&state->tracked_render_target_bytes,(uint64_t)bytes);
    return true;
}
static bool henka_opengl_validate_light_block(henka_opengl_renderer_state* state,
    GLuint program,const char* block_name,const GLchar* name,size_t capacity,size_t floats,
    GLuint binding,GLuint* target,float** staging,size_t* shader_capacity)
{
    GLuint block=g_gl.GetUniformBlockIndex(program,block_name);
    if(block==GL_INVALID_INDEX)return false;
    GLint bytes=0,offset=-1,stride=0,block_index=-1;
    GLuint index=GL_INVALID_INDEX;
    g_gl.GetActiveUniformBlockiv(program,block,GL_UNIFORM_BLOCK_DATA_SIZE,&bytes);
    g_gl.GetUniformIndices(program,1,&name,&index);
    if(index==GL_INVALID_INDEX)return false;
    g_gl.GetActiveUniformsiv(program,1,&index,GL_UNIFORM_OFFSET,&offset);
    g_gl.GetActiveUniformsiv(program,1,&index,GL_UNIFORM_ARRAY_STRIDE,&stride);
    g_gl.GetActiveUniformsiv(program,1,&index,GL_UNIFORM_BLOCK_INDEX,&block_index);
    if(bytes<=0||(size_t)bytes!=capacity*floats*sizeof(float)||
        offset!=0||stride!=16||block_index!=(GLint)block)return false;
    if(!henka_opengl_prepare_light_buffer(state,capacity,floats,target,staging))return false;
    g_gl.UniformBlockBinding(program,block,binding);
    if(glGetError()!=GL_NO_ERROR)return false;
    *shader_capacity=capacity;
    return true;
}
static bool henka_opengl_validate_extended_light_block(henka_opengl_renderer_state* state,
    GLuint program,henka_opengl_shader_data* data)
{
    return henka_opengl_validate_light_block(state,program,"HenkaExtendedLights",
        "henkaExtendedLightData[0]",state->extended_light_capacity,HENKA_EXTENDED_LIGHT_FLOATS,
        state->extended_light_binding,&state->extended_light_buffer,&state->extended_light_staging,
        &data->extended_light_capacity);
}
static bool henka_opengl_validate_spot_cutoff_block(henka_opengl_renderer_state* state,
    GLuint program,henka_opengl_shader_data* data)
{
    return henka_opengl_validate_light_block(state,program,"HenkaSpotCutoffProfiles",
        "henkaSpotCutoffData[0]",state->spot_cutoff_capacity,HENKA_SPOT_CUTOFF_FLOATS,
        state->spot_cutoff_binding,&state->spot_cutoff_buffer,&state->spot_cutoff_staging,
        &data->spot_cutoff_capacity);
}
static bool henka_opengl_compile_material_fragment(GLuint shader,const char* source,
    const char* label,henka_opengl_renderer_state* state,bool scatter,bool* out_extended,bool* out_cutoff)
{
    const char* marker="#ifndef HENKA_EXTENDED_LIGHT_CAPACITY";
    *out_extended=false;*out_cutoff=false;
    const bool extended=state&&state->extended_light_capacity&&strstr(source,marker)!=NULL;
    const bool cutoff=state&&state->spot_cutoff_capacity&&
        strstr(source,"#ifndef HENKA_SPOT_CUTOFF_CAPACITY")!=NULL;
    if(scatter&&!strstr(source,"#ifdef HENKA_PARTICLE_SCATTER_VARIANT"))return false;
    if(!extended&&!scatter&&!cutoff)return henka_compile_shader(shader,source,label);
    const char* line=strchr(source,'\n');
    if(!line||strncmp(source,"#version",8)!=0)return false;
    const size_t prefix_len=(size_t)(line-source)+1U;
    if(prefix_len>=128U)return false;
    char prefix[128],define[96],cutoff_define[96];
    memcpy(prefix,source,prefix_len);prefix[prefix_len]='\0';
    const char* parts[5]={prefix,NULL,NULL,NULL,NULL};
    GLsizei count=1;
    if(extended)
    {
        int written=snprintf(define,sizeof(define),"#define HENKA_EXTENDED_LIGHT_CAPACITY %zu\n",state->extended_light_capacity);
        if(written<=0||(size_t)written>=sizeof(define))return false;
        parts[count++]=define;
    }
    if(cutoff)
    {
        int written=snprintf(cutoff_define,sizeof(cutoff_define),
            "#define HENKA_SPOT_CUTOFF_CAPACITY %zu\n",state->spot_cutoff_capacity);
        if(written<=0||(size_t)written>=sizeof(cutoff_define))return false;
        parts[count++]=cutoff_define;
    }
    if(scatter)parts[count++]="#define HENKA_PARTICLE_SCATTER_VARIANT 1\n";
    parts[count++]=line+1;
    if(!henka_compile_shader_parts(shader,parts,count,label))return false;
    *out_extended=extended;*out_cutoff=cutoff;return true;
}

static bool henka_validate_shader_contract(
    GLuint program,
    const char* label,
    henka_shader_contract_type contract_type,
    uint32_t contract_version,
    henka_opengl_shader_data* out_shader_data)
{
    static const char* minimal_uniforms[] =
    {
        "model",
        "view",
        "projection",
        "baseColor"
    };
    static const char* material_uniforms[] =
    {
        "model", "view", "projection", "lightMatrix", "baseColor",
        "baseColorTexture", "useTexture", "useVertexColor", "useTerrainLayers", "cameraPosition",
        "lightDirection", "lightColor", "lightIntensity", "ambientColor",
        "useLighting", "useEnvironment", "environmentGroundColor",
        "environmentHorizonColor", "environmentZenithColor", "environmentIntensity",
        "fogEnabled", "fogMode", "fogColor", "fogStartDistance", "fogEndDistance",
        "fogDensity", "normalTexture", "metallicRoughnessTexture", "occlusionTexture",
        "emissiveTexture", "thicknessTexture",
        "useNormalTexture", "useMetallicRoughnessTexture",
        "useOcclusionTexture", "useEmissiveTexture", "metallic", "roughness",
        "normalScale", "occlusionStrength", "emissiveColor", "emissiveStrength",
        "specularFactor", "specularColor", "ior", "transmission",
        "clearcoat", "clearcoatRoughness", "sheenColor", "sheenRoughness",
        "alphaMode", "alphaCutoff", "shadowMap", "useShadowMap",
        "localShadowMap", "useLocalShadowMap", "localShadowMatrix",
        "cascadeShadowMap", "useCascadeShadowMap", "cascadeShadowMatrix", "cascadeSplitDistance",
        "pointShadowMap", "usePointShadowMap", "pointShadowLightPosition", "pointShadowFarPlane",
        "environmentTexture", "useEnvironmentTexture", "environmentRotation",
        "environmentMode", "environmentSunDirection", "environmentSunColor",
        "environmentSunIntensity", "environmentAtmosphere", "environmentGroundAlbedo",
        "environmentHorizonIntensity", "environmentSunAngularRadius",
        "environmentMoonDirection", "environmentMoonColor", "environmentMoonIntensity",
        "localLightCount", "localLightPositionRange[0]",
        "localLightColorIntensity[0]", "localLightDirectionInner[0]",
        "localLightOuterType[0]"
    };
    const char* const* required_uniforms = contract_type == HENKA_SHADER_CONTRACT_MATERIAL ?
        material_uniforms : minimal_uniforms;
    size_t required_count = contract_type == HENKA_SHADER_CONTRACT_MATERIAL ?
        sizeof(material_uniforms) / sizeof(material_uniforms[0]) :
        sizeof(minimal_uniforms) / sizeof(minimal_uniforms[0]);
    if (program == 0U || out_shader_data == NULL ||
        contract_type < HENKA_SHADER_CONTRACT_MINIMAL_GEOMETRY ||
        contract_type > HENKA_SHADER_CONTRACT_MATERIAL ||
        (contract_version != 1U && !(contract_type==HENKA_SHADER_CONTRACT_MATERIAL && contract_version==2U)))
    {
        return false;
    }
    return henka_populate_shader_location_table(
        program,
        label,
        contract_type,
        contract_version,
        required_uniforms,
        required_count,
        out_shader_data);
}

static void henka_add_optional_shader_locations(
    GLuint program,
    henka_opengl_shader_data* shader_data)
{
    static const char* optional_names[] =
    {
        "useParticleScattering", "particleEnvironmentSampleCount",
        "iblIrradianceMap", "iblPrefilterMap", "iblBrdfLut", "iblPrefilterMaxLod",
        "iblDiagnosticPrefilterLod", "useIBL",
        "iblDiagnosticMode", "useDynamicIBL", "useIblBrdfLut", "shadowSourceMoon", "environmentMoonAngularRadius", "environmentAtmosphereOptics", "environmentCloudShape", "environmentCurvedClouds",
        "environmentCloudMotion", "environmentAerialDensity",
        "environmentStarsEnabled", "environmentStarsIntensity", "environmentStarsRotation",
        "reflectionProbePosition", "reflectionProbeExtents", "useReflectionProbe",
        "useReflectionProbeBoxProjection", "reflectionProbeMapSecondary",
        "useReflectionProbeMapSecondary", "reflectionProbePositionSecondary",
        "reflectionProbeExtentsSecondary", "useReflectionProbeBoxProjectionSecondary",
        "reflectionProbeBlendWeight", "reflectionProbeMap", "useReflectionProbeMap",
        "useReflectionProbeDiffuse", "doubleSided",
        "previousViewProjection", "previousModel", "useMotionVectors",
        "useInstancing", "cascadeBlendDistance", "thickness", "attenuationDistance", "attenuationColor",
        "thicknessUvSet", "useThicknessTexture", "transmissionUvSet", "useTransmissionTexture",
        "subsurface", "subsurfaceColor",
        "useTerrainLayers", "terrainLayerBaseColor[0]", "terrainLayerParameters[0]",
        "terrainLayerBaseColorAvailable[0]", "terrainLayerNormalAvailable[0]",
        "terrainLayerMetallicRoughnessAvailable[0]", "terrainLayerBaseColorTextures[0]",
        "terrainLayerNormalTextures[0]", "terrainLayerMetallicRoughnessTextures[0]"
    };
    size_t index;

    if (program == 0U || shader_data == NULL)
        return;
    for (index = 0U; index < sizeof(optional_names) / sizeof(optional_names[0]); ++index)
    {
        GLint location = g_gl.GetUniformLocation(program, optional_names[index]);
        if (location >= 0)
            (void)henka_shader_location_table_add(shader_data, optional_names[index], location);
    }
}

static GLint henka_opengl_shader_uniform_location(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name)
{
    size_t index;

    if (shader_data != NULL && shader_data->program == program &&
        shader_data->context == SDL_GL_GetCurrentContext())
    {
        for (index = 0U; index < shader_data->location_count; ++index)
        {
            if (strcmp(shader_data->locations[index].name, name) == 0)
            {
                return shader_data->locations[index].location;
            }
        }
        return -1;
    }
    return henka_opengl_uniform_location(program, name);
}

static void henka_set_uniform_mat4_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    henka_mat4 value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.UniformMatrix4fv(location, 1, GL_FALSE, value.m);
    }
}

static void henka_set_uniform_vec4_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    henka_vec4 value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.Uniform4f(location, value.x, value.y, value.z, value.w);
    }
}

static void henka_set_uniform_vec2_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    henka_vec2 value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.Uniform2f(location, value.x, value.y);
    }
}

static void henka_set_uniform_vec4_array_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    const float* values,
    int count)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0 && values != NULL && count > 0)
    {
        g_gl.Uniform4fv(location, count, values);
    }
}

static void henka_set_uniform_int_array_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    const int* values,
    int count)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0 && values != NULL && count > 0)
    {
        g_gl.Uniform1iv(location, count, values);
    }
}

static uint32_t henka_mesh_get_part_count(const henka_mesh* mesh)
{
    return mesh != NULL && mesh->part_count > 0U &&
        mesh->part_count <= HENKA_MESH_MAX_PRIMITIVE_PARTS ? mesh->part_count : 0U;
}

static bool henka_mesh_has_primitive(
    const henka_mesh* mesh,
    henka_mesh_primitive primitive)
{
    uint32_t part_index;
    uint32_t part_count = henka_mesh_get_part_count(mesh);

    for (part_index = 0U; part_index < part_count; ++part_index)
    {
        if (mesh->parts[part_index].primitive == primitive &&
            mesh->parts[part_index].backend_data != NULL)
        {
            return true;
        }
    }
    return false;
}

static void henka_set_uniform_vec3_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    henka_vec3 value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.Uniform3f(location, value.x, value.y, value.z);
    }
}

static void henka_set_uniform_bool_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    bool value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.Uniform1i(location, value ? 1 : 0);
    }
}

static void henka_set_uniform_int_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    int value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.Uniform1i(location, value);
    }
}

static void henka_set_uniform_float_owned(
    GLuint program,
    const henka_opengl_shader_data* shader_data,
    const char* name,
    float value)
{
    GLint location = henka_opengl_shader_uniform_location(program, shader_data, name);
    if (location >= 0)
    {
        g_gl.Uniform1f(location, value);
    }
}

static henka_result henka_opengl_renderer_create_ui_resources(
    GLuint* out_program,
    GLuint* out_vertex_array,
    GLuint* out_vertex_buffer)
{
    static const char* g_ui_vertex_shader_source =
        "#version 330 core\n"
        "layout(location = 0) in vec2 inPosition;\n"
        "layout(location = 1) in vec4 inColor;\n"
        "layout(location = 2) in vec2 inUv;\n"
        "layout(location = 3) in float inGlyphCoverage;\n"
        "uniform vec2 framebufferSize;\n"
        "out vec4 vertexColor;\n"
        "out vec2 vertexUv;\n"
        "out float vertexGlyphCoverage;\n"
        "void main(void)\n"
        "{\n"
        "    vec2 clip = vec2((inPosition.x / framebufferSize.x) * 2.0 - 1.0,\n"
        "                     1.0 - (inPosition.y / framebufferSize.y) * 2.0);\n"
        "    gl_Position = vec4(clip, 0.0, 1.0);\n"
        "    vertexColor = inColor;\n"
        "    vertexUv = inUv;\n"
        "    vertexGlyphCoverage = inGlyphCoverage;\n"
        "}\n";
    static const char* g_ui_fragment_shader_source =
        "#version 330 core\n"
        "in vec4 vertexColor;\n"
        "in vec2 vertexUv;\n"
        "in float vertexGlyphCoverage;\n"
        "uniform sampler2D glyphAtlas;\n"
        "uniform int useGlyphAtlas;\n"
        "out vec4 fragmentColor;\n"
        "void main(void)\n"
        "{\n"
        "    float coverage = 1.0;\n"
        "    if (useGlyphAtlas != 0 && vertexGlyphCoverage > 0.5)\n"
        "        coverage = texture(glyphAtlas, vertexUv).r;\n"
        "    fragmentColor = vec4(vertexColor.rgb, vertexColor.a * coverage);\n"
        "}\n";

    if (!henka_compile_program_from_source(
            g_ui_vertex_shader_source,
            g_ui_fragment_shader_source,
            "ui overlay vertex shader",
            "ui overlay fragment shader",
            out_program))
    {
        return HENKA_ERROR_RENDERER;
    }

    g_gl.GenVertexArrays(1, out_vertex_array);
    g_gl.GenBuffers(1, out_vertex_buffer);
    g_gl.BindVertexArray(*out_vertex_array);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, *out_vertex_buffer);
    g_gl.EnableVertexAttribArray(0);
    g_gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(henka_ui_vertex), (const void*)offsetof(henka_ui_vertex, x));
    g_gl.EnableVertexAttribArray(1);
    g_gl.VertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(henka_ui_vertex), (const void*)offsetof(henka_ui_vertex, r));
    g_gl.EnableVertexAttribArray(2);
    g_gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(henka_ui_vertex), (const void*)offsetof(henka_ui_vertex, u));
    g_gl.EnableVertexAttribArray(3);
    g_gl.VertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, sizeof(henka_ui_vertex), (const void*)offsetof(henka_ui_vertex, glyph_coverage));
    g_gl.BindVertexArray(0);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
    return HENKA_SUCCESS;
}

static henka_result
henka_opengl_renderer_create_viewport_program(
    GLuint* out_program)
{
    static const char* vertex_source =
        "#version 330 core\n"
        "layout(location = 0) in vec3 inPosition;\n"
        "layout(location = 1) in vec3 inNormal;\n"
        "layout(location = 2) in vec2 inUv;\n"
        "uniform mat4 model;\n"
        "uniform mat4 view;\n"
        "uniform mat4 projection;\n"
        "out vec3 fragNormal;\n"
        "out vec2 fragUv;\n"
        "void main(void)\n"
        "{\n"
        "    mat3 normalMatrix = transpose(inverse(mat3(model)));\n"
        "    fragNormal = normalMatrix * inNormal;\n"
        "    fragUv = inUv;\n"
        "    gl_Position = projection * view * model * vec4(inPosition, 1.0);\n"
        "    gl_PointSize = 7.0;\n"
        "}\n";
    static const char* fragment_source =
        "#version 330 core\n"
        "in vec3 fragNormal;\n"
        "in vec2 fragUv;\n"
        "uniform vec4 baseColor;\n"
        "uniform sampler2D baseColorTexture;\n"
        "uniform bool useTexture;\n"
        "uniform vec3 lightDirection;\n"
        "uniform vec3 ambientColor;\n"
        "uniform bool useLighting;\n"
        "out vec4 outColor;\n"
        "void main(void)\n"
        "{\n"
        "    vec4 surfaceColor = baseColor;\n"
        "    vec3 lighting = vec3(1.0);\n"
        "    if (useTexture)\n"
        "    {\n"
        "        surfaceColor *= texture(baseColorTexture, fragUv);\n"
        "    }\n"
        "    if (useLighting)\n"
        "    {\n"
        "        vec3 normal = normalize(fragNormal);\n"
        "        vec3 lightDir = normalize(-lightDirection);\n"
        "        float diffuse = max(dot(normal, lightDir), 0.0);\n"
        "        lighting = ambientColor + vec3(diffuse);\n"
        "    }\n"
        "    outColor = vec4(surfaceColor.rgb * lighting, surfaceColor.a);\n"
        "}\n";

    if (out_program == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_program = 0U;
    if (!henka_compile_program_from_source(
            vertex_source,
            fragment_source,
            "viewport editor vertex shader",
            "viewport editor fragment shader",
            out_program))
    {
        return HENKA_ERROR_RENDERER;
    }

    return HENKA_SUCCESS;
}

static void henka_opengl_delete_hdr_target(henka_opengl_renderer_state* state)
{
    uint64_t target_bytes = 0U;

    if (state != NULL && state->hdr_width > 0 && state->hdr_height > 0)
    {
        target_bytes = (uint64_t)state->hdr_width * (uint64_t)state->hdr_height * 22U;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    if (state->hdr_depth_buffer != 0U)
    {
        glDeleteTextures(1, &state->hdr_depth_buffer);
    }
    if (state->hdr_color_texture != 0U)
    {
        glDeleteTextures(1, &state->hdr_color_texture);
    }
    if (state->hdr_motion_texture != 0U)
    {
        glDeleteTextures(1, &state->hdr_motion_texture);
    }
    if (state->hdr_reactive_texture != 0U)
    {
        glDeleteTextures(1, &state->hdr_reactive_texture);
    }
    if (state->hdr_roughness_texture != 0U)
    {
        glDeleteTextures(1, &state->hdr_roughness_texture);
    }
    if (state->hdr_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->hdr_framebuffer);
    }
    state->hdr_depth_buffer = 0U;
    state->hdr_color_texture = 0U;
    state->hdr_motion_texture = 0U;
    state->hdr_reactive_texture = 0U;
    state->hdr_roughness_texture = 0U;
    state->hdr_framebuffer = 0U;
    state->hdr_width = 0;
    state->hdr_height = 0;
    state->hdr_framebuffer_complete = false;
}

static void henka_opengl_delete_bloom_target(henka_opengl_renderer_state* state)
{
    uint64_t target_bytes = 0U;

    if (state != NULL && state->bloom_width > 0 && state->bloom_height > 0)
    {
        target_bytes = (uint64_t)state->bloom_width *
            (uint64_t)state->bloom_height * 16U;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    if (state != NULL)
    {
        if (state->bloom_color_texture != 0U)
            glDeleteTextures(1, &state->bloom_color_texture);
        if (state->bloom_blur_texture != 0U)
            glDeleteTextures(1, &state->bloom_blur_texture);
        if (state->bloom_framebuffer != 0U)
            g_gl.DeleteFramebuffers(1, &state->bloom_framebuffer);
        if (state->bloom_blur_framebuffer != 0U)
            g_gl.DeleteFramebuffers(1, &state->bloom_blur_framebuffer);
        state->bloom_color_texture = 0U;
        state->bloom_blur_texture = 0U;
        state->bloom_framebuffer = 0U;
        state->bloom_blur_framebuffer = 0U;
        state->bloom_width = 0;
        state->bloom_height = 0;
        state->bloom_ready = false;
    }
}

static void henka_opengl_delete_temporal_history(henka_opengl_renderer_state* state)
{
    if (state == NULL)
    {
        return;
    }
    if (state->temporal_history_width > 0 && state->temporal_history_height > 0)
    {
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            (uint64_t)state->temporal_history_width *
                (uint64_t)state->temporal_history_height * 8U);
    }
    if (state->temporal_history_texture != 0U)
    {
        glDeleteTextures(1, &state->temporal_history_texture);
    }
    if (state->temporal_history_depth_texture != 0U)
    {
        glDeleteTextures(1, &state->temporal_history_depth_texture);
    }
    if (state->temporal_history_depth_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->temporal_history_depth_framebuffer);
    }
    state->temporal_history_texture = 0U;
    state->temporal_history_depth_texture = 0U;
    state->temporal_history_depth_framebuffer = 0U;
    state->temporal_history_width = 0;
    state->temporal_history_height = 0;
    state->temporal_history_ready = false;
    state->temporal_history_valid = false;
    state->temporal_fallback_active = true;
    state->temporal_previous_history_retained = false;
    state->temporal_jitter_enabled = false;
    state->temporal_jitter_index = 0U;
    state->temporal_jitter_x = 0.0f;
    state->temporal_jitter_y = 0.0f;
    state->previous_view_projection_valid = false;
    (void)snprintf(
        state->temporal_invalidation_reason,
        sizeof(state->temporal_invalidation_reason),
        "history unavailable");
}

static void henka_opengl_mark_temporal_history_failure(
    henka_opengl_renderer_state* state,
    bool previous_history_ready,
    const char* reason)
{
    if (state == NULL)
    {
        return;
    }
    if (state->temporal_history_allocation_failure_count < UINT32_MAX)
    {
        ++state->temporal_history_allocation_failure_count;
    }
    state->temporal_previous_history_retained = previous_history_ready;
    state->temporal_history_valid = false;
    state->temporal_fallback_active = true;
    (void)snprintf(
        state->temporal_invalidation_reason,
        sizeof(state->temporal_invalidation_reason),
        "%s",
        reason != NULL && reason[0] != '\0' ? reason : "history allocation failed");
}

static henka_result henka_opengl_create_temporal_history(
    henka_opengl_renderer_state* state,
    int width,
    int height)
{
    GLuint texture = 0U;
    GLuint depth_texture = 0U;
    GLuint depth_framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture = 0;
    bool previous_history_ready;
    GLenum texture_error;
    GLenum depth_texture_error;

    if (state == NULL || width <= 0 || height <= 0 || width > 8192 || height > 8192)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    previous_history_ready = state->temporal_history_ready &&
        state->temporal_history_texture != 0U &&
        state->temporal_history_depth_texture != 0U &&
        state->temporal_history_depth_framebuffer != 0U;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    glGenTextures(1, &texture);
    glGenTextures(1, &depth_texture);
    g_gl.GenFramebuffers(1, &depth_framebuffer);
    if (texture == 0U || depth_texture == 0U || depth_framebuffer == 0U)
    {
        if (depth_framebuffer != 0U) g_gl.DeleteFramebuffers(1, &depth_framebuffer);
        if (depth_texture != 0U) glDeleteTextures(1, &depth_texture);
        if (texture != 0U) glDeleteTextures(1, &texture);
        henka_opengl_mark_temporal_history_failure(
            state, previous_history_ready, "history allocation failed");
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        return HENKA_ERROR_RENDERER;
    }
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    while (glGetError() != GL_NO_ERROR) {}
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    texture_error = glGetError();
    glBindTexture(GL_TEXTURE_2D, depth_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    depth_texture_error = glGetError();
    texture_error = texture_error == GL_NO_ERROR ? depth_texture_error : texture_error;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, depth_framebuffer);
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (texture_error == GL_NO_ERROR && g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        texture_error = GL_FRAMEBUFFER_INCOMPLETE_ATTACHMENT;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    if (texture_error != GL_NO_ERROR)
    {
        glDeleteTextures(1, &texture);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &depth_framebuffer);
        henka_opengl_mark_temporal_history_failure(
            state, previous_history_ready, "history allocation failed");
        return HENKA_ERROR_RENDERER;
    }
    henka_opengl_delete_temporal_history(state);
    state->temporal_history_texture = texture;
    state->temporal_history_depth_texture = depth_texture;
    state->temporal_history_depth_framebuffer = depth_framebuffer;
    state->temporal_history_width = width;
    state->temporal_history_height = height;
    state->temporal_history_ready = true;
    state->temporal_history_valid = false;
    state->temporal_fallback_active = true;
    state->temporal_previous_history_retained = false;
    (void)snprintf(
        state->temporal_invalidation_reason,
        sizeof(state->temporal_invalidation_reason),
        "awaiting first frame");
    henka_opengl_memory_add_category(
        state,
        &state->tracked_render_target_bytes,
        (uint64_t)width * (uint64_t)height * 8U);
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_create_bloom_target(
    henka_opengl_renderer_state* state,
    int width,
    int height)
{
    GLuint color_texture = 0U;
    GLuint blur_texture = 0U;
    GLuint framebuffer = 0U;
    GLuint blur_framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture = 0;
    GLenum color_texture_error = GL_NO_ERROR;
    GLenum blur_texture_error = GL_NO_ERROR;
    GLenum texture_error = GL_NO_ERROR;
    int bloom_width;
    int bloom_height;

    if (state == NULL || width <= 0 || height <= 0 || width > 8192 || height > 8192)
    {
        if (state != NULL)
        {
            (void)snprintf(state->bloom_failure_reason, sizeof(state->bloom_failure_reason), "invalid bloom target size");
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    bloom_width = width > 1 ? width / 2 : 1;
    bloom_height = height > 1 ? height / 2 : 1;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    g_gl.GenFramebuffers(1, &framebuffer);
    g_gl.GenFramebuffers(1, &blur_framebuffer);
    glGenTextures(1, &color_texture);
    glGenTextures(1, &blur_texture);
    if (framebuffer == 0U || blur_framebuffer == 0U || color_texture == 0U || blur_texture == 0U)
    {
        if (color_texture != 0U) glDeleteTextures(1, &color_texture);
        if (blur_texture != 0U) glDeleteTextures(1, &blur_texture);
        if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
        if (blur_framebuffer != 0U) g_gl.DeleteFramebuffers(1, &blur_framebuffer);
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        (void)snprintf(state->bloom_failure_reason, sizeof(state->bloom_failure_reason), "GPU object allocation failed");
        return HENKA_ERROR_RENDERER;
    }
    while (glGetError() != GL_NO_ERROR) {}
    glBindTexture(GL_TEXTURE_2D, color_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bloom_width, bloom_height, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    color_texture_error = glGetError();
    glBindTexture(GL_TEXTURE_2D, blur_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, bloom_width, bloom_height, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    blur_texture_error = glGetError();
    texture_error = color_texture_error != GL_NO_ERROR ? color_texture_error : blur_texture_error;
    if (texture_error != GL_NO_ERROR) goto bloom_target_failure;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_texture, 0);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        goto bloom_target_failure;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, blur_framebuffer);
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, blur_texture, 0);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        goto bloom_target_failure;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    henka_opengl_delete_bloom_target(state);
    state->bloom_framebuffer = framebuffer;
    state->bloom_blur_framebuffer = blur_framebuffer;
    state->bloom_color_texture = color_texture;
    state->bloom_blur_texture = blur_texture;
    state->bloom_width = bloom_width;
    state->bloom_height = bloom_height;
    state->bloom_ready = true;
    state->bloom_failure_reason[0] = '\0';
    henka_opengl_memory_add_category(
        state,
        &state->tracked_render_target_bytes,
        (uint64_t)bloom_width * (uint64_t)bloom_height * 16U);
    return HENKA_SUCCESS;

bloom_target_failure:
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    glDeleteTextures(1, &color_texture);
    glDeleteTextures(1, &blur_texture);
    g_gl.DeleteFramebuffers(1, &framebuffer);
    g_gl.DeleteFramebuffers(1, &blur_framebuffer);
    state->bloom_ready = false;
    (void)snprintf(
        state->bloom_failure_reason,
        sizeof(state->bloom_failure_reason),
        texture_error != GL_NO_ERROR ? "bloom texture allocation failed" : "incomplete bloom framebuffer");
    return HENKA_ERROR_RENDERER;
}

#define HENKA_IBL_ENVIRONMENT_RESOLUTION 128
#define HENKA_IBL_IRRADIANCE_RESOLUTION 32
#define HENKA_IBL_PREFILTER_RESOLUTION 256
#define HENKA_IBL_PREFILTER_LEVELS 7
#define HENKA_IBL_BRDF_RESOLUTION 128
#define HENKA_DYNAMIC_IBL_RESOLUTION 32
#define HENKA_DYNAMIC_IBL_LEVELS 6
#define HENKA_DYNAMIC_IBL_REFRESH_INTERVAL_SECONDS 0.25
#define HENKA_DYNAMIC_IBL_IRRADIANCE_RESOLUTION 8
#define HENKA_REFLECTION_PROBE_RESOLUTION 64
#define HENKA_REFLECTION_PROBE_PREFILTER_LEVELS 7

static int henka_opengl_full_mip_count(int resolution)
{
    int levels = 0;

    if (resolution <= 0)
        return 0;
    do
    {
        ++levels;
        resolution = resolution / 2 + resolution % 2;
    } while (resolution > 1);
    return levels;
}

static uint64_t henka_opengl_reflection_probe_storage_bytes(void)
{
    uint64_t bytes = 0U;
    int mip;

    for (mip = 0; mip < HENKA_REFLECTION_PROBE_PREFILTER_LEVELS; ++mip)
    {
        int resolution = HENKA_REFLECTION_PROBE_RESOLUTION >> mip;
        if (resolution < 1)
            resolution = 1;
        bytes += (uint64_t)resolution * (uint64_t)resolution * 6U * 8U;
    }
    return bytes;
}

static void henka_opengl_delete_reflection_probe_resources(
    henka_opengl_renderer_state* state)
{
    uint32_t index;

    if (state == NULL)
    {
        return;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (state->reflection_probe_cubes[index] != 0U)
        {
            glDeleteTextures(1, &state->reflection_probe_cubes[index]);
            henka_opengl_memory_remove_category(
                state,
                &state->tracked_render_target_bytes,
                henka_opengl_reflection_probe_storage_bytes());
        }
        state->reflection_probe_cubes[index] = 0U;
        state->reflection_probe_capture_ready[index] = false;
        state->reflection_probe_captured_content_revision[index] = 0U;
        memset(&state->reflection_probe_captured_desc[index], 0,
            sizeof(state->reflection_probe_captured_desc[index]));
    }
    if (state->reflection_probe_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->reflection_probe_framebuffer);
        state->reflection_probe_framebuffer = 0U;
    }
    if (state->reflection_probe_depth_buffer != 0U)
    {
        g_gl.DeleteRenderbuffers(1, &state->reflection_probe_depth_buffer);
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            (uint64_t)HENKA_REFLECTION_PROBE_RESOLUTION *
                (uint64_t)HENKA_REFLECTION_PROBE_RESOLUTION * 4U);
        state->reflection_probe_depth_buffer = 0U;
    }
    state->reflection_probe_capture_cursor = 0U;
    state->reflection_probe_capture_active = false;
    state->reflection_probe_capture_index = UINT32_MAX;
    state->reflection_probe_enabled_count = 0U;
    state->reflection_probe_captured_count = 0U;
    state->reflection_probe_prefilter_active = false;
    if (!state->reflection_probe_capture_active)
    {
        state->reflection_probe_diffuse_active = false;
        state->reflection_probe_prefilter_active = false;
        state->reflection_probe_blend_active = false;
    }
    state->reflection_probe_capture_generation = 0U;
    state->reflection_probe_capture_failure_count = 0U;
}

/* RGBA16F: 6 faces * 8 bytes * (32^2+16^2+8^2+4^2+2^2+1+8^2). */
static uint64_t henka_opengl_dynamic_ibl_storage_bytes(void)
{
    uint64_t texels = (uint64_t)HENKA_DYNAMIC_IBL_IRRADIANCE_RESOLUTION *
        HENKA_DYNAMIC_IBL_IRRADIANCE_RESOLUTION;
    for (int mip = 0; mip < HENKA_DYNAMIC_IBL_LEVELS; ++mip)
    {
        const int size = HENKA_DYNAMIC_IBL_RESOLUTION >> mip;
        texels += (uint64_t)size * (uint64_t)size;
    }
    return texels * 6U * 8U;
}

static void henka_opengl_delete_dynamic_ibl(henka_opengl_renderer_state* state)
{
    if (state->dynamic_ibl_radiance != 0U)
    {
        glDeleteTextures(1, &state->dynamic_ibl_radiance);
        henka_opengl_memory_remove_category(state, &state->tracked_render_target_bytes,
            henka_opengl_dynamic_ibl_storage_bytes());
    }
    if (state->dynamic_ibl_irradiance != 0U)
        glDeleteTextures(1, &state->dynamic_ibl_irradiance);
    if (state->dynamic_ibl_framebuffer != 0U)
        g_gl.DeleteFramebuffers(1, &state->dynamic_ibl_framebuffer);
    state->dynamic_ibl_radiance = 0U;
    state->dynamic_ibl_irradiance = 0U;
    state->dynamic_ibl_framebuffer = 0U;
    state->dynamic_ibl_ready = false;
    state->dynamic_ibl_failed = false;
    state->dynamic_ibl_last_update_counter = 0U;
}

static void henka_opengl_delete_ibl_resources(henka_opengl_renderer_state* state)
{
    uint64_t bytes = 0U;
    int mip;
    int environment_levels;

    if (state == NULL)
        return;
    environment_levels = henka_opengl_full_mip_count(HENKA_IBL_ENVIRONMENT_RESOLUTION);
    for (mip = 0; mip < HENKA_IBL_PREFILTER_LEVELS; ++mip)
    {
        int size = HENKA_IBL_PREFILTER_RESOLUTION >> mip;
        bytes += (uint64_t)size * (uint64_t)size * 6U * 8U;
    }
    for (mip = 0; mip < environment_levels; ++mip)
    {
        int size = HENKA_IBL_ENVIRONMENT_RESOLUTION >> mip;
        if (size < 1) size = 1;
        bytes += (uint64_t)size * (uint64_t)size * 6U * 8U;
    }
    bytes += (uint64_t)HENKA_IBL_IRRADIANCE_RESOLUTION * HENKA_IBL_IRRADIANCE_RESOLUTION * 6U * 8U;
    if (state->ibl_environment_cube != 0U || state->ibl_irradiance_cube != 0U ||
        state->ibl_prefilter_cube != 0U)
    {
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            bytes);
    }
    if (state->ibl_environment_cube != 0U) glDeleteTextures(1, &state->ibl_environment_cube);
    if (state->ibl_irradiance_cube != 0U) glDeleteTextures(1, &state->ibl_irradiance_cube);
    if (state->ibl_prefilter_cube != 0U) glDeleteTextures(1, &state->ibl_prefilter_cube);
    if (state->ibl_framebuffer != 0U) g_gl.DeleteFramebuffers(1, &state->ibl_framebuffer);
    state->ibl_environment_cube = 0U;
    state->ibl_irradiance_cube = 0U;
    state->ibl_prefilter_cube = 0U;
    state->ibl_framebuffer = 0U;
    state->ibl_ready = false;
    state->ibl_failed_source_texture = NULL;
    state->ibl_failed_source_revision = 0U;
    state->ibl_failed_source_rotation = 0.0f;
    state->ibl_source_procedural = false;
    state->ibl_procedural_pending = false;
    state->ibl_procedural_failed = false;
    state->ibl_procedural_pending_since = 0U;
    state->ibl_failure_reason[0] = '\0';
}

static void henka_opengl_delete_ibl_brdf_lut(henka_opengl_renderer_state* state)
{
    if (state != NULL && state->ibl_brdf_lut != 0U)
    {
        glDeleteTextures(1, &state->ibl_brdf_lut);
        state->ibl_brdf_lut = 0U;
        henka_opengl_memory_remove_category(state, &state->tracked_render_target_bytes,
            (uint64_t)HENKA_IBL_BRDF_RESOLUTION * HENKA_IBL_BRDF_RESOLUTION * 8U);
    }
}

static bool henka_opengl_allocate_ibl_cube(GLuint* out_texture, int resolution, int levels)
{
    GLuint texture = 0U;
    henka_opengl_texture_binding_state texture_state = {0};
    bool valid = false;
    int face;
    int mip;
    int maximum_levels = 1;
    GLint maximum_resolution = 0;
    GLint previous_unpack_buffer = 0;

    if (out_texture == NULL || resolution <= 0 || levels <= 0)
        return false;
    *out_texture = 0U;
    for (int size = resolution; size > 1; size /= 2)
        ++maximum_levels;
    if (levels > maximum_levels)
        return false;
    henka_opengl_discard_prior_texture_errors("IBL cube texture allocation");
    glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maximum_resolution);
    if (resolution > maximum_resolution)
        return false;
    henka_opengl_capture_texture_binding_state(&texture_state);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previous_unpack_buffer);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0U);
    glGenTextures(1, &texture);
    if (texture == 0U)
        goto cleanup;
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER,
        levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL, levels - 1);
    for (mip = 0; mip < levels; ++mip)
    {
        int mip_resolution = resolution >> mip;
        if (mip_resolution < 1) mip_resolution = 1;
        for (face = 0; face < 6; ++face)
        {
            glTexImage2D(
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                mip,
                GL_RGBA16F,
                mip_resolution,
                mip_resolution,
                0,
                GL_RGBA,
                GL_HALF_FLOAT,
                NULL);
            if (henka_opengl_collect_texture_errors("IBL cube texture storage") != HENKA_SUCCESS)
                goto cleanup;
        }
    }
    valid = true;

cleanup:
    if (!valid && texture != 0U)
    {
        glDeleteTextures(1, &texture);
        texture = 0U;
        (void)henka_opengl_collect_texture_errors("failed IBL cube texture cleanup");
    }
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)previous_unpack_buffer);
    henka_opengl_restore_texture_binding_state(&texture_state);
    *out_texture = texture;
    return valid;
}

static void henka_opengl_bind_environment_uniforms(
    henka_opengl_renderer_state* state,
    const henka_scene* scene,
    henka_vec3 forward,
    henka_vec3 right,
    henka_vec3 up,
    henka_vec2 ray_scale,
    henka_vec3 cloud_origin,
    float intensity,
    bool use_texture,
    bool use_cube)
{
    const henka_scene_cloud_desc* cloud = &scene->environment.clouds;
    g_gl.UseProgram(state->environment_program);
    henka_set_uniform_bool_owned(state->environment_program, &state->environment_shader_data, "environmentCurvedClouds",
        scene->environment.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL);
    henka_set_uniform_vec4_owned(state->environment_program, &state->environment_shader_data, "cloudShape",
        (henka_vec4){cloud->enabled ? cloud->coverage : 0.0f, cloud->density, cloud->base_height, cloud->thickness});
    henka_set_uniform_vec4_owned(state->environment_program, &state->environment_shader_data, "cloudMotion",
        (henka_vec4){cloud->horizontal_scale, cloud->offset.x, cloud->offset.y, cloud->shadow_strength});
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "cloudOrigin", cloud_origin);
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "skyForward", forward);
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "skyRight", right);
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "skyUp", up);
    henka_set_uniform_vec2_owned(state->environment_program, &state->environment_shader_data, "skyRayScale", ray_scale);
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "groundColor", scene->environment.ground_color);
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "horizonColor", scene->environment.horizon_color);
    henka_set_uniform_vec3_owned(state->environment_program, &state->environment_shader_data, "zenithColor", scene->environment.zenith_color);
    henka_set_uniform_float_owned(state->environment_program, &state->environment_shader_data, "intensity", intensity);
    henka_set_uniform_int_owned(state->environment_program, &state->environment_shader_data, "environmentTexture", 6);
    henka_set_uniform_int_owned(state->environment_program, &state->environment_shader_data, "environmentCube", 7);
    henka_set_uniform_bool_owned(
        state->environment_program,
        &state->environment_shader_data,
        "useEnvironmentTexture",
        use_texture);
    henka_set_uniform_bool_owned(
        state->environment_program,
        &state->environment_shader_data,
        "useIBLCube",
        use_cube);
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "environmentRotation",
        scene->environment.hdr_rotation);
    henka_set_uniform_int_owned(
        state->environment_program,
        &state->environment_shader_data,
        "environmentMode",
        (int)scene->environment.mode);
    henka_set_uniform_vec3_owned(
        state->environment_program,
        &state->environment_shader_data,
        "sunDirection",
        henka_scene_environment_evaluate_sun_direction(&scene->environment));
    henka_set_uniform_vec3_owned(
        state->environment_program,
        &state->environment_shader_data,
        "sunColor",
        scene->environment.sun.enabled ? scene->environment.sun.color : (henka_vec3){0.0f, 0.0f, 0.0f});
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "sunIntensity",
        scene->environment.sun.enabled ? scene->environment.sun.intensity : 0.0f);
    henka_set_uniform_vec4_owned(
        state->environment_program,
        &state->environment_shader_data,
        "atmosphereParameters",
        (henka_vec4){
            scene->environment.atmosphere.rayleigh_scattering,
            scene->environment.atmosphere.mie_scattering,
            scene->environment.atmosphere.density,
            scene->environment.atmosphere.turbidity});
    henka_set_uniform_vec3_owned(
        state->environment_program,
        &state->environment_shader_data,
        "atmosphereGroundAlbedo",
        scene->environment.atmosphere.ground_albedo);
    henka_set_uniform_vec4_owned(
        state->environment_program,
        &state->environment_shader_data,
        "atmosphereOptics",
        (henka_vec4){
            scene->environment.atmosphere.mie_anisotropy,
            scene->environment.atmosphere.ozone_absorption,
            scene->environment.atmosphere.atmosphere_height,
            scene->environment.atmosphere.planet_radius});
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "horizonIntensity",
        scene->environment.atmosphere.horizon_intensity);
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "sunAngularRadius",
        scene->environment.sun.enabled ? scene->environment.sun.angular_radius : 0.00465f);
    henka_set_uniform_vec3_owned(
        state->environment_program,
        &state->environment_shader_data,
        "moonDirection",
        scene->environment.moon.enabled ? henka_vec3_normalize(scene->environment.moon.direction) : (henka_vec3){0.0f, -1.0f, 0.0f});
    henka_set_uniform_vec3_owned(
        state->environment_program,
        &state->environment_shader_data,
        "moonColor",
        scene->environment.moon.enabled ? scene->environment.moon.color : (henka_vec3){0.0f, 0.0f, 0.0f});
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "moonIntensity",
        scene->environment.moon.enabled ? scene->environment.moon.intensity * (1.0f - scene->environment.moon_dark_fraction) : 0.0f);
    henka_set_uniform_float_owned(state->environment_program, &state->environment_shader_data,
        "moonDiscIntensity", scene->environment.moon.enabled ? scene->environment.moon.intensity : 0.0f);
    henka_set_uniform_float_owned(state->environment_program, &state->environment_shader_data,
        "moonLitFraction", 1.0f - scene->environment.moon_dark_fraction);
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "moonAngularRadius",
        scene->environment.moon.enabled ? scene->environment.moon.angular_radius : 0.0045f);
    henka_set_uniform_bool_owned(
        state->environment_program,
        &state->environment_shader_data,
        "starsEnabled",
        scene->environment.stars.enabled);
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "starsIntensity",
        scene->environment.stars.intensity);
    henka_set_uniform_float_owned(
        state->environment_program,
        &state->environment_shader_data,
        "starsRotation",
        scene->environment.stars.rotation);
}

/* A CPU pointer must never be interpreted as a PBO offset, and inherited
 * pixel-store offsets must not write past this two-float destination. */
static bool henka_opengl_read_ibl_brdf_sample(int x,int y,float sample[2])
{
    static const GLenum fields[] = {GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH,
        GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS, GL_PACK_SWAP_BYTES};
    GLint previous[sizeof(fields)/sizeof(fields[0])];
    GLint previous_buffer = 0;
    glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &previous_buffer);
    for (size_t i=0U;i<sizeof(fields)/sizeof(fields[0]);++i)
        glGetIntegerv(fields[i], &previous[i]);
    g_gl.BindBuffer(GL_PIXEL_PACK_BUFFER, 0U);
    for (size_t i=0U;i<sizeof(fields)/sizeof(fields[0]);++i)
        glPixelStorei(fields[i], i==0U ? 1 : 0);
    glReadPixels(x, y, 1, 1, GL_RG, GL_FLOAT, sample);
    for (size_t i=0U;i<sizeof(fields)/sizeof(fields[0]);++i)
        glPixelStorei(fields[i], previous[i]);
    g_gl.BindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)previous_buffer);
    return henka_opengl_collect_texture_errors("IBL BRDF LUT readback") == HENKA_SUCCESS;
}

/* The material-only split-sum LUT has no sky or texture revision dependency.
 * Build or retain one validated texture per renderer context, independently
 * of changing environment cubemap storage. */
static henka_result henka_opengl_ensure_ibl_brdf_lut(henka_opengl_renderer_state* state)
{
    GLint draw_fbo = 0, read_fbo = 0, program = 0, vao = 0, unpack = 0, viewport[4] = {0}, maximum = 0;
    GLboolean scissor, depth, cull, blend, mask[4];
    henka_opengl_texture_binding_state textures;
    GLuint texture = 0U, framebuffer = 0U;
    henka_result result = HENKA_ERROR_RENDERER;
    if (state == NULL || state->ibl_brdf_program == 0U) return result;
    if (state->ibl_brdf_lut != 0U) return HENKA_SUCCESS;

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
    if (maximum < HENKA_IBL_BRDF_RESOLUTION)
    {
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
            "BRDF LUT exceeds device texture limit");
        return result;
    }
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &unpack);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, mask);
    scissor = glIsEnabled(GL_SCISSOR_TEST);
    depth = glIsEnabled(GL_DEPTH_TEST);
    cull = glIsEnabled(GL_CULL_FACE);
    blend = glIsEnabled(GL_BLEND);
    henka_opengl_capture_texture_binding_state(&textures);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0U);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glGenTextures(1, &texture);
    g_gl.GenFramebuffers(1, &framebuffer);
    if (texture == 0U || framebuffer == 0U) goto restore;
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, HENKA_IBL_BRDF_RESOLUTION,
        HENKA_IBL_BRDF_RESOLUTION, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    result = henka_opengl_collect_texture_errors("IBL BRDF LUT storage");
    if (result != HENKA_SUCCESS) goto restore;
    result = HENKA_ERROR_RENDERER;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) goto restore;
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, HENKA_IBL_BRDF_RESOLUTION, HENKA_IBL_BRDF_RESOLUTION);
    glClear(GL_COLOR_BUFFER_BIT);
    g_gl.UseProgram(state->ibl_brdf_program);
    /* Keep the shader active even on drivers with zero-valued default uniforms. */
    henka_set_uniform_float_owned(state->ibl_brdf_program, &state->ibl_brdf_shader_data, "brdfScale", 1.0f);
    g_gl.BindVertexArray(state->tone_vertex_array);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    {
        float sample[2] = {0.0f, 0.0f};
        if (!henka_opengl_read_ibl_brdf_sample(HENKA_IBL_BRDF_RESOLUTION / 2,
                HENKA_IBL_BRDF_RESOLUTION / 2, sample) ||
            !isfinite(sample[0]) || !isfinite(sample[1]) ||
            fabsf(sample[0]) + fabsf(sample[1]) <= 0.0001f)
            goto restore;
    }
    result = HENKA_SUCCESS;
restore:
    g_gl.BindVertexArray((GLuint)vao);
    g_gl.UseProgram((GLuint)program);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)unpack);
    glColorMask(mask[0], mask[1], mask[2], mask[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw_fbo);
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_fbo);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    henka_opengl_restore_texture_binding_state(&textures);
    if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
    if (result == HENKA_SUCCESS)
    {
        state->ibl_brdf_lut = texture;
        henka_opengl_memory_add_category(state, &state->tracked_render_target_bytes,
            (uint64_t)HENKA_IBL_BRDF_RESOLUTION * HENKA_IBL_BRDF_RESOLUTION * 8U);
        HENKA_LOG_INFO("Created context-owned IBL BRDF LUT");
    }
    else
    {
        if (texture != 0U) glDeleteTextures(1, &texture);
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
            "BRDF LUT validation failed; approximate fallback");
    }
    return result;
}

static henka_result henka_opengl_build_ibl_resources(
    henka_opengl_renderer_state* state,
    const henka_scene* scene)
{
    static const henka_vec3 face_directions[6] =
    {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}
    };
    static const henka_vec3 face_ups[6] =
    {
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}
    };
    GLuint framebuffer = 0U;
    GLuint environment_cube = 0U;
    GLuint irradiance_cube = 0U;
    GLuint prefilter_cube = 0U;
    GLint previous_draw_framebuffer = 0;
    GLint previous_read_framebuffer = 0;
    GLint previous_program = 0;
    GLint previous_vertex_array = 0;
    GLint previous_unpack_buffer = 0;
    GLint previous_viewport[4] = {0, 0, 0, 0};
    GLboolean previous_scissor_enabled;
    GLboolean previous_depth_enabled;
    GLboolean previous_cull_enabled;
    GLboolean previous_blend_enabled;
    GLboolean previous_color_mask[4];
    const henka_opengl_texture_data* source_data = NULL;
    bool procedural;
    henka_opengl_texture_binding_state texture_state;
    henka_mat4 projection;
    int face;
    int mip;
    int environment_levels;

    if (state == NULL || scene == NULL ||
        state->ibl_irradiance_program == 0U ||
        state->ibl_prefilter_program == 0U || state->ibl_brdf_program == 0U)
        return HENKA_ERROR_RENDERER;
    procedural = scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
    if (procedural)
    {
        if (state->environment_program == 0U || scene->environment.time_of_day_enabled)
            return HENKA_ERROR_RENDERER;
    }
    else
    {
        if (scene->environment.mode != HENKA_SCENE_ENVIRONMENT_HDRI ||
            scene->environment.hdr_texture == NULL ||
            scene->environment.hdr_texture->backend_data == NULL ||
            state->ibl_conversion_program == 0U)
            return HENKA_ERROR_RENDERER;
        source_data = (const henka_opengl_texture_data*)scene->environment.hdr_texture->backend_data;
        if (source_data->texture_id == 0U)
            return HENKA_ERROR_RENDERER;
    }
    environment_levels = henka_opengl_full_mip_count(HENKA_IBL_ENVIRONMENT_RESOLUTION);
    if (environment_levels <= 0)
        return HENKA_ERROR_RENDERER;
    const henka_result brdf_result = henka_opengl_ensure_ibl_brdf_lut(state);
    if (brdf_result != HENKA_SUCCESS) return brdf_result;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw_framebuffer);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read_framebuffer);
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous_program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vertex_array);
    henka_opengl_capture_texture_binding_state(&texture_state);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previous_unpack_buffer);
    glGetIntegerv(GL_VIEWPORT, previous_viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, previous_color_mask);
    previous_scissor_enabled = glIsEnabled(GL_SCISSOR_TEST);
    previous_depth_enabled = glIsEnabled(GL_DEPTH_TEST);
    previous_cull_enabled = glIsEnabled(GL_CULL_FACE);
    previous_blend_enabled = glIsEnabled(GL_BLEND);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0U);
    g_gl.GenFramebuffers(1, &framebuffer);
    if (framebuffer == 0U ||
        !henka_opengl_allocate_ibl_cube(&environment_cube, HENKA_IBL_ENVIRONMENT_RESOLUTION, environment_levels) ||
        !henka_opengl_allocate_ibl_cube(&irradiance_cube, HENKA_IBL_IRRADIANCE_RESOLUTION, 1) ||
        !henka_opengl_allocate_ibl_cube(&prefilter_cube, HENKA_IBL_PREFILTER_RESOLUTION, HENKA_IBL_PREFILTER_LEVELS))
        goto ibl_failure;
    projection = henka_mat4_perspective(3.14159265359f * 0.5f, 1.0f, 0.1f, 10.0f);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, HENKA_IBL_ENVIRONMENT_RESOLUTION, HENKA_IBL_ENVIRONMENT_RESOLUTION);
    g_gl.ActiveTexture(GL_TEXTURE0);
    if (!procedural)
    {
        g_gl.UseProgram(state->ibl_conversion_program);
        henka_set_uniform_int_owned(state->ibl_conversion_program, &state->ibl_conversion_shader_data, "equirectangularTexture", 0);
        henka_set_uniform_float_owned(state->ibl_conversion_program, &state->ibl_conversion_shader_data, "rotation", scene->environment.hdr_rotation);
        glBindTexture(GL_TEXTURE_2D, source_data->texture_id);
    }
    for (face = 0; face < 6; ++face)
    {
        henka_mat4 view_projection = henka_mat4_multiply(
            projection,
            henka_mat4_look_at((henka_vec3){0.0f, 0.0f, 0.0f}, face_directions[face], face_ups[face]));
        g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, environment_cube, 0);
        if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason), "environment cube framebuffer incomplete");
            goto ibl_failure;
        }
        if (procedural)
        {
            const henka_vec3 right = henka_vec3_normalize(
                henka_vec3_cross(face_directions[face], face_ups[face]));
            const henka_vec3 up = henka_vec3_cross(right, face_directions[face]);
            /* The normal sky shader is the source of the raw cubemap
             * radiance. Scene intensity is applied at the consumer, not
             * baked into the resource or its cache key. */
            henka_opengl_bind_environment_uniforms(
                state, scene, face_directions[face], right, up,
                (henka_vec2){1.0f, 1.0f}, (henka_vec3){0.0f, 0.0f, 0.0f}, 1.0f, false, false);
        }
        else
        {
            henka_set_uniform_mat4_owned(state->ibl_conversion_program, &state->ibl_conversion_shader_data, "viewProjection", view_projection);
        }
        g_gl.BindVertexArray(state->tone_vertex_array);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    glBindTexture(GL_TEXTURE_CUBE_MAP, environment_cube);
    g_gl.GenerateMipmap(GL_TEXTURE_CUBE_MAP);
    if (glGetError() != GL_NO_ERROR)
    {
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason), "environment cube mip generation failed");
        goto ibl_failure;
    }
    g_gl.UseProgram(state->ibl_irradiance_program);
    henka_set_uniform_int_owned(state->ibl_irradiance_program, &state->ibl_irradiance_shader_data, "environmentCube", 0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, environment_cube);
    glViewport(0, 0, HENKA_IBL_IRRADIANCE_RESOLUTION, HENKA_IBL_IRRADIANCE_RESOLUTION);
    for (face = 0; face < 6; ++face)
    {
        henka_mat4 view_projection = henka_mat4_multiply(
            projection,
            henka_mat4_look_at((henka_vec3){0.0f, 0.0f, 0.0f}, face_directions[face], face_ups[face]));
        g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, irradiance_cube, 0);
        if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason), "irradiance cube framebuffer incomplete");
            goto ibl_failure;
        }
        henka_set_uniform_mat4_owned(state->ibl_irradiance_program, &state->ibl_irradiance_shader_data, "viewProjection", view_projection);
        g_gl.BindVertexArray(state->tone_vertex_array);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    g_gl.UseProgram(state->ibl_prefilter_program);
    henka_set_uniform_int_owned(state->ibl_prefilter_program, &state->ibl_prefilter_shader_data, "environmentCube", 0);
    henka_set_uniform_float_owned(
        state->ibl_prefilter_program,
        &state->ibl_prefilter_shader_data,
        "sourceResolution",
        (float)HENKA_IBL_ENVIRONMENT_RESOLUTION);
    henka_set_uniform_float_owned(
        state->ibl_prefilter_program,
        &state->ibl_prefilter_shader_data,
        "sourceMipMaxLod",
        (float)(environment_levels - 1));
    for (mip = 0; mip < HENKA_IBL_PREFILTER_LEVELS; ++mip)
    {
        int resolution = HENKA_IBL_PREFILTER_RESOLUTION >> mip;
        float roughness = (float)mip / (float)(HENKA_IBL_PREFILTER_LEVELS - 1);
        if (resolution < 1) resolution = 1;
        glViewport(0, 0, resolution, resolution);
        henka_set_uniform_float_owned(state->ibl_prefilter_program, &state->ibl_prefilter_shader_data, "roughness", roughness);
        for (face = 0; face < 6; ++face)
        {
            henka_mat4 view_projection = henka_mat4_multiply(
                projection,
                henka_mat4_look_at((henka_vec3){0.0f, 0.0f, 0.0f}, face_directions[face], face_ups[face]));
            g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, prefilter_cube, mip);
            if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            {
                (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason), "prefilter cube framebuffer incomplete");
                goto ibl_failure;
            }
            henka_set_uniform_mat4_owned(state->ibl_prefilter_program, &state->ibl_prefilter_shader_data, "viewProjection", view_projection);
            g_gl.BindVertexArray(state->tone_vertex_array);
            glDrawArrays(GL_TRIANGLES, 0, 3);
        }
    }
    g_gl.BindVertexArray((GLuint)previous_vertex_array);
    g_gl.UseProgram((GLuint)previous_program);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)previous_unpack_buffer);
    glColorMask(previous_color_mask[0], previous_color_mask[1], previous_color_mask[2], previous_color_mask[3]);
    if (previous_scissor_enabled) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (previous_depth_enabled) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (previous_cull_enabled) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (previous_blend_enabled) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw_framebuffer);
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previous_read_framebuffer);
    glViewport(
        previous_viewport[0], previous_viewport[1],
        previous_viewport[2], previous_viewport[3]);
    henka_opengl_restore_texture_binding_state(&texture_state);
    henka_opengl_delete_ibl_resources(state);
    state->ibl_framebuffer = framebuffer;
    state->ibl_environment_cube = environment_cube;
    state->ibl_irradiance_cube = irradiance_cube;
    state->ibl_prefilter_cube = prefilter_cube;
    state->ibl_ready = true;
    {
        uint64_t bytes = 0U;
        for (mip = 0; mip < HENKA_IBL_PREFILTER_LEVELS; ++mip)
        {
            int size = HENKA_IBL_PREFILTER_RESOLUTION >> mip;
            bytes += (uint64_t)size * (uint64_t)size * 6U * 8U;
        }
        for (mip = 0; mip < environment_levels; ++mip)
        {
            int size = HENKA_IBL_ENVIRONMENT_RESOLUTION >> mip;
            if (size < 1) size = 1;
            bytes += (uint64_t)size * (uint64_t)size * 6U * 8U;
        }
        bytes += (uint64_t)HENKA_IBL_IRRADIANCE_RESOLUTION * HENKA_IBL_IRRADIANCE_RESOLUTION * 6U * 8U;
        henka_opengl_memory_add_category(state, &state->tracked_render_target_bytes, bytes);
    }
    return HENKA_SUCCESS;

ibl_failure:
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)previous_unpack_buffer);
    glColorMask(previous_color_mask[0], previous_color_mask[1], previous_color_mask[2], previous_color_mask[3]);
    if (previous_scissor_enabled) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (previous_depth_enabled) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (previous_cull_enabled) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (previous_blend_enabled) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw_framebuffer);
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previous_read_framebuffer);
    glViewport(
        previous_viewport[0], previous_viewport[1],
        previous_viewport[2], previous_viewport[3]);
    henka_opengl_restore_texture_binding_state(&texture_state);
    if (environment_cube != 0U) glDeleteTextures(1, &environment_cube);
    if (irradiance_cube != 0U) glDeleteTextures(1, &irradiance_cube);
    if (prefilter_cube != 0U) glDeleteTextures(1, &prefilter_cube);
    if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
    g_gl.BindVertexArray((GLuint)previous_vertex_array);
    g_gl.UseProgram((GLuint)previous_program);
    if (state->ibl_failure_reason[0] == '\0')
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason), "derived IBL allocation or render failed");
    return HENKA_ERROR_RENDERER;
}

static void henka_opengl_procedural_ibl_key(
    const henka_scene_environment_desc* environment,
    float out_key[50])
{
    const henka_vec3 sun = henka_scene_environment_evaluate_sun_direction(environment);
    const henka_vec3 moon = environment->moon.enabled ?
        henka_vec3_normalize(environment->moon.direction) : (henka_vec3){0.0f, -1.0f, 0.0f};
    const henka_vec3 sun_color = environment->sun.enabled ?
        environment->sun.color : (henka_vec3){0.0f, 0.0f, 0.0f};
    const henka_vec3 moon_color = environment->moon.enabled ?
        environment->moon.color : (henka_vec3){0.0f, 0.0f, 0.0f};
    /* Match the cloud shader's empty-interval predicate. Dormant authoring
     * parameters cannot change sky radiance and must not invalidate IBL. */
    const bool cloud_active = environment->clouds.enabled &&
        environment->clouds.coverage > 0.0f && environment->clouds.density > 0.0f &&
        environment->clouds.thickness >= 1.0f;
    const henka_scene_cloud_desc cloud = cloud_active ? environment->clouds :
        (henka_scene_cloud_desc){0};
    const float key[] = {
        environment->ground_color.x, environment->ground_color.y, environment->ground_color.z,
        environment->horizon_color.x, environment->horizon_color.y, environment->horizon_color.z,
        environment->zenith_color.x, environment->zenith_color.y, environment->zenith_color.z,
        environment->atmosphere.rayleigh_scattering, environment->atmosphere.mie_scattering,
        environment->atmosphere.density, environment->atmosphere.turbidity,
        environment->atmosphere.mie_anisotropy, environment->atmosphere.ozone_absorption,
        environment->atmosphere.atmosphere_height, environment->atmosphere.planet_radius,
        environment->atmosphere.ground_albedo.x, environment->atmosphere.ground_albedo.y,
        environment->atmosphere.ground_albedo.z, environment->atmosphere.horizon_intensity,
        sun.x, sun.y, sun.z, sun_color.x, sun_color.y, sun_color.z,
        environment->sun.enabled ? environment->sun.intensity : 0.0f,
        environment->sun.enabled ? environment->sun.angular_radius : 0.00465f,
        moon.x, moon.y, moon.z, moon_color.x, moon_color.y, moon_color.z,
        environment->moon.enabled ? environment->moon.intensity : 0.0f,
        environment->moon.enabled ? environment->moon.angular_radius : 0.0045f,
        environment->moon.enabled && environment->moon.intensity > 0.0f ? environment->moon_dark_fraction : 0.0f,
        environment->stars.enabled ? 1.0f : 0.0f,
        environment->stars.enabled ? environment->stars.intensity : 0.0f,
        environment->stars.enabled ? environment->stars.rotation : 0.0f,
        cloud_active ? 1.0f : 0.0f,
        cloud.coverage, cloud.density, cloud.base_height, cloud.thickness,
        cloud.horizontal_scale, cloud.offset.x, cloud.offset.y,
        cloud_active && environment->cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL ? 1.0f : 0.0f
    };
    _Static_assert(sizeof(key) == 50U * sizeof(float), "Procedural sky key size mismatch");
    memcpy(out_key, key, sizeof(key));
}

static bool henka_opengl_sync_procedural_ibl_resources(
    henka_opengl_renderer_state* state,
    const henka_scene* scene)
{
    float key[50];
    const Uint64 now = SDL_GetPerformanceCounter();
    const Uint64 frequency = SDL_GetPerformanceFrequency();
    const bool live_fallback = state->dynamic_ibl_ready || state->dynamic_ibl_failed;

    if (state->ibl_environment_cube != 0U && !state->ibl_source_procedural)
    {
        henka_opengl_delete_ibl_resources(state);
    }
    state->ibl_source_texture = NULL;
    state->ibl_source_revision = 0U;
    state->ibl_source_rotation = 0.0f;
    henka_opengl_procedural_ibl_key(&scene->environment, key);

    /* Reusing a prior candidate is safe only when every radiance input
     * matches. Never expose stale HDRI or stale procedural lighting. */
    if (state->ibl_source_procedural && state->ibl_environment_cube != 0U &&
        memcmp(state->ibl_procedural_source_key, key, sizeof(key)) == 0)
    {
        state->ibl_ready = true;
        state->ibl_procedural_pending = false;
        state->ibl_procedural_failed = false;
        state->ibl_failure_reason[0] = '\0';
        return false;
    }
    state->ibl_ready = false;
    if (state->ibl_procedural_failed &&
        memcmp(state->ibl_procedural_failed_key, key, sizeof(key)) == 0)
    {
        return true;
    }
    if (!state->ibl_procedural_pending ||
        memcmp(state->ibl_procedural_pending_key, key, sizeof(key)) != 0)
    {
        state->ibl_procedural_failed = false;
        state->ibl_procedural_pending = true;
        state->ibl_procedural_pending_since = now;
        memcpy(state->ibl_procedural_pending_key, key, sizeof(key));
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
            "procedural IBL waiting for stable sky");
        return true; /* Publish bounded live lighting while the static sky settles. */
    }
    /* Retain the complete bounded live cube during the debounce. The
     * stable key still graduates to full convolution after the debounce. */
    if (frequency == 0U || now < state->ibl_procedural_pending_since ||
        (double)(now - state->ibl_procedural_pending_since) / (double)frequency < 0.25)
    {
        return live_fallback;
    }
    state->ibl_failure_reason[0] = '\0';
    state->ibl_procedural_pending = false;
    if (henka_opengl_build_ibl_resources(state, scene) != HENKA_SUCCESS)
    {
        state->ibl_procedural_failed = true;
        memcpy(state->ibl_procedural_failed_key, key, sizeof(key));
        if (state->ibl_failure_reason[0] == '\0')
            (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
                "procedural IBL derivation failed");
        return true;
    }
    state->ibl_source_procedural = true;
    memcpy(state->ibl_procedural_source_key, key, sizeof(key));
    state->ibl_failure_reason[0] = '\0';
    return false;
}

/* This path updates a complete, small radiance cube and cosine-convolved
 * diffuse cube from the same scene snapshot, with no CPU readback. It is
 * intentionally not the paused sky's high-resolution GGX/BRDF derivation. */
static void henka_opengl_sync_dynamic_ibl(
    henka_opengl_renderer_state* state,
    const henka_scene* scene)
{
    static const henka_vec3 directions[6] = {
        {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}};
    static const henka_vec3 ups[6] = {
        {0,-1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}, {0,-1,0}, {0,-1,0}};
    float key[50];
    GLuint radiance = 0U;
    GLuint irradiance = 0U;
    GLuint framebuffer = 0U;
    GLint draw_fbo, read_fbo, program, vao, viewport[4];
    GLboolean scissor, depth, cull, blend, color_mask[4];
    henka_opengl_texture_binding_state texture_state;
    bool success = false;
    const bool had_live_ibl = state->dynamic_ibl_ready;
    const Uint64 now = SDL_GetPerformanceCounter();
    const Uint64 frequency = SDL_GetPerformanceFrequency();
    const henka_mat4 projection = henka_mat4_perspective(
        3.14159265359f * 0.5f, 1.0f, 0.1f, 10.0f);

    if (state->dynamic_ibl_failed)
        return;
    henka_opengl_procedural_ibl_key(&scene->environment, key);
    if (state->dynamic_ibl_ready &&
        memcmp(state->dynamic_ibl_key, key, sizeof(key)) == 0)
        return;
    /* Time-of-day and clouds can change every frame. Keep the last complete
     * lighting result available while coalescing those changes to 4 Hz. */
    if (state->dynamic_ibl_ready && frequency != 0U &&
        now >= state->dynamic_ibl_last_update_counter &&
        (double)(now - state->dynamic_ibl_last_update_counter) / (double)frequency <
            HENKA_DYNAMIC_IBL_REFRESH_INTERVAL_SECONDS)
    {
        return;
    }
    state->dynamic_ibl_ready = false;

    if (state->environment_program == 0U || state->ibl_irradiance_program == 0U ||
        state->dynamic_ibl_updates == UINT64_MAX)
    {
        henka_opengl_delete_dynamic_ibl(state);
        state->dynamic_ibl_failed = true;
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
            "live sky IBL unavailable; analytical fallback");
        return;
    }
    /* Attempt once per live lifecycle. A failed material allocation may be
     * retried by a new static bake or after leaving/reentering live mode, not
     * every 250 ms refresh of the same live resources. */
    const henka_result brdf_result = state->ibl_brdf_lut != 0U ? HENKA_SUCCESS :
        had_live_ibl ? HENKA_ERROR_RENDERER : henka_opengl_ensure_ibl_brdf_lut(state);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw_fbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read_fbo);
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, color_mask);
    scissor = glIsEnabled(GL_SCISSOR_TEST);
    depth = glIsEnabled(GL_DEPTH_TEST);
    cull = glIsEnabled(GL_CULL_FACE);
    blend = glIsEnabled(GL_BLEND);
    henka_opengl_capture_texture_binding_state(&texture_state);
    g_gl.ActiveTexture(GL_TEXTURE0);

    if (state->dynamic_ibl_radiance == 0U)
    {
        g_gl.GenFramebuffers(1, &framebuffer);
        if (framebuffer == 0U ||
            !henka_opengl_allocate_ibl_cube(&radiance, HENKA_DYNAMIC_IBL_RESOLUTION,
                HENKA_DYNAMIC_IBL_LEVELS) ||
            !henka_opengl_allocate_ibl_cube(&irradiance, HENKA_DYNAMIC_IBL_IRRADIANCE_RESOLUTION, 1))
            goto restore;
        state->dynamic_ibl_framebuffer = framebuffer;
        state->dynamic_ibl_radiance = radiance;
        state->dynamic_ibl_irradiance = irradiance;
        framebuffer = radiance = irradiance = 0U;
        henka_opengl_memory_add_category(state, &state->tracked_render_target_bytes,
            henka_opengl_dynamic_ibl_storage_bytes());
    }

    g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->dynamic_ibl_framebuffer);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    glViewport(0, 0, HENKA_DYNAMIC_IBL_RESOLUTION, HENKA_DYNAMIC_IBL_RESOLUTION);
    g_gl.BindVertexArray(state->tone_vertex_array);
    for (int face = 0; face < 6; ++face)
    {
        const henka_vec3 right = henka_vec3_normalize(henka_vec3_cross(directions[face], ups[face]));
        const henka_vec3 up = henka_vec3_cross(right, directions[face]);
        g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, state->dynamic_ibl_radiance, 0);
        if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            goto restore;
        henka_opengl_bind_environment_uniforms(state, scene, directions[face], right, up,
            (henka_vec2){1,1}, (henka_vec3){0,0,0}, 1.0f, false, false);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    /* Detach the source before sampling it. All six faces are current. */
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
        GL_TEXTURE_CUBE_MAP_POSITIVE_X, 0U, 0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, state->dynamic_ibl_radiance);
    g_gl.GenerateMipmap(GL_TEXTURE_CUBE_MAP);
    g_gl.UseProgram(state->ibl_irradiance_program);
    henka_set_uniform_int_owned(state->ibl_irradiance_program,
        &state->ibl_irradiance_shader_data, "environmentCube", 0);
    glViewport(0, 0, HENKA_DYNAMIC_IBL_IRRADIANCE_RESOLUTION, HENKA_DYNAMIC_IBL_IRRADIANCE_RESOLUTION);
    for (int face = 0; face < 6; ++face)
    {
        const henka_mat4 view_projection = henka_mat4_multiply(projection,
            henka_mat4_look_at((henka_vec3){0,0,0}, directions[face], ups[face]));
        g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, state->dynamic_ibl_irradiance, 0);
        if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
            goto restore;
        henka_set_uniform_mat4_owned(state->ibl_irradiance_program,
            &state->ibl_irradiance_shader_data, "viewProjection", view_projection);
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    success = glGetError() == GL_NO_ERROR;

restore:
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw_fbo);
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read_fbo);
    /* Draw/read selections belong to their framebuffer objects; restoring
     * a single draw buffer would collapse an existing MRT configuration. */
    g_gl.UseProgram((GLuint)program);
    g_gl.BindVertexArray((GLuint)vao);
    glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    glColorMask(color_mask[0], color_mask[1], color_mask[2], color_mask[3]);
    if (scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
    if (depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    henka_opengl_restore_texture_binding_state(&texture_state);
    if (radiance != 0U) glDeleteTextures(1, &radiance);
    if (irradiance != 0U) glDeleteTextures(1, &irradiance);
    if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
    if (!success)
    {
        henka_opengl_delete_dynamic_ibl(state);
        state->dynamic_ibl_failed = true;
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
            "live sky IBL failed; analytical fallback");
        return;
    }
    memcpy(state->dynamic_ibl_key, key, sizeof(key));
    state->dynamic_ibl_ready = true;
    state->dynamic_ibl_last_update_counter = SDL_GetPerformanceCounter();
    ++state->dynamic_ibl_updates;
    if (!state->ibl_procedural_failed && brdf_result == HENKA_SUCCESS)
        state->ibl_failure_reason[0] = '\0';
    else if (!state->ibl_procedural_failed)
        (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason),
            "Live IBL uses approximate BRDF fallback");
}

static void henka_opengl_sync_ibl_resources(
    henka_opengl_renderer_state* state,
    const henka_scene* scene)
{
    const henka_texture* source;
    uint64_t revision;
    float rotation;
    bool environment_uses_ibl;
    bool previous_ibl_ready;

    if (state == NULL || scene == NULL)
        return;
    if (scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL &&
        scene->environment.time_of_day_enabled)
    {
        if (state->ibl_environment_cube != 0U || state->ibl_procedural_pending ||
            state->ibl_procedural_failed || state->ibl_source_texture != NULL)
            henka_opengl_delete_ibl_resources(state);
        state->ibl_source_texture = NULL;
        state->ibl_source_revision = 0U;
        state->ibl_source_rotation = 0.0f;
        henka_opengl_sync_dynamic_ibl(state, scene);
        return;
    }
    if (scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL &&
        !scene->environment.time_of_day_enabled)
    {
        if (henka_opengl_sync_procedural_ibl_resources(state, scene))
            henka_opengl_sync_dynamic_ibl(state, scene);
        else
            henka_opengl_delete_dynamic_ibl(state);
        return;
    }
    henka_opengl_delete_dynamic_ibl(state);
    if (state->ibl_source_procedural || state->ibl_procedural_pending ||
        state->ibl_procedural_failed)
    {
        henka_opengl_delete_ibl_resources(state);
        state->ibl_source_texture = NULL;
        state->ibl_source_revision = 0U;
        state->ibl_source_rotation = 0.0f;
    }
    environment_uses_ibl =
        scene->environment.mode == HENKA_SCENE_ENVIRONMENT_HDRI;
    source = environment_uses_ibl ? scene->environment.hdr_texture : NULL;
    revision = source != NULL ? source->content_revision : 0U;
    rotation = scene->environment.hdr_rotation;
    if (!environment_uses_ibl)
    {
        if (state->ibl_ready || state->ibl_environment_cube != 0U)
            henka_opengl_delete_ibl_resources(state);
        state->ibl_source_texture = NULL;
        state->ibl_source_revision = 0U;
        state->ibl_source_rotation = 0.0f;
        (void)snprintf(
            state->ibl_failure_reason,
            sizeof(state->ibl_failure_reason),
            "%s environment uses analytical fallback",
            scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL ?
                "procedural" : "gradient");
        return;
    }
    if (source == NULL || source->backend_data == NULL)
    {
        if (state->ibl_ready || state->ibl_environment_cube != 0U)
            henka_opengl_delete_ibl_resources(state);
        state->ibl_source_texture = NULL;
        state->ibl_source_revision = 0U;
        state->ibl_source_rotation = 0.0f;
        state->ibl_failure_reason[0] = '\0';
        return;
    }
    if (state->ibl_source_texture == source && state->ibl_source_revision == revision &&
        state->ibl_source_rotation == rotation && state->ibl_ready)
    {
        state->ibl_failed_source_texture = NULL;
        state->ibl_failed_source_revision = 0U;
        state->ibl_failed_source_rotation = 0.0f;
        state->ibl_failure_reason[0] = '\0';
        return;
    }
    if (state->ibl_failed_source_texture == source &&
        state->ibl_failed_source_revision == revision &&
        state->ibl_failed_source_rotation == rotation &&
        state->ibl_failure_reason[0] != '\0')
        return;
    previous_ibl_ready = state->ibl_ready;
    state->ibl_failed_source_texture = NULL;
    state->ibl_failed_source_revision = 0U;
    state->ibl_failed_source_rotation = 0.0f;
    state->ibl_failure_reason[0] = '\0';
    if (henka_opengl_build_ibl_resources(state, scene) != HENKA_SUCCESS)
    {
        state->ibl_failed_source_texture = source;
        state->ibl_failed_source_revision = revision;
        state->ibl_failed_source_rotation = rotation;
        state->ibl_ready = previous_ibl_ready;
        if (state->ibl_failure_reason[0] == '\0')
            (void)snprintf(state->ibl_failure_reason, sizeof(state->ibl_failure_reason), "derived IBL target unavailable");
    }
    else
    {
        state->ibl_source_texture = source;
        state->ibl_source_revision = revision;
        state->ibl_source_rotation = rotation;
        state->ibl_failure_reason[0] = '\0';
    }
}

static void henka_opengl_delete_weather_target(henka_opengl_renderer_state* state,
    henka_opengl_weather_depth_target* target)
{
    if (target->texture != 0U) glDeleteTextures(1, &target->texture);
    if (target->framebuffer != 0U) g_gl.DeleteFramebuffers(1, &target->framebuffer);
    if (target->width > 0 && target->height > 0)
        henka_opengl_memory_remove_category(state, &state->tracked_render_target_bytes,
            (uint64_t)target->width * (uint64_t)target->height * 4U);
    *target = (henka_opengl_weather_depth_target){0};
}

static void henka_opengl_delete_shadow_target(henka_opengl_renderer_state* state)
{
    uint64_t target_bytes = 0U;

    if (state != NULL && state->shadow_resolution > 0)
    {
        target_bytes = (uint64_t)state->shadow_resolution *
            (uint64_t)state->shadow_resolution * 4U;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    if (state->shadow_depth_texture != 0U)
    {
        glDeleteTextures(1, &state->shadow_depth_texture);
    }
    if (state->shadow_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->shadow_framebuffer);
    }
    state->shadow_depth_texture = 0U;
    state->shadow_framebuffer = 0U;
    state->shadow_resolution = 0;
    state->shadow_framebuffer_complete = false;
}

static void henka_opengl_delete_local_shadow_target(henka_opengl_renderer_state* state)
{
    uint64_t target_bytes = 0U;

    if (state != NULL && state->local_shadow_resolution > 0)
    {
        target_bytes = (uint64_t)state->local_shadow_resolution *
            (uint64_t)state->local_shadow_resolution * 4U;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    if (state != NULL && state->local_shadow_depth_texture != 0U)
    {
        glDeleteTextures(1, &state->local_shadow_depth_texture);
    }
    if (state != NULL && state->local_shadow_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->local_shadow_framebuffer);
    }
    if (state != NULL)
    {
        state->local_shadow_depth_texture = 0U;
        state->local_shadow_framebuffer = 0U;
        state->local_shadow_resolution = 0;
        state->local_shadow_framebuffer_complete = false;
    }
}

static void henka_opengl_delete_cascade_shadow_target(henka_opengl_renderer_state* state)
{
    uint64_t target_bytes = 0U;

    if (state != NULL && state->cascade_shadow_resolution > 0)
    {
        target_bytes = (uint64_t)state->cascade_shadow_resolution *
            (uint64_t)state->cascade_shadow_resolution * 4U;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    if (state != NULL && state->cascade_shadow_depth_texture != 0U)
    {
        glDeleteTextures(1, &state->cascade_shadow_depth_texture);
    }
    if (state != NULL && state->cascade_shadow_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->cascade_shadow_framebuffer);
    }
    if (state != NULL)
    {
        state->cascade_shadow_depth_texture = 0U;
        state->cascade_shadow_framebuffer = 0U;
        state->cascade_shadow_resolution = 0;
        state->cascade_shadow_framebuffer_complete = false;
    }
}

static void henka_opengl_delete_point_shadow_target(henka_opengl_renderer_state* state)
{
    uint64_t target_bytes = 0U;

    if (state != NULL && state->point_shadow_resolution > 0)
    {
        target_bytes = (uint64_t)state->point_shadow_resolution *
            (uint64_t)state->point_shadow_resolution * 6U * 4U;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    if (state != NULL && state->point_shadow_depth_texture != 0U)
    {
        glDeleteTextures(1, &state->point_shadow_depth_texture);
    }
    if (state != NULL && state->point_shadow_framebuffer != 0U)
    {
        g_gl.DeleteFramebuffers(1, &state->point_shadow_framebuffer);
    }
    if (state != NULL)
    {
        state->point_shadow_depth_texture = 0U;
        state->point_shadow_framebuffer = 0U;
        state->point_shadow_resolution = 0;
        state->point_shadow_framebuffer_complete = false;
    }
}

static henka_result henka_opengl_create_hdr_target(
    henka_opengl_renderer_state* state,
    int width,
    int height)
{
    GLuint color_texture = 0U;
    GLuint motion_texture = 0U;
    GLuint reactive_texture = 0U;
    GLuint roughness_texture = 0U;
    GLuint depth_buffer = 0U;
    GLuint framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture = 0;
    henka_result texture_storage_result = HENKA_SUCCESS;
    henka_result operation_result;

    if (state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    state->hdr_requested_width = width;
    state->hdr_requested_height = height;
    if (width <= 0 || height <= 0 || width > 8192 || height > 8192)
    {
        (void)snprintf(
            state->hdr_failure_reason,
            sizeof(state->hdr_failure_reason),
            width > 8192 || height > 8192 ?
                "target size exceeds limit" : "invalid target size");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_opengl_discard_prior_texture_errors("HDR target texture storage");
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    g_gl.GenFramebuffers(1, &framebuffer);
    glGenTextures(1, &color_texture);
    glGenTextures(1, &motion_texture);
    glGenTextures(1, &depth_buffer);
    glGenTextures(1, &reactive_texture);
    glGenTextures(1, &roughness_texture);
    if (framebuffer == 0U || color_texture == 0U || motion_texture == 0U ||
        reactive_texture == 0U || roughness_texture == 0U || depth_buffer == 0U)
    {
        if (depth_buffer != 0U) glDeleteTextures(1, &depth_buffer);
        if (color_texture != 0U) glDeleteTextures(1, &color_texture);
        if (motion_texture != 0U) glDeleteTextures(1, &motion_texture);
        if (reactive_texture != 0U) glDeleteTextures(1, &reactive_texture);
        if (roughness_texture != 0U) glDeleteTextures(1, &roughness_texture);
        if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        (void)snprintf(state->hdr_failure_reason, sizeof(state->hdr_failure_reason), "GPU object allocation failed");
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, color_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_HALF_FLOAT, NULL);
    operation_result = henka_opengl_collect_texture_errors("HDR target texture storage");
    if (operation_result != HENKA_SUCCESS && texture_storage_result == HENKA_SUCCESS)
        texture_storage_result = operation_result;
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color_texture, 0);
    glBindTexture(GL_TEXTURE_2D, motion_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RG16F, width, height, 0, GL_RG, GL_HALF_FLOAT, NULL);
    operation_result = henka_opengl_collect_texture_errors("HDR target texture storage");
    if (operation_result != HENKA_SUCCESS && texture_storage_result == HENKA_SUCCESS)
        texture_storage_result = operation_result;
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, motion_texture, 0);
    glBindTexture(GL_TEXTURE_2D, reactive_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    operation_result = henka_opengl_collect_texture_errors("HDR target texture storage");
    if (operation_result != HENKA_SUCCESS && texture_storage_result == HENKA_SUCCESS)
        texture_storage_result = operation_result;
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT2, GL_TEXTURE_2D, reactive_texture, 0);
    glBindTexture(GL_TEXTURE_2D, roughness_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, width, height, 0, GL_RED, GL_UNSIGNED_BYTE, NULL);
    operation_result = henka_opengl_collect_texture_errors("HDR target texture storage");
    if (operation_result != HENKA_SUCCESS && texture_storage_result == HENKA_SUCCESS)
        texture_storage_result = operation_result;
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT3, GL_TEXTURE_2D, roughness_texture, 0);
    {
        static const GLenum draw_buffers[] = {
            GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2,
            GL_COLOR_ATTACHMENT3};
        if (g_gl.DrawBuffers != NULL)
            g_gl.DrawBuffers(4, draw_buffers);
    }
    glBindTexture(GL_TEXTURE_2D, depth_buffer);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    operation_result = henka_opengl_collect_texture_errors("HDR target texture storage");
    if (operation_result != HENKA_SUCCESS && texture_storage_result == HENKA_SUCCESS)
        texture_storage_result = operation_result;
    if (texture_storage_result != HENKA_SUCCESS)
    {
        (void)snprintf(state->hdr_failure_reason, sizeof(state->hdr_failure_reason), "HDR texture allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDeleteTextures(1, &depth_buffer);
        glDeleteTextures(1, &color_texture);
        glDeleteTextures(1, &motion_texture);
        glDeleteTextures(1, &reactive_texture);
        glDeleteTextures(1, &roughness_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return texture_storage_result;
    }
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_buffer, 0);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        (void)snprintf(state->hdr_failure_reason, sizeof(state->hdr_failure_reason), "incomplete HDR framebuffer");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDeleteTextures(1, &depth_buffer);
        glDeleteTextures(1, &color_texture);
        glDeleteTextures(1, &motion_texture);
        glDeleteTextures(1, &reactive_texture);
        glDeleteTextures(1, &roughness_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    henka_opengl_delete_hdr_target(state);
    state->hdr_framebuffer = framebuffer;
    state->hdr_color_texture = color_texture;
    state->hdr_motion_texture = motion_texture;
    state->hdr_reactive_texture = reactive_texture;
    state->hdr_roughness_texture = roughness_texture;
    state->hdr_depth_buffer = depth_buffer;
    state->hdr_width = width;
    state->hdr_height = height;
    state->hdr_generation = state->hdr_generation == UINT64_MAX ? 1U : state->hdr_generation + 1U;
    state->hdr_framebuffer_complete = true;
    state->hdr_failure_reason[0] = '\0';
    {
        uint64_t target_bytes = (uint64_t)width * (uint64_t)height * 22U;
        henka_opengl_memory_add_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    return HENKA_SUCCESS;
}

/* Shared depth-only raster allocation for lighting and weather. */
static henka_result henka_opengl_allocate_depth_raster(int width, int height,
    GLuint* out_framebuffer, GLuint* out_texture, char* reason, size_t reason_size)
{
    GLuint depth_texture = 0U;
    GLuint framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture = 0;
    GLint previous_draw_buffer = GL_BACK;
    GLint previous_read_buffer = GL_BACK;
    henka_result texture_storage_result = HENKA_SUCCESS;

    henka_opengl_discard_prior_texture_errors("depth raster texture storage");
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    g_gl.GenFramebuffers(1, &framebuffer);
    glGenTextures(1, &depth_texture);
    if (framebuffer == 0U || depth_texture == 0U)
    {
        if (depth_texture != 0U) glDeleteTextures(1, &depth_texture);
        if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
        (void)snprintf(reason, reason_size, "GPU object allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, depth_texture);
    /* The receiver shader performs its own PCF comparisons. Nearest depth
     * fetches keep those comparisons deterministic instead of interpolating
     * unrelated blocker depths before the comparison. */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    {
        const float border_color[] = {1.0f, 1.0f, 1.0f, 1.0f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border_color);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    texture_storage_result = henka_opengl_collect_texture_errors("depth raster texture storage");
    if (texture_storage_result != HENKA_SUCCESS)
    {
        (void)snprintf(reason, reason_size, "shadow texture allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return texture_storage_result;
    }
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        (void)snprintf(reason, reason_size, "incomplete shadow framebuffer");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    glDrawBuffer((GLenum)previous_draw_buffer);
    glReadBuffer((GLenum)previous_read_buffer);
    *out_framebuffer = framebuffer;
    *out_texture = depth_texture;
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_create_shadow_target(
    henka_opengl_renderer_state* state, int resolution)
{
    GLuint framebuffer=0U, depth_texture=0U;
    if (state == NULL || resolution <= 0) return HENKA_ERROR_INVALID_ARGUMENT;
    if (resolution > 4096)
    {
        (void)snprintf(state->shadow_failure_reason, sizeof(state->shadow_failure_reason), "shadow resolution exceeds limit");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_result result=henka_opengl_allocate_depth_raster(resolution,resolution,
        &framebuffer,&depth_texture,state->shadow_failure_reason,sizeof(state->shadow_failure_reason));
    if (result != HENKA_SUCCESS) return result;
    henka_opengl_delete_shadow_target(state);
    state->shadow_framebuffer = framebuffer;
    state->shadow_depth_texture = depth_texture;
    state->shadow_resolution = resolution;
    state->shadow_generation = state->shadow_generation == UINT64_MAX ? 1U : state->shadow_generation + 1U;
    state->shadow_framebuffer_complete = true;
    state->shadow_failure_reason[0] = '\0';
    {
        uint64_t target_bytes = (uint64_t)resolution * (uint64_t)resolution * 4U;
        henka_opengl_memory_add_category(
            state,
            &state->tracked_render_target_bytes,
            target_bytes);
    }
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_create_local_shadow_target(
    henka_opengl_renderer_state* state,
    int resolution)
{
    GLuint depth_texture = 0U;
    GLuint framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture = 0;
    GLint previous_draw_buffer = 0;
    GLint previous_read_buffer = 0;
    henka_result texture_storage_result = HENKA_SUCCESS;

    if (state == NULL || resolution <= 0 || resolution > 2048)
    {
        if (state != NULL)
        {
            (void)snprintf(state->local_shadow_failure_reason,
                sizeof(state->local_shadow_failure_reason),
                "local shadow resolution exceeds limit");
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_opengl_discard_prior_texture_errors("local shadow texture storage");
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    g_gl.GenFramebuffers(1, &framebuffer);
    glGenTextures(1, &depth_texture);
    if (framebuffer == 0U || depth_texture == 0U)
    {
        if (depth_texture != 0U) glDeleteTextures(1, &depth_texture);
        if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
        (void)snprintf(state->local_shadow_failure_reason,
            sizeof(state->local_shadow_failure_reason),
            "local shadow GPU allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, depth_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    {
        const float border_color[] = {1.0f, 1.0f, 1.0f, 1.0f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border_color);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, resolution, resolution, 0,
        GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    texture_storage_result = henka_opengl_collect_texture_errors("local shadow texture storage");
    if (texture_storage_result != HENKA_SUCCESS)
    {
        (void)snprintf(state->local_shadow_failure_reason, sizeof(state->local_shadow_failure_reason), "local shadow texture allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return texture_storage_result;
    }
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        (void)snprintf(state->local_shadow_failure_reason,
            sizeof(state->local_shadow_failure_reason),
            "incomplete local shadow framebuffer");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    glDrawBuffer((GLenum)previous_draw_buffer);
    glReadBuffer((GLenum)previous_read_buffer);
    henka_opengl_delete_local_shadow_target(state);
    state->local_shadow_framebuffer = framebuffer;
    state->local_shadow_depth_texture = depth_texture;
    state->local_shadow_resolution = resolution;
    state->local_shadow_generation = state->local_shadow_generation == UINT64_MAX ?
        1U : state->local_shadow_generation + 1U;
    state->local_shadow_framebuffer_complete = true;
    state->local_shadow_failure_reason[0] = '\0';
    henka_opengl_memory_add_category(
        state,
        &state->tracked_render_target_bytes,
        (uint64_t)resolution * (uint64_t)resolution * 4U);
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_create_cascade_shadow_target(
    henka_opengl_renderer_state* state,
    int resolution)
{
    GLuint depth_texture = 0U;
    GLuint framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture = 0;
    GLint previous_draw_buffer = 0;
    GLint previous_read_buffer = 0;
    henka_result texture_storage_result = HENKA_SUCCESS;

    if (state == NULL || resolution <= 0 || resolution > 4096)
    {
        if (state != NULL)
        {
            (void)snprintf(state->cascade_shadow_failure_reason,
                sizeof(state->cascade_shadow_failure_reason),
                "cascade shadow resolution exceeds limit");
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_opengl_discard_prior_texture_errors("cascade shadow texture storage");
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture);
    glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    g_gl.GenFramebuffers(1, &framebuffer);
    glGenTextures(1, &depth_texture);
    if (framebuffer == 0U || depth_texture == 0U)
    {
        if (depth_texture != 0U) glDeleteTextures(1, &depth_texture);
        if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
        (void)snprintf(state->cascade_shadow_failure_reason,
            sizeof(state->cascade_shadow_failure_reason),
            "cascade shadow GPU allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glBindTexture(GL_TEXTURE_2D, depth_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    {
        const float border_color[] = {1.0f, 1.0f, 1.0f, 1.0f};
        glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border_color);
    }
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, resolution, resolution, 0,
        GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
    texture_storage_result = henka_opengl_collect_texture_errors("cascade shadow texture storage");
    if (texture_storage_result != HENKA_SUCCESS)
    {
        (void)snprintf(state->cascade_shadow_failure_reason, sizeof(state->cascade_shadow_failure_reason), "cascade shadow texture allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return texture_storage_result;
    }
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth_texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        (void)snprintf(state->cascade_shadow_failure_reason,
            sizeof(state->cascade_shadow_failure_reason),
            "incomplete cascade shadow framebuffer");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        g_gl.ActiveTexture((GLenum)previous_active_texture);
        glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    glBindTexture(GL_TEXTURE_2D, (GLuint)previous_texture);
    glDrawBuffer((GLenum)previous_draw_buffer);
    glReadBuffer((GLenum)previous_read_buffer);
    henka_opengl_delete_cascade_shadow_target(state);
    state->cascade_shadow_framebuffer = framebuffer;
    state->cascade_shadow_depth_texture = depth_texture;
    state->cascade_shadow_resolution = resolution;
    state->cascade_shadow_generation = state->cascade_shadow_generation == UINT64_MAX ?
        1U : state->cascade_shadow_generation + 1U;
    state->cascade_shadow_framebuffer_complete = true;
    state->cascade_shadow_failure_reason[0] = '\0';
    henka_opengl_memory_add_category(
        state,
        &state->tracked_render_target_bytes,
        (uint64_t)resolution * (uint64_t)resolution * 4U);
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_create_point_shadow_target(
    henka_opengl_renderer_state* state,
    int resolution)
{
    GLuint depth_texture = 0U;
    GLuint framebuffer = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_draw_buffer = GL_BACK;
    GLint previous_read_buffer = GL_BACK;
    henka_opengl_texture_binding_state texture_state;
    henka_result texture_storage_result = HENKA_SUCCESS;
    henka_result operation_result;

    if (state == NULL || resolution <= 0 || resolution > 1024)
    {
        if (state != NULL)
        {
            (void)snprintf(state->point_shadow_failure_reason,
                sizeof(state->point_shadow_failure_reason),
                "point shadow resolution exceeds limit");
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_opengl_discard_prior_texture_errors("point shadow texture storage");
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    henka_opengl_capture_texture_binding_state(&texture_state);
    glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    g_gl.ActiveTexture(GL_TEXTURE0);
    g_gl.GenFramebuffers(1, &framebuffer);
    glGenTextures(1, &depth_texture);
    if (framebuffer == 0U || depth_texture == 0U)
    {
        if (depth_texture != 0U) glDeleteTextures(1, &depth_texture);
        if (framebuffer != 0U) g_gl.DeleteFramebuffers(1, &framebuffer);
        (void)snprintf(state->point_shadow_failure_reason,
            sizeof(state->point_shadow_failure_reason),
            "point shadow GPU allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        henka_opengl_restore_texture_binding_state(&texture_state);
        return HENKA_ERROR_RENDERER;
    }
    glBindTexture(GL_TEXTURE_CUBE_MAP, depth_texture);
    for (int face = 0; face < 6; ++face)
    {
        glTexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + face, 0, GL_DEPTH_COMPONENT24,
            resolution, resolution, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
        operation_result = henka_opengl_collect_texture_errors("point shadow texture storage");
        if (operation_result != HENKA_SUCCESS && texture_storage_result == HENKA_SUCCESS)
            texture_storage_result = operation_result;
    }
    if (texture_storage_result != HENKA_SUCCESS)
    {
        (void)snprintf(state->point_shadow_failure_reason, sizeof(state->point_shadow_failure_reason), "point shadow texture allocation failed");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        henka_opengl_restore_texture_binding_state(&texture_state);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return texture_storage_result;
    }
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
        GL_TEXTURE_CUBE_MAP_POSITIVE_X, depth_texture, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    {
        (void)snprintf(state->point_shadow_failure_reason,
            sizeof(state->point_shadow_failure_reason),
            "incomplete point shadow framebuffer");
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
        glDrawBuffer((GLenum)previous_draw_buffer);
        glReadBuffer((GLenum)previous_read_buffer);
        henka_opengl_restore_texture_binding_state(&texture_state);
        glDeleteTextures(1, &depth_texture);
        g_gl.DeleteFramebuffers(1, &framebuffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    glDrawBuffer((GLenum)previous_draw_buffer);
    glReadBuffer((GLenum)previous_read_buffer);
    henka_opengl_restore_texture_binding_state(&texture_state);
    henka_opengl_delete_point_shadow_target(state);
    state->point_shadow_framebuffer = framebuffer;
    state->point_shadow_depth_texture = depth_texture;
    state->point_shadow_resolution = resolution;
    state->point_shadow_generation = state->point_shadow_generation == UINT64_MAX ?
        1U : state->point_shadow_generation + 1U;
    state->point_shadow_framebuffer_complete = true;
    state->point_shadow_failure_reason[0] = '\0';
    henka_opengl_memory_add_category(
        state,
        &state->tracked_render_target_bytes,
        (uint64_t)resolution * (uint64_t)resolution * 6U * 4U);
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_create_render_programs(
    henka_opengl_renderer_state* state)
{
    static const char* tone_uniforms[] = {"hdrTexture", "bloomTexture", "historyTexture", "historyDepthTexture", "motionTexture", "reactiveTexture", "depthTexture", "roughnessTexture", "projection", "exposure", "useBloom", "bloomStrength", "useTemporalHistory", "useMotionVectors", "useReactiveMask", "useAmbientOcclusion", "aoRadius", "aoThickness", "aoFalloff", "aoBias", "aoIntensity", "useScreenSpaceIndirect", "ssgiRadius", "ssgiThickness", "ssgiIntensity", "ssgiMaxRadiance", "ssrThickness", "ssrMaxDistance", "ssrEdgeFade", "temporalBlend", "sharpenStrength", "useRenderedGrade", "useScreenSpaceReflections", "weatherPresentationOnly", "precipitationProjection", "precipitationStrength", "precipitationCamera", "precipitationRight", "precipitationUp", "precipitationForward", "precipitationRainOffset", "precipitationRainSlope", "precipitationRainRadiance", "precipitationSnowOffset", "rainShelterTexture", "snowShelterTexture", "rainShelterMatrix", "snowShelterMatrix", "precipitationSamplePlanes"};
    static const char* bloom_extract_uniforms[] = {"hdrTexture", "threshold"};
    static const char* bloom_blur_uniforms[] = {"sourceTexture", "direction"};
    static const char* ibl_conversion_uniforms[] = {"equirectangularTexture", "rotation", "viewProjection"};
    static const char* ibl_cube_uniforms[] = {"environmentCube", "viewProjection"};
    static const char* ibl_prefilter_uniforms[] = {"environmentCube", "roughness", "sourceResolution", "sourceMipMaxLod", "viewProjection"};
    static const char* ibl_brdf_uniforms[] = {"brdfScale"};
    static const char* environment_uniforms[] =
        {"groundColor", "horizonColor", "zenithColor", "intensity",
         "environmentTexture", "useEnvironmentTexture", "environmentRotation",
         "environmentCube", "useIBLCube", "environmentMode", "sunDirection",
         "sunColor", "sunIntensity", "atmosphereParameters", "atmosphereOptics", "atmosphereGroundAlbedo",
         "horizonIntensity", "sunAngularRadius", "moonDirection", "moonColor",
         "moonIntensity", "moonDiscIntensity", "moonLitFraction", "moonAngularRadius", "starsEnabled", "starsIntensity",
         "starsRotation", "skyForward", "skyRight", "skyUp", "skyRayScale",
         "cloudShape", "cloudMotion", "cloudOrigin", "environmentCurvedClouds"};
    static const char* shadow_uniforms[] =
        {"model", "lightMatrix", "baseColor", "baseColorTexture", "baseColorUvSet", "useTexture", "useVertexColor", "alphaMode", "alphaCutoff", "pointLightPosition", "pointLightFarPlane", "pointShadowPass"};
    static const char* tone_vertex =
        "#version 330 core\n"
        "out vec2 uv;\n"
        "void main(){ vec2 p = vec2((gl_VertexID << 1) & 2, gl_VertexID & 2); uv = p; gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0); }\n";
    static const char* const tone_fragment[] = {
        "#version 330 core\n",
        "in vec2 uv; uniform sampler2D hdrTexture; uniform sampler2D bloomTexture; uniform sampler2D historyTexture; uniform sampler2D historyDepthTexture; uniform sampler2D motionTexture; uniform sampler2D reactiveTexture; uniform sampler2D depthTexture; uniform sampler2D roughnessTexture; uniform mat4 projection; uniform float exposure; uniform bool useBloom; uniform float bloomStrength; uniform bool useTemporalHistory; uniform bool useMotionVectors; uniform bool useReactiveMask; uniform bool useAmbientOcclusion; uniform float aoRadius; uniform float aoThickness; uniform float aoFalloff; uniform float aoBias; uniform float aoIntensity; uniform float ssrThickness; uniform float ssrMaxDistance; uniform float ssrRoughness; uniform float ssrEdgeFade; uniform float temporalBlend; uniform float sharpenStrength; uniform bool useRenderedGrade; uniform bool useScreenSpaceReflections; out vec4 outColor;\n",
        "uniform bool weatherPresentationOnly; uniform mat4 precipitationProjection; uniform vec4 precipitationStrength; uniform vec3 precipitationCamera; uniform vec3 precipitationRight; uniform vec3 precipitationUp; uniform vec3 precipitationForward; uniform vec3 precipitationRainOffset; uniform vec2 precipitationRainSlope; uniform vec3 precipitationRainRadiance; uniform vec3 precipitationSnowOffset; uniform sampler2D rainShelterTexture; uniform sampler2D snowShelterTexture; uniform mat4 rainShelterMatrix; uniform mat4 snowShelterMatrix; uniform vec3 precipitationSamplePlanes;\n",
        "float materialRoughnessAt(vec2 at){ return clamp(texture(roughnessTexture, at).r, 0.045, 1.0); }\n",
        "#define ssrRoughness materialRoughnessAt(at)\n",
        "uniform bool useScreenSpaceIndirect; uniform float ssgiRadius; uniform float ssgiThickness; uniform float ssgiIntensity; uniform float ssgiMaxRadiance;",
        "vec3 aces(vec3 x){ return clamp((x*(2.51*x+0.03))/(x*(2.43*x+0.59)+0.14),0.0,1.0); }\n",
        "vec3 presentColor(vec3 hdr){ return pow(aces(max(hdr * exp2(exposure), vec3(0.0))), vec3(1.0/2.2)); }\n",
        "vec3 clampHistory(vec3 history, vec2 at, vec2 texel){ vec3 lower=vec3(1e6); vec3 upper=vec3(-1e6); for(int y=-1;y<=1;++y){ for(int x=-1;x<=1;++x){ vec2 sampleUv=clamp(at+vec2(x,y)*texel,vec2(0.001),vec2(0.999)); vec3 sampleColor=presentColor(texture(hdrTexture,sampleUv).rgb); lower=min(lower,sampleColor); upper=max(upper,sampleColor); } } return clamp(history,lower,upper); }\n",
        "float depthNeighborhoodConfidence(vec2 at, vec2 texel, float depth){ float lower=1.0; float upper=0.0; for(int y=-1;y<=1;++y){ for(int x=-1;x<=1;++x){ float sampleDepth=texture(depthTexture,clamp(at+vec2(x,y)*texel,vec2(0.001),vec2(0.999))).r; lower=min(lower,sampleDepth); upper=max(upper,sampleDepth); } } float tolerance=0.012+0.04*max(abs(depth-0.5),0.0); return depth >= lower-tolerance && depth <= upper+tolerance ? 1.0 : 0.0; }\n",
        "vec3 viewPositionWithProjection(mat4 p, vec2 at, float depth){ vec4 view=inverse(p)*vec4(at*2.0-1.0,depth*2.0-1.0,1.0); return view.xyz/max(view.w,0.0001); }\n",
        "vec3 viewPosition(vec2 at, float depth){ return viewPositionWithProjection(projection, at, depth); }\n",
        "float normalAwareOcclusion(vec2 at, vec2 texel, float depth){ if(depth>=0.9999) return 0.0; vec3 position=viewPosition(at,depth); vec2 xUv=clamp(at+vec2(texel.x,0.0),vec2(0.001),vec2(0.999)); vec2 yUv=clamp(at+vec2(0.0,texel.y),vec2(0.001),vec2(0.999)); vec3 px=viewPosition(xUv,texture(depthTexture,xUv).r); vec3 py=viewPosition(yUv,texture(depthTexture,yUv).r); vec3 normal=normalize(cross(py-position,px-position)); const vec2 directions[4]=vec2[4](vec2(1.0,0.0),vec2(0.0,1.0),vec2(0.7071,0.7071),vec2(-0.7071,0.7071)); float occluded=0.0; for(int directionIndex=0;directionIndex<4;++directionIndex){ float directionOcclusion=0.0; for(int side=0;side<2;++side){ vec2 direction=directions[directionIndex]*(side==0?1.0:-1.0); float horizon=0.0; for(int step=1;step<=4;++step){ vec2 sampleUv=clamp(at+direction*texel*(2.0*float(step)),vec2(0.001),vec2(0.999)); float sampleDepth=texture(depthTexture,sampleUv).r; if(sampleDepth>=0.9999||sampleDepth>depth-aoBias) continue; vec3 delta=viewPosition(sampleUv,sampleDepth)-position; float distanceToSample=length(delta); float thicknessWeight=1.0-clamp(abs(delta.z)/max(aoThickness,0.001),0.0,1.0); float radiusWeight=pow(1.0-clamp(distanceToSample/max(aoRadius,0.001),0.0,1.0),max(aoFalloff,0.1)); float horizonAngle=max(dot(normal,normalize(delta)),0.0); horizon=max(horizon,horizonAngle*thicknessWeight*radiusWeight); } directionOcclusion+=horizon; } occluded+=directionOcclusion*0.5; } float rawOcclusion=clamp(occluded*0.25*clamp(aoIntensity,0.0,2.0),0.0,1.0); float depthAgreement=0.0; const vec2 denoiseDirections[4]=vec2[4](vec2(1.0,0.0),vec2(-1.0,0.0),vec2(0.0,1.0),vec2(0.0,-1.0)); for(int denoiseIndex=0;denoiseIndex<4;++denoiseIndex){ float neighbourDepth=texture(depthTexture,clamp(at+denoiseDirections[denoiseIndex]*texel*1.5,vec2(0.001),vec2(0.999))).r; depthAgreement+=1.0-clamp(abs(neighbourDepth-depth)/0.04,0.0,1.0); } float edgeConfidence=depthAgreement*0.25; return rawOcclusion*mix(0.55,1.0,edgeConfidence); }\n",
        "float ssgiSourceFacing(vec2 at, vec2 texel, vec3 samplePosition, vec3 incomingDirection){ vec2 xUv=clamp(at+vec2(texel.x,0.0),vec2(0.002),vec2(0.998)); vec2 yUv=clamp(at+vec2(0.0,texel.y),vec2(0.002),vec2(0.998)); float xDepth=texture(depthTexture,xUv).r; float yDepth=texture(depthTexture,yUv).r; if(xDepth>=0.9999||yDepth>=0.9999) return 0.0; vec3 xPosition=viewPosition(xUv,xDepth); vec3 yPosition=viewPosition(yUv,yDepth); vec3 sourceNormal=normalize(cross(yPosition-samplePosition,xPosition-samplePosition)); float sourceCosine=max(dot(sourceNormal,-incomingDirection),0.0); return smoothstep(0.05,0.65,sourceCosine); }\n",
        "vec3 screenIndirectDiffuse(vec2 at, vec2 texel, float depth, vec3 currentHdr){ if(depth>=0.9999) return vec3(0.0); vec3 position=viewPosition(at,depth); vec2 xUv=clamp(at+vec2(texel.x,0.0),vec2(0.001),vec2(0.999)); vec2 nxUv=clamp(at-vec2(texel.x,0.0),vec2(0.001),vec2(0.999)); vec2 yUv=clamp(at+vec2(0.0,texel.y),vec2(0.001),vec2(0.999)); vec2 nyUv=clamp(at-vec2(0.0,texel.y),vec2(0.001),vec2(0.999)); float xDepth=texture(depthTexture,xUv).r; float nxDepth=texture(depthTexture,nxUv).r; float yDepth=texture(depthTexture,yUv).r; float nyDepth=texture(depthTexture,nyUv).r; if(xDepth>=0.9999||nxDepth>=0.9999||yDepth>=0.9999||nyDepth>=0.9999) return vec3(0.0); vec2 x2Uv=clamp(at+vec2(texel.x*2.0,0.0),vec2(0.001),vec2(0.999)); vec2 nx2Uv=clamp(at-vec2(texel.x*2.0,0.0),vec2(0.001),vec2(0.999)); vec2 y2Uv=clamp(at+vec2(0.0,texel.y*2.0),vec2(0.001),vec2(0.999)); vec2 ny2Uv=clamp(at-vec2(0.0,texel.y*2.0),vec2(0.001),vec2(0.999)); float x2Depth=texture(depthTexture,x2Uv).r; float nx2Depth=texture(depthTexture,nx2Uv).r; float y2Depth=texture(depthTexture,y2Uv).r; float ny2Depth=texture(depthTexture,ny2Uv).r; float receiverDepthDelta=max(max(max(abs(xDepth-depth),abs(nxDepth-depth)),max(abs(yDepth-depth),abs(nyDepth-depth))),max(max(abs(x2Depth-depth),abs(nx2Depth-depth)),max(abs(y2Depth-depth),abs(ny2Depth-depth)))); float receiverEdgeConfidence=1.0-clamp(receiverDepthDelta/0.025,0.0,1.0); receiverEdgeConfidence*=receiverEdgeConfidence; if(receiverEdgeConfidence<=0.05) return vec3(0.0); vec3 px=viewPosition(xUv,xDepth); vec3 nx=viewPosition(nxUv,nxDepth); vec3 py=viewPosition(yUv,yDepth); vec3 ny=viewPosition(nyUv,nyDepth); vec3 normal=normalize(cross(py-ny,px-nx)); const vec2 directions[8]=vec2[8](vec2(1.0,0.0),vec2(-1.0,0.0),vec2(0.0,1.0),vec2(0.0,-1.0),vec2(0.7071,0.7071),vec2(-0.7071,0.7071),vec2(0.7071,-0.7071),vec2(-0.7071,-0.7071)); vec3 indirect=vec3(0.0); float totalWeight=0.0; for(int directionIndex=0;directionIndex<8;++directionIndex){ for(int step=1;step<=2;++step){ float pixelDistance=3.0+6.0*float(step); vec2 sampleUv=clamp(at+directions[directionIndex]*texel*pixelDistance,vec2(0.002),vec2(0.998)); float sampleDepth=texture(depthTexture,sampleUv).r; if(sampleDepth>=0.9999) continue; vec3 samplePosition=viewPosition(sampleUv,sampleDepth); vec3 delta=samplePosition-position; float distanceToSample=length(delta); if(distanceToSample<=0.001||distanceToSample>max(ssgiRadius,0.01)) continue; vec3 incomingDirection=delta/distanceToSample; float receiverCosine=max(dot(normal,incomingDirection),0.0); if(receiverCosine<=0.0001) continue; float thicknessWeight=1.0-clamp(abs(delta.z)/max(ssgiThickness,0.001),0.0,1.0); float distanceWeight=1.0-clamp(distanceToSample/max(ssgiRadius,0.01),0.0,1.0); float sourceFacing=ssgiSourceFacing(sampleUv,texel,samplePosition,incomingDirection); float weight=receiverCosine*thicknessWeight*distanceWeight*sourceFacing; vec3 sampleHdr=texture(hdrTexture,sampleUv).rgb*0.40; sampleHdr+=texture(hdrTexture,clamp(sampleUv+vec2(texel.x,0.0)*1.5,vec2(0.002),vec2(0.998))).rgb*0.15; sampleHdr+=texture(hdrTexture,clamp(sampleUv-vec2(texel.x,0.0)*1.5,vec2(0.002),vec2(0.998))).rgb*0.15; sampleHdr+=texture(hdrTexture,clamp(sampleUv+vec2(0.0,texel.y)*1.5,vec2(0.002),vec2(0.998))).rgb*0.15; sampleHdr+=texture(hdrTexture,clamp(sampleUv-vec2(0.0,texel.y)*1.5,vec2(0.002),vec2(0.998))).rgb*0.15; sampleHdr=clamp(sampleHdr,vec3(0.0),vec3(max(ssgiMaxRadiance,0.0))); indirect+=sampleHdr*weight; totalWeight+=weight; } } if(totalWeight<=0.0001) return vec3(0.0); vec3 bounced=indirect/totalWeight; float currentLuma=dot(max(currentHdr,vec3(0.0)),vec3(0.2126,0.7152,0.0722)); float limiter=1.0/(1.0+currentLuma*0.1); return bounced*clamp(ssgiIntensity,0.0,1.0)*limiter*receiverEdgeConfidence; }",
        "\n",
        "float schlickFresnel(float cosine){ return 0.04 + 0.96 * pow(1.0 - clamp(cosine,0.0,1.0),5.0); }\n",
        "bool screenReflectionSurface(vec2 at, vec2 texel, float depth, out vec3 position, out vec3 normal){ if(depth>=0.9999) return false; vec2 xUv=clamp(at+vec2(texel.x,0.0),vec2(0.002),vec2(0.998)); vec2 nxUv=clamp(at-vec2(texel.x,0.0),vec2(0.002),vec2(0.998)); vec2 yUv=clamp(at+vec2(0.0,texel.y),vec2(0.002),vec2(0.998)); vec2 nyUv=clamp(at-vec2(0.0,texel.y),vec2(0.002),vec2(0.998)); float xDepth=texture(depthTexture,xUv).r; float nxDepth=texture(depthTexture,nxUv).r; float yDepth=texture(depthTexture,yUv).r; float nyDepth=texture(depthTexture,nyUv).r; if(xDepth>=0.9999||nxDepth>=0.9999||yDepth>=0.9999||nyDepth>=0.9999) return false; position=viewPosition(at,depth); vec3 px=viewPosition(xUv,xDepth); vec3 nx=viewPosition(nxUv,nxDepth); vec3 py=viewPosition(yUv,yDepth); vec3 ny=viewPosition(nyUv,nyDepth); vec3 candidate=cross(py-ny,px-nx); float candidateLengthSquared=dot(candidate,candidate); if(candidateLengthSquared<=0.0001) return false; normal=candidate*inversesqrt(candidateLengthSquared); if(dot(normal,-position)<0.0) normal=-normal; return true; }\n",
        "vec3 filteredScreenReflection(vec2 at, vec2 texel, float roughness){ vec2 radius=texel*(1.0+clamp(roughness,0.0,1.0)*3.0); vec3 color=texture(hdrTexture,at).rgb*0.40; color+=texture(hdrTexture,clamp(at+vec2(radius.x,0.0),vec2(0.002),vec2(0.998))).rgb*0.15; color+=texture(hdrTexture,clamp(at-vec2(radius.x,0.0),vec2(0.002),vec2(0.998))).rgb*0.15; color+=texture(hdrTexture,clamp(at+vec2(0.0,radius.y),vec2(0.002),vec2(0.998))).rgb*0.15; color+=texture(hdrTexture,clamp(at-vec2(0.0,radius.y),vec2(0.002),vec2(0.998))).rgb*0.15; return color; }\n",
        "vec3 screenReflection(vec2 at, vec2 texel, float depth, vec3 base){ vec3 position; vec3 normal; if(!screenReflectionSurface(at,texel,depth,position,normal)) return base; float materialRoughness=clamp(texture(roughnessTexture,at).r,0.045,1.0); if(materialRoughness>0.55) return base; vec3 direction=normalize(reflect(normalize(position),normal)); vec3 reflected=base; float confidence=0.0; float hitDistance=0.0; float maxDistance=clamp(ssrMaxDistance,0.25,32.0); for(int step=1;step<=16;++step){ float distanceAlongRay=maxDistance*(float(step)/16.0); vec3 rayPosition=position+direction*distanceAlongRay; vec4 clip=projection*vec4(rayPosition,1.0); if(clip.w<=0.0) break; vec2 sampleUv=clip.xy/clip.w*0.5+0.5; if(sampleUv.x<0.002||sampleUv.x>0.998||sampleUv.y<0.002||sampleUv.y>0.998) break; float sceneDepth=texture(depthTexture,sampleUv).r; if(sceneDepth>=0.9999) continue; vec3 scenePosition=viewPosition(sampleUv,sceneDepth); float depthDelta=abs(scenePosition.z-rayPosition.z); if(depthDelta<=max(ssrThickness,0.001)){ vec3 hitPosition; vec3 hitNormal; if(!screenReflectionSurface(sampleUv,texel,sceneDepth,hitPosition,hitNormal) || dot(hitNormal,-direction)<=0.05) continue; reflected=filteredScreenReflection(sampleUv,texel,materialRoughness); hitDistance=distanceAlongRay; float edgeDistance=min(min(sampleUv.x,1.0-sampleUv.x),min(sampleUv.y,1.0-sampleUv.y)); float edgeConfidence=clamp(edgeDistance/max(ssrEdgeFade,0.001),0.0,1.0); float roughnessConfidence=(1.0-materialRoughness)*(1.0-materialRoughness); confidence=0.45*edgeConfidence*roughnessConfidence*(1.0-clamp(hitDistance/maxDistance,0.0,1.0)*0.5); break; } } return mix(base,reflected,clamp(confidence,0.0,0.45)); }\n",
        "vec3 screenReflectionRefined(vec2 at, vec2 texel, float depth, vec3 base){ vec3 position; vec3 normal; if(!screenReflectionSurface(at,texel,depth,position,normal)) return base; float materialRoughness=clamp(texture(roughnessTexture,at).r,0.045,1.0); if(materialRoughness>0.55) return base; vec3 direction=normalize(reflect(normalize(position),normal)); vec3 reflected=base; float confidence=0.0; float hitDistance=0.0; float maxDistance=clamp(ssrMaxDistance,0.25,32.0); float previousDistance=0.0; bool previousValid=false; for(int step=1;step<=16;++step){ float distanceAlongRay=maxDistance*(float(step)/16.0); vec3 rayPosition=position+direction*distanceAlongRay; vec4 clip=projection*vec4(rayPosition,1.0); if(clip.w<=0.0) break; vec2 sampleUv=clip.xy/clip.w*0.5+0.5; if(sampleUv.x<0.002||sampleUv.x>0.998||sampleUv.y<0.002||sampleUv.y>0.998) break; float sceneDepth=texture(depthTexture,sampleUv).r; if(sceneDepth>=0.9999){ previousValid=false; continue; } vec3 scenePosition=viewPosition(sampleUv,sceneDepth); float thickness=max(ssrThickness,0.001); float depthDelta=scenePosition.z-rayPosition.z; if(depthDelta>=0.0 && depthDelta<=thickness){ vec2 bestUv=sampleUv; float bestDelta=depthDelta; float bestDistance=distanceAlongRay; float low=previousValid?previousDistance:max(0.0,distanceAlongRay-maxDistance/16.0); float high=distanceAlongRay; for(int refine=0;refine<4;++refine){ float refinedDistance=(low+high)*0.5; vec3 refinedPosition=position+direction*refinedDistance; vec4 refinedClip=projection*vec4(refinedPosition,1.0); if(refinedClip.w<=0.0){ low=refinedDistance; continue; } vec2 refinedUv=refinedClip.xy/refinedClip.w*0.5+0.5; if(refinedUv.x<0.002||refinedUv.x>0.998||refinedUv.y<0.002||refinedUv.y>0.998){ low=refinedDistance; continue; } float refinedDepth=texture(depthTexture,refinedUv).r; if(refinedDepth>=0.9999){ low=refinedDistance; continue; } float refinedDelta=abs(viewPosition(refinedUv,refinedDepth).z-refinedPosition.z); if(refinedDelta<bestDelta){ bestDelta=refinedDelta; bestUv=refinedUv; bestDistance=refinedDistance; } if(refinedDelta<=thickness) high=refinedDistance; else low=refinedDistance; } float bestDepth=texture(depthTexture,bestUv).r; vec3 hitPosition; vec3 hitNormal; if(!screenReflectionSurface(bestUv,texel,bestDepth,hitPosition,hitNormal) || dot(hitNormal,-direction)<=0.05){ previousValid=false; continue; } reflected=filteredScreenReflection(bestUv,texel,materialRoughness); hitDistance=bestDistance; float edgeDistance=min(min(bestUv.x,1.0-bestUv.x),min(bestUv.y,1.0-bestUv.y)); float edgeConfidence=clamp(edgeDistance/max(ssrEdgeFade,0.001),0.0,1.0); float roughnessConfidence=(1.0-materialRoughness)*(1.0-materialRoughness); float fresnelConfidence=schlickFresnel(max(dot(normal,normalize(-position)),0.0)); confidence=0.45*edgeConfidence*roughnessConfidence*fresnelConfidence*(1.0-clamp(hitDistance/maxDistance,0.0,1.0)*0.5); break; } previousDistance=distanceAlongRay; previousValid=depthDelta<0.0; } return mix(base,reflected,clamp(confidence,0.0,0.45)); }\n",
        "#define screenReflection screenReflectionRefined\n",
        "vec3 presentationSurfaceRadiance(vec3 hdrColor, vec2 at, vec2 texel, float currentDepth){ if (useScreenSpaceIndirect) hdrColor += screenIndirectDiffuse(at, texel, currentDepth, hdrColor); if (useBloom) hdrColor += texture(bloomTexture, at).rgb * max(bloomStrength, 0.0); if (useScreenSpaceReflections) hdrColor = screenReflection(at, texel, currentDepth, hdrColor); if (useAmbientOcclusion) hdrColor *= mix(1.0, 0.92, normalAwareOcclusion(at, texel, currentDepth)); return hdrColor; }\n",
        "float precipitationHash(ivec3 cell)\n",
        "{\n",
        "    uvec3 p = uvec3(cell & ivec3(255));\n",
        "    uint h = p.x * 1597334677u ^ p.y * 3812015801u ^ p.z * 2798796415u;\n",
        "    h ^= h >> 16u;\n",
        "    h *= 2246822519u;\n",
        "    h ^= h >> 13u;\n",
        "    return float(h & 65535u) / 65535.0;\n",
        "}\n",
        "float precipitationParticle(vec3 world, vec3 offset, float amount, bool snow, vec2 worldPixel)\n",
        "{\n",
        "    // Rain samples represent narrow moving drops, not decimeter-wide translucent blobs.\n",
        "    // An anisotropic 0.125 x 0.25 x 0.125 m rain cell retains natural density and motion in world units.\n",
        "    vec3 q = mod(world - offset, 256.0) * (snow ? vec3(1.0) : vec3(8.0,4.0,8.0));\n",
        "    // Shear each vertical cell around its center before hashing the lateral cell.\n",
        "    // Neighboring-cell crossings retain one drop identity; the periodic hash\n",
        "    // remains exact at world/phase wraps. Gravity and wind use the same\n",
        "    // velocity as phase advection and shelter projection. Snow is unchanged.\n",
        "    if (!snow) q.xz += 2.0 * precipitationRainSlope * (fract(q.y) - 0.5);\n",
        "    ivec3 cell = ivec3(floor(q));\n",
        "    if (precipitationHash(cell) >= amount) return 0.0;\n",
        "    vec3 center = vec3(\n",
        "        0.2 + 0.6 * precipitationHash(cell + ivec3(17,0,0)),\n",
        "        0.5,\n",
        "        0.2 + 0.6 * precipitationHash(cell + ivec3(0,0,37)));\n",
        "    vec3 local = fract(q) - center;\n",
        "    // A rain plane integrates the drop through its cell depth: measure the\n",
        "    // lateral projected distance, not a zero-thickness radial slice. This\n",
        "    // avoids rain disappearing when all planes align with cell boundaries.\n",
        "    vec2 rightXZ = precipitationRight.xz;\n",
        "    float rightLength = length(rightXZ);\n",
        "    vec2 lateral = rightLength > 0.000001 ? rightXZ / rightLength : vec2(1.0,0.0);\n",
        "    float radial = snow ? length(local.xz) : abs(dot(local.xz, lateral));\n",
        "    float width = snow ? 0.12 : 0.045;\n",
        "    float halfHeight = snow ? 0.13 : 0.30;\n",
        "    // Stabilize subpixel rain coverage without broadening the world-space drop.\n",
        "    float footprint = snow ? 0.0 : clamp(length(worldPixel) * 4.0, 0.0001, 0.25);\n",
        "    float coverage = snow ? 1.0 : min(1.0, width / footprint);\n",
        "    return coverage * (1.0 - smoothstep(max(0.0, width * 0.5 - footprint), width + footprint, radial)) *\n",
        "        (1.0 - smoothstep(halfHeight * 0.65, halfHeight, abs(local.y)));\n",
        "}\n",
        "float precipitationFlash(float phase, float strength)\n",
        "{\n",
        "    // One gradual pulse per 16 seconds. Never a repeated strobe.\n",
        "    return clamp(strength, 0.0, 1.0) *\n",
        "        smoothstep(4.0, 4.30, phase) * (1.0 - smoothstep(4.30, 5.20, phase));\n",
        "}\n",
        "float precipitationExposure(vec3 world, mat4 shelterMatrix, sampler2D shelterDepth)\n",
        "{\n",
        "    vec3 samplePoint = (shelterMatrix * vec4(world, 1.0)).xyz * 0.5 + 0.5;\n",
        "    return samplePoint.z <= texture(shelterDepth, samplePoint.xy).r + 0.000001 ? 1.0 : 0.0;\n",
        "}\n",
        "struct PrecipitationCoverage { float rain; float snow; vec3 farPoint; };\n",
        "PrecipitationCoverage precipitationCoverage(vec2 at, float depth)\n",
        "{\n",
        "    if (max(max(precipitationStrength.x, precipitationStrength.y), precipitationStrength.z) <= 0.0)\n",
        "        return PrecipitationCoverage(0.0, 0.0, vec3(0.0));\n",
        "    // Weather has stable screen rays; only the opaque surface is temporally jittered.\n",
        "    vec3 nearPoint = viewPositionWithProjection(precipitationProjection, at, 0.0);\n",
        "    vec3 farPoint = viewPositionWithProjection(precipitationProjection, at, 1.0);\n",
        "    float span = max(nearPoint.z - farPoint.z, 0.0001);\n",
        "    float sceneDistance = depth >= 0.9999 ? -farPoint.z : -viewPosition(at, depth).z;\n",
        "    float rain = 0.0;\n",
        "    float snow = 0.0;\n",
        "    for (int layer = 0; layer < 3; ++layer)\n",
        "    {\n",
        "        float distance = precipitationSamplePlanes[layer];\n",
        "        vec3 point = mix(nearPoint, farPoint, clamp((nearPoint.z + distance) / span, 0.0, 1.0));\n",
        "        vec3 relative = precipitationRight * point.x + precipitationUp * point.y - precipitationForward * point.z;\n",
        "        vec3 world = mod(precipitationCamera, 256.0) + relative;\n",
        "        // Derivatives precede per-fragment depth and random-cell rejection.\n",
        "        vec2 worldPixel = fwidth(world.xz + precipitationRainSlope * world.y);\n",
        "        if (distance <= -nearPoint.z || distance >= -farPoint.z || distance >= sceneDistance)\n",
        "            continue;\n",
        "        vec3 shelterPoint = precipitationCamera + relative;\n",
        "        float weight = 1.0 - float(layer) * 0.2;\n",
        "        if (precipitationStrength.x > 0.0) {\n",
        "            float particle = precipitationParticle(world, precipitationRainOffset, precipitationStrength.x, false, worldPixel);\n",
        "            if (particle > 0.0) rain = max(rain, particle * weight * precipitationExposure(shelterPoint, rainShelterMatrix, rainShelterTexture)); }\n",
        "        if (precipitationStrength.y > 0.0) {\n",
        "            float particle = precipitationParticle(world, precipitationSnowOffset, precipitationStrength.y, true, worldPixel);\n",
        "            if (particle > 0.0) snow = max(snow, particle * weight * precipitationExposure(shelterPoint, snowShelterMatrix, snowShelterTexture)); }\n",
        "    }\n",
        "    return PrecipitationCoverage(rain, snow, farPoint);\n",
        "}\n",
        "vec3 precipitationComposite(vec3 color, vec3 sceneRadiance, float depth, PrecipitationCoverage coverage)\n",
        "{\n",
        "    if (max(max(precipitationStrength.x, precipitationStrength.y), precipitationStrength.z) <= 0.0) return color;\n",
        "    float rain = coverage.rain; float snow = coverage.snow; vec3 farPoint = coverage.farPoint;\n",
        "    // Water is not emissive. Estimate a scattered-light lobe from\n",
        "    // scene incident radiance and nearby reflected HDR radiance. Use\n",
        "    // the same exposure/grade as geometry instead of fixed LDR glow.\n",
        "    if (rain > 0.0) {\n",
        "        vec3 rainColor = presentColor(precipitationRainRadiance + 0.18 * max(sceneRadiance, vec3(0.0)));\n",
        "        if (useRenderedGrade) rainColor = clamp(pow(max(rainColor, vec3(0.0)), vec3(0.92)) * vec3(1.02, 1.0, 0.98), vec3(0.0), vec3(1.0));\n",
        "        color = mix(color, rainColor, 0.24 * rain);\n",
        "    }\n",
        "    color = mix(color, vec3(0.91, 0.94, 1.0), 0.70 * snow);\n",
        "    float flash = precipitationFlash(precipitationStrength.w, precipitationStrength.z);\n",
        "    if (flash > 0.0)\n",
        "    {\n",
        "        color = mix(color, vec3(0.76, 0.84, 1.0), 0.18 * flash);\n",
        "        if (depth >= 0.9999 && abs(projection[3][3]) < 0.5)\n",
        "        {\n",
        "            vec3 direction = normalize(precipitationRight * farPoint.x +\n",
        "                precipitationUp * farPoint.y - precipitationForward * farPoint.z);\n",
        "            float height = direction.y;\n",
        "            if (height > 0.06 && height < 0.75)\n",
        "            {\n",
        "                float angle = atan(direction.z, direction.x);\n",
        "                float segment = height * 14.0;\n",
        "                float offsetA = precipitationHash(ivec3(int(floor(segment)), 42, 19)) - 0.5;\n",
        "                float offsetB = precipitationHash(ivec3(int(floor(segment)) + 1, 42, 19)) - 0.5;\n",
        "                float center = 0.35 + mix(offsetA, offsetB, fract(segment)) * 0.12;\n",
        "                float delta = abs(atan(sin(angle - center), cos(angle - center)));\n",
        "                float bolt = (1.0 - smoothstep(0.004, 0.012, delta)) *\n",
        "                    smoothstep(0.06, 0.14, height) * (1.0 - smoothstep(0.65, 0.75, height));\n",
        "                color = mix(color, vec3(0.93, 0.97, 1.0), 0.75 * bolt * flash);\n",
        "            }\n",
        "        }\n",
        "    }\n",
        "    return clamp(color, vec3(0.0), vec3(1.0));\n",
        "}\n",
        "vec3 sharpen(vec2 at, vec2 texel, vec3 color, float strength){ vec3 crossNeighborhood = (presentColor(texture(hdrTexture, clamp(at+vec2(texel.x,0.0),vec2(0.001),vec2(0.999))).rgb) + presentColor(texture(hdrTexture, clamp(at-vec2(texel.x,0.0),vec2(0.001),vec2(0.999))).rgb) + presentColor(texture(hdrTexture, clamp(at+vec2(0.0,texel.y),vec2(0.001),vec2(0.999))).rgb) + presentColor(texture(hdrTexture, clamp(at-vec2(0.0,texel.y),vec2(0.001),vec2(0.999))).rgb)) * 0.25; return clamp(color + (color-crossNeighborhood)*clamp(strength,0.0,0.2),vec3(0.0),vec3(1.0)); }\n",
        "void main(){ vec3 hdrColor = texture(hdrTexture, uv).rgb; vec2 texel = 1.0 / vec2(textureSize(depthTexture, 0)); float currentDepth = texture(depthTexture, uv).r; PrecipitationCoverage coverage = precipitationCoverage(uv, currentDepth); if (!weatherPresentationOnly || coverage.rain > 0.0) hdrColor = presentationSurfaceRadiance(hdrColor, uv, texel, currentDepth); vec3 color; if (weatherPresentationOnly) { color = texture(historyTexture, uv).rgb; } else { color = presentColor(hdrColor); if (useRenderedGrade) color = clamp(pow(max(color, vec3(0.0)), vec3(0.92)) * vec3(1.02, 1.0, 0.98), vec3(0.0), vec3(1.0)); if (useTemporalHistory && currentDepth < 0.9999) { vec2 historyUv = uv; vec2 motion = useMotionVectors ? texture(motionTexture, uv).rg : vec2(0.0); if (useMotionVectors) historyUv = clamp(uv - motion, vec2(0.001), vec2(0.999)); float reprojectedDepth = texture(historyDepthTexture, historyUv).r; float depthTolerance = 0.012 + 0.04 * max(abs(currentDepth-0.5),0.0); float depthConfidence = reprojectedDepth < 0.9999 && abs(currentDepth - reprojectedDepth) <= depthTolerance ? depthNeighborhoodConfidence(historyUv, texel, reprojectedDepth) : 0.0; float reactive = useReactiveMask ? texture(reactiveTexture, uv).r : 0.0; float motionResponsiveness = useMotionVectors ? clamp(length(motion) * 12.0, 0.0, 0.75) : 0.0; float historyWeight = clamp(temporalBlend, 0.0, 0.25) * depthConfidence * (1.0-reactive) * (1.0-motionResponsiveness); vec3 historyColor = clampHistory(texture(historyTexture, historyUv).rgb, uv, 1.0 / vec2(textureSize(hdrTexture, 0))); color = mix(color, historyColor, historyWeight); } color = sharpen(uv, texel, color, useTemporalHistory ? sharpenStrength : 0.0); } color = precipitationComposite(color, hdrColor, currentDepth, coverage); outColor = vec4(color, 1.0); }\n"};
    static const char* bloom_extract_fragment =
        "#version 330 core\n"
        "in vec2 uv; uniform sampler2D hdrTexture; uniform float threshold; out vec4 outColor;\n"
        "void main(){ vec3 color = max(texture(hdrTexture, uv).rgb, vec3(0.0)); float brightness = max(max(color.r, color.g), color.b); outColor = vec4(brightness > threshold && brightness > 0.0 ? color * ((brightness - threshold) / brightness) : vec3(0.0), 1.0); }\n";
    static const char* bloom_blur_fragment =
        "#version 330 core\n"
        "in vec2 uv; uniform sampler2D sourceTexture; uniform vec2 direction; out vec4 outColor;\n"
        "void main(){ vec3 color = texture(sourceTexture, uv).rgb * 0.227027; color += texture(sourceTexture, uv + direction * 1.384615).rgb * 0.316216; color += texture(sourceTexture, uv - direction * 1.384615).rgb * 0.316216; color += texture(sourceTexture, uv + direction * 3.230769).rgb * 0.070270; color += texture(sourceTexture, uv - direction * 3.230769).rgb * 0.070270; outColor = vec4(color, 1.0); }\n";
    static const char* ibl_conversion_fragment =
        "#version 330 core\n"
        "in vec2 uv; uniform sampler2D equirectangularTexture; uniform float rotation; uniform mat4 viewProjection; out vec4 outColor; const float PI=3.14159265359;\n"
        "void main(){ vec2 ndc=uv*2.0-1.0; vec4 world=inverse(viewProjection)*vec4(ndc,1.0,1.0); vec3 direction=normalize(world.xyz/world.w); float longitude=atan(direction.z,direction.x)/(2.0*PI)+0.5+rotation/(2.0*PI); float latitude=acos(clamp(direction.y,-1.0,1.0))/PI; outColor=vec4(texture(equirectangularTexture,vec2(fract(longitude),latitude)).rgb,1.0); }\n";
    static const char* ibl_irradiance_fragment =
        "#version 330 core\n"
        "in vec2 uv; uniform samplerCube environmentCube; uniform mat4 viewProjection; out vec4 outColor;\n"
        "const float PI=3.14159265359;\n"
        "float radicalInverseVdc(uint bits){ bits=(bits<<16u)|(bits>>16u); bits=((bits&0x55555555u)<<1u)|((bits&0xAAAAAAAAu)>>1u); bits=((bits&0x33333333u)<<2u)|((bits&0xCCCCCCCCu)>>2u); bits=((bits&0x0F0F0F0Fu)<<4u)|((bits&0xF0F0F0F0u)>>4u); return float(bits)*2.3283064365386963e-10; }\n"
        "vec2 hammersley(uint i,uint count){ return vec2(float(i)/float(count),radicalInverseVdc(i)); }\n"
        "vec3 cosineSample(vec2 xi,vec3 n){ float phi=2.0*PI*xi.y; float sinTheta=sqrt(xi.x); float cosTheta=sqrt(max(1.0-xi.x,0.0)); vec3 up=abs(n.y)<0.95?vec3(0.0,1.0,0.0):vec3(1.0,0.0,0.0); vec3 t=normalize(cross(up,n)); vec3 b=cross(n,t); return normalize(t*cos(phi)*sinTheta+b*sin(phi)*sinTheta+n*cosTheta); }\n"
        "void main(){ vec2 ndc=uv*2.0-1.0; vec4 world=inverse(viewProjection)*vec4(ndc,1.0,1.0); vec3 n=normalize(world.xyz/world.w); vec3 color=vec3(0.0); const uint sampleCount=32u; for(uint i=0u;i<sampleCount;++i){ color+=textureLod(environmentCube,cosineSample(hammersley(i,sampleCount),n),0.0).rgb; } outColor=vec4(color*(PI/float(sampleCount)),1.0); }\n";
    static const char* ibl_prefilter_fragment =
        "#version 330 core\n"
        "in vec2 uv; uniform samplerCube environmentCube; uniform float roughness; uniform float sourceResolution; uniform float sourceMipMaxLod; uniform mat4 viewProjection; out vec4 outColor;\n"
        "const float PI=3.14159265359;\n"
        "float radicalInverseVdc(uint bits){ bits=(bits<<16u)|(bits>>16u); bits=((bits&0x55555555u)<<1u)|((bits&0xAAAAAAAAu)>>1u); bits=((bits&0x33333333u)<<2u)|((bits&0xCCCCCCCCu)>>2u); bits=((bits&0x0F0F0F0Fu)<<4u)|((bits&0xF0F0F0F0u)>>4u); return float(bits)*2.3283064365386963e-10; }\n"
        "vec2 hammersley(uint i,uint count){ return vec2(float(i)/float(count),radicalInverseVdc(i)); }\n"
        "vec3 importanceSampleGGX(vec2 xi,vec3 n,float alpha){ float phi=2.0*PI*xi.x; float cosTheta=sqrt((1.0-xi.y)/max(1.0+(alpha*alpha-1.0)*xi.y,0.0001)); float sinTheta=sqrt(max(1.0-cosTheta*cosTheta,0.0)); vec3 h=vec3(cos(phi)*sinTheta,sin(phi)*sinTheta,cosTheta); vec3 up=abs(n.y)<0.95?vec3(0.0,1.0,0.0):vec3(1.0,0.0,0.0); vec3 t=normalize(cross(up,n)); vec3 b=cross(n,t); return normalize(t*h.x+b*h.y+n*h.z); }\n"
        "float sourceMipLevel(vec3 n,vec3 h,float nDotH,float vDotH,float alpha,float boundedRoughness){ float distribution=alpha*alpha/max(PI*pow(nDotH*nDotH*(alpha*alpha-1.0)+1.0,2.0),0.0001); float pdf=max(distribution*nDotH/max(4.0*vDotH,0.0001),0.0001); float omegaS=1.0/(128.0*pdf); float omegaP=4.0*PI/(6.0*max(sourceResolution,1.0)*max(sourceResolution,1.0)); float mip=boundedRoughness<=0.001?0.0:0.5*log2(max(omegaS/omegaP,1.0)); return clamp(mip,0.0,max(sourceMipMaxLod,0.0)); }\n"
        "void main(){ vec2 ndc=uv*2.0-1.0; vec4 world=inverse(viewProjection)*vec4(ndc,1.0,1.0); vec3 n=normalize(world.xyz/world.w); vec3 v=n; float boundedRoughness=clamp(roughness,0.0,1.0); float alpha=max(boundedRoughness,0.001); vec3 color=vec3(0.0); float totalWeight=0.0; const uint sampleCount=128u; for(uint i=0u;i<sampleCount;++i){ vec3 h=importanceSampleGGX(hammersley(i,sampleCount),n,alpha); vec3 l=normalize(2.0*dot(v,h)*h-v); float nDotL=max(dot(n,l),0.0); float nDotH=max(dot(n,h),0.0); float vDotH=max(dot(v,h),0.0); if(nDotL>0.0){ float sourceMip=sourceMipLevel(n,h,nDotH,vDotH,alpha,boundedRoughness); color+=textureLod(environmentCube,l,sourceMip).rgb*nDotL; totalWeight+=nDotL; } } outColor=vec4(color/max(totalWeight,0.0001),1.0); }\n";
    static const char* ibl_brdf_fragment =
        "#version 330 core\n"
        "in vec2 uv; uniform float brdfScale; out vec4 outColor;\n"
        "const float PI=3.14159265359;\n"
        "float radicalInverseVdc(uint bits){ bits=(bits<<16u)|(bits>>16u); bits=((bits&0x55555555u)<<1u)|((bits&0xAAAAAAAAu)>>1u); bits=((bits&0x33333333u)<<2u)|((bits&0xCCCCCCCCu)>>2u); bits=((bits&0x0F0F0F0Fu)<<4u)|((bits&0xF0F0F0F0u)>>4u); return float(bits)*2.3283064365386963e-10; }\n"
        "vec2 hammersley(uint i,uint count){ return vec2(float(i)/float(count),radicalInverseVdc(i)); }\n"
        "vec3 importanceSampleGGX(vec2 xi,vec3 n,float alpha){ float phi=2.0*PI*xi.x; float cosTheta=sqrt((1.0-xi.y)/max(1.0+(alpha*alpha-1.0)*xi.y,0.0001)); float sinTheta=sqrt(max(1.0-cosTheta*cosTheta,0.0)); vec3 h=vec3(cos(phi)*sinTheta,sin(phi)*sinTheta,cosTheta); vec3 up=abs(n.y)<0.95?vec3(0.0,1.0,0.0):vec3(1.0,0.0,0.0); vec3 t=normalize(cross(up,n)); vec3 b=cross(n,t); return normalize(t*h.x+b*h.y+n*h.z); }\n"
        "float geometrySchlickGGX(float nDot,float alpha){ float k=(alpha+1.0)*(alpha+1.0)/8.0; return nDot/max(nDot*(1.0-k)+k,0.0001); }\n"
        "float geometrySmith(float nDotV,float nDotL,float alpha){ return geometrySchlickGGX(nDotV,alpha)*geometrySchlickGGX(nDotL,alpha); }\n"
        "vec2 integrateBrdf(float nDotV,float roughness){ vec3 v=vec3(sqrt(max(1.0-nDotV*nDotV,0.0)),0.0,nDotV); vec3 n=vec3(0.0,0.0,1.0); float alpha=max(roughness,0.001); float a=0.0; float b=0.0; const uint sampleCount=128u; for(uint i=0u;i<sampleCount;++i){ vec3 h=importanceSampleGGX(hammersley(i,sampleCount),n,alpha); vec3 l=normalize(2.0*dot(v,h)*h-v); float nDotL=max(l.z,0.0); float nDotH=max(h.z,0.0); float vDotH=max(dot(v,h),0.0); if(nDotL>0.0&&nDotH>0.0){ float visibility=geometrySmith(nDotV,nDotL,alpha)*vDotH/max(nDotH*nDotV,0.0001); float fresnel=pow(1.0-vDotH,5.0); a+=(1.0-fresnel)*visibility; b+=fresnel*visibility; } } return vec2(a,b)/float(sampleCount); }\n"
        "void main(){ float nDotV=clamp(uv.x,0.0,1.0); float roughness=clamp(1.0-uv.y,0.0,1.0); outColor=vec4(integrateBrdf(nDotV,roughness)*max(brdfScale,0.0),0.0,1.0); }\n";
    static const char* const environment_fragment[] = {
        "#version 330 core\n",
        "in vec2 uv; uniform vec4 cloudShape; uniform bool environmentCurvedClouds; uniform vec4 cloudMotion; uniform vec3 cloudOrigin; uniform vec3 groundColor; uniform vec3 horizonColor; uniform vec3 zenithColor; uniform float intensity; uniform sampler2D environmentTexture; uniform samplerCube environmentCube; uniform bool useEnvironmentTexture; uniform bool useIBLCube; uniform float environmentRotation; uniform int environmentMode; uniform vec3 sunDirection; uniform vec3 sunColor; uniform float sunIntensity; uniform vec4 atmosphereParameters; uniform vec4 atmosphereOptics; uniform vec3 atmosphereGroundAlbedo; uniform float horizonIntensity; uniform float sunAngularRadius; uniform vec3 moonDirection; uniform vec3 moonColor; uniform float moonIntensity; uniform float moonDiscIntensity; uniform float moonLitFraction; uniform float moonAngularRadius; uniform bool starsEnabled; uniform float starsIntensity; uniform float starsRotation; uniform vec3 skyForward; uniform vec3 skyRight; uniform vec3 skyUp; uniform vec2 skyRayScale; out vec4 outColor; const float PI=3.14159265359;\n",
        "float starHash(vec3 p){ return fract(sin(dot(p,vec3(127.1,311.7,74.7)))*43758.5453); }\n",
        "float evaluateStarRadiance(vec3 direction, vec3 sunVector, bool enabled, float intensity, float rotation)\n",
        "{\n",
        "    if (!enabled || intensity <= 0.0) return 0.0;\n",
        "    float up = clamp(direction.y, -1.0, 1.0);\n",
        "    float night = 1.0 - smoothstep(-0.10, 0.10, sunVector.y);\n",
        "    if (night <= 0.0 || up <= 0.0) return 0.0;\n",
        "    float a = mod(rotation, 2.0 * PI);\n",
        "    float c = cos(a), s = sin(a);\n",
        "    vec3 starCell = vec3(c * direction.x + s * direction.z, direction.y,\n",
        "        -s * direction.x + c * direction.z) * 96.0;\n",
        "    float star = step(0.9975, starHash(floor(starCell)));\n",
        "    return star * max(intensity, 0.0) * night * smoothstep(0.0, 0.08, up);\n",
        "}\n",
        "vec3 evaluateSkyAtmosphere(vec3 direction, vec3 gradient, vec3 sunVector,\n",
        "    vec4 parameters, vec4 optics, vec3 groundAlbedo, float horizonIntensity)\n",
        "{\n",
        "    float up = clamp(direction.y, -1.0, 1.0);\n",
        "    float viewElevation = max(up, 0.0);\n",
        "    float solarDay = smoothstep(-0.16, 0.10, sunVector.y);\n",
        "    float cosine = clamp(dot(direction, sunVector), -1.0, 1.0);\n",
        "    // Spherical shell path length divided by the zenith shell thickness.\n",
        "    // Rationalized form avoids catastrophic cancellation near the zenith.\n",
        "    float shellRatio = clamp(optics.z / max(optics.w, 0.000001), 0.000001, 10000.0);\n",
        "    float opticalMass = clamp((2.0 + shellRatio) /\n",
        "        (sqrt(viewElevation * viewElevation + shellRatio * (2.0 + shellRatio)) + viewElevation), 1.0, 16.0);\n",
        "    float density = clamp(parameters.z, 0.0, 8.0);\n",
        "    float rayleighDepth = parameters.x * density * opticalMass;\n",
        "    float mieDepth = parameters.y * density * (0.65 + 0.35 * parameters.w) * opticalMass;\n",
        "    // Competing extinction mechanisms share one interaction probability.\n",
        "    // The thin-path expansion avoids subtracting nearly equal floats.\n",
        "    float depthSum = rayleighDepth + mieDepth;\n",
        "    float opticalDepth = clamp(depthSum, 0.0, 32.0);\n",
        "    float interaction = opticalDepth < 0.001 ?\n",
        "        opticalDepth * (1.0 - 0.5 * opticalDepth) : 1.0 - exp(-opticalDepth);\n",
        "    float rayleighWeight = depthSum > 0.0 ? rayleighDepth / depthSum : 0.0;\n",
        "    float rayleigh = interaction * rayleighWeight;\n",
        "    float mie = interaction * (1.0 - rayleighWeight);\n",
        "    float rayleighPhase = 0.75 * (1.0 + cosine * cosine);\n",
        "    float g = clamp(optics.x, -0.99, 0.99);\n",
        "    float miePhase = clamp((1.0 - g * g) /\n",
        "        pow(max(1.0 + g * g - 2.0 * g * cosine, 0.001), 1.5), 0.0, 8.0);\n",
        "    float horizon = exp(-abs(up) * 5.0) * clamp(horizonIntensity, 0.0, 16.0);\n",
        "    vec3 ozone = exp(-clamp(optics.y * density * opticalMass * 0.05, 0.0, 8.0) *\n",
        "        vec3(0.35, 0.65, 0.10));\n",
        "    vec3 rayleighColor = vec3(0.24, 0.43, 0.95) * rayleigh * rayleighPhase;\n",
        "    vec3 mieColor = mix(vec3(1.0, 0.58, 0.30), vec3(1.0, 0.91, 0.78),\n",
        "        smoothstep(0.0, 0.45, sunVector.y)) * mie * miePhase * (0.04 + 0.12 * horizon);\n",
        "    float ambientDay = mix(0.18, 1.0, solarDay);\n",
        "    // Approximate higher scattering orders with a bounded isotropic closure.\n",
        "    // The interaction probability is zero in vacuum. Escape/absorption\n",
        "    // weights attenuate subsequent orders instead of summing unbounded energy.\n",
        "    vec3 meanScatter = mix(vec3(0.82, 0.70, 0.58), vec3(0.24, 0.43, 0.95), rayleighWeight);\n",
        "    float retention = 0.35 * interaction;\n",
        "    vec3 higherOrders = meanScatter * interaction * retention * (1.0 + retention);\n",
        "    vec3 sky = gradient * ambientDay + (rayleighColor + mieColor + higherOrders) * ozone * solarDay;\n",
        "    return max(mix(sky, groundAlbedo * ambientDay, max(-up, 0.0) * 0.65), vec3(0.0));\n",
        "}\n",
        "// Shared bounded cloud field; periodic in 256 lattice cells.\n",
        "float cloudHash(ivec3 cell)\n",
        "{\n",
        "    uvec3 p = uvec3(cell & ivec3(255));\n",
        "    uint h = (p.x * 1597334677u) ^ (p.y * 3812015801u) ^ (p.z * 2798796415u);\n",
        "    h ^= h >> 16u;\n",
        "    h *= 2246822519u;\n",
        "    h ^= h >> 13u;\n",
        "    return float(h & 65535u) / 65535.0;\n",
        "}\n",
        "float cloudNoise(vec3 p)\n",
        "{\n",
        "    ivec3 i = ivec3(floor(p));\n",
        "    vec3 f = fract(p);\n",
        "    f = f * f * (3.0 - 2.0 * f);\n",
        "    float a = mix(cloudHash(i), cloudHash(i + ivec3(1,0,0)), f.x);\n",
        "    float b = mix(cloudHash(i + ivec3(0,1,0)), cloudHash(i + ivec3(1,1,0)), f.x);\n",
        "    float c = mix(cloudHash(i + ivec3(0,0,1)), cloudHash(i + ivec3(1,0,1)), f.x);\n",
        "    float e = mix(cloudHash(i + ivec3(0,1,1)), cloudHash(i + ivec3(1,1,1)), f.x);\n",
        "    return mix(mix(a,b,f.y), mix(c,e,f.y), f.z);\n",
        "}\n",
        "float cloudDensityAt(vec3 p, vec4 shape, vec4 motion)\n",
        "{\n",
        "    float h = (p.y - shape.z) / max(shape.w, 1.0);\n",
        "    if (h <= 0.0 || h >= 1.0) return 0.0;\n",
        "    float scale = max(motion.x, 1.0);\n",
        "    vec2 q = mod(p.xz, scale * 256.0) / scale - motion.yz;\n",
        "    vec3 v = vec3(q.x, h * 2.0, q.y);\n",
        "    float coarse = 0.7 * cloudNoise(v);\n",
        "    // Conservative upper bound: avoid detail noise only for guaranteed empty space.\n",
        "    if (coarse + 0.3 < 1.0 - shape.x - 0.000001) return 0.0;\n",
        "    float n = coarse + 0.3 * cloudNoise(v * 4.0);\n",
        "    float envelope = smoothstep(0.0, 0.15, h) * (1.0 - smoothstep(0.7, 1.0, h));\n",
        "    return smoothstep(1.0 - shape.x, 1.2 - shape.x, n) * envelope * shape.y;\n",
        "}\n",
        "// Local-tangent spherical cloud shell, metres. dirY is the ray's unit vertical component.\n",
        "// Two intervals are sufficient after subtracting the inner sphere and clipping at the opaque ground.\n",
        "bool cloudSphereRoots(float radius, float height, float altitude, float dirY, out vec2 span)\n",
        "{\n",
        "    span = vec2(0.0);\n",
        "    float r = radius + altitude;\n",
        "    float b = r * dirY;\n",
        "    float c = (altitude - height) * (2.0 * radius + altitude + height);\n",
        "    float discriminant = b * b - c;\n",
        "    if (discriminant < 0.0) return false;\n",
        "    float root = sqrt(discriminant);\n",
        "    float q = -b - (b < 0.0 ? -root : root);\n",
        "    if (q == 0.0) return true;\n",
        "    float second = c / q;\n",
        "    span = vec2(min(q, second), max(q, second));\n",
        "    return true;\n",
        "}\n",
        "int cloudShellIntervals(float radius, float base, float top, float altitude, float dirY, out vec4 intervals)\n",
        "{\n",
        "    intervals = vec4(0.0);\n",
        "    vec4 values = vec4(radius, base, top, altitude);\n",
        "    if (any(isnan(values)) || any(isinf(values)) || isnan(dirY) || isinf(dirY) ||\n",
        "        !(radius > 0.0 && altitude >= 0.0 && base >= 0.0 && top > base && abs(dirY) <= 1.0)) return 0;\n",
        "    if (altitude == 0.0 && dirY < 0.0) return 0;\n",
        "    vec2 outer;\n",
        "    if (!cloudSphereRoots(radius, top, altitude, dirY, outer)) return 0;\n",
        "    outer.x = max(outer.x, 0.0);\n",
        "    vec2 ground;\n",
        "    if (cloudSphereRoots(radius, 0.0, altitude, dirY, ground) && ground.x > 0.0)\n",
        "        outer.y = min(outer.y, ground.x);\n",
        "    if (outer.y <= outer.x) return 0;\n",
        "    vec2 inner;\n",
        "    if (!cloudSphereRoots(radius, base, altitude, dirY, inner) || inner.y <= outer.x || inner.x >= outer.y)\n",
        "    {\n",
        "        intervals.xy = outer;\n",
        "        return 1;\n",
        "    }\n",
        "    int count = 0;\n",
        "    if (inner.x > outer.x)\n",
        "    {\n",
        "        intervals.xy = vec2(outer.x, min(inner.x, outer.y));\n",
        "        count = 1;\n",
        "    }\n",
        "    if (inner.y < outer.y)\n",
        "    {\n",
        "        vec2 second = vec2(max(inner.y, outer.x), outer.y);\n",
        "        if (count == 0) intervals.xy = second;\n",
        "        else intervals.zw = second;\n",
        "        count += 1;\n",
        "    }\n",
        "    return count;\n",
        "}\n",
        "float cloudShellAltitude(float radius, float altitude, float dirY, float distance)\n",
        "{\n",
        "    float r = radius + altitude;\n",
        "    float change = distance * (2.0 * r * dirY + distance);\n",
        "    return altitude + change / (sqrt(max(r * r + change, 0.0)) + r);\n",
        "}\n",
        "// Spherical shell in a local world tangent frame with the planet center at\n",
        "// (0,-radius,0). Keep the small altitude separate from the planetary radius.\n",
        "bool cloudShellLocalRay(float radius, vec3 origin, vec3 direction, out vec2 altitudeAndCosine)\n",
        "{\n",
        "    altitudeAndCosine = vec2(0.0);\n",
        "    if (isnan(radius) || isinf(radius) || radius <= 0.0 ||\n",
        "        any(isnan(origin)) || any(isinf(origin)) ||\n",
        "        any(isnan(direction)) || any(isinf(direction))) return false;\n",
        "    float vertical = radius + origin.y;\n",
        "    if (vertical <= 0.0) return false;\n",
        "    vec3 radial = vec3(origin.x, vertical, origin.z);\n",
        "    float r = length(radial);\n",
        "    float denominator = r + vertical;\n",
        "    if (isnan(r) || isinf(r) || denominator <= 0.0) return false;\n",
        "    float altitude = origin.y + dot(origin.xz, origin.xz) / denominator;\n",
        "    float directionLength = length(direction);\n",
        "    if (isnan(altitude) || isinf(altitude) || altitude < 0.0 ||\n",
        "        isnan(directionLength) || isinf(directionLength) || directionLength <= 0.0) return false;\n",
        "    float cosine = clamp(dot(radial / r, direction / directionLength), -1.0, 1.0);\n",
        "    altitudeAndCosine = vec2(altitude, cosine);\n",
        "    return true;\n",
        "}\n",
        "// Allocate the existing sampling budget between disjoint visible intervals.\n",
        "// A nonempty near or far interval always gets at least one sample.\n",
        "ivec2 cloudShellSampleCounts(vec4 intervals, int count, int budget)\n",
        "{\n",
        "    if (count <= 0 || budget <= 0) return ivec2(0);\n",
        "    if (count == 1) return ivec2(budget, 0);\n",
        "    float nearLength = intervals.y - intervals.x;\n",
        "    float farLength = intervals.w - intervals.z;\n",
        "    if (budget < 2 || nearLength <= 0.0 || farLength <= 0.0) return ivec2(0);\n",
        "    int nearCount = clamp(int(floor(float(budget) * nearLength / (nearLength + farLength) + 0.5)),\n",
        "        1, budget - 1);\n",
        "    return ivec2(nearCount, budget - nearCount);\n",
        "}\n",
        "\n",
        "vec2 cloudShellSample(vec4 intervals, ivec2 counts, int ordinal)\n",
        "{\n",
        "    if (ordinal < counts.x)\n",
        "    {\n",
        "        float stepLength = (intervals.y - intervals.x) / float(counts.x);\n",
        "        return vec2(intervals.x + (float(ordinal) + 0.5) * stepLength, stepLength);\n",
        "    }\n",
        "    float stepLength = (intervals.w - intervals.z) / float(counts.y);\n",
        "    return vec2(intervals.z + (float(ordinal - counts.x) + 0.5) * stepLength, stepLength);\n",
        "}\n",
        "\n",
        "// Candidate opt-in curved geometry path. Legacy planar sky and lighting are unchanged when disabled.\n",
        "bool cloudShellGroundBlocked(float radius, vec2 localRay)\n",
        "{\n",
        "    vec2 ground;\n",
        "    return (localRay.x == 0.0 && localRay.y < 0.0) ||\n",
        "        (cloudSphereRoots(radius, 0.0, localRay.x, localRay.y, ground) && ground.x > 0.0);\n",
        "}\n",
        "float cloudCurvedDensity(vec3 p, vec4 shape, vec4 motion, float radius)\n",
        "{\n",
        "    vec2 localRay;\n",
        "    if (!cloudShellLocalRay(radius, p, vec3(0.0, 1.0, 0.0), localRay)) return 0.0;\n",
        "    return cloudDensityAt(vec3(p.x, localRay.x, p.z), shape, motion);\n",
        "}\n",
        "float cloudTransmissionCurved(vec3 origin, vec3 ray, vec4 shape, vec4 motion)\n",
        "{\n",
        "    if (shape.x <= 0.0 || shape.y <= 0.0 || shape.w < 1.0) return 1.0;\n",
        "    float radius = atmosphereOptics.w * 1000.0;\n",
        "    vec2 localRay;\n",
        "    if (!cloudShellLocalRay(radius, origin, ray, localRay)) return 0.0;\n",
        "    if (cloudShellGroundBlocked(radius, localRay)) return 0.0;\n",
        "    vec4 intervals;\n",
        "    int count = cloudShellIntervals(radius, shape.z, shape.z + shape.w, localRay.x, localRay.y, intervals);\n",
        "    ivec2 counts = cloudShellSampleCounts(intervals, count, 3);\n",
        "    float tau = 0.0;\n",
        "    for (int i = 0; i < 3; ++i)\n",
        "    {\n",
        "        if (i >= counts.x + counts.y) break;\n",
        "        vec2 sampleInfo = cloudShellSample(intervals, counts, i);\n",
        "        tau += cloudCurvedDensity(origin + ray * sampleInfo.x, shape, motion, radius) * sampleInfo.y;\n",
        "    }\n",
        "    return exp(-clamp(tau / max(shape.w, 1.0), 0.0, 16.0));\n",
        "}\n",
        "float cloudCurvedExtinction()\n",
        "{\n",
        "    vec4 p = atmosphereParameters;\n",
        "    return (p.x + p.y * (0.65 + 0.35 * p.w)) * p.z /\n",
        "        max(atmosphereOptics.z * 1000.0, 1.0);\n",
        "}\n",
        "vec3 cloudCompositeCurved(vec3 sky, vec3 origin, vec3 ray, vec3 sun, vec3 solar,\n",
        "    vec3 moon, vec3 lunar, vec4 shape, vec4 motion, int steps)\n",
        "{\n",
        "    if (shape.x <= 0.0 || shape.y <= 0.0 || shape.w < 1.0) return sky;\n",
        "    float radius = atmosphereOptics.w * 1000.0;\n",
        "    vec2 localRay;\n",
        "    if (!cloudShellLocalRay(radius, origin, ray, localRay)) return sky;\n",
        "    vec4 intervals;\n",
        "    int count = cloudShellIntervals(radius, shape.z, shape.z + shape.w, localRay.x, localRay.y, intervals);\n",
        "    ivec2 counts = cloudShellSampleCounts(intervals, count, steps);\n",
        "    float trans = 1.0;\n",
        "    vec3 light = vec3(0.0);\n",
        "    vec3 ambient = vec3(0.045, 0.065, 0.10) *\n",
        "        mix(0.15, 1.0, smoothstep(-0.15, 0.15, sun.y));\n",
        "    float phase = 0.22 + 0.48 * pow(max(dot(ray, sun), 0.0), 8.0);\n",
        "    vec3 solarSource = solar * phase * smoothstep(0.0, 0.08, sun.y);\n",
        "    vec3 lunarSource = lunar * 0.18 * smoothstep(0.0, 0.08, moon.y);\n",
        "    bool sunActive = any(greaterThan(solarSource, vec3(0.0)));\n",
        "    bool moonActive = any(greaterThan(lunarSource, vec3(0.0)));\n",
        "    for (int i = 0; i < 12; ++i)\n",
        "    {\n",
        "        if (i >= counts.x + counts.y || trans < 0.002) break;\n",
        "        vec2 sampleInfo = cloudShellSample(intervals, counts, i);\n",
        "        vec3 p = origin + ray * sampleInfo.x;\n",
        "        float density = cloudCurvedDensity(p, shape, motion, radius);\n",
        "        float a = 1.0 - exp(-clamp(density * sampleInfo.y / max(shape.w, 1.0), 0.0, 16.0));\n",
        "        if (a > 0.0001)\n",
        "        {\n",
        "            vec3 source = ambient;\n",
        "            if (sunActive) source += solarSource * cloudTransmissionCurved(p, sun, shape, motion);\n",
        "            if (moonActive) source += lunarSource * cloudTransmissionCurved(p, moon, shape, motion);\n",
        "            light += trans * a * source;\n",
        "            trans *= 1.0 - a;\n",
        "        }\n",
        "    }\n",
        "    // Match the original cloud branch's atmospheric attenuation intent.\n",
        "    // The existing analytical extinction estimate is an approximation.\n",
        "    float visibility = exp(-min(cloudCurvedExtinction() * intervals.x, 32.0));\n",
        "    return max(mix(sky, sky * trans + light, visibility), vec3(0.0));\n",
        "}\n",
        "\n",
        "bool cloudInterval(vec3 origin, vec3 ray, vec4 shape, vec4 motion, out vec2 span)\n",
        "{\n",
        "    span = vec2(0.0);\n",
        "    if (shape.x <= 0.0 || shape.y <= 0.0 || shape.w < 1.0) return false;\n",
        "    float limit = max(motion.x, shape.w) * 8.0;\n",
        "    if (abs(ray.y) < 0.0001)\n",
        "    {\n",
        "        if (origin.y <= shape.z || origin.y >= shape.z + shape.w) return false;\n",
        "        span = vec2(0.0, limit);\n",
        "        return true;\n",
        "    }\n",
        "    float a = (shape.z - origin.y) / ray.y;\n",
        "    float b = (shape.z + shape.w - origin.y) / ray.y;\n",
        "    span = vec2(max(min(a,b), 0.0), max(a,b));\n",
        "    return span.y > span.x;\n",
        "}\n",
        "float cloudTransmission(vec3 origin, vec3 ray, vec4 shape, vec4 motion)\n",
        "{\n",
        "    if (environmentCurvedClouds) return cloudTransmissionCurved(origin, ray, shape, motion);\n",
        "    vec2 span;\n",
        "    if (ray.y <= 0.0 || !cloudInterval(origin, ray, shape, motion, span)) return 1.0;\n",
        "    float ds = (span.y - span.x) / 3.0;\n",
        "    float tau = 0.0;\n",
        "    for (int i = 0; i < 3; ++i)\n",
        "        tau += cloudDensityAt(origin + ray * (span.x + (float(i) + 0.5) * ds), shape, motion);\n",
        "    return exp(-clamp(tau * ds / max(shape.w, 1.0), 0.0, 16.0));\n",
        "}\n",
        "vec3 cloudComposite(vec3 sky, vec3 origin, vec3 ray, vec3 sun, vec3 solar,\n",
        "    vec3 moon, vec3 lunar, vec4 shape, vec4 motion, int steps)\n",
        "{\n",
        "    if (environmentCurvedClouds)\n",
        "        return cloudCompositeCurved(sky, origin, ray, sun, solar, moon, lunar, shape, motion, steps);\n",
        "    vec2 span;\n",
        "    if (!cloudInterval(origin, ray, shape, motion, span)) return sky;\n",
        "    float ds = (span.y - span.x) / float(steps);\n",
        "    float trans = 1.0;\n",
        "    vec3 light = vec3(0.0);\n",
        "    vec3 ambient = vec3(0.045, 0.065, 0.10) *\n",
        "        mix(0.15, 1.0, smoothstep(-0.15, 0.15, sun.y));\n",
        "    float phase = 0.22 + 0.48 * pow(max(dot(ray, sun), 0.0), 8.0);\n",
        "    vec3 solarSource = solar * phase * smoothstep(0.0, 0.08, sun.y);\n",
        "    vec3 lunarSource = lunar * 0.18 * smoothstep(0.0, 0.08, moon.y);\n",
        "    bool sunActive = any(greaterThan(solarSource, vec3(0.0)));\n",
        "    bool moonActive = any(greaterThan(lunarSource, vec3(0.0)));\n",
        "    for (int i = 0; i < 12; ++i)\n",
        "    {\n",
        "        if (i >= steps || trans < 0.002) break;\n",
        "        vec3 p = origin + ray * (span.x + (float(i) + 0.5) * ds);\n",
        "        float density = cloudDensityAt(p, shape, motion);\n",
        "        float a = 1.0 - exp(-clamp(density * ds / max(shape.w, 1.0), 0.0, 16.0));\n",
        "        if (a > 0.0001)\n",
        "        {\n",
        "            vec3 source = ambient;\n",
        "            if (sunActive) source += solarSource * cloudTransmission(p, sun, shape, motion);\n",
        "            if (moonActive) source += lunarSource * cloudTransmission(p, moon, shape, motion);\n",
        "            light += trans * a * source;\n",
        "            trans *= 1.0 - a;\n",
        "        }\n",
        "    }\n",
        "    return max(sky * trans + light, vec3(0.0));\n",
        "}\n",
        "float evaluateMoonDisc(vec3 ray, vec3 moon, vec3 sun, float radius, float fraction)\n",
        "{\n",
        "    float chord = 2.0 * sin(max(radius, 0.0001) * 0.5);\n",
        "    float disc = 1.0 - smoothstep(chord * 0.8, chord * 1.2, length(ray - moon));\n",
        "    if (fraction >= 1.0 || disc <= 0.0) return disc;\n",
        "    if (fraction <= 0.0) return 0.0;\n",
        "    vec3 tangent = sun - moon * dot(sun, moon);\n",
        "    if (dot(tangent, tangent) < 0.00000001)\n",
        "    {\n",
        "        vec3 axis = abs(moon.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(1.0, 0.0, 0.0);\n",
        "        tangent = axis - moon * dot(axis, moon);\n",
        "    }\n",
        "    tangent = normalize(tangent);\n",
        "    vec3 offset = ray - moon;\n",
        "    vec3 projected = offset - moon * dot(offset, moon);\n",
        "    vec3 p = projected / sin(max(radius, 0.0001));\n",
        "    float radial = dot(p, p);\n",
        "    float depth = sqrt(max(0.0, 1.0 - radial));\n",
        "    float cosine = 2.0 * fraction - 1.0;\n",
        "    float sine = sqrt(max(0.0, 1.0 - cosine * cosine));\n",
        "    float light = dot(p, tangent) * sine + depth * cosine;\n",
        "    return disc * step(0.0000001, light);\n",
        "}\n",
        "vec3 proceduralSky(vec3 direction, vec3 gradient){ float up=clamp(direction.y,-1.0,1.0); vec3 sunVector=normalize(-sunDirection); vec3 sky=evaluateSkyAtmosphere(direction,gradient,sunVector,atmosphereParameters,atmosphereOptics,atmosphereGroundAlbedo,horizonIntensity); float sunFacing=max(dot(direction,sunVector),0.0); float sunChord=2.0*sin(max(sunAngularRadius,0.0001)*0.5); float disc=1.0-smoothstep(sunChord*0.8,sunChord*1.2,length(direction-sunVector)); float halo=pow(sunFacing,32.0)*0.035; sky+=(disc+halo)*max(sunIntensity,0.0)*max(sunColor,vec3(0.0))*smoothstep(-0.02,0.02,sunVector.y)*smoothstep(-0.01,0.01,up); vec3 moonVector=length(moonDirection)>0.0001?normalize(-moonDirection):vec3(0.0,1.0,0.0); float moonFacing=max(dot(direction,moonVector),0.0); float moonDisc=evaluateMoonDisc(direction,moonVector,sunVector,moonAngularRadius,moonLitFraction); float moonHalo=pow(moonFacing,24.0)*0.02; sky+=(moonDisc*max(moonDiscIntensity,0.0)+moonHalo*max(moonIntensity,0.0))*max(moonColor,vec3(0.0))*smoothstep(-0.02,0.02,moonVector.y); sky+=vec3(evaluateStarRadiance(direction,sunVector,starsEnabled,starsIntensity,starsRotation)); return cloudComposite(max(sky,vec3(0.0)),cloudOrigin,direction,sunVector,sunColor*sunIntensity,moonVector,moonColor*moonIntensity,cloudShape,cloudMotion,12); }\n",
        "void main(){ vec2 ndc=uv*2.0-1.0; vec3 direction=normalize(skyForward+skyRight*(ndc.x*skyRayScale.x)+skyUp*(ndc.y*skyRayScale.y)); float height=clamp(direction.y*0.5+0.5,0.0,1.0); float horizon=smoothstep(0.04,0.48,height); vec3 lower=mix(groundColor,horizonColor,horizon); vec3 gradient=mix(lower,zenithColor,smoothstep(0.48,1.0,height)); vec3 color=gradient; if(environmentMode==2){ color=proceduralSky(direction,gradient); } else if(environmentMode==1){ if(useIBLCube){ color=texture(environmentCube,direction).rgb; } else if(useEnvironmentTexture){ float longitude=atan(direction.z,direction.x)/(2.0*PI)+0.5+environmentRotation/(2.0*PI); float latitude=acos(clamp(direction.y,-1.0,1.0))/PI; color=texture(environmentTexture,vec2(fract(longitude),latitude)).rgb; } } outColor=vec4(clamp(color*max(intensity,0.0),vec3(0.0),vec3(65504.0)),1.0); }\n"};
    static const char* shadow_vertex =
        "#version 330 core\n"
        "layout(location=0) in vec3 inPosition; layout(location=2) in vec2 inUv; layout(location=4) in vec4 inColor; layout(location=5) in vec2 inUv1; out vec2 fragUv; out vec2 fragUv1; out vec3 fragWorldPosition; out float fragVertexAlpha; uniform mat4 model; uniform mat4 lightMatrix;\n"
        "void main(){ vec4 worldPosition = model * vec4(inPosition,1.0); fragUv = inUv; fragUv1 = inUv1; fragWorldPosition = worldPosition.xyz; fragVertexAlpha = inColor.a; gl_Position = lightMatrix * worldPosition; }\n";
    static const char* shadow_fragment =
        "#version 330 core\n"
        "in vec2 fragUv; in vec2 fragUv1; in vec3 fragWorldPosition; in float fragVertexAlpha; uniform vec4 baseColor; uniform sampler2D baseColorTexture; uniform int baseColorUvSet; uniform bool useTexture; uniform bool useVertexColor; uniform int alphaMode; uniform float alphaCutoff; uniform vec3 pointLightPosition; uniform float pointLightFarPlane; uniform bool pointShadowPass;\n"
        "void main(){ vec2 uv = baseColorUvSet == 1 ? fragUv1 : fragUv; if(alphaMode == 1 && baseColor.a * (useTexture ? texture(baseColorTexture, uv).a : 1.0) * (useVertexColor ? fragVertexAlpha : 1.0) < alphaCutoff) discard; if(pointShadowPass) gl_FragDepth = clamp(length(fragWorldPosition - pointLightPosition) / max(pointLightFarPlane, 0.0001), 0.0, 1.0); else gl_FragDepth = gl_FragCoord.z; }\n";

    if (state == NULL ||
        !henka_compile_program_from_source_parts(tone_vertex, tone_fragment, (GLsizei)(sizeof(tone_fragment)/sizeof(tone_fragment[0])), "tone-map vertex", "tone-map fragment", &state->tone_program) ||
        !henka_compile_program_from_source(tone_vertex, bloom_extract_fragment, "bloom extract vertex", "bloom extract fragment", &state->bloom_extract_program) ||
        !henka_compile_program_from_source(tone_vertex, bloom_blur_fragment, "bloom blur vertex", "bloom blur fragment", &state->bloom_blur_program) ||
        !henka_compile_program_from_source(tone_vertex, ibl_conversion_fragment, "IBL conversion vertex", "IBL conversion fragment", &state->ibl_conversion_program) ||
        !henka_compile_program_from_source(tone_vertex, ibl_irradiance_fragment, "IBL irradiance vertex", "IBL irradiance fragment", &state->ibl_irradiance_program) ||
        !henka_compile_program_from_source(tone_vertex, ibl_prefilter_fragment, "IBL prefilter vertex", "IBL prefilter fragment", &state->ibl_prefilter_program) ||
        !henka_compile_program_from_source(tone_vertex, ibl_brdf_fragment, "BRDF LUT vertex", "BRDF LUT fragment", &state->ibl_brdf_program) ||
        !henka_compile_program_from_source_parts(tone_vertex, environment_fragment, (GLsizei)(sizeof(environment_fragment)/sizeof(environment_fragment[0])), "environment vertex", "environment fragment", &state->environment_program) ||
        !henka_compile_program_from_source(shadow_vertex, shadow_fragment, "shadow vertex", "shadow fragment", &state->shadow_program))
    {
        if (state->bloom_blur_program != 0U) g_gl.DeleteProgram(state->bloom_blur_program);
        if (state->bloom_extract_program != 0U) g_gl.DeleteProgram(state->bloom_extract_program);
        if (state->tone_program != 0U) g_gl.DeleteProgram(state->tone_program);
        if (state->ibl_brdf_program != 0U) g_gl.DeleteProgram(state->ibl_brdf_program);
        if (state->ibl_prefilter_program != 0U) g_gl.DeleteProgram(state->ibl_prefilter_program);
        if (state->ibl_irradiance_program != 0U) g_gl.DeleteProgram(state->ibl_irradiance_program);
        if (state->ibl_conversion_program != 0U) g_gl.DeleteProgram(state->ibl_conversion_program);
        state->bloom_blur_program = 0U;
        state->bloom_extract_program = 0U;
        state->tone_program = 0U;
        return HENKA_ERROR_RENDERER;
    }
    if (!henka_populate_shader_location_table(
            state->tone_program,
            "tone-map",
            HENKA_SHADER_CONTRACT_TONE_MAP,
            1U,
            tone_uniforms,
            sizeof(tone_uniforms) / sizeof(tone_uniforms[0]),
            &state->tone_shader_data) ||
        !henka_populate_shader_location_table(
            state->bloom_extract_program,
            "bloom extract",
            HENKA_SHADER_CONTRACT_BLOOM,
            1U,
            bloom_extract_uniforms,
            sizeof(bloom_extract_uniforms) / sizeof(bloom_extract_uniforms[0]),
            &state->bloom_extract_shader_data) ||
        !henka_populate_shader_location_table(
            state->bloom_blur_program,
            "bloom blur",
            HENKA_SHADER_CONTRACT_BLOOM,
            1U,
            bloom_blur_uniforms,
            sizeof(bloom_blur_uniforms) / sizeof(bloom_blur_uniforms[0]),
            &state->bloom_blur_shader_data) ||
        !henka_populate_shader_location_table(
            state->ibl_conversion_program,
            "IBL conversion",
            HENKA_SHADER_CONTRACT_IBL_CONVERSION,
            1U,
            ibl_conversion_uniforms,
            sizeof(ibl_conversion_uniforms) / sizeof(ibl_conversion_uniforms[0]),
            &state->ibl_conversion_shader_data) ||
        !henka_populate_shader_location_table(
            state->ibl_irradiance_program,
            "IBL irradiance",
            HENKA_SHADER_CONTRACT_IBL_IRRADIANCE,
            1U,
            ibl_cube_uniforms,
            sizeof(ibl_cube_uniforms) / sizeof(ibl_cube_uniforms[0]),
            &state->ibl_irradiance_shader_data) ||
        !henka_populate_shader_location_table(
            state->ibl_prefilter_program,
            "IBL prefilter",
            HENKA_SHADER_CONTRACT_IBL_PREFILTER,
            1U,
            ibl_prefilter_uniforms,
            sizeof(ibl_prefilter_uniforms) / sizeof(ibl_prefilter_uniforms[0]),
            &state->ibl_prefilter_shader_data) ||
        !henka_populate_shader_location_table(
            state->ibl_brdf_program,
            "BRDF LUT",
            HENKA_SHADER_CONTRACT_BRDF_LUT,
            1U,
            ibl_brdf_uniforms,
            sizeof(ibl_brdf_uniforms) / sizeof(ibl_brdf_uniforms[0]),
            &state->ibl_brdf_shader_data) ||
        !henka_populate_shader_location_table(
            state->environment_program,
            "environment",
            HENKA_SHADER_CONTRACT_ENVIRONMENT,
            1U,
            environment_uniforms,
            sizeof(environment_uniforms) / sizeof(environment_uniforms[0]),
            &state->environment_shader_data) ||
        !henka_populate_shader_location_table(
            state->shadow_program,
            "shadow",
            HENKA_SHADER_CONTRACT_SHADOW_MASKED,
            1U,
            shadow_uniforms,
            sizeof(shadow_uniforms) / sizeof(shadow_uniforms[0]),
            &state->shadow_shader_data))
    {
        return HENKA_ERROR_RENDERER;
    }
    g_gl.GenVertexArrays(1, &state->tone_vertex_array);
    if (state->tone_vertex_array == 0U)
    {
        return HENKA_ERROR_RENDERER;
    }
    return HENKA_SUCCESS;
}

static void henka_opengl_draw_environment(
    henka_opengl_renderer_state* state,
    struct henka_renderer* renderer,
    const henka_scene* scene,
    int width,
    int height)
{
    henka_vec2 ray_scale = {0.0f, 0.0f};

    if (state == NULL || renderer == NULL || scene == NULL ||
        width <= 0 || height <= 0 ||
        state->environment_program == 0U)
    {
        return;
    }

    /* Sky rays use only the camera orientation and projection. Translation
     * never changes an infinite-distance environment. Orthographic rays
     * are parallel and therefore share the camera forward direction. */
    if (scene->camera.projection_mode == HENKA_CAMERA_PROJECTION_PERSPECTIVE)
    {
        const float half_height = tanf(scene->camera.field_of_view_radians * 0.5f);
        ray_scale = (henka_vec2){half_height * scene->camera.aspect_ratio, half_height};
    }
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    henka_opengl_bind_environment_uniforms(
        state, scene,
        henka_camera_get_forward(&scene->camera),
        henka_camera_get_right(&scene->camera),
        henka_camera_get_up(&scene->camera),
        ray_scale, scene->camera.position, scene->environment.intensity,
        scene->environment.mode == HENKA_SCENE_ENVIRONMENT_HDRI &&
            scene->environment.hdr_texture != NULL &&
            scene->environment.hdr_texture->backend_data != NULL,
        state->ibl_ready);
    g_gl.ActiveTexture(GL_TEXTURE6);
    glBindTexture(
        GL_TEXTURE_2D,
        scene->environment.hdr_texture != NULL &&
        scene->environment.hdr_texture->backend_data != NULL ?
        ((const henka_opengl_texture_data*)scene->environment.hdr_texture->backend_data)->texture_id : 0U);
    g_gl.ActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_CUBE_MAP, state->ibl_ready ? state->ibl_environment_cube : 0U);
    g_gl.BindVertexArray(state->tone_vertex_array);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    g_gl.BindVertexArray(0);
    g_gl.ActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_CUBE_MAP, 0U);
    g_gl.ActiveTexture(GL_TEXTURE0);
    g_gl.UseProgram(0);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}

static void henka_opengl_draw_bloom(
    henka_opengl_renderer_state* state)
{
    if (state == NULL || !state->bloom_ready || state->hdr_color_texture == 0U ||
        state->bloom_framebuffer == 0U || state->bloom_blur_framebuffer == 0U ||
        state->bloom_extract_program == 0U || state->bloom_blur_program == 0U ||
        state->tone_vertex_array == 0U)
    {
        return;
    }
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    glViewport(0, 0, state->bloom_width, state->bloom_height);

    g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->bloom_framebuffer);
    g_gl.UseProgram(state->bloom_extract_program);
    henka_set_uniform_int_owned(state->bloom_extract_program, &state->bloom_extract_shader_data, "hdrTexture", 0);
    henka_set_uniform_float_owned(state->bloom_extract_program, &state->bloom_extract_shader_data, "threshold", 1.0f);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, state->hdr_color_texture);
    g_gl.BindVertexArray(state->tone_vertex_array);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->bloom_blur_framebuffer);
    g_gl.UseProgram(state->bloom_blur_program);
    henka_set_uniform_int_owned(state->bloom_blur_program, &state->bloom_blur_shader_data, "sourceTexture", 0);
    henka_set_uniform_vec2_owned(state->bloom_blur_program, &state->bloom_blur_shader_data, "direction",
        (henka_vec2){1.0f / (float)state->bloom_width, 0.0f});
    glBindTexture(GL_TEXTURE_2D, state->bloom_color_texture);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->bloom_framebuffer);
    henka_set_uniform_vec2_owned(state->bloom_blur_program, &state->bloom_blur_shader_data, "direction",
        (henka_vec2){0.0f, 1.0f / (float)state->bloom_height});
    glBindTexture(GL_TEXTURE_2D, state->bloom_blur_texture);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    g_gl.BindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.UseProgram(0);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0U);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
}

/* Only one directional cascade pair is allocated. Select the dominant
 * visible source, preferring the primary scene light on ties. */
static bool henka_opengl_moon_owns_shadow(
    float primary_intensity, henka_vec3 primary_color,
    float moon_intensity, henka_vec3 moon_color, float moon_elevation)
{
    const float elevation = fmaxf(0.0f, fminf(1.0f, (moon_elevation + 0.02f) / 0.04f));
    const float visibility = elevation * elevation * (3.0f - 2.0f * elevation);
    const float primary = fmaxf(primary_intensity, 0.0f) *
        fmaxf(0.0f, primary_color.x * 0.2126f + primary_color.y * 0.7152f + primary_color.z * 0.0722f);
    const float moon = fmaxf(moon_intensity, 0.0f) * visibility *
        fmaxf(0.0f, moon_color.x * 0.2126f + moon_color.y * 0.7152f + moon_color.z * 0.0722f);
    return moon > 0.000001f && moon > primary;
}

static henka_mat4 henka_opengl_get_light_matrix(
    const henka_scene* scene,
    henka_vec3 incident_direction,
    float shadow_extent,
    float shadow_distance,
    int shadow_resolution)
{
    henka_vec3 direction = henka_vec3_normalize(incident_direction);
    henka_vec3 up = fabsf(direction.y) > 0.94f ?
        (henka_vec3){1.0f, 0.0f, 0.0f} :
        (henka_vec3){0.0f, 1.0f, 0.0f};
    henka_vec3 light_right = henka_vec3_normalize(henka_vec3_cross(direction, up));
    henka_vec3 target;
    henka_vec3 eye;
    float texel_size = (shadow_extent * 2.0f) /
        (float)(shadow_resolution > 0 ? shadow_resolution : 1);
    float target_right;
    float target_up;

    /* Fit the map to the active camera frustum and quantize its center to one
     * shadow texel. This keeps the coverage useful while preventing camera
     * sub-pixel movement from making the directional shadow shimmer. */
    target = henka_vec3_add(
        scene->camera.position,
        henka_vec3_scale(henka_camera_get_forward(&scene->camera),
            fminf(fmaxf(scene->camera.far_plane * 0.25f, 6.0f), 18.0f)));
    target_right = henka_vec3_dot(target, light_right);
    target_up = henka_vec3_dot(target, up);
    if (texel_size > 0.0f)
    {
        target = henka_vec3_add(
            target,
            henka_vec3_scale(light_right,
                floorf(target_right / texel_size + 0.5f) * texel_size - target_right));
        target = henka_vec3_add(
            target,
            henka_vec3_scale(up,
                floorf(target_up / texel_size + 0.5f) * texel_size - target_up));
    }
    eye = henka_vec3_subtract(target, henka_vec3_scale(direction, shadow_distance));

    return henka_mat4_multiply(
        henka_mat4_orthographic(-shadow_extent, shadow_extent, -shadow_extent, shadow_extent, 0.1f, shadow_distance * 2.0f),
        henka_mat4_look_at(eye, target, up));
}

/* Source attributes belong to the mesh, not the material asset. A shared
 * glTF material can be bound by both colored and plain primitives. */
static bool henka_opengl_uses_vertex_color(const henka_mesh* mesh,
    const henka_material* material)
{
    return mesh->source_vertex_colors ||
        material->type == HENKA_MATERIAL_TYPE_VERTEX_COLOR ||
        material->type == HENKA_MATERIAL_TYPE_PARTICLE_SCATTER;
}

static henka_mat4 henka_opengl_get_spot_light_matrix(const henka_scene_light_desc* light)
{
    henka_vec3 direction;
    henka_vec3 up;
    float outer_cosine;
    float field_of_view;
    float range;

    if (light == NULL)
    {
        return henka_mat4_identity();
    }
    direction = henka_vec3_normalize(light->direction);
    up = fabsf(direction.y) > 0.94f ?
        (henka_vec3){1.0f, 0.0f, 0.0f} :
        (henka_vec3){0.0f, 1.0f, 0.0f};
    outer_cosine = fmaxf(-0.999f, fminf(0.999f, light->outer_cone_cosine));
    field_of_view = fmaxf(0.35f, fminf(2.4f, 2.0f * acosf(outer_cosine) + 0.08f));
    range = fmaxf(0.1f, fminf(light->range, 10000.0f));
    return henka_mat4_multiply(
        henka_mat4_perspective(field_of_view, 1.0f, 0.1f, range),
        henka_mat4_look_at(
            light->position,
            henka_vec3_add(light->position, direction),
            up));
}

static bool henka_opengl_mesh_requires_material_sections(const henka_mesh* mesh);

static const henka_mesh* henka_ray_evaluated_mesh(const henka_scene_entity_record* entity,
    henka_vec3 center,henka_vec3 camera_position);

static void henka_opengl_draw_shadow_pass(
    henka_opengl_renderer_state* state,
    const henka_scene* scene,
    henka_mat4 light_matrix,
    GLuint framebuffer,
    int width, int height, bool shelter)
{
    size_t index;

    if (framebuffer == 0U || width <= 0 || height <= 0 || state->shadow_program == 0U)
    {
        return;
    }
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    glViewport(0, 0, width, height);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_FRONT);
    g_gl.UseProgram(state->shadow_program);
    for (index = 0U; index < scene->entity_capacity; ++index)
    {
        const henka_scene_entity_record* entity = &scene->entities[index];
        uint32_t part_index;
        bool material_sections_active;
        bool terrain_shadow_drawn = false;

        if (!entity->active || !entity->visible || !entity->renderer_enabled || entity->mesh == NULL)
        {
            continue;
        }
        const henka_mesh* mesh=entity->mesh;
        if (shelter)
        {
            henka_bounds bounds;
            const henka_entity id=henka_scene_get_entity_at_storage_index(scene,index);
            const henka_vec3 center=henka_scene_get_entity_world_bounds(scene,id,&bounds)==HENKA_SUCCESS ?
                bounds.center : entity->transform.position;
            mesh=henka_ray_evaluated_mesh(entity,center,scene->camera.position);
        }
        if (henka_mesh_get_part_count(mesh) == 0U)
        {
            continue;
        }
        material_sections_active = !entity->material_asset_overridden &&
            henka_opengl_mesh_requires_material_sections(mesh);
        henka_set_uniform_mat4_owned(
            state->shadow_program,
            &state->shadow_shader_data,
            "model",
            henka_transform_to_mat4(entity->transform));
        henka_set_uniform_mat4_owned(state->shadow_program, &state->shadow_shader_data, "lightMatrix", light_matrix);
        for (part_index = 0U; part_index < henka_mesh_get_part_count(mesh); ++part_index)
        {
            const henka_mesh_part* part = &mesh->parts[part_index];
            const henka_opengl_mesh_data* mesh_data =
                (const henka_opengl_mesh_data*)part->backend_data;
            const size_t section_count = material_sections_active && part->draw_sections != NULL &&
                part->draw_section_count > 0U ? part->draw_section_count : 1U;
            size_t section_index;

            if (mesh_data == NULL)
            {
                continue;
            }
            if (mesh_data->index_count <= 0)
            {
                continue;
            }
            for (section_index = 0U; section_index < section_count; ++section_index)
            {
                const henka_mesh_draw_section* section = material_sections_active &&
                    part->draw_sections != NULL && part->draw_section_count > 0U ?
                    &part->draw_sections[section_index] : NULL;
                const henka_material* material = &entity->material;
                size_t first_index = 0U;
                size_t index_count = (size_t)mesh_data->index_count;

                if (section != NULL)
                {
                    if (section->material_asset != NULL)
                    {
                        material = &section->material_asset->material;
                    }
                    if (section->first_index > (size_t)mesh_data->index_count ||
                        section->index_count > (size_t)mesh_data->index_count - section->first_index ||
                        section->index_count > (size_t)INT_MAX ||
                        section->first_index > (size_t)(UINTPTR_MAX / sizeof(uint32_t)))
                    {
                        continue;
                    }
                    first_index = section->first_index;
                    index_count = section->index_count;
                }
                /* Shelter is distinct from light shadow authoring. Alpha-masked
                 * geometry uses the same texture threshold; blended materials
                 * are explicitly nonblocking until physical permeability is
                 * authored independently of optical transparency. */
                if ((!shelter && !material->cast_shadows) || material->alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED ||
                    ((entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U &&
                        !material->terrain_layers_enabled) || index_count == 0U ||
                    (shelter && mesh_data->primitive_mode != GL_TRIANGLES))
                {
                    continue;
                }
                if (shelter || material->double_sided)
                {
                    glDisable(GL_CULL_FACE);
                }
                else
                {
                    glEnable(GL_CULL_FACE);
                    glCullFace(GL_FRONT);
                }
                henka_set_uniform_vec4_owned(
                    state->shadow_program, &state->shadow_shader_data, "baseColor", material->base_color);
                henka_set_uniform_int_owned(
                    state->shadow_program, &state->shadow_shader_data, "baseColorTexture", 0);
                henka_set_uniform_int_owned(
                    state->shadow_program, &state->shadow_shader_data, "baseColorUvSet", material->base_color_uv_set);
                henka_set_uniform_bool_owned(
                    state->shadow_program, &state->shadow_shader_data, "useTexture",
                    material->use_texture && material->base_color_texture != NULL &&
                        material->base_color_texture->backend_data != NULL);
                henka_set_uniform_bool_owned(
                    state->shadow_program, &state->shadow_shader_data, "useVertexColor",
                    (entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) == 0U &&
                    henka_opengl_uses_vertex_color(mesh, material));
                henka_set_uniform_int_owned(
                    state->shadow_program, &state->shadow_shader_data, "alphaMode", (int)material->alpha_mode);
                henka_set_uniform_float_owned(
                    state->shadow_program, &state->shadow_shader_data, "alphaCutoff", material->alpha_cutoff);
                g_gl.ActiveTexture(GL_TEXTURE0);
                glBindTexture(
                    GL_TEXTURE_2D,
                    material->base_color_texture != NULL && material->base_color_texture->backend_data != NULL ?
                        ((const henka_opengl_texture_data*)material->base_color_texture->backend_data)->texture_id : 0U);
                g_gl.BindVertexArray(mesh_data->vao);
                glDrawElements(
                    mesh_data->primitive_mode,
                    (GLsizei)index_count,
                    GL_UNSIGNED_INT,
                    (const void*)(uintptr_t)(first_index * sizeof(uint32_t)));
                if (!shelter && state->scene_shadow_draw_calls < UINT64_MAX)
                {
                    state->scene_shadow_draw_calls += 1U;
                }
                terrain_shadow_drawn = terrain_shadow_drawn || material->terrain_layers_enabled;
            }
        }
        if (!shelter && !state->reflection_probe_capture_active && terrain_shadow_drawn)
        {
            state->scene_terrain_shadow_draw_calls += 1U;
            state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_SHADOW;
        }
    }
    g_gl.BindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.UseProgram(0);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0U);
}

static void henka_opengl_draw_point_shadow_pass(
    henka_opengl_renderer_state* state,
    const henka_scene* scene,
    const henka_scene_light_desc* light)
{
    static const henka_vec3 directions[6] = {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}};
    static const henka_vec3 ups[6] = {
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}};
    float far_plane;

    if (state == NULL || scene == NULL || light == NULL ||
        state->point_shadow_framebuffer == 0U || state->shadow_program == 0U ||
        !state->point_shadow_framebuffer_complete)
    {
        return;
    }
    far_plane = fmaxf(0.1f, fminf(light->range, 10000.0f));
    g_gl.UseProgram(state->shadow_program);
    glViewport(0, 0, state->point_shadow_resolution, state->point_shadow_resolution);
    glEnable(GL_DEPTH_TEST);
    for (int face = 0; face < 6; ++face)
    {
        henka_mat4 light_matrix = henka_mat4_multiply(
            henka_mat4_perspective(3.14159265359f * 0.5f, 1.0f, 0.1f, far_plane),
            henka_mat4_look_at(light->position,
                henka_vec3_add(light->position, directions[face]), ups[face]));
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->point_shadow_framebuffer);
        g_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            state->point_shadow_depth_texture, 0);
        glClear(GL_DEPTH_BUFFER_BIT);
        glCullFace(GL_FRONT);
        for (size_t index = 0U; index < scene->entity_capacity; ++index)
        {
            const henka_scene_entity_record* entity = &scene->entities[index];
            uint32_t part_index;
            bool material_sections_active;
            if (!entity->active || !entity->visible || !entity->renderer_enabled || entity->mesh == NULL ||
                (entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U)
            {
                continue;
            }
            if (henka_mesh_get_part_count(entity->mesh) == 0U) continue;
            material_sections_active = !entity->material_asset_overridden &&
                henka_opengl_mesh_requires_material_sections(entity->mesh);
            henka_set_uniform_mat4_owned(state->shadow_program, &state->shadow_shader_data,
                "model", henka_transform_to_mat4(entity->transform));
            henka_set_uniform_mat4_owned(state->shadow_program, &state->shadow_shader_data,
                "lightMatrix", light_matrix);
            henka_set_uniform_vec3_owned(state->shadow_program, &state->shadow_shader_data,
                "pointLightPosition", light->position);
            henka_set_uniform_float_owned(state->shadow_program, &state->shadow_shader_data,
                "pointLightFarPlane", far_plane);
            henka_set_uniform_bool_owned(state->shadow_program, &state->shadow_shader_data,
                "pointShadowPass", true);
            for (part_index = 0U; part_index < henka_mesh_get_part_count(entity->mesh); ++part_index)
            {
                const henka_mesh_part* part = &entity->mesh->parts[part_index];
                const henka_opengl_mesh_data* mesh_data =
                    (const henka_opengl_mesh_data*)part->backend_data;
                const size_t section_count = material_sections_active && part->draw_sections != NULL &&
                    part->draw_section_count > 0U ? part->draw_section_count : 1U;
                size_t section_index;

                if (mesh_data == NULL)
                {
                    continue;
                }
                if (mesh_data->index_count <= 0)
                {
                    continue;
                }
                for (section_index = 0U; section_index < section_count; ++section_index)
                {
                    const henka_mesh_draw_section* section = material_sections_active &&
                        part->draw_sections != NULL && part->draw_section_count > 0U ?
                        &part->draw_sections[section_index] : NULL;
                    const henka_material* material = &entity->material;
                    size_t first_index = 0U;
                    size_t index_count = (size_t)mesh_data->index_count;

                    if (section != NULL)
                    {
                        if (section->material_asset != NULL)
                        {
                            material = &section->material_asset->material;
                        }
                        if (section->first_index > (size_t)mesh_data->index_count ||
                            section->index_count > (size_t)mesh_data->index_count - section->first_index ||
                            section->index_count > (size_t)INT_MAX ||
                            section->first_index > (size_t)(UINTPTR_MAX / sizeof(uint32_t)))
                        {
                            continue;
                        }
                        first_index = section->first_index;
                        index_count = section->index_count;
                    }
                    if (!material->cast_shadows || material->alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED ||
                        index_count == 0U)
                    {
                        continue;
                    }
                    if (material->double_sided) glDisable(GL_CULL_FACE);
                    else { glEnable(GL_CULL_FACE); glCullFace(GL_FRONT); }
                    henka_set_uniform_vec4_owned(state->shadow_program, &state->shadow_shader_data,
                        "baseColor", material->base_color);
                    henka_set_uniform_int_owned(state->shadow_program, &state->shadow_shader_data,
                        "baseColorTexture", 0);
                    henka_set_uniform_int_owned(state->shadow_program, &state->shadow_shader_data,
                        "baseColorUvSet", material->base_color_uv_set);
                    henka_set_uniform_bool_owned(state->shadow_program, &state->shadow_shader_data,
                        "useTexture", material->use_texture && material->base_color_texture != NULL &&
                        material->base_color_texture->backend_data != NULL);
                    henka_set_uniform_bool_owned(state->shadow_program, &state->shadow_shader_data,
                        "useVertexColor", (entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) == 0U &&
                        henka_opengl_uses_vertex_color(entity->mesh, material));
                    henka_set_uniform_int_owned(state->shadow_program, &state->shadow_shader_data,
                        "alphaMode", (int)material->alpha_mode);
                    henka_set_uniform_float_owned(state->shadow_program, &state->shadow_shader_data,
                        "alphaCutoff", material->alpha_cutoff);
                    g_gl.ActiveTexture(GL_TEXTURE0);
                    glBindTexture(GL_TEXTURE_2D,
                        material->base_color_texture != NULL && material->base_color_texture->backend_data != NULL ?
                        ((const henka_opengl_texture_data*)material->base_color_texture->backend_data)->texture_id : 0U);
                    g_gl.BindVertexArray(mesh_data->vao);
                    glDrawElements(
                        mesh_data->primitive_mode,
                        (GLsizei)index_count,
                        GL_UNSIGNED_INT,
                        (const void*)(uintptr_t)(first_index * sizeof(uint32_t)));
                    if (state->scene_point_shadow_draw_calls < UINT64_MAX)
                    {
                        state->scene_point_shadow_draw_calls += 1U;
                    }
                }
            }
        }
    }
    henka_set_uniform_bool_owned(state->shadow_program, &state->shadow_shader_data,
        "pointShadowPass", false);
    g_gl.BindVertexArray(0);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.UseProgram(0);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0U);
}

/* The procedural precipitation currently samples these three camera depth
 * planes. One authority drives both shelter coverage and the tone shader. */
static const float henka_weather_sample_planes[3]={1.5f,3.5f,7.5f};

static henka_result henka_opengl_weather_project(const henka_camera* camera,
    henka_vec2 wind, float fall_speed, int max_texture, henka_opengl_weather_depth_target* out)
{
    const henka_vec3 direction=henka_vec3_normalize((henka_vec3){wind.x,-fall_speed,wind.y});
    const henka_vec3 up_hint=fabsf(direction.y)>.94f ? (henka_vec3){1,0,0} : (henka_vec3){0,1,0};
    const henka_vec3 right=henka_vec3_normalize(henka_vec3_cross(direction,up_hint));
    const henka_vec3 up=henka_vec3_cross(right,direction);
    const henka_vec3 camera_right=henka_camera_get_right(camera);
    const henka_vec3 camera_up=henka_camera_get_up(camera);
    const henka_vec3 camera_forward=henka_camera_get_forward(camera);
    float lo[3]={FLT_MAX,FLT_MAX,FLT_MAX},hi[3]={-FLT_MAX,-FLT_MAX,-FLT_MAX};
    for(size_t i=0;i<3U;++i)
    {
        const float distance=henka_weather_sample_planes[i];
        if(distance<=camera->near_plane||distance>=camera->far_plane) continue;
        const float half_height=camera->projection_mode==HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC ?
            camera->orthographic_height*.5f : tanf(camera->field_of_view_radians*.5f)*distance;
        const float half_width=half_height*camera->aspect_ratio;
        for(int x=-1;x<=1;x+=2) for(int y=-1;y<=1;y+=2)
        {
            const henka_vec3 relative=henka_vec3_add(henka_vec3_scale(camera_forward,distance),
                henka_vec3_add(henka_vec3_scale(camera_right,(float)x*half_width),
                    henka_vec3_scale(camera_up,(float)y*half_height)));
            const float v[3]={henka_vec3_dot(relative,right),henka_vec3_dot(relative,up),
                henka_vec3_dot(relative,direction)};
            for(size_t k=0;k<3U;++k){lo[k]=fminf(lo[k],v[k]);hi[k]=fmaxf(hi[k],v[k]);}
        }
    }
    *out=(henka_opengl_weather_depth_target){0};
    if(lo[0]==FLT_MAX) return HENKA_SUCCESS; /* Camera clips all sample planes. */
    /* Half the narrow rain radius is the maximum shelter texel footprint.
     * Two-texel guard prevents edge lookup error; align map origin to
     * world-space texels to avoid moving-camera shelter shimmer. */
    const float texel=.0325f;
    const float camera_xy[2]={henka_vec3_dot(camera->position,right),henka_vec3_dot(camera->position,up)};
    int dimensions[2]={0,0};
    for(size_t k=0;k<2U;++k)
    {
        const double lower=floor(((double)camera_xy[k]+(double)lo[k])/(double)texel)-2.0;
        const double upper=ceil(((double)camera_xy[k]+(double)hi[k])/(double)texel)+2.0;
        const double required=upper-lower;
        if(!isfinite(required)||required<1.0||required>(double)max_texture) return HENKA_ERROR_LIMIT;
        /* Round allocation to 64-texel blocks, without losing requested
         * precision at the actual driver limit. */
        const double padded=fmin(ceil(required/64.0)*64.0,(double)max_texture);
        dimensions[k]=(int)padded;
        lo[k]=(float)(lower*(double)texel-(double)camera_xy[k]);
        hi[k]=lo[k]+(float)dimensions[k]*texel;
    }
    const float near_margin=1.0f;
    const henka_vec3 eye=henka_vec3_add(camera->position,
        henka_vec3_scale(direction,lo[2]-near_margin));
    out->matrix=henka_mat4_multiply(henka_mat4_orthographic(lo[0],hi[0],lo[1],hi[1],.1f,
        hi[2]-lo[2]+2.0f*near_margin),henka_mat4_look_at(eye,henka_vec3_add(eye,direction),up));
    for(size_t i=0;i<16U;++i) if(!isfinite(out->matrix.m[i])) return HENKA_ERROR_LIMIT;
    out->width=dimensions[0];out->height=dimensions[1];
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_prepare_weather_shelter(henka_opengl_renderer_state* state,const henka_scene* scene)
{
    const henka_scene_precipitation_desc* weather=&scene->precipitation;
    const bool separate=weather->rain>0.0f && weather->snow>0.0f &&
        (weather->wind.x!=0.0f || weather->wind.y!=0.0f);
    const size_t count=separate ? 2U : weather->rain>0.0f || weather->snow>0.0f ? 1U : 0U;
    for(size_t i=count;i<2U;++i) henka_opengl_delete_weather_target(state,&state->weather_depth[i]);
    if(count==0U) return HENKA_SUCCESS;
    if(state->shadow_program==0U || glGetError()!=GL_NO_ERROR) return HENKA_ERROR_RENDERER;
    GLint max_texture=0,viewport[4]={0},program=0,vao=0,draw_fbo=0,read_fbo=0,active=0,texture0=0;
    GLint depth_func=GL_LESS,cull_mode=GL_BACK,polygon[2]={GL_FILL,GL_FILL};
    GLboolean depth_mask=GL_TRUE;
    GLdouble clear_depth=1.0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE,&max_texture);
    GLint max_viewport[2]={0};glGetIntegerv(GL_MAX_VIEWPORT_DIMS,max_viewport);
    if(max_viewport[0]<max_texture)max_texture=max_viewport[0];
    if(max_viewport[1]<max_texture)max_texture=max_viewport[1];
    GLint max_units=0;glGetIntegerv(GL_MAX_TEXTURE_IMAGE_UNITS,&max_units);
    if(max_texture<=0 || max_units<10) return HENKA_ERROR_LIMIT;
    glGetIntegerv(GL_VIEWPORT,viewport);glGetIntegerv(GL_CURRENT_PROGRAM,&program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&vao);glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw_fbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read_fbo);glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    glGetIntegerv(GL_DEPTH_FUNC,&depth_func);glGetIntegerv(GL_CULL_FACE_MODE,&cull_mode);
    glGetIntegerv(GL_POLYGON_MODE,polygon);glGetBooleanv(GL_DEPTH_WRITEMASK,&depth_mask);
    glGetDoublev(GL_DEPTH_CLEAR_VALUE,&clear_depth);
    const GLboolean depth_test=glIsEnabled(GL_DEPTH_TEST),cull=glIsEnabled(GL_CULL_FACE);
    const GLboolean clamp=glIsEnabled(GL_DEPTH_CLAMP),scissor=glIsEnabled(GL_SCISSOR_TEST);
    g_gl.ActiveTexture(GL_TEXTURE0);glGetIntegerv(GL_TEXTURE_BINDING_2D,&texture0);
    /* Orthographic upstream triangles beyond the fitted near interval clamp
     * to depth 0; downstream triangles clamp to 1 and cannot shelter. This
     * covers tall roofs without expanding the depth interval to arbitrary
     * world bounds or relying on their AABBs. */
    glEnable(GL_DEPTH_CLAMP);glDisable(GL_SCISSOR_TEST);glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);glClearDepth(1.0);glPolygonMode(GL_FRONT_AND_BACK,GL_FILL);
    henka_result result=glGetError()==GL_NO_ERROR?HENKA_SUCCESS:HENKA_ERROR_RENDERER;
    for(size_t i=0;i<count && result==HENKA_SUCCESS;++i)
    {
        henka_opengl_weather_depth_target candidate={0};
        henka_opengl_weather_depth_target* target=&state->weather_depth[i];
        result=henka_opengl_weather_project(&scene->camera,weather->wind,
            i==0U && weather->rain>0.0f?(float)HENKA_PRECIPITATION_RAIN_FALL_SPEED:
                (float)HENKA_PRECIPITATION_SNOW_FALL_SPEED,max_texture,&candidate);
        if(result!=HENKA_SUCCESS) break;
        if(candidate.width==0){henka_opengl_delete_weather_target(state,target);continue;}
        if(target->width!=candidate.width||target->height!=candidate.height)
        {
            char reason[96]={0};
            result=henka_opengl_allocate_depth_raster(candidate.width,candidate.height,
                &candidate.framebuffer,&candidate.texture,reason,sizeof(reason));
            if(result!=HENKA_SUCCESS){HENKA_LOG_ERROR("Weather shelter allocation: %s",reason);break;}
            henka_opengl_delete_weather_target(state,target);
            *target=candidate;
            henka_opengl_memory_add_category(state,&state->tracked_render_target_bytes,
                (uint64_t)target->width*(uint64_t)target->height*4U);
        }
        target->matrix=candidate.matrix;
        henka_opengl_draw_shadow_pass(state,scene,target->matrix,target->framebuffer,
            target->width,target->height,true);
        if(glGetError()!=GL_NO_ERROR) result=HENKA_ERROR_RENDERER;
    }
    g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER,(GLuint)draw_fbo);
    g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER,(GLuint)read_fbo);
    g_gl.UseProgram((GLuint)program);g_gl.BindVertexArray((GLuint)vao);
    g_gl.ActiveTexture(GL_TEXTURE0);glBindTexture(GL_TEXTURE_2D,(GLuint)texture0);
    g_gl.ActiveTexture((GLenum)active);glViewport(viewport[0],viewport[1],viewport[2],viewport[3]);
    glDepthFunc((GLenum)depth_func);glClearDepth(clear_depth);glDepthMask(depth_mask);
    glCullFace((GLenum)cull_mode);glPolygonMode(GL_FRONT_AND_BACK,(GLenum)polygon[0]);
    if(depth_test) glEnable(GL_DEPTH_TEST);else glDisable(GL_DEPTH_TEST);
    if(cull) glEnable(GL_CULL_FACE);else glDisable(GL_CULL_FACE);
    if(scissor) glEnable(GL_SCISSOR_TEST);else glDisable(GL_SCISSOR_TEST);
    if(clamp) glEnable(GL_DEPTH_CLAMP);else glDisable(GL_DEPTH_CLAMP);
    if(glGetError()!=GL_NO_ERROR) result=HENKA_ERROR_RENDERER;
    if(result!=HENKA_SUCCESS)
    {
        henka_opengl_delete_weather_target(state,&state->weather_depth[0]);
        henka_opengl_delete_weather_target(state,&state->weather_depth[1]);
    }
    return result;
}

static bool henka_opengl_precipitation_active(const henka_scene* scene)
{
    return scene->precipitation.rain > 0.0f || scene->precipitation.snow > 0.0f ||
        scene->precipitation.storm_strength > 0.0f;
}

/* Bounded lighting approximation for the existing camera-relative rain
 * planes. This is not a per-drop light transport solver: low-order sky,
 * ambient, directional and camera-neighborhood local lighting are shared;
 * the presentation shader includes reflected HDR radiance at the pixel.
 * Use the same local-light range and cone attenuation as material lighting,
 * with no arbitrary light-count cut or independent authoring state. */
static henka_vec3 henka_opengl_rain_radiance(const henka_scene* scene)
{
    const henka_scene_environment_desc* environment=&scene->environment;
    henka_vec3 sky=henka_vec3_scale(
        henka_vec3_add(environment->horizon_color,environment->zenith_color),
        0.20f*environment->intensity);
    henka_vec3 scattered=henka_vec3_add(sky,scene->ambient_color);
    scattered=henka_vec3_add(scattered,henka_vec3_scale(scene->light_color,
        0.18f*scene->light_intensity));
    for(size_t i=0U;i<HENKA_SCENE_MAX_LOCAL_LIGHTS+scene->extended_lights.count;++i)
    {
        const henka_scene_light_desc* light=NULL;
        if(i<HENKA_SCENE_MAX_LOCAL_LIGHTS)
        {
            if(scene->local_light_active[i])light=&scene->local_lights[i];
        }
        else light=&scene->extended_lights.entries[i-HENKA_SCENE_MAX_LOCAL_LIGHTS].light;
        if(!light||!light->enabled||light->range<=0.0f||light->intensity<=0.0f)continue;
        const henka_vec3 from_light=henka_vec3_subtract(scene->camera.position,light->position);
        const float distance=henka_vec3_length(from_light);
        if(!isfinite(distance)||distance>=light->range)continue;
        const float fade=1.0f-distance/light->range;
        float attenuation=fade*fade/fmaxf(distance*distance,1.0f);
        if(light->type==HENKA_SCENE_LIGHT_SPOT&&distance>0.00001f)
        {
            const float cone=henka_vec3_dot(henka_vec3_scale(from_light,1.0f/distance),
                henka_vec3_normalize(light->direction));
            const float span=fmaxf(light->inner_cone_cosine-light->outer_cone_cosine,0.00001f);
            const float x=fminf(fmaxf((cone-light->outer_cone_cosine)/span,0.0f),1.0f);
            attenuation*=x*x*(3.0f-2.0f*x);
            if(light->upper_cutoff.enabled)
            {
                const henka_scene_spot_cutoff* c=&light->upper_cutoff;
                if(cone<=0.0f)attenuation=0.0f;
                else
                {
                    const float slope=henka_vec3_dot(henka_vec3_scale(from_light,1.0f/distance),c->up)/cone;
                    const float lo=tanf(c->fade_start_radians),hi=tanf(c->fade_end_radians);
                    const float t=fminf(fmaxf((slope-lo)/(hi-lo),0.0f),1.0f);
                    attenuation*=1.0f-t*t*(3.0f-2.0f*t);
                }
            }
        }
        scattered=henka_vec3_add(scattered,henka_vec3_scale(light->color,
            0.08f*fminf(light->intensity,100000.0f)*attenuation));
    }
    return (henka_vec3){fminf(fmaxf(scattered.x,0.0f),65504.0f),
        fminf(fmaxf(scattered.y,0.0f),65504.0f),
        fminf(fmaxf(scattered.z,0.0f),65504.0f)};
}

/* Copy the resolved, weather-free presentation into the existing history
 * resources. The caller may safely present fresh precipitation afterwards
 * without feeding it back into the surface resolve. */
static bool henka_opengl_commit_surface_history(
    struct henka_renderer* renderer,
    henka_opengl_renderer_state* state,
    henka_viewport viewport,
    GLint previous_active_texture)
{
    bool depth_history_copied = false;
    GLint previous_read_framebuffer = 0;
    GLint previous_draw_framebuffer = 0;
    if (g_gl.BlitFramebuffer != NULL && state->temporal_history_depth_framebuffer != 0U)
    {
        while (glGetError() != GL_NO_ERROR) {}
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previous_read_framebuffer);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previous_draw_framebuffer);
        g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, state->hdr_framebuffer);
        g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, state->temporal_history_depth_framebuffer);
        g_gl.BlitFramebuffer(
            0, 0, viewport.width, viewport.height,
            0, 0, viewport.width, viewport.height,
            GL_DEPTH_BUFFER_BIT,
            GL_NEAREST);
        g_gl.BindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)previous_read_framebuffer);
        g_gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)previous_draw_framebuffer);
        depth_history_copied = glGetError() == GL_NO_ERROR;
    }
    if (!depth_history_copied)
    {
        state->temporal_history_valid = false;
        state->temporal_fallback_active = true;
        (void)snprintf(
            state->temporal_invalidation_reason,
            sizeof(state->temporal_invalidation_reason),
            "previous depth copy failed");
        return false;
    }
    g_gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, state->temporal_history_texture);
    glCopyTexSubImage2D(
        GL_TEXTURE_2D,
        0,
        0,
        0,
        viewport.x,
        renderer->framebuffer_height - viewport.y - viewport.height,
        viewport.width,
        viewport.height);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    if (glGetError() != GL_NO_ERROR)
    {
        state->temporal_history_valid = false;
        state->temporal_fallback_active = true;
        (void)snprintf(
            state->temporal_invalidation_reason,
            sizeof(state->temporal_invalidation_reason),
            "history color copy failed");
        return false;
    }
    state->temporal_history_valid = true;
    state->temporal_fallback_active = false;
    (void)snprintf(
        state->temporal_invalidation_reason,
        sizeof(state->temporal_invalidation_reason),
        "history valid");
    return true;
}

static void henka_opengl_present_hdr(
    struct henka_renderer* renderer,
    henka_opengl_renderer_state* state,
    const henka_scene* scene,
    bool use_rendered_post_processing)
{
    henka_viewport viewport;
    bool use_temporal_history;
    bool use_screen_space_indirect;
    bool clean_wet_surface_history = false;
    bool surface_history_committed = false;
    const bool use_precipitation = use_rendered_post_processing &&
        state->hdr_depth_buffer != 0U && henka_opengl_precipitation_active(scene);
    GLint previous_active_texture = GL_TEXTURE0;

    state->screen_space_reflections_active = false;
    state->screen_space_indirect_active = false;
    state->reflection_fallback_active = false;
    if (state->hdr_color_texture == 0U || state->tone_program == 0U)
    {
        return;
    }
    viewport = henka_renderer_get_scene_viewport(renderer);
    if (state->hdr_width != viewport.width || state->hdr_height != viewport.height)
    {
        return;
    }
    use_screen_space_indirect = use_rendered_post_processing &&
        state->hdr_depth_buffer != 0U;
    state->screen_space_indirect_active = use_screen_space_indirect;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    state->screen_space_reflections_active = use_rendered_post_processing &&
        state->hdr_framebuffer_complete &&
        state->hdr_depth_buffer != 0U &&
        state->hdr_roughness_texture != 0U;
    state->reflection_fallback_active = use_rendered_post_processing &&
        !state->screen_space_reflections_active;
    clean_wet_surface_history = use_precipitation && state->temporal_jitter_enabled &&
        state->temporal_history_texture != 0U &&
        henka_temporal_history_should_commit(
            use_rendered_post_processing, state->temporal_history_ready,
            state->temporal_history_width, state->temporal_history_height,
            viewport.width, viewport.height);
    use_temporal_history =
        (!use_precipitation || clean_wet_surface_history) && use_rendered_post_processing &&
        state->temporal_jitter_enabled &&
        state->temporal_history_ready &&
        state->temporal_history_valid &&
        state->temporal_history_width == viewport.width &&
        state->temporal_history_height == viewport.height;
    if (use_temporal_history)
    {
        if (state->temporal_resolve_count < UINT64_MAX)
            ++state->temporal_resolve_count;
    }
    else if (use_rendered_post_processing && state->temporal_history_ready &&
        state->temporal_fallback_frame_count < UINT64_MAX)
    {
        ++state->temporal_fallback_frame_count;
    }
    if (state->scene_terrain_draw_calls > 0U)
    {
        state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_HDR;
        if (use_rendered_post_processing && state->hdr_depth_buffer != 0U)
        {
            state->scene_terrain_pass_flags |=
                HENKA_RENDERED_TERRAIN_PASS_AO |
                HENKA_RENDERED_TERRAIN_PASS_SSGI;
            if (state->screen_space_reflections_active)
                state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_SSR;
        }
        if (use_temporal_history)
            state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_TEMPORAL;
    }
    glDisable(GL_SCISSOR_TEST);
    glViewport(viewport.x, renderer->framebuffer_height - viewport.y - viewport.height, viewport.width, viewport.height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDisable(GL_BLEND);
    g_gl.UseProgram(state->tone_program);
    henka_set_uniform_bool_owned(state->tone_program, &state->tone_shader_data,
        "weatherPresentationOnly", false);
    {
        const henka_scene_precipitation_desc* weather = &scene->precipitation;
        henka_set_uniform_vec4_owned(state->tone_program, &state->tone_shader_data, "precipitationStrength",
            use_precipitation && !clean_wet_surface_history ? (henka_vec4){weather->rain, weather->snow, weather->storm_strength, weather->storm_phase}
                              : (henka_vec4){0,0,0,0});
        if (use_precipitation)
        {
            /* The resolved surface uses the actual jittered projection for
             * depth/radiance. Independent moving precipitation must instead
             * use the canonical camera's rays: replaying the same phase may
             * not move rain, snow or lightning merely because a surface sample
             * advanced. Perspective depth Z is unchanged by the jitter. */
            henka_set_uniform_mat4_owned(state->tone_program, &state->tone_shader_data,
                "precipitationProjection", henka_camera_get_projection_matrix(&scene->camera));
            henka_set_uniform_vec3_owned(state->tone_program, &state->tone_shader_data, "precipitationCamera", scene->camera.position);
            henka_set_uniform_vec3_owned(state->tone_program, &state->tone_shader_data, "precipitationRight", henka_camera_get_right(&scene->camera));
            henka_set_uniform_vec3_owned(state->tone_program, &state->tone_shader_data, "precipitationUp", henka_camera_get_up(&scene->camera));
            henka_set_uniform_vec3_owned(state->tone_program, &state->tone_shader_data, "precipitationForward", henka_camera_get_forward(&scene->camera));
            henka_set_uniform_vec3_owned(state->tone_program, &state->tone_shader_data, "precipitationRainOffset", weather->rain_offset);
            henka_set_uniform_vec2_owned(state->tone_program, &state->tone_shader_data, "precipitationRainSlope",
                (henka_vec2){weather->wind.x/(float)HENKA_PRECIPITATION_RAIN_FALL_SPEED,
                    weather->wind.y/(float)HENKA_PRECIPITATION_RAIN_FALL_SPEED});
            if(weather->rain>0.0f)
                henka_set_uniform_vec3_owned(state->tone_program,&state->tone_shader_data,
                    "precipitationRainRadiance",henka_opengl_rain_radiance(scene));
            henka_set_uniform_vec3_owned(state->tone_program, &state->tone_shader_data, "precipitationSnowOffset", weather->snow_offset);
            const bool separate=weather->rain>0.0f && weather->snow>0.0f &&
                (weather->wind.x!=0.0f || weather->wind.y!=0.0f);
            henka_set_uniform_vec3_owned(state->tone_program,&state->tone_shader_data,"precipitationSamplePlanes",
                (henka_vec3){henka_weather_sample_planes[0],henka_weather_sample_planes[1],henka_weather_sample_planes[2]});
            henka_set_uniform_int_owned(state->tone_program,&state->tone_shader_data,"rainShelterTexture",8);
            henka_set_uniform_int_owned(state->tone_program,&state->tone_shader_data,"snowShelterTexture",separate?9:8);
            henka_set_uniform_mat4_owned(state->tone_program,&state->tone_shader_data,"rainShelterMatrix",state->weather_depth[0].matrix);
            henka_set_uniform_mat4_owned(state->tone_program,&state->tone_shader_data,"snowShelterMatrix",state->weather_depth[separate?1:0].matrix);
        }
    }
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "hdrTexture", 0);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "bloomTexture", 1);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "historyTexture", 2);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "historyDepthTexture", 6);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "motionTexture", 3);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "reactiveTexture", 5);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "depthTexture", 4);
    henka_set_uniform_int_owned(state->tone_program, &state->tone_shader_data, "roughnessTexture", 7);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "exposure", renderer->exposure);
    henka_set_uniform_mat4_owned(
        state->tone_program,
        &state->tone_shader_data,
        "projection",
        state->current_projection);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useBloom",
        use_rendered_post_processing && state->bloom_ready);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "bloomStrength", 0.14f);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useRenderedGrade",
        use_rendered_post_processing);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useTemporalHistory",
        use_temporal_history);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "temporalBlend", 0.08f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "sharpenStrength", 0.08f);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useMotionVectors",
        use_temporal_history &&
            state->hdr_motion_texture != 0U &&
            state->previous_view_projection_valid);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useReactiveMask",
        use_temporal_history &&
            state->hdr_reactive_texture != 0U);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useAmbientOcclusion",
        use_rendered_post_processing && state->hdr_depth_buffer != 0U);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "aoRadius", 1.25f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "aoThickness", 0.45f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "aoFalloff", 1.35f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "aoBias", 0.0025f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "aoIntensity", 0.35f);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useScreenSpaceIndirect",
        use_screen_space_indirect);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssgiRadius", 2.5f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssgiThickness", 1.5f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssgiIntensity", 0.04f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssgiMaxRadiance", 4.0f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssrThickness", 0.10f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssrMaxDistance", 8.0f);
    henka_set_uniform_float_owned(state->tone_program, &state->tone_shader_data, "ssrEdgeFade", 0.08f);
    henka_set_uniform_bool_owned(
        state->tone_program,
        &state->tone_shader_data,
        "useScreenSpaceReflections",
        state->screen_space_reflections_active);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, state->hdr_color_texture);
    g_gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D,
        use_rendered_post_processing && state->bloom_ready ? state->bloom_color_texture : 0U);
    g_gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(
        GL_TEXTURE_2D,
        use_temporal_history ?
            state->temporal_history_texture :
            0U);
    g_gl.ActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, state->hdr_motion_texture);
    g_gl.ActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, state->hdr_depth_buffer);
    g_gl.ActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D,
        use_rendered_post_processing && state->hdr_reactive_texture != 0U ?
        state->hdr_reactive_texture : 0U);
    g_gl.ActiveTexture(GL_TEXTURE6);
    glBindTexture(
        GL_TEXTURE_2D,
        use_temporal_history ?
            state->temporal_history_depth_texture :
            0U);
    g_gl.ActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_2D,
        state->screen_space_reflections_active ?
            state->hdr_roughness_texture :
            0U);
    g_gl.ActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, use_precipitation ? state->weather_depth[0].texture : 0U);
    g_gl.ActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_2D, use_precipitation ? state->weather_depth[1].texture : 0U);
    g_gl.BindVertexArray(state->tone_vertex_array);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    if (clean_wet_surface_history)
    {
        /* First draw is weather-free, including any prior clean history.
         * Copy before overlay; no new target, no feedback into history. */
        surface_history_committed = henka_opengl_commit_surface_history(
            renderer, state, viewport, previous_active_texture);
        const henka_scene_precipitation_desc* weather = &scene->precipitation;
        henka_set_uniform_vec4_owned(state->tone_program, &state->tone_shader_data,
            "precipitationStrength", (henka_vec4){weather->rain, weather->snow,
                weather->storm_strength, weather->storm_phase});
        henka_set_uniform_bool_owned(state->tone_program, &state->tone_shader_data,
            "useTemporalHistory", false);
        henka_set_uniform_bool_owned(state->tone_program, &state->tone_shader_data,
            "weatherPresentationOnly", surface_history_committed);
        g_gl.ActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D, surface_history_committed ?
            state->temporal_history_texture : 0U);
        /* Failure preserves the old complete weather presentation path,
         * never reads a failed history copy, and marks fallback. */
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    g_gl.BindVertexArray(0);
    g_gl.ActiveTexture(GL_TEXTURE9);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE8);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_2D, 0U);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    g_gl.UseProgram(0);
    if (use_precipitation)
    {
        if (!surface_history_committed)
        {
            state->temporal_history_valid = false;
            state->temporal_fallback_active = true;
        }
        return;
    }
    if (henka_temporal_history_should_commit(
            use_rendered_post_processing,
            state->temporal_history_ready,
            state->temporal_history_width,
            state->temporal_history_height,
            viewport.width,
            viewport.height))
    {
        (void)henka_opengl_commit_surface_history(
            renderer, state, viewport, previous_active_texture);
    }
}
henka_result henka_opengl_renderer_create(struct henka_renderer* renderer, struct henka_platform* platform, bool enable_vsync)
{
    henka_opengl_renderer_state* state;
    int framebuffer_height;
    int framebuffer_width;
    henka_result result;

    if (renderer == NULL || platform == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    result = henka_renderer_configure_gl_attributes();
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    state = henka_calloc(1U, sizeof(*state));
    if (state == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    state->window = henka_platform_get_sdl_window(platform);
    state->gl_context = SDL_GL_CreateContext(state->window);
    if (state->gl_context == NULL)
    {
        HENKA_LOG_ERROR("SDL_GL_CreateContext failed: %s", SDL_GetError());
        henka_free(state);
        return HENKA_ERROR_RENDERER;
    }

    if (!SDL_GL_MakeCurrent(state->window, state->gl_context))
    {
        HENKA_LOG_ERROR("SDL_GL_MakeCurrent failed: %s", SDL_GetError());
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        return HENKA_ERROR_RENDERER;
    }

    if (!henka_opengl_log_capability_probe(&renderer->graphics_limits))
    {
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        return HENKA_ERROR_RENDERER;
    }

    renderer->backend_state = state;
    renderer->platform = platform;
    renderer->graphics_limits_known = true;

    if (!henka_opengl_load_functions())
    {
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        renderer->backend_state = NULL;
        return HENKA_ERROR_RENDERER;
    }
    if (g_gl.GenQueries != NULL && g_gl.DeleteQueries != NULL &&
        g_gl.BeginQuery != NULL && g_gl.EndQuery != NULL &&
        g_gl.GetQueryObjectiv != NULL && g_gl.GetQueryObjectui64v != NULL)
    {
        g_gl.GenQueries(1, &state->scene_gpu_query);
        state->gpu_timing_available = state->scene_gpu_query != 0U;
    }

    if (henka_platform_get_framebuffer_size(platform, &framebuffer_width, &framebuffer_height))
    {
        renderer->framebuffer_width = framebuffer_width;
        renderer->framebuffer_height = framebuffer_height;
        renderer->scene_viewport = (henka_viewport){0, 0, framebuffer_width, framebuffer_height};
        renderer->scene_view.viewport = renderer->scene_viewport;
        glViewport(0, 0, framebuffer_width, framebuffer_height);
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glEnable(GL_TEXTURE_CUBE_MAP_SEAMLESS);
    if (glIsEnabled(GL_TEXTURE_CUBE_MAP_SEAMLESS) != GL_TRUE)
    {
        HENKA_LOG_ERROR("could not enable OpenGL cubemap seamless filtering");
        if (state->scene_gpu_query != 0U && g_gl.DeleteQueries != NULL)
        {
            g_gl.DeleteQueries(1, &state->scene_gpu_query);
        }
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        renderer->backend_state = NULL;
        return HENKA_ERROR_RENDERER;
    }
    HENKA_LOG_INFO("HENKA_OPENGL_CUBEMAP_SEAMLESS status=PASS");

    henka_opengl_measure_local_light_capacity(state);
    result = henka_opengl_renderer_set_vsync(renderer, enable_vsync);
    if (result != HENKA_SUCCESS)
    {
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        renderer->backend_state = NULL;
        return result;
    }

    result = henka_opengl_renderer_create_ui_resources(
        &state->ui_program,
        &state->ui_vertex_array,
        &state->ui_vertex_buffer);
    if (result != HENKA_SUCCESS)
    {
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        renderer->backend_state = NULL;
        return result;
    }

    result = henka_opengl_renderer_create_viewport_program(
        &state->viewport_program);
    if (result == HENKA_SUCCESS)
    {
        static const char* viewport_uniforms[] =
        {
            "model", "view", "projection", "baseColor", "baseColorTexture",
            "useTexture", "lightDirection", "ambientColor", "useLighting"
        };
        if (!henka_populate_shader_location_table(
                state->viewport_program,
                "viewport",
                HENKA_SHADER_CONTRACT_SOLID,
                1U,
                viewport_uniforms,
                sizeof(viewport_uniforms) / sizeof(viewport_uniforms[0]),
                &state->viewport_shader_data))
        {
            result = HENKA_ERROR_RENDERER;
        }
    }
    if (result != HENKA_SUCCESS)
    {
        g_gl.DeleteBuffers(1, &state->ui_vertex_buffer);
        g_gl.DeleteVertexArrays(1, &state->ui_vertex_array);
        g_gl.DeleteProgram(state->ui_program);
        if (state->scene_gpu_query != 0U)
            g_gl.DeleteQueries(1, &state->scene_gpu_query);
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        renderer->backend_state = NULL;
        return result;
    }

    result = henka_opengl_create_render_programs(state);
    if (result != HENKA_SUCCESS ||
        henka_opengl_create_hdr_target(
            state,
            renderer->scene_viewport.width,
            renderer->scene_viewport.height) != HENKA_SUCCESS ||
        henka_opengl_create_bloom_target(
            state,
            renderer->scene_viewport.width,
            renderer->scene_viewport.height) != HENKA_SUCCESS ||
        henka_opengl_create_shadow_target(state, 1024) != HENKA_SUCCESS ||
        henka_opengl_create_cascade_shadow_target(state, 1024) != HENKA_SUCCESS ||
        henka_opengl_create_local_shadow_target(state, 512) != HENKA_SUCCESS ||
        henka_opengl_create_point_shadow_target(state, 256) != HENKA_SUCCESS)
    {
        henka_opengl_delete_hdr_target(state);
        henka_opengl_delete_bloom_target(state);
        henka_opengl_delete_temporal_history(state);
        henka_opengl_delete_shadow_target(state);
        henka_opengl_delete_cascade_shadow_target(state);
        henka_opengl_delete_local_shadow_target(state);
        henka_opengl_delete_point_shadow_target(state);
        henka_opengl_delete_weather_target(state,&state->weather_depth[0]);
        henka_opengl_delete_weather_target(state,&state->weather_depth[1]);
        henka_opengl_delete_dynamic_ibl(state);
        henka_opengl_delete_ibl_resources(state);
        henka_opengl_delete_ibl_brdf_lut(state);
        henka_opengl_delete_reflection_probe_resources(state);
        if (state->shadow_program != 0U) g_gl.DeleteProgram(state->shadow_program);
        if (state->tone_program != 0U) g_gl.DeleteProgram(state->tone_program);
        if (state->bloom_blur_program != 0U) g_gl.DeleteProgram(state->bloom_blur_program);
        if (state->bloom_extract_program != 0U) g_gl.DeleteProgram(state->bloom_extract_program);
        if (state->ibl_brdf_program != 0U) g_gl.DeleteProgram(state->ibl_brdf_program);
        if (state->ibl_prefilter_program != 0U) g_gl.DeleteProgram(state->ibl_prefilter_program);
        if (state->ibl_irradiance_program != 0U) g_gl.DeleteProgram(state->ibl_irradiance_program);
        if (state->ibl_conversion_program != 0U) g_gl.DeleteProgram(state->ibl_conversion_program);
        if (state->environment_program != 0U) g_gl.DeleteProgram(state->environment_program);
        if (state->tone_vertex_array != 0U) g_gl.DeleteVertexArrays(1, &state->tone_vertex_array);
        g_gl.DeleteProgram(state->viewport_program);
        g_gl.DeleteBuffers(1, &state->ui_vertex_buffer);
        g_gl.DeleteVertexArrays(1, &state->ui_vertex_array);
        g_gl.DeleteProgram(state->ui_program);
        if (state->scene_gpu_query != 0U)
            g_gl.DeleteQueries(1, &state->scene_gpu_query);
        SDL_GL_DestroyContext(state->gl_context);
        henka_free(state);
        renderer->backend_state = NULL;
        return HENKA_ERROR_RENDERER;
    }

    if (henka_opengl_create_temporal_history(
            state,
            renderer->scene_viewport.width,
            renderer->scene_viewport.height) != HENKA_SUCCESS)
    {
        HENKA_LOG_WARN("temporal history allocation failed; presentation will use the non-temporal path");
    }

    state->instancing_available =
        g_gl.DisableVertexAttribArray != NULL &&
        g_gl.VertexAttribDivisor != NULL &&
        g_gl.DrawElementsInstanced != NULL;
    if (state->instancing_available)
    {
        g_gl.GenBuffers(1, &state->instance_buffer);
        if (state->instance_buffer != 0U)
        {
            g_gl.BindBuffer(GL_ARRAY_BUFFER, state->instance_buffer);
            g_gl.BufferData(
                GL_ARRAY_BUFFER,
                (GLsizeiptr)sizeof(state->instance_data),
                NULL,
                GL_STREAM_DRAW);
            g_gl.BindBuffer(GL_ARRAY_BUFFER, 0U);
            henka_opengl_memory_add_category(
                state,
                &state->tracked_render_target_bytes,
                (uint64_t)sizeof(state->instance_data));
        }
        else
        {
            state->instancing_available = false;
        }
    }
    if (g_gl.GenQueries != NULL && g_gl.DeleteQueries != NULL &&
        g_gl.BeginQuery != NULL && g_gl.EndQuery != NULL &&
        g_gl.GetQueryObjectiv != NULL)
    {
        g_gl.GenQueries(
            HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY,
            state->occlusion_queries);
    }

    HENKA_LOG_INFO("renderer initialized with OpenGL backend");
    return HENKA_SUCCESS;
}

void henka_opengl_renderer_destroy(struct henka_renderer* renderer)
{
    henka_opengl_renderer_state* state;
    size_t index;
    bool main_context_current;

    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (state->tool_targets[index].id != HENKA_INVALID_WINDOW_ID)
        {
            henka_opengl_renderer_destroy_tool_window_target(
                renderer,
                state->tool_targets[index].id);
        }
    }

    main_context_current =
        SDL_GL_MakeCurrent(state->window, state->gl_context);
    if (!main_context_current)
    {
        HENKA_LOG_WARN(
            "could not make the main OpenGL context current during renderer destruction: %s",
            SDL_GetError());
    }
    else
    {
        if (state->ui_font.texture != 0U)
        {
            glDeleteTextures(1, &state->ui_font.texture);
        }
        if (state->ui_font.retired_texture != 0U)
        {
            glDeleteTextures(1, &state->ui_font.retired_texture);
        }
        if (state->viewport_program != 0U)
        {
            g_gl.DeleteProgram(state->viewport_program);
        }
        henka_opengl_delete_hdr_target(state);
        henka_opengl_delete_bloom_target(state);
        henka_opengl_delete_temporal_history(state);
        henka_opengl_delete_shadow_target(state);
        henka_opengl_delete_cascade_shadow_target(state);
        henka_opengl_delete_local_shadow_target(state);
        henka_opengl_delete_point_shadow_target(state);
        henka_opengl_delete_weather_target(state,&state->weather_depth[0]);
        henka_opengl_delete_weather_target(state,&state->weather_depth[1]);
        henka_opengl_delete_dynamic_ibl(state);
        henka_opengl_delete_ibl_resources(state);
        henka_opengl_delete_ibl_brdf_lut(state);
        henka_opengl_delete_reflection_probe_resources(state);
        if (state->tone_program != 0U)
        {
            g_gl.DeleteProgram(state->tone_program);
        }
        if (state->bloom_blur_program != 0U)
        {
            g_gl.DeleteProgram(state->bloom_blur_program);
        }
        if (state->bloom_extract_program != 0U)
        {
            g_gl.DeleteProgram(state->bloom_extract_program);
        }
        if (state->ibl_brdf_program != 0U)
        {
            g_gl.DeleteProgram(state->ibl_brdf_program);
        }
        if (state->ibl_prefilter_program != 0U)
        {
            g_gl.DeleteProgram(state->ibl_prefilter_program);
        }
        if (state->ibl_irradiance_program != 0U)
        {
            g_gl.DeleteProgram(state->ibl_irradiance_program);
        }
        if (state->ibl_conversion_program != 0U)
        {
            g_gl.DeleteProgram(state->ibl_conversion_program);
        }
        if (state->environment_program != 0U)
        {
            g_gl.DeleteProgram(state->environment_program);
        }
        if (state->shadow_program != 0U)
        {
            g_gl.DeleteProgram(state->shadow_program);
        }
        if (state->tone_vertex_array != 0U)
        {
            g_gl.DeleteVertexArrays(1, &state->tone_vertex_array);
        }
        if (state->sprite2d_buffer != 0U)
        {
            g_gl.DeleteBuffers(1, &state->sprite2d_buffer);
            henka_opengl_memory_remove_category(state, &state->tracked_mesh_bytes,
                (uint64_t)(1024U * 6U * sizeof(henka_sprite2d_vertex)));
        }
        if (state->sprite2d_vao != 0U) g_gl.DeleteVertexArrays(1, &state->sprite2d_vao);
        if (state->sprite2d_program != 0U) g_gl.DeleteProgram(state->sprite2d_program);
        if (state->ui_vertex_buffer != 0U)
        {
            g_gl.DeleteBuffers(1, &state->ui_vertex_buffer);
        }
        if (state->ui_vertex_array != 0U)
        {
            g_gl.DeleteVertexArrays(1, &state->ui_vertex_array);
        }
        if (state->ui_program != 0U)
        {
            g_gl.DeleteProgram(state->ui_program);
        }
        if (state->scene_gpu_query != 0U)
        {
            g_gl.DeleteQueries(1, &state->scene_gpu_query);
        }
        if(state->extended_light_buffer){
            henka_opengl_memory_remove_category(state,&state->tracked_render_target_bytes,
                (uint64_t)(state->extended_light_capacity*HENKA_EXTENDED_LIGHT_FLOATS*sizeof(float)));
            g_gl.DeleteBuffers(1,&state->extended_light_buffer);
        }
        if(state->spot_cutoff_buffer){
            henka_opengl_memory_remove_category(state,&state->tracked_render_target_bytes,
                (uint64_t)(state->spot_cutoff_capacity*HENKA_SPOT_CUTOFF_FLOATS*sizeof(float)));
            g_gl.DeleteBuffers(1,&state->spot_cutoff_buffer);
        }
        if (state->instance_buffer != 0U)
        {
            henka_opengl_memory_remove_category(
                state,
                &state->tracked_render_target_bytes,
                (uint64_t)sizeof(state->instance_data));
            g_gl.DeleteBuffers(1, &state->instance_buffer);
        }
        if (state->occlusion_queries[0] != 0U && g_gl.DeleteQueries != NULL)
        {
            g_gl.DeleteQueries(
                HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY,
                state->occlusion_queries);
        }
    }

    if (state->gl_context != NULL)
    {
        SDL_GL_DestroyContext(state->gl_context);
    }

    henka_free(state->sprite2d_vertices);
    henka_free(state->extended_light_staging);
    henka_free(state->spot_cutoff_staging);
    henka_free(state);
    renderer->backend_state = NULL;
}

henka_result henka_opengl_renderer_begin_frame(struct henka_renderer* renderer)
{
    henka_opengl_renderer_state* state;
    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    if (!SDL_GL_MakeCurrent(state->window, state->gl_context))
    {
        HENKA_LOG_ERROR("SDL_GL_MakeCurrent failed during begin frame: %s", SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }

    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    return HENKA_SUCCESS;
}

henka_result henka_opengl_renderer_abort_frame(
    struct henka_renderer* renderer)
{
    henka_opengl_renderer_state* state;

    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    if (!SDL_GL_MakeCurrent(state->window, state->gl_context))
    {
        HENKA_LOG_ERROR(
            "SDL_GL_MakeCurrent failed during frame abort: %s",
            SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }

    g_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
    g_gl.BindVertexArray(0);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0U);
    henka_opengl_reset_frame_texture_bindings();
    g_gl.UseProgram(0);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    return HENKA_SUCCESS;
}

void henka_opengl_renderer_clear_frame(struct henka_renderer* renderer)
{
    henka_apply_full_framebuffer_viewport(renderer);
    glClearColor(0.08f, 0.09f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}

static bool henka_opengl_bounds_in_camera(
    const henka_camera* camera,
    henka_mat4 view,
    henka_bounds bounds)
{
    henka_vec3 center;
    float radius;
    float view_depth;
    float vertical_limit;
    float horizontal_limit;

    if (camera == NULL ||
        !isfinite(bounds.center.x) || !isfinite(bounds.center.y) || !isfinite(bounds.center.z) ||
        !isfinite(bounds.extents.x) || !isfinite(bounds.extents.y) || !isfinite(bounds.extents.z) ||
        bounds.extents.x < 0.0f || bounds.extents.y < 0.0f || bounds.extents.z < 0.0f)
    {
        return true;
    }

    center.x = view.m[0] * bounds.center.x + view.m[4] * bounds.center.y + view.m[8] * bounds.center.z + view.m[12];
    center.y = view.m[1] * bounds.center.x + view.m[5] * bounds.center.y + view.m[9] * bounds.center.z + view.m[13];
    center.z = view.m[2] * bounds.center.x + view.m[6] * bounds.center.y + view.m[10] * bounds.center.z + view.m[14];
    radius = sqrtf(
        bounds.extents.x * bounds.extents.x +
        bounds.extents.y * bounds.extents.y +
        bounds.extents.z * bounds.extents.z);
    if (!isfinite(center.x) || !isfinite(center.y) || !isfinite(center.z) || !isfinite(radius))
    {
        return true;
    }

    view_depth = -center.z;
    if (view_depth + radius < camera->near_plane || view_depth - radius > camera->far_plane)
    {
        return false;
    }
    if (camera->projection_mode == HENKA_CAMERA_PROJECTION_ORTHOGRAPHIC)
    {
        vertical_limit = camera->orthographic_height * 0.5f;
        horizontal_limit = vertical_limit * camera->aspect_ratio;
    }
    else
    {
        float half_fov_tangent = tanf(camera->field_of_view_radians * 0.5f);
        if (!isfinite(half_fov_tangent) || half_fov_tangent <= 0.0f)
        {
            return true;
        }
        vertical_limit = fmaxf(view_depth, camera->near_plane) * half_fov_tangent;
        horizontal_limit = vertical_limit * camera->aspect_ratio;
    }
    if (!isfinite(vertical_limit) || !isfinite(horizontal_limit) ||
        horizontal_limit <= 0.0f || vertical_limit <= 0.0f)
    {
        return true;
    }
    return fabsf(center.x) <= horizontal_limit + radius &&
        fabsf(center.y) <= vertical_limit + radius;
}

static float henka_opengl_entity_view_depth(
    const henka_scene* scene,
    henka_mat4 view,
    size_t index)
{
    const henka_scene_entity_record* entity;
    henka_bounds bounds;
    henka_entity entity_id;
    henka_vec3 center;
    float depth;

    entity = &scene->entities[index];
    center = entity->transform.position;
    if (entity->has_local_bounds)
    {
        entity_id = henka_scene_get_entity_at_storage_index(scene, index);
        if (entity_id != HENKA_INVALID_ENTITY &&
            henka_scene_get_entity_world_bounds(scene, entity_id, &bounds) == HENKA_SUCCESS)
        {
            center = bounds.center;
        }
    }
    depth = -(view.m[2] * center.x +
        view.m[6] * center.y +
        view.m[10] * center.z +
        view.m[14]);
    return isfinite(depth) ? depth : 0.0f;
}

static bool henka_opengl_transparent_item_is_nearer(
    henka_opengl_transparent_sort_item left,
    henka_opengl_transparent_sort_item right)
{
    if (left.view_depth != right.view_depth)
    {
        return left.view_depth < right.view_depth;
    }
    return left.entity_index > right.entity_index;
}

static void henka_opengl_transparent_sift_down(
    henka_opengl_transparent_sort_item* items,
    size_t count,
    size_t root)
{
    size_t child;
    henka_opengl_transparent_sort_item temporary;

    for (;;)
    {
        if (root > (SIZE_MAX - 1U) / 2U)
        {
            return;
        }
        child = root * 2U + 1U;
        if (child >= count)
        {
            return;
        }
        if (child + 1U < count &&
            henka_opengl_transparent_item_is_nearer(items[child + 1U], items[child]))
        {
            ++child;
        }
        if (!henka_opengl_transparent_item_is_nearer(items[child], items[root]))
        {
            return;
        }
        temporary = items[root];
        items[root] = items[child];
        items[child] = temporary;
        root = child;
    }
}

static void henka_opengl_sort_transparent_items(
    henka_opengl_transparent_sort_item* items,
    size_t count)
{
    size_t index;
    henka_opengl_transparent_sort_item temporary;

    if (items == NULL || count < 2U)
    {
        return;
    }
    for (index = count / 2U; index > 0U; --index)
    {
        henka_opengl_transparent_sift_down(items, count, index - 1U);
    }
    for (index = count; index > 1U; --index)
    {
        temporary = items[0U];
        items[0U] = items[index - 1U];
        items[index - 1U] = temporary;
        henka_opengl_transparent_sift_down(items, index - 1U, 0U);
    }
}

static bool henka_opengl_mesh_requires_material_sections(const henka_mesh* mesh)
{
    uint32_t part_index;

    if (mesh == NULL)
    {
        return false;
    }
    for (part_index = 0U; part_index < mesh->part_count; ++part_index)
    {
        const henka_mesh_part* part = &mesh->parts[part_index];
        size_t section_index;
        for (section_index = 0U;
             part->draw_sections != NULL && section_index < part->draw_section_count;
             ++section_index)
        {
            const henka_mesh_draw_section* section = &part->draw_sections[section_index];
            /* Default-only import metadata does not need section-scoped draws.
             * Keep the existing whole-mesh path (including occlusion queries)
             * unless a section actually selects a non-default material. */
            if (section->material_slot_id != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID ||
                section->material_asset != NULL)
            {
                return true;
            }
        }
    }
    return false;
}

static size_t henka_opengl_mesh_draw_item_count(const henka_mesh* mesh)
{
    size_t draw_item_count = 0U;
    uint32_t part_index;

    if (mesh == NULL)
    {
        return 0U;
    }
    for (part_index = 0U; part_index < mesh->part_count; ++part_index)
    {
        const henka_mesh_part* part = &mesh->parts[part_index];
        const size_t part_draw_item_count = part->draw_sections != NULL &&
            part->draw_section_count > 0U ? part->draw_section_count : 1U;
        if (part_draw_item_count > SIZE_MAX - draw_item_count)
        {
            return 0U;
        }
        draw_item_count += part_draw_item_count;
    }
    return draw_item_count;
}

static bool henka_opengl_mesh_get_draw_item(
    const henka_mesh* mesh,
    size_t draw_item_index,
    uint32_t* out_part_index,
    const henka_mesh_draw_section** out_section)
{
    uint32_t part_index;

    if (out_part_index != NULL)
    {
        *out_part_index = UINT32_MAX;
    }
    if (out_section != NULL)
    {
        *out_section = NULL;
    }
    if (mesh == NULL || out_part_index == NULL || out_section == NULL)
    {
        return false;
    }
    for (part_index = 0U; part_index < mesh->part_count; ++part_index)
    {
        const henka_mesh_part* part = &mesh->parts[part_index];
        const size_t part_draw_item_count = part->draw_sections != NULL &&
            part->draw_section_count > 0U ? part->draw_section_count : 1U;
        if (draw_item_index < part_draw_item_count)
        {
            *out_part_index = part_index;
            if (part->draw_sections != NULL && part->draw_section_count > 0U)
            {
                *out_section = &part->draw_sections[draw_item_index];
            }
            return true;
        }
        draw_item_index -= part_draw_item_count;
    }
    return false;
}

static bool henka_opengl_mesh_has_blended_draw_material(
    const henka_mesh* mesh,
    const henka_material* fallback_material)
{
    uint32_t part_index;

    if (mesh == NULL || fallback_material == NULL)
    {
        return false;
    }
    for (part_index = 0U; part_index < mesh->part_count; ++part_index)
    {
        const henka_mesh_part* part = &mesh->parts[part_index];
        size_t section_index;
        if (part->draw_sections == NULL || part->draw_section_count == 0U)
        {
            if (fallback_material->shader != NULL &&
                fallback_material->alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED)
            {
                return true;
            }
            continue;
        }
        for (section_index = 0U; section_index < part->draw_section_count; ++section_index)
        {
            const henka_material_asset* material_asset =
                part->draw_sections[section_index].material_asset;
            const henka_material* material = material_asset != NULL ?
                &material_asset->material : fallback_material;
            if (material->shader != NULL &&
                material->alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED)
            {
                return true;
            }
        }
    }
    return false;
}

static bool henka_opengl_entity_has_blended_draw_material(
    const henka_scene_entity_record* entity)
{
    uint32_t lod_index;
    const uint32_t lod_count = entity != NULL &&
        entity->lod.level_count < HENKA_SCENE_MAX_LOD_LEVELS ?
        entity->lod.level_count : HENKA_SCENE_MAX_LOD_LEVELS;

    if (entity == NULL || !entity->active || !entity->visible ||
        !entity->renderer_enabled || entity->mesh == NULL)
    {
        return false;
    }
    if (entity->material_asset_overridden)
    {
        return entity->material.shader != NULL &&
            entity->material.alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED;
    }
    if (henka_opengl_mesh_has_blended_draw_material(entity->mesh, &entity->material))
    {
        return true;
    }
    for (lod_index = 0U; lod_index < lod_count; ++lod_index)
    {
        if (henka_opengl_mesh_has_blended_draw_material(
                entity->lod.meshes[lod_index], &entity->material))
        {
            return true;
        }
    }
    return false;
}
static void henka_opengl_prepare_transparent_sort(
    henka_opengl_renderer_state* state,
    const henka_scene* scene,
    henka_mat4 view)
{
    size_t index;

    state->transparent_sort_count = 0U;
    state->transparent_sort_enabled = true;
    state->transparent_sort_overflow_entities = 0U;
    for (index = 0U; index < scene->entity_capacity; ++index)
    {
        const henka_scene_entity_record* entity = &scene->entities[index];

        if (!henka_opengl_entity_has_blended_draw_material(entity))
        {
            continue;
        }
        if (state->transparent_sort_count >= HENKA_OPENGL_TRANSPARENT_SORT_CAPACITY)
        {
            state->transparent_sort_enabled = false;
            if (state->transparent_sort_overflow_entities < UINT32_MAX)
            {
                ++state->transparent_sort_overflow_entities;
            }
            continue;
        }
        state->transparent_sort_items[state->transparent_sort_count++] =
            (henka_opengl_transparent_sort_item){
                index,
                henka_opengl_entity_view_depth(scene, view, index)};
    }

    henka_opengl_sort_transparent_items(
        state->transparent_sort_items,
        state->transparent_sort_count);
}

static bool henka_opengl_select_reflection_probes(
    const henka_scene* scene,
    henka_vec3 position,
    henka_scene_reflection_probe_desc* out_primary,
    henka_scene_reflection_probe_desc* out_secondary,
    uint32_t* out_primary_index,
    uint32_t* out_secondary_index,
    float* out_secondary_weight)
{
    bool found = false;
    bool secondary_found = false;
    float best_score = FLT_MAX;
    float secondary_score = FLT_MAX;
    uint32_t best_index = UINT32_MAX;
    uint32_t secondary_index = UINT32_MAX;
    henka_scene_reflection_probe_desc best_probe = {0};
    henka_scene_reflection_probe_desc secondary_probe = {0};
    uint32_t index;

    if (out_primary != NULL) *out_primary = (henka_scene_reflection_probe_desc){0};
    if (out_secondary != NULL) *out_secondary = (henka_scene_reflection_probe_desc){0};
    if (out_primary_index != NULL) *out_primary_index = UINT32_MAX;
    if (out_secondary_index != NULL) *out_secondary_index = UINT32_MAX;
    if (out_secondary_weight != NULL) *out_secondary_weight = 0.0f;
    if (scene == NULL || out_primary == NULL || out_secondary == NULL ||
        out_primary_index == NULL || out_secondary_index == NULL ||
        out_secondary_weight == NULL)
    {
        return false;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        const henka_scene_reflection_probe_desc* probe;
        henka_vec3 offset;
        float normalized_distance;
        float score;

        if (!scene->reflection_probe_active[index] ||
            !scene->reflection_probes[index].enabled)
        {
            continue;
        }
        probe = &scene->reflection_probes[index];
        offset = (henka_vec3){
            position.x - probe->position.x,
            position.y - probe->position.y,
            position.z - probe->position.z};
        if (fabsf(offset.x) > probe->extents.x ||
            fabsf(offset.y) > probe->extents.y ||
            fabsf(offset.z) > probe->extents.z)
        {
            continue;
        }
        normalized_distance =
            (offset.x * offset.x) / (probe->extents.x * probe->extents.x) +
            (offset.y * offset.y) / (probe->extents.y * probe->extents.y) +
            (offset.z * offset.z) / (probe->extents.z * probe->extents.z);
        score = normalized_distance / fmaxf(probe->influence, 0.0001f);
        if (!isfinite(score))
        {
            continue;
        }
        if (!found || score < best_score - 0.000001f ||
            (fabsf(score - best_score) <= 0.000001f && index < best_index))
        {
            if (found)
            {
                secondary_found = true;
                secondary_score = best_score;
                secondary_index = best_index;
                secondary_probe = best_probe;
            }
            found = true;
            best_score = score;
            best_index = index;
            best_probe = *probe;
        }
        else if (!secondary_found || score < secondary_score - 0.000001f ||
            (fabsf(score - secondary_score) <= 0.000001f && index < secondary_index))
        {
            secondary_found = true;
            secondary_score = score;
            secondary_index = index;
            secondary_probe = *probe;
        }
    }
    if (!found)
    {
        return false;
    }
    *out_primary = best_probe;
    *out_primary_index = best_index;
    if (secondary_found)
    {
        float primary_weight = 1.0f / fmaxf(best_score, 0.0001f);
        float secondary_weight = 1.0f / fmaxf(secondary_score, 0.0001f);
        float weight_sum = primary_weight + secondary_weight;
        if (isfinite(weight_sum) && weight_sum > 0.0f)
        {
            *out_secondary_weight = fminf(
                fmaxf(secondary_weight / weight_sum, 0.0f), 1.0f);
        }
        *out_secondary = secondary_probe;
        *out_secondary_index = secondary_index;
    }
    return found;
}

static bool henka_opengl_ensure_reflection_probe_target(
    henka_opengl_renderer_state* state)
{
    GLuint framebuffer;
    GLuint depth_buffer;
    bool created_framebuffer = false;
    bool created_depth_buffer = false;
    bool depth_storage_valid = true;
    bool depth_memory_added = false;
    GLint previous_renderbuffer = 0;

    if (state == NULL)
    {
        return false;
    }
    framebuffer = state->reflection_probe_framebuffer;
    depth_buffer = state->reflection_probe_depth_buffer;
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &previous_renderbuffer);
    if (framebuffer == 0U)
    {
        g_gl.GenFramebuffers(1, &framebuffer);
        created_framebuffer = true;
    }
    if (depth_buffer == 0U)
    {
        g_gl.GenRenderbuffers(1, &depth_buffer);
        created_depth_buffer = true;
        if (depth_buffer != 0U)
        {
            g_gl.BindRenderbuffer(GL_RENDERBUFFER, depth_buffer);
            while (glGetError() != GL_NO_ERROR) {}
            g_gl.RenderbufferStorage(
                GL_RENDERBUFFER,
                GL_DEPTH_COMPONENT24,
                HENKA_REFLECTION_PROBE_RESOLUTION,
                HENKA_REFLECTION_PROBE_RESOLUTION);
            depth_storage_valid = glGetError() == GL_NO_ERROR;
            if (depth_storage_valid)
            {
                henka_opengl_memory_add_category(
                    state,
                    &state->tracked_render_target_bytes,
                    (uint64_t)HENKA_REFLECTION_PROBE_RESOLUTION *
                        (uint64_t)HENKA_REFLECTION_PROBE_RESOLUTION * 4U);
                depth_memory_added = true;
            }
        }
    }
    g_gl.BindRenderbuffer(GL_RENDERBUFFER, (GLuint)previous_renderbuffer);
    if (framebuffer == 0U || depth_buffer == 0U || !depth_storage_valid)
    {
        if (created_framebuffer && framebuffer != 0U)
        {
            g_gl.DeleteFramebuffers(1, &framebuffer);
        }
        if (created_depth_buffer && depth_buffer != 0U)
        {
            g_gl.DeleteRenderbuffers(1, &depth_buffer);
            if (depth_memory_added)
            {
                henka_opengl_memory_remove_category(
                    state,
                    &state->tracked_render_target_bytes,
                    (uint64_t)HENKA_REFLECTION_PROBE_RESOLUTION *
                        (uint64_t)HENKA_REFLECTION_PROBE_RESOLUTION * 4U);
            }
        }
        return false;
    }
    state->reflection_probe_framebuffer = framebuffer;
    state->reflection_probe_depth_buffer = depth_buffer;
    return true;
}

static bool henka_opengl_allocate_reflection_probe_cube(
    GLuint* out_texture,
    int levels)
{
    GLuint texture = 0U;
    henka_opengl_texture_binding_state texture_state = {0};
    bool valid = false;
    int face;

    if (out_texture == NULL || levels <= 0 ||
        levels > HENKA_REFLECTION_PROBE_PREFILTER_LEVELS)
    {
        return false;
    }
    *out_texture = 0U;
    henka_opengl_discard_prior_texture_errors("reflection-probe cube texture allocation");
    henka_opengl_capture_texture_binding_state(&texture_state);
    glGenTextures(1, &texture);
    if (texture == 0U)
        goto cleanup;
    glBindTexture(GL_TEXTURE_CUBE_MAP, texture);
    glTexParameteri(
        GL_TEXTURE_CUBE_MAP,
        GL_TEXTURE_MIN_FILTER,
        levels > 1 ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAX_LEVEL,
        levels - 1);
    for (int mip = 0; mip < levels; ++mip)
    {
        int resolution = HENKA_REFLECTION_PROBE_RESOLUTION >> mip;
        if (resolution < 1)
            resolution = 1;
        for (face = 0; face < 6; ++face)
        {
            glTexImage2D(
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                mip,
                GL_RGBA16F,
                resolution,
                resolution,
                0,
                GL_RGBA,
                GL_HALF_FLOAT,
                NULL);
            if (henka_opengl_collect_texture_errors("reflection-probe cube texture storage") != HENKA_SUCCESS)
                goto cleanup;
        }
    }

    valid = true;

cleanup:
    if (!valid && texture != 0U)
    {
        glDeleteTextures(1, &texture);
        texture = 0U;
        (void)henka_opengl_collect_texture_errors("failed reflection-probe cube texture cleanup");
    }
    henka_opengl_restore_texture_binding_state(&texture_state);
    *out_texture = texture;
    return valid;
}

static bool henka_opengl_prefilter_reflection_probe(
    henka_opengl_renderer_state* state,
    GLuint source_texture,
    GLuint destination_texture)
{
    static const henka_vec3 face_directions[6] =
    {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}
    };
    static const henka_vec3 face_ups[6] =
    {
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}
    };
    GLint previous_framebuffer = 0;
    GLint previous_renderbuffer = 0;
    GLint previous_program = 0;
    GLint previous_vertex_array = 0;
    GLint previous_draw_buffer = GL_BACK;
    GLint previous_read_buffer = GL_BACK;
    GLint previous_viewport[4] = {0, 0, 0, 0};
    henka_opengl_texture_binding_state texture_state = {0};
    bool success = false;
    int mip;
    int face;

    if (state == NULL || source_texture == 0U || destination_texture == 0U ||
        source_texture == destination_texture ||
        state->reflection_probe_framebuffer == 0U ||
        state->ibl_prefilter_program == 0U || state->tone_vertex_array == 0U)
    {
        return false;
    }
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &previous_renderbuffer);
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous_program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vertex_array);
    glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    glGetIntegerv(GL_VIEWPORT, previous_viewport);
    henka_opengl_capture_texture_binding_state(&texture_state);
    while (glGetError() != GL_NO_ERROR) {}

    g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->reflection_probe_framebuffer);
    g_gl.FramebufferRenderbuffer(
        GL_FRAMEBUFFER,
        GL_DEPTH_ATTACHMENT,
        GL_RENDERBUFFER,
        0U);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_CUBE_MAP, source_texture);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    for (face = 0; face < 6; ++face)
    {
        g_gl.FramebufferTexture2D(
            GL_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            source_texture,
            0);
        if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        {
            goto prefilter_restore;
        }
        glBindTexture(GL_TEXTURE_CUBE_MAP, destination_texture);
        glCopyTexSubImage2D(
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            0,
            0,
            0,
            0,
            0,
            HENKA_REFLECTION_PROBE_RESOLUTION,
            HENKA_REFLECTION_PROBE_RESOLUTION);
        glBindTexture(GL_TEXTURE_CUBE_MAP, source_texture);
        if (glGetError() != GL_NO_ERROR)
        {
            goto prefilter_restore;
        }
    }
    g_gl.UseProgram(state->ibl_prefilter_program);
    henka_set_uniform_int_owned(
        state->ibl_prefilter_program,
        &state->ibl_prefilter_shader_data,
        "environmentCube",
        0);
    henka_set_uniform_float_owned(
        state->ibl_prefilter_program,
        &state->ibl_prefilter_shader_data,
        "sourceResolution",
        (float)HENKA_REFLECTION_PROBE_RESOLUTION);
    henka_set_uniform_float_owned(
        state->ibl_prefilter_program,
        &state->ibl_prefilter_shader_data,
        "sourceMipMaxLod",
        0.0f);
    for (mip = 1; mip < HENKA_REFLECTION_PROBE_PREFILTER_LEVELS; ++mip)
    {
        int resolution = HENKA_REFLECTION_PROBE_RESOLUTION >> mip;
        float roughness = (float)mip /
            (float)(HENKA_REFLECTION_PROBE_PREFILTER_LEVELS - 1);
        if (resolution < 1)
            resolution = 1;
        glViewport(0, 0, resolution, resolution);
        henka_set_uniform_float_owned(
            state->ibl_prefilter_program,
            &state->ibl_prefilter_shader_data,
            "roughness",
            roughness);
        for (face = 0; face < 6; ++face)
        {
            henka_mat4 view_projection = henka_mat4_multiply(
                henka_mat4_perspective(3.14159265359f * 0.5f, 1.0f, 0.1f, 10.0f),
                henka_mat4_look_at(
                    (henka_vec3){0.0f, 0.0f, 0.0f},
                    face_directions[face],
                    face_ups[face]));
            g_gl.FramebufferTexture2D(
                GL_FRAMEBUFFER,
                GL_COLOR_ATTACHMENT0,
                GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
                destination_texture,
                mip);
            if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                break;
            henka_set_uniform_mat4_owned(
                state->ibl_prefilter_program,
                &state->ibl_prefilter_shader_data,
                "viewProjection",
                view_projection);
            g_gl.BindVertexArray(state->tone_vertex_array);
            glDrawArrays(GL_TRIANGLES, 0, 3);
            if (glGetError() != GL_NO_ERROR)
                break;
        }
        if (face != 6)
            break;
    }
    success = mip == HENKA_REFLECTION_PROBE_PREFILTER_LEVELS;

prefilter_restore:
    g_gl.FramebufferRenderbuffer(
        GL_FRAMEBUFFER,
        GL_DEPTH_ATTACHMENT,
        GL_RENDERBUFFER,
        state->reflection_probe_depth_buffer);
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.BindRenderbuffer(GL_RENDERBUFFER, (GLuint)previous_renderbuffer);
    glDrawBuffer((GLenum)previous_draw_buffer);
    glReadBuffer((GLenum)previous_read_buffer);
    glViewport(
        previous_viewport[0], previous_viewport[1],
        previous_viewport[2], previous_viewport[3]);
    g_gl.UseProgram((GLuint)previous_program);
    g_gl.BindVertexArray((GLuint)previous_vertex_array);
    henka_opengl_restore_texture_binding_state(&texture_state);
    return success;
}

static bool henka_opengl_capture_next_reflection_probe(
    struct henka_renderer* renderer,
    const henka_scene* scene)
{
    static const henka_vec3 face_directions[6] =
    {
        {1.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}
    };
    static const henka_vec3 face_ups[6] =
    {
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f},
        {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, -1.0f},
        {0.0f, -1.0f, 0.0f}, {0.0f, -1.0f, 0.0f}
    };
    henka_opengl_renderer_state* state;
    henka_scene_reflection_probe_desc probe = {0};
    henka_scene capture_scene;
    GLuint candidate = 0U;
    GLuint source = 0U;
    GLint previous_framebuffer = 0;
    GLint previous_renderbuffer = 0;
    GLint previous_program = 0;
    GLint previous_vertex_array = 0;
    GLint previous_draw_buffer = GL_BACK;
    GLint previous_read_buffer = GL_BACK;
    GLint previous_polygon_mode[2] = {GL_FILL, GL_FILL};
    GLint previous_viewport[4] = {0, 0, 0, 0};
    GLfloat previous_clear_color[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    GLboolean previous_scissor_enabled = GL_FALSE;
    GLboolean previous_depth_enabled = GL_TRUE;
    GLboolean previous_cull_enabled = GL_TRUE;
    GLboolean previous_blend_enabled = GL_FALSE;
    GLboolean previous_depth_mask = GL_TRUE;
    henka_opengl_texture_binding_state texture_state = {0};
    uint32_t probe_index = UINT32_MAX;
    uint32_t offset;
    int face;
    bool success = false;

    if (renderer == NULL || renderer->backend_state == NULL || scene == NULL)
    {
        return false;
    }
    state = (henka_opengl_renderer_state*)renderer->backend_state;
    if (state->reflection_probe_capture_active || !state->ibl_ready)
    {
        return false;
    }
    for (offset = 0U; offset < HENKA_SCENE_MAX_REFLECTION_PROBES; ++offset)
    {
        uint32_t index = (state->reflection_probe_capture_cursor + offset) %
            HENKA_SCENE_MAX_REFLECTION_PROBES;
        if (!scene->reflection_probe_active[index] ||
            !scene->reflection_probes[index].enabled)
        {
            continue;
        }
        if (state->reflection_probe_capture_ready[index] &&
            state->reflection_probe_captured_content_revision[index] == scene->content_revision &&
            henka_reflection_probe_desc_equal(
                &state->reflection_probe_captured_desc[index],
                &scene->reflection_probes[index]) )
        {
            continue;
        }
        probe_index = index;
        probe = scene->reflection_probes[index];
        break;
    }
    state->reflection_probe_capture_cursor =
        (probe_index == UINT32_MAX) ? 0U :
        (probe_index + 1U) % HENKA_SCENE_MAX_REFLECTION_PROBES;
    if (probe_index == UINT32_MAX)
    {
        return false;
    }
    if (!henka_opengl_ensure_reflection_probe_target(state) ||
        !henka_opengl_allocate_reflection_probe_cube(
            &candidate,
            HENKA_REFLECTION_PROBE_PREFILTER_LEVELS) ||
        !henka_opengl_allocate_reflection_probe_cube(&source, 1))
    {
        if (candidate != 0U)
        {
            glDeleteTextures(1, &candidate);
            candidate = 0U;
        }
        if (source != 0U)
        {
            glDeleteTextures(1, &source);
            source = 0U;
        }
        if (state->reflection_probe_capture_failure_count < UINT32_MAX)
            ++state->reflection_probe_capture_failure_count;
        return false;
    }

    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous_framebuffer);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &previous_renderbuffer);
    glGetIntegerv(GL_CURRENT_PROGRAM, &previous_program);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vertex_array);
    glGetIntegerv(GL_DRAW_BUFFER, &previous_draw_buffer);
    glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
    glGetIntegerv(GL_POLYGON_MODE, previous_polygon_mode);
    glGetIntegerv(GL_VIEWPORT, previous_viewport);
    glGetFloatv(GL_COLOR_CLEAR_VALUE, previous_clear_color);
    henka_opengl_capture_texture_binding_state(&texture_state);
    previous_scissor_enabled = glIsEnabled(GL_SCISSOR_TEST);
    previous_depth_enabled = glIsEnabled(GL_DEPTH_TEST);
    previous_cull_enabled = glIsEnabled(GL_CULL_FACE);
    previous_blend_enabled = glIsEnabled(GL_BLEND);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &previous_depth_mask);
    while (glGetError() != GL_NO_ERROR) {}
    capture_scene = *scene;
    capture_scene.has_camera = true;
    capture_scene.camera = henka_camera_create_perspective(
        3.14159265359f * 0.5f,
        1.0f,
        0.1f,
        65536.0f);
    capture_scene.camera.position = probe.position;
    state->reflection_probe_capture_active = true;
    state->reflection_probe_capture_index = probe_index;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->reflection_probe_framebuffer);
    g_gl.BindRenderbuffer(GL_RENDERBUFFER, state->reflection_probe_depth_buffer);
    g_gl.FramebufferRenderbuffer(
        GL_FRAMEBUFFER,
        GL_DEPTH_ATTACHMENT,
        GL_RENDERBUFFER,
        state->reflection_probe_depth_buffer);
    glDrawBuffer(GL_COLOR_ATTACHMENT0);
    glReadBuffer(GL_COLOR_ATTACHMENT0);
    for (face = 0; face < 6; ++face)
    {
        g_gl.FramebufferTexture2D(
            GL_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0,
            GL_TEXTURE_CUBE_MAP_POSITIVE_X + face,
            source,
            0);
        if (g_gl.CheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE ||
            !henka_camera_look_at_with_up(
                &capture_scene.camera,
                henka_vec3_add(probe.position, face_directions[face]),
                face_ups[face]))
        {
            break;
        }
        glViewport(
            0,
            0,
            HENKA_REFLECTION_PROBE_RESOLUTION,
            HENKA_REFLECTION_PROBE_RESOLUTION);
        glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        henka_opengl_draw_environment(
            state, renderer, &capture_scene,
            HENKA_REFLECTION_PROBE_RESOLUTION, HENKA_REFLECTION_PROBE_RESOLUTION);
        if (henka_opengl_renderer_draw_scene(renderer, &capture_scene) != HENKA_SUCCESS ||
            glGetError() != GL_NO_ERROR)
        {
            break;
        }
    }
    success = face == 6;
    state->reflection_probe_capture_active = false;
    state->reflection_probe_capture_index = UINT32_MAX;
    g_gl.BindFramebuffer(GL_FRAMEBUFFER, (GLuint)previous_framebuffer);
    g_gl.BindRenderbuffer(GL_RENDERBUFFER, (GLuint)previous_renderbuffer);
    glDrawBuffer((GLenum)previous_draw_buffer);
    glReadBuffer((GLenum)previous_read_buffer);
    glViewport(
        previous_viewport[0], previous_viewport[1],
        previous_viewport[2], previous_viewport[3]);
    glClearColor(
        previous_clear_color[0], previous_clear_color[1],
        previous_clear_color[2], previous_clear_color[3]);
    g_gl.UseProgram((GLuint)previous_program);
    g_gl.BindVertexArray((GLuint)previous_vertex_array);
    glPolygonMode(GL_FRONT, (GLenum)previous_polygon_mode[0]);
    glPolygonMode(GL_BACK, (GLenum)previous_polygon_mode[1]);
    if (previous_scissor_enabled)
        glEnable(GL_SCISSOR_TEST);
    else
        glDisable(GL_SCISSOR_TEST);
    if (previous_depth_enabled)
        glEnable(GL_DEPTH_TEST);
    else
        glDisable(GL_DEPTH_TEST);
    if (previous_cull_enabled)
        glEnable(GL_CULL_FACE);
    else
        glDisable(GL_CULL_FACE);
    if (previous_blend_enabled)
        glEnable(GL_BLEND);
    else
        glDisable(GL_BLEND);
    glDepthMask(previous_depth_mask);
    henka_opengl_restore_texture_binding_state(&texture_state);
    if (success)
    {
        while (glGetError() != GL_NO_ERROR) {}
        success = henka_opengl_prefilter_reflection_probe(state, source, candidate);
    }
    if (source != 0U)
    {
        glDeleteTextures(1, &source);
        source = 0U;
    }
    if (success)
    {
        if (state->reflection_probe_cubes[probe_index] != 0U)
        {
            glDeleteTextures(1, &state->reflection_probe_cubes[probe_index]);
            henka_opengl_memory_remove_category(
                state,
                &state->tracked_render_target_bytes,
                henka_opengl_reflection_probe_storage_bytes());
        }
        state->reflection_probe_cubes[probe_index] = candidate;
        state->reflection_probe_capture_ready[probe_index] = true;
        state->reflection_probe_captured_content_revision[probe_index] = scene->content_revision;
        state->reflection_probe_captured_desc[probe_index] = probe;
        if (state->reflection_probe_capture_generation < UINT64_MAX)
            ++state->reflection_probe_capture_generation;
        henka_opengl_memory_add_category(
            state,
            &state->tracked_render_target_bytes,
            henka_opengl_reflection_probe_storage_bytes());
    }
    else if (candidate != 0U)
    {
        glDeleteTextures(1, &candidate);
        if (state->reflection_probe_capture_failure_count < UINT32_MAX)
            ++state->reflection_probe_capture_failure_count;
    }
    return success;
}

static bool henka_opengl_material_batch_compatible(
    const henka_material* a,
    const henka_material* b)
{
    size_t layer_index;
    if (a == NULL || b == NULL)
    {
        return false;
    }
    if (!(a->type == b->type &&
        a->shader == b->shader &&
        a->base_color_texture == b->base_color_texture &&
        a->normal_texture == b->normal_texture &&
        a->metallic_roughness_texture == b->metallic_roughness_texture &&
        a->occlusion_texture == b->occlusion_texture &&
        a->emissive_texture == b->emissive_texture &&
        a->transmission_texture == b->transmission_texture &&
        a->thickness_texture == b->thickness_texture &&
        a->base_color_uv_set == b->base_color_uv_set &&
        a->normal_uv_set == b->normal_uv_set &&
        a->metallic_roughness_uv_set == b->metallic_roughness_uv_set &&
        a->occlusion_uv_set == b->occlusion_uv_set &&
        a->emissive_uv_set == b->emissive_uv_set &&
        a->transmission_uv_set == b->transmission_uv_set &&
        a->thickness_uv_set == b->thickness_uv_set &&
        a->base_color.x == b->base_color.x &&
        a->base_color.y == b->base_color.y &&
        a->base_color.z == b->base_color.z &&
        a->base_color.w == b->base_color.w &&
        a->emissive_color.x == b->emissive_color.x &&
        a->emissive_color.y == b->emissive_color.y &&
        a->emissive_color.z == b->emissive_color.z &&
        a->metallic == b->metallic &&
        a->roughness == b->roughness &&
        a->specular_factor == b->specular_factor &&
        a->specular_color.x == b->specular_color.x &&
        a->specular_color.y == b->specular_color.y &&
        a->specular_color.z == b->specular_color.z &&
        a->ior == b->ior &&
        a->transmission == b->transmission &&
        a->thickness == b->thickness &&
        a->attenuation_distance == b->attenuation_distance &&
        a->attenuation_color.x == b->attenuation_color.x &&
        a->attenuation_color.y == b->attenuation_color.y &&
        a->attenuation_color.z == b->attenuation_color.z &&
        a->normal_scale == b->normal_scale &&
        a->occlusion_strength == b->occlusion_strength &&
        a->emissive_strength == b->emissive_strength &&
        a->clearcoat == b->clearcoat &&
        a->clearcoat_roughness == b->clearcoat_roughness &&
        a->alpha_cutoff == b->alpha_cutoff &&
        a->use_texture == b->use_texture &&
        a->use_lighting == b->use_lighting &&
        a->depth_test == b->depth_test &&
        a->alpha_mode == b->alpha_mode &&
        a->double_sided == b->double_sided &&
        a->cast_shadows == b->cast_shadows &&
        a->receive_shadows == b->receive_shadows &&
        a->sheen_color.x == b->sheen_color.x &&
        a->sheen_color.y == b->sheen_color.y &&
        a->sheen_color.z == b->sheen_color.z &&
        a->sheen_roughness == b->sheen_roughness &&
        a->terrain_layers_enabled == b->terrain_layers_enabled))
    {
        return false;
    }
    for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
    {
        const henka_material_layer* left = &a->terrain_layers[layer_index];
        const henka_material_layer* right = &b->terrain_layers[layer_index];
        if (left->base_color_texture != right->base_color_texture ||
            left->normal_texture != right->normal_texture ||
            left->metallic_roughness_texture != right->metallic_roughness_texture ||
            left->base_color.x != right->base_color.x ||
            left->base_color.y != right->base_color.y ||
            left->base_color.z != right->base_color.z ||
            left->base_color.w != right->base_color.w ||
            left->metallic != right->metallic ||
            left->roughness != right->roughness ||
            left->texture_scale_meters != right->texture_scale_meters ||
            left->normal_scale != right->normal_scale)
        {
            return false;
        }
    }
    return true;
}

static bool henka_opengl_scene_has_active_reflection_probe(const henka_scene* scene)
{
    size_t index;

    if (scene == NULL)
    {
        return false;
    }
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (scene->reflection_probe_active[index] &&
            scene->reflection_probes[index].enabled)
        {
            return true;
        }
    }
    return false;
}

static bool henka_opengl_mat4_nearly_equal(henka_mat4 a, henka_mat4 b)
{
    size_t index;
    for (index = 0U; index < 16U; ++index)
    {
        if (fabsf(a.m[index] - b.m[index]) > 0.0001f)
        {
            return false;
        }
    }
    return true;
}

static bool henka_opengl_can_reuse_occlusion_result(
    const henka_opengl_renderer_state* state,
    const henka_scene* scene,
    size_t entity_index,
    const henka_scene_entity_record* entity,
    henka_mat4 current_view_projection)
{
    if (state == NULL || scene == NULL || entity == NULL ||
        entity_index >= HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY ||
        state->occlusion_queries[entity_index] == 0U ||
        !state->occlusion_history_valid ||
        !state->occlusion_query_valid[entity_index] ||
        state->occlusion_query_scene_revision[entity_index] != scene->render_revision ||
        !entity->previous_transform_valid ||
        !henka_opengl_mat4_nearly_equal(
            henka_transform_to_mat4(entity->transform),
            henka_transform_to_mat4(entity->previous_transform)) ||
        !henka_opengl_mat4_nearly_equal(
            current_view_projection,
            state->occlusion_query_view_projection))
    {
        return false;
    }
    return true;
}

static bool henka_opengl_entity_can_join_instance_batch(
    const henka_scene* scene,
    const henka_scene_entity_record* current,
    const henka_scene_entity_record* candidate,
    size_t candidate_index,
    henka_mesh* selected_mesh,
    henka_mat4 view)
{
    if (scene == NULL || current == NULL || candidate == NULL ||
        selected_mesh == NULL || !candidate->active || !candidate->visible ||
        !candidate->renderer_enabled ||
        candidate->mesh != selected_mesh || candidate->lod.level_count != 0U ||
        (candidate->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U ||
        candidate->material.alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED ||
        !henka_opengl_material_batch_compatible(&current->material, &candidate->material))
    {
        return false;
    }
    if (candidate->has_local_bounds)
    {
        henka_entity entity_id = henka_scene_get_entity_at_storage_index(scene, candidate_index);
        henka_bounds world_bounds;
        if (entity_id != HENKA_INVALID_ENTITY &&
            henka_scene_get_entity_world_bounds(scene, entity_id, &world_bounds) == HENKA_SUCCESS &&
            !henka_opengl_bounds_in_camera(&scene->camera, view, world_bounds))
        {
            return false;
        }
    }
    return true;
}

static void henka_opengl_prepare_instance_attributes(
    henka_opengl_renderer_state* state,
    const henka_opengl_mesh_data* mesh_data)
{
    unsigned int column;
    if (state == NULL || mesh_data == NULL || state->instance_buffer == 0U)
    {
        return;
    }
    g_gl.BindVertexArray(mesh_data->vao);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, state->instance_buffer);
    for (column = 0U; column < 4U; ++column)
    {
        GLuint model_location = 6U + column;
        GLuint previous_location = 10U + column;
        g_gl.EnableVertexAttribArray(model_location);
        g_gl.VertexAttribPointer(
            model_location,
            4,
            GL_FLOAT,
            GL_FALSE,
            (GLsizei)sizeof(henka_opengl_instance_data),
            (const void*)(offsetof(henka_opengl_instance_data, model) + sizeof(float) * 4U * column));
        g_gl.VertexAttribDivisor(model_location, 1U);
        g_gl.EnableVertexAttribArray(previous_location);
        g_gl.VertexAttribPointer(
            previous_location,
            4,
            GL_FLOAT,
            GL_FALSE,
            (GLsizei)sizeof(henka_opengl_instance_data),
            (const void*)(offsetof(henka_opengl_instance_data, previous_model) + sizeof(float) * 4U * column));
        g_gl.VertexAttribDivisor(previous_location, 1U);
    }
}

static void henka_opengl_reset_instance_attributes(
    const henka_opengl_mesh_data* mesh_data)
{
    unsigned int location;
    if (mesh_data == NULL)
    {
        return;
    }
    g_gl.BindVertexArray(mesh_data->vao);
    for (location = 6U; location < 14U; ++location)
    {
        g_gl.VertexAttribDivisor(location, 0U);
        g_gl.DisableVertexAttribArray(location);
    }
}

static bool henka_opengl_material_extended_light_compatible(const henka_material* material,size_t required,size_t profiles)
{
    if(!material||!material->shader||!material->use_lighting||material->type==HENKA_MATERIAL_TYPE_UNLIT)return true;
    const henka_opengl_shader_data* data=(const henka_opengl_shader_data*)material->shader->backend_data;
    if(!data)return true; /* no renderer draw for missing backend */
    if(data->contract_type!=HENKA_SHADER_CONTRACT_MATERIAL &&
        henka_opengl_shader_uniform_location(data->program,data,"localLightCount")<0)return true;
    return data->extended_light_capacity>=required&&data->spot_cutoff_capacity>=profiles;
}
static bool henka_opengl_mesh_extended_light_compatible(const henka_scene_entity_record* entity,
    const henka_mesh* mesh,size_t required,size_t profiles)
{
    if(!mesh)return true;
    if(entity->material_asset_overridden||!henka_opengl_mesh_requires_material_sections(mesh))
        return henka_opengl_material_extended_light_compatible(&entity->material,required,profiles);
    for(size_t p=0;p<mesh->part_count;++p){
        const henka_mesh_part* part=&mesh->parts[p];
        if(!part->draw_sections||!part->draw_section_count){
            if(!henka_opengl_material_extended_light_compatible(&entity->material,required,profiles))return false;
        }else for(size_t i=0;i<part->draw_section_count;++i){
            const henka_material_asset* asset=part->draw_sections[i].material_asset;
            if(!henka_opengl_material_extended_light_compatible(asset?&asset->material:&entity->material,required,profiles))return false;
        }
    }
    return true;
}
static bool henka_opengl_scene_extended_light_compatible(const henka_scene* scene,size_t required,size_t profiles)
{
    for(size_t i=0;i<scene->entity_capacity;++i){
        const henka_scene_entity_record* e=&scene->entities[i];
        if(!e->active||!e->visible||!e->renderer_enabled||!e->mesh||
            ((e->flags&HENKA_SCENE_ENTITY_FLAG_HELPER)&&!e->material.terrain_layers_enabled))continue;
        if(!henka_opengl_mesh_extended_light_compatible(e,e->mesh,required,profiles))return false;
        for(size_t l=0;l<e->lod.level_count;++l)
            if(!henka_opengl_mesh_extended_light_compatible(e,e->lod.meshes[l],required,profiles))return false;
    }
    return true;
}
static void henka_opengl_pack_local_light(const henka_scene_light_desc* light,float* out,float shadow_kind,float profile_index)
{
    const float values[HENKA_EXTENDED_LIGHT_FLOATS]={
        light->position.x,light->position.y,light->position.z,light->range,
        light->color.x,light->color.y,light->color.z,light->intensity,
        light->direction.x,light->direction.y,light->direction.z,light->inner_cone_cosine,
        light->outer_cone_cosine,light->type==HENKA_SCENE_LIGHT_SPOT?1.0f:0.0f,shadow_kind,profile_index};
    memcpy(out,values,sizeof(values));
}
static henka_result henka_opengl_upload_light_block(GLuint buffer,GLuint binding,
    const float* staging,size_t floats,size_t count)
{
    if(!buffer)return count?HENKA_ERROR_LIMIT:HENKA_SUCCESS;
    GLenum prior=glGetError();
    if(prior!=GL_NO_ERROR){
        HENKA_LOG_ERROR("Extended light upload stopped on prior GL error 0x%x",(unsigned int)prior);
        return HENKA_ERROR_RENDERER;
    }
    GLint previous=0;glGetIntegerv(GL_UNIFORM_BUFFER_BINDING,&previous);
    g_gl.BindBuffer(GL_UNIFORM_BUFFER,buffer);
    if(count)g_gl.BufferSubData(GL_UNIFORM_BUFFER,0,(GLsizeiptr)(count*floats*sizeof(float)),staging);
    g_gl.BindBufferBase(GL_UNIFORM_BUFFER,binding,buffer);
    g_gl.BindBuffer(GL_UNIFORM_BUFFER,(GLuint)previous);
    return glGetError()==GL_NO_ERROR?HENKA_SUCCESS:HENKA_ERROR_RENDERER;
}
henka_result henka_opengl_renderer_draw_scene(
    struct henka_renderer* renderer,
    const struct henka_scene* scene)
{
    /* Keep Solid-mode surfaces visually separate from the light slate
     * viewport field.  The previous value matched the field closely enough
     * to erase the filled silhouette while leaving topology overlays
     * visible, which made valid scene meshes appear disconnected from their
     * authoring geometry. */
    static const henka_vec4 solid_color =
        {0.48f, 0.58f, 0.72f, 1.0f};
    static const henka_vec4 wire_color =
        {0.78f, 0.82f, 0.88f, 1.0f};
    static const henka_vec3 preview_light_direction =
        {0.35f, -0.85f, 0.40f};
    static const henka_vec3 preview_light_color =
        {1.0f, 0.94f, 0.88f};
    static const henka_vec3 preview_ambient =
        {0.34f, 0.37f, 0.42f};
    henka_mat4 projection;
    henka_mat4 light_matrix;
    henka_mat4 cascade_shadow_matrix;
    henka_mat4 local_shadow_matrix;
    henka_mat4 current_view_projection;
    henka_viewport_render_policy policy;
    henka_opengl_scene_target_policy scene_target_policy;
    henka_opengl_renderer_state* state;
    henka_mat4 view;
    bool rendered;
    size_t index;
    size_t pass;
    size_t pass_count;
    float local_light_position_range[HENKA_SCENE_MAX_LOCAL_LIGHTS * 4U] = {0.0f};
    float local_light_color_intensity[HENKA_SCENE_MAX_LOCAL_LIGHTS * 4U] = {0.0f};
    float local_light_direction_inner[HENKA_SCENE_MAX_LOCAL_LIGHTS * 4U] = {0.0f};
    float local_light_outer_type[HENKA_SCENE_MAX_LOCAL_LIGHTS * 4U] = {0.0f};
    int local_light_count = 0;
    int local_shadow_light_index = -1;
    int point_shadow_light_index = -1;
    const henka_scene_light_desc* spot_shadow_light=NULL;
    const henka_scene_light_desc* point_shadow_light=NULL;
    Uint64 cpu_start_ticks;
    henka_temporal_camera_motion temporal_camera_motion = {0};
    bool temporal_camera_motion_valid = false;
    bool temporal_camera_static = false;
    bool temporal_camera_transform_moving = false;
    bool temporal_camera_cut = false;
    bool scene_identity_changed = false;
    bool scene_content_changed = false;
    bool use_temporal_jitter = false;
    bool gpu_query_active = false;
    bool live_ibl_for_scene = false;
    bool shadow_source_moon = false;
    bool directional_shadows_for_scene = false;
    henka_vec3 shadow_direction;
    if (renderer == NULL ||
        scene == NULL ||
        !scene->has_camera)
    {
        return HENKA_SUCCESS;
    }

    if (henka_viewport_render_policy_resolve(
            henka_renderer_get_viewport_shading_mode(renderer),
            &policy) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state =
        (henka_opengl_renderer_state*)
            renderer->backend_state;
    if (state == NULL ||
        state->viewport_program == 0U)
    {
        return HENKA_ERROR_RENDERER;
    }
    size_t enabled_lights=0,extended_count=0,profile_count=0;
    if(policy.use_scene_lighting){
        for(size_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS;++i)
            if(scene->local_light_active[i]&&scene->local_lights[i].enabled){
                ++enabled_lights;if(scene->local_lights[i].upper_cutoff.enabled)++profile_count;
            }
        for(size_t i=0;i<scene->extended_lights.count;++i)
            if(scene->extended_lights.entries[i].light.enabled){
                ++enabled_lights;if(scene->extended_lights.entries[i].light.upper_cutoff.enabled)++profile_count;
            }
        extended_count=enabled_lights>HENKA_SCENE_MAX_LOCAL_LIGHTS?enabled_lights-HENKA_SCENE_MAX_LOCAL_LIGHTS:0;
        if(extended_count>state->extended_light_capacity || profile_count>state->spot_cutoff_capacity ||
            (extended_count&&!state->extended_light_buffer) || (profile_count&&!state->spot_cutoff_buffer) ||
            ((extended_count||profile_count)&&
             !henka_opengl_scene_extended_light_compatible(scene,extended_count,profile_count))){
            HENKA_LOG_ERROR("Local light render admission refused: %zu enabled lights, %zu extended capacity, %zu cutoff profiles, %zu profile capacity, or incompatible material. Authored lights retained.",
                enabled_lights,state->extended_light_capacity,profile_count,state->spot_cutoff_capacity);
            return HENKA_ERROR_LIMIT;
        }
    }
    /* A probe face uses a temporary camera/scene view. It does not own
     * the presented scene identity or the temporal camera history. */
    if (!state->reflection_probe_capture_active)
    {
        scene_identity_changed = state->previous_scene_valid &&
            state->previous_scene != scene;
        scene_content_changed =
            henka_temporal_history_requires_scene_reset(
                state->previous_scene_valid,
                scene_identity_changed,
                state->previous_scene_content_revision,
                scene->content_revision);
        if (scene_content_changed)
        {
            henka_opengl_invalidate_temporal_history(
                state,
                scene_identity_changed ? "scene identity changed" : "scene content changed");
        }
    }
    state->reflection_probe_enabled_count = 0U;
    state->reflection_probe_captured_count = 0U;
    for (index = 0U; index < HENKA_SCENE_MAX_REFLECTION_PROBES; ++index)
    {
        if (scene->reflection_probe_active[index] && scene->reflection_probes[index].enabled)
        {
            if (state->reflection_probe_enabled_count < UINT32_MAX)
                ++state->reflection_probe_enabled_count;
            if (state->reflection_probe_capture_ready[index] &&
                state->reflection_probe_cubes[index] != 0U &&
                state->reflection_probe_captured_content_revision[index] == scene->content_revision)
            {
                if (state->reflection_probe_captured_count < UINT32_MAX)
                    ++state->reflection_probe_captured_count;
            }
        }
    }
    cpu_start_ticks = SDL_GetPerformanceCounter();
    if (state->gpu_timing_available && state->scene_gpu_query_pending)
    {
        GLint query_available = GL_FALSE;
        state->gpu_timing_available = state->gpu_timing_available &&
            state->scene_gpu_query != 0U;
        g_gl.GetQueryObjectiv(
            state->scene_gpu_query,
            GL_QUERY_RESULT_AVAILABLE,
            &query_available);
        if (query_available == GL_TRUE)
        {
            GLuint64 elapsed_nanoseconds = 0U;
            g_gl.GetQueryObjectui64v(
                state->scene_gpu_query,
                GL_QUERY_RESULT,
                &elapsed_nanoseconds);
            state->scene_gpu_time_milliseconds =
                (double)elapsed_nanoseconds / 1000000.0;
            state->scene_gpu_query_pending = false;
        }
    }
    if (!state->reflection_probe_capture_active)
    {
        state->scene_draw_calls = 0U;
        state->scene_terrain_draw_calls = 0U;
        state->scene_terrain_shadow_draw_calls = 0U;
        state->scene_shadow_draw_calls = 0U;
        state->scene_point_shadow_draw_calls = 0U;
        state->scene_terrain_pass_flags = 0U;
        state->scene_visible_entities = 0U;
        state->scene_culled_entities = 0U;
        state->scene_budget_dropped_entities = 0U;
        state->scene_lod_entities = 0U;
        state->scene_lod_fallback_entities = 0U;
        state->scene_instanced_draw_calls = 0U;
        state->scene_instanced_entities = 0U;
        state->scene_occlusion_tested_entities = 0U;
        state->scene_occlusion_culled_entities = 0U;
    }
    size_t profile_index=0;
    if(policy.use_scene_lighting){
        for(size_t i=0;i<HENKA_SCENE_MAX_LOCAL_LIGHTS+scene->extended_lights.count;++i){
            const henka_scene_light_desc* light=NULL;
            if(i<HENKA_SCENE_MAX_LOCAL_LIGHTS){
                if(scene->local_light_active[i])light=&scene->local_lights[i];
            }else light=&scene->extended_lights.entries[i-HENKA_SCENE_MAX_LOCAL_LIGHTS].light;
            if(!light||!light->enabled)continue;
            float shadow_kind=0.0f;
            if(!spot_shadow_light&&light->type==HENKA_SCENE_LIGHT_SPOT){
                spot_shadow_light=light;local_shadow_light_index=local_light_count;shadow_kind=1.0f;
            }
            if(!point_shadow_light&&light->type==HENKA_SCENE_LIGHT_POINT){
                point_shadow_light=light;point_shadow_light_index=local_light_count;shadow_kind=2.0f;
            }
            float packed_profile_index=0.0f;
            if(light->upper_cutoff.enabled)
            {
                const henka_scene_spot_cutoff* c=&light->upper_cutoff;
                const float values[HENKA_SPOT_CUTOFF_FLOATS]={c->up.x,c->up.y,c->up.z,
                    tanf(c->fade_start_radians),tanf(c->fade_end_radians),0,0,0};
                memcpy(state->spot_cutoff_staging+profile_index*HENKA_SPOT_CUTOFF_FLOATS,values,sizeof(values));
                packed_profile_index=(float)(++profile_index);
            }
            if((size_t)local_light_count<HENKA_SCENE_MAX_LOCAL_LIGHTS){
                float packed[HENKA_EXTENDED_LIGHT_FLOATS];
                henka_opengl_pack_local_light(light,packed,shadow_kind,packed_profile_index);
                memcpy(local_light_position_range+local_light_count*4,packed,4*sizeof(float));
                memcpy(local_light_color_intensity+local_light_count*4,packed+4,4*sizeof(float));
                memcpy(local_light_direction_inner+local_light_count*4,packed+8,4*sizeof(float));
                memcpy(local_light_outer_type+local_light_count*4,packed+12,4*sizeof(float));
            }else henka_opengl_pack_local_light(light,state->extended_light_staging+
                ((size_t)local_light_count-HENKA_SCENE_MAX_LOCAL_LIGHTS)*HENKA_EXTENDED_LIGHT_FLOATS,shadow_kind,packed_profile_index);
            ++local_light_count;
        }
    }
    {
        henka_result upload_result=henka_opengl_upload_light_block(state->extended_light_buffer,
            state->extended_light_binding,state->extended_light_staging,HENKA_EXTENDED_LIGHT_FLOATS,extended_count);
        if(upload_result!=HENKA_SUCCESS)return upload_result;
        upload_result=henka_opengl_upload_light_block(state->spot_cutoff_buffer,state->spot_cutoff_binding,
            state->spot_cutoff_staging,HENKA_SPOT_CUTOFF_FLOATS,profile_count);
        if(upload_result!=HENKA_SUCCESS)return upload_result;
    }

    rendered = henka_renderer_get_viewport_shading_mode(renderer) ==
        HENKA_VIEWPORT_SHADING_RENDERED;
    shadow_direction = scene->light_direction;
    if (rendered && policy.use_scene_environment && policy.use_scene_lighting &&
        scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL &&
        scene->environment.moon.enabled)
    {
        const henka_vec3 moon_direction = henka_vec3_normalize(scene->environment.moon.direction);
        shadow_source_moon = henka_opengl_moon_owns_shadow(
            scene->light_intensity, scene->light_color,
            scene->environment.moon.intensity * (1.0f - scene->environment.moon_dark_fraction), scene->environment.moon.color,
            -moon_direction.y);
        if (shadow_source_moon)
            shadow_direction = moon_direction;
    }
    light_matrix = henka_opengl_get_light_matrix(
        scene, shadow_direction, 12.0f, 24.0f, state->shadow_resolution);
    cascade_shadow_matrix = henka_opengl_get_light_matrix(
        scene, shadow_direction, 72.0f, 96.0f, state->cascade_shadow_resolution);
    local_shadow_matrix=spot_shadow_light?henka_opengl_get_spot_light_matrix(spot_shadow_light):henka_mat4_identity();
    if (!state->reflection_probe_capture_active)
        state->celestial_shadow_moon = false;
    if (!state->reflection_probe_capture_active && (!rendered || !policy.use_hdr_presentation))
    {
        henka_opengl_delete_weather_target(state,&state->weather_depth[0]);
        henka_opengl_delete_weather_target(state,&state->weather_depth[1]);
    }
    if (policy.use_hdr_presentation && !state->reflection_probe_capture_active)
    {
        henka_viewport scene_viewport = henka_renderer_get_scene_viewport(renderer);

        if (!henka_opengl_scene_target_is_ready(state, scene_viewport))
        {
            henka_opengl_renderer_sync_scene_target(renderer);
        }
        scene_target_policy = henka_opengl_scene_target_get_policy(state, scene_viewport);
        if (!henka_opengl_scene_target_should_use_hdr(
                policy.use_hdr_presentation,
                &scene_target_policy))
        {
            policy.use_hdr_presentation = false;
            if(rendered && henka_opengl_precipitation_active(scene))
            {
                HENKA_LOG_ERROR("Weather shelter unavailable: rendered HDR scene target required");
                return HENKA_ERROR_RENDERER;
            }
            HENKA_LOG_WARN(
                "Scene View HDR target unavailable; falling back to direct framebuffer rendering");
        }
        if (policy.use_hdr_presentation && rendered)
        {
            directional_shadows_for_scene = state->shadow_framebuffer_complete &&
                state->shadow_program != 0U && state->shadow_resolution > 0 &&
                state->shadow_depth_texture != 0U;
            state->celestial_shadow_moon = directional_shadows_for_scene && shadow_source_moon;
            henka_opengl_draw_shadow_pass(
                state, scene, light_matrix,
                state->shadow_framebuffer, state->shadow_resolution, state->shadow_resolution, false);
            if (state->cascade_shadow_framebuffer_complete)
            {
                henka_opengl_draw_shadow_pass(
                    state, scene, cascade_shadow_matrix,
                    state->cascade_shadow_framebuffer, state->cascade_shadow_resolution, state->cascade_shadow_resolution, false);
            }
            if (local_shadow_light_index >= 0 && state->local_shadow_framebuffer_complete)
            {
                henka_opengl_draw_shadow_pass(
                    state, scene, local_shadow_matrix,
                    state->local_shadow_framebuffer, state->local_shadow_resolution, state->local_shadow_resolution, false);
            }
            if(point_shadow_light)henka_opengl_draw_point_shadow_pass(state,scene,point_shadow_light);
            const henka_result shelter_result=henka_opengl_prepare_weather_shelter(state,scene);
            if(shelter_result!=HENKA_SUCCESS)
            {
                HENKA_LOG_ERROR("Weather shelter unavailable: %s",henka_result_to_string(shelter_result));
                return shelter_result;
            }
        }
        if (policy.use_hdr_presentation)
        {
            g_gl.BindFramebuffer(GL_FRAMEBUFFER, state->hdr_framebuffer);
            henka_apply_scene_target_viewport(renderer);
            glClearColor(0.075f, 0.09f, 0.12f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
            if (policy.use_scene_environment)
            {
                henka_opengl_sync_ibl_resources(state, scene);
                live_ibl_for_scene = state->dynamic_ibl_ready && !state->ibl_ready &&
                    scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL;
            }
            if (policy.use_scene_environment)
            {
                /* A newly published probe can change surface radiance.
                 * Reset valid presentation history once after publication,
                 * not once per temporary cube face. Do not repeat an
                 * authoritative scene reset that already invalidated it. */
                if (henka_opengl_capture_next_reflection_probe(renderer, scene) &&
                    state->temporal_history_valid)
                {
                    henka_opengl_invalidate_temporal_history(
                        state, "reflection probe published");
                }
                henka_opengl_draw_environment(
                    state, renderer, scene,
                    scene_viewport.width, scene_viewport.height);
            }
        }
        else
        {
            henka_apply_scene_viewport(renderer);
        }
    }
    else if (!state->reflection_probe_capture_active)
    {
        henka_apply_scene_viewport(renderer);
    }
    if (state->gpu_timing_available && !state->scene_gpu_query_pending)
    {
        g_gl.BeginQuery(GL_TIME_ELAPSED, state->scene_gpu_query);
        gpu_query_active = true;
    }
    projection =
        henka_camera_get_projection_matrix(&scene->camera);
    view = henka_camera_get_view_matrix(&scene->camera);
    if (!state->reflection_probe_capture_active)
    {
        temporal_camera_motion_valid =
            state->previous_cut_camera_valid &&
            henka_temporal_camera_measure(
                &state->previous_cut_camera,
                &scene->camera,
                &temporal_camera_motion);

        temporal_camera_static =
            temporal_camera_motion_valid &&
            henka_temporal_camera_is_static(
                &temporal_camera_motion);

        temporal_camera_transform_moving =
            temporal_camera_motion_valid &&
            henka_temporal_camera_transform_is_moving(
                &temporal_camera_motion);

        temporal_camera_cut =
            temporal_camera_motion_valid &&
            henka_temporal_camera_is_cut(
                &temporal_camera_motion);

        use_temporal_jitter =
            henka_temporal_camera_should_jitter(
                rendered,
                policy.use_hdr_presentation,
                state->temporal_history_ready,
                scene->camera.projection_mode,
                temporal_camera_transform_moving,
                temporal_camera_static,
                temporal_camera_cut);
        if (!temporal_camera_cut &&
            state->temporal_jitter_enabled != use_temporal_jitter)
        {
            henka_opengl_invalidate_temporal_history(
                state,
                use_temporal_jitter ? "rendered temporal path enabled" : "temporal jitter settled");
        }
        state->temporal_jitter_enabled = use_temporal_jitter;
        if (use_temporal_jitter)
        {
            henka_viewport temporal_viewport = henka_renderer_get_scene_viewport(renderer);
            uint64_t sample_index = (state->temporal_jitter_index % 8U) + 1U;
            state->temporal_jitter_index = (state->temporal_jitter_index + 1U) % 8U;
            state->temporal_jitter_x = temporal_viewport.width > 0 ?
                (henka_opengl_temporal_halton(sample_index, 2U) - 0.5f) /
                    (float)temporal_viewport.width : 0.0f;
            state->temporal_jitter_y = temporal_viewport.height > 0 ?
                (henka_opengl_temporal_halton(sample_index, 3U) - 0.5f) /
                    (float)temporal_viewport.height : 0.0f;
            /* The perspective projection stores the clip-space offset in
             * the z-column entries; this shifts the sample without changing
             * the camera's logical transform or scene materials. */
            projection.m[8] += 2.0f * state->temporal_jitter_x;
            projection.m[9] += 2.0f * state->temporal_jitter_y;
        }
        else
        {
            state->temporal_jitter_x = 0.0f;
            state->temporal_jitter_y = 0.0f;
        }
    }
    current_view_projection = henka_mat4_multiply(projection, view);
    state->current_projection = projection;
    if (!state->reflection_probe_capture_active &&
        temporal_camera_cut)
    {
        char cut_reason[64];
        (void)snprintf(cut_reason, sizeof(cut_reason), "camera cut p%.2f a%.2f r%.2f",
            temporal_camera_motion.position_delta,
            temporal_camera_motion.angle_delta,
            temporal_camera_motion.projection_delta);
        henka_opengl_invalidate_temporal_history(state, cut_reason);
    }
    if (!state->reflection_probe_capture_active &&
        !state->previous_view_projection_valid)
        state->previous_view_projection = current_view_projection;
    henka_opengl_prepare_transparent_sort(state, scene, view);
    g_gl.ActiveTexture(GL_TEXTURE0);

    pass_count = 2U;
    for (pass = 0U; pass < pass_count; ++pass)
    {
        const size_t pass_entity_count = pass == 0U ||
            !state->transparent_sort_enabled ?
            scene->entity_capacity : state->transparent_sort_count;

        for (index = 0U; index < pass_entity_count; ++index)
        {
        size_t draw_index = pass == 0U || !state->transparent_sort_enabled ? index :
            state->transparent_sort_items[index].entity_index;
        const henka_scene_entity_record* entity;
        const henka_scene_entity_record* source_entity;
        const henka_opengl_mesh_data* mesh_data;
        const henka_opengl_shader_data* shader_data;
        const henka_opengl_texture_data* texture_data;
        const henka_opengl_texture_data* normal_texture_data;
        const henka_opengl_texture_data* metallic_roughness_texture_data;
        const henka_opengl_texture_data* occlusion_texture_data;
        const henka_opengl_texture_data* emissive_texture_data;
        const henka_opengl_texture_data* transmission_texture_data;
        const henka_opengl_texture_data* thickness_texture_data;
        henka_vec3 ambient_color;
        henka_vec4 base_color;
        bool editor_surface;
        bool helper_entity;
        henka_vec3 light_direction;
        henka_vec3 light_color;
        henka_vec4 environment_atmosphere;
        float light_intensity;
        GLuint program;
        bool use_lighting;
        bool use_texture;
        henka_mat4 model;
        henka_mat4 previous_model;
        henka_bounds world_bounds;
        henka_entity entity_id = HENKA_INVALID_ENTITY;
        henka_mesh* selected_mesh;
        henka_vec3 lod_center;
        float lod_distance;
        uint32_t lod_index;
        henka_scene_reflection_probe_desc reflection_probe = {0};
        henka_scene_reflection_probe_desc reflection_probe_secondary = {0};
        henka_vec3 reflection_probe_center;
        bool use_reflection_probe;
        bool use_reflection_probe_box_projection;
        uint32_t reflection_probe_index = UINT32_MAX;
        uint32_t reflection_probe_secondary_index = UINT32_MAX;
        bool use_reflection_probe_map;
        bool use_reflection_probe_map_secondary;
        bool use_reflection_probe_diffuse;
        float ibl_prefilter_max_lod;
        float reflection_probe_blend_weight = 0.0f;
        size_t instance_count = 1U;
        size_t material_draw_item_count;
        size_t material_draw_item_index;
        size_t batch_advance = 1U;
        bool material_sections_active;
        bool visible_entity_counted = false;
         bool occlusion_query_active = false;
         uint32_t part_index;

        entity = &scene->entities[draw_index];
        source_entity = entity;
        if (!entity->active ||
            !entity->visible ||
            !entity->renderer_enabled ||
            entity->mesh == NULL)
        {
            continue;
        }

        if ((entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) == 0U &&
            entity->has_local_bounds)
        {
            entity_id = henka_scene_get_entity_at_storage_index(scene, draw_index);
            if (entity_id != HENKA_INVALID_ENTITY &&
                henka_scene_get_entity_world_bounds(scene, entity_id, &world_bounds) == HENKA_SUCCESS &&
                !henka_opengl_bounds_in_camera(&scene->camera, view, world_bounds))
            {
                state->scene_culled_entities += 1U;
                continue;
            }
        }

        selected_mesh = entity->mesh;
        lod_center = entity->transform.position;
        if (entity->has_local_bounds &&
            entity_id != HENKA_INVALID_ENTITY &&
            henka_scene_get_entity_world_bounds(scene, entity_id, &world_bounds) == HENKA_SUCCESS)
        {
            lod_center = world_bounds.center;
        }
        lod_distance = henka_vec3_length(henka_vec3_subtract(lod_center, scene->camera.position));
        if (entity->lod.level_count > 0U && isfinite(lod_distance))
        {
            state->scene_lod_entities += 1U;
            selected_mesh = entity->lod.meshes[entity->lod.level_count - 1U];
            for (lod_index = 0U; lod_index < entity->lod.level_count; ++lod_index)
            {
                if (lod_distance <= entity->lod.max_distances[lod_index])
                {
                    selected_mesh = entity->lod.meshes[lod_index];
                    break;
                }
            }
            if (selected_mesh == NULL || henka_mesh_get_part_count(selected_mesh) == 0U)
            {
                state->scene_lod_fallback_entities += 1U;
                selected_mesh = entity->mesh;
            }
        }

        material_sections_active = !source_entity->material_asset_overridden &&
            henka_opengl_mesh_requires_material_sections(selected_mesh);
        material_draw_item_count = material_sections_active ?
            henka_opengl_mesh_draw_item_count(selected_mesh) : 1U;
        if (material_draw_item_count == 0U)
        {
            continue;
        }

        if (pass == 0U && !material_sections_active && entity->lod.level_count == 0U &&
            (entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) == 0U &&
            draw_index < HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY &&
            henka_opengl_can_reuse_occlusion_result(
                state,
                scene,
                draw_index,
                entity,
                current_view_projection))
        {
            GLint query_available = GL_FALSE;
            g_gl.GetQueryObjectiv(
                state->occlusion_queries[draw_index],
                GL_QUERY_RESULT_AVAILABLE,
                &query_available);
            if (query_available == GL_TRUE)
            {
                GLint samples_passed = GL_TRUE;
                g_gl.GetQueryObjectiv(
                    state->occlusion_queries[draw_index],
                    GL_QUERY_RESULT,
                    &samples_passed);
                state->scene_occlusion_tested_entities += 1U;
                if (samples_passed == GL_FALSE)
                {
                    state->scene_occlusion_culled_entities += 1U;
                    continue;
                }
            }
        }

        if (state->scene_draw_calls >= HENKA_OPENGL_SCENE_DRAW_BUDGET)
        {
            state->scene_budget_dropped_entities += 1U;
            continue;
        }

        for (material_draw_item_index = 0U;
             material_draw_item_index < material_draw_item_count;
             ++material_draw_item_index)
        {
        henka_scene_entity_record effective_entity;
        const henka_mesh_draw_section* draw_section = NULL;
        uint32_t draw_part_index = 0U;
        bool draw_part_scoped = false;

        entity = source_entity;
        instance_count = 1U;
        occlusion_query_active = false;
        if (state->scene_draw_calls >= HENKA_OPENGL_SCENE_DRAW_BUDGET)
        {
            if (state->scene_budget_dropped_entities < UINT32_MAX)
            {
                ++state->scene_budget_dropped_entities;
            }
            break;
        }
        if (material_sections_active)
        {
            if (!henka_opengl_mesh_get_draw_item(
                    selected_mesh,
                    material_draw_item_index,
                    &draw_part_index,
                    &draw_section))
            {
                continue;
            }
            draw_part_scoped = true;
        }
        effective_entity = *source_entity;
        if (draw_section != NULL && draw_section->material_asset != NULL)
        {
            effective_entity.material = draw_section->material_asset->material;
        }
        entity = &effective_entity;
        if (entity->material.shader == NULL ||
            (pass == 0U && entity->material.alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED) ||
            (pass == 1U && entity->material.alpha_mode != HENKA_MATERIAL_ALPHA_BLENDED))
        {
            continue;
        }

        mesh_data = (const henka_opengl_mesh_data*)selected_mesh->parts[draw_part_index].backend_data;
        shader_data =
            (const henka_opengl_shader_data*)
                entity->material.shader->backend_data;
        if (mesh_data == NULL || shader_data == NULL)
        {
            continue;
        }
        if (draw_section != NULL &&
            (draw_section->first_index > (size_t)mesh_data->index_count ||
             draw_section->index_count >
                (size_t)mesh_data->index_count - draw_section->first_index ||
             draw_section->index_count > (size_t)INT_MAX))
        {
            continue;
        }

        helper_entity =
            (entity->flags &
                HENKA_SCENE_ENTITY_FLAG_HELPER) != 0U;
        reflection_probe_center = entity->transform.position;
        if (entity->has_local_bounds &&
            entity_id != HENKA_INVALID_ENTITY &&
            henka_scene_get_entity_world_bounds(scene, entity_id, &world_bounds) == HENKA_SUCCESS)
        {
            reflection_probe_center = world_bounds.center;
        }
        use_reflection_probe = policy.use_scene_environment &&
            !helper_entity && !state->reflection_probe_capture_active &&
            state->ibl_ready && henka_opengl_select_reflection_probes(
                scene,
                reflection_probe_center,
                &reflection_probe,
                &reflection_probe_secondary,
                &reflection_probe_index,
                &reflection_probe_secondary_index,
                &reflection_probe_blend_weight);
        use_reflection_probe_map = use_reflection_probe &&
            reflection_probe_index < HENKA_SCENE_MAX_REFLECTION_PROBES &&
            state->reflection_probe_capture_ready[reflection_probe_index] &&
            state->reflection_probe_cubes[reflection_probe_index] != 0U;
        ibl_prefilter_max_lod = use_reflection_probe_map ?
            (float)(HENKA_REFLECTION_PROBE_PREFILTER_LEVELS - 1) :
            (float)(live_ibl_for_scene ? HENKA_DYNAMIC_IBL_LEVELS - 1 : HENKA_IBL_PREFILTER_LEVELS - 1);
        use_reflection_probe_map_secondary = use_reflection_probe &&
            reflection_probe_secondary_index < HENKA_SCENE_MAX_REFLECTION_PROBES &&
            state->reflection_probe_capture_ready[reflection_probe_secondary_index] &&
            state->reflection_probe_cubes[reflection_probe_secondary_index] != 0U;
        if (!use_reflection_probe_map && use_reflection_probe_map_secondary)
        {
            reflection_probe = reflection_probe_secondary;
            reflection_probe_index = reflection_probe_secondary_index;
            use_reflection_probe_map = true;
            use_reflection_probe_map_secondary = false;
            reflection_probe_blend_weight = 0.0f;
        }
        use_reflection_probe_box_projection = use_reflection_probe_map &&
            reflection_probe.box_projection;
        editor_surface =
            !helper_entity &&
            henka_renderer_get_viewport_shading_mode(
                renderer) <= HENKA_VIEWPORT_SHADING_SOLID &&
            henka_mesh_has_primitive(selected_mesh, HENKA_MESH_PRIMITIVE_TRIANGLES);
        if (editor_surface)
        {
            shader_data = &state->viewport_shader_data;
        }
        program =
            editor_surface ?
                state->viewport_program :
                shader_data->program;
        use_reflection_probe_diffuse = use_reflection_probe_map &&
            !editor_surface &&
            policy.use_scene_environment &&
            policy.use_hdr_presentation &&
            (!helper_entity || entity->material.terrain_layers_enabled) &&
            henka_opengl_shader_uniform_location(
                program,
                shader_data,
                "useReflectionProbeDiffuse") >= 0;
        if (use_reflection_probe_diffuse)
        {
            state->reflection_probe_diffuse_active = true;
        }
        if (use_reflection_probe_map)
        {
            state->reflection_probe_prefilter_active = true;
        }
        if (use_reflection_probe_map_secondary)
        {
            state->reflection_probe_blend_active = true;
        }
        base_color = entity->material.base_color;
        light_direction = scene->light_direction;
        light_color = scene->light_color;
        light_intensity = scene->light_intensity;
        ambient_color = scene->ambient_color;
        use_lighting = entity->material.use_lighting;

        if (!helper_entity)
        {
            if (!policy.use_material_base_color)
            {
                base_color =
                    policy.polygon_wireframe ?
                    wire_color :
                    solid_color;
            }
            if (policy.use_preview_lighting)
            {
                light_direction =
                    preview_light_direction;
                light_color = preview_light_color;
                light_intensity = 2.5f;
                ambient_color = preview_ambient;
            }
            if (policy.force_unlit)
            {
                use_lighting = false;
            }
            else if (entity->material.type == HENKA_MATERIAL_TYPE_UNLIT)
            {
                use_lighting = false;
            }
            else if (!policy.use_scene_lighting &&
                     !policy.use_preview_lighting)
            {
                use_lighting = false;
            }
            else if (!policy.use_material_base_color)
            {
                use_lighting = true;
            }
        }

        texture_data = NULL;
        if (entity->material.use_texture &&
            entity->material.base_color_texture != NULL)
        {
            texture_data =
                (const henka_opengl_texture_data*)
                    entity->material
                        .base_color_texture->backend_data;
        }
        normal_texture_data = entity->material.normal_texture != NULL ?
            (const henka_opengl_texture_data*)entity->material.normal_texture->backend_data : NULL;
        metallic_roughness_texture_data = entity->material.metallic_roughness_texture != NULL ?
            (const henka_opengl_texture_data*)entity->material.metallic_roughness_texture->backend_data : NULL;
        occlusion_texture_data = entity->material.occlusion_texture != NULL ?
            (const henka_opengl_texture_data*)entity->material.occlusion_texture->backend_data : NULL;
        emissive_texture_data = entity->material.emissive_texture != NULL ?
            (const henka_opengl_texture_data*)entity->material.emissive_texture->backend_data : NULL;
        transmission_texture_data = entity->material.transmission_texture != NULL ?
            (const henka_opengl_texture_data*)entity->material.transmission_texture->backend_data : NULL;
        thickness_texture_data = entity->material.thickness_texture != NULL ?
            (const henka_opengl_texture_data*)entity->material.thickness_texture->backend_data : NULL;

        use_texture =
            texture_data != NULL &&
            texture_data->texture_id != 0U &&
            (helper_entity ||
                policy.sample_material_texture);

        glPolygonMode(
            GL_FRONT_AND_BACK,
            !helper_entity &&
                policy.polygon_wireframe ?
                GL_LINE :
                GL_FILL);

        if (entity->material.depth_test)
        {
            glEnable(GL_DEPTH_TEST);
        }
        else
        {
            glDisable(GL_DEPTH_TEST);
        }

        model =
            henka_transform_to_mat4(entity->transform);
        previous_model = entity->previous_transform_valid ?
            henka_transform_to_mat4(entity->previous_transform) : model;
        if (state->instancing_available &&
            !material_sections_active &&
            pass == 0U &&
            selected_mesh->part_count == 1U &&
            entity->lod.level_count == 0U &&
            (entity->flags & HENKA_SCENE_ENTITY_FLAG_HELPER) == 0U &&
            entity->material.alpha_mode != HENKA_MATERIAL_ALPHA_BLENDED &&
            !henka_opengl_scene_has_active_reflection_probe(scene) &&
            henka_opengl_shader_uniform_location(program, shader_data, "useInstancing") >= 0)
        {
            state->instance_data[0U].model = model;
            state->instance_data[0U].previous_model = previous_model;
            while (instance_count < HENKA_OPENGL_INSTANCE_CAPACITY &&
                   instance_count < scene->entity_capacity - draw_index &&
                   henka_opengl_entity_can_join_instance_batch(
                       scene,
                       entity,
                       &scene->entities[draw_index + instance_count],
                       draw_index + instance_count,
                       selected_mesh,
                       view))
            {
                const henka_scene_entity_record* candidate =
                    &scene->entities[draw_index + instance_count];
                state->instance_data[instance_count].model =
                    henka_transform_to_mat4(candidate->transform);
                state->instance_data[instance_count].previous_model =
                    candidate->previous_transform_valid ?
                    henka_transform_to_mat4(candidate->previous_transform) :
                    state->instance_data[instance_count].model;
                ++instance_count;
            }
        }
        g_gl.UseProgram(program);
#define henka_set_uniform_mat4(program_value, name_value, value_value) \
    henka_set_uniform_mat4_owned(program_value, shader_data, name_value, value_value)
#define henka_set_uniform_vec4(program_value, name_value, value_value) \
    henka_set_uniform_vec4_owned(program_value, shader_data, name_value, value_value)
#define henka_set_uniform_vec3(program_value, name_value, value_value) \
    henka_set_uniform_vec3_owned(program_value, shader_data, name_value, value_value)
#define henka_set_uniform_bool(program_value, name_value, value_value) \
    henka_set_uniform_bool_owned(program_value, shader_data, name_value, value_value)
#define henka_set_uniform_int(program_value, name_value, value_value) \
    henka_set_uniform_int_owned(program_value, shader_data, name_value, value_value)
#define henka_set_uniform_float(program_value, name_value, value_value) \
    henka_set_uniform_float_owned(program_value, shader_data, name_value, value_value)
        henka_set_uniform_mat4(
            program,
            "model",
            model);
        henka_set_uniform_mat4(
            program,
            "view",
            view);
        henka_set_uniform_mat4(
            program,
            "projection",
            projection);
        henka_set_uniform_mat4_owned(
            program,
            shader_data,
            "previousViewProjection",
            state->previous_view_projection);
        henka_set_uniform_mat4_owned(
            program,
            shader_data,
            "previousModel",
            previous_model);
        henka_set_uniform_bool_owned(
            program,
            shader_data,
            "useMotionVectors",
            rendered && !helper_entity && state->previous_view_projection_valid);
        henka_set_uniform_bool_owned(program, shader_data, "useInstancing", false);
        henka_set_uniform_mat4(program, "lightMatrix", light_matrix);
        henka_set_uniform_mat4(program, "cascadeShadowMatrix", cascade_shadow_matrix);
        henka_set_uniform_mat4(program, "localShadowMatrix", local_shadow_matrix);
        henka_set_uniform_vec4(
            program,
            "baseColor",
            base_color);
        henka_set_uniform_vec3(
            program,
            "lightDirection",
            light_direction);
        henka_set_uniform_vec3(program, "lightColor", light_color);
        henka_set_uniform_float(program, "lightIntensity", light_intensity);
        henka_set_uniform_vec3(program, "cameraPosition", scene->camera.position);
        henka_set_uniform_vec3(
            program,
            "ambientColor",
            ambient_color);
        /* Terrain chunks are owner-marked helpers for editor selection and
         * probe-capture exclusion, but they are still scene content. Keep
         * their normal Rendered environment/IBL contribution active so a
         * terrain surface is not reduced to direct light plus a dark fallback
         * ambient term. */
        henka_set_uniform_bool(
            program,
            "useEnvironment",
            policy.use_scene_environment &&
            policy.use_hdr_presentation &&
            (!helper_entity || entity->material.terrain_layers_enabled));
        henka_set_uniform_vec3(
            program,
            "environmentGroundColor",
            scene->environment.ground_color);
        henka_set_uniform_vec3(
            program,
            "environmentHorizonColor",
            scene->environment.horizon_color);
        henka_set_uniform_vec3(
            program,
            "environmentZenithColor",
            scene->environment.zenith_color);
        henka_set_uniform_float(program, "environmentIntensity", scene->environment.intensity);
        henka_set_uniform_int(program, "environmentMode", (int)scene->environment.mode);
        henka_set_uniform_vec3(program, "environmentSunDirection", henka_scene_environment_evaluate_sun_direction(&scene->environment));
        henka_set_uniform_vec3(program, "environmentSunColor", scene->environment.sun.enabled ? scene->environment.sun.color : ((henka_vec3){0.0f, 0.0f, 0.0f}));
        henka_set_uniform_float(
            program,
            "environmentSunIntensity",
            scene->environment.sun.enabled ? scene->environment.sun.intensity : 0.0f);
        environment_atmosphere = (henka_vec4){
            scene->environment.atmosphere.rayleigh_scattering,
            scene->environment.atmosphere.mie_scattering,
            scene->environment.atmosphere.density,
            scene->environment.atmosphere.turbidity};
        henka_set_uniform_vec4(
            program,
            "environmentAtmosphere",
            environment_atmosphere);
        henka_set_uniform_vec4(
            program,
            "environmentAtmosphereOptics",
            ((henka_vec4){
                scene->environment.atmosphere.mie_anisotropy,
                scene->environment.atmosphere.ozone_absorption,
                scene->environment.atmosphere.atmosphere_height,
                scene->environment.atmosphere.planet_radius}));
        {
            const henka_scene_cloud_desc* cloud = &scene->environment.clouds;
            const henka_vec4 cloud_shape = {
                cloud->enabled ? cloud->coverage : 0.0f,
                cloud->density,
                cloud->base_height,
                cloud->thickness};
            const henka_vec4 cloud_motion = {
                cloud->horizontal_scale,
                cloud->offset.x,
                cloud->offset.y,
                cloud->shadow_strength};
            henka_set_uniform_bool(program, "environmentCurvedClouds",
                scene->environment.cloud_geometry == HENKA_SCENE_CLOUD_GEOMETRY_SPHERICAL);
            henka_set_uniform_vec4(program, "environmentCloudShape", cloud_shape);
            henka_set_uniform_vec4(program, "environmentCloudMotion", cloud_motion);
            henka_set_uniform_float(program, "environmentAerialDensity", scene->environment.aerial_perspective_density);
        }
        henka_set_uniform_vec3(program, "environmentGroundAlbedo", scene->environment.atmosphere.ground_albedo);
        henka_set_uniform_float(program, "environmentHorizonIntensity", scene->environment.atmosphere.horizon_intensity);
        henka_set_uniform_float(program, "environmentSunAngularRadius", scene->environment.sun.enabled ? scene->environment.sun.angular_radius : 0.00465f);
        henka_set_uniform_vec3(program, "environmentMoonDirection", scene->environment.moon.enabled ? henka_vec3_normalize(scene->environment.moon.direction) : ((henka_vec3){0.0f, -1.0f, 0.0f}));
        henka_set_uniform_vec3(program, "environmentMoonColor", scene->environment.moon.enabled ? scene->environment.moon.color : ((henka_vec3){0.0f, 0.0f, 0.0f}));
        henka_set_uniform_float(program, "environmentMoonAngularRadius",
            scene->environment.moon.enabled ? scene->environment.moon.angular_radius : 0.0045f);
        henka_set_uniform_float(
            program,
            "environmentMoonIntensity",
            policy.use_scene_lighting && scene->environment.moon.enabled
                ? scene->environment.moon.intensity * (1.0f - scene->environment.moon_dark_fraction)
                : 0.0f);
        henka_set_uniform_float(program, "environmentMoonDiscIntensity",
            policy.use_scene_lighting && scene->environment.moon.enabled ? scene->environment.moon.intensity : 0.0f);
        henka_set_uniform_float(program, "environmentMoonLitFraction", 1.0f - scene->environment.moon_dark_fraction);
        henka_set_uniform_bool(program, "environmentStarsEnabled",
            policy.use_scene_environment && scene->environment.stars.enabled);
        henka_set_uniform_float(program, "environmentStarsIntensity", scene->environment.stars.intensity);
        henka_set_uniform_float(program, "environmentStarsRotation", scene->environment.stars.rotation);
        henka_set_uniform_int(program, "environmentTexture", 6);
        henka_set_uniform_bool(
            program,
            "useEnvironmentTexture",
            policy.use_scene_environment &&
            (!helper_entity || entity->material.terrain_layers_enabled) &&
            scene->environment.mode == HENKA_SCENE_ENVIRONMENT_HDRI &&
            scene->environment.hdr_texture != NULL &&
            scene->environment.hdr_texture->backend_data != NULL);
        henka_set_uniform_float(program, "environmentRotation", scene->environment.hdr_rotation);
        henka_set_uniform_int_owned(program, shader_data, "iblIrradianceMap", 7);
        henka_set_uniform_int_owned(program, shader_data, "iblPrefilterMap", 8);
        henka_set_uniform_int_owned(program, shader_data, "iblBrdfLut", 9);
        henka_set_uniform_float_owned(
            program,
            shader_data,
            "iblPrefilterMaxLod",
            ibl_prefilter_max_lod);
        henka_set_uniform_float_owned(
            program,
            shader_data,
            "iblDiagnosticPrefilterLod",
            renderer->ibl_diagnostic_prefilter_lod);
        henka_set_uniform_bool_owned(
            program,
            shader_data,
            "useIBL",
            policy.use_scene_environment &&
            (!helper_entity || entity->material.terrain_layers_enabled) &&
            (scene->environment.mode == HENKA_SCENE_ENVIRONMENT_HDRI ||
             scene->environment.mode == HENKA_SCENE_ENVIRONMENT_PROCEDURAL) &&
            state->ibl_ready);
        henka_set_uniform_bool_owned(program, shader_data, "useDynamicIBL",
            live_ibl_for_scene && (!helper_entity || entity->material.terrain_layers_enabled));
        henka_set_uniform_bool_owned(program, shader_data, "useIblBrdfLut",
            policy.use_scene_environment && (!helper_entity || entity->material.terrain_layers_enabled) &&
            (state->ibl_ready || live_ibl_for_scene) && state->ibl_brdf_lut != 0U);
        henka_set_uniform_int_owned(
            program,
            shader_data,
            "iblDiagnosticMode",
            (int)renderer->ibl_diagnostic_mode);
        henka_set_uniform_vec3_owned(
            program,
            shader_data,
            "reflectionProbePosition",
            use_reflection_probe_box_projection ? reflection_probe.position : (henka_vec3){0.0f, 0.0f, 0.0f});
        henka_set_uniform_vec3_owned(
            program,
            shader_data,
            "reflectionProbeExtents",
            use_reflection_probe_box_projection ? reflection_probe.extents : (henka_vec3){1.0f, 1.0f, 1.0f});
        henka_set_uniform_bool_owned(program, shader_data, "useReflectionProbe", use_reflection_probe);
        henka_set_uniform_bool_owned(
            program,
            shader_data,
            "useReflectionProbeBoxProjection",
            use_reflection_probe_box_projection);
        henka_set_uniform_int_owned(program, shader_data, "reflectionProbeMap", 10);
        henka_set_uniform_bool_owned(program, shader_data, "useReflectionProbeMap", use_reflection_probe_map);
        henka_set_uniform_int_owned(program, shader_data, "reflectionProbeMapSecondary", 26);
        henka_set_uniform_bool_owned(
            program,
            shader_data,
            "useReflectionProbeMapSecondary",
            use_reflection_probe_map_secondary);
        henka_set_uniform_vec3_owned(
            program,
            shader_data,
            "reflectionProbePositionSecondary",
            use_reflection_probe_map_secondary ?
                reflection_probe_secondary.position : (henka_vec3){0.0f, 0.0f, 0.0f});
        henka_set_uniform_vec3_owned(
            program,
            shader_data,
            "reflectionProbeExtentsSecondary",
            use_reflection_probe_map_secondary ?
                reflection_probe_secondary.extents : (henka_vec3){1.0f, 1.0f, 1.0f});
        henka_set_uniform_bool_owned(
            program,
            shader_data,
            "useReflectionProbeBoxProjectionSecondary",
            use_reflection_probe_map_secondary && reflection_probe_secondary.box_projection);
        henka_set_uniform_float_owned(
            program,
            shader_data,
            "reflectionProbeBlendWeight",
            use_reflection_probe_map_secondary ? reflection_probe_blend_weight : 0.0f);
        henka_set_uniform_bool_owned(
            program,
            shader_data,
            "useReflectionProbeDiffuse",
            use_reflection_probe_diffuse);
        henka_set_uniform_int(program, "localLightCount", local_light_count);
        henka_set_uniform_vec4_array_owned(
            program,
            shader_data,
            "localLightPositionRange[0]",
            local_light_position_range,
            (int)HENKA_SCENE_MAX_LOCAL_LIGHTS);
        henka_set_uniform_vec4_array_owned(
            program,
            shader_data,
            "localLightColorIntensity[0]",
            local_light_color_intensity,
            (int)HENKA_SCENE_MAX_LOCAL_LIGHTS);
        henka_set_uniform_vec4_array_owned(
            program,
            shader_data,
            "localLightDirectionInner[0]",
            local_light_direction_inner,
            (int)HENKA_SCENE_MAX_LOCAL_LIGHTS);
        henka_set_uniform_vec4_array_owned(
            program,
            shader_data,
            "localLightOuterType[0]",
            local_light_outer_type,
            (int)HENKA_SCENE_MAX_LOCAL_LIGHTS);
        henka_set_uniform_bool(
            program,
            "fogEnabled",
            (!helper_entity || entity->material.terrain_layers_enabled) && scene->fog.enabled);
        henka_set_uniform_int(program, "fogMode", (int)scene->fog.mode);
        henka_set_uniform_vec3(program, "fogColor", scene->fog.color);
        henka_set_uniform_float(program, "fogStartDistance", scene->fog.start_distance);
        henka_set_uniform_float(program, "fogEndDistance", scene->fog.end_distance);
        henka_set_uniform_float(program, "fogDensity", scene->fog.density);
        henka_set_uniform_bool(
            program,
            "useTexture",
            use_texture);
        henka_set_uniform_bool(
            program,
            "useVertexColor",
            !helper_entity &&
                henka_opengl_uses_vertex_color(selected_mesh, &entity->material) &&
                policy.use_material_base_color);
        henka_set_uniform_bool(program,"useParticleScattering",
            !helper_entity && !editor_surface && policy.use_material_base_color &&
            entity->material.type==HENKA_MATERIAL_TYPE_PARTICLE_SCATTER && use_lighting);
        henka_set_uniform_int(program,"particleEnvironmentSampleCount",6);
        henka_set_uniform_bool(
            program,
            "useLighting",
            use_lighting);
        henka_set_uniform_int(
            program,
            "baseColorTexture",
            0);
        henka_set_uniform_int(program, "baseColorUvSet", entity->material.base_color_uv_set);
        henka_set_uniform_int(program, "normalTexture", 1);
        henka_set_uniform_int(program, "normalUvSet", entity->material.normal_uv_set);
        henka_set_uniform_int(program, "metallicRoughnessTexture", 2);
        henka_set_uniform_int(program, "metallicRoughnessUvSet", entity->material.metallic_roughness_uv_set);
        henka_set_uniform_int(program, "occlusionTexture", 3);
        henka_set_uniform_int(program, "occlusionUvSet", entity->material.occlusion_uv_set);
        henka_set_uniform_int(program, "emissiveTexture", 4);
        henka_set_uniform_int(program, "transmissionTexture", 15);
        henka_set_uniform_int(program, "thicknessTexture", 14);
        henka_set_uniform_int(program, "emissiveUvSet", entity->material.emissive_uv_set);
        {
            float terrain_layer_colors[HENKA_MATERIAL_TERRAIN_LAYER_COUNT * 4U] = {0.0f};
            float terrain_layer_parameters[HENKA_MATERIAL_TERRAIN_LAYER_COUNT * 4U] = {0.0f};
            int terrain_layer_base_color_available[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {0};
            int terrain_layer_normal_available[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {0};
            int terrain_layer_metallic_roughness_available[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {0};
            int terrain_layer_base_color_units[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {14, 15, 16, 17};
            int terrain_layer_normal_units[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {18, 19, 20, 21};
            int terrain_layer_metallic_roughness_units[HENKA_MATERIAL_TERRAIN_LAYER_COUNT] = {22, 23, 24, 25};
            uint32_t layer_index;
            for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
            {
                const henka_material_layer* layer = &entity->material.terrain_layers[layer_index];
                const henka_opengl_texture_data* layer_base_color = layer->base_color_texture != NULL ?
                    (const henka_opengl_texture_data*)layer->base_color_texture->backend_data : NULL;
                const henka_opengl_texture_data* layer_normal = layer->normal_texture != NULL ?
                    (const henka_opengl_texture_data*)layer->normal_texture->backend_data : NULL;
                const henka_opengl_texture_data* layer_metallic_roughness = layer->metallic_roughness_texture != NULL ?
                    (const henka_opengl_texture_data*)layer->metallic_roughness_texture->backend_data : NULL;
                terrain_layer_colors[layer_index * 4U + 0U] = layer->base_color.x;
                terrain_layer_colors[layer_index * 4U + 1U] = layer->base_color.y;
                terrain_layer_colors[layer_index * 4U + 2U] = layer->base_color.z;
                terrain_layer_colors[layer_index * 4U + 3U] = layer->base_color.w;
                terrain_layer_parameters[layer_index * 4U + 0U] = layer->metallic;
                terrain_layer_parameters[layer_index * 4U + 1U] = layer->roughness;
                terrain_layer_parameters[layer_index * 4U + 2U] = layer->texture_scale_meters;
                terrain_layer_parameters[layer_index * 4U + 3U] = layer->normal_scale;
                terrain_layer_base_color_available[layer_index] = layer_base_color != NULL && layer_base_color->texture_id != 0U;
                terrain_layer_normal_available[layer_index] = layer_normal != NULL && layer_normal->texture_id != 0U;
                terrain_layer_metallic_roughness_available[layer_index] = layer_metallic_roughness != NULL && layer_metallic_roughness->texture_id != 0U;
            }
            henka_set_uniform_bool_owned(
                program,
                shader_data,
                "useTerrainLayers",
                entity->material.terrain_layers_enabled &&
                henka_renderer_get_viewport_shading_mode(renderer) >=
                    HENKA_VIEWPORT_SHADING_MATERIAL_PREVIEW);
            henka_set_uniform_vec4_array_owned(
                program, shader_data, "terrainLayerBaseColor[0]", terrain_layer_colors, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_vec4_array_owned(
                program, shader_data, "terrainLayerParameters[0]", terrain_layer_parameters, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_int_array_owned(
                program, shader_data, "terrainLayerBaseColorAvailable[0]", terrain_layer_base_color_available, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_int_array_owned(
                program, shader_data, "terrainLayerNormalAvailable[0]", terrain_layer_normal_available, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_int_array_owned(
                program, shader_data, "terrainLayerMetallicRoughnessAvailable[0]", terrain_layer_metallic_roughness_available, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_int_array_owned(
                program, shader_data, "terrainLayerBaseColorTextures[0]", terrain_layer_base_color_units, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_int_array_owned(
                program, shader_data, "terrainLayerNormalTextures[0]", terrain_layer_normal_units, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
            henka_set_uniform_int_array_owned(
                program, shader_data, "terrainLayerMetallicRoughnessTextures[0]", terrain_layer_metallic_roughness_units, HENKA_MATERIAL_TERRAIN_LAYER_COUNT);
        }
        henka_set_uniform_bool(program, "useNormalTexture",
            normal_texture_data != NULL && normal_texture_data->texture_id != 0U);
        henka_set_uniform_bool(program, "useMetallicRoughnessTexture",
            metallic_roughness_texture_data != NULL && metallic_roughness_texture_data->texture_id != 0U);
        henka_set_uniform_bool(program, "useOcclusionTexture",
            occlusion_texture_data != NULL && occlusion_texture_data->texture_id != 0U);
        henka_set_uniform_bool(program, "useEmissiveTexture",
            emissive_texture_data != NULL && emissive_texture_data->texture_id != 0U);
        henka_set_uniform_float(program, "metallic", entity->material.metallic);
        henka_set_uniform_float(program, "roughness", entity->material.roughness);
        henka_set_uniform_float(program, "specularFactor", entity->material.specular_factor);
        henka_set_uniform_vec3(program, "specularColor", entity->material.specular_color);
        henka_set_uniform_float(program, "ior", entity->material.ior);
        henka_set_uniform_float(program, "transmission", entity->material.transmission);
        henka_set_uniform_int(program, "transmissionUvSet", entity->material.transmission_uv_set);
        henka_set_uniform_bool(program, "useTransmissionTexture",
            !entity->material.terrain_layers_enabled &&
            transmission_texture_data != NULL && transmission_texture_data->texture_id != 0U);
        henka_set_uniform_float(program, "subsurface", entity->material.subsurface);
        henka_set_uniform_float(program, "thickness", entity->material.thickness);
        henka_set_uniform_int(program, "thicknessUvSet", entity->material.thickness_uv_set);
        henka_set_uniform_bool(program, "useThicknessTexture",
            thickness_texture_data != NULL && thickness_texture_data->texture_id != 0U);
        henka_set_uniform_float(program, "attenuationDistance", entity->material.attenuation_distance);
        henka_set_uniform_vec3(program, "attenuationColor", entity->material.attenuation_color);
        henka_set_uniform_vec3(program, "subsurfaceColor", entity->material.subsurface_color);
        henka_set_uniform_float(program, "normalScale", entity->material.normal_scale);
        henka_set_uniform_float(program, "occlusionStrength", entity->material.occlusion_strength);
        henka_set_uniform_vec3(program, "emissiveColor", entity->material.emissive_color);
        henka_set_uniform_float(program, "emissiveStrength", entity->material.emissive_strength);
        henka_set_uniform_float(program, "clearcoat", entity->material.clearcoat);
        henka_set_uniform_float(program, "clearcoatRoughness", entity->material.clearcoat_roughness);
        henka_set_uniform_vec3(program, "sheenColor", entity->material.sheen_color);
        henka_set_uniform_float(program, "sheenRoughness", entity->material.sheen_roughness);
        henka_set_uniform_int(program, "alphaMode", (int)entity->material.alpha_mode);
        henka_set_uniform_float(program, "alphaCutoff", entity->material.alpha_cutoff);
        henka_set_uniform_bool(program, "doubleSided", entity->material.double_sided);
        {
            /* A legacy/custom material may not understand the optional
             * ownership flag. Never feed a moon depth map to its primary
             * light shadow calculation. */
            const bool supports_moon_shadow = henka_opengl_shader_uniform_location(
                program, shader_data, "shadowSourceMoon") >= 0;
            const bool receives_directional_shadow = directional_shadows_for_scene &&
                entity->material.receive_shadows && (!shadow_source_moon || supports_moon_shadow);
            henka_set_uniform_int(program, "shadowMap", 5);
            henka_set_uniform_bool_owned(program, shader_data, "shadowSourceMoon",
                directional_shadows_for_scene && shadow_source_moon);
            henka_set_uniform_bool(program, "useShadowMap", receives_directional_shadow);
            henka_set_uniform_int(program, "cascadeShadowMap", 12);
            henka_set_uniform_bool(program, "useCascadeShadowMap",
                receives_directional_shadow && state->cascade_shadow_framebuffer_complete &&
                state->cascade_shadow_depth_texture != 0U);
        }
        henka_set_uniform_float(program, "cascadeSplitDistance", 18.0f);
        henka_set_uniform_float(program, "cascadeBlendDistance", 4.0f);
        henka_set_uniform_int(program, "pointShadowMap", 13);
        henka_set_uniform_bool(program, "usePointShadowMap",
            rendered && point_shadow_light_index >= 0 &&
            state->point_shadow_depth_texture != 0U && entity->material.receive_shadows);
        {
            henka_vec3 point_shadow_position = {0.0f, 0.0f, 0.0f};
            float point_shadow_far_plane = 1.0f;
            if(point_shadow_light){
                point_shadow_position=point_shadow_light->position;
                point_shadow_far_plane=fmaxf(0.1f,fminf(point_shadow_light->range,10000.0f));
            }
            henka_set_uniform_vec3(program, "pointShadowLightPosition", point_shadow_position);
            henka_set_uniform_float(program, "pointShadowFarPlane", point_shadow_far_plane);
        }
        henka_set_uniform_int(program, "localShadowMap", 11);
        henka_set_uniform_bool(program, "useLocalShadowMap",
            rendered && local_shadow_light_index >= 0 &&
            state->local_shadow_depth_texture != 0U && entity->material.receive_shadows);
#undef henka_set_uniform_mat4
#undef henka_set_uniform_vec4
#undef henka_set_uniform_vec3
#undef henka_set_uniform_bool
#undef henka_set_uniform_int
#undef henka_set_uniform_float

        if (entity->material.double_sided)
        {
            glDisable(GL_CULL_FACE);
        }
        else
        {
            glEnable(GL_CULL_FACE);
        }
        if (entity->material.alpha_mode == HENKA_MATERIAL_ALPHA_BLENDED)
        {
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glDepthMask(GL_FALSE);
        }
        else
        {
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
        }

        glBindTexture(
            GL_TEXTURE_2D,
            use_texture ?
                texture_data->texture_id :
                0U);
        g_gl.ActiveTexture(GL_TEXTURE1);
        glBindTexture(GL_TEXTURE_2D,
            normal_texture_data != NULL ? normal_texture_data->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE2);
        glBindTexture(GL_TEXTURE_2D,
            metallic_roughness_texture_data != NULL ? metallic_roughness_texture_data->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE3);
        glBindTexture(GL_TEXTURE_2D,
            occlusion_texture_data != NULL ? occlusion_texture_data->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE4);
        glBindTexture(GL_TEXTURE_2D,
            emissive_texture_data != NULL ? emissive_texture_data->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE5);
        glBindTexture(GL_TEXTURE_2D,
            rendered ? state->shadow_depth_texture : 0U);
        g_gl.ActiveTexture(GL_TEXTURE6);
        glBindTexture(
            GL_TEXTURE_2D,
            (!helper_entity || entity->material.terrain_layers_enabled) &&
            scene->environment.hdr_texture != NULL &&
            scene->environment.hdr_texture->backend_data != NULL ?
            ((const henka_opengl_texture_data*)scene->environment.hdr_texture->backend_data)->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_CUBE_MAP,
            policy.use_scene_environment && (!helper_entity || entity->material.terrain_layers_enabled) ?
                (state->ibl_ready ? state->ibl_irradiance_cube :
                    live_ibl_for_scene ? state->dynamic_ibl_irradiance : 0U) : 0U);
        g_gl.ActiveTexture(GL_TEXTURE8);
        glBindTexture(GL_TEXTURE_CUBE_MAP,
            policy.use_scene_environment && (!helper_entity || entity->material.terrain_layers_enabled) ?
                (state->ibl_ready ? state->ibl_prefilter_cube :
                    live_ibl_for_scene ? state->dynamic_ibl_radiance : 0U) : 0U);
        g_gl.ActiveTexture(GL_TEXTURE9);
        glBindTexture(GL_TEXTURE_2D,
            (!helper_entity || entity->material.terrain_layers_enabled) && (state->ibl_ready || live_ibl_for_scene) ?
                state->ibl_brdf_lut : 0U);
        g_gl.ActiveTexture(GL_TEXTURE10);
        glBindTexture(GL_TEXTURE_CUBE_MAP,
            use_reflection_probe_map ? state->reflection_probe_cubes[reflection_probe_index] : 0U);
        g_gl.ActiveTexture(GL_TEXTURE11);
        glBindTexture(GL_TEXTURE_2D,
            rendered && local_shadow_light_index >= 0 ? state->local_shadow_depth_texture : 0U);
        g_gl.ActiveTexture(GL_TEXTURE12);
        glBindTexture(GL_TEXTURE_2D,
            rendered ? state->cascade_shadow_depth_texture : 0U);
        g_gl.ActiveTexture(GL_TEXTURE13);
        glBindTexture(GL_TEXTURE_CUBE_MAP,
            rendered && point_shadow_light_index >= 0 ? state->point_shadow_depth_texture : 0U);
        g_gl.ActiveTexture(GL_TEXTURE14);
        glBindTexture(GL_TEXTURE_2D,
            (!entity->material.terrain_layers_enabled && thickness_texture_data != NULL) ?
                thickness_texture_data->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE15);
        glBindTexture(GL_TEXTURE_2D,
            (!entity->material.terrain_layers_enabled && transmission_texture_data != NULL) ?
                transmission_texture_data->texture_id : 0U);
        g_gl.ActiveTexture(GL_TEXTURE26);
        glBindTexture(GL_TEXTURE_CUBE_MAP,
            use_reflection_probe_map_secondary ?
                state->reflection_probe_cubes[reflection_probe_secondary_index] : 0U);
        {
            uint32_t layer_index;
            for (layer_index = 0U; layer_index < HENKA_MATERIAL_TERRAIN_LAYER_COUNT; ++layer_index)
            {
                const henka_material_layer* layer = &entity->material.terrain_layers[layer_index];
                const henka_opengl_texture_data* layer_base_color_texture = layer->base_color_texture != NULL ?
                    (const henka_opengl_texture_data*)layer->base_color_texture->backend_data : NULL;
                const henka_opengl_texture_data* normal = layer->normal_texture != NULL ?
                    (const henka_opengl_texture_data*)layer->normal_texture->backend_data : NULL;
                const henka_opengl_texture_data* metallic_roughness = layer->metallic_roughness_texture != NULL ?
                    (const henka_opengl_texture_data*)layer->metallic_roughness_texture->backend_data : NULL;
                g_gl.ActiveTexture((GLenum)(GL_TEXTURE14 + layer_index));
                glBindTexture(GL_TEXTURE_2D, layer_base_color_texture != NULL ? layer_base_color_texture->texture_id : 0U);
                g_gl.ActiveTexture((GLenum)(GL_TEXTURE18 + layer_index));
                glBindTexture(GL_TEXTURE_2D, normal != NULL ? normal->texture_id : 0U);
                g_gl.ActiveTexture((GLenum)(GL_TEXTURE22 + layer_index));
                glBindTexture(GL_TEXTURE_2D, metallic_roughness != NULL ? metallic_roughness->texture_id : 0U);
            }
        }
        g_gl.ActiveTexture(GL_TEXTURE0);
        if (!material_sections_active && instance_count == 1U && pass == 0U && !helper_entity &&
            draw_index < HENKA_OPENGL_OCCLUSION_QUERY_CAPACITY &&
            state->occlusion_queries[draw_index] != 0U)
        {
            g_gl.BeginQuery(
                GL_ANY_SAMPLES_PASSED,
                state->occlusion_queries[draw_index]);
            occlusion_query_active = true;
        }
        if (instance_count > 1U)
        {
            g_gl.BindBuffer(GL_ARRAY_BUFFER, state->instance_buffer);
            g_gl.BufferData(
                GL_ARRAY_BUFFER,
                (GLsizeiptr)(instance_count * sizeof(state->instance_data[0])),
                state->instance_data,
                GL_STREAM_DRAW);
            henka_opengl_prepare_instance_attributes(state, mesh_data);
            henka_set_uniform_bool_owned(program, shader_data, "useInstancing", true);
            if (draw_part_scoped && draw_section != NULL)
            {
                g_gl.DrawElementsInstanced(
                    mesh_data->primitive_mode,
                    (GLsizei)draw_section->index_count,
                    GL_UNSIGNED_INT,
                    (const void*)(uintptr_t)(draw_section->first_index * sizeof(uint32_t)),
                    (GLsizei)instance_count);
            }
            else
            {
                g_gl.DrawElementsInstanced(
                    mesh_data->primitive_mode,
                    mesh_data->index_count,
                    GL_UNSIGNED_INT,
                    0,
                    (GLsizei)instance_count);
            }
            henka_opengl_reset_instance_attributes(mesh_data);
            state->scene_instanced_draw_calls += 1U;
            state->scene_instanced_entities += (uint32_t)instance_count;
        }
        else
        {
            if (draw_part_scoped)
            {
                const henka_opengl_mesh_data* part_mesh_data = mesh_data;
                if (part_mesh_data == NULL)
                {
                    continue;
                }
                g_gl.BindVertexArray(part_mesh_data->vao);
                if (draw_section != NULL)
                {
                    glDrawElements(
                        part_mesh_data->primitive_mode,
                        (GLsizei)draw_section->index_count,
                        GL_UNSIGNED_INT,
                        (const void*)(uintptr_t)(draw_section->first_index * sizeof(uint32_t)));
                }
                else
                {
                    glDrawElements(
                        part_mesh_data->primitive_mode,
                        part_mesh_data->index_count,
                        GL_UNSIGNED_INT,
                        0);
                }
            }
            else
            {
                for (part_index = 0U; part_index < henka_mesh_get_part_count(selected_mesh); ++part_index)
                {
                    const henka_opengl_mesh_data* part_mesh_data =
                        (const henka_opengl_mesh_data*)selected_mesh->parts[part_index].backend_data;
                    if (part_mesh_data == NULL)
                    {
                        continue;
                    }
                    g_gl.BindVertexArray(part_mesh_data->vao);
                    glDrawElements(
                        part_mesh_data->primitive_mode,
                        part_mesh_data->index_count,
                        GL_UNSIGNED_INT,
                        0);
                }
            }
        }
        if (occlusion_query_active)
        {
            g_gl.EndQuery(GL_ANY_SAMPLES_PASSED);
            state->occlusion_query_valid[draw_index] = true;
            state->occlusion_query_scene_revision[draw_index] = scene->render_revision;
        }
        state->scene_draw_calls += 1U;
        if (entity->material.terrain_layers_enabled)
        {
            if (state->reflection_probe_capture_active)
            {
                state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_PROBE_CAPTURE;
            }
            else
            {
                state->scene_terrain_draw_calls += 1U;
                state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_COLOR;
                if (policy.use_hdr_presentation && state->hdr_depth_buffer != 0U)
                    state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_DEPTH;
                if (scene->fog.enabled)
                    state->scene_terrain_pass_flags |= HENKA_RENDERED_TERRAIN_PASS_FOG;
            }
        }
        if (!visible_entity_counted)
        {
            state->scene_visible_entities += (uint32_t)instance_count;
            visible_entity_counted = true;
        }
        if (pass == 0U && instance_count > batch_advance)
        {
            batch_advance = instance_count;
        }
        }
        entity = source_entity;
        if (pass == 0U && batch_advance > 1U)
        {
            index += batch_advance - 1U;
        }
        }
    }

    if (state->occlusion_queries[0] != 0U)
    {
        state->occlusion_query_view_projection = current_view_projection;
        state->occlusion_history_valid = true;
    }
    if (policy.use_hdr_presentation && !state->reflection_probe_capture_active)
    {
        if (policy.use_rendered_post_processing)
        {
            henka_opengl_draw_bloom(state);
        }
        g_gl.BindFramebuffer(GL_FRAMEBUFFER, 0U);
        henka_opengl_present_hdr(renderer, state, scene, policy.use_rendered_post_processing);
    }
    if (gpu_query_active)
    {
        g_gl.EndQuery(GL_TIME_ELAPSED);
        state->scene_gpu_query_pending = true;
    }
    {
        Uint64 cpu_end_ticks = SDL_GetPerformanceCounter();
        Uint64 frequency = SDL_GetPerformanceFrequency();
        state->scene_cpu_time_milliseconds = frequency > 0U ?
            (double)(cpu_end_ticks - cpu_start_ticks) * 1000.0 / (double)frequency : 0.0;
    }
    g_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
    g_gl.BindVertexArray(0);
    henka_opengl_reset_frame_texture_bindings();
    g_gl.UseProgram(0);
    glDisable(GL_BLEND);
    glDepthMask(GL_TRUE);
    glDisable(GL_SCISSOR_TEST);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (!state->reflection_probe_capture_active)
    {
        for (index = 0U; index < scene->entity_capacity; ++index)
        {
            henka_scene_entity_record* entity = &scene->entities[index];
            if (entity->active)
            {
                entity->previous_transform = entity->transform;
                entity->previous_transform_valid = true;
            }
        }
        state->previous_view_projection = current_view_projection;
        state->previous_view_projection_valid = true;
        state->previous_cut_camera = scene->camera;
        state->previous_cut_camera_valid = true;
        state->previous_scene = scene;
        state->previous_scene_content_revision = scene->content_revision;
        state->previous_scene_valid = true;
    }
    return HENKA_SUCCESS;
}

void henka_opengl_renderer_get_scene_diagnostics(
    const struct henka_renderer* renderer,
    uint32_t* out_draw_calls,
    uint32_t* out_terrain_draw_calls,
    uint32_t* out_terrain_shadow_draw_calls,
    uint32_t* out_visible_entities,
    uint32_t* out_culled_entities,
    uint32_t* out_budget_dropped_entities,
    uint32_t* out_lod_entities,
    uint32_t* out_lod_fallback_entities,
    uint32_t* out_instanced_draw_calls,
    uint32_t* out_instanced_entities,
    uint32_t* out_occlusion_tested_entities,
    uint32_t* out_occlusion_culled_entities,
    uint32_t* out_transparent_sort_overflow_entities,
    double* out_cpu_time_milliseconds,
    double* out_gpu_time_milliseconds,
    bool* out_gpu_timing_available,
    uint32_t* out_terrain_pass_flags)
{
    const henka_opengl_renderer_state* state = renderer != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_draw_calls != NULL)
    {
        *out_draw_calls = state != NULL ? state->scene_draw_calls : 0U;
    }
    if (out_terrain_draw_calls != NULL)
    {
        *out_terrain_draw_calls = state != NULL ? state->scene_terrain_draw_calls : 0U;
    }
    if (out_terrain_shadow_draw_calls != NULL)
    {
        *out_terrain_shadow_draw_calls = state != NULL ? state->scene_terrain_shadow_draw_calls : 0U;
    }
    if (out_visible_entities != NULL)
    {
        *out_visible_entities = state != NULL ? state->scene_visible_entities : 0U;
    }
    if (out_culled_entities != NULL)
    {
        *out_culled_entities = state != NULL ? state->scene_culled_entities : 0U;
    }
    if (out_budget_dropped_entities != NULL)
    {
        *out_budget_dropped_entities = state != NULL ?
            state->scene_budget_dropped_entities : 0U;
    }
    if (out_lod_entities != NULL)
    {
        *out_lod_entities = state != NULL ? state->scene_lod_entities : 0U;
    }
    if (out_lod_fallback_entities != NULL)
    {
        *out_lod_fallback_entities = state != NULL ? state->scene_lod_fallback_entities : 0U;
    }
    if (out_instanced_draw_calls != NULL)
    {
        *out_instanced_draw_calls = state != NULL ? state->scene_instanced_draw_calls : 0U;
    }
    if (out_instanced_entities != NULL)
    {
        *out_instanced_entities = state != NULL ? state->scene_instanced_entities : 0U;
    }
    if (out_occlusion_tested_entities != NULL)
    {
        *out_occlusion_tested_entities = state != NULL ? state->scene_occlusion_tested_entities : 0U;
    }
    if (out_occlusion_culled_entities != NULL)
    {
        *out_occlusion_culled_entities = state != NULL ? state->scene_occlusion_culled_entities : 0U;
    }
    if (out_transparent_sort_overflow_entities != NULL)
    {
        *out_transparent_sort_overflow_entities = state != NULL ?
            state->transparent_sort_overflow_entities : 0U;
    }
    if (out_cpu_time_milliseconds != NULL)
    {
        *out_cpu_time_milliseconds = state != NULL ? state->scene_cpu_time_milliseconds : 0.0;
    }
    if (out_gpu_time_milliseconds != NULL)
    {
        *out_gpu_time_milliseconds = state != NULL ? state->scene_gpu_time_milliseconds : 0.0;
    }
    if (out_gpu_timing_available != NULL)
    {
        *out_gpu_timing_available = state != NULL && state->gpu_timing_available;
    }
    if (out_terrain_pass_flags != NULL)
    {
        *out_terrain_pass_flags = state != NULL ? state->scene_terrain_pass_flags : 0U;
    }
}

void henka_opengl_renderer_get_memory_diagnostics(
    const struct henka_renderer* renderer,
    uint64_t* out_gpu_bytes,
    uint64_t* out_gpu_peak_bytes,
    uint64_t* out_mesh_bytes,
    uint64_t* out_texture_bytes,
    uint64_t* out_render_target_bytes,
    uint32_t* out_mesh_count,
    uint32_t* out_texture_count,
    bool* out_overflow)
{
    const henka_opengl_renderer_state* state = renderer != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_gpu_bytes != NULL)
    {
        *out_gpu_bytes = state != NULL ? state->tracked_gpu_bytes : 0U;
    }
    if (out_gpu_peak_bytes != NULL)
    {
        *out_gpu_peak_bytes = state != NULL ? state->tracked_gpu_peak_bytes : 0U;
    }
    if (out_mesh_bytes != NULL)
    {
        *out_mesh_bytes = state != NULL ? state->tracked_mesh_bytes : 0U;
    }
    if (out_texture_bytes != NULL)
    {
        *out_texture_bytes = state != NULL ? state->tracked_texture_bytes : 0U;
    }
    if (out_render_target_bytes != NULL)
    {
        *out_render_target_bytes = state != NULL ? state->tracked_render_target_bytes : 0U;
    }
    if (out_mesh_count != NULL)
    {
        *out_mesh_count = state != NULL ? state->tracked_mesh_count : 0U;
    }
    if (out_texture_count != NULL)
    {
        *out_texture_count = state != NULL ? state->tracked_texture_count : 0U;
    }
    if (out_overflow != NULL)
    {
        *out_overflow = state != NULL && state->memory_overflow;
    }
}

static henka_result henka_opengl_delete_retired_ui_font_texture(
    henka_opengl_ui_font_residency* residency,
    const char* operation)
{
    henka_result result;

    if (residency == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (residency->retired_texture == 0U)
    {
        return HENKA_SUCCESS;
    }

    henka_opengl_discard_prior_texture_errors(operation);
    glDeleteTextures(1, &residency->retired_texture);
    result = henka_opengl_collect_texture_errors(operation);
    if (result == HENKA_SUCCESS)
    {
        residency->retired_texture = 0U;
    }
    return result;
}

static henka_result henka_opengl_upload_ui_font_atlas(
    const henka_ui_font_raster_profile* profile,
    uint16_t app_scale_percent,
    uint64_t graphics_context_identity,
    henka_opengl_ui_font_residency* out_candidate)
{
    henka_ui_font_raster_profile_info profile_info;
    henka_opengl_texture_binding_state previous_texture_state;
    const uint8_t* atlas;
    uint32_t atlas_width = 0U;
    uint32_t atlas_height = 0U;
    size_t atlas_bytes;
    GLint previous_unpack_alignment = 4;
    GLint previous_unpack_buffer = 0;
    GLint max_texture_size = 0;
    GLuint candidate_texture = 0U;
    henka_result upload_result;
    henka_result restore_result;

    if (out_candidate != NULL)
    {
        memset(out_candidate, 0, sizeof(*out_candidate));
    }
    if (profile == NULL || out_candidate == NULL || graphics_context_identity == 0U ||
        !henka_ui_font_raster_profile_get_info(profile, app_scale_percent, &profile_info))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    atlas = henka_ui_font_raster_profile_get_atlas(
        profile, app_scale_percent, &atlas_width, &atlas_height);
    if (atlas == NULL || atlas_width == 0U || atlas_height == 0U ||
        atlas_width > (uint32_t)INT_MAX || atlas_height > (uint32_t)INT_MAX ||
        profile_info.atlas_width != atlas_width ||
        profile_info.atlas_height != atlas_height ||
        profile_info.key.app_scale_percent != app_scale_percent ||
        profile_info.key.graphics_context_identity != graphics_context_identity ||
        !henka_checked_size_multiply((size_t)atlas_width, (size_t)atlas_height, &atlas_bytes) ||
        atlas_bytes != profile_info.coverage_bytes)
    {
        return HENKA_ERROR_ASSET_SOURCE;
    }

    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &max_texture_size);
    if (max_texture_size <= 0 || atlas_width > (uint32_t)max_texture_size ||
        atlas_height > (uint32_t)max_texture_size)
    {
        HENKA_LOG_ERROR(
            "UI font atlas %ux%u exceeds this context's GL_MAX_TEXTURE_SIZE=%d",
            atlas_width, atlas_height, max_texture_size);
        return HENKA_ERROR_LIMIT;
    }

    henka_opengl_capture_texture_binding_state(&previous_texture_state);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previous_unpack_alignment);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previous_unpack_buffer);
    henka_opengl_discard_prior_texture_errors("UI font atlas upload");
    glGenTextures(1, &candidate_texture);
    upload_result = candidate_texture != 0U ? HENKA_SUCCESS : HENKA_ERROR_RENDERER;
    if (candidate_texture != 0U)
    {
        out_candidate->texture = candidate_texture;
        out_candidate->key = profile_info.key;
        out_candidate->atlas_width = atlas_width;
        out_candidate->atlas_height = atlas_height;
    }
    if (upload_result == HENKA_SUCCESS)
    {
        g_gl.ActiveTexture(GL_TEXTURE0);
        g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0U);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glBindTexture(GL_TEXTURE_2D, candidate_texture);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            GL_R8,
            (GLsizei)atlas_width,
            (GLsizei)atlas_height,
            0,
            GL_RED,
            GL_UNSIGNED_BYTE,
            atlas);
        upload_result = henka_opengl_collect_texture_errors("UI font atlas upload");
    }

    henka_opengl_restore_texture_binding_state(&previous_texture_state);
    glPixelStorei(GL_UNPACK_ALIGNMENT, previous_unpack_alignment);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, (GLuint)previous_unpack_buffer);
    restore_result = henka_opengl_collect_texture_errors("UI font atlas state restoration");
    if (upload_result != HENKA_SUCCESS || restore_result != HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "UI font atlas candidate was rejected before publication");
        return upload_result != HENKA_SUCCESS ? upload_result : restore_result;
    }

    out_candidate->valid = true;
    return HENKA_SUCCESS;
}

static henka_result henka_opengl_ensure_ui_font_residency(
    const struct henka_ui_context* ui_context,
    henka_opengl_ui_font_residency* residency,
    GLuint* out_texture)
{
    henka_ui_font_raster_profile_info profile_info;
    henka_opengl_ui_font_residency candidate;
    henka_result result;

    if (out_texture != NULL)
    {
        *out_texture = 0U;
    }
    if (ui_context == NULL || residency == NULL || out_texture == NULL ||
        ui_context->font_profile == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_ui_font_raster_profile_get_info(
            ui_context->font_profile,
            ui_context->font_app_scale_percent,
            &profile_info))
    {
        return HENKA_ERROR_ASSET_SOURCE;
    }
    result = henka_opengl_delete_retired_ui_font_texture(
        residency, "retired UI font atlas cleanup");
    if (residency->valid && residency->texture != 0U &&
        residency->atlas_width == profile_info.atlas_width &&
        residency->atlas_height == profile_info.atlas_height &&
        henka_ui_font_atlas_key_equal(&residency->key, &profile_info.key))
    {
        *out_texture = residency->texture;
        return HENKA_SUCCESS;
    }
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    result = henka_opengl_upload_ui_font_atlas(
        ui_context->font_profile,
        ui_context->font_app_scale_percent,
        ui_context->font_context_identity,
        &candidate);
    if (candidate.texture == 0U && result != HENKA_SUCCESS)
    {
        return result;
    }
    if (result != HENKA_SUCCESS)
    {
        residency->retired_texture = candidate.texture;
        return result;
    }

    candidate.retired_texture = residency->texture;
    *residency = candidate;
    *out_texture = residency->texture;
    return HENKA_SUCCESS;
}

static henka_opengl_ui_font_residency* henka_opengl_find_ui_font_residency(
    henka_opengl_renderer_state* state,
    henka_window_id window_id,
    SDL_Window** out_window,
    SDL_GLContext* out_context)
{
    size_t index;

    if (out_window != NULL)
    {
        *out_window = NULL;
    }
    if (out_context != NULL)
    {
        *out_context = NULL;
    }
    if (state == NULL || out_window == NULL || out_context == NULL)
    {
        return NULL;
    }

    if (window_id == HENKA_INVALID_WINDOW_ID)
    {
        *out_window = state->window;
        *out_context = state->gl_context;
        return &state->ui_font;
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        henka_opengl_tool_window_target* target = &state->tool_targets[index];
        if (target->id != window_id)
        {
            continue;
        }
        *out_window = target->window;
        *out_context = target->gl_context;
        return &target->ui_font;
    }
    return NULL;
}

static henka_result henka_opengl_make_ui_font_context_current(
    henka_opengl_renderer_state* state,
    henka_window_id window_id)
{
    SDL_Window* window = NULL;
    SDL_GLContext context = NULL;

    if (henka_opengl_find_ui_font_residency(
            state, window_id, &window, &context) == NULL ||
        window == NULL || context == NULL)
    {
        return HENKA_ERROR_RENDERER;
    }
    if (!SDL_GL_MakeCurrent(window, context))
    {
        HENKA_LOG_ERROR(
            "could not make UI font graphics context %u current: %s",
            (unsigned int)window_id,
            SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }
    return HENKA_SUCCESS;
}

static void henka_opengl_track_ui_font_texture_for_retirement(
    henka_opengl_ui_font_resource_update_entry* entry,
    GLuint texture,
    const char* reason)
{
    if (entry == NULL || texture == 0U)
    {
        return;
    }
    if (entry->live_residency == NULL ||
        entry->live_residency->retired_texture != 0U)
    {
        HENKA_LOG_ERROR(
            "UI font candidate texture %u could not be retired after %s; bounded residency slot is unavailable",
            texture,
            reason != NULL ? reason : "cleanup failure");
        return;
    }
    entry->live_residency->retired_texture = texture;
}

static void henka_opengl_discard_ui_font_resource_update_candidates(
    henka_opengl_renderer_state* state,
    henka_renderer_ui_font_resource_update* update)
{
    size_t index;

    if (state == NULL || update == NULL)
    {
        return;
    }
    for (index = 0U; index < update->binding_count; ++index)
    {
        henka_opengl_ui_font_resource_update_entry* entry = &update->entries[index];
        const GLuint candidate_texture = entry->candidate_residency.texture;
        henka_result delete_result;

        if (!entry->replace || candidate_texture == 0U)
        {
            continue;
        }
        delete_result = henka_opengl_make_ui_font_context_current(
            state, entry->window_id);
        if (delete_result == HENKA_SUCCESS)
        {
            henka_opengl_discard_prior_texture_errors(
                "discard prepared UI font atlas");
            glDeleteTextures(1, &entry->candidate_residency.texture);
            delete_result = henka_opengl_collect_texture_errors(
                "discard prepared UI font atlas");
        }
        if (delete_result != HENKA_SUCCESS)
        {
            henka_opengl_track_ui_font_texture_for_retirement(
                entry, candidate_texture, "prepared update discard");
        }
        entry->candidate_residency.texture = 0U;
    }
    (void)henka_opengl_restore_main_context(
        state, "prepared UI font atlas cleanup");
}

henka_result henka_opengl_renderer_ui_font_resource_update_prepare(
    struct henka_renderer* renderer,
    const henka_renderer_ui_font_resource_binding* bindings,
    size_t binding_count,
    uint16_t app_scale_percent,
    henka_renderer_ui_font_resource_update** out_update)
{
    henka_opengl_renderer_state* state;
    henka_renderer_ui_font_resource_update* update;
    size_t expected_binding_count = 1U;
    size_t index;
    henka_result result;

    if (out_update != NULL)
    {
        *out_update = NULL;
    }
    if (renderer == NULL || renderer->backend_state == NULL ||
        renderer->frame_active || bindings == NULL || out_update == NULL ||
        binding_count == 0U || binding_count > HENKA_MAX_TOOL_WINDOWS + 1U ||
        !henka_ui_font_app_scale_is_supported(app_scale_percent))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (state->tool_targets[index].id != HENKA_INVALID_WINDOW_ID)
        {
            ++expected_binding_count;
        }
    }
    if (binding_count != expected_binding_count)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    update = (henka_renderer_ui_font_resource_update*)henka_calloc(
        1U, sizeof(*update));
    if (update == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    update->renderer = renderer;

    result = henka_opengl_restore_main_context(
        state, "UI font resource preparation start");
    if (result != HENKA_SUCCESS)
    {
        henka_free(update);
        return result;
    }

    for (index = 0U; index < binding_count; ++index)
    {
        const henka_renderer_ui_font_resource_binding* binding = &bindings[index];
        henka_opengl_ui_font_resource_update_entry* entry = &update->entries[index];
        SDL_Window* window = NULL;
        SDL_GLContext gl_context = NULL;
        henka_ui_font_raster_profile_info profile_info;
        const uint64_t candidate_context_identity = binding->profile != NULL
            ? henka_ui_font_raster_profile_get_context_identity(binding->profile)
            : 0U;
        size_t prior_index;

        entry->window_id = binding->window_id;
        entry->live_residency = henka_opengl_find_ui_font_residency(
            state, binding->window_id, &window, &gl_context);
        update->binding_count = index + 1U;
        if (entry->live_residency == NULL || window == NULL || gl_context == NULL ||
            binding->context == NULL || binding->context->frame_active ||
            binding->profile == NULL ||
            (binding->context->font_profile == NULL
                ? binding->context->font_context_identity != 0U
                : binding->context->font_context_identity !=
                    candidate_context_identity) ||
            candidate_context_identity == 0U ||
            !henka_ui_font_raster_profile_get_info(
                binding->profile, app_scale_percent, &profile_info) ||
            (binding->context->font_context_identity != 0U &&
                profile_info.key.graphics_context_identity !=
                    binding->context->font_context_identity))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto fail;
        }
        for (prior_index = 0U; prior_index < index; ++prior_index)
        {
            if (bindings[prior_index].window_id == binding->window_id ||
                bindings[prior_index].context == binding->context)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto fail;
            }
        }
        if (binding->window_id == HENKA_INVALID_WINDOW_ID)
        {
            for (prior_index = 0U; prior_index < index; ++prior_index)
            {
                if (bindings[prior_index].window_id == HENKA_INVALID_WINDOW_ID)
                {
                    result = HENKA_ERROR_INVALID_ARGUMENT;
                    goto fail;
                }
            }
        }

        entry->replace = !entry->live_residency->valid ||
            entry->live_residency->texture == 0U ||
            entry->live_residency->atlas_width != profile_info.atlas_width ||
            entry->live_residency->atlas_height != profile_info.atlas_height ||
            !henka_ui_font_atlas_key_equal(
                &entry->live_residency->key, &profile_info.key);
        if (!entry->replace)
        {
            continue;
        }

        result = henka_opengl_make_ui_font_context_current(
            state, binding->window_id);
        if (result != HENKA_SUCCESS)
        {
            goto fail;
        }
        result = henka_opengl_delete_retired_ui_font_texture(
            entry->live_residency,
            "preparing a replacement UI font atlas");
        if (result != HENKA_SUCCESS)
        {
            goto fail;
        }
        result = henka_opengl_upload_ui_font_atlas(
            binding->profile,
            app_scale_percent,
            candidate_context_identity,
            &entry->candidate_residency);
        if (result != HENKA_SUCCESS)
        {
            goto fail;
        }
        result = henka_opengl_restore_main_context(
            state, "UI font resource preparation");
        if (result != HENKA_SUCCESS)
        {
            goto fail;
        }
    }

    result = henka_opengl_restore_main_context(
        state, "UI font resource preparation completion");
    if (result != HENKA_SUCCESS)
    {
        goto fail;
    }
    *out_update = update;
    return HENKA_SUCCESS;

fail:
    HENKA_LOG_ERROR(
        "UI font graphics-resource preparation failed at context binding %zu (%s)",
        update->binding_count,
        henka_result_to_string(result));
    henka_opengl_discard_ui_font_resource_update_candidates(state, update);
    henka_free(update);
    return result;
}

void henka_opengl_renderer_ui_font_resource_update_publish(
    struct henka_renderer* renderer,
    henka_renderer_ui_font_resource_update* update)
{
    size_t index;

    if (renderer == NULL || update == NULL || update->renderer != renderer)
    {
        HENKA_LOG_ERROR("UI font graphics-resource publish received a foreign update");
        return;
    }
    for (index = 0U; index < update->binding_count; ++index)
    {
        henka_opengl_ui_font_resource_update_entry* entry = &update->entries[index];
        if (!entry->replace)
        {
            continue;
        }
        entry->candidate_residency.retired_texture =
            entry->live_residency->texture;
        *entry->live_residency = entry->candidate_residency;
        entry->candidate_residency.texture = 0U;
    }
    henka_free(update);
}

void henka_opengl_renderer_ui_font_resource_update_discard(
    struct henka_renderer* renderer,
    henka_renderer_ui_font_resource_update* update)
{
    if (renderer == NULL || update == NULL || update->renderer != renderer)
    {
        HENKA_LOG_ERROR("UI font graphics-resource discard received a foreign update");
        return;
    }
    henka_opengl_discard_ui_font_resource_update_candidates(
        (henka_opengl_renderer_state*)renderer->backend_state, update);
    henka_free(update);
}

static henka_result henka_opengl_renderer_draw_ui_resources(
    const struct henka_ui_context* ui_context,
    henka_opengl_ui_font_residency* ui_font,
    GLuint ui_program,
    GLuint ui_vertex_array,
    GLuint ui_vertex_buffer,
    int framebuffer_width,
    int framebuffer_height)
{
    henka_ui_vertex* vertices;
    size_t index;
    int gl_vertex_count;
    size_t line_vertex_count;
    size_t quad_vertex_count;
    size_t built_quad_vertex_count = 0U;
    size_t triangle_vertex_count;
    size_t vertex_bytes;
    size_t vertex_count;
    bool has_glyph_quads = false;
    GLuint glyph_texture = 0U;
    henka_opengl_texture_binding_state previous_ui_texture_state;

    if (ui_context == NULL || ui_font == NULL || ui_context->frame_active ||
        framebuffer_width <= 0 || framebuffer_height <= 0)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Visibility changes retire the previous frame, not the context. A
     * freshly authored hidden-only overlay is intentional (e.g. F4 hints).
     * Both main and detached surfaces share this validation; detached
     * presentation still clears/swaps the window, without stale UI. */
    if (!ui_context->draw_list_visibility_current ||
        (ui_context->draw_quad_count == 0U &&
         ui_context->draw_line_count == 0U &&
         ui_context->draw_triangle_count == 0U))
    {
        return HENKA_SUCCESS;
    }

    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, framebuffer_width, framebuffer_height);
    if (!henka_checked_size_multiply(ui_context->draw_triangle_count, 3U, &triangle_vertex_count) ||
        !henka_checked_size_multiply(ui_context->draw_quad_count, 6U, &quad_vertex_count) ||
        !henka_checked_size_multiply(ui_context->draw_line_count, 6U, &line_vertex_count) ||
        !henka_checked_size_add(triangle_vertex_count, quad_vertex_count, &vertex_count) ||
        !henka_checked_size_add(vertex_count, line_vertex_count, &vertex_count) ||
        !henka_checked_size_to_int(vertex_count, &gl_vertex_count) ||
        !henka_checked_size_multiply(vertex_count, sizeof(*vertices), &vertex_bytes) ||
        vertex_bytes > (size_t)PTRDIFF_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    vertices = henka_malloc(vertex_bytes);
    if (vertices == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    for (index = 0U; index < ui_context->draw_triangle_count; ++index)
    {
        const henka_ui_draw_triangle* draw_triangle = &ui_context->draw_triangles[index];
        const henka_vec4 color = draw_triangle->color;
        const size_t base_index = index * 3U;

        vertices[base_index + 0U] = (henka_ui_vertex){
            draw_triangle->points[0].x,
            draw_triangle->points[0].y,
            color.x,
            color.y,
            color.z,
            color.w,
            0.0f, 0.0f, 0.0f};
        vertices[base_index + 1U] = (henka_ui_vertex){
            draw_triangle->points[1].x,
            draw_triangle->points[1].y,
            color.x,
            color.y,
            color.z,
            color.w,
            0.0f, 0.0f, 0.0f};
        vertices[base_index + 2U] = (henka_ui_vertex){
            draw_triangle->points[2].x,
            draw_triangle->points[2].y,
            color.x,
            color.y,
            color.z,
            color.w,
            0.0f, 0.0f, 0.0f};
    }

    if (quad_vertex_count > 0U)
    {
        const henka_result build_result = henka_ui_context_build_quad_vertices(
            ui_context,
            vertices + triangle_vertex_count,
            quad_vertex_count,
            &built_quad_vertex_count);

        if (build_result != HENKA_SUCCESS || built_quad_vertex_count != quad_vertex_count)
        {
            henka_free(vertices);
            return build_result != HENKA_SUCCESS ? build_result : HENKA_ERROR_RENDERER;
        }
    }
    for (index = 0U; index < ui_context->draw_quad_count; ++index)
    {
        if (ui_context->draw_quads[index].kind == HENKA_UI_DRAW_QUAD_GLYPH)
        {
            has_glyph_quads = true;
            break;
        }
    }
    if (has_glyph_quads)
    {
        const henka_result texture_result = henka_opengl_ensure_ui_font_residency(
            ui_context, ui_font, &glyph_texture);
        if (texture_result != HENKA_SUCCESS)
        {
            henka_free(vertices);
            return texture_result;
        }
    }

    for (index = 0U; index < ui_context->draw_line_count; ++index)
    {
        const henka_ui_draw_line* draw_line;
        henka_vec4 color;
        double dx;
        double dy;
        double half_thickness;
        double inv_length;
        double line_length;
        double normal_x;
        double normal_y;
        double x0;
        double y0;
        double x1;
        double y1;
        double x2;
        double y2;
        double x3;
        double y3;
        size_t base_index;

        draw_line = &ui_context->draw_lines[index];
        dx = (double)draw_line->end.x - (double)draw_line->start.x;
        dy = (double)draw_line->end.y - (double)draw_line->start.y;
        half_thickness = (double)draw_line->thickness * 0.5;
        color = draw_line->color;
        line_length = hypot(dx, dy);

        if (!isfinite(line_length))
        {
            henka_free(vertices);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (line_length <= 0.01)
        {
            dx = (double)draw_line->thickness;
            dy = 0.0;
            line_length = (double)draw_line->thickness;
        }

        inv_length = 1.0 / line_length;
        normal_x = -dy * inv_length * half_thickness;
        normal_y = dx * inv_length * half_thickness;

        x0 = (double)draw_line->start.x + normal_x;
        y0 = (double)draw_line->start.y + normal_y;
        x1 = (double)draw_line->end.x + normal_x;
        y1 = (double)draw_line->end.y + normal_y;
        x2 = (double)draw_line->end.x - normal_x;
        y2 = (double)draw_line->end.y - normal_y;
        x3 = (double)draw_line->start.x - normal_x;
        y3 = (double)draw_line->start.y - normal_y;

        if (!isfinite(x0) || !isfinite(y0) ||
            !isfinite(x1) || !isfinite(y1) ||
            !isfinite(x2) || !isfinite(y2) ||
            !isfinite(x3) || !isfinite(y3) ||
            x0 < -(double)FLT_MAX || x0 > (double)FLT_MAX ||
            y0 < -(double)FLT_MAX || y0 > (double)FLT_MAX ||
            x1 < -(double)FLT_MAX || x1 > (double)FLT_MAX ||
            y1 < -(double)FLT_MAX || y1 > (double)FLT_MAX ||
            x2 < -(double)FLT_MAX || x2 > (double)FLT_MAX ||
            y2 < -(double)FLT_MAX || y2 > (double)FLT_MAX ||
            x3 < -(double)FLT_MAX || x3 > (double)FLT_MAX ||
            y3 < -(double)FLT_MAX || y3 > (double)FLT_MAX)
        {
            henka_free(vertices);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }

        base_index = triangle_vertex_count + quad_vertex_count + index * 6U;
        vertices[base_index + 0U] = (henka_ui_vertex){(float)x0, (float)y0, color.x, color.y, color.z, color.w, 0.0f, 0.0f, 0.0f};
        vertices[base_index + 1U] = (henka_ui_vertex){(float)x1, (float)y1, color.x, color.y, color.z, color.w, 0.0f, 0.0f, 0.0f};
        vertices[base_index + 2U] = (henka_ui_vertex){(float)x2, (float)y2, color.x, color.y, color.z, color.w, 0.0f, 0.0f, 0.0f};
        vertices[base_index + 3U] = (henka_ui_vertex){(float)x0, (float)y0, color.x, color.y, color.z, color.w, 0.0f, 0.0f, 0.0f};
        vertices[base_index + 4U] = (henka_ui_vertex){(float)x2, (float)y2, color.x, color.y, color.z, color.w, 0.0f, 0.0f, 0.0f};
        vertices[base_index + 5U] = (henka_ui_vertex){(float)x3, (float)y3, color.x, color.y, color.z, color.w, 0.0f, 0.0f, 0.0f};
    }

    {
        const henka_result transform_result = henka_ui_context_apply_output_transform(
            ui_context, vertices, vertex_count);
        if (transform_result != HENKA_SUCCESS)
        {
            henka_free(vertices);
            return transform_result;
        }
    }

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
    if (has_glyph_quads)
    {
        henka_opengl_capture_texture_binding_state(&previous_ui_texture_state);
        g_gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, glyph_texture);
    }
    g_gl.UseProgram(ui_program);
    {
        GLint location;

        location = g_gl.GetUniformLocation(ui_program, "framebufferSize");
        if (location >= 0)
        {
            g_gl.Uniform2f(location, (GLfloat)framebuffer_width, (GLfloat)framebuffer_height);
        }
        location = g_gl.GetUniformLocation(ui_program, "glyphAtlas");
        if (location >= 0)
        {
            g_gl.Uniform1i(location, 0);
        }
        location = g_gl.GetUniformLocation(ui_program, "useGlyphAtlas");
        if (location >= 0)
        {
            g_gl.Uniform1i(location, has_glyph_quads ? 1 : 0);
        }
    }
    g_gl.BindVertexArray(ui_vertex_array);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, ui_vertex_buffer);
    g_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vertex_bytes, vertices, GL_DYNAMIC_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, (GLsizei)gl_vertex_count);
    if (has_glyph_quads)
    {
        henka_opengl_restore_texture_binding_state(&previous_ui_texture_state);
    }
    g_gl.BindBuffer(GL_ARRAY_BUFFER, 0);
    g_gl.BindVertexArray(0);
    g_gl.UseProgram(0);
    glDisable(GL_BLEND);
    henka_free(vertices);
    return HENKA_SUCCESS;
}

henka_result henka_opengl_renderer_draw_ui(struct henka_renderer* renderer, const struct henka_ui_context* ui_context)
{
    henka_opengl_renderer_state* state;

    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    return henka_opengl_renderer_draw_ui_resources(
        ui_context,
        &state->ui_font,
        state->ui_program,
        state->ui_vertex_array,
        state->ui_vertex_buffer,
        renderer->framebuffer_width,
        renderer->framebuffer_height);
}

henka_result henka_opengl_renderer_end_frame(
    struct henka_renderer* renderer)
{
    henka_opengl_renderer_state* state;
    GLint previous_pack_alignment = 4;
    GLint previous_read_buffer = GL_BACK;
    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state =
        (henka_opengl_renderer_state*)renderer->backend_state;
    if (henka_opengl_restore_main_context(
            state,
            "main-window presentation") != HENKA_SUCCESS)
    {
        return HENKA_ERROR_RENDERER;
    }

    if (renderer->frame_capture_requested)
    {
        unsigned char* pixels = NULL;
        size_t pixel_count = 0U;
        henka_result capture_result = HENKA_SUCCESS;
        bool readback_error = false;
        const bool publish_new = renderer->frame_capture_new_only;

        renderer->frame_capture_requested = false;
        renderer->frame_capture_new_only = false;
        if (renderer->framebuffer_width <= 0 || renderer->framebuffer_height <= 0 ||
            (size_t)renderer->framebuffer_width > SIZE_MAX / (size_t)renderer->framebuffer_height ||
            (size_t)renderer->framebuffer_width * (size_t)renderer->framebuffer_height > SIZE_MAX / 4U)
        {
            HENKA_LOG_ERROR("application-owned frame capture rejected invalid framebuffer dimensions");
            capture_result = HENKA_ERROR_RENDERER;
        }
        else
        {
            pixel_count = (size_t)renderer->framebuffer_width *
                (size_t)renderer->framebuffer_height * 4U;
            pixels = (unsigned char*)henka_malloc(pixel_count);
            if (!pixels)
            {
                HENKA_LOG_ERROR("application-owned frame capture could not allocate its bounded readback buffer");
                capture_result = HENKA_ERROR_OUT_OF_MEMORY;
            }
        }
        if (capture_result == HENKA_SUCCESS)
        {
            glGetIntegerv(GL_READ_BUFFER, &previous_read_buffer);
            glGetIntegerv(GL_PACK_ALIGNMENT, &previous_pack_alignment);
            glPixelStorei(GL_PACK_ALIGNMENT, 1);
            glReadBuffer(GL_BACK);
            glReadPixels(0, 0, renderer->framebuffer_width, renderer->framebuffer_height,
                GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            glPixelStorei(GL_PACK_ALIGNMENT, previous_pack_alignment);
            glReadBuffer((GLenum)previous_read_buffer);
            readback_error = glGetError() != GL_NO_ERROR;
            if (readback_error || !henka_frame_capture_bmp_publish(renderer->frame_capture_path,
                renderer->framebuffer_width, renderer->framebuffer_height, pixels, publish_new,
                publish_new ? renderer->frame_capture_receipt.sha256 : NULL))
                capture_result = HENKA_ERROR_RENDERER;
        }
        henka_free(pixels);
        if (publish_new)
        {
            renderer->frame_capture_receipt.state = capture_result == HENKA_SUCCESS
                ? HENKA_FRAME_CAPTURE_PUBLISHED : HENKA_FRAME_CAPTURE_FAILED;
            renderer->frame_capture_receipt.result = capture_result;
            if (capture_result == HENKA_SUCCESS)
            {
                renderer->frame_capture_receipt.width = (uint32_t)renderer->framebuffer_width;
                renderer->frame_capture_receipt.height = (uint32_t)renderer->framebuffer_height;
            }
        }
        if (capture_result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR("application-owned frame capture failed for '%s'", renderer->frame_capture_path);
            /* A tracked output collision or capture-only resource failure
             * cannot invalidate the successfully rendered scene. Preserve the
             * existing legacy and actual OpenGL-error failure behavior. */
            if (!publish_new || readback_error) return capture_result;
        }
        else HENKA_LOG_INFO("application-owned frame capture completed for '%s'", renderer->frame_capture_path);
    }

    if (!SDL_GL_SwapWindow(state->window))
    {
        HENKA_LOG_ERROR(
            "SDL_GL_SwapWindow failed for the main window: %s",
            SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }

    return HENKA_SUCCESS;
}

henka_result henka_opengl_renderer_create_tool_window_target(
    struct henka_renderer* renderer,
    henka_window_id window_id)
{
    henka_opengl_renderer_state* state;
    SDL_Window* window;
    size_t index;
    henka_result result;

    if (renderer == NULL ||
        renderer->backend_state == NULL ||
        window_id == HENKA_INVALID_WINDOW_ID)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state =
        (henka_opengl_renderer_state*)renderer->backend_state;
    window = (SDL_Window*)henka_platform_get_native_tool_window(
        renderer->platform,
        window_id);
    if (window == NULL)
    {
        return HENKA_ERROR_PLATFORM;
    }

    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        henka_opengl_tool_window_target* target;

        if (state->tool_targets[index].id !=
            HENKA_INVALID_WINDOW_ID)
        {
            continue;
        }

        target = &state->tool_targets[index];
        target->id = window_id;
        target->window = window;
        target->gl_context = SDL_GL_CreateContext(window);
        if (target->gl_context == NULL)
        {
            HENKA_LOG_ERROR(
                "SDL_GL_CreateContext failed for a detached window: %s",
                SDL_GetError());
            memset(target, 0, sizeof(*target));
            return HENKA_ERROR_RENDERER;
        }

        if (!SDL_GL_MakeCurrent(window, target->gl_context))
        {
            HENKA_LOG_ERROR(
                "could not make a new detached OpenGL context current: %s",
                SDL_GetError());
            SDL_GL_DestroyContext(target->gl_context);
            memset(target, 0, sizeof(*target));
            result = henka_opengl_restore_main_context(
                state,
                "detached-window context creation failure");
            return result != HENKA_SUCCESS ?
                result : HENKA_ERROR_RENDERER;
        }

        result = henka_opengl_renderer_create_ui_resources(
            &target->ui_program,
            &target->ui_vertex_array,
            &target->ui_vertex_buffer);
        if (result != HENKA_SUCCESS)
        {
            henka_result restore_result;

            restore_result = henka_opengl_restore_main_context(
                state,
                "detached-window target resource creation failure");
            SDL_GL_DestroyContext(target->gl_context);
            memset(target, 0, sizeof(*target));
            return restore_result != HENKA_SUCCESS ?
                restore_result : result;
        }

        result = henka_opengl_restore_main_context(
            state,
            "detached-window target creation");
        if (result != HENKA_SUCCESS)
        {
            henka_result cleanup_restore_result;

            if (SDL_GL_MakeCurrent(window, target->gl_context))
            {
                if (target->ui_vertex_buffer != 0U)
                {
                    g_gl.DeleteBuffers(
                        1,
                        &target->ui_vertex_buffer);
                }
                if (target->ui_vertex_array != 0U)
                {
                    g_gl.DeleteVertexArrays(
                        1,
                        &target->ui_vertex_array);
                }
                if (target->ui_program != 0U)
                {
                    g_gl.DeleteProgram(target->ui_program);
                }
            }
            else
            {
                HENKA_LOG_ERROR(
                    "could not make the detached OpenGL context current for creation rollback: %s",
                    SDL_GetError());
            }

            cleanup_restore_result =
                henka_opengl_restore_main_context(
                    state,
                    "detached-window target creation rollback");
            SDL_GL_DestroyContext(target->gl_context);
            memset(target, 0, sizeof(*target));
            return cleanup_restore_result != HENKA_SUCCESS ?
                cleanup_restore_result : result;
        }

        return HENKA_SUCCESS;
    }

    return HENKA_ERROR_RENDERER;
}

void henka_opengl_renderer_destroy_tool_window_target(
    struct henka_renderer* renderer,
    henka_window_id window_id)
{
    henka_opengl_renderer_state* state;
    size_t index;

    if (renderer == NULL ||
        renderer->backend_state == NULL ||
        window_id == HENKA_INVALID_WINDOW_ID)
    {
        return;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        henka_opengl_tool_window_target* target;

        if (state->tool_targets[index].id != window_id)
        {
            continue;
        }

        target = &state->tool_targets[index];
        if (SDL_GL_MakeCurrent(target->window, target->gl_context))
        {
            if (target->ui_font.texture != 0U)
            {
                glDeleteTextures(1, &target->ui_font.texture);
            }
            if (target->ui_font.retired_texture != 0U)
            {
                glDeleteTextures(1, &target->ui_font.retired_texture);
            }
            if (target->ui_vertex_buffer != 0U)
            {
                g_gl.DeleteBuffers(1, &target->ui_vertex_buffer);
            }
            if (target->ui_vertex_array != 0U)
            {
                g_gl.DeleteVertexArrays(1, &target->ui_vertex_array);
            }
            if (target->ui_program != 0U)
            {
                g_gl.DeleteProgram(target->ui_program);
            }
        }
        else
        {
            HENKA_LOG_WARN(
                "could not make tool window context current during destruction: %s",
                SDL_GetError());
        }

        SDL_GL_DestroyContext(target->gl_context);
        memset(target, 0, sizeof(*target));
        if (!SDL_GL_MakeCurrent(state->window, state->gl_context))
        {
            HENKA_LOG_WARN(
                "could not restore main OpenGL context after tool window destruction: %s",
                SDL_GetError());
        }
        return;
    }
}

henka_result henka_opengl_renderer_draw_tool_window_ui(
    struct henka_renderer* renderer,
    henka_window_id window_id,
    const struct henka_ui_context* ui_context)
{
    henka_opengl_renderer_state* state;
    henka_opengl_tool_window_target* target;
    henka_result draw_result;
    henka_result restore_result;
    henka_tool_window_state window_state;
    size_t index;

    if (renderer == NULL ||
        renderer->backend_state == NULL ||
        ui_context == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!henka_platform_get_tool_window_state(
            renderer->platform,
            window_id,
            &window_state) ||
        !window_state.open)
    {
        return HENKA_ERROR_PLATFORM;
    }

    state =
        (henka_opengl_renderer_state*)renderer->backend_state;
    target = NULL;
    for (index = 0U; index < HENKA_MAX_TOOL_WINDOWS; ++index)
    {
        if (state->tool_targets[index].id == window_id)
        {
            target = &state->tool_targets[index];
            break;
        }
    }

    if (target == NULL)
    {
        return HENKA_ERROR_RENDERER;
    }

    if (!SDL_GL_MakeCurrent(
            target->window,
            target->gl_context))
    {
        HENKA_LOG_ERROR(
            "could not make the detached OpenGL context current: %s",
            SDL_GetError());
        return HENKA_ERROR_RENDERER;
    }

    glDisable(GL_SCISSOR_TEST);
    glViewport(
        0,
        0,
        window_state.width,
        window_state.height);
    glClearColor(0.06f, 0.08f, 0.12f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    draw_result = henka_opengl_renderer_draw_ui_resources(
        ui_context,
        &target->ui_font,
        target->ui_program,
        target->ui_vertex_array,
        target->ui_vertex_buffer,
        window_state.width,
        window_state.height);
    if (draw_result != HENKA_SUCCESS)
    {
        restore_result = henka_opengl_restore_main_context(
            state,
            "detached-window UI failure");
        return restore_result != HENKA_SUCCESS ?
            restore_result : draw_result;
    }

    if (!SDL_GL_SwapWindow(target->window))
    {
        HENKA_LOG_ERROR(
            "SDL_GL_SwapWindow failed for a detached window: %s",
            SDL_GetError());
        restore_result = henka_opengl_restore_main_context(
            state,
            "detached-window presentation failure");
        return restore_result != HENKA_SUCCESS ?
            restore_result : HENKA_ERROR_RENDERER;
    }

    return henka_opengl_restore_main_context(
        state,
        "detached-window presentation");
}

void henka_opengl_renderer_resize_viewport(struct henka_renderer* renderer, int width, int height)
{
    if (renderer == NULL || renderer->backend_state == NULL || width <= 0 || height <= 0)
    {
        return;
    }
    glDisable(GL_SCISSOR_TEST);
    glViewport(0, 0, width, height);
    henka_opengl_renderer_sync_scene_target(renderer);
}

static henka_opengl_scene_target_policy henka_opengl_scene_target_get_policy(
    const henka_opengl_renderer_state* state,
    henka_viewport viewport)
{
    if (state == NULL || viewport.width <= 0 || viewport.height <= 0)
    {
        return (henka_opengl_scene_target_policy){0};
    }
    return (henka_opengl_scene_target_policy){
        state->hdr_framebuffer != 0U &&
            state->hdr_color_texture != 0U &&
            state->hdr_framebuffer_complete,
        state->hdr_width == viewport.width && state->hdr_height == viewport.height,
        state->bloom_ready &&
            state->bloom_framebuffer != 0U &&
            state->bloom_blur_framebuffer != 0U &&
            state->bloom_color_texture != 0U &&
            state->bloom_blur_texture != 0U,
        state->bloom_width == (viewport.width > 1 ? viewport.width / 2 : 1) &&
            state->bloom_height == (viewport.height > 1 ? viewport.height / 2 : 1),
        state->temporal_history_ready &&
            state->temporal_history_texture != 0U &&
            state->temporal_history_depth_texture != 0U &&
            state->temporal_history_depth_framebuffer != 0U,
        state->temporal_history_width == viewport.width &&
            state->temporal_history_height == viewport.height};
}

static bool henka_opengl_scene_target_is_ready(
    const henka_opengl_renderer_state* state,
    henka_viewport viewport)
{
    henka_opengl_scene_target_policy policy;

    if (state == NULL || viewport.width <= 0 || viewport.height <= 0)
    {
        return false;
    }
    policy = henka_opengl_scene_target_get_policy(state, viewport);
    return !henka_opengl_scene_target_requires_sync(&policy);
}

void henka_opengl_renderer_sync_scene_target(struct henka_renderer* renderer)
{
    henka_opengl_renderer_state* state;
    henka_viewport viewport;

    if (renderer == NULL || renderer->backend_state == NULL)
    {
        return;
    }
    viewport = henka_renderer_get_scene_viewport(renderer);
    if (viewport.width <= 0 || viewport.height <= 0)
    {
        return;
    }
    state = (henka_opengl_renderer_state*)renderer->backend_state;
    if (henka_opengl_scene_target_is_ready(state, viewport))
    {
        return;
    }
    {
        henka_opengl_scene_target_policy policy =
            henka_opengl_scene_target_get_policy(state, viewport);

        if (!henka_opengl_scene_target_requires_sync(&policy))
        {
            return;
        }
        if (henka_opengl_scene_target_requires_hdr_sync(&policy))
        {
            if (henka_opengl_create_hdr_target(state, viewport.width, viewport.height) != HENKA_SUCCESS)
            {
                HENKA_LOG_ERROR(
                    "Scene View HDR target resize failed for %dx%d; previous target remains active (%s)",
                    viewport.width,
                    viewport.height,
                    state->hdr_failure_reason[0] != '\0' ? state->hdr_failure_reason : "unknown reason");
                return;
            }
        }
        if (henka_opengl_scene_target_requires_bloom_sync(&policy) &&
            henka_opengl_create_bloom_target(state, viewport.width, viewport.height) != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "Scene View bloom target resize failed for %dx%d; HDR presentation remains active without bloom (%s)",
                viewport.width,
                viewport.height,
                state->bloom_failure_reason[0] != '\0' ? state->bloom_failure_reason : "unknown reason");
        }
        if (henka_opengl_scene_target_requires_temporal_sync(&policy) &&
            henka_opengl_create_temporal_history(state, viewport.width, viewport.height) != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "Scene View temporal history resize failed for %dx%d; temporal accumulation disabled",
                viewport.width,
                viewport.height);
        }
    }
    /* The per-target attempts above intentionally use the policy captured
     * before this retry. A failed optional target remains eligible for the
     * next frame, while a ready sibling is not recreated just because the
     * optional retry is still unavailable. */
}

void henka_opengl_renderer_get_hdr_diagnostics(
    const struct henka_renderer* renderer,
    int* out_requested_width,
    int* out_requested_height,
    int* out_allocated_width,
    int* out_allocated_height,
    uint64_t* out_generation,
    bool* out_complete,
    char* out_failure,
    size_t failure_capacity)
{
    const henka_opengl_renderer_state* state = NULL;

    if (renderer != NULL && renderer->backend_state != NULL)
    {
        state = (const henka_opengl_renderer_state*)renderer->backend_state;
    }
    if (out_requested_width != NULL) *out_requested_width = state != NULL ? state->hdr_requested_width : 0;
    if (out_requested_height != NULL) *out_requested_height = state != NULL ? state->hdr_requested_height : 0;
    if (out_allocated_width != NULL) *out_allocated_width = state != NULL ? state->hdr_width : 0;
    if (out_allocated_height != NULL) *out_allocated_height = state != NULL ? state->hdr_height : 0;
    if (out_generation != NULL) *out_generation = state != NULL ? state->hdr_generation : 0U;
    if (out_complete != NULL) *out_complete = state != NULL && state->hdr_framebuffer_complete;
    if (out_failure != NULL && failure_capacity > 0U)
    {
        (void)snprintf(
            out_failure,
            failure_capacity,
            "%s",
            state != NULL && state->hdr_failure_reason[0] != '\0' ? state->hdr_failure_reason : "");
    }
}

void henka_opengl_renderer_get_shadow_diagnostics(
    const struct henka_renderer* renderer,
    int* out_resolution,
    uint64_t* out_generation,
    bool* out_complete,
    char* out_failure,
    size_t failure_capacity)
{
    const henka_opengl_renderer_state* state = NULL;

    if (renderer != NULL && renderer->backend_state != NULL)
    {
        state = (const henka_opengl_renderer_state*)renderer->backend_state;
    }
    if (out_resolution != NULL) *out_resolution = state != NULL ? state->shadow_resolution : 0;
    if (out_generation != NULL) *out_generation = state != NULL ? state->shadow_generation : 0U;
    if (out_complete != NULL) *out_complete = state != NULL && state->shadow_framebuffer_complete;
    if (out_failure != NULL && failure_capacity > 0U)
    {
        (void)snprintf(
            out_failure,
            failure_capacity,
            "%s",
            state != NULL && state->shadow_failure_reason[0] != '\0' ? state->shadow_failure_reason : "");
    }
}

void henka_opengl_renderer_get_cascade_shadow_diagnostics(
    const struct henka_renderer* renderer,
    int* out_resolution,
    uint64_t* out_generation,
    bool* out_complete,
    char* out_failure,
    size_t failure_capacity)
{
    const henka_opengl_renderer_state* state = NULL;

    if (renderer != NULL && renderer->backend_state != NULL)
    {
        state = (const henka_opengl_renderer_state*)renderer->backend_state;
    }
    if (out_resolution != NULL) *out_resolution = state != NULL ? state->cascade_shadow_resolution : 0;
    if (out_generation != NULL) *out_generation = state != NULL ? state->cascade_shadow_generation : 0U;
    if (out_complete != NULL) *out_complete = state != NULL && state->cascade_shadow_framebuffer_complete;
    if (out_failure != NULL && failure_capacity > 0U)
    {
        (void)snprintf(
            out_failure,
            failure_capacity,
            "%s",
            state != NULL && state->cascade_shadow_failure_reason[0] != '\0' ?
                state->cascade_shadow_failure_reason : "");
    }
}

void henka_opengl_renderer_get_point_shadow_diagnostics(
    const struct henka_renderer* renderer,
    int* out_resolution,
    uint64_t* out_generation,
    bool* out_complete,
    char* out_failure,
    size_t failure_capacity)
{
    const henka_opengl_renderer_state* state = NULL;

    if (renderer != NULL && renderer->backend_state != NULL)
    {
        state = (const henka_opengl_renderer_state*)renderer->backend_state;
    }
    if (out_resolution != NULL) *out_resolution = state != NULL ? state->point_shadow_resolution : 0;
    if (out_generation != NULL) *out_generation = state != NULL ? state->point_shadow_generation : 0U;
    if (out_complete != NULL) *out_complete = state != NULL && state->point_shadow_framebuffer_complete;
    if (out_failure != NULL && failure_capacity > 0U)
    {
        (void)snprintf(
            out_failure,
            failure_capacity,
            "%s",
            state != NULL && state->point_shadow_failure_reason[0] != '\0' ?
                state->point_shadow_failure_reason : "");
    }
}

void henka_opengl_renderer_get_shadow_draw_diagnostics(
    const struct henka_renderer* renderer,
    uint64_t* out_directional_draw_calls,
    uint64_t* out_point_draw_calls)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_directional_draw_calls != NULL)
    {
        *out_directional_draw_calls = state != NULL ? state->scene_shadow_draw_calls : 0U;
    }
    if (out_point_draw_calls != NULL)
    {
        *out_point_draw_calls = state != NULL ? state->scene_point_shadow_draw_calls : 0U;
    }
}

void henka_opengl_renderer_get_bloom_diagnostics(
    const struct henka_renderer* renderer,
    int* out_width,
    int* out_height,
    bool* out_ready,
    char* out_failure,
    size_t failure_capacity)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_width != NULL) *out_width = state != NULL ? state->bloom_width : 0;
    if (out_height != NULL) *out_height = state != NULL ? state->bloom_height : 0;
    if (out_ready != NULL) *out_ready = state != NULL && state->bloom_ready;
    if (out_failure != NULL && failure_capacity > 0U)
    {
        (void)snprintf(
            out_failure,
            failure_capacity,
            "%s",
            state != NULL && state->bloom_failure_reason[0] != '\0' ? state->bloom_failure_reason : "");
    }
}

void henka_opengl_renderer_get_ibl_diagnostics(
    const struct henka_renderer* renderer,
    bool* out_ready,
    char* out_failure,
    size_t failure_capacity)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_ready != NULL) *out_ready = state != NULL && state->ibl_ready;
    if (out_failure != NULL && failure_capacity > 0U)
    {
        (void)snprintf(
            out_failure,
            failure_capacity,
            "%s",
            state != NULL && state->ibl_failure_reason[0] != '\0' ? state->ibl_failure_reason : "");
    }
}

bool henka_opengl_renderer_moon_shadow_active(const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state = renderer != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;
    return state != NULL && state->celestial_shadow_moon;
}

void henka_opengl_renderer_get_dynamic_ibl_diagnostics(
    const struct henka_renderer* renderer, bool* out_ready, uint64_t* out_updates)
{
    const henka_opengl_renderer_state* state = renderer != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;
    if (out_ready != NULL) *out_ready = state != NULL && state->dynamic_ibl_ready;
    if (out_updates != NULL) *out_updates = state != NULL ? state->dynamic_ibl_updates : 0U;
}

void henka_opengl_renderer_get_temporal_diagnostics(
    const struct henka_renderer* renderer,
    bool* out_history_ready,
    bool* out_history_valid,
    bool* out_fallback_active,
    uint32_t* out_invalidation_count,
    char* out_invalidation_reason,
    size_t invalidation_reason_capacity,
    uint64_t* out_resolve_count,
    uint64_t* out_fallback_frame_count,
    uint32_t* out_history_allocation_failure_count,
    bool* out_previous_history_retained,
    bool* out_motion_vectors_ready,
    bool* out_jitter_enabled,
    float* out_jitter_x,
    float* out_jitter_y)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_history_ready != NULL)
        *out_history_ready = state != NULL && state->temporal_history_ready;
    if (out_history_valid != NULL)
        *out_history_valid = state != NULL && state->temporal_history_valid;
    if (out_fallback_active != NULL)
        *out_fallback_active = state == NULL || state->temporal_fallback_active;
    if (out_invalidation_count != NULL)
        *out_invalidation_count = state != NULL ? state->temporal_invalidation_count : 0U;
    if (out_resolve_count != NULL)
        *out_resolve_count = state != NULL ? state->temporal_resolve_count : 0U;
    if (out_fallback_frame_count != NULL)
        *out_fallback_frame_count = state != NULL ? state->temporal_fallback_frame_count : 0U;
    if (out_history_allocation_failure_count != NULL)
        *out_history_allocation_failure_count = state != NULL ?
            state->temporal_history_allocation_failure_count : 0U;
    if (out_previous_history_retained != NULL)
        *out_previous_history_retained = state != NULL && state->temporal_previous_history_retained;
    if (out_invalidation_reason != NULL && invalidation_reason_capacity > 0U)
    {
        (void)snprintf(
            out_invalidation_reason,
            invalidation_reason_capacity,
            "%s",
            state != NULL && state->temporal_invalidation_reason[0] != '\0' ?
                state->temporal_invalidation_reason : "renderer unavailable");
    }
    if (out_motion_vectors_ready != NULL)
        *out_motion_vectors_ready = state != NULL && state->hdr_motion_texture != 0U;
    if (out_jitter_enabled != NULL)
        *out_jitter_enabled = state != NULL && state->temporal_jitter_enabled;
    if (out_jitter_x != NULL)
        *out_jitter_x = state != NULL ? state->temporal_jitter_x : 0.0f;
    if (out_jitter_y != NULL)
        *out_jitter_y = state != NULL ? state->temporal_jitter_y : 0.0f;
}

void henka_opengl_renderer_get_reflection_probe_diagnostics(
    const struct henka_renderer* renderer,
    uint32_t* out_enabled_count,
    uint32_t* out_captured_count,
    bool* out_capture_active,
    uint32_t* out_capture_index,
    uint64_t* out_capture_generation,
    uint32_t* out_capture_failure_count)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_enabled_count != NULL)
        *out_enabled_count = state != NULL ? state->reflection_probe_enabled_count : 0U;
    if (out_captured_count != NULL)
        *out_captured_count = state != NULL ? state->reflection_probe_captured_count : 0U;
    if (out_capture_active != NULL)
        *out_capture_active = state != NULL && state->reflection_probe_capture_active;
    if (out_capture_index != NULL)
        *out_capture_index = state != NULL ? state->reflection_probe_capture_index : UINT32_MAX;
    if (out_capture_generation != NULL)
        *out_capture_generation = state != NULL ? state->reflection_probe_capture_generation : 0U;
    if (out_capture_failure_count != NULL)
        *out_capture_failure_count = state != NULL ? state->reflection_probe_capture_failure_count : 0U;
}

void henka_opengl_renderer_get_reflection_policy_diagnostics(
    const struct henka_renderer* renderer,
    bool* out_screen_space_active,
    bool* out_fallback_active)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    if (out_screen_space_active != NULL)
        *out_screen_space_active = state != NULL && state->screen_space_reflections_active;
    if (out_fallback_active != NULL)
        *out_fallback_active = state != NULL && state->reflection_fallback_active;
}

bool henka_opengl_renderer_get_screen_space_indirect_active(
    const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    return state != NULL && state->screen_space_indirect_active;
}

bool henka_opengl_renderer_get_reflection_probe_diffuse_active(
    const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    return state != NULL && state->reflection_probe_diffuse_active;
}

bool henka_opengl_renderer_get_reflection_probe_prefilter_active(
    const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    return state != NULL && state->reflection_probe_prefilter_active;
}

bool henka_opengl_renderer_get_reflection_probe_blend_active(
    const struct henka_renderer* renderer)
{
    const henka_opengl_renderer_state* state = renderer != NULL && renderer->backend_state != NULL ?
        (const henka_opengl_renderer_state*)renderer->backend_state : NULL;

    return state != NULL && state->reflection_probe_blend_active;
}

henka_result henka_opengl_renderer_set_vsync(struct henka_renderer* renderer, bool enabled)
{
    return henka_platform_set_vsync(renderer->platform, enabled);
}

henka_result henka_opengl_renderer_set_wireframe(
    struct henka_renderer* renderer,
    bool enabled)
{
    (void)renderer;
    (void)enabled;
    return HENKA_SUCCESS;
}
static henka_vec3 henka_occlusion_world_point(henka_mat4 model, henka_vec3 p)
{
    /* Same column-major evaluated model matrix as the scene drawing path. */
    return (henka_vec3){
        model.m[0]*p.x+model.m[4]*p.y+model.m[8]*p.z+model.m[12],
        model.m[1]*p.x+model.m[5]*p.y+model.m[9]*p.z+model.m[13],
        model.m[2]*p.x+model.m[6]*p.y+model.m[10]*p.z+model.m[14]};
}

static bool henka_occlusion_triangle(henka_scene_occlusion_sample sample,
    henka_vec3 a,henka_vec3 b,henka_vec3 c,bool double_sided)
{
    float distance;
    if (!henka_ray_intersects_triangle_with_culling(
            sample.ray,a,b,c,sample.maximum_distance,!double_sided,&distance,NULL))
        return false;
    /* The target plane itself and near-equal coplanar geometry do not hide
     * selection. Relative float ULP tolerance only, no world-unit cutoff. */
    const float tolerance=8.0f*FLT_EPSILON*fmaxf(fabsf(distance),fabsf(sample.maximum_distance));
    return distance>=0.0f && distance+tolerance<sample.maximum_distance;
}

static bool henka_occlusion_material(const henka_material* m)
{
    return m && m->shader && m->depth_test &&
        m->alpha_mode==HENKA_MATERIAL_ALPHA_OPAQUE &&
        m->transmission==0.0f && m->transmission_texture==NULL;
}

static henka_result henka_occlusion_part(const henka_scene_entity_record* entity,
    const henka_mesh_part* part, bool sections, const bool* eligible,
    henka_scene_occlusion_sample* samples,size_t count,
    bool* geometry_hit,float* geometry_distance)
{
    if (part->primitive!=HENKA_MESH_PRIMITIVE_TRIANGLES) return HENKA_SUCCESS;
    size_t remaining=0U;
    for (size_t q=0;q<count;++q) if (eligible[q] && !samples[q].occluded) ++remaining;
    if (!remaining) return HENKA_SUCCESS;
    henka_opengl_mesh_data* data=part->backend_data;
    size_t vbytes,ibytes;
    if (!data || part->vertex_count<=0 || part->index_count<=0 ||
        part->index_count%3 || !henka_checked_draw_buffer_size((size_t)part->vertex_count,sizeof(henka_vertex),&vbytes) ||
        !henka_checked_draw_buffer_size((size_t)part->index_count,sizeof(unsigned int),&ibytes))
        return HENKA_ERROR_INVALID_STATE;
    const bool sectioned=sections && part->draw_sections && part->draw_section_count;
    const size_t section_count=sectioned?part->draw_section_count:1U;
    /* Material section ranges are mutable, so only the full immutable
     * triangle buffer is memoized. Selection occlusion keeps the existing
     * material/visibility path and is never admitted to this cache. */
    const bool memo_eligible=geometry_hit!=NULL && !sectioned && count==1U;
    const float requested_distance=memo_eligible?*geometry_distance:0.0f;
    const henka_mat4 model=henka_transform_to_mat4(entity->transform);
    bool part_hit=false;
    bool opaque=false;
    for (size_t section=0;section<section_count;++section)
    {
        const henka_mesh_draw_section* ds=sections && part->draw_sections && part->draw_section_count
            ? &part->draw_sections[section]:NULL;
        const henka_material* material=ds && ds->material_asset ? &ds->material_asset->material:&entity->material;
        opaque=opaque || henka_occlusion_material(material);
    }
    if (!opaque && geometry_hit==NULL) return HENKA_SUCCESS;
    if (SDL_GL_GetCurrentContext()==NULL || !g_gl.MapBufferRange || !g_gl.UnmapBuffer)
        return HENKA_ERROR_INVALID_STATE;

    /* The rendered vertex/index buffers are the authoritative evaluated mesh.
     * Borrow their bytes once per part, not once per component and without a
     * permanently duplicated vertex buffer. Preserve unrelated GL bindings. */
    GLint previous_read=0,previous_write=0;
    henka_opengl_interaction_memo* memo=&data->interaction_memo;
    GLenum error=glGetError();
    /* GL has no API to requeue an error. Report prior failure rather than
     * clearing it silently or looping indefinitely on a lost context. */
    if (error!=GL_NO_ERROR)
    {
        memo->valid=false;
        HENKA_LOG_ERROR("opaque visibility rejected prior GL error 0x%x",(unsigned)error);
        return HENKA_ERROR_RENDERER;
    }
    if (memo_eligible && memo->valid &&
        memo->vertex_count==part->vertex_count && memo->index_count==part->index_count &&
        memcmp(memo->model.m,model.m,sizeof(model.m))==0 &&
        memcmp(&memo->ray.origin,&samples[0].ray.origin,sizeof(henka_vec3))==0 &&
        memcmp(&memo->ray.direction,&samples[0].ray.direction,sizeof(henka_vec3))==0 &&
        memcmp(&memo->maximum_distance,&requested_distance,sizeof(float))==0)
    {
        if (memo->hit)
        {
            *geometry_hit=true;
            *geometry_distance=memo->distance;
        }
        return HENKA_SUCCESS;
    }
    if(memo_eligible) memo->valid=false;
    glGetIntegerv(GL_COPY_READ_BUFFER_BINDING,&previous_read);
    glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING,&previous_write);
    if ((error=glGetError())!=GL_NO_ERROR)
    {
        memo->valid=false;
        HENKA_LOG_ERROR("opaque visibility could not capture GL bindings 0x%x",(unsigned)error);
        return HENKA_ERROR_RENDERER;
    }
    const henka_vertex* vertices=NULL;
    const unsigned int* indices=NULL;
    henka_result result=HENKA_SUCCESS;
    g_gl.BindBuffer(GL_COPY_READ_BUFFER,data->vertex_buffer);
    g_gl.BindBuffer(GL_COPY_WRITE_BUFFER,data->index_buffer);
    if ((error=glGetError())==GL_NO_ERROR)
    {
        vertices=g_gl.MapBufferRange(GL_COPY_READ_BUFFER,0,(GLsizeiptr)vbytes,GL_MAP_READ_BIT);
        error=glGetError();
        if (vertices && error==GL_NO_ERROR)
        {
            indices=g_gl.MapBufferRange(GL_COPY_WRITE_BUFFER,0,(GLsizeiptr)ibytes,GL_MAP_READ_BIT);
            error=glGetError();
        }
    }
    if (!vertices || !indices || error!=GL_NO_ERROR)
    {
        HENKA_LOG_ERROR("opaque visibility could not map mesh buffers 0x%x",(unsigned)error);
        result=HENKA_ERROR_RENDERER;
    }
    for (size_t section=0;result==HENKA_SUCCESS && remaining && section<section_count;++section)
    {
        const henka_mesh_draw_section* ds=sections && part->draw_sections && part->draw_section_count
            ? &part->draw_sections[section]:NULL;
        const henka_material* material=ds && ds->material_asset ? &ds->material_asset->material:&entity->material;
        if (geometry_hit==NULL && !henka_occlusion_material(material)) continue;
        const size_t first=ds?ds->first_index:0U,n=ds?ds->index_count:(size_t)part->index_count;
        if (first>(size_t)part->index_count || n>(size_t)part->index_count-first || n%3)
        { result=HENKA_ERROR_INVALID_STATE;break; }
        for (size_t i=first;remaining && i<first+n;i+=3U)
        {
            if (indices[i]>=(unsigned)part->vertex_count || indices[i+1U]>=(unsigned)part->vertex_count ||
                indices[i+2U]>=(unsigned)part->vertex_count) {result=HENKA_ERROR_INVALID_STATE;break;}
            const henka_vec3 a=henka_occlusion_world_point(model,vertices[indices[i]].position);
            const henka_vec3 b=henka_occlusion_world_point(model,vertices[indices[i+1U]].position);
            const henka_vec3 c=henka_occlusion_world_point(model,vertices[indices[i+2U]].position);
            if (geometry_hit!=NULL)
            {
                float hit_distance=0.0f;
                /* Interaction is a two-sided physical surface query, not
                 * a transparency or material/shader policy change. */
                if (henka_ray_intersects_triangle(samples[0].ray,a,b,c,
                        *geometry_distance,&hit_distance,NULL))
                {
                    *geometry_hit=true;
                    *geometry_distance=hit_distance;
                    part_hit=true;
                }
            }
            else for (size_t q=0;q<count;++q)
                if (eligible[q] && !samples[q].occluded &&
                    henka_occlusion_triangle(samples[q],a,b,c,material->double_sided))
                {
                    samples[q].occluded=true;
                    --remaining;
                }
        }
    }
    if (indices && !g_gl.UnmapBuffer(GL_COPY_WRITE_BUFFER)) result=HENKA_ERROR_RENDERER;
    if (vertices && !g_gl.UnmapBuffer(GL_COPY_READ_BUFFER)) result=HENKA_ERROR_RENDERER;
    g_gl.BindBuffer(GL_COPY_READ_BUFFER,(GLuint)previous_read);
    g_gl.BindBuffer(GL_COPY_WRITE_BUFFER,(GLuint)previous_write);
    if ((error=glGetError())!=GL_NO_ERROR)
    {
        HENKA_LOG_ERROR("opaque visibility GL cleanup failed 0x%x",(unsigned)error);
        result=HENKA_ERROR_RENDERER;
    }
    /* Publish only after successful GPU map, validation, unmap and binding
     * restoration. A failed read can never be replayed as a valid result. */
    if(result!=HENKA_SUCCESS) memo->valid=false;
    else if(memo_eligible)
    {
        *memo=(henka_opengl_interaction_memo){model,samples[0].ray,requested_distance,
            *geometry_distance,part->vertex_count,part->index_count,part_hit,true};
    }
    return result;
}

static const henka_mesh* henka_ray_evaluated_mesh(const henka_scene_entity_record* entity,
    henka_vec3 center,henka_vec3 camera_position)
{
    const henka_mesh* mesh=entity->mesh;
    const float lod_distance=henka_vec3_length(henka_vec3_subtract(center,camera_position));
    if (entity->lod.level_count>0U && isfinite(lod_distance))
    {
        const henka_mesh* selected=entity->lod.meshes[entity->lod.level_count-1U];
        for (uint32_t i=0;i<entity->lod.level_count;++i)
            if (lod_distance<=entity->lod.max_distances[i]) {selected=entity->lod.meshes[i];break;}
        if (selected && selected->part_count) mesh=selected;
    }
    return mesh;
}

static bool henka_ray_mesh_context_current(const henka_mesh* mesh)
{
    const henka_opengl_renderer_state* owner_state=mesh && mesh->renderer ? mesh->renderer->backend_state:NULL;
    return owner_state && owner_state->gl_context && SDL_GL_GetCurrentContext()==owner_state->gl_context;
}

henka_result henka_opengl_scene_interaction_mesh_hit(const henka_scene_entity_record* entity,
    henka_vec3 camera_position,henka_ray ray,float maximum_distance,bool* out_hit,float* out_distance)
{
    if (!entity || !entity->mesh || !out_hit || !out_distance ||
        !isfinite(maximum_distance) || maximum_distance<0.0f) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_hit=false;*out_distance=maximum_distance;
    const henka_vec3 center=entity->has_local_bounds
        ? henka_occlusion_world_point(henka_transform_to_mat4(entity->transform),entity->local_bounds.center)
        : entity->transform.position;
    const henka_mesh* mesh=henka_ray_evaluated_mesh(entity,center,camera_position);
    if (!henka_ray_mesh_context_current(mesh)) return HENKA_ERROR_RENDERER;
    bool found=false,eligible=true;
    float nearest=maximum_distance;
    henka_scene_occlusion_sample sample={ray,maximum_distance,false};
    for (uint32_t i=0;i<mesh->part_count;++i)
    {
        const henka_result result=henka_occlusion_part(entity,&mesh->parts[i],
            !entity->material_asset_overridden && henka_opengl_mesh_requires_material_sections(mesh),
            &eligible,&sample,1U,&found,&nearest);
        if (result!=HENKA_SUCCESS) return result;
    }
    *out_hit=found;*out_distance=nearest;
    return HENKA_SUCCESS;
}

henka_result henka_scene_test_opaque_occlusion(const henka_scene* scene,const henka_camera* camera,
    henka_entity target,henka_entity excluded,henka_scene_occlusion_sample* samples,size_t count)
{
    if (!scene || !henka_camera_is_valid(camera) || !henka_scene_is_entity_valid(scene,target) || (count && !samples))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t q=0;q<count;++q)
    {
        const henka_ray ray=samples[q].ray;
        const float length=henka_vec3_length(ray.direction);
        if (!isfinite(length) || fabsf(length-1.0f)>0.001f ||
            !isfinite(ray.origin.x) || !isfinite(ray.origin.y) || !isfinite(ray.origin.z) ||
            !isfinite(samples[q].maximum_distance) || samples[q].maximum_distance<=0.0f)
            return HENKA_ERROR_INVALID_ARGUMENT;
        samples[q].occluded=false;
    }
    if (!count) return HENKA_SUCCESS;
    bool* eligible=henka_calloc(count,sizeof(*eligible));
    if (!eligible) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result result=HENKA_SUCCESS;
    henka_entity target_owner=target;
    if (henka_scene_get_entity_selection_owner(scene,target,&target_owner)!=HENKA_SUCCESS) target_owner=target;
    for (size_t index=0;result==HENKA_SUCCESS && index<scene->entity_capacity;++index)
    {
        const henka_scene_entity_record* entity=&scene->entities[index];
        if (!entity->active || !entity->visible || !entity->renderer_enabled ||
            !entity->mesh || (entity->flags&HENKA_SCENE_ENTITY_FLAG_HELPER)!=0U) continue;
        const henka_entity id=henka_scene_get_entity_at_storage_index(scene,index);
        if (id==target || id==excluded || entity->selection_owner==target_owner) continue;
        henka_bounds world_bounds;
        const bool has_bounds=henka_scene_get_entity_world_bounds(scene,id,&world_bounds)==HENKA_SUCCESS;
        bool relevant=false;
        for (size_t q=0;q<count;++q)
        {
            eligible[q]=!samples[q].occluded && (!has_bounds || henka_scene_ray_intersects_bounds(
                samples[q].ray,world_bounds,samples[q].maximum_distance,NULL));
            relevant=relevant || eligible[q];
        }
        if (!relevant) continue;

        const henka_mesh* mesh=henka_ray_evaluated_mesh(entity,
            has_bounds?world_bounds.center:entity->transform.position,camera->position);
        if (!henka_ray_mesh_context_current(mesh))
        {
            result=HENKA_ERROR_RENDERER;
            break;
        }
        for (uint32_t i=0;i<mesh->part_count;++i)
        {
            result=henka_occlusion_part(entity,&mesh->parts[i],
                !entity->material_asset_overridden && henka_opengl_mesh_requires_material_sections(mesh),
                eligible,samples,count,NULL,NULL);
            if (result!=HENKA_SUCCESS) break;
        }
    }
    henka_free(eligible);
    return result;
}

static henka_result henka_opengl_renderer_create_mesh_with_usage(
    struct henka_renderer* renderer,
    const henka_vertex* vertices,
    int vertex_count,
    const unsigned int* indices,
    int index_count,
    henka_mesh_primitive primitive,
    GLenum usage,
    struct henka_mesh** out_mesh)
{
    int index;
    size_t index_bytes;
    int vertex_index;
    henka_mesh* mesh;
    henka_opengl_mesh_data* mesh_data;
    henka_vec3* bitangents;
    henka_vec3* tangents;
    henka_vertex* upload_vertices;
    size_t vertex_bytes;
    GLint previous_array_buffer = 0;
    GLint previous_vertex_array = 0;
    GLenum upload_error = GL_NO_ERROR;

    if (renderer == NULL || vertices == NULL || indices == NULL || out_mesh == NULL || *out_mesh != NULL ||
        vertex_count <= 0 || index_count <= 0 ||
        (primitive != HENKA_MESH_PRIMITIVE_TRIANGLES &&
            primitive != HENKA_MESH_PRIMITIVE_LINES &&
            primitive != HENKA_MESH_PRIMITIVE_POINTS) ||
        (primitive == HENKA_MESH_PRIMITIVE_TRIANGLES && (index_count % 3) != 0) ||
        (primitive == HENKA_MESH_PRIMITIVE_LINES && (index_count % 2) != 0) ||
        !henka_checked_draw_buffer_size((size_t)vertex_count, sizeof(*vertices), &vertex_bytes) ||
        !henka_checked_draw_buffer_size((size_t)index_count, sizeof(*indices), &index_bytes))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    for (vertex_index = 0; vertex_index < vertex_count; ++vertex_index)
    {
        if (!isfinite(vertices[vertex_index].position.x) ||
            !isfinite(vertices[vertex_index].position.y) ||
            !isfinite(vertices[vertex_index].position.z) ||
            !isfinite(vertices[vertex_index].normal.x) ||
            !isfinite(vertices[vertex_index].normal.y) ||
            !isfinite(vertices[vertex_index].normal.z) ||
            !isfinite(vertices[vertex_index].uv.x) ||
            !isfinite(vertices[vertex_index].uv.y) ||
            !isfinite(vertices[vertex_index].uv1.x) ||
            !isfinite(vertices[vertex_index].uv1.y) ||
            (vertices[vertex_index].color_valid &&
                (!isfinite(vertices[vertex_index].color.x) ||
                 !isfinite(vertices[vertex_index].color.y) ||
                 !isfinite(vertices[vertex_index].color.z) ||
                 !isfinite(vertices[vertex_index].color.w) ||
                 vertices[vertex_index].color.x < 0.0f ||
                 vertices[vertex_index].color.x > 1.0f ||
                 vertices[vertex_index].color.y < 0.0f ||
                 vertices[vertex_index].color.y > 1.0f ||
                 vertices[vertex_index].color.z < 0.0f ||
                 vertices[vertex_index].color.z > 1.0f ||
                 vertices[vertex_index].color.w < 0.0f ||
                 vertices[vertex_index].color.w > 1.0f))
            || (vertices[vertex_index].tangent_valid &&
                (!isfinite(vertices[vertex_index].tangent.x) ||
                 !isfinite(vertices[vertex_index].tangent.y) ||
                 !isfinite(vertices[vertex_index].tangent.z) ||
                 !isfinite(vertices[vertex_index].tangent.w) ||
                 henka_vec3_length((henka_vec3){
                     vertices[vertex_index].tangent.x,
                     vertices[vertex_index].tangent.y,
                     vertices[vertex_index].tangent.z}) <= 0.000001f ||
                 fabsf(vertices[vertex_index].tangent.w) < 0.5f)))
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    for (index = 0; index < index_count; ++index)
    {
        if (indices[index] >= (unsigned int)vertex_count)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }

    *out_mesh = NULL;

    upload_vertices = henka_malloc(vertex_bytes);
    tangents = henka_calloc((size_t)vertex_count, sizeof(*tangents));
    bitangents = henka_calloc((size_t)vertex_count, sizeof(*bitangents));
    if (upload_vertices == NULL || tangents == NULL || bitangents == NULL)
    {
        henka_free(bitangents);
        henka_free(tangents);
        henka_free(upload_vertices);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    memcpy(upload_vertices, vertices, vertex_bytes);
    for (vertex_index = 0; vertex_index < vertex_count; ++vertex_index)
    {
        if (!upload_vertices[vertex_index].color_valid)
        {
            upload_vertices[vertex_index].color =
                (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f};
            upload_vertices[vertex_index].color_valid = true;
        }
        tangents[vertex_index] = (henka_vec3){0.0f, 0.0f, 0.0f};
    }
    if (primitive == HENKA_MESH_PRIMITIVE_TRIANGLES)
    {
        for (index = 0; index < index_count; index += 3)
        {
            unsigned int i0 = indices[index + 0U];
            unsigned int i1 = indices[index + 1U];
            unsigned int i2 = indices[index + 2U];
            henka_vec3 edge1 = henka_vec3_subtract(
                vertices[i1].position, vertices[i0].position);
            henka_vec3 edge2 = henka_vec3_subtract(
                vertices[i2].position, vertices[i0].position);
            float du1 = vertices[i1].uv.x - vertices[i0].uv.x;
            float dv1 = vertices[i1].uv.y - vertices[i0].uv.y;
            float du2 = vertices[i2].uv.x - vertices[i0].uv.x;
            float dv2 = vertices[i2].uv.y - vertices[i0].uv.y;
            float denominator = du1 * dv2 - du2 * dv1;

            if (isfinite(denominator) && fabsf(denominator) > 0.000001f)
            {
                float inverse = 1.0f / denominator;
                henka_vec3 tangent = henka_vec3_scale(
                    henka_vec3_subtract(
                        henka_vec3_scale(edge1, dv2),
                        henka_vec3_scale(edge2, dv1)),
                    inverse);
                henka_vec3 bitangent = henka_vec3_scale(
                    henka_vec3_subtract(
                        henka_vec3_scale(edge2, du1),
                        henka_vec3_scale(edge1, du2)),
                    inverse);
                tangents[i0] = henka_vec3_add(tangents[i0], tangent);
                tangents[i1] = henka_vec3_add(tangents[i1], tangent);
                tangents[i2] = henka_vec3_add(tangents[i2], tangent);
                bitangents[i0] = henka_vec3_add(bitangents[i0], bitangent);
                bitangents[i1] = henka_vec3_add(bitangents[i1], bitangent);
                bitangents[i2] = henka_vec3_add(bitangents[i2], bitangent);
            }
        }
    }
    for (vertex_index = 0; vertex_index < vertex_count; ++vertex_index)
    {
        henka_vec3 normal = henka_vec3_normalize(vertices[vertex_index].normal);
        henka_vec3 tangent = vertices[vertex_index].tangent_valid ?
            (henka_vec3){
                vertices[vertex_index].tangent.x,
                vertices[vertex_index].tangent.y,
                vertices[vertex_index].tangent.z} : tangents[vertex_index];
        float handedness = vertices[vertex_index].tangent_valid ?
            (vertices[vertex_index].tangent.w < 0.0f ? -1.0f : 1.0f) : 1.0f;

        tangent = henka_vec3_subtract(
            tangent,
            henka_vec3_scale(normal, henka_vec3_dot(normal, tangent)));
        if (!isfinite(henka_vec3_length(tangent)) || henka_vec3_length(tangent) <= 0.000001f)
        {
            if (vertices[vertex_index].tangent_valid)
            {
                henka_free(bitangents);
                henka_free(tangents);
                henka_free(upload_vertices);
                return HENKA_ERROR_INVALID_ARGUMENT;
            }
            henka_vec3 fallback_axis = fabsf(normal.y) < 0.9f ?
                (henka_vec3){0.0f, 1.0f, 0.0f} :
                (henka_vec3){1.0f, 0.0f, 0.0f};
            tangent = henka_vec3_cross(normal, fallback_axis);
        }
        tangent = henka_vec3_normalize(tangent);
        if (!vertices[vertex_index].tangent_valid)
        {
            handedness = henka_vec3_dot(
                henka_vec3_cross(normal, tangent),
                bitangents[vertex_index]) < 0.0f ? -1.0f : 1.0f;
        }
        upload_vertices[vertex_index].tangent =
            (henka_vec4){tangent.x, tangent.y, tangent.z, handedness};
    }

    mesh = henka_calloc(1U, sizeof(*mesh));
    mesh_data = henka_calloc(1U, sizeof(*mesh_data));
    if (mesh == NULL || mesh_data == NULL)
    {
        henka_free(mesh_data);
        henka_free(bitangents);
        henka_free(tangents);
        henka_free(upload_vertices);
        henka_free(mesh);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    mesh->material_region_min = vertices[0].material_region;
    mesh->material_region_max = vertices[0].material_region;
    for (vertex_index = 1; vertex_index < vertex_count; ++vertex_index)
    {
        if (vertices[vertex_index].material_region < mesh->material_region_min)
        {
            mesh->material_region_min = vertices[vertex_index].material_region;
        }
        if (vertices[vertex_index].material_region > mesh->material_region_max)
        {
            mesh->material_region_max = vertices[vertex_index].material_region;
        }
    }

    /* Isolate this allocation transaction from previously reported GL errors. */
    while (glGetError() != GL_NO_ERROR) {}
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous_array_buffer);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vertex_array);
    upload_error = glGetError();
    if (upload_error == GL_NO_ERROR)
    {
        g_gl.GenVertexArrays(1, &mesh_data->vao);
        g_gl.GenBuffers(1, &mesh_data->vertex_buffer);
        g_gl.GenBuffers(1, &mesh_data->index_buffer);
        upload_error = glGetError();
        if (upload_error == GL_NO_ERROR &&
            (mesh_data->vao == 0U || mesh_data->vertex_buffer == 0U || mesh_data->index_buffer == 0U))
        {
            upload_error = GL_INVALID_OPERATION;
        }
    }
    if (upload_error == GL_NO_ERROR)
    {
        g_gl.BindVertexArray(mesh_data->vao);
        g_gl.BindBuffer(GL_ARRAY_BUFFER, mesh_data->vertex_buffer);
        g_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)vertex_bytes, upload_vertices, usage);
        upload_error = glGetError();
    }
    if (upload_error == GL_NO_ERROR)
    {
        g_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh_data->index_buffer);
        g_gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)index_bytes, indices, usage);
        upload_error = glGetError();
    }
    if (upload_error == GL_NO_ERROR)
    {
        g_gl.EnableVertexAttribArray(0);
        g_gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(henka_vertex), (const void*)offsetof(henka_vertex, position));
        g_gl.EnableVertexAttribArray(1);
        g_gl.VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(henka_vertex), (const void*)offsetof(henka_vertex, normal));
        g_gl.EnableVertexAttribArray(2);
        g_gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(henka_vertex), (const void*)offsetof(henka_vertex, uv));
        g_gl.EnableVertexAttribArray(3);
        g_gl.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(henka_vertex), (const void*)offsetof(henka_vertex, tangent));
        g_gl.EnableVertexAttribArray(4);
        g_gl.VertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, sizeof(henka_vertex), (const void*)offsetof(henka_vertex, color));
        g_gl.EnableVertexAttribArray(5);
        g_gl.VertexAttribPointer(5, 2, GL_FLOAT, GL_FALSE, sizeof(henka_vertex), (const void*)offsetof(henka_vertex, uv1));
        /* Terrain enables this attribute after creation. Keeping it disabled for
         * ordinary meshes preserves the default (0, 0, 0, 1) input. */
        g_gl.DisableVertexAttribArray(14);
        upload_error = glGetError();
    }
    g_gl.BindVertexArray((GLuint)previous_vertex_array);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)previous_array_buffer);

    henka_free(bitangents);
    henka_free(tangents);
    henka_free(upload_vertices);

    /* Do not publish a partially allocated GPU mesh or charge its bytes. */
    if (upload_error != GL_NO_ERROR)
    {
        if (mesh_data->vao != 0U) g_gl.DeleteVertexArrays(1, &mesh_data->vao);
        if (mesh_data->vertex_buffer != 0U) g_gl.DeleteBuffers(1, &mesh_data->vertex_buffer);
        if (mesh_data->index_buffer != 0U) g_gl.DeleteBuffers(1, &mesh_data->index_buffer);
        henka_free(mesh_data);
        henka_free(mesh);
        return upload_error == GL_OUT_OF_MEMORY ? HENKA_ERROR_OUT_OF_MEMORY : HENKA_ERROR_RENDERER;
    }

    mesh_data->primitive_mode = henka_mesh_primitive_to_gl(primitive);
    mesh_data->index_count = (GLsizei)index_count;

    mesh->renderer = renderer;
    mesh->part_count = 1U;
    mesh->parts[0].primitive = primitive;
    mesh->parts[0].vertex_count = vertex_count;
    mesh->parts[0].index_count = index_count;
    mesh->parts[0].material_region_min = mesh->material_region_min;
    mesh->parts[0].material_region_max = mesh->material_region_max;
    mesh->parts[0].backend_data = mesh_data;
    mesh->primitive = primitive;
    mesh->vertex_count = vertex_count;
    mesh->index_count = index_count;
    mesh->backend_data = mesh_data;
    mesh_data->tracked_gpu_bytes = (uint64_t)vertex_bytes + (uint64_t)index_bytes;
    {
        henka_opengl_renderer_state* memory_state =
            (henka_opengl_renderer_state*)renderer->backend_state;
        if (memory_state != NULL)
        {
            henka_opengl_memory_add_category(
                memory_state,
                &memory_state->tracked_mesh_bytes,
                mesh_data->tracked_gpu_bytes);
            if (memory_state->tracked_mesh_count < UINT32_MAX)
            {
                ++memory_state->tracked_mesh_count;
            }
        }
    }

    *out_mesh = mesh;
    return HENKA_SUCCESS;
}


henka_result henka_opengl_renderer_create_mesh_from_data(
    struct henka_renderer* renderer, const henka_vertex* vertices, int vertex_count,
    const unsigned int* indices, int index_count, henka_mesh_primitive primitive,
    struct henka_mesh** out_mesh)
{
    return henka_opengl_renderer_create_mesh_with_usage(renderer,vertices,vertex_count,
        indices,index_count,primitive,GL_STATIC_DRAW,out_mesh);
}

henka_result henka_opengl_renderer_create_stream_mesh(
    struct henka_renderer* renderer, const henka_vertex* vertices, int vertex_capacity,
    const unsigned int* indices, int index_capacity, struct henka_mesh** out_mesh)
{
    if(!renderer||!renderer->backend_state||!out_mesh||*out_mesh)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_opengl_renderer_state* state=(henka_opengl_renderer_state*)renderer->backend_state;
    henka_opengl_texture_context_guard guard;
    henka_result result=henka_opengl_begin_texture_context(state,&guard,"stream mesh allocation");
    if(result!=HENKA_SUCCESS)return result;
    henka_mesh* mesh=NULL;
    result=henka_opengl_renderer_create_mesh_with_usage(renderer,vertices,vertex_capacity,
        indices,index_capacity,HENKA_MESH_PRIMITIVE_TRIANGLES,GL_DYNAMIC_DRAW,&mesh);
    henka_result restored=henka_opengl_end_texture_context(state,&guard,"stream mesh allocation");
    if(result!=HENKA_SUCCESS||restored!=HENKA_SUCCESS)
    {
        henka_opengl_renderer_destroy_mesh(mesh);
        return result!=HENKA_SUCCESS?result:restored;
    }
    henka_opengl_mesh_data* data=(henka_opengl_mesh_data*)mesh->backend_data;
    data->stream_vertex_bytes=(size_t)vertex_capacity*sizeof(henka_vertex);
    data->stream_index_bytes=(size_t)index_capacity*sizeof(unsigned int);
    data->index_count=0U;
    mesh->vertex_count=mesh->index_count=0;
    mesh->parts[0].vertex_count=mesh->parts[0].index_count=0;
    mesh->stream_owned=true;
    *out_mesh=mesh;
    return HENKA_SUCCESS;
}

/* Caller submits only into the inactive buffer. Failed GL uploads never
 * publish changed counts or the active mesh identity. Next success replaces
 * every byte in the admitted draw range; unused capacity is not drawn. */
henka_result henka_opengl_renderer_update_stream_mesh(struct henka_mesh* mesh,
    const henka_vertex* vertices, int vertex_count,
    const unsigned int* indices, int index_count)
{
    if(!mesh||!mesh->stream_owned||mesh->part_count!=1U||!mesh->renderer||
        !mesh->renderer->backend_state||!mesh->backend_data||!vertices||!indices||
        vertex_count<=0||index_count<=0||index_count%3!=0)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t vb=0,ib=0;
    henka_opengl_mesh_data* data=(henka_opengl_mesh_data*)mesh->backend_data;
    if(!henka_checked_draw_buffer_size((size_t)vertex_count,sizeof(*vertices),&vb)||
        !henka_checked_draw_buffer_size((size_t)index_count,sizeof(*indices),&ib)||
        vb>data->stream_vertex_bytes||ib>data->stream_index_bytes)
        return HENKA_ERROR_LIMIT;
    henka_opengl_renderer_state* state=(henka_opengl_renderer_state*)mesh->renderer->backend_state;
    henka_opengl_texture_context_guard guard;
    henka_result result=henka_opengl_begin_texture_context(state,&guard,"stream mesh upload");
    if(result!=HENKA_SUCCESS)return result;
    GLint previous_vao=0,previous_array=0;
    while(glGetError()!=GL_NO_ERROR){}
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING,&previous_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING,&previous_array);
    GLenum error=glGetError();
    if(error==GL_NO_ERROR)
    {
        g_gl.BindVertexArray(data->vao);
        g_gl.BindBuffer(GL_ARRAY_BUFFER,data->vertex_buffer);
        g_gl.BufferSubData(GL_ARRAY_BUFFER,0,(GLsizeiptr)vb,vertices);
        error=glGetError();
    }
    if(error==GL_NO_ERROR)
    {
        g_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER,data->index_buffer);
        g_gl.BufferSubData(GL_ELEMENT_ARRAY_BUFFER,0,(GLsizeiptr)ib,indices);
        error=glGetError();
    }
    g_gl.BindVertexArray((GLuint)previous_vao);
    g_gl.BindBuffer(GL_ARRAY_BUFFER,(GLuint)previous_array);
    GLenum restore_error=glGetError();
    result=henka_opengl_end_texture_context(state,&guard,"stream mesh upload");
    if(error!=GL_NO_ERROR)return error==GL_OUT_OF_MEMORY?HENKA_ERROR_OUT_OF_MEMORY:HENKA_ERROR_RENDERER;
    if(restore_error!=GL_NO_ERROR)return HENKA_ERROR_RENDERER;
    if(result!=HENKA_SUCCESS)return result;
    uint32_t lo=vertices[0].material_region,hi=lo;
    for(int i=1;i<vertex_count;++i)
    {
        if(vertices[i].material_region<lo)lo=vertices[i].material_region;
        if(vertices[i].material_region>hi)hi=vertices[i].material_region;
    }
    mesh->vertex_count=mesh->parts[0].vertex_count=vertex_count;
    mesh->index_count=mesh->parts[0].index_count=index_count;
    data->index_count=(GLsizei)index_count;
    mesh->material_region_min=mesh->parts[0].material_region_min=lo;
    mesh->material_region_max=mesh->parts[0].material_region_max=hi;
    return HENKA_SUCCESS;
}

void henka_opengl_renderer_destroy_mesh(struct henka_mesh* mesh)
{
    henka_opengl_renderer_state* state = NULL;
    henka_opengl_texture_context_guard context_guard;
    henka_result context_result;
    bool context_active = false;
    uint32_t part_index;

    if (mesh == NULL || mesh->part_count == 0U || mesh->part_count > HENKA_MESH_MAX_PRIMITIVE_PARTS)
    {
        return;
    }

    if (mesh->renderer != NULL && mesh->renderer->backend_state != NULL)
    {
        state = (henka_opengl_renderer_state*)mesh->renderer->backend_state;
    }
    context_result = state != NULL ?
        henka_opengl_begin_texture_context(
            state,
            &context_guard,
            "mesh destruction") :
        HENKA_ERROR_INVALID_ARGUMENT;
    if (context_result == HENKA_SUCCESS)
    {
        context_active = true;
    }
    else
    {
        HENKA_LOG_ERROR(
            "mesh backend could not be deleted because the main context was unavailable");
    }

    for (part_index = 0U; part_index < mesh->part_count; ++part_index)
    {
        henka_mesh_part* part = &mesh->parts[part_index];
        henka_opengl_mesh_data* mesh_data = (henka_opengl_mesh_data*)part->backend_data;
        if (mesh_data == NULL)
        {
            continue;
        }
        if (mesh->renderer != NULL && mesh->renderer->backend_state != NULL)
        {
            henka_opengl_renderer_state* memory_state =
                (henka_opengl_renderer_state*)mesh->renderer->backend_state;
            henka_opengl_memory_remove_category(
                memory_state,
                &memory_state->tracked_mesh_bytes,
                mesh_data->tracked_gpu_bytes);
            if (memory_state->tracked_mesh_count > 0U)
            {
                --memory_state->tracked_mesh_count;
            }
        }
        if (context_active && mesh_data->terrain_weight_buffer != 0U)
        {
            g_gl.DeleteBuffers(1, &mesh_data->terrain_weight_buffer);
        }
        if (context_active)
        {
            g_gl.DeleteBuffers(1, &mesh_data->index_buffer);
            g_gl.DeleteBuffers(1, &mesh_data->vertex_buffer);
            g_gl.DeleteVertexArrays(1, &mesh_data->vao);
        }
        henka_free(mesh_data);
        part->backend_data = NULL;
    }
    if (context_active)
    {
        context_result = henka_opengl_end_texture_context(
            state,
            &context_guard,
            "mesh destruction");
        if (context_result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "the previous OpenGL context could not be restored after mesh destruction");
        }
    }
    henka_free(mesh);
}

henka_result henka_opengl_renderer_set_terrain_weights(
    struct henka_mesh* mesh,
    const uint8_t* weights,
    int vertex_count)
{
    henka_opengl_mesh_data* mesh_data;
    GLuint candidate_buffer = 0U;
    GLuint previous_buffer;
    GLint previous_array_buffer = 0;
    GLint previous_vertex_array = 0;
    uint64_t previous_weight_bytes;
    size_t weight_size;
    uint64_t weight_bytes;

    if (mesh == NULL || mesh->stream_owned || mesh->part_count != 1U || mesh->parts[0].backend_data == NULL || weights == NULL ||
        vertex_count <= 0 || vertex_count != mesh->vertex_count ||
        !henka_checked_size_multiply((size_t)vertex_count, 4U, &weight_size))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    mesh_data = (henka_opengl_mesh_data*)mesh->parts[0].backend_data;
    weight_bytes = (uint64_t)weight_size;
    previous_weight_bytes = mesh_data->terrain_weight_bytes;
    if (weight_bytes > (uint64_t)PTRDIFF_MAX)
    {
        return HENKA_ERROR_NUMERIC_RANGE;
    }
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previous_array_buffer);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previous_vertex_array);
    while (glGetError() != GL_NO_ERROR) {}
    g_gl.GenBuffers(1, &candidate_buffer);
    if (candidate_buffer == 0U)
    {
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindBuffer(GL_ARRAY_BUFFER, candidate_buffer);
    g_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)weight_bytes, weights, GL_DYNAMIC_DRAW);
    if (glGetError() != GL_NO_ERROR)
    {
        g_gl.DeleteBuffers(1, &candidate_buffer);
        g_gl.BindVertexArray((GLuint)previous_vertex_array);
        g_gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)previous_array_buffer);
        return HENKA_ERROR_RENDERER;
    }
    previous_buffer = mesh_data->terrain_weight_buffer;
    g_gl.BindVertexArray(mesh_data->vao);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, candidate_buffer);
    g_gl.EnableVertexAttribArray(14);
    g_gl.VertexAttribPointer(14, 4, GL_UNSIGNED_BYTE, GL_TRUE, 4, (const void*)0);
    if (glGetError() != GL_NO_ERROR)
    {
        g_gl.BindBuffer(GL_ARRAY_BUFFER, previous_buffer);
        if (previous_buffer != 0U)
        {
            g_gl.EnableVertexAttribArray(14);
            g_gl.VertexAttribPointer(14, 4, GL_UNSIGNED_BYTE, GL_TRUE, 4, (const void*)0);
        }
        else
        {
            g_gl.DisableVertexAttribArray(14);
        }
        g_gl.DeleteBuffers(1, &candidate_buffer);
        g_gl.BindVertexArray((GLuint)previous_vertex_array);
        g_gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)previous_array_buffer);
        return HENKA_ERROR_RENDERER;
    }
    g_gl.BindVertexArray((GLuint)previous_vertex_array);
    g_gl.BindBuffer(GL_ARRAY_BUFFER, (GLuint)previous_array_buffer);
    mesh_data->terrain_weight_buffer = candidate_buffer;
    mesh_data->terrain_weight_count = (GLsizei)vertex_count;
    mesh_data->terrain_weight_bytes = weight_bytes;
    mesh->terrain_weight_stream = true;
    if (mesh->renderer != NULL && mesh->renderer->backend_state != NULL)
    {
        henka_opengl_renderer_state* memory_state =
            (henka_opengl_renderer_state*)mesh->renderer->backend_state;
        if (weight_bytes > 0U)
        {
            henka_opengl_memory_add_category(
                memory_state,
                &memory_state->tracked_mesh_bytes,
                weight_bytes);
            if (!henka_opengl_memory_add(&mesh_data->tracked_gpu_bytes, weight_bytes))
            {
                memory_state->memory_overflow = true;
                memory_state->tracked_gpu_bytes = UINT64_MAX;
            }
            else
            {
                henka_opengl_memory_refresh(memory_state);
            }
        }
    }
    if (previous_buffer != 0U)
    {
        if (mesh->renderer != NULL && mesh->renderer->backend_state != NULL)
        {
            henka_opengl_renderer_state* memory_state =
                (henka_opengl_renderer_state*)mesh->renderer->backend_state;
            henka_opengl_memory_remove_category(
                memory_state,
                &memory_state->tracked_mesh_bytes,
                previous_weight_bytes);
            if (!henka_opengl_memory_subtract(&mesh_data->tracked_gpu_bytes, previous_weight_bytes))
            {
                memory_state->memory_overflow = true;
                memory_state->tracked_gpu_bytes = UINT64_MAX;
            }
            else
            {
                henka_opengl_memory_refresh(memory_state);
            }
        }
        g_gl.DeleteBuffers(1, &previous_buffer);
    }
    return HENKA_SUCCESS;
}

henka_result henka_opengl_renderer_create_shader_from_files(
    struct henka_renderer* renderer,
    const char* vertex_path,
    const char* fragment_path,
    struct henka_shader** out_shader)
{
    henka_shader_contract_desc contract =
        henka_shader_contract_desc_default(HENKA_SHADER_CONTRACT_MINIMAL_GEOMETRY);

    return henka_opengl_renderer_create_shader_from_files_with_contract(
        renderer,
        vertex_path,
        fragment_path,
        &contract,
        out_shader);
}

henka_result henka_opengl_renderer_create_shader_from_files_with_contract(
    struct henka_renderer* renderer,
    const char* vertex_path,
    const char* fragment_path,
    const henka_shader_contract_desc* contract,
    struct henka_shader** out_shader)
{
    char* fragment_source;
    char* vertex_source;
    GLuint fragment_shader;
    GLuint program;
    henka_shader* shader;
    henka_opengl_shader_data* shader_data;
    henka_opengl_shader_data location_data;
    uint64_t source_hash;
    GLuint vertex_shader;
    bool extended=false,cutoff=false;
    henka_opengl_renderer_state* state=NULL;

    if (renderer == NULL || vertex_path == NULL || fragment_path == NULL ||
        contract == NULL || out_shader == NULL ||
        henka_shader_contract_desc_validate(contract) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    *out_shader = NULL;
    state=(henka_opengl_renderer_state*)renderer->backend_state;

    vertex_source = henka_read_text_file(vertex_path);
    fragment_source = henka_read_text_file(fragment_path);
    if (vertex_source == NULL || fragment_source == NULL)
    {
        HENKA_LOG_ERROR("failed to read shader files '%s' and '%s'", vertex_path, fragment_path);
        henka_free(vertex_source);
        henka_free(fragment_source);
        return HENKA_ERROR_RENDERER;
    }

    vertex_shader = g_gl.CreateShader(GL_VERTEX_SHADER);
    fragment_shader = g_gl.CreateShader(GL_FRAGMENT_SHADER);
    if (!henka_compile_shader(vertex_shader, vertex_source, vertex_path) ||
        !henka_opengl_compile_material_fragment(fragment_shader,fragment_source,fragment_path,state,
            contract->type==HENKA_SHADER_CONTRACT_MATERIAL && contract->version==2U,&extended,&cutoff))
    {
        g_gl.DeleteShader(vertex_shader);
        g_gl.DeleteShader(fragment_shader);
        henka_free(vertex_source);
        henka_free(fragment_source);
        return HENKA_ERROR_RENDERER;
    }

    program = g_gl.CreateProgram();
    g_gl.AttachShader(program, vertex_shader);
    g_gl.AttachShader(program, fragment_shader);
    if (!henka_link_program(program))
    {
        g_gl.DeleteProgram(program);
        g_gl.DeleteShader(vertex_shader);
        g_gl.DeleteShader(fragment_shader);
        henka_free(vertex_source);
        henka_free(fragment_source);
        return HENKA_ERROR_RENDERER;
    }

    if (!henka_validate_shader_contract(
            program,
            fragment_path,
            contract->type,
            contract->version,
            &location_data))
    {
        g_gl.DeleteProgram(program);
        g_gl.DeleteShader(vertex_shader);
        g_gl.DeleteShader(fragment_shader);
        henka_free(vertex_source);
        henka_free(fragment_source);
        return HENKA_ERROR_RENDERER;
    }
    if(extended&&!henka_opengl_validate_extended_light_block(state,program,&location_data)){
        HENKA_LOG_ERROR("Measured extended-light shader block validation failed for '%s'",fragment_path);
        g_gl.DeleteProgram(program);g_gl.DeleteShader(vertex_shader);g_gl.DeleteShader(fragment_shader);
        henka_free(vertex_source);henka_free(fragment_source);return HENKA_ERROR_RENDERER;
    }
    if(cutoff&&!henka_opengl_validate_spot_cutoff_block(state,program,&location_data)){
        HENKA_LOG_ERROR("Measured spotlight cutoff shader block validation failed for '%s'",fragment_path);
        g_gl.DeleteProgram(program);g_gl.DeleteShader(vertex_shader);g_gl.DeleteShader(fragment_shader);
        henka_free(vertex_source);henka_free(fragment_source);return HENKA_ERROR_RENDERER;
    }
    henka_add_optional_shader_locations(program, &location_data);
    const bool scatter_contract=contract->type==HENKA_SHADER_CONTRACT_MATERIAL && contract->version==2U;
    if(scatter_contract &&
        (henka_opengl_shader_uniform_location(program,&location_data,"useParticleScattering")<0 ||
         henka_opengl_shader_uniform_location(program,&location_data,"particleEnvironmentSampleCount")<0))
    {
        HENKA_LOG_ERROR("Explicit particle material shader contract rejected for '%s'",fragment_path);
        g_gl.DeleteProgram(program);g_gl.DeleteShader(vertex_shader);g_gl.DeleteShader(fragment_shader);
        henka_free(vertex_source);henka_free(fragment_source);return HENKA_ERROR_RENDERER;
    }
    source_hash = henka_shader_source_hash(vertex_source, fragment_source);
    if(scatter_contract)
    {
        source_hash^=UINT64_C(0x02);source_hash*=UINT64_C(1099511628211);
    }

    g_gl.DeleteShader(vertex_shader);
    g_gl.DeleteShader(fragment_shader);
    henka_free(vertex_source);
    henka_free(fragment_source);

    shader = henka_calloc(1U, sizeof(*shader));
    shader_data = henka_calloc(1U, sizeof(*shader_data));
    if (shader == NULL || shader_data == NULL)
    {
        g_gl.DeleteProgram(program);
        henka_free(shader_data);
        henka_free(shader);
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    *shader_data = location_data;
    shader_data->source_hash = source_hash;
    shader_data->generation = 1U;
    shader->renderer = renderer;
    shader->supports_particle_scattering=scatter_contract;
    shader->backend_data = shader_data;

    *out_shader = shader;
    return HENKA_SUCCESS;
}

void henka_opengl_renderer_destroy_shader(struct henka_shader* shader)
{
    henka_opengl_shader_data* shader_data;
    henka_opengl_renderer_state* state = NULL;
    henka_opengl_texture_context_guard context_guard;
    henka_result context_result;

    if (shader == NULL || shader->backend_data == NULL)
    {
        return;
    }

    shader_data = (henka_opengl_shader_data*)shader->backend_data;
    if (shader->renderer != NULL && shader->renderer->backend_state != NULL)
    {
        state = (henka_opengl_renderer_state*)shader->renderer->backend_state;
    }
    context_result = state != NULL ?
        henka_opengl_begin_texture_context(
            state,
            &context_guard,
            "shader destruction") :
        HENKA_ERROR_INVALID_ARGUMENT;
    if (context_result == HENKA_SUCCESS)
    {
        g_gl.DeleteProgram(shader_data->program);
        context_result = henka_opengl_end_texture_context(
            state,
            &context_guard,
            "shader destruction");
        if (context_result != HENKA_SUCCESS)
        {
            HENKA_LOG_ERROR(
                "the previous OpenGL context could not be restored after shader destruction");
        }
    }
    else
    {
        HENKA_LOG_ERROR(
            "shader backend could not be deleted because the main context was unavailable");
    }
    henka_free(shader_data);
    henka_free(shader);
}

static henka_result henka_opengl_begin_texture_context(
    henka_opengl_renderer_state* state,
    henka_opengl_texture_context_guard* guard,
    const char* operation)
{
    if (state == NULL ||
        state->window == NULL ||
        state->gl_context == NULL ||
        guard == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(guard, 0, sizeof(*guard));
    guard->previous_window = SDL_GL_GetCurrentWindow();
    guard->previous_context = SDL_GL_GetCurrentContext();
    if ((guard->previous_window == NULL) !=
        (guard->previous_context == NULL))
    {
        HENKA_LOG_ERROR(
            "OpenGL reported an incomplete current context before %s",
            operation != NULL ? operation : "texture work");
        return HENKA_ERROR_RENDERER;
    }

    if (guard->previous_window == state->window &&
        guard->previous_context == state->gl_context)
    {
        return HENKA_SUCCESS;
    }

    guard->restore_previous =
        guard->previous_window != NULL &&
        guard->previous_context != NULL;
    if (!SDL_GL_MakeCurrent(
            state->window,
            state->gl_context))
    {
        HENKA_LOG_ERROR(
            "could not make the main OpenGL context current for %s: %s",
            operation != NULL ? operation : "texture work",
            SDL_GetError());
        memset(guard, 0, sizeof(*guard));
        return HENKA_ERROR_RENDERER;
    }

    return HENKA_SUCCESS;
}

static henka_result henka_opengl_end_texture_context(
    henka_opengl_renderer_state* state,
    const henka_opengl_texture_context_guard* guard,
    const char* operation)
{
    if (state == NULL || guard == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (!guard->restore_previous)
    {
        return HENKA_SUCCESS;
    }

    if (SDL_GL_MakeCurrent(
            guard->previous_window,
            guard->previous_context))
    {
        return HENKA_SUCCESS;
    }

    HENKA_LOG_ERROR(
        "could not restore the previous OpenGL context after %s: %s",
        operation != NULL ? operation : "texture work",
        SDL_GetError());
    if (!SDL_GL_MakeCurrent(
            state->window,
            state->gl_context))
    {
        HENKA_LOG_ERROR(
            "could not recover the main OpenGL context after texture context restoration failed: %s",
            SDL_GetError());
    }
    return HENKA_ERROR_RENDERER;
}

static void henka_opengl_discard_prior_texture_errors(
    const char* operation)
{
    GLenum error;

    while ((error = glGetError()) != GL_NO_ERROR)
    {
        HENKA_LOG_WARN(
            "discarding pre-existing OpenGL error 0x%04x before %s",
            (unsigned int)error,
            operation != NULL ? operation : "texture work");
    }
}

static henka_result henka_opengl_collect_texture_errors(
    const char* operation)
{
    GLenum error;
    henka_result result;

    result = HENKA_SUCCESS;
    while ((error = glGetError()) != GL_NO_ERROR)
    {
        HENKA_LOG_ERROR(
            "OpenGL texture operation '%s' failed with error 0x%04x",
            operation != NULL ? operation : "unknown",
            (unsigned int)error);
        if (error == GL_OUT_OF_MEMORY)
        {
            result = HENKA_ERROR_OUT_OF_MEMORY;
        }
        else if (result == HENKA_SUCCESS)
        {
            result = HENKA_ERROR_RENDERER;
        }
    }

    return result;
}

/* Client pointers are tightly packed. The previous GL client may have
 * left row/skip/swap state nonzero; treating that state as part of the
 * source layout silently reads unrelated bytes. Capture and restore it
 * for all raw/KTX uploads, including frame updates. */
static const GLenum henka_texture_unpack_fields[]={
    GL_UNPACK_ROW_LENGTH,GL_UNPACK_SKIP_ROWS,GL_UNPACK_SKIP_PIXELS,
    GL_UNPACK_SWAP_BYTES,GL_UNPACK_LSB_FIRST};
enum { HENKA_TEXTURE_UNPACK_FIELD_COUNT=sizeof(henka_texture_unpack_fields)/sizeof(henka_texture_unpack_fields[0]) };
static void henka_opengl_capture_tight_unpack(GLint* previous)
{
    for(size_t i=0;i<HENKA_TEXTURE_UNPACK_FIELD_COUNT;++i)
    {
        glGetIntegerv(henka_texture_unpack_fields[i],&previous[i]);
        glPixelStorei(henka_texture_unpack_fields[i],0);
    }
}
static henka_result henka_opengl_restore_texture_binding(
    GLint previous_active_texture,
    GLint previous_texture_binding,
    GLint previous_unpack_alignment,
    GLint previous_unpack_buffer,const GLint* previous_unpack_fields)
{
    for(size_t i=0;i<HENKA_TEXTURE_UNPACK_FIELD_COUNT;++i)
        glPixelStorei(henka_texture_unpack_fields[i],previous_unpack_fields[i]);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glBindTexture(
        GL_TEXTURE_2D,
        (GLuint)previous_texture_binding);
    glPixelStorei(GL_UNPACK_ALIGNMENT, previous_unpack_alignment);
    g_gl.BindBuffer(
        GL_PIXEL_UNPACK_BUFFER,
        (GLuint)previous_unpack_buffer);
    g_gl.ActiveTexture((GLenum)previous_active_texture);
    return henka_opengl_collect_texture_errors(
        "texture binding restoration");
}

static henka_result henka_opengl_create_texture_from_pixels(
    struct henka_renderer* renderer,
    int width,
    int height,
    const void* pixels,
    size_t decoded_bytes,
    GLint internal_format,
    GLenum pixel_type,
    henka_texture_source_class source_class,
    const henka_texture_descriptor* descriptor,
    struct henka_texture** out_texture);

henka_result henka_opengl_renderer_create_texture_from_rgba8(
    struct henka_renderer* renderer,
    int width,
    int height,
    const unsigned char* pixels,
    struct henka_texture** out_texture)
{
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();

    return henka_opengl_renderer_create_texture_from_rgba8_with_descriptor(
        renderer,
        width,
        height,
        pixels,
        &descriptor,
        out_texture);
}

henka_result henka_opengl_renderer_create_texture_from_rgba8_with_descriptor(
    struct henka_renderer* renderer,
    int width,
    int height,
    const unsigned char* pixels,
    const henka_texture_descriptor* descriptor,
    struct henka_texture** out_texture)
{
    size_t decoded_bytes;

    if (!henka_checked_rgba8_size(width, height, &decoded_bytes))
    {
        if (out_texture != NULL)
        {
            *out_texture = NULL;
        }
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return henka_opengl_create_texture_from_pixels(
        renderer,
        width,
        height,
        pixels,
        decoded_bytes,
        descriptor != NULL &&
            descriptor->color_space == HENKA_TEXTURE_COLOR_SPACE_SRGB ?
            GL_SRGB8_ALPHA8 : GL_RGBA8,
        GL_UNSIGNED_BYTE,
        HENKA_TEXTURE_SOURCE_CLASS_LDR_8_BIT,
        descriptor,
        out_texture);
}

henka_result henka_opengl_renderer_create_texture_from_rgba32f_with_descriptor(
    struct henka_renderer* renderer,
    int width,
    int height,
    const float* pixels,
    const henka_texture_descriptor* descriptor,
    struct henka_texture** out_texture)
{
    uint64_t pixel_count;
    uint64_t decoded_bytes;
    uint64_t logical_bytes;

    if (out_texture != NULL)
    {
        *out_texture = NULL;
    }
    if (width <= 0 || height <= 0 ||
        (uint64_t)width > UINT64_MAX / (uint64_t)height)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    pixel_count = (uint64_t)width * (uint64_t)height;
    if (pixel_count > UINT64_MAX / 4U ||
        pixel_count * 4U > UINT64_MAX / sizeof(float))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    decoded_bytes = pixel_count * 4U * sizeof(float);
    if (decoded_bytes > (uint64_t)SIZE_MAX)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (pixel_count > UINT64_MAX / 4U ||
        pixel_count * 4U > UINT64_MAX / 2U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    logical_bytes = pixel_count * 4U * 2U;
    return henka_opengl_create_texture_from_pixels(
        renderer,
        width,
        height,
        pixels,
        (size_t)logical_bytes,
        GL_RGBA16F,
        GL_FLOAT,
        HENKA_TEXTURE_SOURCE_CLASS_HDR,
        descriptor,
        out_texture);
}

static henka_result henka_opengl_create_texture_from_pixels(
    struct henka_renderer* renderer,
    int width,
    int height,
    const void* pixels,
    size_t decoded_bytes,
    GLint internal_format,
    GLenum pixel_type,
    henka_texture_source_class source_class,
    const henka_texture_descriptor* descriptor,
    struct henka_texture** out_texture)
{
    henka_opengl_texture_context_guard context_guard;
    henka_result context_result;
    henka_opengl_renderer_state* state;
    uint64_t logical_texture_bytes;
    henka_result operation_result;
    GLint previous_active_texture;
    GLint previous_texture_binding;
    GLint previous_unpack_alignment;
    GLint previous_unpack_buffer;
    GLint previous_unpack_fields[HENKA_TEXTURE_UNPACK_FIELD_COUNT]={0};
    henka_result restore_result;
    henka_texture* texture;
    henka_opengl_texture_data* texture_data;

    if (out_texture != NULL)
    {
        *out_texture = NULL;
    }

    if (renderer == NULL ||
        renderer->backend_state == NULL ||
        pixels == NULL ||
        out_texture == NULL || descriptor == NULL ||
        decoded_bytes == 0U ||
        internal_format == 0 ||
        (pixel_type != GL_UNSIGNED_BYTE && pixel_type != GL_FLOAT) ||
        source_class == HENKA_TEXTURE_SOURCE_CLASS_UNKNOWN ||
        henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_opengl_calculate_texture_bytes(
            width,
            height,
            decoded_bytes,
            descriptor->generate_mipmaps,
            &logical_texture_bytes))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    operation_result = henka_opengl_begin_texture_context(
        state,
        &context_guard,
        "texture creation");
    if (operation_result != HENKA_SUCCESS)
    {
        return operation_result;
    }

    henka_opengl_discard_prior_texture_errors(
        "texture creation");
    previous_active_texture = GL_TEXTURE0;
    previous_texture_binding = 0;
    previous_unpack_alignment = 4;
    previous_unpack_buffer = 0;
    glGetIntegerv(
        GL_ACTIVE_TEXTURE,
        &previous_active_texture);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glGetIntegerv(
        GL_TEXTURE_BINDING_2D,
        &previous_texture_binding);
    glGetIntegerv(
        GL_UNPACK_ALIGNMENT,
        &previous_unpack_alignment);
    glGetIntegerv(
        GL_PIXEL_UNPACK_BUFFER_BINDING,
        &previous_unpack_buffer);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0U);
    henka_opengl_capture_tight_unpack(previous_unpack_fields);
    operation_result = henka_opengl_collect_texture_errors(
        "texture state capture");
    if (operation_result != HENKA_SUCCESS)
    {
        (void)henka_opengl_restore_texture_binding(
            previous_active_texture,
            previous_texture_binding,
            previous_unpack_alignment,
            previous_unpack_buffer,previous_unpack_fields);
        context_result = henka_opengl_end_texture_context(
            state,
            &context_guard,
            "failed texture state capture");
        return context_result != HENKA_SUCCESS ?
            context_result : operation_result;
    }

    texture = henka_calloc(1U, sizeof(*texture));
    texture_data = henka_calloc(1U, sizeof(*texture_data));
    if (texture == NULL || texture_data == NULL)
    {
        henka_free(texture_data);
        henka_free(texture);
        (void)henka_opengl_restore_texture_binding(
            previous_active_texture,
            previous_texture_binding,
            previous_unpack_alignment,
            previous_unpack_buffer,previous_unpack_fields);
        context_result = henka_opengl_end_texture_context(
            state,
            &context_guard,
            "failed texture allocation");
        return context_result != HENKA_SUCCESS ?
            context_result : HENKA_ERROR_OUT_OF_MEMORY;
    }

    glGenTextures(1, &texture_data->texture_id);
    if (texture_data->texture_id != 0U)
    {
        glBindTexture(
            GL_TEXTURE_2D,
            texture_data->texture_id);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_MIN_FILTER,
            descriptor->min_filter == HENKA_TEXTURE_FILTER_NEAREST ?
                GL_NEAREST :
                descriptor->min_filter == HENKA_TEXTURE_FILTER_LINEAR ?
                GL_LINEAR : GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_MAG_FILTER,
            descriptor->mag_filter == HENKA_TEXTURE_FILTER_NEAREST ?
                GL_NEAREST : GL_LINEAR);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_WRAP_S,
            descriptor->wrap_u == HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE ?
                GL_CLAMP_TO_EDGE :
                descriptor->wrap_u == HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ?
                GL_MIRRORED_REPEAT : GL_REPEAT);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_WRAP_T,
            descriptor->wrap_v == HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE ?
                GL_CLAMP_TO_EDGE :
                descriptor->wrap_v == HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ?
                GL_MIRRORED_REPEAT : GL_REPEAT);
        henka_opengl_apply_texture_anisotropy(descriptor);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(
            GL_TEXTURE_2D,
            0,
            internal_format,
            width,
            height,
            0,
            GL_RGBA,
            pixel_type,
            pixels);
        if (descriptor->generate_mipmaps)
        {
            g_gl.GenerateMipmap(GL_TEXTURE_2D);
        }
    }

    operation_result = henka_opengl_collect_texture_errors(
        "texture allocation and upload");
    if (texture_data->texture_id == 0U &&
        operation_result == HENKA_SUCCESS)
    {
        HENKA_LOG_ERROR(
            "OpenGL returned texture identifier zero");
        operation_result = HENKA_ERROR_RENDERER;
    }

    if (operation_result != HENKA_SUCCESS &&
        texture_data->texture_id != 0U)
    {
        glBindTexture(GL_TEXTURE_2D, 0U);
        glDeleteTextures(
            1,
            &texture_data->texture_id);
        texture_data->texture_id = 0U;
        (void)henka_opengl_collect_texture_errors(
            "failed texture cleanup");
    }

    restore_result = henka_opengl_restore_texture_binding(
        previous_active_texture,
        previous_texture_binding,
        previous_unpack_alignment,
        previous_unpack_buffer,previous_unpack_fields);
    if (operation_result == HENKA_SUCCESS &&
        restore_result != HENKA_SUCCESS)
    {
        operation_result = restore_result;
        g_gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0U);
        if (texture_data->texture_id != 0U)
        {
            glDeleteTextures(
                1,
                &texture_data->texture_id);
            texture_data->texture_id = 0U;
        }
        g_gl.ActiveTexture(
            (GLenum)previous_active_texture);
    }

    context_result = henka_opengl_end_texture_context(
        state,
        &context_guard,
        "texture creation");
    if (operation_result == HENKA_SUCCESS &&
        context_result != HENKA_SUCCESS)
    {
        operation_result = context_result;
        if (SDL_GL_MakeCurrent(
                state->window,
                state->gl_context))
        {
            if (texture_data->texture_id != 0U)
            {
                glDeleteTextures(
                    1,
                    &texture_data->texture_id);
                texture_data->texture_id = 0U;
            }
        }
    }

    if (operation_result != HENKA_SUCCESS)
    {
        henka_free(texture_data);
        henka_free(texture);
        return operation_result;
    }

    texture->renderer = renderer;
    texture->backend_data = texture_data;
    texture->owns_backend = true;
    texture->width = width;
    texture->height = height;
    texture->descriptor = *descriptor;
    texture->source_class = source_class;
    texture->alpha_mode = HENKA_TEXTURE_ALPHA_OPAQUE;
    texture->last_failure = HENKA_TEXTURE_FAILURE_NONE;
    texture->content_revision = 1U;
    texture->gpu_compressed = false;
    texture->gpu_format = source_class == HENKA_TEXTURE_SOURCE_CLASS_HDR ?
        HENKA_TEXTURE_GPU_FORMAT_RGBA16F : HENKA_TEXTURE_GPU_FORMAT_RGBA8;
    texture->resident_gpu_bytes = logical_texture_bytes;
    texture->resident_mip_count = 1U;
    texture->mip_count = 1U;
    if (descriptor->generate_mipmaps)
    {
        int mip_width = width;
        int mip_height = height;
        while (mip_width > 1 || mip_height > 1)
        {
            mip_width = mip_width > 1 ? mip_width / 2 : 1;
            mip_height = mip_height > 1 ? mip_height / 2 : 1;
            if (texture->mip_count < UINT32_MAX)
                ++texture->mip_count;
        }
        texture->resident_mip_count = texture->mip_count;
    }
    texture_data->tracked_gpu_bytes = logical_texture_bytes;
    {
        henka_opengl_renderer_state* memory_state =
            (henka_opengl_renderer_state*)renderer->backend_state;
        if (memory_state != NULL)
        {
            henka_opengl_memory_add_category(
                memory_state,
                &memory_state->tracked_texture_bytes,
                texture_data->tracked_gpu_bytes);
            if (memory_state->tracked_texture_count < UINT32_MAX)
            {
                ++memory_state->tracked_texture_count;
            }
        }
    }

    *out_texture = texture;
    return HENKA_SUCCESS;
}

#if !defined(HENKA_WITH_KTX2_TRANSCODER)
/* The source is caller-owned for the synchronous invocation. Validate every
 * supplied RGBA mip before publishing anything, then borrow those exact
 * bytes into the same GPU upload transaction as the transcoder path. */
static henka_result henka_opengl_prepare_native_ktx2(const unsigned char* data,
    size_t data_size,const henka_texture_descriptor* descriptor,
    uint32_t max_resident_mips,henka_ktx2_upload* upload)
{
    henka_ktx2_header header;
    uint32_t width,height,max_levels=1U;
    size_t total=0U;
    if (max_resident_mips!=0U || !henka_ktx2_preflight(data,data_size,&header) ||
        !header.levels || header.supercompression!=0U ||
        (header.vk_format!=37U && header.vk_format!=43U) ||
        ((header.vk_format==43U)!=(descriptor->color_space==HENKA_TEXTURE_COLOR_SPACE_SRGB)))
        return HENKA_ERROR_ASSET_SOURCE;
    for (width=header.width,height=header.height;width>1U||height>1U;
        width=width>1U?width/2U:1U,height=height>1U?height/2U:1U) ++max_levels;
    if (header.levels>max_levels) return HENKA_ERROR_ASSET_SOURCE;
    width=header.width;height=header.height;
    for (uint32_t i=0U;i<header.levels;++i)
    {
        henka_ktx2_level_record level;
        size_t expected;
        if (!henka_ktx2_read_level(data,data_size,i,&level) ||
            !henka_checked_rgba8_size((int)width,(int)height,&expected) ||
            level.length!=(uint64_t)expected || level.uncompressed_length!=(uint64_t)expected ||
            !henka_checked_size_add(total,expected,&total) || total>HENKA_MAX_TEXTURE_DECODED_BYTES)
            return HENKA_ERROR_ASSET_SOURCE;
        upload->levels[i]=(henka_ktx2_upload_level){(size_t)level.offset,expected,(int)width,(int)height};
        width=width>1U?width/2U:1U;height=height>1U?height/2U:1U;
    }
    upload->borrowed_data=data;
    upload->data_size=total;
    upload->width=(int)header.width;upload->height=(int)header.height;
    upload->level_count=header.levels;upload->total_level_count=header.levels;
    upload->is_srgb=header.vk_format==43U;
    upload->format=HENKA_KTX2_GPU_FORMAT_RGBA8;
    return HENKA_SUCCESS;
}
static void henka_ktx2_upload_dispose(henka_ktx2_upload* upload)
{
    memset(upload,0,sizeof(*upload)); /* native source remains caller-owned */
}
#endif

henka_result henka_opengl_renderer_create_texture_from_ktx2_memory_with_mip_limit(
    struct henka_renderer* renderer,
    const unsigned char* data,
    size_t data_size,
    const henka_texture_descriptor* descriptor,
    uint32_t max_resident_mips,
    struct henka_texture** out_texture)
{
    henka_opengl_texture_context_guard context_guard;
    henka_ktx2_upload upload;
    henka_opengl_renderer_state* state;
    henka_opengl_texture_data* texture_data = NULL;
    henka_texture* texture = NULL;
    henka_result operation_result;
    henka_result context_result;
    henka_result restore_result;
    GLint previous_active_texture = GL_TEXTURE0;
    GLint previous_texture_binding = 0;
    GLint previous_unpack_alignment = 4;
    GLint previous_unpack_buffer = 0;
    GLint previous_unpack_fields[HENKA_TEXTURE_UNPACK_FIELD_COUNT]={0};
    uint32_t level;
    GLenum internal_format;
    uint64_t logical_texture_bytes;

    memset(&upload, 0, sizeof(upload));
    if (out_texture != NULL)
        *out_texture = NULL;
    if (renderer == NULL || renderer->backend_state == NULL || data == NULL ||
        data_size == 0U || descriptor == NULL || out_texture == NULL ||
        henka_texture_descriptor_validate(descriptor) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;

    state = (henka_opengl_renderer_state*)renderer->backend_state;
    operation_result = henka_opengl_begin_texture_context(
        state, &context_guard, "KTX2 texture creation");
    if (operation_result != HENKA_SUCCESS)
        return operation_result;
#if defined(HENKA_WITH_KTX2_TRANSCODER)
    operation_result = henka_ktx2_prepare_upload_with_mip_limit(
        data,
        data_size,
        descriptor->usage,
        descriptor->color_space,
        henka_opengl_ktx2_capabilities(),
        max_resident_mips,
        &upload);
#else
    operation_result = henka_opengl_prepare_native_ktx2(data,data_size,descriptor,max_resident_mips,&upload);
#endif
    if (operation_result != HENKA_SUCCESS)
    {
        context_result = henka_opengl_end_texture_context(
            state, &context_guard, "failed KTX2 preparation");
        return context_result != HENKA_SUCCESS ? context_result : operation_result;
    }
    logical_texture_bytes = (uint64_t)upload.data_size;
    internal_format = upload.compressed ?
        henka_opengl_ktx2_internal_format(upload.format, upload.is_srgb) :
        (upload.is_srgb ? GL_SRGB8_ALPHA8 : GL_RGBA8);
    if (internal_format == 0U)
    {
        henka_ktx2_upload_dispose(&upload);
        context_result = henka_opengl_end_texture_context(
            state, &context_guard, "unsupported KTX2 format");
        return context_result != HENKA_SUCCESS ? context_result : HENKA_ERROR_ASSET_SOURCE;
    }

    henka_opengl_discard_prior_texture_errors("KTX2 texture creation");
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previous_active_texture);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &previous_texture_binding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT, &previous_unpack_alignment);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, &previous_unpack_buffer);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0U);
    henka_opengl_capture_tight_unpack(previous_unpack_fields);
    operation_result = henka_opengl_collect_texture_errors("KTX2 texture state capture");
    if (operation_result == HENKA_SUCCESS)
    {
        texture = henka_calloc(1U, sizeof(*texture));
        texture_data = henka_calloc(1U, sizeof(*texture_data));
        if (texture == NULL || texture_data == NULL)
            operation_result = HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (operation_result == HENKA_SUCCESS)
    {
        glGenTextures(1, &texture_data->texture_id);
        if (texture_data->texture_id == 0U)
            operation_result = HENKA_ERROR_RENDERER;
    }
    if (operation_result == HENKA_SUCCESS)
    {
        glBindTexture(GL_TEXTURE_2D, texture_data->texture_id);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_MIN_FILTER,
            upload.level_count <= 1U ?
                (descriptor->min_filter == HENKA_TEXTURE_FILTER_NEAREST ? GL_NEAREST : GL_LINEAR) :
                (descriptor->min_filter == HENKA_TEXTURE_FILTER_NEAREST ? GL_NEAREST :
                    descriptor->min_filter == HENKA_TEXTURE_FILTER_LINEAR ? GL_LINEAR :
                    GL_LINEAR_MIPMAP_LINEAR));
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, (GLint)upload.level_count - 1);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_MAG_FILTER,
            descriptor->mag_filter == HENKA_TEXTURE_FILTER_NEAREST ? GL_NEAREST : GL_LINEAR);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_WRAP_S,
            descriptor->wrap_u == HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE ? GL_CLAMP_TO_EDGE :
                descriptor->wrap_u == HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ? GL_MIRRORED_REPEAT : GL_REPEAT);
        glTexParameteri(
            GL_TEXTURE_2D,
            GL_TEXTURE_WRAP_T,
            descriptor->wrap_v == HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE ? GL_CLAMP_TO_EDGE :
                descriptor->wrap_v == HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ? GL_MIRRORED_REPEAT : GL_REPEAT);
        henka_opengl_apply_texture_anisotropy(descriptor);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (level = 0U; level < upload.level_count; ++level)
        {
            const henka_ktx2_upload_level* upload_level = &upload.levels[level];
            const unsigned char* level_data = (upload.borrowed_data ? upload.borrowed_data : upload.data) + upload_level->offset;
            if (upload.compressed)
            {
                g_gl.CompressedTexImage2D(
                    GL_TEXTURE_2D,
                    (GLint)level,
                    internal_format,
                    upload_level->width,
                    upload_level->height,
                    0,
                    (GLsizei)upload_level->size,
                    level_data);
            }
            else
            {
                glTexImage2D(
                    GL_TEXTURE_2D,
                    (GLint)level,
                    (GLint)internal_format,
                    upload_level->width,
                    upload_level->height,
                    0,
                    GL_RGBA,
                    GL_UNSIGNED_BYTE,
                    level_data);
            }
        }
        operation_result = henka_opengl_collect_texture_errors(
            "KTX2 texture upload");
    }
    restore_result = henka_opengl_restore_texture_binding(
        previous_active_texture,
        previous_texture_binding,
        previous_unpack_alignment,
        previous_unpack_buffer,previous_unpack_fields);
    if (operation_result == HENKA_SUCCESS && restore_result != HENKA_SUCCESS)
        operation_result = restore_result;
    if (operation_result != HENKA_SUCCESS && texture_data != NULL && texture_data->texture_id != 0U)
    {
        g_gl.ActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, 0U);
        glDeleteTextures(1, &texture_data->texture_id);
        texture_data->texture_id = 0U;
        (void)henka_opengl_collect_texture_errors("failed KTX2 texture cleanup");
    }
    context_result = henka_opengl_end_texture_context(
        state, &context_guard, "KTX2 texture creation");
    if (operation_result == HENKA_SUCCESS && context_result != HENKA_SUCCESS)
    {
        operation_result = context_result;
        if (SDL_GL_MakeCurrent(state->window, state->gl_context) &&
            texture_data != NULL && texture_data->texture_id != 0U)
        {
            glDeleteTextures(1, &texture_data->texture_id);
            texture_data->texture_id = 0U;
        }
    }
    if (operation_result != HENKA_SUCCESS)
    {
        henka_free(texture_data);
        henka_free(texture);
        henka_ktx2_upload_dispose(&upload);
        return operation_result;
    }

    texture->renderer = renderer;
    texture->backend_data = texture_data;
    texture->owns_backend = true;
    texture->width = upload.width;
    texture->height = upload.height;
    texture->descriptor = *descriptor;
    texture->source_class = HENKA_TEXTURE_SOURCE_CLASS_LDR_8_BIT;
    texture->alpha_mode = HENKA_TEXTURE_ALPHA_OPAQUE;
    texture->last_failure = HENKA_TEXTURE_FAILURE_NONE;
    texture->content_revision = 1U;
    texture->source_byte_size = data_size;
    texture->original_channel_count = 4;
    texture->gpu_compressed = upload.compressed;
    texture->gpu_format = upload.format == HENKA_KTX2_GPU_FORMAT_BC1_RGBA ?
        HENKA_TEXTURE_GPU_FORMAT_BC1_RGBA :
        (henka_texture_gpu_format)upload.format + 1;
    texture->resident_gpu_bytes = logical_texture_bytes;
    texture->resident_mip_count = upload.level_count;
    texture->mip_count = upload.total_level_count;
    texture_data->tracked_gpu_bytes = logical_texture_bytes;
    henka_opengl_memory_add_category(
        state, &state->tracked_texture_bytes, texture_data->tracked_gpu_bytes);
    if (state->tracked_texture_count < UINT32_MAX)
        ++state->tracked_texture_count;
    *out_texture = texture;
    henka_ktx2_upload_dispose(&upload);
    return HENKA_SUCCESS;
}

henka_result henka_opengl_renderer_create_texture_from_ktx2_memory(
    struct henka_renderer* renderer,
    const unsigned char* data,
    size_t data_size,
    const henka_texture_descriptor* descriptor,
    struct henka_texture** out_texture)
{
    return henka_opengl_renderer_create_texture_from_ktx2_memory_with_mip_limit(
        renderer,
        data,
        data_size,
        descriptor,
        0U,
        out_texture);
}

henka_result henka_opengl_renderer_update_rgba8_back_buffer(
    struct henka_texture* texture,const unsigned char* pixels)
{
    henka_opengl_renderer_state* state=texture->renderer->backend_state;
    const henka_opengl_texture_data* data=texture->backend_data;
    if(!data->texture_id)return HENKA_ERROR_INVALID_STATE;
    henka_opengl_texture_context_guard guard;
    henka_result result=henka_opengl_begin_texture_context(state,&guard,"RGBA8 frame upload");
    if(result!=HENKA_SUCCESS)return result;
    henka_opengl_discard_prior_texture_errors("RGBA8 frame upload");
    GLint active=GL_TEXTURE0,binding=0,alignment=4,buffer=0;
    GLint unpack[HENKA_TEXTURE_UNPACK_FIELD_COUNT]={0};
    glGetIntegerv(GL_ACTIVE_TEXTURE,&active);
    g_gl.ActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D,&binding);
    glGetIntegerv(GL_UNPACK_ALIGNMENT,&alignment);
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING,&buffer);
    g_gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER,0U);
    henka_opengl_capture_tight_unpack(unpack);
    result=henka_opengl_collect_texture_errors("RGBA8 frame state capture");
    if(result==HENKA_SUCCESS)
    {
        glBindTexture(GL_TEXTURE_2D,data->texture_id);
        glPixelStorei(GL_UNPACK_ALIGNMENT,1);
        result=henka_opengl_collect_texture_errors("RGBA8 frame back-buffer binding");
        if(result==HENKA_SUCCESS)
        {
            glTexSubImage2D(GL_TEXTURE_2D,0,0,0,texture->width,texture->height,
                GL_RGBA,GL_UNSIGNED_BYTE,pixels);
            result=henka_opengl_collect_texture_errors("RGBA8 frame upload");
        }
    }
    const henka_result restore=henka_opengl_restore_texture_binding(active,binding,alignment,buffer,unpack);
    const henka_result context=henka_opengl_end_texture_context(state,&guard,"RGBA8 frame upload");
    if(context!=HENKA_SUCCESS)return context;
    return result==HENKA_SUCCESS?restore:result;
}

void henka_opengl_renderer_destroy_texture(
    struct henka_texture* texture)
{
    henka_opengl_texture_context_guard context_guard;
    henka_result context_result;
    henka_opengl_texture_data* texture_data;
    henka_opengl_renderer_state* state;
    henka_result result;

    if (texture == NULL)
    {
        return;
    }

    texture_data =
        (henka_opengl_texture_data*)texture->backend_data;
    if (texture->owns_backend &&
        texture_data != NULL &&
        texture->renderer != NULL &&
        texture->renderer->backend_state != NULL)
    {
        state = (henka_opengl_renderer_state*)
            texture->renderer->backend_state;
        henka_opengl_memory_remove_category(
            state,
            &state->tracked_texture_bytes,
            texture_data->tracked_gpu_bytes);
        if (state->tracked_texture_count > 0U)
        {
            --state->tracked_texture_count;
        }
        result = henka_opengl_begin_texture_context(
            state,
            &context_guard,
            "texture destruction");
        if (result == HENKA_SUCCESS)
        {
            henka_opengl_discard_prior_texture_errors(
                "texture destruction");
            glDeleteTextures(
                1,
                &texture_data->texture_id);
            (void)henka_opengl_collect_texture_errors(
                "texture destruction");
            context_result =
                henka_opengl_end_texture_context(
                    state,
                    &context_guard,
                    "texture destruction");
            if (context_result != HENKA_SUCCESS)
            {
                HENKA_LOG_ERROR(
                    "the previous OpenGL context could not be restored after texture destruction");
            }
        }
        else
        {
            HENKA_LOG_ERROR(
                "texture backend could not be deleted because the main context was unavailable");
        }
    }

    if (texture->owns_backend)
    {
        henka_free(texture_data);
    }
    texture->backend_data = NULL;
    texture->owns_backend = false;
    henka_free(texture);
}

#include "renderer_sprite2d.inc"
