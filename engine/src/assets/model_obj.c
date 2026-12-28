#include "henka_internal.h"
#include "model_obj_internal.h"
#include "asset_file_read.h"

#include <errno.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <henka/log.h>
#include <henka/memory.h>
#include <henka/authoring_mesh.h>
#include <henka/model.h>

#include "../core/checked.h"

/*
 * Parsed positive indices are converted to zero-based values and therefore
 * cannot equal INT_MAX. Parsed negative indices remain negative, so INT_MAX is
 * a distinct marker for an omitted optional UV or normal index.
 */
#define HENKA_OBJ_INDEX_MISSING INT_MAX

typedef struct henka_obj_index
{
    int position_index;
    int uv_index;
    int normal_index;
} henka_obj_index;

typedef struct henka_obj_face
{
    henka_obj_index* indices;
    size_t index_capacity;
    henka_model_vertex* vertices;
    size_t vertex_capacity;
    int* remaining;
    size_t remaining_capacity;
    int count;
} henka_obj_face;

typedef struct henka_obj_vec2_array
{
    henka_vec2* items;
    size_t count;
    size_t capacity;
} henka_obj_vec2_array;

typedef struct henka_obj_vec3_array
{
    henka_vec3* items;
    size_t count;
    size_t capacity;
} henka_obj_vec3_array;

typedef struct henka_obj_vertex_array
{
    henka_model_vertex* items;
    size_t count;
    size_t capacity;
} henka_obj_vertex_array;

typedef struct henka_obj_index_array
{
    uint32_t* items;
    size_t count;
    size_t capacity;
} henka_obj_index_array;

typedef struct henka_obj_parse_context
{
    const char* label;
    size_t line_number;
    const char* error_message;
} henka_obj_parse_context;

static void henka_obj_set_error(henka_obj_parse_context* context, const char* message)
{
    if (context != NULL && context->error_message == NULL)
    {
        context->error_message = message;
    }
}

static void henka_obj_vec2_array_destroy(henka_obj_vec2_array* array)
{
    henka_free(array->items);
    array->items = NULL;
    array->count = 0U;
    array->capacity = 0U;
}

static void henka_obj_vec3_array_destroy(henka_obj_vec3_array* array)
{
    henka_free(array->items);
    array->items = NULL;
    array->count = 0U;
    array->capacity = 0U;
}

static void henka_obj_vertex_array_destroy(henka_obj_vertex_array* array)
{
    henka_free(array->items);
    array->items = NULL;
    array->count = 0U;
    array->capacity = 0U;
}

static void henka_obj_index_array_destroy(henka_obj_index_array* array)
{
    henka_free(array->items);
    array->items = NULL;
    array->count = 0U;
    array->capacity = 0U;
}

