#include "capture_options.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

bool sandbox3d_parse_terrain_capture_view(
    const char* value,
    sandbox3d_terrain_capture_view* out_view)
{
    if (value == NULL || out_view == NULL)
    {
        return false;
    }
    if (strcmp(value, "wide") == 0)
    {
        *out_view = SANDBOX3D_TERRAIN_CAPTURE_VIEW_WIDE;
        return true;
    }
    if (strcmp(value, "corner") == 0)
    {
        *out_view = SANDBOX3D_TERRAIN_CAPTURE_VIEW_CORNER;
        return true;
    }
    if (strcmp(value, "close") == 0)
    {
        *out_view = SANDBOX3D_TERRAIN_CAPTURE_VIEW_CLOSE;
        return true;
    }
    return false;
}

bool sandbox3d_parse_physics_capture_view(
    const char* value,
    sandbox3d_physics_capture_view* out_view)
{
    if (value == NULL || out_view == NULL)
    {
        return false;
    }
    if (strcmp(value, "wide") == 0)
    {
        *out_view = SANDBOX3D_PHYSICS_CAPTURE_VIEW_WIDE;
        return true;
    }
    if (strcmp(value, "close") == 0)
    {
        *out_view = SANDBOX3D_PHYSICS_CAPTURE_VIEW_CLOSE;
        return true;
    }
    return false;
}

bool sandbox3d_parse_showcase_capture_view(
    const char* value,
    sandbox3d_showcase_capture_view* out_view)
{
    if (value == NULL || out_view == NULL)
    {
        return false;
    }
    if (strcmp(value, "wide") == 0)
    {
        *out_view = SANDBOX3D_SHOWCASE_CAPTURE_VIEW_WIDE;
        return true;
    }
    if (strcmp(value, "front") == 0)
    {
        *out_view = SANDBOX3D_SHOWCASE_CAPTURE_VIEW_FRONT;
        return true;
    }
    if (strcmp(value, "three-quarter") == 0)
    {
        *out_view = SANDBOX3D_SHOWCASE_CAPTURE_VIEW_THREE_QUARTER;
        return true;
    }
    if (strcmp(value, "profile") == 0)
    {
        *out_view = SANDBOX3D_SHOWCASE_CAPTURE_VIEW_PROFILE;
        return true;
    }
    return false;
}

bool sandbox3d_parse_realism_reference_capture_view(
    const char* value,
    sandbox3d_realism_reference_capture_view* out_view)
{
    if (value == NULL || out_view == NULL)
    {
        return false;
    }
    if (strcmp(value, "wide") == 0)
    {
        *out_view = SANDBOX3D_REALISM_REFERENCE_CAPTURE_VIEW_WIDE;
        return true;
    }
    if (strcmp(value, "close") == 0)
    {
        *out_view = SANDBOX3D_REALISM_REFERENCE_CAPTURE_VIEW_CLOSE;
        return true;
    }
    return false;
}

bool sandbox3d_parse_realism_reference_kind(
    const char* value,
    sandbox3d_realism_reference_kind* out_kind)
{
    if (value == NULL || out_kind == NULL)
    {
        return false;
    }
    if (strcmp(value, "lighting") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_LIGHTING;
        return true;
    }
    if (strcmp(value, "hdr") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_HDR;
        return true;
    }
    if (strcmp(value, "sss") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_SSS;
        return true;
    }
    if (strcmp(value, "ssgi") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_SSGI;
        return true;
    }
    if (strcmp(value, "ssgi_motion") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_SSGI_MOTION;
        return true;
    }
    if (strcmp(value, "ssgi_performance") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_SSGI_PERFORMANCE;
        return true;
    }
    if (strcmp(value, "normal_map") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_NORMAL_MAP;
        return true;
    }
    if (strcmp(value, "color_space") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_COLOR_SPACE;
        return true;
    }
    if (strcmp(value, "energy") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_ENERGY;
        return true;
    }
    if (strcmp(value, "ibl") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL;
        return true;
    }
    if (strcmp(value, "ibl_normal") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR;
        return true;
    }
    if (strcmp(value, "ibl_diffuse") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY;
        return true;
    }
    if (strcmp(value, "ibl_specular") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY;
        return true;
    }
    if (strcmp(value, "ibl_simple") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT;
        return true;
    }
    if (strcmp(value, "ibl_empty") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT;
        return true;
    }
    if (strcmp(value, "ibl_rotation") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ROTATION;
        return true;
    }
    if (strcmp(value, "ibl_mip") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP;
        return true;
    }
    if (strcmp(value, "ibl_ordinary_mip") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP;
        return true;
    }
    if (strcmp(value, "scene_probe") == 0)
    {
        *out_kind = SANDBOX3D_REALISM_REFERENCE_KIND_SCENE_PROBE;
        return true;
    }
    return false;
}

