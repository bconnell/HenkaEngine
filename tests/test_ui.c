#include "test_suite.h"

#include <float.h>
#include <math.h>
#include <string.h>

#include <henka/ui.h>
#include <henka/ui_icons.h>
#include "../engine/src/ui/ui_internal.h"
#include "../engine/src/core/memory_internal.h"

static void henka_test_ui_theme_is_light_by_default_and_context_local(void)
{
    henka_ui_context* first = NULL;
    henka_ui_context* second = NULL;

    HENKA_TEST_ASSERT(henka_ui_create(&first) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_create(&second) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_get_theme(first) == HENKA_UI_THEME_LIGHT);
    HENKA_TEST_ASSERT(henka_ui_get_theme(second) == HENKA_UI_THEME_LIGHT);

    HENKA_TEST_ASSERT(
        henka_ui_set_theme(first, HENKA_UI_THEME_DARK) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_get_theme(first) == HENKA_UI_THEME_DARK);
    HENKA_TEST_ASSERT(henka_ui_get_theme(second) == HENKA_UI_THEME_LIGHT);

    HENKA_TEST_ASSERT(
        henka_ui_set_theme(
            first,
            (henka_ui_theme)99) == HENKA_ERROR_INVALID_ARGUMENT);

    HENKA_TEST_ASSERT(henka_ui_get_theme(first) == HENKA_UI_THEME_DARK);

    henka_ui_destroy(second);
    henka_ui_destroy(first);
}

static void henka_test_ui_control_chrome_contract(void)
{
    bool toggle_value = false;
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame_desc = {0};
    henka_ui_rect bounds;
    size_t base;

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ui != NULL);
    henka_ui_set_visible(ui, true);

    frame_desc.framebuffer_width = 640;
    frame_desc.framebuffer_height = 480;
    frame_desc.mouse_position = (henka_vec2){600.0f, 440.0f};

    HENKA_TEST_ASSERT(
        henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);

    bounds = (henka_ui_rect){20.0f, 20.0f, 120.0f, 28.0f};
    base = ui->draw_rect_count;
    HENKA_TEST_ASSERT(
        !henka_ui_button(ui, "chrome_button", bounds, "A"));
    HENKA_TEST_ASSERT(ui->draw_rect_count >= base + 5U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 1U].bounds.x, bounds.x, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 1U].bounds.y, bounds.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 1U].bounds.width, bounds.width, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 1U].bounds.height, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 2U].bounds.y,
        bounds.y + bounds.height - 1.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 3U].bounds.width, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 4U].bounds.x,
        bounds.x + bounds.width - 1.0f,
        0.0001f);

    bounds = (henka_ui_rect){20.0f, 60.0f, 120.0f, 24.0f};
    base = ui->draw_rect_count;
    HENKA_TEST_ASSERT(
        !henka_ui_tab(ui, "chrome_tab", bounds, "Tab", true));
    HENKA_TEST_ASSERT(ui->draw_rect_count >= base + 6U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 1U].bounds.y, bounds.y, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 1U].bounds.height, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 5U].bounds.height, 2.0f, 0.0001f);

    bounds = (henka_ui_rect){20.0f, 100.0f, 140.0f, 30.0f};
    base = ui->draw_rect_count;
    HENKA_TEST_ASSERT(
        !henka_ui_toggle(
            ui,
            "chrome_toggle",
            bounds,
            "Grid",
            &toggle_value));
    HENKA_TEST_ASSERT(ui->draw_rect_count >= base + 9U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 3U].bounds.x,
        bounds.x + bounds.width - 42.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 3U].bounds.y,
        bounds.y + (bounds.height - 16.0f) * 0.5f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 3U].bounds.width, 32.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 3U].bounds.height, 1.0f, 0.0001f);

    bounds = (henka_ui_rect){20.0f, 140.0f, 160.0f, 22.0f};
    base = ui->draw_rect_count;
    HENKA_TEST_ASSERT(
        henka_ui_value_row(ui, bounds, "Position", "0.0") ==
        HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ui->draw_rect_count >= base + 7U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 2U].bounds.x,
        bounds.x + bounds.width * 0.38f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 2U].bounds.y,
        bounds.y + 2.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 2U].bounds.height,
        bounds.height - 4.0f,
        0.0001f);

    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

static bool henka_test_ui_rect_color_matches(henka_vec4 actual, henka_vec4 expected)
{
    return
        fabsf(actual.x - expected.x) < 0.0001f &&
        fabsf(actual.y - expected.y) < 0.0001f &&
        fabsf(actual.z - expected.z) < 0.0001f &&
        fabsf(actual.w - expected.w) < 0.0001f;
}

static void henka_test_ui_value_row_keeps_multiline_detail_readable(void)
{
    static const char detail[] =
        "Ground plane covers the central area.\n"
        "It stays editable and centered at origin.\n"
        "Use it to test placement and scale.";
    henka_ui_context* ui = NULL;
    henka_ui_context* reference = NULL;
    henka_ui_frame_desc frame_desc = {0};
    henka_vec4 normal_text_color;
    size_t expected_glyph_pixels;
    size_t actual_glyph_pixels;
    size_t index;
    bool glyphs_inside_row;
    bool glyphs_match_reference;
    const henka_ui_rect row_bounds = {20.0f, 20.0f, 320.0f, 64.0f};

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_create(&reference) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);
    henka_ui_set_visible(reference, true);
    frame_desc.framebuffer_width = 1280;
    frame_desc.framebuffer_height = 720;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_begin_frame(reference, &frame_desc) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(
        henka_ui_label(
            reference,
            row_bounds.x + 8.0f,
            row_bounds.y + 18.0f,
            1.0f,
            detail) == HENKA_SUCCESS);
    expected_glyph_pixels = reference->draw_rect_count;
    HENKA_TEST_ASSERT(expected_glyph_pixels > 100U);
    normal_text_color = reference->draw_rects[0].color;

    HENKA_TEST_ASSERT(
        henka_ui_value_row(
            ui,
            row_bounds,
            "Detail",
            detail) == HENKA_SUCCESS);

    actual_glyph_pixels = 0U;
    glyphs_inside_row = true;
    glyphs_match_reference = true;
    for (index = 0U; index < ui->draw_rect_count; ++index)
    {
        if (henka_test_ui_rect_color_matches(
                ui->draw_rects[index].color,
                normal_text_color))
        {
            if (ui->draw_rects[index].bounds.x < row_bounds.x + 8.0f - 0.0001f ||
                ui->draw_rects[index].bounds.x +
                    ui->draw_rects[index].bounds.width >
                row_bounds.x + row_bounds.width - 8.0f + 0.0001f ||
                ui->draw_rects[index].bounds.y < row_bounds.y + 18.0f - 0.0001f ||
                ui->draw_rects[index].bounds.y +
                    ui->draw_rects[index].bounds.height >
                row_bounds.y + row_bounds.height - 1.0f + 0.0001f)
            {
                glyphs_inside_row = false;
            }
            if (actual_glyph_pixels >= expected_glyph_pixels ||
                fabsf(
                    ui->draw_rects[index].bounds.x -
                    reference->draw_rects[actual_glyph_pixels].bounds.x) >
                    0.0001f ||
                fabsf(
                    ui->draw_rects[index].bounds.y -
                    reference->draw_rects[actual_glyph_pixels].bounds.y) >
                    0.0001f ||
                fabsf(
                    ui->draw_rects[index].bounds.width -
                    reference->draw_rects[actual_glyph_pixels].bounds.width) >
                    0.0001f ||
                fabsf(
                    ui->draw_rects[index].bounds.height -
                    reference->draw_rects[actual_glyph_pixels].bounds.height) >
                    0.0001f)
            {
                glyphs_match_reference = false;
            }
            ++actual_glyph_pixels;
        }
    }
    HENKA_TEST_ASSERT(actual_glyph_pixels == expected_glyph_pixels);
    HENKA_TEST_ASSERT(glyphs_inside_row);
    HENKA_TEST_ASSERT(glyphs_match_reference);

    HENKA_TEST_ASSERT(henka_ui_end_frame(reference) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(reference);
    henka_ui_destroy(ui);
}

