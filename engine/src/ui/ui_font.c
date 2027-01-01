#include "ui_font_internal.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <henka/memory.h>

#include "../core/checked.h"
#include "../core/sha256_internal.h"

#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wconversion"
#pragma GCC diagnostic ignored "-Wsign-conversion"
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STBRP_STATIC
#define STB_RECT_PACK_IMPLEMENTATION
#include <stb_rect_pack.h>
#define STBTT_STATIC
#define STBTT_malloc(size, user_data) ((void)(user_data), henka_malloc(size))
#define STBTT_free(pointer, user_data) ((void)(user_data), henka_free(pointer))
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb_truetype.h>
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

#define HENKA_UI_FONT_MAX_SFNT_TABLES 64U
#define HENKA_UI_FONT_ATLAS_PADDING 1U
#define HENKA_UI_FONT_FALLBACK_CODEPOINT ((uint32_t)'?')

struct henka_ui_font_resource
{
    uint8_t* source_bytes;
    size_t source_size;
    stbtt_fontinfo stb_font;
    henka_ui_font_info info;
    henka_ui_font_glyph_info* glyphs;
    uint8_t* atlas;
};

struct henka_ui_font_raster_profile
{
    henka_ui_font_raster_profile_desc desc;
    henka_ui_font_resource* fonts[HENKA_UI_FONT_APP_SCALE_COUNT];
    henka_ui_font_raster_profile_info entries[HENKA_UI_FONT_APP_SCALE_COUNT];
};

bool henka_ui_font_sha256_hex(const void* bytes, size_t byte_count, char out_hex[65U])
{
    henka_sha256_state state;
    if (out_hex == NULL || (bytes == NULL && byte_count > 0U) ||
        byte_count > HENKA_UI_FONT_MAX_SOURCE_BYTES)
        return false;
    return henka_sha256_init(&state) && henka_sha256_update(&state, bytes, byte_count) &&
        henka_sha256_final(&state, out_hex);
}

static bool henka_ui_font_glyph_set_sha256_hex(
    const henka_ui_font_resource* resource,
    char out_hex[65U])
{
    uint8_t canonical_codepoints[HENKA_UI_FONT_MAX_GLYPHS * 4U];
    size_t index;

    if (resource == NULL || out_hex == NULL || resource->glyphs == NULL ||
        resource->info.glyph_count == 0U ||
        resource->info.glyph_count > HENKA_UI_FONT_MAX_GLYPHS)
    {
        return false;
    }
    for (index = 0U; index < resource->info.glyph_count; ++index)
    {
        const uint32_t codepoint = resource->glyphs[index].codepoint;
        canonical_codepoints[index * 4U] = (uint8_t)(codepoint >> 24U);
        canonical_codepoints[index * 4U + 1U] = (uint8_t)(codepoint >> 16U);
        canonical_codepoints[index * 4U + 2U] = (uint8_t)(codepoint >> 8U);
        canonical_codepoints[index * 4U + 3U] = (uint8_t)codepoint;
    }
    return henka_ui_font_sha256_hex(
        canonical_codepoints, resource->info.glyph_count * 4U, out_hex);
}

bool henka_ui_font_atlas_key_equal(
    const henka_ui_font_atlas_key* left,
    const henka_ui_font_atlas_key* right)
{
    return left != NULL && right != NULL &&
        strcmp(left->font_sha256_hex, right->font_sha256_hex) == 0 &&
        strcmp(left->glyph_set_sha256_hex, right->glyph_set_sha256_hex) == 0 &&
        left->app_scale_percent == right->app_scale_percent &&
        left->output_scale_numerator == right->output_scale_numerator &&
        left->output_scale_denominator == right->output_scale_denominator &&
        left->raster_pixel_height == right->raster_pixel_height &&
        left->atlas_width == right->atlas_width &&
        left->atlas_height == right->atlas_height &&
        left->graphics_context_identity == right->graphics_context_identity;
}

void henka_ui_font_set_diagnostic(
    henka_ui_font_diagnostic* diagnostic,
    henka_ui_font_stage stage,
    const char* identity,
    const char* message)
{
    if (diagnostic == NULL)
    {
        return;
    }
    memset(diagnostic, 0, sizeof(*diagnostic));
    diagnostic->stage = stage;
    if (identity != NULL)
    {
        size_t length = 0U;
        while (length < HENKA_UI_FONT_MAX_IDENTITY_BYTES && identity[length] != '\0')
        {
            ++length;
        }
        memcpy(diagnostic->identity, identity, length);
        diagnostic->identity[length] = '\0';
    }
    if (message != NULL)
    {
        (void)snprintf(diagnostic->message, sizeof(diagnostic->message), "%s", message);
    }
}