bool sandbox3d_is_ibl_reference_kind(
    sandbox3d_realism_reference_kind kind)
{
    return kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ROTATION ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP ||
        kind == SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP;
}

henka_ibl_diagnostic_mode sandbox3d_get_ibl_diagnostic_mode(
    sandbox3d_realism_reference_kind kind)
{
    switch (kind)
    {
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR:
            return HENKA_IBL_DIAGNOSTIC_NORMAL_COLOR;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY:
            return HENKA_IBL_DIAGNOSTIC_DIFFUSE_ONLY;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY:
            return HENKA_IBL_DIAGNOSTIC_SPECULAR_ONLY;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT:
            return HENKA_IBL_DIAGNOSTIC_SIMPLE_ENVIRONMENT;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT:
            return HENKA_IBL_DIAGNOSTIC_EMPTY_ENVIRONMENT;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP:
            return HENKA_IBL_DIAGNOSTIC_SPECULAR_ONLY;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP:
            return HENKA_IBL_DIAGNOSTIC_NONE;
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL:
        default:
            return HENKA_IBL_DIAGNOSTIC_NONE;
    }
}

const char* sandbox3d_ibl_diagnostic_label(
    sandbox3d_realism_reference_kind kind)
{
    switch (kind)
    {
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_NORMAL_COLOR:
            return "normal_color";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_DIFFUSE_ONLY:
            return "diffuse_only";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SPECULAR_ONLY:
            return "specular_only";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_SIMPLE_ENVIRONMENT:
            return "simple_environment";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_EMPTY_ENVIRONMENT:
            return "empty_environment";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ROTATION:
            return "environment_rotation";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_MIP:
            return "forced_prefilter_mip";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL_ORDINARY_MIP:
            return "none";
        case SANDBOX3D_REALISM_REFERENCE_KIND_IBL:
        default:
            return "none";
    }
}

bool sandbox3d_parse_sss_reference_variant(
    const char* value,
    sandbox3d_sss_reference_variant* out_variant)
{
    if (value == NULL || out_variant == NULL)
    {
        return false;
    }
    if (strcmp(value, "opaque") == 0)
    {
        *out_variant = SANDBOX3D_SSS_REFERENCE_VARIANT_OPAQUE;
        return true;
    }
    if (strcmp(value, "thin") == 0)
    {
        *out_variant = SANDBOX3D_SSS_REFERENCE_VARIANT_THIN;
        return true;
    }
    if (strcmp(value, "thick") == 0)
    {
        *out_variant = SANDBOX3D_SSS_REFERENCE_VARIANT_THICK;
        return true;
    }
    return false;
}

const char* sandbox3d_sss_reference_variant_name(
    sandbox3d_sss_reference_variant variant)
{
    switch (variant)
    {
        case SANDBOX3D_SSS_REFERENCE_VARIANT_OPAQUE: return "opaque";
        case SANDBOX3D_SSS_REFERENCE_VARIANT_THIN: return "thin";
        case SANDBOX3D_SSS_REFERENCE_VARIANT_THICK: return "thick";
        default: return "invalid";
    }
}

bool sandbox3d_parse_capture_exposure(
    const char* value,
    float* out_exposure)
{
    char* end = NULL;
    float exposure;

    if (value == NULL || out_exposure == NULL || value[0] == '\0')
    {
        return false;
    }
    exposure = strtof(value, &end);
    if (end == value || end == NULL || *end != '\0' ||
        !isfinite(exposure) || exposure < -16.0f || exposure > 16.0f)
    {
        return false;
    }
    *out_exposure = exposure;
    return true;
}