static void henka_test_ui_overlay_circle_primitives(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame_desc = {0};
    const size_t base_lines_expected = 64U;

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    frame_desc.framebuffer_width = 640;
    frame_desc.framebuffer_height = 480;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_disc(
        ui,
        (henka_vec2){100.0f, 100.0f},
        40.0f,
        (henka_vec4){0.1f, 0.2f, 0.3f, 1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) == base_lines_expected);
    HENKA_TEST_ASSERT(henka_ui_overlay_circle(
        ui,
        (henka_vec2){100.0f, 100.0f},
        40.0f,
        1.0f,
        (henka_vec4){0.1f, 0.2f, 0.3f, 1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) == base_lines_expected * 2U);
    HENKA_TEST_ASSERT(henka_ui_overlay_disc(
        ui,
        (henka_vec2){0.0f, 0.0f},
        0.0f,
        (henka_vec4){0.1f, 0.2f, 0.3f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

static void henka_test_ui_bitmap_fallback_scale_is_resolution_independent(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame_desc = {0};
    const henka_ui_rect bounds = {20.0f, 20.0f, 160.0f, 28.0f};
    int measured_height = 0;
    int measured_width = 0;
    size_t base;

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);

    frame_desc.framebuffer_width = 640;
    frame_desc.framebuffer_height = 480;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    base = ui->draw_rect_count;
    HENKA_TEST_ASSERT(!henka_ui_button(ui, "readability_small", bounds, "Readable"));
    HENKA_TEST_ASSERT(ui->draw_rect_count > base + 5U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 5U].bounds.width,
        1.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 5U].bounds.height,
        1.0f,
        0.0001f);
    HENKA_TEST_ASSERT(henka_ui_measure_text_for_context(
        ui,
        "MM",
        1.0f,
        &measured_width,
        &measured_height) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(measured_width == 11);
    HENKA_TEST_ASSERT(measured_height == 7);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.framebuffer_width = 1920;
    frame_desc.framebuffer_height = 1080;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    base = ui->draw_rect_count;
    HENKA_TEST_ASSERT(!henka_ui_button(ui, "readability_large", bounds, "Readable"));
    HENKA_TEST_ASSERT(ui->draw_rect_count > base + 5U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 5U].bounds.width,
        1.0f,
        0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[base + 5U].bounds.height,
        1.0f,
        0.0001f);
    HENKA_TEST_ASSERT(henka_ui_measure_text_for_context(
        ui,
        "MM",
        1.0f,
        &measured_width,
        &measured_height) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(measured_width == 11);
    HENKA_TEST_ASSERT(measured_height == 7);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    henka_ui_destroy(ui);
}

static void henka_test_ui_overlay_triangle_primitive(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame_desc = {0};

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    frame_desc.framebuffer_width = 640;
    frame_desc.framebuffer_height = 480;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_triangle(
        ui,
        (henka_vec2){40.0f, 40.0f},
        (henka_vec2){100.0f, 40.0f},
        (henka_vec2){40.0f, 100.0f},
        (henka_vec4){0.2f, 0.4f, 0.6f, 0.5f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_draw_triangle_count(ui) == 1U);
    HENKA_TEST_ASSERT(henka_ui_overlay_triangle(
        ui,
        (henka_vec2){40.0f, 40.0f},
        (henka_vec2){80.0f, 80.0f},
        (henka_vec2){120.0f, 120.0f},
        (henka_vec4){0.2f, 0.4f, 0.6f, 0.5f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_draw_triangle_count(ui) == 1U);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

static void henka_test_ui_ordered_linear_gradient(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    henka_ui_draw_vertex vertices[18];
    size_t count = 0U;
    const henka_vec4 red = {1.0f, 0.0f, 0.0f, 0.25f};
    const henka_vec4 green = {0.0f, 1.0f, 0.0f, 0.75f};
    const henka_ui_rect bounds = {16.0f, 20.0f, 128.0f, 80.0f};
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    {
        henka_result allocation_result;
        henka_memory_test_fail_after(0U);
        allocation_result = henka_ui_overlay_linear_gradient(ui, bounds, red, green, false);
        henka_memory_test_disable_failures();
        HENKA_TEST_ASSERT(allocation_result == HENKA_ERROR_OUT_OF_MEMORY);
        HENKA_TEST_ASSERT(ui->draw_quad_count == 0U);
    }
    HENKA_TEST_ASSERT(henka_ui_overlay_rect(ui, bounds, red) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_linear_gradient(ui, bounds,
        red, green, false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_linear_gradient(ui, bounds,
        red, green, true) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_linear_gradient(ui, bounds,
        red, (henka_vec4){NAN, 0.0f, 0.0f, 1.0f}, true) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(ui->draw_quad_count == 3U);
    HENKA_TEST_ASSERT(henka_ui_context_build_quad_vertices(ui, vertices,
        18U, &count) == HENKA_SUCCESS && count == 18U);
    for (size_t index = 0U; index < 6U; ++index)
    {
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].r, 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].a, 0.25f, 0.0001f);
    }
    for (size_t index = 6U; index < 12U; ++index)
    {
        const bool left = vertices[index].x == bounds.x;
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].r, left ? 1.0f : 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].g, left ? 0.0f : 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].a, left ? 0.25f : 0.75f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].glyph_coverage, 0.0f, 0.0001f);
    }
    for (size_t index = 12U; index < 18U; ++index)
    {
        const bool top = vertices[index].y == bounds.y;
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].r, top ? 1.0f : 0.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].g, top ? 0.0f : 1.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].a, top ? 0.25f : 0.75f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(vertices[index].glyph_coverage, 0.0f, 0.0001f);
    }
    /* Corrupted queued endpoint data must fail the entire output batch,
     * not publish a prefix before reaching the invalid gradient. */
    vertices[0].x = -73.0f;
    ui->draw_quads[2].payload.gradient_end.x = NAN;
    HENKA_TEST_ASSERT(henka_ui_context_build_quad_vertices(ui, vertices,
        18U, &count) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(count == 0U && vertices[0].x == -73.0f);
    ui->draw_quads[2].payload.gradient_end = green;
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

/* Explicit material-linear conversion at the display-space HSV boundary. */
static void henka_test_ui_color_space_round_trip(void)
{
    henka_vec3 rgb = {0}, hsv = {0};
    const henka_vec3 material = {0.02f, 0.18f, 0.72f};
    HENKA_TEST_ASSERT(henka_ui_hsv_to_linear_rgb((henka_vec3){0.0f,0.0f,0.5f},&rgb) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.x, 0.21404114f, 0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.y, rgb.x, 0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.z, rgb.x, 0.000001f);
    HENKA_TEST_ASSERT(henka_ui_hsv_to_linear_rgb((henka_vec3){1.0f,1.0f,1.0f},&rgb) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.x,1.0f,0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.y,0.0f,0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.z,0.0f,0.000001f);
    HENKA_TEST_ASSERT(henka_ui_linear_rgb_to_hsv(material,&hsv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_hsv_to_linear_rgb(hsv,&rgb) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.x,material.x,0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.y,material.y,0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.z,material.z,0.000001f);
    HENKA_TEST_ASSERT(henka_ui_linear_rgb_to_hsv((henka_vec3){0.0031308f,0.0031308f,0.0031308f},&hsv) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hsv.z,0.040449936f,0.000001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hsv.y,0.0f,0.000001f);
    HENKA_TEST_ASSERT(henka_ui_linear_rgb_to_hsv((henka_vec3){NAN,0.0f,1.0f},&hsv) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(hsv.z,0.040449936f,0.000001f);
    HENKA_TEST_ASSERT(henka_ui_hsv_to_linear_rgb((henka_vec3){0.0f,1.0f,2.0f},&rgb) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.z,material.z,0.000001f);
    for (unsigned int r=0U; r<=16U; ++r)
    for (unsigned int g=0U; g<=16U; ++g)
    for (unsigned int b=0U; b<=16U; ++b)
    {
        const henka_vec3 reference = {(float)r/16.0f,(float)g/16.0f,(float)b/16.0f};
        HENKA_TEST_ASSERT(henka_ui_linear_rgb_to_hsv(reference,&hsv)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_ui_hsv_to_linear_rgb(hsv,&rgb)==HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.x,reference.x,0.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.y,reference.y,0.000001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(rgb.z,reference.z,0.000001f);
    }
}

/* HSV control edits caller-owned display-space draft values, never a material. */
static void henka_test_ui_hsv_picker_capture_and_rollback(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    const henka_ui_rect sv = {20.0f, 20.0f, 100.0f, 100.0f};
    const henka_ui_rect hue = {140.0f, 20.0f, 20.0f, 120.0f};
    henka_vec3 color = {0.0f, 0.2f, 0.4f};
    bool changed = true;
    henka_result result;
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    frame.mouse_position = (henka_vec2){70.0f, 45.0f};
    frame.mouse_left_pressed = true;
    frame.mouse_left_down = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    henka_memory_test_fail_after(0U);
    result = henka_ui_hsv_picker(ui, "sv", "hue", sv, hue, &color, &changed);
    henka_memory_test_disable_failures();
    HENKA_TEST_ASSERT(result == HENKA_ERROR_OUT_OF_MEMORY);
    HENKA_TEST_ASSERT(!changed && !ui->active_id_set && ui->draw_quad_count == 0U);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.y, 0.2f, 0.0001f);
    HENKA_TEST_ASSERT(henka_ui_hsv_picker(ui, "sv", "hue", sv, hue, &color, &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(changed && ui->active_id_set && strcmp(ui->active_id, "sv") == 0);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.y, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.z, 0.75f, 0.0001f);
    HENKA_TEST_ASSERT(ui->draw_quad_count >= 8U);
    HENKA_TEST_ASSERT(ui->draw_quads[0].kind == HENKA_UI_DRAW_QUAD_GRADIENT_HORIZONTAL);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[0].payload.gradient_end.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[0].payload.gradient_end.y, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[1].color.w, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[1].payload.gradient_end.w, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[7].payload.gradient_end.x, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[7].payload.gradient_end.z, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    frame.mouse_left_pressed = false;
    frame.mouse_left_down = false;
    frame.mouse_left_released = true;
    frame.mouse_position = (henka_vec2){155.0f, 160.0f};
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_hsv_picker(ui, "sv", "hue", sv, hue, &color, &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(changed && !ui->active_id_set);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.z, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    frame.mouse_position = (henka_vec2){150.0f, 80.0f};
    frame.mouse_left_pressed = true;
    frame.mouse_left_down = true;
    frame.mouse_left_released = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_hsv_picker(ui, "sv", "hue", sv, hue, &color, &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(changed && strcmp(ui->active_id, "hue") == 0);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.x, 0.5f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[0].payload.gradient_end.x, 0.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[0].payload.gradient_end.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_quads[0].payload.gradient_end.z, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.y, 1.0f, 0.0001f);
    HENKA_TEST_ASSERT_FLOAT_CLOSE(color.z, 0.0f, 0.0001f);
    {
        henka_vec3 bad = {NAN, 0.5f, 0.5f};
        const size_t before = ui->draw_quad_count;
        HENKA_TEST_ASSERT(henka_ui_hsv_picker(ui, "sv", "hue", sv, hue, &bad, &changed) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(!changed && isnan(bad.x) && ui->draw_quad_count == before);
        HENKA_TEST_ASSERT(henka_ui_hsv_picker(ui, "sv", "sv", sv, hue, &color, &changed) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(henka_ui_hsv_picker(ui, "sv", "hue", sv, sv, &color, &changed) == HENKA_ERROR_INVALID_ARGUMENT);
    }
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

static void henka_test_ui_text_field_focus_and_bounded_edits(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame_desc = {0};
    const henka_ui_rect bounds = {20.0f, 20.0f, 180.0f, 28.0f};
    char value[12] = "";
    bool changed = false;

    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);
    frame_desc.framebuffer_width = 640;
    frame_desc.framebuffer_height = 480;
    frame_desc.mouse_position = (henka_vec2){30.0f, 30.0f};
    frame_desc.mouse_left_down = true;
    frame_desc.mouse_left_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "asset_name", bounds, value, sizeof(value), &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!changed);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.text_input = "Rocket";
    frame_desc.text_input_size = strlen(frame_desc.text_input);
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "asset_name", bounds, value, sizeof(value), &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(changed);
    HENKA_TEST_ASSERT(strcmp(value, "Rocket") == 0);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.text_input = " Alpha";
    frame_desc.text_input_size = strlen(frame_desc.text_input);
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "asset_name", bounds, value, sizeof(value), &changed) == HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(!changed);
    HENKA_TEST_ASSERT(strcmp(value, "Rocket") == 0);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.text_input = NULL;
    frame_desc.text_input_size = 0U;
    frame_desc.text_backspace_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "asset_name", bounds, value, sizeof(value), &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(changed);
    HENKA_TEST_ASSERT(strcmp(value, "Rocke") == 0);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.text_backspace_pressed = false;
    frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
    frame_desc.mouse_left_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "asset_name", bounds, value, sizeof(value), &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!changed);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_left_pressed = false;
    frame_desc.text_input = "Ignored";
    frame_desc.text_input_size = strlen(frame_desc.text_input);
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "asset_name", bounds, value, sizeof(value), &changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!changed);
    HENKA_TEST_ASSERT(strcmp(value, "Rocke") == 0);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_text_field(
        NULL, "invalid", bounds, value, sizeof(value), &changed) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_text_field(
        ui, "invalid", bounds, value, 0U, &changed) == HENKA_ERROR_INVALID_ARGUMENT);
    henka_ui_destroy(ui);
}

static void henka_test_ui_navigation_button_frame(
    henka_ui_context* ui, henka_ui_frame_desc frame,
    bool wrap, int expected_clicked)
{
    const henka_ui_rect save = {20.0f, 20.0f, 110.0f, 28.0f};
    const henka_ui_rect discard = {140.0f, 20.0f, 110.0f, 28.0f};
    const henka_ui_rect cancel = {260.0f, 20.0f, 110.0f, 28.0f};
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    henka_ui_set_navigation_wrap(ui, wrap);
    HENKA_TEST_ASSERT(henka_ui_navigation_button(ui, "choice_save", save, "Save") ==
        (expected_clicked == 0));
    HENKA_TEST_ASSERT(henka_ui_navigation_button(ui, "choice_discard", discard, "Discard") ==
        (expected_clicked == 1));
    HENKA_TEST_ASSERT(henka_ui_navigation_button(ui, "choice_cancel", cancel, "Cancel") ==
        (expected_clicked == 2));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
}

static void henka_test_ui_navigation_button_contract(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    frame.mouse_position = (henka_vec2){600.0f, 440.0f};
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);

    /* A fresh or reset modal has no destructive default action. */
    frame.navigation_enter_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    HENKA_TEST_ASSERT(henka_ui_get_consumed_navigation_mask(ui) == 0U);

    /* Navigation plus Enter in one frame must not activate the old target. */
    frame.navigation_down_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "choice_save") == 0);
    frame.navigation_down_pressed = false;
    henka_test_ui_navigation_button_frame(ui, frame, true, 0);
    HENKA_TEST_ASSERT((henka_ui_get_consumed_navigation_mask(ui) &
        HENKA_UI_NAVIGATION_ENTER) != 0U);

    frame.navigation_up_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "choice_cancel") == 0);
    frame.navigation_up_pressed = false;
    henka_test_ui_navigation_button_frame(ui, frame, true, 2);

    /* Focus is visible as a thicker outline, not merely a hue change. */
    frame.navigation_enter_pressed = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_ui_navigation_button(ui, "choice_cancel",
        (henka_ui_rect){260.0f, 20.0f, 110.0f, 28.0f}, "Cancel"));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(ui->draw_rects[1U].bounds.height, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame.navigation_down_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "choice_save") == 0);

    /* Existing nonmodal default navigation remains clamped at the boundary. */
    frame.navigation_down_pressed = false;
    frame.navigation_up_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, false, -1);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "choice_save") == 0);
    frame.navigation_up_pressed = false;

    /* Pointer activation and focus still share the original hit rectangle. */
    frame.mouse_position = (henka_vec2){160.0f, 30.0f};
    frame.mouse_left_down = frame.mouse_left_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "choice_discard") == 0);
    frame.mouse_left_down = frame.mouse_left_pressed = false;
    frame.mouse_left_released = true;
    frame.navigation_enter_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, 1);
    HENKA_TEST_ASSERT((henka_ui_get_consumed_navigation_mask(ui) &
        HENKA_UI_NAVIGATION_ENTER) == 0U);

    frame.mouse_left_released = false;
    frame.mouse_position = (henka_vec2){600.0f, 440.0f};
    henka_ui_reset_navigation_focus(ui);
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    frame.navigation_enter_pressed = false;
    frame.navigation_down_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    HENKA_TEST_ASSERT(ui->focused_navigation_id_set);
    frame.navigation_down_pressed = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!ui->focused_navigation_id_set);
    frame.navigation_enter_pressed = true;
    henka_test_ui_navigation_button_frame(ui, frame, true, -1);
    henka_ui_destroy(ui);
}