bool henka_ui_font_identity_valid(const char* identity)
{
    size_t index = 0U;
    if (identity == NULL || identity[0] == '\0')
    {
        return false;
    }
    while (index <= HENKA_UI_FONT_MAX_IDENTITY_BYTES && identity[index] != '\0')
    {
        const unsigned char character = (unsigned char)identity[index];
        if (character < 0x21U || character > 0x7eU)
        {
            return false;
        }
        ++index;
    }
    return index > 0U && index <= HENKA_UI_FONT_MAX_IDENTITY_BYTES && identity[index] == '\0';
}

static int henka_ui_font_hex_value(char value)
{
    if (value >= '0' && value <= '9')
    {
        return value - '0';
    }
    value = (char)toupper((unsigned char)value);
    if (value >= 'A' && value <= 'F')
    {
        return 10 + value - 'A';
    }
    return -1;
}

bool henka_ui_font_hash_hex_valid(const char* hash_hex)
{
    size_t index;
    if (hash_hex == NULL)
    {
        return false;
    }
    for (index = 0U; index <= 64U; ++index)
    {
        if (index == 64U)
        {
            return hash_hex[index] == '\0';
        }
        if (hash_hex[index] == '\0')
        {
            return false;
        }
        if (henka_ui_font_hex_value(hash_hex[index]) < 0)
        {
            return false;
        }
    }
    return false;
}

bool henka_ui_font_hash_matches(const char* expected, const char* actual)
{
    size_t index;
    if (!henka_ui_font_hash_hex_valid(expected) || !henka_ui_font_hash_hex_valid(actual))
    {
        return false;
    }
    for (index = 0U; index < 64U; ++index)
    {
        const int value = henka_ui_font_hex_value(expected[index]);
        if (value < 0 ||
            (char)toupper((unsigned char)expected[index]) !=
                (char)toupper((unsigned char)actual[index]))
        {
            return false;
        }
    }
    return true;
}

static uint32_t henka_ui_font_read_be16(const uint8_t* bytes)
{
    return ((uint32_t)bytes[0] << 8U) | (uint32_t)bytes[1];
}

static uint32_t henka_ui_font_read_be32_at(const uint8_t* bytes)
{
    return ((uint32_t)bytes[0] << 24U) |
        ((uint32_t)bytes[1] << 16U) |
        ((uint32_t)bytes[2] << 8U) |
        (uint32_t)bytes[3];
}

static bool henka_ui_font_sfnt_table_present(
    const uint8_t* bytes,
    size_t source_size,
    const char tag[4])
{
    const uint32_t table_count = henka_ui_font_read_be16(&bytes[4U]);
    size_t index;
    for (index = 0U; index < table_count; ++index)
    {
        const size_t record_offset = 12U + index * 16U;
        if (memcmp(&bytes[record_offset], tag, 4U) == 0)
        {
            const uint32_t table_offset = henka_ui_font_read_be32_at(&bytes[record_offset + 8U]);
            const uint32_t table_size = henka_ui_font_read_be32_at(&bytes[record_offset + 12U]);
            return (size_t)table_offset <= source_size &&
                (size_t)table_size <= source_size - (size_t)table_offset;
        }
    }
    return false;
}

static bool henka_ui_font_sfnt_directory_valid(const uint8_t* bytes, size_t source_size)
{
    uint32_t table_count;
    size_t directory_size;
    size_t index;

    if (bytes == NULL || source_size < 12U ||
        (henka_ui_font_read_be32_at(bytes) != 0x00010000U && memcmp(bytes, "true", 4U) != 0))
    {
        return false;
    }
    table_count = henka_ui_font_read_be16(&bytes[4U]);
    if (table_count == 0U || table_count > HENKA_UI_FONT_MAX_SFNT_TABLES ||
        !henka_checked_size_multiply((size_t)table_count, 16U, &directory_size) ||
        directory_size > source_size - 12U)
    {
        return false;
    }
    for (index = 0U; index < table_count; ++index)
    {
        const size_t record_offset = 12U + index * 16U;
        const uint32_t table_offset = henka_ui_font_read_be32_at(&bytes[record_offset + 8U]);
        const uint32_t table_size = henka_ui_font_read_be32_at(&bytes[record_offset + 12U]);
        if ((size_t)table_offset > source_size ||
            (size_t)table_size > source_size - (size_t)table_offset)
        {
            return false;
        }
    }
    return !henka_ui_font_sfnt_table_present(bytes, source_size, "fvar") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "cmap") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "glyf") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "head") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "hhea") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "hmtx") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "loca") &&
        henka_ui_font_sfnt_table_present(bytes, source_size, "maxp");
}

static bool henka_ui_font_codepoint_valid(uint32_t codepoint)
{
    return codepoint <= 0x10ffffU && !(codepoint >= 0xd800U && codepoint <= 0xdfffU);
}

