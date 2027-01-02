#ifndef SANDBOX3D_NATIVE_AUTHORING_PROJECT_H
#define SANDBOX3D_NATIVE_AUTHORING_PROJECT_H

#include "object_authoring_tools.h"
#include "object_details_tools.h"

float sandbox3d_material_editor_clamp(float value, float minimum, float maximum);
bool sandbox3d_file_exists(const char* path);
bool sandbox3d_native_runtime_texture_exists(const henka_asset_manager* assets, const char* identity);
henka_result sandbox3d_ensure_native_detail_texture(
    henka_engine* engine, const char* identity, henka_texture** out_texture);
henka_result sandbox3d_ensure_native_surface_texture(
    henka_engine* engine, const char* identity, henka_texture** out_texture);

/* Decode into a detached instance; never change the seed or live scene. */
/* Glass-only typed v4 sidecar embeds separate canonical base and effective
 * material maps to preserve native definition identity across cold reopen. */
henka_result sandbox3d_encode_thin_glass_project_material(
    henka_asset_manager* assets, const henka_material_instance* instance,
    henka_settings* settings);
henka_result sandbox3d_decode_native_authoring_material(
    henka_engine* engine, const henka_material_instance* seed, const char* project_path,
    henka_material_instance* out_instance, bool* out_present);

/* Startup owner: reserve binding, stage saved default material, then call the
 * canonical rooted project transaction exactly once. A successful material
 * commit returns its binding; source-only projects return NULL. Failure
 * preserves geometry/default material and publishes no replacement binding. */
henka_result sandbox3d_restore_native_authoring_project(
    henka_engine* engine, henka_scene* scene, henka_entity entity,
    sandbox3d_authoring_object* object, const char* project_path,
    sandbox3d_material_editor_binding* bindings, size_t binding_count,
    sandbox3d_material_editor_binding** out_binding);

#endif
