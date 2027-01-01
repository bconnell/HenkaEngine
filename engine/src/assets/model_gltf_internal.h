#ifndef HENKA_MODEL_GLTF_INTERNAL_H
#define HENKA_MODEL_GLTF_INTERNAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <henka/scene.h>

/* glTF 2.0 material defaults differ from native authoring defaults.
 * Both an omitted PBR field and an omitted material use these values.
 * Non-emissive materials retain zero emissive color, independent of the
 * extension's default unit multiplier. */
static inline henka_material henka_gltf_material_default(void)
{
    henka_material material = henka_material_default();
    material.metallic = 1.0f;
    material.roughness = 1.0f;
    material.emissive_strength = 1.0f;
    return material;
}

/* glTF index accessor components are unsigned little-endian integers.
 * Never round them through a floating-point attribute representation. */
static inline bool henka_gltf_decode_index(
    const unsigned char* bytes,
    size_t byte_count,
    int component_type,
    size_t position_count,
    size_t* out_index)
{
    uint32_t value;
    if (bytes == NULL || out_index == NULL) return false;
    switch (component_type)
    {
        case 5121:
            if (byte_count < 1U) return false;
            value = bytes[0];
            break;
        case 5123:
            if (byte_count < 2U) return false;
            value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U);
            break;
        case 5125:
            if (byte_count < 4U) return false;
            value = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8U) |
                ((uint32_t)bytes[2] << 16U) | ((uint32_t)bytes[3] << 24U);
            break;
        default:
            return false;
    }
    if ((uintmax_t)value >= (uintmax_t)position_count) return false;
    *out_index = (size_t)value;
    return true;
}

#endif
