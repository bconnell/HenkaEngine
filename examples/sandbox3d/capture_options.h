#ifndef SANDBOX3D_CAPTURE_OPTIONS_H
#define SANDBOX3D_CAPTURE_OPTIONS_H

#include <henka/engine.h>

/* Command-line capture selection and reference classification. No editor state or rendering side effects. */
typedef enum sandbox3d_terrain_capture_view
{
    SANDBOX3D_TERRAIN_CAPTURE_VIEW_WIDE = 0,
    SANDBOX3D_TERRAIN_CAPTURE_VIEW_CORNER,
    SANDBOX3D_TERRAIN_CAPTURE_VIEW_CLOSE
} sandbox3d_terrain_capture_view;

typedef enum sandbox3d_physics_capture_view
{
    SANDBOX3D_PHYSICS_CAPTURE_VIEW_WIDE = 0,
    SANDBOX3D_PHYSICS_CAPTURE_VIEW_CLOSE
} sandbox3d_physics_capture_view;

typedef enum sandbox3d_showcase_capture_view
{
    SANDBOX3D_SHOWCASE_CAPTURE_VIEW_WIDE = 0,
    SANDBOX3D_SHOWCASE_CAPTURE_VIEW_FRONT,
    SANDBOX3D_SHOWCASE_CAPTURE_VIEW_THREE_QUARTER,
    SANDBOX3D_SHOWCASE_CAPTURE_VIEW_PROFILE
} sandbox3d_showcase_capture_view;

typedef enum sandbox3d_realism_reference_capture_view
{
    SANDBOX3D_REALISM_REFERENCE_CAPTURE_VIEW_WIDE = 0,
    SANDBOX3D_REALISM_REFERENCE_CAPTURE_VIEW_CLOSE
} sandbox3d_realism_reference_capture_view;

typedef enum sandbox3d_realism_reference_kind
{
    SANDBOX3D_REALISM_REFERENCE_KIND_PBR = 0,
    SANDBOX3D_REALISM_REFERENCE_KIND_LIGHTING,
    SANDBOX3D_REALISM_REFERENCE_KIND_HDR,
    SANDBOX3D_REALISM_REFERENCE_KIND_SSS,
    SANDBOX3D_REALISM_REFERENCE_KIND_SSGI,
    SANDBOX3D_REALISM_REFERENCE_KIND_SSGI_MOTION,
    SANDBOX3D_REALISM_REFERENCE_KIND_SSGI_PERFORMANCE,
    SANDBOX3D_REALISM_REFERENCE_KIND_NORMAL_MAP,
    SANDBOX3D_REALISM_REFERENCE_KIND_COLOR_SPACE,
    SANDBOX3D_REALISM_REFERENCE_KIND_ENERGY,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ROTATION,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP,
    SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP,
    SANDBOX3D_REALISM_REFERENCE_KIND_SCENE_PROBE
} sandbox3d_realism_reference_kind;

typedef enum sandbox3d_sss_reference_variant
{
    SANDBOX3D_SSS_REFERENCE_VARIANT_OPAQUE = 0,
    SANDBOX3D_SSS_REFERENCE_VARIANT_THIN,
    SANDBOX3D_SSS_REFERENCE_VARIANT_THICK
} sandbox3d_sss_reference_variant;

bool sandbox3d_parse_terrain_capture_view(
    const char* value,
    sandbox3d_terrain_capture_view* out_view);
bool sandbox3d_parse_physics_capture_view(
    const char* value,
    sandbox3d_physics_capture_view* out_view);
bool sandbox3d_parse_showcase_capture_view(
    const char* value,
    sandbox3d_showcase_capture_view* out_view);
bool sandbox3d_parse_realism_reference_capture_view(
    const char* value,
    sandbox3d_realism_reference_capture_view* out_view);
bool sandbox3d_parse_realism_reference_kind(
    const char* value,
    sandbox3d_realism_reference_kind* out_kind);
bool sandbox3d_is_ibl_reference_kind(
    sandbox3d_realism_reference_kind kind);
henka_ibl_diagnostic_mode sandbox3d_get_ibl_diagnostic_mode(
    sandbox3d_realism_reference_kind kind);
const char* sandbox3d_ibl_diagnostic_label(
    sandbox3d_realism_reference_kind kind);
bool sandbox3d_parse_sss_reference_variant(
    const char* value,
    sandbox3d_sss_reference_variant* out_variant);
const char* sandbox3d_sss_reference_variant_name(
    sandbox3d_sss_reference_variant variant);
bool sandbox3d_parse_capture_exposure(
    const char* value,
    float* out_exposure);

#endif
