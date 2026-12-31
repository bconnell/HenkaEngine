#ifndef HENKA_SCATTER_PLUME_RENDER_H
#define HENKA_SCATTER_PLUME_RENDER_H
#include "plume_stream.h"
#include <henka/engine.h>
#include <henka/scene.h>
#include <henka/shader.h>

/* Optical inputs are authored estimates, not inferred material properties.
 * The renderer owns only transient world-space presentation geometry. */
typedef struct plume_render_desc {
    size_t kernel_resolution;
    double droplet_radius_m,extinction_efficiency,liquid_density_kg_m3;
    double parcel_radius_scale,eddy_diffusivity_m2_s;
    float scattering_albedo;
} plume_render_desc;
typedef struct plume_render plume_render;
henka_result plume_render_create(henka_engine*,henka_scene*,henka_shader* shared_material_shader,
    const plume_render_desc*,size_t parcel_capacity,plume_render**);
henka_result plume_render_publish(plume_render*,const plume_stream*,const henka_camera*);
/* Detach the entity before releasing its GPU meshes/texture. If a live
 * scene rejects retirement, ownership stays with the caller. Only after
 * that scene has actually been retired may the second release path run. */
henka_result plume_render_destroy(plume_render**);
void plume_render_destroy_after_scene_retired(plume_render**);
#endif
