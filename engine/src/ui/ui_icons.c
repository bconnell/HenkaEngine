#include <henka/ui_icons.h>

#include <math.h>

#include "ui_internal.h"

static bool henka_ui_icon_bounds_are_valid(henka_ui_rect bounds)
{
    return isfinite((double)bounds.x) != 0 &&
        isfinite((double)bounds.y) != 0 &&
        isfinite((double)bounds.width) != 0 &&
        isfinite((double)bounds.height) != 0 &&
        bounds.width >= 8.0f && bounds.height >= 8.0f;
}

static henka_result henka_ui_draw_icon_polyline(
    henka_ui_context* context,
    const henka_vec2* points,
    size_t point_count,
    henka_vec4 color)
{
    return henka_ui_overlay_polyline(context, points, point_count, 1.5f, color);
}

const char* henka_ui_icon_name(henka_ui_icon icon)
{
    static const char* const names[HENKA_UI_ICON_COUNT] = {
        "select",
        "move",
        "rotate",
        "scale",
        "snap",
        "save",
        "undo",
        "redo",
        "build",
        "play",
        "world", "cube", "cylinder", "cone", "uv_sphere", "quad_sphere",
        "grid", "tube", "torus", "capsule", "tree", "grass", "vessel"};

    if (icon < 0 || icon >= HENKA_UI_ICON_COUNT)
    {
        return NULL;
    }
    return names[icon];
}

/* Project original, normalized wire silhouettes onto the same native
 * polyline renderer used by the other Henka tools. No texture or font
 * glyph dependency; geometry remains recognizable at compact sizes. */
static henka_result henka_ui_primitive_path(
    henka_ui_context* context, float x, float y, float radius,
    const henka_vec2* path, size_t count, henka_vec4 color)
{
    henka_vec2 points[16];
    if (count > sizeof(points) / sizeof(points[0])) return HENKA_ERROR_LIMIT;
    for (size_t i = 0U; i < count; ++i)
        points[i] = (henka_vec2){x + path[i].x * radius, y + path[i].y * radius};
    return henka_ui_draw_icon_polyline(context, points, count, color);
}

static henka_result henka_ui_primitive_ellipse(
    henka_ui_context* context, float x, float y, float rx, float ry, henka_vec4 color)
{
    henka_vec2 points[25];
    for (size_t i = 0U; i < sizeof(points) / sizeof(points[0]); ++i)
    {
        const float angle = (float)i * 6.283185307179586f / 24.0f;
        points[i] = (henka_vec2){x + cosf(angle) * rx, y + sinf(angle) * ry};
    }
    return henka_ui_draw_icon_polyline(context, points, 25U, color);
}