static int32_t henka_ui_font_find_glyph_position(
    const henka_ui_font_resource* resource,
    uint32_t codepoint)
{
    size_t index;
    for (index = 0U; index < resource->info.glyph_count; ++index)
    {
        if (resource->glyphs[index].codepoint == codepoint)
        {
            return (int32_t)index;
        }
    }
    return -1;
}

henka_result henka_ui_font_resource_create_from_asset(
    const henka_ui_font_asset_desc* asset,
    henka_ui_font_resource** out_resource,
    henka_ui_font_diagnostic* out_diagnostic)
{
    char actual_sha256[65U];
    henka_ui_font_desc font_desc;

    henka_ui_font_set_diagnostic(
        out_diagnostic,
        HENKA_UI_FONT_STAGE_NONE,
        asset != NULL ? asset->asset_identity : NULL,
        NULL);
    if (asset == NULL || out_resource == NULL || *out_resource != NULL ||
        asset->bytes == NULL || asset->byte_count == 0U)
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic,
            HENKA_UI_FONT_STAGE_ARGUMENT,
            asset != NULL ? asset->asset_identity : NULL,
            "font asset resource arguments or byte span are invalid");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (asset->byte_count > HENKA_UI_FONT_MAX_SOURCE_BYTES)
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic,
            HENKA_UI_FONT_STAGE_SOURCE_LIMIT,
            asset->asset_identity,
            "font asset exceeds the 2 MiB source limit");
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_ui_font_identity_valid(asset->asset_identity))
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic,
            HENKA_UI_FONT_STAGE_IDENTITY,
            NULL,
            "font asset identity must be bounded printable ASCII");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_ui_font_hash_hex_valid(asset->expected_sha256_hex) ||
        !henka_ui_font_sha256_hex(asset->bytes, asset->byte_count, actual_sha256) ||
        !henka_ui_font_hash_matches(asset->expected_sha256_hex, actual_sha256))
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic,
            HENKA_UI_FONT_STAGE_HASH,
            asset->asset_identity,
            "font asset bytes do not match the pinned SHA-256 identity");
        return HENKA_ERROR_ASSET_SOURCE;
    }

    memset(&font_desc, 0, sizeof(font_desc));
    font_desc.source_bytes = asset->bytes;
    font_desc.source_size = asset->byte_count;
    font_desc.identity = asset->asset_identity;
    font_desc.verified_sha256_hex = actual_sha256;
    font_desc.required_codepoints = asset->required_codepoints;
    font_desc.required_codepoint_count = asset->required_codepoint_count;
    font_desc.raster_pixel_height = asset->raster_pixel_height;
    font_desc.atlas_width = asset->atlas_width;
    font_desc.atlas_height = asset->atlas_height;
    return henka_ui_font_resource_create(&font_desc, out_resource, out_diagnostic);
}

void henka_ui_font_resource_destroy(henka_ui_font_resource* resource)
{
    if (resource == NULL)
    {
        return;
    }
    henka_free(resource->atlas);
    henka_free(resource->glyphs);
    henka_free(resource->source_bytes);
    henka_free(resource);
}

