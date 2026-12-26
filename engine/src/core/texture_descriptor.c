#include <henka/texture.h>

#include <math.h>

henka_texture_descriptor henka_texture_descriptor_default_color(void)
{
    return (henka_texture_descriptor){
        HENKA_TEXTURE_COLOR_SPACE_SRGB,
        HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR,
        HENKA_TEXTURE_FILTER_LINEAR,
        HENKA_TEXTURE_WRAP_REPEAT,
        HENKA_TEXTURE_WRAP_REPEAT,
        true,
        false,
        HENKA_TEXTURE_USAGE_COLOR,
        0.0f};
}

henka_texture_descriptor henka_texture_descriptor_default_data(void)
{
    return (henka_texture_descriptor){
        HENKA_TEXTURE_COLOR_SPACE_LINEAR,
        HENKA_TEXTURE_FILTER_LINEAR,
        HENKA_TEXTURE_FILTER_LINEAR,
        HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE,
        HENKA_TEXTURE_WRAP_CLAMP_TO_EDGE,
        false,
        false,
        HENKA_TEXTURE_USAGE_GENERIC_DATA,
        0.0f};
}

henka_texture_descriptor henka_texture_descriptor_default_normal(void)
{
    henka_texture_descriptor descriptor = henka_texture_descriptor_default_color();

    descriptor.color_space = HENKA_TEXTURE_COLOR_SPACE_LINEAR;
    descriptor.usage = HENKA_TEXTURE_USAGE_NORMAL;
    return descriptor;
}

henka_result henka_texture_descriptor_validate(
    const henka_texture_descriptor* descriptor)
{
    if (descriptor == NULL ||
        (unsigned int)descriptor->color_space > HENKA_TEXTURE_COLOR_SPACE_LINEAR ||
        (unsigned int)descriptor->min_filter > HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR ||
        (unsigned int)descriptor->mag_filter > HENKA_TEXTURE_FILTER_LINEAR ||
        (unsigned int)descriptor->wrap_u > HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ||
        (unsigned int)descriptor->wrap_v > HENKA_TEXTURE_WRAP_MIRRORED_REPEAT ||
        (unsigned int)descriptor->usage > HENKA_TEXTURE_USAGE_UI ||
        !isfinite(descriptor->anisotropy) ||
        descriptor->anisotropy < 0.0f ||
        (descriptor->min_filter == HENKA_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR &&
            !descriptor->generate_mipmaps) ||
        ((descriptor->usage == HENKA_TEXTURE_USAGE_NORMAL ||
            descriptor->usage == HENKA_TEXTURE_USAGE_METALLIC_ROUGHNESS ||
            descriptor->usage == HENKA_TEXTURE_USAGE_OCCLUSION ||
            descriptor->usage == HENKA_TEXTURE_USAGE_GENERIC_DATA) &&
            descriptor->color_space != HENKA_TEXTURE_COLOR_SPACE_LINEAR) ||
        (descriptor->usage == HENKA_TEXTURE_USAGE_UI &&
            descriptor->color_space != HENKA_TEXTURE_COLOR_SPACE_SRGB))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    return HENKA_SUCCESS;
}

henka_result henka_texture_descriptor_normalize(
    const henka_texture_descriptor* descriptor,
    henka_texture_descriptor* out_descriptor)
{
    if (!out_descriptor || henka_texture_descriptor_validate(descriptor)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_texture_descriptor candidate=*descriptor;
    if (candidate.anisotropy==0.0f) candidate.anisotropy=0.0f;
    else
    {
        if (candidate.anisotropy>16.0f) candidate.anisotropy=16.0f;
        const unsigned int units=(unsigned int)floorf(candidate.anisotropy*1000.0f+0.5f);
        candidate.anisotropy=(float)units/1000.0f;
    }
    *out_descriptor=candidate;
    return HENKA_SUCCESS;
}

bool henka_texture_descriptor_equal(
    const henka_texture_descriptor* left,
    const henka_texture_descriptor* right)
{
    return left != NULL && right != NULL &&
        left->color_space == right->color_space &&
        left->min_filter == right->min_filter &&
        left->mag_filter == right->mag_filter &&
        left->wrap_u == right->wrap_u &&
        left->wrap_v == right->wrap_v &&
        left->generate_mipmaps == right->generate_mipmaps &&
        left->vertical_flip == right->vertical_flip &&
        left->usage == right->usage &&
        left->anisotropy == right->anisotropy;
}