static henka_result henka_ui_draw_primitive_icon(
    henka_ui_context* context, henka_ui_icon icon, float x, float y, float r, henka_vec4 color)
{
    henka_result result;
#define PATH(...) do { \
    const henka_vec2 path[] = {__VA_ARGS__}; \
    result = henka_ui_primitive_path(context, x, y, r, path, sizeof(path)/sizeof(path[0]), color); \
    if (result != HENKA_SUCCESS) return result; \
} while (0)
#define OVAL(cx, cy, rx, ry) do { \
    result = henka_ui_primitive_ellipse(context, x+(cx)*r, y+(cy)*r, (rx)*r, (ry)*r, color); \
    if (result != HENKA_SUCCESS) return result; \
} while (0)
    switch (icon)
    {
        case HENKA_UI_ICON_CUBE:
            PATH({-0.85f,-0.45f},{0.0f,-0.9f},{0.85f,-0.45f},{0.85f,0.45f},
                {0.0f,0.9f},{-0.85f,0.45f},{-0.85f,-0.45f},{0.0f,0.0f},{0.85f,-0.45f});
            PATH({0.0f,0.0f},{0.0f,0.9f});
            break;
        case HENKA_UI_ICON_CYLINDER:
            OVAL(0.0f,-0.62f,0.67f,0.28f);
            PATH({-0.67f,-0.62f},{-0.67f,0.62f},{-0.48f,0.82f},{0.0f,0.9f},
                {0.48f,0.82f},{0.67f,0.62f},{0.67f,-0.62f});
            break;
        case HENKA_UI_ICON_CONE:
            OVAL(0.0f,0.62f,0.75f,0.28f);
            PATH({-0.75f,0.62f},{0.0f,-0.92f},{0.75f,0.62f});
            break;
        case HENKA_UI_ICON_UV_SPHERE:
            OVAL(0.0f,0.0f,0.86f,0.86f); OVAL(0.0f,0.0f,0.38f,0.86f);
            OVAL(0.0f,0.0f,0.86f,0.3f);
            break;
        case HENKA_UI_ICON_QUAD_SPHERE:
            OVAL(0.0f,0.0f,0.87f,0.87f);
            PATH({-0.56f,-0.64f},{-0.39f,-0.36f},{-0.44f,0.36f},{-0.56f,0.64f});
            PATH({0.56f,-0.64f},{0.39f,-0.36f},{0.44f,0.36f},{0.56f,0.64f});
            PATH({-0.78f,-0.35f},{-0.39f,-0.36f},{0.39f,-0.36f},{0.78f,-0.35f});
            PATH({-0.78f,0.35f},{-0.44f,0.36f},{0.44f,0.36f},{0.78f,0.35f});
            break;
        case HENKA_UI_ICON_GRID:
            PATH({-0.96f,0.1f},{0.0f,-0.48f},{0.96f,0.1f},{0.0f,0.68f},{-0.96f,0.1f});
            PATH({-0.64f,-0.093f},{0.32f,0.487f});
            PATH({-0.32f,-0.287f},{0.64f,0.293f});
            PATH({0.32f,-0.287f},{-0.64f,0.293f});
            PATH({0.64f,-0.093f},{-0.32f,0.487f});
            break;
        case HENKA_UI_ICON_TUBE:
            OVAL(0.0f,-0.62f,0.72f,0.30f); OVAL(0.0f,-0.62f,0.42f,0.15f);
            PATH({-0.72f,-0.62f},{-0.72f,0.63f},{-0.5f,0.83f},{0.0f,0.91f},
                {0.5f,0.83f},{0.72f,0.63f},{0.72f,-0.62f});
            break;
        case HENKA_UI_ICON_TORUS:
            OVAL(0.0f,0.0f,0.91f,0.66f); OVAL(0.0f,-0.08f,0.43f,0.28f);
            PATH({-0.88f,0.12f},{-0.67f,0.56f},{0.0f,0.78f},{0.67f,0.56f},{0.88f,0.12f});
            break;
        case HENKA_UI_ICON_CAPSULE:
            PATH({-0.57f,-0.36f},{-0.49f,-0.66f},{-0.29f,-0.84f},{0.0f,-0.91f},
                {0.29f,-0.84f},{0.49f,-0.66f},{0.57f,-0.36f},{0.57f,0.36f},
                {0.49f,0.66f},{0.29f,0.84f},{0.0f,0.91f},{-0.29f,0.84f},
                {-0.49f,0.66f},{-0.57f,0.36f},{-0.57f,-0.36f});
            PATH({-0.55f,-0.36f},{0.0f,-0.21f},{0.55f,-0.36f});
            PATH({-0.55f,0.36f},{0.0f,0.51f},{0.55f,0.36f});
            break;
        case HENKA_UI_ICON_TREE:
            PATH({0.0f,-0.94f},{-0.63f,-0.25f},{-0.36f,-0.25f},{-0.83f,0.4f},
                {-0.16f,0.4f},{-0.16f,0.92f},{0.16f,0.92f},{0.16f,0.4f},
                {0.83f,0.4f},{0.36f,-0.25f},{0.63f,-0.25f},{0.0f,-0.94f});
            break;
        case HENKA_UI_ICON_GRASS:
            PATH({-0.31f,0.78f},{-0.49f,0.11f},{-0.87f,-0.5f},{-0.34f,-0.13f},{0.0f,0.78f});
            PATH({-0.13f,0.78f},{-0.2f,-0.25f},{0.02f,-0.91f},{0.16f,-0.08f},{0.13f,0.78f});
            PATH({0.25f,0.78f},{0.34f,0.07f},{0.86f,-0.45f},{0.67f,0.1f},{0.48f,0.78f});
            PATH({-0.86f,0.78f},{0.86f,0.78f});
            break;
        case HENKA_UI_ICON_VESSEL:
            OVAL(0.0f,-0.77f,0.38f,0.16f);
            PATH({-0.38f,-0.77f},{-0.31f,-0.38f},{-0.66f,0.08f},{-0.7f,0.46f},
                {-0.49f,0.81f},{0.0f,0.91f},{0.49f,0.81f},{0.7f,0.46f},
                {0.66f,0.08f},{0.31f,-0.38f},{0.38f,-0.77f});
            break;
        default: return HENKA_ERROR_INVALID_ARGUMENT;
    }
#undef PATH
#undef OVAL
    return HENKA_SUCCESS;
}