henka_result henka_ui_font_resource_create(
    const henka_ui_font_desc* desc,
    henka_ui_font_resource** out_resource,
    henka_ui_font_diagnostic* out_diagnostic)
{
    henka_ui_font_resource* candidate = NULL;
    stbrp_rect* rectangles = NULL;
    stbrp_node* pack_nodes = NULL;
    size_t rectangle_bytes;
    size_t glyph_bytes;
    size_t node_bytes;
    size_t atlas_bytes;
    size_t index;
    bool has_fallback = false;
    float raster_scale;
    int ascent_units;
    int descent_units;
    int line_gap_units;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_NONE, NULL, NULL);
    if (desc == NULL || out_resource == NULL || *out_resource != NULL ||
        desc->source_bytes == NULL || desc->source_size == 0U ||
        desc->required_codepoints == NULL || desc->required_codepoint_count == 0U ||
        desc->raster_pixel_height == 0U || desc->raster_pixel_height > 256U ||
        desc->atlas_width == 0U || desc->atlas_height == 0U)
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic, HENKA_UI_FONT_STAGE_ARGUMENT, desc != NULL ? desc->identity : NULL,
            "font resource arguments are invalid");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (desc->source_size > HENKA_UI_FONT_MAX_SOURCE_BYTES)
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_SOURCE_LIMIT,
            desc->identity, "font source exceeds the 2 MiB limit");
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_ui_font_identity_valid(desc->identity))
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_IDENTITY,
            NULL, "font identity must be bounded printable ASCII");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (desc->required_codepoint_count > HENKA_UI_FONT_MAX_GLYPHS)
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_GLYPH_SET,
            desc->identity, "required glyph set exceeds the 512-glyph limit");
        return HENKA_ERROR_LIMIT;
    }
    if (desc->atlas_width > HENKA_UI_FONT_MAX_ATLAS_DIMENSION ||
        desc->atlas_height > HENKA_UI_FONT_MAX_ATLAS_DIMENSION ||
        !henka_checked_size_multiply((size_t)desc->atlas_width, (size_t)desc->atlas_height, &atlas_bytes))
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_ATLAS_DIMENSIONS,
            desc->identity, "font atlas dimensions exceed the 2048-by-2048 limit");
        return HENKA_ERROR_LIMIT;
    }
    if (!henka_ui_font_hash_hex_valid(desc->verified_sha256_hex))
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_HASH,
            desc->identity, "font bytes must be hash-verified by the application bootstrap before parsing");
        return HENKA_ERROR_ASSET_SOURCE;
    }
    if (!henka_ui_font_sfnt_directory_valid(desc->source_bytes, desc->source_size))
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_PARSE,
            desc->identity, "font is not a bounded static TrueType SFNT");
        return HENKA_ERROR_ASSET_SOURCE;
    }

    candidate = (henka_ui_font_resource*)henka_calloc(1U, sizeof(*candidate));
    if (candidate == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto allocation_failure;
    }
    candidate->source_bytes = (uint8_t*)henka_malloc(desc->source_size);
    if (candidate->source_bytes == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto allocation_failure;
    }
    memcpy(candidate->source_bytes, desc->source_bytes, desc->source_size);
    candidate->source_size = desc->source_size;
    if (!stbtt_InitFont(&candidate->stb_font, candidate->source_bytes, 0))
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_PARSE,
            desc->identity, "pinned stb_truetype rejected the verified font bytes");
        result = HENKA_ERROR_ASSET_SOURCE;
        goto failure;
    }
    if (!henka_checked_size_multiply(desc->required_codepoint_count,
            sizeof(*candidate->glyphs), &glyph_bytes) ||
        !henka_checked_size_multiply(desc->required_codepoint_count,
            sizeof(*rectangles), &rectangle_bytes) ||
        !henka_checked_size_multiply(desc->atlas_width, sizeof(*pack_nodes), &node_bytes))
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_ALLOCATION,
            desc->identity, "font allocation size overflow");
        result = HENKA_ERROR_LIMIT;
        goto failure;
    }
    candidate->glyphs = (henka_ui_font_glyph_info*)henka_calloc(1U, glyph_bytes);
    rectangles = (stbrp_rect*)henka_calloc(1U, rectangle_bytes);
    pack_nodes = (stbrp_node*)henka_malloc(node_bytes);
    candidate->atlas = (uint8_t*)henka_calloc(1U, atlas_bytes);
    if (candidate->glyphs == NULL || rectangles == NULL || pack_nodes == NULL || candidate->atlas == NULL)
    {
        result = HENKA_ERROR_OUT_OF_MEMORY;
        goto allocation_failure;
    }

    raster_scale = stbtt_ScaleForPixelHeight(&candidate->stb_font, (float)desc->raster_pixel_height);
    if (!isfinite(raster_scale) || raster_scale <= 0.0f)
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_PARSE,
            desc->identity, "font raster scale is invalid");
        result = HENKA_ERROR_ASSET_SOURCE;
        goto failure;
    }
    stbtt_GetFontVMetrics(&candidate->stb_font, &ascent_units, &descent_units, &line_gap_units);
    candidate->info.ascent = (float)ascent_units * raster_scale;
    candidate->info.descent = (float)descent_units * raster_scale;
    candidate->info.line_gap = (float)line_gap_units * raster_scale;
    candidate->info.line_height = candidate->info.ascent - candidate->info.descent + candidate->info.line_gap;
    if (!isfinite(candidate->info.ascent) || !isfinite(candidate->info.descent) ||
        !isfinite(candidate->info.line_gap) || !isfinite(candidate->info.line_height) ||
        candidate->info.ascent <= 0.0f || candidate->info.descent >= 0.0f ||
        candidate->info.line_height <= 0.0f)
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_PARSE,
            desc->identity, "font vertical metrics are invalid");
        result = HENKA_ERROR_ASSET_SOURCE;
        goto failure;
    }
    candidate->info.glyph_count = desc->required_codepoint_count;
    candidate->info.raster_pixel_height = desc->raster_pixel_height;
    candidate->info.atlas_width = desc->atlas_width;
    candidate->info.atlas_height = desc->atlas_height;
    (void)snprintf(candidate->info.identity, sizeof(candidate->info.identity), "%s", desc->identity);
    (void)snprintf(candidate->info.sha256_hex, sizeof(candidate->info.sha256_hex), "%s",
        desc->verified_sha256_hex);

    for (index = 0U; index < desc->required_codepoint_count; ++index)
    {
        const uint32_t codepoint = desc->required_codepoints[index];
        int advance_units;
        int bearing_units;
        int bitmap_x0;
        int bitmap_y0;
        int bitmap_x1;
        int bitmap_y1;
        int bitmap_width;
        int bitmap_height;
        size_t previous;

        if (!henka_ui_font_codepoint_valid(codepoint))
        {
            henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_GLYPH_SET,
                desc->identity, "required glyph set contains an invalid Unicode scalar");
            result = HENKA_ERROR_ASSET_SOURCE;
            goto failure;
        }
        for (previous = 0U; previous < index; ++previous)
        {
            if (desc->required_codepoints[previous] == codepoint)
            {
                henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_GLYPH_SET,
                    desc->identity, "required glyph set contains duplicate codepoints");
                result = HENKA_ERROR_ASSET_SOURCE;
                goto failure;
            }
        }
        if (codepoint == HENKA_UI_FONT_FALLBACK_CODEPOINT)
        {
            has_fallback = true;
        }
        candidate->glyphs[index].codepoint = codepoint;
        candidate->glyphs[index].glyph_index =
            (uint32_t)stbtt_FindGlyphIndex(&candidate->stb_font, (int)codepoint);
        if (candidate->glyphs[index].glyph_index == 0U)
        {
            henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_GLYPH_SET,
                desc->identity, "font is missing a required UI glyph");
            result = HENKA_ERROR_ASSET_SOURCE;
            goto failure;
        }
        stbtt_GetCodepointHMetrics(&candidate->stb_font, (int)codepoint, &advance_units, &bearing_units);
        stbtt_GetCodepointBitmapBox(&candidate->stb_font, (int)codepoint,
            raster_scale, raster_scale, &bitmap_x0, &bitmap_y0, &bitmap_x1, &bitmap_y1);
        bitmap_width = bitmap_x1 - bitmap_x0;
        bitmap_height = bitmap_y1 - bitmap_y0;
        if (bitmap_width < 0 || bitmap_height < 0 || bitmap_width > (int)desc->atlas_width - 2 ||
            bitmap_height > (int)desc->atlas_height - 2)
        {
            henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_ATLAS_PACK,
                desc->identity, "required glyph exceeds the configured atlas dimensions");
            result = HENKA_ERROR_LIMIT;
            goto failure;
        }
        candidate->glyphs[index].advance_x = (float)advance_units * raster_scale;
        candidate->glyphs[index].bearing_x = (float)bearing_units * raster_scale;
        candidate->glyphs[index].bitmap_x = (float)bitmap_x0;
        candidate->glyphs[index].bitmap_y = (float)bitmap_y0;
        candidate->glyphs[index].bitmap_width = (uint32_t)bitmap_width;
        candidate->glyphs[index].bitmap_height = (uint32_t)bitmap_height;
        rectangles[index].id = (int)index;
        rectangles[index].w = (stbrp_coord)((bitmap_width > 0 ? bitmap_width : 1) + 2);
        rectangles[index].h = (stbrp_coord)((bitmap_height > 0 ? bitmap_height : 1) + 2);
    }
    if (!has_fallback)
    {
        henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_GLYPH_SET,
            desc->identity, "required glyph set must include the visible '?' fallback");
        result = HENKA_ERROR_ASSET_SOURCE;
        goto failure;
    }

    {
        stbrp_context pack_context;
        stbrp_init_target(&pack_context, (int)desc->atlas_width, (int)desc->atlas_height,
            pack_nodes, (int)desc->atlas_width);
        if (!stbrp_pack_rects(&pack_context, rectangles, (int)desc->required_codepoint_count))
        {
            henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_ATLAS_PACK,
                desc->identity, "required glyph set does not fit the bounded atlas");
            result = HENKA_ERROR_LIMIT;
            goto failure;
        }
    }
    for (index = 0U; index < desc->required_codepoint_count; ++index)
    {
        henka_ui_font_glyph_info* glyph = &candidate->glyphs[index];
        glyph->atlas_x = (uint32_t)rectangles[index].x + HENKA_UI_FONT_ATLAS_PADDING;
        glyph->atlas_y = (uint32_t)rectangles[index].y + HENKA_UI_FONT_ATLAS_PADDING;
        if (glyph->bitmap_width > 0U && glyph->bitmap_height > 0U)
        {
            const size_t atlas_offset = (size_t)glyph->atlas_y * (size_t)desc->atlas_width + (size_t)glyph->atlas_x;
            stbtt_MakeCodepointBitmap(&candidate->stb_font,
                &candidate->atlas[atlas_offset],
                (int)glyph->bitmap_width,
                (int)glyph->bitmap_height,
                (int)desc->atlas_width,
                raster_scale,
                raster_scale,
                (int)glyph->codepoint);
        }
    }

    henka_free(pack_nodes);
    henka_free(rectangles);
    henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_NONE, desc->identity, NULL);
    *out_resource = candidate;
    return HENKA_SUCCESS;

