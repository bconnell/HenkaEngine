#ifndef HENKA_CHECKED_H
#define HENKA_CHECKED_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HENKA_MAX_SHADER_SOURCE_BYTES ((size_t)1048576U)
#define HENKA_MAX_TEXTURE_DIMENSION 16384
#define HENKA_MAX_TEXTURE_ENCODED_BYTES ((size_t)67108864U)
#define HENKA_MAX_TEXTURE_DECODED_BYTES ((size_t)268435456U)
/* The existing handle ABI reserves zero and uses 21 slot bits. */
#define HENKA_SCENE_ENTITY_SLOT_BITS 21U
#define HENKA_SCENE_ENTITY_SLOT_CAPACITY ((size_t)((UINT64_C(1) << HENKA_SCENE_ENTITY_SLOT_BITS) - UINT64_C(1)))
#define HENKA_MAX_DEBUG_GRID_HALF_EXTENT 16384
#define HENKA_MAX_CIRCLE_SEGMENTS 65536
#define HENKA_MAX_ASSET_PATH_BYTES ((size_t)4096U)
#define HENKA_MAX_SCENE_TEXT_BYTES ((size_t)1024U)

static inline bool henka_checked_c_string_length(
    const char* value,
    size_t maximum_length,
    size_t* out_length)
{
    size_t length;

    if (value == NULL || out_length == NULL)
    {
        return false;
    }

    for (length = 0U; length <= maximum_length; ++length)
    {
        if (value[length] == '\0')
        {
            *out_length = length;
            return true;
        }
    }

    return false;
}

static inline bool henka_checked_size_add(size_t left, size_t right, size_t* out_value)
{
    if (out_value == NULL || left > SIZE_MAX - right)
    {
        return false;
    }

    *out_value = left + right;
    return true;
}

static inline bool henka_checked_size_multiply(size_t left, size_t right, size_t* out_value)
{
    if (out_value == NULL || (left != 0U && right > SIZE_MAX / left))
    {
        return false;
    }

    *out_value = left * right;
    return true;
}

/* Model counts are serialized as uint32_t. Allocation size remains a separate
 * representability constraint, especially on narrow address spaces. */
static inline size_t henka_checked_u32_element_capacity(size_t element_size)
{
    size_t capacity;
    if (element_size == 0U) return 0U;
    capacity = SIZE_MAX / element_size;
    return capacity < (size_t)UINT32_MAX ? capacity : (size_t)UINT32_MAX;
}

/* OpenGL draw counts are signed integers and buffer sizes are signed
 * pointer-sized values. No project-wide geometry quota is imposed here. */
static inline bool henka_checked_draw_buffer_size(
    size_t count, size_t element_size, size_t* out_bytes)
{
    size_t bytes;
    if (count == 0U || count > (size_t)INT_MAX || element_size == 0U ||
        !henka_checked_size_multiply(count, element_size, &bytes) ||
        bytes > (size_t)PTRDIFF_MAX)
    {
        return false;
    }
    if (out_bytes != NULL) *out_bytes = bytes;
    return true;
}

static inline bool henka_checked_capacity(
    size_t current,
    size_t required,
    size_t initial,
    size_t maximum,
    size_t* out_capacity)
{
    size_t next;

    if (out_capacity == NULL || initial == 0U || initial > maximum ||
        current > maximum || required > maximum)
    {
        return false;
    }

    if (required <= current)
    {
        *out_capacity = current;
        return true;
    }

    next = current == 0U ? initial : current;
    while (next < required)
    {
        if (next > maximum / 2U)
        {
            next = maximum;
        }
        else
        {
            next *= 2U;
        }

        if (next < required && next == maximum)
        {
            return false;
        }
    }

    *out_capacity = next;
    return true;
}

/* SIZE_MAX as representation_maximum means no additional count bound. */
static inline size_t henka_checked_array_maximum(size_t element_size, size_t representation_maximum)
{
    size_t maximum;
    if (element_size == 0U) return 0U;
    maximum = SIZE_MAX / element_size;
    return maximum < representation_maximum ? maximum : representation_maximum;
}

static inline bool henka_checked_array_capacity(
    size_t current, size_t required, size_t initial,
    size_t element_size, size_t representation_maximum,
    size_t* out_capacity)
{
    const size_t maximum = henka_checked_array_maximum(element_size, representation_maximum);
    if (maximum == 0U || initial == 0U) return false;
    return henka_checked_capacity(current, required,
        initial < maximum ? initial : maximum, maximum, out_capacity);
}

static inline bool henka_checked_size_to_int(size_t value, int* out_value)
{
    if (out_value == NULL || value > (size_t)INT_MAX)
    {
        return false;
    }

    *out_value = (int)value;
    return true;
}

static inline bool henka_checked_size_to_u32(size_t value, uint32_t* out_value)
{
    if (out_value == NULL || value > (size_t)UINT32_MAX)
    {
        return false;
    }

    *out_value = (uint32_t)value;
    return true;
}

static inline bool henka_checked_rgba8_size(int width, int height, size_t* out_bytes)
{
    size_t pixel_count;
    size_t byte_count;

    if (out_bytes == NULL || width <= 0 || height <= 0 ||
        width > HENKA_MAX_TEXTURE_DIMENSION || height > HENKA_MAX_TEXTURE_DIMENSION)
    {
        return false;
    }

    if (!henka_checked_size_multiply((size_t)width, (size_t)height, &pixel_count) ||
        !henka_checked_size_multiply(pixel_count, 4U, &byte_count) ||
        byte_count > HENKA_MAX_TEXTURE_DECODED_BYTES)
    {
        return false;
    }

    *out_bytes = byte_count;
    return true;
}

#endif