static void henka_test_ui_scoped_navigation_selectable(void)
{
    henka_ui_context* ui = NULL;
    henka_ui_frame_desc frame = {0};
    bool expanded = false;
    bool disclosure_changed = false;
    const henka_ui_rect first = {20.0f, 70.0f, 200.0f, 30.0f};
    const henka_ui_rect second = {20.0f, 104.0f, 200.0f, 30.0f};
    const henka_ui_rect outside = {250.0f, 20.0f, 200.0f, 28.0f};
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    henka_ui_set_visible(ui, true);
    frame.framebuffer_width = 640;
    frame.framebuffer_height = 480;
    frame.mouse_position = (henka_vec2){600.0f, 440.0f};
    frame.navigation_down_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    henka_ui_set_navigation_enrollment(ui, false);
    HENKA_TEST_ASSERT(henka_ui_disclosure_row(ui, "outside", outside, "Other panel",
        &expanded, &disclosure_changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!disclosure_changed && ui->navigation_id_count == 0U);
    henka_ui_set_navigation_enrollment(ui, true);
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_1", first, "First", false));
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_2", second, "Second", false));
    henka_ui_set_navigation_enrollment(ui, false);
    HENKA_TEST_ASSERT(!henka_ui_navigation_button(ui, "outside_button", outside, "Outside"));
    HENKA_TEST_ASSERT(ui->navigation_id_count == 2U);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "row_1") == 0);

    /* An Enter in the same frame as navigation cannot select the old row. */
    frame.navigation_enter_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_1", first, "First", false));
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_2", second, "Second", false));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "row_2") == 0);

    frame.navigation_down_pressed = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    henka_ui_set_navigation_enrollment(ui, false);
    HENKA_TEST_ASSERT(henka_ui_disclosure_row(ui, "outside", outside, "Other panel",
        &expanded, &disclosure_changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!disclosure_changed && !expanded);
    henka_ui_set_navigation_enrollment(ui, true);
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_1", first, "First", true));
    HENKA_TEST_ASSERT(henka_ui_navigation_selectable(ui, "row_2", second, "Second", false));
    HENKA_TEST_ASSERT_FLOAT_CLOSE(
        ui->draw_rects[ui->draw_rect_count - 4U].bounds.height, 2.0f, 0.0001f);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT((henka_ui_get_consumed_navigation_mask(ui) &
        HENKA_UI_NAVIGATION_ENTER) != 0U);

    /* Pointer actions in an unenrolled region remain functional but may
     * not steal the focused row. */
    frame.navigation_enter_pressed = false;
    frame.mouse_position = (henka_vec2){260.0f, 30.0f};
    frame.mouse_left_pressed = frame.mouse_left_down = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    henka_ui_set_navigation_enrollment(ui, false);
    HENKA_TEST_ASSERT(henka_ui_disclosure_row(ui, "outside", outside, "Other panel",
        &expanded, &disclosure_changed) == HENKA_SUCCESS);
    henka_ui_set_navigation_enrollment(ui, true);
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_1", first, "First", true));
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_2", second, "Second", false));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "row_2") == 0);
    frame.mouse_left_pressed = frame.mouse_left_down = false;
    frame.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    henka_ui_set_navigation_enrollment(ui, false);
    HENKA_TEST_ASSERT(henka_ui_disclosure_row(ui, "outside", outside, "Other panel",
        &expanded, &disclosure_changed) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(disclosure_changed && expanded);
    henka_ui_set_navigation_enrollment(ui, true);
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_1", first, "First", true));
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "row_2", second, "Second", false));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "row_2") == 0);

    /* Page replacement or a removed row invalidates only stale focus. */
    frame.mouse_left_released = false;
    frame.mouse_position = (henka_vec2){600.0f, 440.0f};
    frame.navigation_enter_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(ui, "new_row", first, "New row", false));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(!ui->focused_navigation_id_set);
    /* A tall/paged hierarchy can expose more than the former 256 IDs.
     * Capacity grows only as actual registered controls require it. */
    frame.navigation_enter_pressed = false;
    frame.navigation_up_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    for (size_t index = 0U; index < 300U; ++index)
    {
        char id[32];
        snprintf(id, sizeof(id), "large_row_%zu", index);
        HENKA_TEST_ASSERT(!henka_ui_navigation_selectable(
            ui, id, first, "", false));
    }
    HENKA_TEST_ASSERT(ui->navigation_id_count == 300U);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(strcmp(ui->focused_navigation_id, "large_row_299") == 0);
    frame.navigation_up_pressed = false;
    frame.navigation_enter_pressed = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame) == HENKA_SUCCESS);
    for (size_t index = 0U; index < 300U; ++index)
    {
        char id[32];
        snprintf(id, sizeof(id), "large_row_%zu", index);
        HENKA_TEST_ASSERT(henka_ui_navigation_selectable(
            ui, id, first, "", false) == (index == 299U));
    }
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    henka_ui_destroy(ui);
}