henka_result henka_ui_draw_icon(
    henka_ui_context* context,
    henka_ui_icon icon,
    henka_ui_rect bounds,
    henka_vec4 color)
{
    const float x = bounds.x + bounds.width * 0.5f;
    const float y = bounds.y + bounds.height * 0.5f;
    const float radius = fminf(bounds.width, bounds.height) * 0.32f;
    henka_vec2 points[8];

    if (context == NULL || !henka_ui_icon_bounds_are_valid(bounds) ||
        !isfinite((double)color.x) || !isfinite((double)color.y) ||
        !isfinite((double)color.z) || !isfinite((double)color.w) ||
        henka_ui_icon_name(icon) == NULL)
    {
        return HENKA_ERROR_INVALID_ARGUMENT;
    }

    switch (icon)
    {
        case HENKA_UI_ICON_SELECT:
            points[0] = (henka_vec2){x - radius * 0.35f, y - radius};
            points[1] = (henka_vec2){x - radius * 0.35f, y + radius * 0.8f};
            points[2] = (henka_vec2){x + radius * 0.05f, y + radius * 0.45f};
            points[3] = (henka_vec2){x + radius * 0.35f, y + radius};
            points[4] = (henka_vec2){x + radius * 0.55f, y + radius * 0.8f};
            points[5] = (henka_vec2){x + radius * 0.05f, y - radius * 0.1f};
            points[6] = (henka_vec2){x + radius * 0.45f, y - radius * 0.1f};
            points[7] = points[0];
            return henka_ui_draw_icon_polyline(context, points, 8U, color);
        case HENKA_UI_ICON_MOVE:
        {
            henka_result result;
            points[0] = (henka_vec2){x, y - radius};
            points[1] = (henka_vec2){x - radius * 0.25f, y - radius * 0.65f};
            points[2] = (henka_vec2){x + radius * 0.25f, y - radius * 0.65f};
            points[3] = points[0];
            points[4] = (henka_vec2){x, y + radius};
            points[5] = (henka_vec2){x - radius * 0.25f, y + radius * 0.65f};
            points[6] = (henka_vec2){x + radius * 0.25f, y + radius * 0.65f};
            points[7] = points[4];
            result = henka_ui_draw_icon_polyline(context, points, 4U, color);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            result = henka_ui_draw_icon_polyline(context, &points[4], 4U, color);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            return henka_ui_overlay_line(
                context,
                (henka_vec2){x - radius, y},
                (henka_vec2){x + radius, y},
                1.5f,
                color);
        }
        case HENKA_UI_ICON_ROTATE:
            points[0] = (henka_vec2){x + radius * 0.1f, y - radius};
            points[1] = (henka_vec2){x + radius * 0.65f, y - radius * 0.55f};
            points[2] = (henka_vec2){x + radius * 0.8f, y + radius * 0.1f};
            points[3] = (henka_vec2){x + radius * 0.45f, y + radius * 0.7f};
            points[4] = (henka_vec2){x - radius * 0.2f, y + radius * 0.8f};
            points[5] = (henka_vec2){x - radius * 0.7f, y + radius * 0.35f};
            points[6] = (henka_vec2){x - radius * 0.8f, y - radius * 0.25f};
            points[7] = (henka_vec2){x - radius * 0.35f, y - radius * 0.75f};
            return henka_ui_draw_icon_polyline(context, points, 8U, color);
        case HENKA_UI_ICON_SCALE:
            points[0] = (henka_vec2){x - radius, y - radius * 0.55f};
            points[1] = (henka_vec2){x - radius * 0.55f, y - radius};
            points[2] = (henka_vec2){x - radius * 0.55f, y - radius * 0.7f};
            points[3] = (henka_vec2){x + radius * 0.7f, y + radius * 0.55f};
            points[4] = (henka_vec2){x + radius, y + radius * 0.55f};
            points[5] = (henka_vec2){x + radius * 0.55f, y + radius};
            points[6] = (henka_vec2){x + radius * 0.55f, y + radius * 0.7f};
            points[7] = (henka_vec2){x - radius * 0.7f, y - radius * 0.55f};
            return henka_ui_draw_icon_polyline(context, points, 8U, color);
        case HENKA_UI_ICON_SNAP:
            points[0] = (henka_vec2){x - radius * 0.7f, y - radius * 0.7f};
            points[1] = (henka_vec2){x + radius * 0.7f, y - radius * 0.7f};
            points[2] = (henka_vec2){x + radius * 0.7f, y + radius * 0.7f};
            points[3] = (henka_vec2){x - radius * 0.7f, y + radius * 0.7f};
            points[4] = points[0];
            return henka_ui_draw_icon_polyline(context, points, 5U, color);
        case HENKA_UI_ICON_SAVE:
            points[0] = (henka_vec2){x - radius * 0.8f, y - radius * 0.8f};
            points[1] = (henka_vec2){x + radius * 0.8f, y - radius * 0.8f};
            points[2] = (henka_vec2){x + radius * 0.8f, y + radius * 0.8f};
            points[3] = (henka_vec2){x - radius * 0.8f, y + radius * 0.8f};
            points[4] = points[0];
            return henka_ui_draw_icon_polyline(context, points, 5U, color);
        case HENKA_UI_ICON_UNDO:
        case HENKA_UI_ICON_REDO:
            points[0] = (henka_vec2){x - radius * 0.8f, y};
            points[1] = (henka_vec2){x - radius * 0.35f, y - radius * 0.6f};
            points[2] = (henka_vec2){x + radius * 0.55f, y - radius * 0.5f};
            points[3] = (henka_vec2){x + radius * 0.8f, y + radius * 0.1f};
            points[4] = (henka_vec2){x + radius * 0.35f, y + radius * 0.7f};
            points[5] = (henka_vec2){x - radius * 0.35f, y + radius * 0.55f};
            points[6] = points[0];
            if (icon == HENKA_UI_ICON_REDO)
            {
                size_t index;
                for (index = 0U; index < 7U; ++index)
                {
                    points[index].x = 2.0f * x - points[index].x;
                }
            }
            return henka_ui_draw_icon_polyline(context, points, 7U, color);
        case HENKA_UI_ICON_BUILD:
        {
            henka_result result;
            points[0] = (henka_vec2){x - radius * 0.7f, y - radius * 0.55f};
            points[1] = (henka_vec2){x + radius * 0.7f, y - radius * 0.55f};
            points[2] = (henka_vec2){x + radius * 0.7f, y - radius * 0.1f};
            points[3] = (henka_vec2){x - radius * 0.7f, y - radius * 0.1f};
            points[4] = points[0];
            result = henka_ui_draw_icon_polyline(context, points, 5U, color);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            return henka_ui_overlay_line(
                context,
                (henka_vec2){x - radius * 0.35f, y - radius * 0.1f},
                (henka_vec2){x + radius * 0.45f, y + radius * 0.8f},
                1.5f,
                color);
        }
        case HENKA_UI_ICON_PLAY:
            points[0] = (henka_vec2){x - radius * 0.55f, y - radius * 0.8f};
            points[1] = (henka_vec2){x + radius * 0.7f, y};
            points[2] = (henka_vec2){x - radius * 0.55f, y + radius * 0.8f};
            points[3] = points[0];
            return henka_ui_draw_icon_polyline(context, points, 4U, color);
        case HENKA_UI_ICON_WORLD:
        {
            henka_result result;
            points[0] = (henka_vec2){x, y - radius};
            points[1] = (henka_vec2){x + radius * 0.7f, y - radius * 0.7f};
            points[2] = (henka_vec2){x + radius, y};
            points[3] = (henka_vec2){x + radius * 0.7f, y + radius * 0.7f};
            points[4] = (henka_vec2){x, y + radius};
            points[5] = (henka_vec2){x - radius * 0.7f, y + radius * 0.7f};
            points[6] = (henka_vec2){x - radius, y};
            points[7] = (henka_vec2){x - radius * 0.7f, y - radius * 0.7f};
            result = henka_ui_draw_icon_polyline(context, points, 8U, color);
            if (result != HENKA_SUCCESS)
            {
                return result;
            }
            return henka_ui_overlay_line(
                context,
                (henka_vec2){x - radius, y},
                (henka_vec2){x + radius, y},
                1.5f,
                color);
        }
        case HENKA_UI_ICON_CUBE:
        case HENKA_UI_ICON_CYLINDER:
        case HENKA_UI_ICON_CONE:
        case HENKA_UI_ICON_UV_SPHERE:
        case HENKA_UI_ICON_QUAD_SPHERE:
        case HENKA_UI_ICON_GRID:
        case HENKA_UI_ICON_TUBE:
        case HENKA_UI_ICON_TORUS:
        case HENKA_UI_ICON_CAPSULE:
        case HENKA_UI_ICON_TREE:
        case HENKA_UI_ICON_GRASS:
        case HENKA_UI_ICON_VESSEL:
            return henka_ui_draw_primitive_icon(context, icon, x, y, radius * 1.22f, color);
        case HENKA_UI_ICON_COUNT:
        default:
            points[0] = (henka_vec2){x - radius * 0.7f, y - radius * 0.7f};
            points[1] = (henka_vec2){x + radius * 0.7f, y};
            points[2] = (henka_vec2){x - radius * 0.7f, y + radius * 0.7f};
            points[3] = points[0];
            return henka_ui_draw_icon_polyline(context, points, 4U, color);
    }
}