allocation_failure:
    henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_ALLOCATION,
        desc->identity, "font resource allocation failed");
    henka_ui_font_resource_destroy(candidate);
    henka_free(pack_nodes);
    henka_free(rectangles);
    return result;

failure:
    henka_ui_font_resource_destroy(candidate);
    henka_free(pack_nodes);
    henka_free(rectangles);
    return result;
}

bool henka_ui_font_resource_get_info(
    const henka_ui_font_resource* resource,
    henka_ui_font_info* out_info)
{
    if (resource == NULL || out_info == NULL)
    {
        return false;
    }
    *out_info = resource->info;
    return true;
}

bool henka_ui_font_resource_get_glyph(
    const henka_ui_font_resource* resource,
    uint32_t codepoint,
    henka_ui_font_glyph_info* out_glyph)
{
    const int32_t index = resource != NULL ? henka_ui_font_find_glyph_position(resource, codepoint) : -1;
    if (index < 0 || out_glyph == NULL)
    {
        return false;
    }
    *out_glyph = resource->glyphs[(size_t)index];
    return true;
}

bool henka_ui_font_resource_get_kerning(
    const henka_ui_font_resource* resource,
    uint32_t left_glyph_index,
    uint32_t right_glyph_index,
    float* out_kerning)
{
    float scale;
    int units;
    if (resource == NULL || out_kerning == NULL || left_glyph_index >= (uint32_t)resource->stb_font.numGlyphs ||
        right_glyph_index >= (uint32_t)resource->stb_font.numGlyphs)
    {
        return false;
    }
    scale = stbtt_ScaleForPixelHeight(&resource->stb_font, (float)resource->info.raster_pixel_height);
    units = stbtt_GetGlyphKernAdvance(
        &resource->stb_font, (int)left_glyph_index, (int)right_glyph_index);
    *out_kerning = (float)units * scale;
    return isfinite(*out_kerning);
}