void henka_test_ui(void)
{
    henka_test_ui_theme_is_light_by_default_and_context_local();
    henka_test_ui_control_chrome_contract();
    henka_test_ui_navigation_button_contract();
    henka_test_ui_scoped_navigation_selectable();
    henka_test_ui_value_row_keeps_multiline_detail_readable();
    henka_test_ui_bitmap_fallback_scale_is_resolution_independent();
    henka_test_ui_overlay_circle_primitives();
    henka_test_ui_overlay_triangle_primitive();
    henka_test_ui_ordered_linear_gradient();
    henka_test_ui_hsv_picker_capture_and_rollback();
    henka_test_ui_color_space_round_trip();
    henka_test_ui_text_field_focus_and_bounded_edits();
    bool toggle_value;
    henka_result result;
    henka_ui_context* ui;
    henka_ui_frame_desc frame_desc = {0};
    char mutable_id[32];
    int text_height;
    int text_width;
    size_t draw_count_before;
    size_t lowercase_draw_count;
    size_t uppercase_draw_count;

    ui = NULL;
    HENKA_TEST_ASSERT(henka_ui_create(NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_create(&ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ui != NULL);

    {
        henka_ui_scroll_state scroll = {0.0f, 0.0f, 0.0f};
        float thumb_height;
        float thumb_offset;
        HENKA_TEST_ASSERT(
            henka_ui_scroll_state_set_content(
                &scroll,
                400.0f,
                100.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_scrollbar_thumb_height(
                400.0f,
                100.0f,
                200.0f,
                &thumb_height) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(thumb_height, 50.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_scrollbar_thumb_offset(
                300.0f,
                400.0f,
                100.0f,
                200.0f,
                thumb_height,
                &thumb_offset) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(thumb_offset, 150.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_scroll_state_set_from_scrollbar(
                &scroll,
                200.0f,
                0.0f,
                200.0f,
                thumb_height,
                thumb_height * 0.5f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 300.0f, 0.0001f);
        scroll.offset = 0.0f;
        HENKA_TEST_ASSERT(
            henka_ui_scroll_state_apply_delta(
                &scroll,
                40.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 40.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_scroll_state_apply_delta(
                &scroll,
                1000.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 300.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_scroll_state_set_content(
                &scroll,
                80.0f,
                100.0f) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(scroll.offset, 0.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_scrollbar_thumb_height(
                100.0f,
                100.0f,
                200.0f,
                &thumb_height) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_scroll_state_set_content(
                &scroll,
                100.0f,
                0.0f) == HENKA_ERROR_INVALID_ARGUMENT);
    }

    HENKA_TEST_ASSERT(henka_ui_is_visible(ui) == false);
    HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui) == false);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui) == 0U);
    HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) == 0U);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(NULL, NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_end_frame(NULL) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_panel(
        ui,
        (henka_ui_rect){0.0f, 0.0f, 100.0f, 60.0f},
        "Outside") == HENKA_ERROR_INVALID_ARGUMENT);
    toggle_value = false;
    HENKA_TEST_ASSERT(!henka_ui_toggle(
        ui,
        "outside_toggle",
        (henka_ui_rect){0.0f, 0.0f, 100.0f, 30.0f},
        "Outside",
        &toggle_value));
    HENKA_TEST_ASSERT(toggle_value == false);
    text_width = 123;
    text_height = 456;
    HENKA_TEST_ASSERT(henka_ui_measure_text(
        NULL,
        1.0f,
        &text_width,
        &text_height) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(text_width == 0);
    HENKA_TEST_ASSERT(text_height == 0);
    HENKA_TEST_ASSERT(henka_ui_measure_text("Henka", 0.0f, &text_width, &text_height) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_measure_text("Henka", 1.0f, &text_width, &text_height) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(text_width > 0);
    HENKA_TEST_ASSERT(text_height > 0);

    HENKA_TEST_ASSERT(henka_ui_rect_contains(
        (henka_ui_rect){10.0f, 10.0f, 20.0f, 20.0f},
        (henka_vec2){15.0f, 18.0f}) == true);
    HENKA_TEST_ASSERT(henka_ui_rect_contains(
        (henka_ui_rect){10.0f, 10.0f, 20.0f, 20.0f},
        (henka_vec2){35.0f, 18.0f}) == false);

    frame_desc.framebuffer_width = 1280;
    frame_desc.framebuffer_height = 720;
    frame_desc.mouse_position = (henka_vec2){48.0f, 52.0f};
    frame_desc.mouse_left_down = true;
    frame_desc.mouse_left_pressed = true;
    frame_desc.mouse_left_released = false;

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_rect(ui, (henka_ui_rect){960.0f, 24.0f, 18.0f, 18.0f}, (henka_vec4){1.0f, 0.0f, 0.0f, 1.0f}) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui) == draw_count_before);
    HENKA_TEST_ASSERT(henka_ui_overlay_line(ui, (henka_vec2){980.0f, 40.0f}, (henka_vec2){1012.0f, 54.0f}, 3.0f, (henka_vec4){0.0f, 1.0f, 0.0f, 1.0f}) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_line_count(ui);
    HENKA_TEST_ASSERT(henka_ui_overlay_polyline(
        ui,
        (henka_vec2[]){{1020.0f, 24.0f}, {1040.0f, 36.0f}, {NAN, 54.0f}},
        3U,
        2.0f,
        (henka_vec4){0.0f, 0.5f, 1.0f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) == draw_count_before);
    HENKA_TEST_ASSERT(henka_ui_overlay_line(
        ui,
        (henka_vec2){FLT_MAX, 0.0f},
        (henka_vec2){-FLT_MAX, 0.0f},
        1.0f,
        (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) == draw_count_before + 1U);
    HENKA_TEST_ASSERT(henka_ui_overlay_polyline(
        ui,
        (henka_vec2[]){{1020.0f, 24.0f}, {1040.0f, 36.0f}, {1050.0f, 54.0f}},
        3U,
        2.0f,
        (henka_vec4){0.0f, 0.5f, 1.0f, 1.0f}) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_panel(ui, (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f}, "Panel") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_label(ui, 28.0f, 44.0f, 1.0f, "Status") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_hint(ui, (henka_ui_rect){980.0f, 650.0f, 180.0f, 44.0f}, "F4 Panels", "F5 Layout") == HENKA_SUCCESS);
    const henka_ui_overlay_value hud_values[]={{"Cart","Not selected"},{"Enamel owned","2147483647"}};
    const size_t before_hud=henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_overlay_values(ui,(henka_ui_rect){8.0f,8.0f,320.0f,160.0f},hud_values,2U)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui)>before_hud);
    const size_t after_stable_base=henka_ui_get_draw_rect_count(ui);
    const float baseline_hud_width=ui->draw_rects[before_hud].bounds.width;
    HENKA_TEST_ASSERT(henka_ui_overlay_values_with_reserve(ui,(henka_ui_rect){8,8,320,160},hud_values,2U,FLT_MAX)==HENKA_SUCCESS);
    HENKA_TEST_ASSERT(ui->draw_rects[after_stable_base].bounds.width==baseline_hud_width);
    const size_t after_hud=henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_overlay_values_with_reserve(ui,(henka_ui_rect){8,8,320,160},hud_values,2U,NAN)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui)==after_hud);
    HENKA_TEST_ASSERT(henka_ui_overlay_values(ui,(henka_ui_rect){8,8,30,12},hud_values,2U)==HENKA_ERROR_LIMIT);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui)==after_hud); /* existing hint and HUD preserved */
    const henka_ui_overlay_value bad_hud[]={{"Cart","Ready"},{"Invalid\nlabel","1"}};
    HENKA_TEST_ASSERT(henka_ui_overlay_values(ui,(henka_ui_rect){8,8,320,160},bad_hud,2U)==HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui)==after_hud);
    HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui) == false);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui) > 0U);
    HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) >= 3U);
    HENKA_TEST_ASSERT(henka_ui_button(ui, "hidden_button", (henka_ui_rect){40.0f, 40.0f, 120.0f, 28.0f}, "Click") == false);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_panel(
        ui,
        (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f},
        "After") == HENKA_ERROR_INVALID_ARGUMENT);

    henka_ui_set_visible(ui, true);
    HENKA_TEST_ASSERT(henka_ui_is_visible(ui) == true);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_panel(
        ui,
        (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f},
        "Panel") == HENKA_SUCCESS);
    uppercase_draw_count = henka_ui_get_draw_rect_count(ui) - draw_count_before;
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_panel_with_border_mask(
        ui,
        (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f},
        "Panel",
        HENKA_UI_BORDER_ALL) == HENKA_SUCCESS);
    lowercase_draw_count = henka_ui_get_draw_rect_count(ui) - draw_count_before;
    HENKA_TEST_ASSERT(lowercase_draw_count == uppercase_draw_count);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_panel_with_border_mask(
        ui,
        (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f},
        "Panel",
        HENKA_UI_BORDER_NONE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_get_draw_rect_count(ui) - draw_count_before ==
        uppercase_draw_count - 4U);
    HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui) == true);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_panel_with_border_mask(
        ui,
        (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f},
        "Panel",
        HENKA_UI_BORDER_ALL & ~HENKA_UI_BORDER_LEFT) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_get_draw_rect_count(ui) - draw_count_before ==
        uppercase_draw_count - 1U);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_panel_with_border_mask(
        ui,
        (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f},
        "Panel",
        HENKA_UI_BORDER_ALL | (1U << 4)) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui) == draw_count_before);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_viewport_frame(
        ui,
        (henka_ui_rect){240.0f, 20.0f, 320.0f, 220.0f},
        "Scene View") == HENKA_SUCCESS);
    uppercase_draw_count = henka_ui_get_draw_rect_count(ui) - draw_count_before;
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_viewport_frame_with_border_mask(
        ui,
        (henka_ui_rect){240.0f, 20.0f, 320.0f, 220.0f},
        "Scene View",
        HENKA_UI_BORDER_ALL) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_get_draw_rect_count(ui) - draw_count_before ==
        uppercase_draw_count);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    draw_count_before = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_viewport_frame_with_border_mask(
        ui,
        (henka_ui_rect){240.0f, 20.0f, 320.0f, 220.0f},
        "Scene View",
        HENKA_UI_BORDER_NONE) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_get_draw_rect_count(ui) - draw_count_before ==
        uppercase_draw_count - 4U);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_label(ui, 8.0f, 8.0f, 1.0f, "A") ==
        HENKA_SUCCESS);
    uppercase_draw_count = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(
        henka_ui_label(ui, 8.0f, 8.0f, 1.0f, "a") ==
        HENKA_SUCCESS);
    lowercase_draw_count = henka_ui_get_draw_rect_count(ui);
    HENKA_TEST_ASSERT(lowercase_draw_count > 0U);
    HENKA_TEST_ASSERT(lowercase_draw_count != uppercase_draw_count);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_panel(ui, (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f}, "Panel") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_viewport_frame(ui, (henka_ui_rect){240.0f, 20.0f, 320.0f, 220.0f}, "Scene View") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_heading(ui, 28.0f, 60.0f, 1.0f, "Section") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_value_row(ui, (henka_ui_rect){28.0f, 76.0f, 160.0f, 22.0f}, "Label", "Value") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_status_chip(ui, (henka_ui_rect){28.0f, 102.0f, 80.0f, 20.0f}, "Status", false) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui) == true);
    HENKA_TEST_ASSERT(henka_ui_button(ui, "button", (henka_ui_rect){40.0f, 40.0f, 120.0f, 28.0f}, "Click") == false);
    HENKA_TEST_ASSERT(henka_ui_primary_button(ui, "primary", (henka_ui_rect){40.0f, 132.0f, 120.0f, 28.0f}, "Apply") == false);
    HENKA_TEST_ASSERT(henka_ui_selectable(ui, "selected", (henka_ui_rect){40.0f, 72.0f, 120.0f, 28.0f}, "Cube", true) == false);
    HENKA_TEST_ASSERT(henka_ui_tab(ui, "tab", (henka_ui_rect){40.0f, 164.0f, 120.0f, 24.0f}, "Utility", true) == false);
    HENKA_TEST_ASSERT(henka_ui_get_draw_rect_count(ui) > 0U);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_button(ui, "button", (henka_ui_rect){40.0f, 40.0f, 120.0f, 28.0f}, "Click") == true);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    _Static_assert(sizeof(mutable_id)>=sizeof("mutable_button"),"fixture buffer");
    memcpy(mutable_id,"mutable_button",sizeof("mutable_button"));
    frame_desc.mouse_left_down = true;
    frame_desc.mouse_left_pressed = true;
    frame_desc.mouse_left_released = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_button(
        ui,
        mutable_id,
        (henka_ui_rect){40.0f, 40.0f, 120.0f, 28.0f},
        "Mutable") == false);
    _Static_assert(sizeof(mutable_id)>=sizeof("changed_button"),"fixture buffer");
    memcpy(mutable_id,"changed_button",sizeof("changed_button"));
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_button(
        ui,
        "mutable_button",
        (henka_ui_rect){40.0f, 40.0f, 120.0f, 28.0f},
        "Mutable") == true);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    toggle_value = false;
    frame_desc.mouse_position = (henka_vec2){48.0f, 92.0f};
    frame_desc.mouse_left_down = true;
    frame_desc.mouse_left_pressed = true;
    frame_desc.mouse_left_released = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_selectable(
        ui,
        "selectable",
        (henka_ui_rect){40.0f, 80.0f, 140.0f, 30.0f},
        "Ground",
        false) == false);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_selectable(
        ui,
        "selectable",
        (henka_ui_rect){40.0f, 80.0f, 140.0f, 30.0f},
        "Ground",
        false) == true);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_position = (henka_vec2){48.0f, 132.0f};
    frame_desc.mouse_left_down = true;
    frame_desc.mouse_left_pressed = true;
    frame_desc.mouse_left_released = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_toggle(
        ui,
        "toggle",
        (henka_ui_rect){40.0f, 120.0f, 140.0f, 30.0f},
        "Grid",
        &toggle_value) == false);
    HENKA_TEST_ASSERT(toggle_value == false);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.mouse_left_released = true;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_toggle(
        ui,
        "toggle",
        (henka_ui_rect){40.0f, 120.0f, 140.0f, 30.0f},
        "Grid",
        &toggle_value) == true);
    HENKA_TEST_ASSERT(toggle_value == true);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.mouse_left_released = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_panel(ui, (henka_ui_rect){20.0f, 20.0f, 200.0f, 100.0f}, "Panel") == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui) == false);
    HENKA_TEST_ASSERT(henka_ui_button(ui, "button", (henka_ui_rect){40.0f, 40.0f, 120.0f, 28.0f}, "Click") == false);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

    result = henka_ui_panel(NULL, (henka_ui_rect){0.0f, 0.0f, 10.0f, 10.0f}, "Bad");
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    result = henka_ui_heading(ui, 0.0f, 0.0f, 1.0f, NULL);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    result = henka_ui_label(ui, 0.0f, 0.0f, 1.0f, NULL);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    result = henka_ui_viewport_frame(ui, (henka_ui_rect){0.0f, 0.0f, 100.0f, 80.0f}, NULL);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    result = henka_ui_value_row(ui, (henka_ui_rect){0.0f, 0.0f, 100.0f, 20.0f}, "Label", NULL);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    result = henka_ui_overlay_hint(ui, (henka_ui_rect){0.0f, 0.0f, 100.0f, 20.0f}, NULL, "Layout");
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    result = henka_ui_status_chip(ui, (henka_ui_rect){0.0f, 0.0f, 100.0f, 20.0f}, NULL, false);
    HENKA_TEST_ASSERT(result == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_rect_contains(
        (henka_ui_rect){0.0f, 0.0f, NAN, 20.0f},
        (henka_vec2){1.0f, 1.0f}) == false);
    text_width = 123;
    text_height = 456;
    HENKA_TEST_ASSERT(henka_ui_measure_text(
        "Henka",
        NAN,
        &text_width,
        &text_height) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(text_width == 0);
    HENKA_TEST_ASSERT(text_height == 0);

    frame_desc.mouse_position = (henka_vec2){NAN, 0.0f};
    frame_desc.mouse_left_down = false;
    frame_desc.mouse_left_pressed = false;
    frame_desc.mouse_left_released = false;
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_ERROR_INVALID_ARGUMENT);

    frame_desc.mouse_position = (henka_vec2){0.0f, 0.0f};
    HENKA_TEST_ASSERT(henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
    HENKA_TEST_ASSERT(henka_ui_overlay_rect(
        ui,
        (henka_ui_rect){0.0f, 0.0f, NAN, 10.0f},
        (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_overlay_line(
        ui,
        (henka_vec2){0.0f, 0.0f},
        (henka_vec2){NAN, 1.0f},
        1.0f,
        (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);


    {
        henka_ui_flow_desc flow_desc;
        henka_ui_rect flow_row;
        bool flow_visible;
        float flow_content_height;
        bool expanded;
        bool changed;

        flow_desc.bounds =
            (henka_ui_rect){20.0f, 40.0f, 180.0f, 60.0f};
        flow_desc.scroll_offset = 0.0f;
        flow_desc.row_spacing = 4.0f;
        flow_desc.indent_width = 12.0f;

        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(NULL, &flow_desc) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(ui, &flow_desc) ==
            HENKA_ERROR_INVALID_ARGUMENT);

        frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
        frame_desc.mouse_left_down = false;
        frame_desc.mouse_left_pressed = false;
        frame_desc.mouse_left_released = false;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(ui, &flow_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(ui, &flow_desc) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_flow_next_row(
                ui,
                20.0f,
                0U,
                &flow_row,
                &flow_visible) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(flow_visible);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_row.x, 20.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_row.y, 40.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_row.width, 180.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_flow_next_row(
                ui,
                20.0f,
                1U,
                &flow_row,
                &flow_visible) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(flow_visible);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_row.x, 32.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_row.y, 64.0f, 0.0001f);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_row.width, 168.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_flow_end(
                ui,
                &flow_content_height) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            flow_content_height, 44.0f, 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_flow_end(
                ui,
                &flow_content_height) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        flow_desc.scroll_offset = 80.0f;
        frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(ui, &flow_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_next_row(
                ui,
                20.0f,
                0U,
                &flow_row,
                &flow_visible) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!flow_visible);
        HENKA_TEST_ASSERT(
            henka_ui_flow_end(
                ui,
                &flow_content_height) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        expanded = false;
        changed = true;
        frame_desc.mouse_position = (henka_vec2){60.0f, 60.0f};
        frame_desc.mouse_left_down = true;
        frame_desc.mouse_left_pressed = true;
        frame_desc.mouse_left_released = false;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "test.group",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "Group",
                &expanded,
                &changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!expanded);
        HENKA_TEST_ASSERT(!changed);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        changed = true;
        frame_desc.mouse_left_down = false;
        frame_desc.mouse_left_pressed = false;
        frame_desc.mouse_left_released = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "test.group",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "Group",
                &expanded,
                &changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(expanded);
        HENKA_TEST_ASSERT(changed);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        changed = true;
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "Group",
                &expanded,
                &changed) ==
            HENKA_ERROR_INVALID_ARGUMENT);
    }

    {
        bool duplicate_expanded;
        bool duplicate_changed;
        size_t duplicate_rect_count;
        size_t duplicate_line_count;
        henka_ui_flow_desc hardening_flow_desc;
        henka_ui_rect hardening_row;
        bool hardening_row_visible;
        float hardening_content_height;

        duplicate_expanded = false;
        duplicate_changed = false;
        frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
        frame_desc.mouse_left_down = false;
        frame_desc.mouse_left_pressed = false;
        frame_desc.mouse_left_released = false;

        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "duplicate.group",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "First",
                &duplicate_expanded,
                &duplicate_changed) == HENKA_SUCCESS);
        duplicate_rect_count = henka_ui_get_draw_rect_count(ui);
        duplicate_line_count = henka_ui_get_draw_line_count(ui);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "duplicate.group",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "Second",
                &duplicate_expanded,
                &duplicate_changed) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_get_draw_rect_count(ui) == duplicate_rect_count);
        HENKA_TEST_ASSERT(
            henka_ui_get_draw_line_count(ui) == duplicate_line_count);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        hardening_flow_desc.bounds =
            (henka_ui_rect){0.0f, -FLT_MAX, 100.0f, 10.0f};
        hardening_flow_desc.scroll_offset = FLT_MAX;
        hardening_flow_desc.row_spacing = 0.0f;
        hardening_flow_desc.indent_width = 0.0f;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(ui, &hardening_flow_desc) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        hardening_flow_desc.bounds =
            (henka_ui_rect){0.0f, 0.0f, 100.0f, 100.0f};
        hardening_flow_desc.scroll_offset = 0.0f;
        hardening_flow_desc.row_spacing = 0.0f;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_begin(ui, &hardening_flow_desc) ==
            HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_next_row(
                ui,
                FLT_MAX,
                0U,
                &hardening_row,
                &hardening_row_visible) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_flow_next_row(
                ui,
                FLT_MAX,
                0U,
                &hardening_row,
                &hardening_row_visible) ==
            HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(
            henka_ui_flow_end(
                ui,
                &hardening_content_height) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT_FLOAT_CLOSE(
            hardening_content_height,
            FLT_MAX,
            FLT_MAX * 0.0001f);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        duplicate_expanded = false;
        duplicate_changed = false;
        frame_desc.mouse_position = (henka_vec2){60.0f, 60.0f};
        frame_desc.mouse_left_down = true;
        frame_desc.mouse_left_pressed = true;
        frame_desc.mouse_left_released = false;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "drag.away.group",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "Drag Away",
                &duplicate_expanded,
                &duplicate_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
        frame_desc.mouse_left_down = false;
        frame_desc.mouse_left_pressed = false;
        frame_desc.mouse_left_released = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "drag.away.group",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "Drag Away",
                &duplicate_expanded,
                &duplicate_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!duplicate_expanded);
        HENKA_TEST_ASSERT(!duplicate_changed);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
    }

    {
        bool nav_a_expanded;
        bool nav_b_expanded;
        bool nav_c_expanded;
        bool nav_a_changed;
        bool nav_b_changed;
        bool nav_c_changed;
        unsigned int consumed_navigation;

        nav_a_expanded = false;
        nav_b_expanded = false;
        nav_c_expanded = false;
        nav_a_changed = false;
        nav_b_changed = false;
        nav_c_changed = false;

        frame_desc.navigation_up_pressed = false;
        frame_desc.navigation_down_pressed = false;
        frame_desc.navigation_left_pressed = false;
        frame_desc.navigation_right_pressed = false;
        frame_desc.navigation_enter_pressed = false;

        frame_desc.mouse_position = (henka_vec2){60.0f, 60.0f};
        frame_desc.mouse_left_down = true;
        frame_desc.mouse_left_pressed = true;
        frame_desc.mouse_left_released = false;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A",
                &nav_a_expanded,
                &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B",
                &nav_b_expanded,
                &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C",
                &nav_c_expanded,
                &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        frame_desc.mouse_left_down = false;
        frame_desc.mouse_left_pressed = false;
        frame_desc.mouse_left_released = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A",
                &nav_a_expanded,
                &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B",
                &nav_b_expanded,
                &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui,
                "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C",
                &nav_c_expanded,
                &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(nav_a_expanded);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        frame_desc.mouse_position = (henka_vec2){300.0f, 300.0f};
        frame_desc.mouse_left_released = false;
        frame_desc.navigation_down_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B", &nav_b_expanded, &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
        consumed_navigation =
            henka_ui_get_consumed_navigation_mask(ui);
        HENKA_TEST_ASSERT(
            (consumed_navigation &
             HENKA_UI_NAVIGATION_DOWN) != 0U);

        frame_desc.navigation_down_pressed = false;
        frame_desc.navigation_enter_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B", &nav_b_expanded, &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(nav_b_expanded);
        HENKA_TEST_ASSERT(nav_b_changed);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            (henka_ui_get_consumed_navigation_mask(ui) &
             HENKA_UI_NAVIGATION_ENTER) != 0U);

        frame_desc.navigation_enter_pressed = false;
        frame_desc.navigation_left_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B", &nav_b_expanded, &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!nav_b_expanded);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            (henka_ui_get_consumed_navigation_mask(ui) &
             HENKA_UI_NAVIGATION_LEFT) != 0U);

        frame_desc.navigation_left_pressed = false;
        frame_desc.navigation_right_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B", &nav_b_expanded, &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(nav_b_expanded);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            (henka_ui_get_consumed_navigation_mask(ui) &
             HENKA_UI_NAVIGATION_RIGHT) != 0U);

        frame_desc.navigation_right_pressed = false;
        frame_desc.navigation_up_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B", &nav_b_expanded, &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            (henka_ui_get_consumed_navigation_mask(ui) &
             HENKA_UI_NAVIGATION_UP) != 0U);

        frame_desc.navigation_up_pressed = false;
        frame_desc.navigation_down_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.b",
                (henka_ui_rect){40.0f, 76.0f, 160.0f, 24.0f},
                "B", &nav_b_expanded, &nav_b_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        frame_desc.navigation_down_pressed = false;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        frame_desc.navigation_enter_pressed = true;
        nav_a_changed = false;
        nav_c_changed = false;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.a",
                (henka_ui_rect){40.0f, 48.0f, 160.0f, 24.0f},
                "A", &nav_a_expanded, &nav_a_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_disclosure_row(
                ui, "nav.c",
                (henka_ui_rect){40.0f, 104.0f, 160.0f, 24.0f},
                "C", &nav_c_expanded, &nav_c_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!nav_a_changed);
        HENKA_TEST_ASSERT(!nav_c_changed);
        HENKA_TEST_ASSERT(
            (henka_ui_get_consumed_navigation_mask(ui) &
             HENKA_UI_NAVIGATION_ENTER) == 0U);

        frame_desc.navigation_enter_pressed = false;
    }
    /*
     * Segmented selectors are the reusable exclusive-choice primitive used by
     * the modern editor surface. Verify press/release ownership, transactional
     * selection, and fail-closed invalid state.
     */
    {
        static const char* segmented_labels[] = {
            "View",
            "Inspect",
            "Full Tools"
        };
        bool segmented_changed;
        size_t segmented_selection;

        segmented_selection = 0U;
        segmented_changed = true;

        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.workspace.mode",
                (henka_ui_rect){20.0f, 20.0f, 300.0f, 28.0f},
                segmented_labels,
                3U,
                &segmented_selection,
                &segmented_changed) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(segmented_selection == 0U);
        HENKA_TEST_ASSERT(segmented_changed == false);

        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.mouse_position = (henka_vec2){170.0f, 34.0f};
        frame_desc.mouse_left_down = true;
        frame_desc.mouse_left_pressed = true;

        henka_ui_set_visible(ui, true);
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);

        segmented_changed = true;
        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.workspace.mode",
                (henka_ui_rect){20.0f, 20.0f, 300.0f, 28.0f},
                segmented_labels,
                3U,
                &segmented_selection,
                &segmented_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(segmented_selection == 0U);
        HENKA_TEST_ASSERT(segmented_changed == false);
        HENKA_TEST_ASSERT(henka_ui_get_wants_mouse(ui) == true);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.mouse_position = (henka_vec2){170.0f, 34.0f};
        frame_desc.mouse_left_released = true;

        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);

        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.workspace.mode",
                (henka_ui_rect){20.0f, 20.0f, 300.0f, 28.0f},
                segmented_labels,
                3U,
                &segmented_selection,
                &segmented_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(segmented_selection == 1U);
        HENKA_TEST_ASSERT(segmented_changed == true);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);

        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;

        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);

        segmented_selection = 3U;
        segmented_changed = true;

        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.workspace.mode.none",
                (henka_ui_rect){20.0f, 20.0f, 300.0f, 28.0f},
                segmented_labels,
                3U,
                &segmented_selection,
                &segmented_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(segmented_selection == 3U);
        HENKA_TEST_ASSERT(segmented_changed == false);

        segmented_selection = 4U;
        segmented_changed = true;

        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.workspace.mode.invalid",
                (henka_ui_rect){20.0f, 60.0f, 300.0f, 28.0f},
                segmented_labels,
                3U,
                &segmented_selection,
                &segmented_changed) == HENKA_ERROR_INVALID_ARGUMENT);
        HENKA_TEST_ASSERT(segmented_selection == 4U);
        HENKA_TEST_ASSERT(segmented_changed == false);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    }

    /* A segmented choice must be usable from the editor's keyboard
     * navigation path, not only by mouse. Down enters the first choice;
     * Right advances selection and focus together. */
    {
        static const char* scale_labels[] = {
            "100%",
            "125%",
            "150%",
            "200%"};
        bool scale_changed;
        size_t scale_selection = 0U;
        unsigned int consumed_navigation;

        henka_ui_set_visible(ui, false);
        henka_ui_set_visible(ui, true);
        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.navigation_down_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        scale_changed = true;
        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.editor.scale.keyboard",
                (henka_ui_rect){20.0f, 100.0f, 320.0f, 32.0f},
                scale_labels,
                4U,
                &scale_selection,
                &scale_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!scale_changed);
        HENKA_TEST_ASSERT(scale_selection == 0U);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        consumed_navigation = henka_ui_get_consumed_navigation_mask(ui);
        HENKA_TEST_ASSERT(
            (consumed_navigation & HENKA_UI_NAVIGATION_DOWN) != 0U);

        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.navigation_right_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.editor.scale.keyboard",
                (henka_ui_rect){20.0f, 100.0f, 320.0f, 32.0f},
                scale_labels,
                4U,
                &scale_selection,
                &scale_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(scale_changed);
        HENKA_TEST_ASSERT(scale_selection == 1U);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        consumed_navigation = henka_ui_get_consumed_navigation_mask(ui);
        HENKA_TEST_ASSERT(
            (consumed_navigation & HENKA_UI_NAVIGATION_RIGHT) != 0U);

        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.navigation_enter_pressed = true;
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        scale_changed = true;
        HENKA_TEST_ASSERT(
            henka_ui_segmented_select(
                ui,
                "test.editor.scale.keyboard",
                (henka_ui_rect){20.0f, 100.0f, 320.0f, 32.0f},
                scale_labels,
                4U,
                &scale_selection,
                &scale_changed) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!scale_changed);
        HENKA_TEST_ASSERT(scale_selection == 1U);
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        consumed_navigation = henka_ui_get_consumed_navigation_mask(ui);
        HENKA_TEST_ASSERT(
            (consumed_navigation & HENKA_UI_NAVIGATION_ENTER) != 0U);
    }

    {
        henka_ui_tool_button_desc descriptor = {
            "test.tool.build",
            "Build",
            "Build the current project",
            HENKA_UI_ICON_BUILD,
            true,
            true};
        const size_t lines_before = henka_ui_get_draw_line_count(ui);

        HENKA_TEST_ASSERT(
            henka_ui_icon_name(HENKA_UI_ICON_SELECT) != NULL);
        HENKA_TEST_ASSERT(
            strcmp(
                henka_ui_icon_name(HENKA_UI_ICON_BUILD),
                "build") == 0);
        HENKA_TEST_ASSERT(
            henka_ui_icon_name((henka_ui_icon)-1) == NULL);
        HENKA_TEST_ASSERT(
            henka_ui_icon_name(HENKA_UI_ICON_COUNT) == NULL);

        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.mouse_position = (henka_vec2){32.0f, 32.0f};
        henka_ui_set_visible(ui, true);
        HENKA_TEST_ASSERT(
            henka_ui_begin_frame(ui, &frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_draw_icon(
                ui,
                HENKA_UI_ICON_SELECT,
                (henka_ui_rect){20.0f, 20.0f, 24.0f, 24.0f},
                (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f}) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(
            henka_ui_tool_button(
                ui,
                (henka_ui_rect){20.0f, 20.0f, 128.0f, 32.0f},
                &descriptor) == false);
        HENKA_TEST_ASSERT(
            henka_ui_get_draw_line_count(ui) > lines_before);
        descriptor.enabled = false;
        frame_desc.mouse_position = (henka_vec2){32.0f, 72.0f};
        {
            const size_t disabled_rects_before = henka_ui_get_draw_rect_count(ui);
            HENKA_TEST_ASSERT(
                henka_ui_tool_button(
                    ui,
                    (henka_ui_rect){20.0f, 60.0f, 128.0f, 32.0f},
                    &descriptor) == false);
            HENKA_TEST_ASSERT(
                henka_ui_get_draw_rect_count(ui) >= disabled_rects_before + 2U);
        }
        HENKA_TEST_ASSERT(
            henka_ui_end_frame(ui) == HENKA_SUCCESS);

        HENKA_TEST_ASSERT(
            henka_ui_draw_icon(
                ui,
                (henka_ui_icon)HENKA_UI_ICON_COUNT,
                (henka_ui_rect){20.0f, 20.0f, 24.0f, 24.0f},
                (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f}) == HENKA_ERROR_INVALID_ARGUMENT);
    }
    {
        const henka_ui_rect tile_bounds = {20.0f, 20.0f, 78.0f, 60.0f};
        henka_ui_tool_button_desc descriptor = {
            "test.primitive.tile", "Cube", "Add Cube", HENKA_UI_ICON_CUBE, true, false};
        memset(&frame_desc, 0, sizeof(frame_desc));
        frame_desc.framebuffer_width = 1280;
        frame_desc.framebuffer_height = 720;
        frame_desc.mouse_position = (henka_vec2){24.0f, 24.0f};
        frame_desc.mouse_left_down = true;
        frame_desc.mouse_left_pressed = true;
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui,&frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!henka_ui_icon_tile(ui, tile_bounds, &descriptor));
        for (int icon = HENKA_UI_ICON_CUBE; icon < HENKA_UI_ICON_COUNT; ++icon)
        {
            const size_t before = henka_ui_get_draw_line_count(ui);
            HENKA_TEST_ASSERT(henka_ui_draw_icon(ui,(henka_ui_icon)icon,tile_bounds,
                (henka_vec4){1,1,1,1}) == HENKA_SUCCESS);
            HENKA_TEST_ASSERT(henka_ui_get_draw_line_count(ui) > before);
        }
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        frame_desc.mouse_left_down = false;
        frame_desc.mouse_left_pressed = false;
        frame_desc.mouse_left_released = true;
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui,&frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_ui_icon_tile(ui, tile_bounds, &descriptor));
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        henka_ui_set_visible(ui, false);
        henka_ui_set_visible(ui, true);
        frame_desc.mouse_left_released = false;
        frame_desc.mouse_position = (henka_vec2){0.0f,0.0f};
        frame_desc.navigation_down_pressed = true;
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui,&frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(!henka_ui_icon_tile(ui,tile_bounds,&descriptor));
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
        frame_desc.navigation_down_pressed = false;
        frame_desc.navigation_enter_pressed = true;
        HENKA_TEST_ASSERT(henka_ui_begin_frame(ui,&frame_desc) == HENKA_SUCCESS);
        HENKA_TEST_ASSERT(henka_ui_icon_tile(ui,tile_bounds,&descriptor));
        HENKA_TEST_ASSERT(henka_ui_end_frame(ui) == HENKA_SUCCESS);
    }
    henka_ui_destroy(ui);
}