bool henka_ui_tool_button(
    henka_ui_context* context,
    henka_ui_rect bounds,
    const henka_ui_tool_button_desc* desc)
{
    const henka_vec2 mouse_position = henka_ui_get_mouse_position(context);
    const henka_ui_rect icon_bounds = {
        bounds.x + 6.0f,
        bounds.y + 6.0f,
        fminf(20.0f, bounds.width - 12.0f),
        fminf(20.0f, bounds.height - 12.0f)};
    const henka_ui_rect label_bounds = {
        bounds.x + 32.0f,
        bounds.y,
        bounds.width - 36.0f,
        bounds.height};
    bool clicked;

    if (context == NULL || desc == NULL || desc->id == NULL || desc->label == NULL ||
        desc->tooltip == NULL || !henka_ui_icon_bounds_are_valid(bounds) ||
        bounds.width < 44.0f || bounds.height < 28.0f ||
        henka_ui_icon_name(desc->icon) == NULL)
    {
        return false;
    }

    if (desc->enabled)
    {
        clicked = desc->selected
            ? henka_ui_selectable(context, desc->id, bounds, "", true)
            : henka_ui_button(context, desc->id, bounds, "");
    }
    else
    {
        clicked = false;
        (void)henka_ui_overlay_rect(
            context,
            bounds,
            (henka_vec4){0.12f, 0.14f, 0.17f, 0.72f});
    }

    (void)henka_ui_draw_icon(
        context,
        desc->icon,
        icon_bounds,
        desc->enabled
            ? (henka_vec4){0.72f, 0.82f, 0.90f, 1.0f}
            : (henka_vec4){0.40f, 0.45f, 0.51f, 1.0f});
    (void)henka_ui_draw_fit_semantic_text_centered(
        context,
        label_bounds,
        0.0f,
        1.0f,
        desc->label,
        desc->enabled ? HENKA_UI_COLOR_NORMAL : HENKA_UI_COLOR_DISABLED);

    if (henka_ui_rect_contains(bounds, mouse_position) &&
        desc->tooltip[0] != '\0')
    {
        henka_ui_queue_hover_tooltip(context, bounds, desc->tooltip);
    }
    return clicked;
}