const uint8_t* henka_ui_font_resource_get_atlas(
    const henka_ui_font_resource* resource,
    uint32_t* out_width,
    uint32_t* out_height)
{
    if (out_width != NULL)
    {
        *out_width = resource != NULL ? resource->info.atlas_width : 0U;
    }
    if (out_height != NULL)
    {
        *out_height = resource != NULL ? resource->info.atlas_height : 0U;
    }
    return resource != NULL ? resource->atlas : NULL;
}

static int32_t henka_ui_font_profile_scale_index(uint16_t app_scale_percent)
{
    switch (app_scale_percent)
    {
        case 100U: return 0;
        case 125U: return 1;
        case 150U: return 2;
        case 200U: return 3;
        default: return -1;
    }
}

bool henka_ui_font_app_scale_is_supported(uint16_t app_scale_percent)
{
    return henka_ui_font_profile_scale_index(app_scale_percent) >= 0;
}

static bool henka_ui_font_profile_raster_height(
    uint32_t base_pixel_height,
    uint16_t app_scale_percent,
    uint32_t output_numerator,
    uint32_t output_denominator,
    uint32_t* out_pixel_height)
{
    uint64_t numerator;
    uint64_t denominator;
    uint64_t rounded;

    if (out_pixel_height == NULL || base_pixel_height == 0U ||
        output_numerator == 0U || output_denominator == 0U)
    {
        return false;
    }
    numerator = (uint64_t)base_pixel_height * (uint64_t)app_scale_percent *
        (uint64_t)output_numerator;
    denominator = (uint64_t)100U * (uint64_t)output_denominator;
    if (denominator == 0U || numerator > UINT64_MAX - denominator / 2U)
    {
        return false;
    }
    rounded = (numerator + denominator / 2U) / denominator;
    if (rounded == 0U || rounded > 256U)
    {
        return false;
    }
    *out_pixel_height = (uint32_t)rounded;
    return true;
}