static henka_result henka_obj_array_reserve(
    void** items,
    size_t element_size,
    size_t* capacity,
    size_t required,
    size_t initial_capacity,
    size_t maximum)
{
    size_t allocation_size;
    size_t next_capacity;
    void* resized;

    if (items == NULL || capacity == NULL || element_size == 0U ||
        !henka_checked_capacity(*capacity, required, initial_capacity, maximum, &next_capacity) ||
        !henka_checked_size_multiply(element_size, next_capacity, &allocation_size))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    if (next_capacity == *capacity)
    {
        return HENKA_SUCCESS;
    }

    resized = henka_realloc(*items, allocation_size);
    if (resized == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    *items = resized;
    *capacity = next_capacity;
    return HENKA_SUCCESS;
}

static henka_result henka_obj_vec2_array_push(henka_obj_vec2_array* array, henka_vec2 value)
{
    size_t required;
    henka_result result;

    if (array == NULL || !henka_checked_size_add(array->count, 1U, &required) ||
        required > (size_t)INT_MAX ||
        required > SIZE_MAX / sizeof(*array->items))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    result = henka_obj_array_reserve(
        (void**)&array->items,
        sizeof(*array->items),
        &array->capacity,
        required,
        16U,
        SIZE_MAX / sizeof(*array->items) < (size_t)INT_MAX ?
            SIZE_MAX / sizeof(*array->items) : (size_t)INT_MAX);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    array->items[array->count] = value;
    ++array->count;
    return HENKA_SUCCESS;
}

static henka_result henka_obj_vec3_array_push(henka_obj_vec3_array* array, henka_vec3 value)
{
    size_t required;
    henka_result result;

    if (array == NULL || !henka_checked_size_add(array->count, 1U, &required) ||
        required > (size_t)INT_MAX ||
        required > SIZE_MAX / sizeof(*array->items))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    result = henka_obj_array_reserve(
        (void**)&array->items,
        sizeof(*array->items),
        &array->capacity,
        required,
        16U,
        SIZE_MAX / sizeof(*array->items) < (size_t)INT_MAX ?
            SIZE_MAX / sizeof(*array->items) : (size_t)INT_MAX);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    array->items[array->count] = value;
    ++array->count;
    return HENKA_SUCCESS;
}

static henka_result henka_obj_vertex_array_push(
    henka_obj_vertex_array* array,
    henka_model_vertex value,
    uint32_t* out_index)
{
    size_t required;
    henka_result result;
    uint32_t index;

    if (array == NULL || !henka_checked_size_add(array->count, 1U, &required) ||
        required > henka_checked_u32_element_capacity(sizeof(*array->items)) ||
        !henka_checked_size_to_u32(array->count, &index))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    result = henka_obj_array_reserve(
        (void**)&array->items,
        sizeof(*array->items),
        &array->capacity,
        required,
        24U,
        henka_checked_u32_element_capacity(sizeof(*array->items)));
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    array->items[array->count] = value;
    if (out_index != NULL)
    {
        *out_index = index;
    }

    ++array->count;
    return HENKA_SUCCESS;
}

static henka_result henka_obj_index_array_push(henka_obj_index_array* array, uint32_t value)
{
    size_t required;
    henka_result result;

    if (array == NULL || !henka_checked_size_add(array->count, 1U, &required) ||
        required > henka_checked_u32_element_capacity(sizeof(*array->items)))
    {
        return HENKA_ERROR_UNKNOWN;
    }

    result = henka_obj_array_reserve(
        (void**)&array->items,
        sizeof(*array->items),
        &array->capacity,
        required,
        36U,
        henka_checked_u32_element_capacity(sizeof(*array->items)));
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    array->items[array->count] = value;
    ++array->count;
    return HENKA_SUCCESS;
}

static char* henka_trim_whitespace(char* value)
{
    char* end;

    while (*value == ' ' || *value == '\t' || *value == '\r' || *value == '\n')
    {
        value += 1;
    }

    end = value + strlen(value);
    while (end > value && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
    {
        end -= 1;
    }

    *end = '\0';
    return value;
}

static bool henka_obj_is_ignored_statement(const char* keyword)
{
    return strcmp(keyword, "o") == 0 ||
        strcmp(keyword, "g") == 0 ||
        strcmp(keyword, "s") == 0 ||
        strcmp(keyword, "mtllib") == 0 ||
        strcmp(keyword, "usemtl") == 0;
}

/* Reuse token storage across input lines. Allocation size, rather than a
 * fixed token quota, determines whether a statement fits. */
static henka_result henka_obj_split_tokens(
    char* line, char*** tokens, size_t* capacity, size_t* out_count)
{
    char* cursor = line;
    size_t count = 0U;
    while (*cursor != '\0')
    {
        size_t required;
        henka_result result;
        while (*cursor == ' ' || *cursor == '\t') ++cursor;
        if (*cursor == '\0') break;
        if (!henka_checked_size_add(count, 1U, &required))
            return HENKA_ERROR_LIMIT;
        result = henka_obj_array_reserve((void**)tokens, sizeof(**tokens),
            capacity, required, 16U, SIZE_MAX / sizeof(**tokens));
        if (result != HENKA_SUCCESS) return result;
        (*tokens)[count++] = cursor;
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t') ++cursor;
        if (*cursor == '\0') break;
        *cursor++ = '\0';
    }
    *out_count = count;
    return HENKA_SUCCESS;
}

static bool henka_parse_float_token(const char* token, float* out_value)
{
    char* end;
    float value;

    if (token == NULL || out_value == NULL)
    {
        return false;
    }

    errno = 0;
    value = strtof(token, &end);
    if (errno == ERANGE || end == token || *end != '\0' || !isfinite(value))
    {
        return false;
    }

    *out_value = value;
    return true;
}

static bool henka_parse_face_sub_index(const char* token, int* out_index, henka_obj_parse_context* context)
{
    char* end;
    long parsed_value;

    if (token == NULL || out_index == NULL)
    {
        henka_obj_set_error(context, "face index input is invalid");
        return false;
    }

    errno = 0;
    parsed_value = strtol(token, &end, 10);
    if (errno == ERANGE || end == token || *end != '\0' || parsed_value == 0L)
    {
        henka_obj_set_error(context, "face indices must be non-zero integers in the supported range");
        return false;
    }

    if (parsed_value < (long)INT_MIN || parsed_value > (long)INT_MAX)
    {
        henka_obj_set_error(context, "face index is outside the supported integer range");
        return false;
    }

    if (parsed_value > 0L)
    {
        *out_index = (int)(parsed_value - 1L);
    }
    else
    {
        *out_index = (int)parsed_value;
    }

    return true;
}
static bool henka_parse_face_index(const char* token, henka_obj_index* out_index, henka_obj_parse_context* context)
{
    char local_copy[128];
    char* first_separator;
    char* second_separator;
    char* normal_token;
    char* uv_token;

    if (token == NULL || out_index == NULL)
    {
        return false;
    }

    size_t token_length=0U;
    while (token_length<sizeof(local_copy) && token[token_length]!='\0') ++token_length;
    if (token_length >= sizeof(local_copy))
    {
        henka_obj_set_error(context, "face token is too long");
        return false;
    }
    memcpy(local_copy, token, token_length + 1U);

    out_index->position_index = -1;
    out_index->uv_index = HENKA_OBJ_INDEX_MISSING;
    out_index->normal_index = HENKA_OBJ_INDEX_MISSING;

    first_separator = strchr(local_copy, '/');
    if (first_separator == NULL)
    {
        return henka_parse_face_sub_index(local_copy, &out_index->position_index, context);
    }

    *first_separator = '\0';
    uv_token = first_separator + 1;
    if (!henka_parse_face_sub_index(local_copy, &out_index->position_index, context))
    {
        return false;
    }

    second_separator = strchr(uv_token, '/');
    if (second_separator == NULL)
    {
        if (*uv_token == '\0')
        {
            return true;
        }

        return henka_parse_face_sub_index(uv_token, &out_index->uv_index, context);
    }

    *second_separator = '\0';
    normal_token = second_separator + 1;

    if (*uv_token != '\0' && !henka_parse_face_sub_index(uv_token, &out_index->uv_index, context))
    {
        return false;
    }

    if (*normal_token == '\0')
    {
        henka_obj_set_error(context, "face normal index is missing after '//'");
        return false;
    }

    return henka_parse_face_sub_index(normal_token, &out_index->normal_index, context);
}

static henka_result henka_parse_vertex_tokens(char** tokens, size_t token_count, henka_obj_vec3_array* positions, henka_obj_parse_context* context)
{
    henka_vec3 value;

    if (token_count < 4)
    {
        henka_obj_set_error(context, "vertex positions require three numeric components");
        return HENKA_ERROR_UNKNOWN;
    }

    if (!henka_parse_float_token(tokens[1], &value.x) ||
        !henka_parse_float_token(tokens[2], &value.y) ||
        !henka_parse_float_token(tokens[3], &value.z))
    {
        henka_obj_set_error(context, "vertex positions require valid numeric components");
        return HENKA_ERROR_UNKNOWN;
    }

    return henka_obj_vec3_array_push(positions, value);
}

static henka_result henka_parse_uv_tokens(char** tokens, size_t token_count, henka_obj_vec2_array* texcoords, henka_obj_parse_context* context)
{
    henka_vec2 value;

    if (token_count < 3)
    {
        henka_obj_set_error(context, "texture coordinates require two numeric components");
        return HENKA_ERROR_UNKNOWN;
    }

    if (!henka_parse_float_token(tokens[1], &value.x) ||
        !henka_parse_float_token(tokens[2], &value.y))
    {
        henka_obj_set_error(context, "texture coordinates require valid numeric components");
        return HENKA_ERROR_UNKNOWN;
    }

    return henka_obj_vec2_array_push(texcoords, value);
}

static henka_result henka_parse_normal_tokens(char** tokens, size_t token_count, henka_obj_vec3_array* normals, henka_obj_parse_context* context)
{
    henka_vec3 value;

    if (token_count < 4)
    {
        henka_obj_set_error(context, "vertex normals require three numeric components");
        return HENKA_ERROR_UNKNOWN;
    }

    if (!henka_parse_float_token(tokens[1], &value.x) ||
        !henka_parse_float_token(tokens[2], &value.y) ||
        !henka_parse_float_token(tokens[3], &value.z))
    {
        henka_obj_set_error(context, "vertex normals require valid numeric components");
        return HENKA_ERROR_UNKNOWN;
    }

    return henka_obj_vec3_array_push(normals, value);
}

static henka_result henka_parse_face_tokens(char** tokens, size_t token_count, henka_obj_face* out_face, henka_obj_parse_context* context)
{
    size_t token_index;
    size_t count;
    henka_result result;

    if (token_count < 4U)
    {
        henka_obj_set_error(context, "faces require at least three vertices");
        return HENKA_ERROR_UNKNOWN;
    }
    count = token_count - 1U;
    /* Existing triangulation uses signed positions; the output stores
     * three uint32-indexed vertices for each of the count - 2 triangles. */
    if (count > (size_t)INT_MAX ||
        count - 2U > henka_checked_u32_element_capacity(sizeof(henka_model_vertex)) / 3U ||
        count - 2U > henka_checked_u32_element_capacity(sizeof(uint32_t)) / 3U ||
        count > SIZE_MAX / sizeof(*out_face->indices))
    {
        henka_obj_set_error(context, "face exceeds representable geometry storage");
        return HENKA_ERROR_LIMIT;
    }
    result = henka_obj_array_reserve((void**)&out_face->indices,
        sizeof(*out_face->indices), &out_face->index_capacity,
        count, 16U, SIZE_MAX / sizeof(*out_face->indices));
    if (result != HENKA_SUCCESS) return result;
    out_face->count = 0;
    for (token_index = 1U; token_index < token_count; ++token_index)
    {
        if (!henka_parse_face_index(tokens[token_index], &out_face->indices[out_face->count], context))
            return HENKA_ERROR_UNKNOWN;
        ++out_face->count;
    }
    return HENKA_SUCCESS;
}

static henka_result henka_resolve_face_index(int parsed_index, size_t count, henka_obj_parse_context* context, size_t* out_index)
{
    size_t relative_from_end;

    if (out_index == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (count == 0U)
    {
        henka_obj_set_error(context, "face index references data that does not exist");
        return HENKA_ERROR_UNKNOWN;
    }

    if (parsed_index >= 0)
    {
        if ((size_t)parsed_index >= count)
        {
            henka_obj_set_error(context, "face index references data that does not exist");
            return HENKA_ERROR_UNKNOWN;
        }

        *out_index = (size_t)parsed_index;
        return HENKA_SUCCESS;
    }

    relative_from_end = (size_t)(-(parsed_index + 1)) + 1U;
    if (relative_from_end > count)
    {
        henka_obj_set_error(context, "negative face index references data that does not exist");
        return HENKA_ERROR_UNKNOWN;
    }

    *out_index = count - relative_from_end;
    return HENKA_SUCCESS;
}

static henka_vec3 henka_obj_triangle_cross(
    const henka_model_vertex* a,
    const henka_model_vertex* b,
    const henka_model_vertex* c)
{
    henka_vec3 edge_a;
    henka_vec3 edge_b;

    edge_a = henka_vec3_subtract(b->position, a->position);
    edge_b = henka_vec3_subtract(c->position, a->position);
    return henka_vec3_cross(edge_a, edge_b);
}

static bool henka_obj_cross_is_degenerate(henka_vec3 cross_value)
{
    const float epsilon = 0.0000001f;
    const float length_squared =
        cross_value.x * cross_value.x +
        cross_value.y * cross_value.y +
        cross_value.z * cross_value.z;
    return length_squared <= epsilon;
}

static bool henka_obj_triangle_is_degenerate(
    const henka_model_vertex* a,
    const henka_model_vertex* b,
    const henka_model_vertex* c)
{
    return henka_obj_cross_is_degenerate(henka_obj_triangle_cross(a, b, c));
}
static char* henka_copy_line_range(const char* start, size_t length)
{
    char* line;

    size_t allocation_size;

    if (!henka_checked_size_add(length, 1U, &allocation_size))
    {
        return NULL;
    }
    line = henka_malloc(allocation_size);
    if (line == NULL)
    {
        return NULL;
    }

    memcpy(line, start, length);
    line[length] = '\0';
    return line;
}

static henka_result henka_get_next_line(const char** cursor, char** out_line, henka_obj_parse_context* context)
{
    const char* start;
    size_t length;

    if (cursor == NULL || *cursor == NULL || out_line == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    if (**cursor == '\0')
    {
        *out_line = NULL;
        return HENKA_SUCCESS;
    }

    start = *cursor;
    length = 0U;
    while ((*cursor)[length] != '\0' && (*cursor)[length] != '\n')
    {
        length += 1U;
    }

    {
        /* Comments do not contribute to geometry. Do not allocate a copy of
         * an arbitrarily large comment just to discard it in the parser. */
        const char* comment = memchr(start, '#', length);
        const size_t content_length = comment != NULL ? (size_t)(comment - start) : length;
        *out_line = henka_copy_line_range(start, content_length);
    }
    if (*out_line == NULL)
    {
        henka_obj_set_error(context, "unable to allocate OBJ line storage");
        return HENKA_ERROR_OUT_OF_MEMORY;
    }

    *cursor += length;
    if (**cursor == '\n')
    {
        *cursor += 1;
    }

    return HENKA_SUCCESS;
}

static henka_result henka_build_face_vertices(
    const henka_obj_face* face,
    const henka_obj_vec3_array* positions,
    const henka_obj_vec2_array* texcoords,
    const henka_obj_vec3_array* normals,
    henka_obj_parse_context* context,
    henka_model_vertex* out_vertices)
{
    henka_vec3 computed_normal;
    bool needs_computed_normal;
    int index;

    needs_computed_normal = false;
    for (index = 0; index < face->count; ++index)
    {
        const henka_obj_index* obj_index;
        size_t normal_index;
        size_t position_index;
        size_t uv_index;

        obj_index = &face->indices[index];
        if (henka_resolve_face_index(obj_index->position_index, positions->count, context, &position_index) != HENKA_SUCCESS)
        {
            return HENKA_ERROR_UNKNOWN;
        }

        out_vertices[index] = (henka_model_vertex){0};
        out_vertices[index].position = positions->items[position_index];
        out_vertices[index].uv = (henka_vec2){0.0f, 0.0f};
        out_vertices[index].normal = (henka_vec3){0.0f, 1.0f, 0.0f};
        out_vertices[index].color = (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f};

        if (obj_index->uv_index != HENKA_OBJ_INDEX_MISSING)
        {
            if (henka_resolve_face_index(obj_index->uv_index, texcoords->count, context, &uv_index) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_UNKNOWN;
            }

            out_vertices[index].uv = texcoords->items[uv_index];
        }

        if (obj_index->normal_index != HENKA_OBJ_INDEX_MISSING)
        {
            if (henka_resolve_face_index(obj_index->normal_index, normals->count, context, &normal_index) != HENKA_SUCCESS)
            {
                return HENKA_ERROR_UNKNOWN;
            }

            out_vertices[index].normal = normals->items[normal_index];
        }
        else
        {
            needs_computed_normal = true;
        }
    }

    if (needs_computed_normal)
    {
        int triangle_index;

        computed_normal = (henka_vec3){0.0f, 0.0f, 0.0f};
        for (triangle_index = 1; triangle_index + 1 < face->count; ++triangle_index)
        {
            const henka_vec3 candidate_cross = henka_obj_triangle_cross(
                &out_vertices[0],
                &out_vertices[triangle_index],
                &out_vertices[triangle_index + 1]);
            computed_normal.x += candidate_cross.x;
            computed_normal.y += candidate_cross.y;
            computed_normal.z += candidate_cross.z;
        }

        if (henka_obj_cross_is_degenerate(computed_normal))
        {
            henka_obj_set_error(context, "face is degenerate and cannot produce a normal");
            return HENKA_ERROR_UNKNOWN;
        }
        computed_normal = henka_vec3_normalize(computed_normal);

        for (index = 0; index < face->count; ++index)
        {
            out_vertices[index].normal = computed_normal;
        }
    }

    return HENKA_SUCCESS;
}
static henka_result henka_append_triangle(
    henka_obj_vertex_array* vertices,
    henka_obj_index_array* indices,
    const henka_model_vertex* a,
    const henka_model_vertex* b,
    const henka_model_vertex* c)
{
    uint32_t base_index;
    henka_result result;

    result = henka_obj_vertex_array_push(vertices, *a, &base_index);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_obj_vertex_array_push(vertices, *b, NULL);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_obj_vertex_array_push(vertices, *c, NULL);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_obj_index_array_push(indices, base_index + 0U);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_obj_index_array_push(indices, base_index + 1U);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    return henka_obj_index_array_push(indices, base_index + 2U);
}

static void henka_obj_project_position(
    henka_vec3 position,
    int dropped_axis,
    double* out_x,
    double* out_y)
{
    if (dropped_axis == 0)
    {
        *out_x = position.y;
        *out_y = position.z;
    }
    else if (dropped_axis == 1)
    {
        *out_x = position.x;
        *out_y = position.z;
    }
    else
    {
        *out_x = position.x;
        *out_y = position.y;
    }
}

static double henka_obj_projected_cross(
    const henka_model_vertex* a,
    const henka_model_vertex* b,
    const henka_model_vertex* c,
    int dropped_axis)
{
    double ax;
    double ay;
    double bx;
    double by;
    double cx;
    double cy;

    henka_obj_project_position(a->position, dropped_axis, &ax, &ay);
    henka_obj_project_position(b->position, dropped_axis, &bx, &by);
    henka_obj_project_position(c->position, dropped_axis, &cx, &cy);
    return (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
}

static bool henka_obj_projected_point_on_segment(
    const henka_model_vertex* point,
    const henka_model_vertex* start,
    const henka_model_vertex* end,
    int dropped_axis)
{
    double point_x;
    double point_y;
    double start_x;
    double start_y;
    double end_x;
    double end_y;

    if (henka_obj_projected_cross(
            start, end, point, dropped_axis) != 0.0)
    {
        return false;
    }

    henka_obj_project_position(point->position, dropped_axis, &point_x, &point_y);
    henka_obj_project_position(start->position, dropped_axis, &start_x, &start_y);
    henka_obj_project_position(end->position, dropped_axis, &end_x, &end_y);
    return point_x >= fmin(start_x, end_x) &&
        point_x <= fmax(start_x, end_x) &&
        point_y >= fmin(start_y, end_y) &&
        point_y <= fmax(start_y, end_y);
}

bool henka_obj_projected_segments_intersect(
    const henka_model_vertex* a,
    const henka_model_vertex* b,
    const henka_model_vertex* c,
    const henka_model_vertex* d,
    int dropped_axis)
{
    const double abc = henka_obj_projected_cross(a, b, c, dropped_axis);
    const double abd = henka_obj_projected_cross(a, b, d, dropped_axis);
    const double cda = henka_obj_projected_cross(c, d, a, dropped_axis);
    const double cdb = henka_obj_projected_cross(c, d, b, dropped_axis);

    if (((abc > 0.0 && abd < 0.0) ||
         (abc < 0.0 && abd > 0.0)) &&
        ((cda > 0.0 && cdb < 0.0) ||
         (cda < 0.0 && cdb > 0.0)))
    {
        return true;
    }

    return (abc == 0.0 &&
            henka_obj_projected_point_on_segment(c, a, b, dropped_axis)) ||
        (abd == 0.0 &&
            henka_obj_projected_point_on_segment(d, a, b, dropped_axis)) ||
        (cda == 0.0 &&
            henka_obj_projected_point_on_segment(a, c, d, dropped_axis)) ||
        (cdb == 0.0 &&
            henka_obj_projected_point_on_segment(b, c, d, dropped_axis));
}

static bool henka_obj_face_boundary_self_intersects(
    const henka_model_vertex* vertices,
    int vertex_count,
    int dropped_axis)
{
    int first_edge;

    for (first_edge = 0; first_edge < vertex_count; ++first_edge)
    {
        const int first_end = (first_edge + 1) % vertex_count;
        int second_edge;

        for (second_edge = first_edge + 1;
             second_edge < vertex_count;
             ++second_edge)
        {
            const int second_end = (second_edge + 1) % vertex_count;

            if (second_edge == first_end ||
                (first_edge == 0 && second_end == 0))
            {
                continue;
            }
            if (henka_obj_projected_segments_intersect(
                    &vertices[first_edge],
                    &vertices[first_end],
                    &vertices[second_edge],
                    &vertices[second_end],
                    dropped_axis))
            {
                return true;
            }
        }
    }

    return false;
}

static bool henka_obj_projected_point_in_triangle(
    const henka_model_vertex* point,
    const henka_model_vertex* a,
    const henka_model_vertex* b,
    const henka_model_vertex* c,
    int dropped_axis,
    float orientation)
{
    const float epsilon = 0.0000001f;
    const double ab = orientation *
        henka_obj_projected_cross(a, b, point, dropped_axis);
    const double bc = orientation *
        henka_obj_projected_cross(b, c, point, dropped_axis);
    const double ca = orientation *
        henka_obj_projected_cross(c, a, point, dropped_axis);
    return ab >= -epsilon && bc >= -epsilon && ca >= -epsilon;
}

static bool henka_obj_face_projection(
    const henka_model_vertex* vertices,
    int vertex_count,
    int* out_dropped_axis,
    float* out_orientation)
{
    const float epsilon = 0.0000001f;
    henka_vec3 normal = {0.0f, 0.0f, 0.0f};
    float abs_x;
    float abs_y;
    float abs_z;
    double origin_x;
    double origin_y;
    double area = 0.0;
    int dropped_axis;
    int index;

    if (vertices == NULL || vertex_count < 3 ||
        out_dropped_axis == NULL || out_orientation == NULL)
    {
        return false;
    }

    for (index = 0; index < vertex_count; ++index)
    {
        const henka_vec3 current = vertices[index].position;
        const henka_vec3 next = vertices[(index + 1) % vertex_count].position;
        normal.x += (current.y - next.y) * (current.z + next.z);
        normal.y += (current.z - next.z) * (current.x + next.x);
        normal.z += (current.x - next.x) * (current.y + next.y);
    }

    abs_x = fabsf(normal.x);
    abs_y = fabsf(normal.y);
    abs_z = fabsf(normal.z);
    if (abs_x <= epsilon && abs_y <= epsilon && abs_z <= epsilon)
    {
        return false;
    }
    dropped_axis = abs_x >= abs_y && abs_x >= abs_z ? 0 :
        (abs_y >= abs_z ? 1 : 2);

    henka_obj_project_position(
        vertices[0].position,
        dropped_axis,
        &origin_x,
        &origin_y);

    for (index = 0; index < vertex_count; ++index)
    {
        double current_projected_x;
        double current_projected_y;
        double next_projected_x;
        double next_projected_y;
        double current_x;
        double current_y;
        double next_x;
        double next_y;
        henka_obj_project_position(
            vertices[index].position,
            dropped_axis,
            &current_projected_x,
            &current_projected_y);
        henka_obj_project_position(
            vertices[(index + 1) % vertex_count].position,
            dropped_axis,
            &next_projected_x,
            &next_projected_y);
        current_x = current_projected_x - origin_x;
        current_y = current_projected_y - origin_y;
        next_x = next_projected_x - origin_x;
        next_y = next_projected_y - origin_y;
        area += current_x * next_y - next_x * current_y;
    }
    if (!isfinite(area) || fabs(area) <= (double)epsilon)
    {
        return false;
    }

    *out_dropped_axis = dropped_axis;
    *out_orientation = area > 0.0 ? 1.0f : -1.0f;
    return true;
}

static henka_result henka_emit_face(
    henka_obj_face* face,
    const henka_obj_vec3_array* positions,
    const henka_obj_vec2_array* texcoords,
    const henka_obj_vec3_array* normals,
    henka_obj_parse_context* context,
    henka_obj_vertex_array* vertices,
    henka_obj_index_array* indices)
{
    const float epsilon = 0.0000001f;
    henka_model_vertex* face_vertices;
    int* remaining;
    size_t output_count;
    size_t vertex_total;
    size_t index_total;
    int remaining_count;
    int dropped_axis;
    float orientation;
    henka_result result;
    int index;

    /* Reserve reusable scratch and certify the complete output count before
     * entering the geometric algorithm. Failed imports never publish. */
    if (!henka_checked_size_multiply((size_t)face->count - 2U, 3U, &output_count) ||
        !henka_checked_size_add(vertices->count, output_count, &vertex_total) ||
        !henka_checked_size_add(indices->count, output_count, &index_total) ||
        vertex_total > henka_checked_u32_element_capacity(sizeof(*vertices->items)) ||
        index_total > henka_checked_u32_element_capacity(sizeof(*indices->items)))
        return HENKA_ERROR_LIMIT;
    result = henka_obj_array_reserve((void**)&face->vertices, sizeof(*face->vertices),
        &face->vertex_capacity, (size_t)face->count, 16U, SIZE_MAX / sizeof(*face->vertices));
    if (result != HENKA_SUCCESS) return result;
    result = henka_obj_array_reserve((void**)&face->remaining, sizeof(*face->remaining),
        &face->remaining_capacity, (size_t)face->count, 16U, SIZE_MAX / sizeof(*face->remaining));
    if (result != HENKA_SUCCESS) return result;
    face_vertices = face->vertices;
    remaining = face->remaining;

    result = henka_build_face_vertices(
        face, positions, texcoords, normals, context, face_vertices);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }
    if (!henka_obj_face_projection(
            face_vertices,
            face->count,
            &dropped_axis,
            &orientation))
    {
        henka_obj_set_error(
            context,
            "face projection is degenerate and cannot be triangulated");
        return HENKA_ERROR_UNKNOWN;
    }

    if (henka_obj_face_boundary_self_intersects(
            face_vertices, face->count, dropped_axis))
    {
        henka_obj_set_error(
            context,
            "face boundary self-intersects and cannot be triangulated");
        return HENKA_ERROR_UNKNOWN;
    }

    remaining_count = face->count;
    for (index = 0; index < remaining_count; ++index)
    {
        remaining[index] = index;
    }

    while (remaining_count > 3)
    {
        bool found_ear = false;
        int ear_index;

        for (ear_index = 0; ear_index < remaining_count; ++ear_index)
        {
            const int previous_position =
                ear_index == 0 ? remaining_count - 1 : ear_index - 1;
            const int next_position = (ear_index + 1) % remaining_count;
            const int previous_index = remaining[previous_position];
            const int current_index = remaining[ear_index];
            const int next_index = remaining[next_position];
            const henka_model_vertex* a = &face_vertices[previous_index];
            const henka_model_vertex* b = &face_vertices[current_index];
            const henka_model_vertex* c = &face_vertices[next_index];
            const double projected_cross = orientation *
                henka_obj_projected_cross(a, b, c, dropped_axis);
            bool contains_vertex = false;
            int test_position;

            if (projected_cross <= epsilon ||
                henka_obj_triangle_is_degenerate(a, b, c))
            {
                continue;
            }

            for (test_position = 0;
                 test_position < remaining_count;
                 ++test_position)
            {
                const int test_index = remaining[test_position];
                if (test_index == previous_index ||
                    test_index == current_index ||
                    test_index == next_index)
                {
                    continue;
                }
                if (henka_obj_projected_point_in_triangle(
                        &face_vertices[test_index],
                        a,
                        b,
                        c,
                        dropped_axis,
                        orientation))
                {
                    contains_vertex = true;
                    break;
                }
            }
            if (contains_vertex)
            {
                continue;
            }

            result = henka_append_triangle(vertices, indices, a, b, c);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }

            for (test_position = ear_index;
                 test_position + 1 < remaining_count;
                 ++test_position)
            {
                remaining[test_position] = remaining[test_position + 1];
            }
            --remaining_count;
            found_ear = true;
            break;
        }

        if (!found_ear)
        {
            henka_obj_set_error(
                context,
                "face is non-simple or cannot be triangulated safely");
            return HENKA_ERROR_UNKNOWN;
        }
    }

    if (remaining_count != 3 ||
        henka_obj_triangle_is_degenerate(
            &face_vertices[remaining[0]],
            &face_vertices[remaining[1]],
            &face_vertices[remaining[2]]))
    {
        henka_obj_set_error(
            context,
            "face triangulation produced a degenerate triangle");
        return HENKA_ERROR_UNKNOWN;
    }

    return henka_append_triangle(
        vertices,
        indices,
        &face_vertices[remaining[0]],
        &face_vertices[remaining[1]],
        &face_vertices[remaining[2]]);
}
/* Original ear sequence for this representable case is
 * (last,0,1),(last,1,2),...,(n-3,n-2,last). The final cyclic rotation has
 * identical winding and interpolation. Each index references existing
 * immutable render-corner attributes; no duplicate geometry is stored. */
static uint32_t henka_obj_polygon_corner_index(const henka_model_data* model,
    henka_obj_polygon_span polygon,size_t corner,size_t corner_count)
{
    const size_t start=polygon.first_index;
    if (corner<3U) return model->indices[start+corner];
    if (corner+1U==corner_count) return model->indices[start+polygon.index_count-2U];
    return model->indices[start+(corner-2U)*3U+2U];
}

static bool henka_obj_same_render_corner(const henka_model_vertex* a,const henka_model_vertex* b)
{
    /* Only identical imported corners can be represented by one boundary
     * corner. Explicit fields avoid comparing indeterminate struct padding. */
    return a->position.x==b->position.x && a->position.y==b->position.y && a->position.z==b->position.z &&
        a->normal.x==b->normal.x && a->normal.y==b->normal.y && a->normal.z==b->normal.z &&
        a->uv.x==b->uv.x && a->uv.y==b->uv.y && a->uv1_valid==b->uv1_valid &&
        a->uv1.x==b->uv1.x && a->uv1.y==b->uv1.y &&
        a->color.x==b->color.x && a->color.y==b->color.y && a->color.z==b->color.z && a->color.w==b->color.w &&
        a->tangent_valid==b->tangent_valid && a->tangent.x==b->tangent.x && a->tangent.y==b->tangent.y &&
        a->tangent.z==b->tangent.z && a->tangent.w==b->tangent.w && a->material_region==b->material_region;
}

static henka_vec3 henka_obj_polygon_position(const henka_model_data* model,
    henka_obj_polygon_span polygon,size_t corner,size_t count)
{
    return model->vertices[henka_obj_polygon_corner_index(model,polygon,corner,count)].position;
}

static bool henka_obj_polygon_planar_convex(const henka_model_data* model,
    henka_obj_polygon_span polygon,size_t count)
{
    const henka_vec3 a=henka_obj_polygon_position(model,polygon,0U,count);
    const henka_vec3 b=henka_obj_polygon_position(model,polygon,1U,count);
    const henka_vec3 c=henka_obj_polygon_position(model,polygon,2U,count);
    const double u[3]={(double)b.x-a.x,(double)b.y-a.y,(double)b.z-a.z};
    const double v[3]={(double)c.x-a.x,(double)c.y-a.y,(double)c.z-a.z};
    const double n[3]={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
    const int axis=fabs(n[0])>=fabs(n[1]) && fabs(n[0])>=fabs(n[2])?0:(fabs(n[1])>=fabs(n[2])?1:2);
    if (!isfinite(n[axis]) || n[axis]==0.0) return false;
    /* Preserve planar faces only when residual is within double arithmetic
     * uncertainty, rather than assuming a unit-dependent warp tolerance. */
    for (size_t i=0U;i<count;++i)
    {
        const henka_vec3 p=henka_obj_polygon_position(model,polygon,i,count);
        const double d[3]={(double)p.x-a.x,(double)p.y-a.y,(double)p.z-a.z};
        const double terms[3]={n[0]*d[0],n[1]*d[1],n[2]*d[2]};
        if (!isfinite(p.x) || !isfinite(p.y) || !isfinite(p.z) ||
            fabs(terms[0]+terms[1]+terms[2])>32.0*DBL_EPSILON*(fabs(terms[0])+fabs(terms[1])+fabs(terms[2])))
            return false;
    }
    const double orientation=(axis==1?-n[1]:n[axis])>0.0?1.0:-1.0;
    /* Global half-space check (not merely consistent local turns, which can
     * accept a self-intersecting star). Strict convexity ensures the source
     * is an honest native boundary fan. Collinear/concave faces stay tris. */
    for (size_t i=0U;i<count;++i)
    {
        const size_t next=(i+1U)%count;
        double ax,ay,bx,by;
        henka_obj_project_position(henka_obj_polygon_position(model,polygon,i,count),axis,&ax,&ay);
        henka_obj_project_position(henka_obj_polygon_position(model,polygon,next,count),axis,&bx,&by);
        for (size_t j=0U;j<count;++j)
        {
            if (j==i || j==next) continue;
            double x,y;
            henka_obj_project_position(henka_obj_polygon_position(model,polygon,j,count),axis,&x,&y);
            const double t1=(bx-ax)*(y-ay),t2=(by-ay)*(x-ax);
            if (orientation*(t1-t2)<=8.0*DBL_EPSILON*(fabs(t1)+fabs(t2))) return false;
        }
    }
    return true;
}

henka_result henka_obj_polygon_corner_indices(
    const henka_model_data* model, henka_obj_polygon_span polygon,
    uint32_t* out_indices, size_t capacity, size_t* out_count)
{
    if (!out_count) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_count=0U;
    if (!model || !model->vertices || !model->indices || polygon.first_index%3U ||
        polygon.index_count<6U || polygon.index_count%3U ||
        polygon.first_index>model->index_count || polygon.index_count>model->index_count-polygon.first_index)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t triangle_count=polygon.index_count/3U;
    const size_t corner_count=triangle_count+2U;
    if ((out_indices && capacity<corner_count) || (!out_indices && capacity))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<polygon.index_count;++i)
        if (model->indices[(size_t)polygon.first_index+i]>=model->vertex_count)
            return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t anchor=henka_obj_polygon_corner_index(model,polygon,0U,corner_count);
    const henka_model_vertex* first=&model->vertices[anchor];
    for (size_t i=0U;i<triangle_count;++i)
    {
        const uint32_t previous=henka_obj_polygon_corner_index(model,polygon,i+1U,corner_count);
        const uint32_t next=henka_obj_polygon_corner_index(model,polygon,i+2U,corner_count);
        const bool last=i+1U==triangle_count;
        const uint32_t expected[3]={last?previous:anchor,last?next:previous,last?anchor:next};
        for (size_t k=0U;k<3U;++k)
        {
            const henka_model_vertex* actual=&model->vertices[model->indices[(size_t)polygon.first_index+i*3U+k]];
            if (!henka_obj_same_render_corner(actual,&model->vertices[expected[k]]) ||
                actual->material_region!=first->material_region ||
                !isfinite(actual->uv.x) || !isfinite(actual->uv.y))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (!henka_obj_polygon_planar_convex(model,polygon,corner_count))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (out_indices) for (size_t i=0U;i<corner_count;++i)
        out_indices[i]=henka_obj_polygon_corner_index(model,polygon,i,corner_count);
    *out_count=corner_count;
    return HENKA_SUCCESS;
}

void henka_obj_polygon_provenance_destroy(henka_obj_polygon_provenance* provenance)
{
    if (provenance)
    {
        henka_free(provenance->polygons);
        memset(provenance,0,sizeof(*provenance));
    }
}

static henka_result henka_model_data_load_obj_memory_internal(const char* source,const char* label,
    henka_model_data* out_model,henka_obj_polygon_provenance* out_provenance)
{
    henka_obj_parse_context context;
    const char* cursor;
    henka_obj_face face = {0};
    henka_obj_index_array indices;
    char* inline_comment;
    char* line;
    size_t line_count;
    henka_obj_vec3_array normals;
    henka_obj_vec3_array positions;
    henka_result result;
    bool saw_face;
    bool saw_vertex_statement;
    size_t source_length;
    henka_obj_vec2_array texcoords;
    size_t token_count;
    size_t token_capacity = 0U;
    char** tokens = NULL;
    char* trimmed_line;
    henka_obj_vertex_array vertices;
    uint32_t index_count = 0U;
    uint32_t vertex_count = 0U;
    henka_model_data candidate;
    henka_obj_polygon_provenance candidate_provenance={0};
    size_t polygon_capacity=0U;

    if (source == NULL || out_model == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    memset(&candidate, 0, sizeof(candidate));

    /* The memory API accepts a caller-owned NUL-terminated string. */
    source_length = strlen(source);

    memset(&positions, 0, sizeof(positions));
    memset(&texcoords, 0, sizeof(texcoords));
    memset(&normals, 0, sizeof(normals));
    memset(&vertices, 0, sizeof(vertices));
    memset(&indices, 0, sizeof(indices));

    context.label = label != NULL ? label : "<memory>";
    context.line_number = 0;
    context.error_message = NULL;
    cursor = source;
    /* UTF-8 BOM is valid only at the beginning of a text OBJ source. */
    if (source_length >= 3U &&
        (unsigned char)source[0] == 0xEFU &&
        (unsigned char)source[1] == 0xBBU &&
        (unsigned char)source[2] == 0xBFU)
    {
        cursor += 3;
    }
    line_count = 0U;
    saw_face = false;
    saw_vertex_statement = false;
    result = HENKA_SUCCESS;

    while (*cursor != '\0')
    {
        result = henka_get_next_line(&cursor, &line, &context);
        if (result != HENKA_SUCCESS)
        {
            break;
        }

        ++line_count;
        context.line_number = line_count;
        trimmed_line = henka_trim_whitespace(line);
        inline_comment = strchr(trimmed_line, '#');
        if (inline_comment != NULL)
        {
            *inline_comment = '\0';
            trimmed_line = henka_trim_whitespace(trimmed_line);
        }

        if (trimmed_line[0] == '\0')
        {
            henka_free(line);
            continue;
        }

        result = henka_obj_split_tokens(trimmed_line, &tokens, &token_capacity, &token_count);
        if (result != HENKA_SUCCESS)
        {
            henka_obj_set_error(&context, "unable to allocate or represent OBJ tokens");
        }
        else if (token_count == 0)
        {
            result = HENKA_SUCCESS;
        }
        else if (strcmp(tokens[0], "v") == 0)
        {
            saw_vertex_statement = true;
            result = henka_parse_vertex_tokens(tokens, token_count, &positions, &context);
        }
        else if (strcmp(tokens[0], "vt") == 0)
        {
            result = henka_parse_uv_tokens(tokens, token_count, &texcoords, &context);
        }
        else if (strcmp(tokens[0], "vn") == 0)
        {
            result = henka_parse_normal_tokens(tokens, token_count, &normals, &context);
        }
        else if (strcmp(tokens[0], "f") == 0)
        {
            saw_face = true;
            result = henka_parse_face_tokens(tokens, token_count, &face, &context);
            if (result == HENKA_SUCCESS)
            {
                const size_t first_index=indices.count;
                result = henka_emit_face(&face, &positions, &texcoords, &normals, &context, &vertices, &indices);
                if (result==HENKA_SUCCESS && out_provenance && face.count>3)
                {
                    henka_model_data view={0};
                    view.vertices=vertices.items;view.indices=indices.items;
                    view.vertex_count=(uint32_t)vertices.count;view.index_count=(uint32_t)indices.count;
                    const henka_obj_polygon_span span={(uint32_t)first_index,(uint32_t)(indices.count-first_index)};
                    size_t corners;
                    if (henka_obj_polygon_corner_indices(&view,span,NULL,0U,&corners)==HENKA_SUCCESS)
                    {
                        result=henka_obj_array_reserve((void**)&candidate_provenance.polygons,
                            sizeof(*candidate_provenance.polygons),&polygon_capacity,
                            candidate_provenance.polygon_count+1U,16U,SIZE_MAX/sizeof(*candidate_provenance.polygons));
                        if (result==HENKA_SUCCESS)
                            candidate_provenance.polygons[candidate_provenance.polygon_count++]=span;
                    }
                    else ++candidate_provenance.triangulated_polygon_count;
                }
            }
        }
        else if (!henka_obj_is_ignored_statement(tokens[0]))
        {
            henka_obj_set_error(&context, "this OBJ statement is not supported");
            result = HENKA_ERROR_UNKNOWN;
        }

        henka_free(line);

        if (result != HENKA_SUCCESS)
        {
            if (context.error_message != NULL)
            {
                HENKA_LOG_ERROR("OBJ '%s' line %zu: %s", context.label, context.line_number, context.error_message);
            }
            else
            {
                HENKA_LOG_ERROR("OBJ '%s' line %zu: unable to parse this line", context.label, context.line_number);
            }
            break;
        }
    }

    if (result == HENKA_SUCCESS && !saw_vertex_statement && !saw_face)
    {
        HENKA_LOG_ERROR("OBJ '%s' is empty or only contains comments", context.label);
        result = HENKA_ERROR_UNKNOWN;
    }
    else if (result == HENKA_SUCCESS && !saw_face)
    {
        HENKA_LOG_ERROR("OBJ '%s' contains vertex data but no faces", context.label);
        result = HENKA_ERROR_UNKNOWN;
    }
    else if (result == HENKA_SUCCESS && vertices.count == 0U)
    {
        HENKA_LOG_ERROR("OBJ '%s' did not produce any renderable triangles", context.label);
        result = HENKA_ERROR_UNKNOWN;
    }
    else if (result == HENKA_SUCCESS &&
        (!henka_checked_size_to_u32(vertices.count, &vertex_count) ||
         !henka_checked_size_to_u32(indices.count, &index_count)))
    {
        HENKA_LOG_ERROR("OBJ '%s' exceeds renderer count limits", context.label);
        result = HENKA_ERROR_UNKNOWN;
    }

    if (result == HENKA_SUCCESS)
    {
        candidate.vertices = vertices.items;
        candidate.vertex_count = vertex_count;
        candidate.indices = indices.items;
        candidate.index_count = index_count;
        vertices.items = NULL;
        indices.items = NULL;
        henka_model_data_destroy(out_model);
        *out_model = candidate;
        memset(&candidate, 0, sizeof(candidate));
        if (out_provenance)
        {
            henka_obj_polygon_provenance_destroy(out_provenance);
            *out_provenance=candidate_provenance;
            memset(&candidate_provenance,0,sizeof(candidate_provenance));
        }
    }

    henka_free(tokens);
    henka_free(face.indices);
    henka_free(face.vertices);
    henka_free(face.remaining);
    henka_obj_vec3_array_destroy(&positions);
    henka_obj_vec2_array_destroy(&texcoords);
    henka_obj_vec3_array_destroy(&normals);
    henka_obj_vertex_array_destroy(&vertices);
    henka_obj_index_array_destroy(&indices);
    henka_model_data_destroy(&candidate);
    henka_obj_polygon_provenance_destroy(&candidate_provenance);
    return result;
}

henka_result henka_model_data_load_obj_from_memory(const char* source,const char* label,henka_model_data* out_model)
{
    return henka_model_data_load_obj_memory_internal(source,label,out_model,NULL);
}

henka_result henka_model_data_load_obj_from_memory_with_provenance(const char* source,const char* label,
    henka_model_data* out_model,henka_obj_polygon_provenance* out_provenance)
{
    if (!out_provenance) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_model_data_load_obj_memory_internal(source,label,out_model,out_provenance);
}

static henka_result henka_model_data_load_obj_file_internal(const char* path,henka_model_data* out_model,
    henka_obj_polygon_provenance* out_provenance)
{
    char* source;
    henka_result result;

    if (path == NULL || out_model == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    source = henka_asset_read_file(path, true, NULL);
    if (source == NULL)
    {
        HENKA_LOG_ERROR("Unable to read OBJ model '%s'", path);
        return HENKA_ERROR_PLATFORM;
    }

    result = henka_model_data_load_obj_memory_internal(source,path,out_model,out_provenance);
    henka_free(source);
    return result;
}

henka_result henka_model_data_load_obj(const char* path,henka_model_data* out_model)
{
    return henka_model_data_load_obj_file_internal(path,out_model,NULL);
}

henka_result henka_model_data_load_obj_with_provenance(const char* path,henka_model_data* out_model,
    henka_obj_polygon_provenance* out_provenance)
{
    if (!out_provenance) return HENKA_ERROR_INVALID_ARGUMENT;
    return henka_model_data_load_obj_file_internal(path,out_model,out_provenance);
}

void henka_model_data_destroy(henka_model_data* model)
{
    if (model == NULL)
    {
        return;
    }

    henka_free(model->vertices);
    henka_free(model->indices);
    henka_free(model->material_source.name);
    henka_free(model->material_source.base_color_uri);
    henka_free(model->material_source.normal_uri);
    henka_free(model->material_source.metallic_roughness_uri);
    henka_free(model->material_source.occlusion_uri);
    henka_free(model->material_source.emissive_uri);
    henka_free(model->material_source.transmission_uri);
    henka_free(model->material_source.thickness_uri);
    henka_free(model->material_source.base_color_embedded_data);
    henka_free(model->material_source.normal_embedded_data);
    henka_free(model->material_source.metallic_roughness_embedded_data);
    henka_free(model->material_source.occlusion_embedded_data);
    henka_free(model->material_source.emissive_embedded_data);
    henka_free(model->material_source.transmission_embedded_data);
    henka_free(model->material_source.thickness_embedded_data);
    memset(&model->material_source, 0, sizeof(model->material_source));
    model->has_material = false;
    model->vertices = NULL;
    model->indices = NULL;
    model->vertex_count = 0U;
    model->index_count = 0U;
}

henka_result henka_mesh_create_from_model_data(henka_engine* engine, const henka_model_data* model, henka_mesh** out_mesh)
{
    henka_vertex* vertices;
    int index_count;
    int vertex_count;
    uint32_t vertex_index;

    if (engine == NULL || model == NULL || out_mesh == NULL || *out_mesh != NULL ||
        model->vertices == NULL || model->indices == NULL ||
        model->vertex_count == 0U || model->index_count == 0U ||
        !henka_checked_draw_buffer_size(model->vertex_count, sizeof(*vertices), NULL) ||
        !henka_checked_draw_buffer_size(model->index_count, sizeof(unsigned int), NULL) ||
        !henka_checked_size_to_int((size_t)model->vertex_count, &vertex_count) ||
        !henka_checked_size_to_int((size_t)model->index_count, &index_count))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    vertices = henka_calloc((size_t)model->vertex_count, sizeof(*vertices));
    if (vertices == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (vertex_index = 0U; vertex_index < model->vertex_count; ++vertex_index)
    {
        vertices[vertex_index].position = model->vertices[vertex_index].position;
        vertices[vertex_index].normal = model->vertices[vertex_index].normal;
        vertices[vertex_index].uv = model->vertices[vertex_index].uv;
        vertices[vertex_index].uv1 = model->vertices[vertex_index].uv1;
        vertices[vertex_index].color = model->vertices[vertex_index].color;
        vertices[vertex_index].color_valid = true;
        vertices[vertex_index].tangent = model->vertices[vertex_index].tangent;
        vertices[vertex_index].tangent_valid = model->vertices[vertex_index].tangent_valid;
        vertices[vertex_index].material_region = model->vertices[vertex_index].material_region;
    }

    *out_mesh = NULL;
    {
        henka_result result = henka_renderer_create_mesh_from_data(
            engine->renderer,
            vertices,
            vertex_count,
            (const unsigned int*)model->indices,
            index_count,
            HENKA_MESH_PRIMITIVE_TRIANGLES,
            out_mesh);
        henka_free(vertices);
        return result;
    }
}

static void henka_authoring_make_renderer_vertex(
    const henka_authoring_vertex* source,
    henka_vertex* out_vertex)
{
    if (source == NULL || out_vertex == NULL)
    {
        return;
    }
    *out_vertex = (henka_vertex){
        source->position,
        {0.0f, 1.0f, 0.0f},
        source->uv,
        {0.0f, 0.0f},
        {1.0f, 1.0f, 1.0f, 1.0f},
        true,
        {1.0f, 0.0f, 0.0f, 1.0f},
        true,
        source->material_region};
}

static bool henka_authoring_vertex_is_face_referenced(
    const henka_authoring_mesh* source,
    henka_authoring_vertex_id vertex_id)
{
    henka_authoring_mesh_desc desc;
    size_t face_slot;

    if (source == NULL)
    {
        return false;
    }
    desc = henka_authoring_mesh_get_desc(source);
    for (face_slot = 0U; face_slot < desc.max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face;
        size_t corner;

        if (henka_authoring_mesh_get_face_id_at(source, face_slot, &face_id) != HENKA_SUCCESS)
        {
            continue;
        }
        face = henka_authoring_mesh_get_face(source, face_id);
        if (face == NULL)
        {
            return false;
        }
        for (corner = 0U; corner < face->corner_count; ++corner)
        {
            if (face->vertices[corner] == vertex_id)
            {
                return true;
            }
        }
    }
    return false;
}

static henka_result henka_mesh_create_from_authoring_loose_source(
    henka_engine* engine,
    const henka_authoring_mesh* source,
    henka_authoring_mesh_counts counts,
    henka_mesh_primitive primitive,
    henka_mesh** out_mesh)
{
    henka_authoring_mesh_desc desc;
    henka_vertex* vertices = NULL;
    unsigned int* indices = NULL;
    size_t vertex_count;
    size_t index_count;
    size_t vertex_slot;
    size_t edge_slot;
    size_t index;
    size_t loose_edge_count = 0U;
    int renderer_vertex_count;
    int renderer_index_count;
    henka_result result;

    if (engine == NULL || source == NULL || out_mesh == NULL || counts.vertices == 0U ||
        (primitive != HENKA_MESH_PRIMITIVE_LINES && primitive != HENKA_MESH_PRIMITIVE_POINTS))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    desc = henka_authoring_mesh_get_desc(source);
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_id;
        if (henka_authoring_mesh_get_edge_id_at(source, edge_slot, &edge_id) == HENKA_SUCCESS &&
            henka_authoring_mesh_get_edge_face_count(source, edge_id) == 0U)
        {
            ++loose_edge_count;
        }
    }
    if (primitive == HENKA_MESH_PRIMITIVE_LINES)
    {
        if (loose_edge_count == 0U || !henka_checked_size_multiply(loose_edge_count, 2U, &vertex_count))
        {
            return HENKA_ERROR_LIMIT;
        }
        index_count = vertex_count;
    }
    else
    {
        vertex_count = 0U;
        for (vertex_slot = 0U; vertex_slot < desc.max_vertices; ++vertex_slot)
        {
            henka_authoring_vertex_id vertex_id;
            if (henka_authoring_mesh_get_vertex_id_at(source, vertex_slot, &vertex_id) == HENKA_SUCCESS &&
                henka_authoring_mesh_get_vertex_edge_count(source, vertex_id) == 0U &&
                !henka_authoring_vertex_is_face_referenced(source, vertex_id))
            {
                ++vertex_count;
            }
        }
        index_count = vertex_count;
    }
    if (vertex_count == 0U || index_count == 0U ||
        !henka_checked_draw_buffer_size(vertex_count, sizeof(*vertices), NULL) ||
        !henka_checked_draw_buffer_size(index_count, sizeof(*indices), NULL) ||
        !henka_checked_size_to_int(vertex_count, &renderer_vertex_count) ||
        !henka_checked_size_to_int(index_count, &renderer_index_count))
    {
        return HENKA_ERROR_LIMIT;
    }
    vertices = henka_calloc(vertex_count, sizeof(*vertices));
    indices = henka_calloc(index_count, sizeof(*indices));
    if (vertices == NULL || indices == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    index = 0U;
    if (primitive == HENKA_MESH_PRIMITIVE_LINES)
    {
        size_t output_vertex = 0U;
        for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
        {
            henka_authoring_edge_id edge_id;
            const henka_authoring_edge* edge;
            const henka_authoring_vertex* first;
            const henka_authoring_vertex* second;
            if (henka_authoring_mesh_get_edge_id_at(source, edge_slot, &edge_id) != HENKA_SUCCESS)
            {
                continue;
            }
            if (henka_authoring_mesh_get_edge_face_count(source, edge_id) != 0U)
            {
                continue;
            }
            edge = henka_authoring_mesh_get_edge(source, edge_id);
            first = edge == NULL ? NULL : henka_authoring_mesh_get_vertex(source, edge->vertices[0]);
            second = edge == NULL ? NULL : henka_authoring_mesh_get_vertex(source, edge->vertices[1]);
            if (edge == NULL || first == NULL || second == NULL || output_vertex + 1U >= vertex_count)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            henka_authoring_make_renderer_vertex(first, &vertices[output_vertex]);
            henka_authoring_make_renderer_vertex(second, &vertices[output_vertex + 1U]);
            indices[index++] = (unsigned int)output_vertex;
            indices[index++] = (unsigned int)(output_vertex + 1U);
            output_vertex += 2U;
        }
        if (output_vertex != vertex_count || index != index_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    else
    {
        size_t output_vertex = 0U;
        for (vertex_slot = 0U; vertex_slot < desc.max_vertices; ++vertex_slot)
        {
            henka_authoring_vertex_id vertex_id;
            const henka_authoring_vertex* vertex;
            if (henka_authoring_mesh_get_vertex_id_at(source, vertex_slot, &vertex_id) != HENKA_SUCCESS ||
                henka_authoring_mesh_get_vertex_edge_count(source, vertex_id) != 0U ||
                henka_authoring_vertex_is_face_referenced(source, vertex_id))
            {
                continue;
            }
            vertex = henka_authoring_mesh_get_vertex(source, vertex_id);
            if (vertex == NULL || output_vertex >= vertex_count)
            {
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            henka_authoring_make_renderer_vertex(vertex, &vertices[output_vertex]);
            indices[index++] = (unsigned int)output_vertex++;
        }
        if (output_vertex != vertex_count || index != index_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
    }
    result = henka_renderer_create_mesh_from_data(
        engine->renderer,
        vertices,
        renderer_vertex_count,
        indices,
        renderer_index_count,
        primitive,
        out_mesh);

cleanup:
    henka_free(indices);
    henka_free(vertices);
    return result;
}

static henka_result henka_mesh_create_from_authoring_surface_source(
    henka_engine* engine,
    const henka_authoring_mesh* source,
    henka_mesh** out_mesh)
{
    henka_authoring_render_vertex* render_vertices = NULL;
    uint32_t* render_indices = NULL;
    henka_authoring_render_section* render_sections = NULL;
    henka_mesh_draw_section* draw_sections = NULL;
    henka_model_vertex* model_vertices = NULL;
    uint32_t* model_indices = NULL;
    henka_authoring_render_data render;
    henka_model_data model;
    size_t vertex_count = 0U;
    size_t index_count = 0U;
    size_t face_slot;
    size_t vertex_index;
    size_t index;
    size_t section_index;
    size_t expected_first_index;
    henka_result result;
    henka_authoring_mesh_counts counts;

    if (out_mesh == NULL || *out_mesh != NULL ||
        engine == NULL || source == NULL || !henka_authoring_mesh_validate(source))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    counts = henka_authoring_mesh_get_counts(source);
    if (counts.faces == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    /* Enumerate active faces by deterministic physical storage order; logical
     * IDs are opaque handles and are not array indices. */
    for (face_slot = 0U; face_slot < henka_authoring_mesh_get_desc(source).max_faces; ++face_slot)
    {
        henka_authoring_face_id face_id;
        const henka_authoring_face* face = henka_authoring_mesh_get_face_id_at(source, face_slot, &face_id) == HENKA_SUCCESS
            ? henka_authoring_mesh_get_face(source, face_id)
            : NULL;
        size_t face_indices;

        if (face == NULL)
        {
            continue;
        }
        if (face->corner_count < 3U ||
            face->corner_count > henka_authoring_mesh_get_desc(source).max_face_corners ||
            face->corner_count > SIZE_MAX / 3U)
        {
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        face_indices = (face->corner_count - 2U) * 3U;
        if (vertex_count > SIZE_MAX - face->corner_count ||
            index_count > SIZE_MAX - face_indices)
        {
            return HENKA_ERROR_LIMIT;
        }
        vertex_count += face->corner_count;
        index_count += face_indices;
    }
    if (vertex_count == 0U || index_count == 0U ||
        !henka_checked_draw_buffer_size(vertex_count, sizeof(henka_vertex), NULL) ||
        !henka_checked_draw_buffer_size(index_count, sizeof(unsigned int), NULL) ||
        vertex_count > henka_checked_u32_element_capacity(sizeof(*render_vertices)) ||
        vertex_count > henka_checked_u32_element_capacity(sizeof(*model_vertices)) ||
        index_count > henka_checked_u32_element_capacity(sizeof(*model_indices)))
    {
        return HENKA_ERROR_LIMIT;
    }

    render_vertices = henka_calloc(vertex_count, sizeof(*render_vertices));
    render_indices = henka_calloc(index_count, sizeof(*render_indices));
    render_sections = henka_calloc(counts.faces, sizeof(*render_sections));
    model_vertices = henka_calloc(vertex_count, sizeof(*model_vertices));
    model_indices = henka_calloc(index_count, sizeof(*model_indices));
    if (render_vertices == NULL || render_indices == NULL || render_sections == NULL ||
        model_vertices == NULL || model_indices == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }

    memset(&render, 0, sizeof(render));
    render.vertices = render_vertices;
    render.vertex_capacity = vertex_count;
    render.indices = render_indices;
    render.index_capacity = index_count;
    render.sections = render_sections;
    render.section_capacity = counts.faces;
    result = henka_authoring_mesh_evaluate(source, &render);
    if (result != HENKA_SUCCESS || render.vertex_count == 0U || render.index_count == 0U ||
        render.vertex_count > UINT32_MAX || render.index_count > UINT32_MAX ||
        render.section_count == 0U || render.section_count > counts.faces)
    {
        if (result == HENKA_SUCCESS)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
        }
        goto cleanup;
    }
    for (vertex_index = 0U; vertex_index < render.vertex_count; ++vertex_index)
    {
        const henka_authoring_render_vertex* vertex = &render.vertices[vertex_index];
        if (!isfinite(vertex->position.x) || !isfinite(vertex->position.y) ||
            !isfinite(vertex->position.z) || !isfinite(vertex->normal.x) ||
            !isfinite(vertex->normal.y) || !isfinite(vertex->normal.z) ||
            !isfinite(vertex->tangent.x) || !isfinite(vertex->tangent.y) ||
            !isfinite(vertex->tangent.z) || !isfinite(vertex->tangent.w) ||
            !isfinite(vertex->uv.x) || !isfinite(vertex->uv.y))
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        model_vertices[vertex_index].position = vertex->position;
        model_vertices[vertex_index].normal = vertex->normal;
        model_vertices[vertex_index].uv = vertex->uv;
        model_vertices[vertex_index].color = (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f};
        model_vertices[vertex_index].tangent = vertex->tangent;
        /* The bounded authoring evaluator supplies stable non-authoritative
         * tangent metadata, not a UV-derived tangent basis.  Let the renderer
         * derive and orthogonalize the tangent so axis-aligned faces cannot
         * present that metadata as authoritative shading data. */
        model_vertices[vertex_index].tangent_valid = false;
        model_vertices[vertex_index].material_region = vertex->material_region;
    }
    for (index = 0U; index < render.index_count; ++index)
    {
        if (render.indices[index] >= render.vertex_count)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        model_indices[index] = render.indices[index];
    }

    draw_sections = henka_calloc(render.section_count, sizeof(*draw_sections));
    if (draw_sections == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto cleanup;
    }
    expected_first_index = 0U;
    for (section_index = 0U; section_index < render.section_count; ++section_index)
    {
        const henka_authoring_render_section* source_section = &render.sections[section_index];
        const char* material_path = NULL;
        const henka_material_asset* material_asset = NULL;

        if (source_section->index_count == 0U ||
            source_section->first_index != expected_first_index ||
            source_section->first_index > render.index_count ||
            source_section->index_count > render.index_count - source_section->first_index ||
            henka_authoring_mesh_get_material_slot_path(
                source, source_section->material_slot_id, &material_path) != HENKA_SUCCESS ||
            material_path == NULL)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }
        if (material_path[0] != '\0')
        {
            result = henka_assets_get_material_asset_for_path(
                henka_engine_get_asset_manager(engine), material_path, &material_asset);
            if (result != HENKA_SUCCESS || material_asset == NULL)
            {
                if (result == HENKA_SUCCESS)
                {
                    result = HENKA_ERROR_UNKNOWN;
                }
                goto cleanup;
            }
        }
        else if (source_section->material_slot_id != HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID)
        {
            result = HENKA_ERROR_INVALID_ARGUMENT;
            goto cleanup;
        }

        draw_sections[section_index] = (henka_mesh_draw_section){
            source_section->material_slot_id,
            source_section->first_index,
            source_section->index_count,
            material_asset};
        expected_first_index += source_section->index_count;
    }
    if (expected_first_index != render.index_count)
    {
        result = HENKA_ERROR_INVALID_ARGUMENT;
        goto cleanup;
    }

    model.vertices = model_vertices;
    model.vertex_count = (uint32_t)render.vertex_count;
    model.indices = model_indices;
    model.index_count = (uint32_t)render.index_count;
    {
        henka_mesh* candidate = NULL;
        result = henka_mesh_create_from_model_data(engine, &model, &candidate);
        if (result == HENKA_SUCCESS)
        {
            if (candidate == NULL || candidate->part_count != 1U ||
                candidate->parts[0].primitive != HENKA_MESH_PRIMITIVE_TRIANGLES ||
                candidate->parts[0].index_count != (int)render.index_count)
            {
                henka_mesh_destroy(candidate);
                result = HENKA_ERROR_INVALID_ARGUMENT;
                goto cleanup;
            }
            candidate->parts[0].draw_sections = draw_sections;
            candidate->parts[0].draw_section_count = render.section_count;
            draw_sections = NULL;
            *out_mesh = candidate;
        }
        else if (candidate != NULL)
        {
            henka_mesh_destroy(candidate);
        }
    }

cleanup:
    henka_free(draw_sections);
    henka_free(model_indices);
    henka_free(model_vertices);
    henka_free(render_sections);
    henka_free(render_indices);
    henka_free(render_vertices);
    return result;
}

static henka_result henka_mesh_compose_authoring_parts(
    henka_engine* engine,
    henka_mesh** parts,
    size_t part_count,
    henka_mesh** out_mesh)
{
    henka_mesh* composite;
    size_t index;

    if (engine == NULL || parts == NULL || out_mesh == NULL || *out_mesh != NULL ||
        part_count < 2U || part_count > HENKA_MESH_MAX_PRIMITIVE_PARTS)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    composite = henka_calloc(1U, sizeof(*composite));
    if (composite == NULL)
    {
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    composite->renderer = engine->renderer;
    composite->part_count = (uint32_t)part_count;
    for (index = 0U; index < part_count; ++index)
    {
        if (parts[index] == NULL || parts[index]->part_count != 1U ||
            parts[index]->parts[0].backend_data == NULL)
        {
            henka_free(composite);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    for (index = 0U; index < part_count; ++index)
    {
        composite->parts[index] = parts[index]->parts[0];
        composite->parts[index].material_region_min = parts[index]->material_region_min;
        composite->parts[index].material_region_max = parts[index]->material_region_max;
        composite->parts[index].backend_data = parts[index]->backend_data;
        parts[index]->backend_data = NULL;
        parts[index]->parts[0].backend_data = NULL;
        parts[index]->parts[0].draw_sections = NULL;
        parts[index]->parts[0].draw_section_count = 0U;
        henka_free(parts[index]);
        parts[index] = NULL;
    }
    composite->primitive = composite->parts[0].primitive;
    composite->vertex_count = composite->parts[0].vertex_count;
    composite->index_count = composite->parts[0].index_count;
    composite->material_region_min = composite->parts[0].material_region_min;
    composite->material_region_max = composite->parts[0].material_region_max;
    composite->backend_data = composite->parts[0].backend_data;
    for (index = 1U; index < part_count; ++index)
    {
        if (composite->parts[index].material_region_min < composite->material_region_min)
        {
            composite->material_region_min = composite->parts[index].material_region_min;
        }
        if (composite->parts[index].material_region_max > composite->material_region_max)
        {
            composite->material_region_max = composite->parts[index].material_region_max;
        }
    }
    *out_mesh = composite;
    return HENKA_SUCCESS;
}

henka_result henka_mesh_create_from_authoring_mesh(
    henka_engine* engine,
    const henka_authoring_mesh* source,
    henka_mesh** out_mesh)
{
    henka_authoring_mesh_counts counts;
    henka_authoring_mesh_desc desc;
    henka_mesh* parts[HENKA_MESH_MAX_PRIMITIVE_PARTS] = {NULL, NULL, NULL};
    size_t part_count = 0U;
    size_t vertex_slot;
    size_t edge_slot;
    size_t loose_edge_count = 0U;
    size_t isolated_count = 0U;
    henka_result result;

    if (out_mesh == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (*out_mesh != NULL || engine == NULL || source == NULL || !henka_authoring_mesh_validate(source))
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    counts = henka_authoring_mesh_get_counts(source);
    desc = henka_authoring_mesh_get_desc(source);
    for (edge_slot = 0U; edge_slot < desc.max_edges; ++edge_slot)
    {
        henka_authoring_edge_id edge_id;
        if (henka_authoring_mesh_get_edge_id_at(source, edge_slot, &edge_id) == HENKA_SUCCESS &&
            henka_authoring_mesh_get_edge_face_count(source, edge_id) == 0U)
        {
            ++loose_edge_count;
        }
    }
    for (vertex_slot = 0U; vertex_slot < desc.max_vertices; ++vertex_slot)
    {
        henka_authoring_vertex_id vertex_id;
        if (henka_authoring_mesh_get_vertex_id_at(source, vertex_slot, &vertex_id) == HENKA_SUCCESS &&
            henka_authoring_mesh_get_vertex_edge_count(source, vertex_id) == 0U &&
            !henka_authoring_vertex_is_face_referenced(source, vertex_id))
        {
            ++isolated_count;
        }
    }
    if (counts.faces > 0U)
    {
        result = henka_mesh_create_from_authoring_surface_source(engine, source, &parts[part_count]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        ++part_count;
    }
    if (loose_edge_count > 0U)
    {
        result = henka_mesh_create_from_authoring_loose_source(
            engine, source, counts, HENKA_MESH_PRIMITIVE_LINES, &parts[part_count]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        ++part_count;
    }
    if (isolated_count > 0U)
    {
        result = henka_mesh_create_from_authoring_loose_source(
            engine, source, counts, HENKA_MESH_PRIMITIVE_POINTS, &parts[part_count]);
        if (result != HENKA_SUCCESS)
        {
            goto cleanup;
        }
        ++part_count;
    }
    if (part_count == 0U)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (part_count == 1U)
    {
        *out_mesh = parts[0];
        parts[0] = NULL;
        return HENKA_SUCCESS;
    }
    result = henka_mesh_compose_authoring_parts(engine, parts, part_count, out_mesh);

cleanup:
    for (vertex_slot = 0U; vertex_slot < HENKA_MESH_MAX_PRIMITIVE_PARTS; ++vertex_slot)
    {
        if (parts[vertex_slot] != NULL)
        {
            henka_mesh_destroy(parts[vertex_slot]);
        }
    }
    return result;
}

henka_result henka_mesh_create_from_obj(henka_engine* engine, const char* path, henka_mesh** out_mesh)
{
    henka_model_data model;
    henka_result result;

    if (engine == NULL || path == NULL || out_mesh == NULL || *out_mesh != NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    memset(&model, 0, sizeof(model));
    result = henka_model_data_load_obj(path, &model);
    if (result != HENKA_SUCCESS)
    {
        return result;
    }

    result = henka_mesh_create_from_model_data(engine, &model, out_mesh);
    henka_model_data_destroy(&model);
    return result;
}