bool henka_ui_icon_tile(
    henka_ui_context* context, henka_ui_rect bounds, const henka_ui_tool_button_desc* desc)
{
    int label_width = 0, label_height = 0;
    if (context == NULL || desc == NULL || desc->id == NULL || desc->label == NULL ||
        desc->tooltip == NULL || !henka_ui_icon_bounds_are_valid(bounds) ||
        bounds.width < 48.0f || bounds.height < 44.0f ||
        henka_ui_icon_name(desc->icon) == NULL ||
        henka_ui_measure_text_for_context(context, desc->label, 0.85f,
            &label_width, &label_height) != HENKA_SUCCESS ||
        label_width <= 0 || label_height <= 0)
        return false;
    const float label_extent = fminf((float)label_height, bounds.height - 16.0f);
    const float icon_size = fminf(bounds.width - 8.0f,
        bounds.height - label_extent - 8.0f);
    const henka_ui_rect icon_bounds = {
        bounds.x + (bounds.width - icon_size) * 0.5f,
        bounds.y + 4.0f, icon_size, icon_size};
    const henka_ui_rect label_bounds = {
        bounds.x + 3.0f, bounds.y + bounds.height - label_extent - 3.0f,
        bounds.width - 6.0f, label_extent};
    bool clicked = false;
    if (desc->enabled)
        clicked = desc->selected ? henka_ui_navigation_selectable(context, desc->id, bounds, "", true)
            : henka_ui_navigation_button(context, desc->id, bounds, "");
    else
        (void)henka_ui_overlay_rect(context, bounds, (henka_vec4){0.12f,0.14f,0.17f,0.72f});
    (void)henka_ui_draw_icon(context, desc->icon, icon_bounds,
        desc->enabled ? (henka_vec4){0.72f,0.82f,0.90f,1.0f}
                      : (henka_vec4){0.40f,0.45f,0.51f,1.0f});
    (void)henka_ui_draw_fit_semantic_text_centered(context, label_bounds,
        0.0f, 0.85f, desc->label, desc->enabled ? HENKA_UI_COLOR_NORMAL : HENKA_UI_COLOR_DISABLED);
    if (desc->tooltip[0] != '\0' &&
        henka_ui_rect_contains(bounds, henka_ui_get_mouse_position(context)))
        henka_ui_queue_hover_tooltip(context, bounds, desc->tooltip);
    return clicked;
}