static henka_result henka_ui_font_resource_create_raster_variant(
    const henka_ui_font_resource* source,
    uint32_t raster_pixel_height,
    uint32_t atlas_width,
    uint32_t atlas_height,
    henka_ui_font_resource** out_resource,
    henka_ui_font_diagnostic* out_diagnostic)
{
    henka_ui_font_desc desc;
    uint32_t* codepoints = NULL;
    size_t codepoint_bytes;
    size_t index;
    henka_result result;

    if (source == NULL || out_resource == NULL || *out_resource != NULL ||
        source->info.glyph_count == 0U ||
        !henka_checked_size_multiply(
            source->info.glyph_count, sizeof(*codepoints), &codepoint_bytes))
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic, HENKA_UI_FONT_STAGE_RASTER_PROFILE,
            source != NULL ? source->info.identity : NULL,
            "font raster variant arguments are invalid");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    codepoints = (uint32_t*)henka_malloc(codepoint_bytes);
    if (codepoints == NULL)
    {
        henka_ui_font_set_diagnostic(
            out_diagnostic, HENKA_UI_FONT_STAGE_ALLOCATION, source->info.identity,
            "font raster variant codepoint allocation failed");
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (index = 0U; index < source->info.glyph_count; ++index)
    {
        codepoints[index] = source->glyphs[index].codepoint;
    }
    memset(&desc, 0, sizeof(desc));
    desc.source_bytes = source->source_bytes;
    desc.source_size = source->source_size;
    desc.identity = source->info.identity;
    desc.verified_sha256_hex = source->info.sha256_hex;
    desc.required_codepoints = codepoints;
    desc.required_codepoint_count = source->info.glyph_count;
    desc.raster_pixel_height = raster_pixel_height;
    desc.atlas_width = atlas_width;
    desc.atlas_height = atlas_height;
    result = henka_ui_font_resource_create(&desc, out_resource, out_diagnostic);
    henka_free(codepoints);
    return result;
}

henka_result henka_ui_font_raster_profile_create(
    const henka_ui_font_resource* font,
    const henka_ui_font_raster_profile_desc* desc,
    henka_ui_font_raster_profile** out_profile,
    henka_ui_font_diagnostic* out_diagnostic)
{
    static const uint16_t app_scales[HENKA_UI_FONT_APP_SCALE_COUNT] =
        {100U, 125U, 150U, 200U};
    henka_ui_font_raster_profile* candidate = NULL;
    henka_ui_font_info base_info;
    char glyph_set_sha256_hex[65U];
    size_t atlas_bytes;
    size_t total_coverage_bytes = 0U;
    size_t index;
    henka_result result = HENKA_ERROR_INVALID_ARGUMENT;

    henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_NONE,
        font != NULL ? font->info.identity : NULL, NULL);
    if (font == NULL || desc == NULL || out_profile == NULL || *out_profile != NULL ||
        desc->graphics_context_identity == 0U ||
        desc->output_scale_numerator == 0U || desc->output_scale_denominator == 0U ||
        desc->output_scale_numerator > 16U || desc->output_scale_denominator > 16U ||
        (uint64_t)desc->output_scale_numerator * 4U < desc->output_scale_denominator ||
        desc->output_scale_numerator > (uint64_t)desc->output_scale_denominator * 4U ||
        desc->atlas_width == 0U || desc->atlas_height == 0U ||
        desc->atlas_width > HENKA_UI_FONT_MAX_ATLAS_DIMENSION ||
        desc->atlas_height > HENKA_UI_FONT_MAX_ATLAS_DIMENSION ||
        !henka_checked_size_multiply(
            (size_t)desc->atlas_width, (size_t)desc->atlas_height, &atlas_bytes) ||
        !henka_ui_font_resource_get_info(font, &base_info))
    {
        henka_ui_font_set_diagnostic(out_diagnostic,
            HENKA_UI_FONT_STAGE_RASTER_PROFILE,
            font != NULL ? font->info.identity : NULL,
            "font raster profile arguments or output scale are invalid");
        return HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (!henka_checked_size_multiply(atlas_bytes, HENKA_UI_FONT_APP_SCALE_COUNT,
            &total_coverage_bytes) || total_coverage_bytes > (size_t)16U * 1024U * 1024U)
    {
        henka_ui_font_set_diagnostic(out_diagnostic,
            HENKA_UI_FONT_STAGE_ATLAS_DIMENSIONS, base_info.identity,
            "four-scale font profile exceeds the 16 MiB coverage budget");
        return HENKA_ERROR_LIMIT;
    }
    candidate = (henka_ui_font_raster_profile*)henka_calloc(1U, sizeof(*candidate));
    if (candidate == NULL)
    {
        henka_ui_font_set_diagnostic(out_diagnostic,
            HENKA_UI_FONT_STAGE_ALLOCATION, base_info.identity,
            "font raster profile allocation failed");
        return HENKA_ERROR_OUT_OF_MEMORY;
    }
    candidate->desc = *desc;
    if (!henka_ui_font_glyph_set_sha256_hex(font, glyph_set_sha256_hex))
    {
        henka_ui_font_set_diagnostic(out_diagnostic,
            HENKA_UI_FONT_STAGE_GLYPH_SET, base_info.identity,
            "could not derive the bounded glyph repertoire identity");
        result = HENKA_ERROR_ASSET_SOURCE;
        goto failure;
    }
    for (index = 0U; index < HENKA_UI_FONT_APP_SCALE_COUNT; ++index)
    {
        uint32_t raster_pixel_height;
        henka_ui_font_atlas_key* key = &candidate->entries[index].key;

        if (!henka_ui_font_profile_raster_height(
                base_info.raster_pixel_height, app_scales[index],
                desc->output_scale_numerator, desc->output_scale_denominator,
                &raster_pixel_height))
        {
            henka_ui_font_set_diagnostic(out_diagnostic,
                HENKA_UI_FONT_STAGE_RASTER_PROFILE, base_info.identity,
                "effective glyph raster height is outside the supported 1-256 pixel range");
            result = HENKA_ERROR_LIMIT;
            goto failure;
        }
        result = henka_ui_font_resource_create_raster_variant(
            font, raster_pixel_height, desc->atlas_width, desc->atlas_height,
            &candidate->fonts[index], out_diagnostic);
        if (result != HENKA_SUCCESS)
        {
            goto failure;
        }
        (void)snprintf(key->font_sha256_hex, sizeof(key->font_sha256_hex),
            "%s", base_info.sha256_hex);
        (void)snprintf(key->glyph_set_sha256_hex,
            sizeof(key->glyph_set_sha256_hex), "%s", glyph_set_sha256_hex);
        key->app_scale_percent = app_scales[index];
        key->output_scale_numerator = desc->output_scale_numerator;
        key->output_scale_denominator = desc->output_scale_denominator;
        key->raster_pixel_height = raster_pixel_height;
        key->atlas_width = desc->atlas_width;
        key->atlas_height = desc->atlas_height;
        key->graphics_context_identity = desc->graphics_context_identity;
        candidate->entries[index].atlas_width = desc->atlas_width;
        candidate->entries[index].atlas_height = desc->atlas_height;
        candidate->entries[index].coverage_bytes = atlas_bytes;
    }

    *out_profile = candidate;
    henka_ui_font_set_diagnostic(out_diagnostic, HENKA_UI_FONT_STAGE_NONE,
        base_info.identity, NULL);
    return HENKA_SUCCESS;

failure:
    henka_ui_font_raster_profile_destroy(candidate);
    return result;
}

void henka_ui_font_raster_profile_destroy(
    henka_ui_font_raster_profile* profile)
{
    size_t index;
    if (profile == NULL)
    {
        return;
    }
    for (index = 0U; index < HENKA_UI_FONT_APP_SCALE_COUNT; ++index)
    {
        henka_ui_font_resource_destroy(profile->fonts[index]);
    }
    henka_free(profile);
}

size_t henka_ui_font_raster_profile_get_entry_count(
    const henka_ui_font_raster_profile* profile)
{
    size_t count = 0U;
    size_t index;
    if (profile == NULL)
    {
        return 0U;
    }
    for (index = 0U; index < HENKA_UI_FONT_APP_SCALE_COUNT; ++index)
    {
        if (profile->fonts[index] != NULL)
        {
            ++count;
        }
    }
    return count;
}

bool henka_ui_font_raster_profile_get_info(
    const henka_ui_font_raster_profile* profile,
    uint16_t app_scale_percent,
    henka_ui_font_raster_profile_info* out_info)
{
    const int32_t index = henka_ui_font_profile_scale_index(app_scale_percent);
    if (out_info != NULL)
    {
        memset(out_info, 0, sizeof(*out_info));
    }
    if (profile == NULL || out_info == NULL || index < 0 ||
        profile->fonts[(size_t)index] == NULL)
    {
        return false;
    }
    *out_info = profile->entries[(size_t)index];
    return true;
}

const henka_ui_font_resource* henka_ui_font_raster_profile_get_font(
    const henka_ui_font_raster_profile* profile,
    uint16_t app_scale_percent)
{
    const int32_t index = henka_ui_font_profile_scale_index(app_scale_percent);
    return profile != NULL && index >= 0 ? profile->fonts[(size_t)index] : NULL;
}

const uint8_t* henka_ui_font_raster_profile_get_atlas(
    const henka_ui_font_raster_profile* profile,
    uint16_t app_scale_percent,
    uint32_t* out_width,
    uint32_t* out_height)
{
    const henka_ui_font_resource* font =
        henka_ui_font_raster_profile_get_font(profile, app_scale_percent);
    return henka_ui_font_resource_get_atlas(font, out_width, out_height);
}

uint64_t henka_ui_font_raster_profile_get_context_identity(
    const henka_ui_font_raster_profile* profile)
{
    return profile != NULL ? profile->desc.graphics_context_identity : 0U;
}
