#include <henka/authoring_architecture.h>

#include <float.h>
#include <math.h>
#include <henka/memory.h>

/* One rectangular through-opening has three column strips and at most
 * three height strips. These are topology-derived, not allocation caps. */
enum { WALL_MAX_COORDINATES = 4, WALL_MAX_CELLS = WALL_MAX_COORDINATES - 1 };

typedef struct wall_grid
{
    size_t nx, ny;
    float x[WALL_MAX_COORDINATES], y[WALL_MAX_COORDINATES];
    float half_thickness;
    bool filled[WALL_MAX_CELLS][WALL_MAX_CELLS];
    bool used[WALL_MAX_COORDINATES][WALL_MAX_COORDINATES];
    henka_authoring_mesh_desc required;
} wall_grid;

/* Boundary walk of each cell is CCW seen from the front (+Z). */
static const int wall_neighbor_x[4] = {0, 1, 0, -1};
static const int wall_neighbor_y[4] = {-1, 0, 1, 0};
static const size_t wall_corner_x[4] = {0U, 1U, 1U, 0U};
static const size_t wall_corner_y[4] = {0U, 0U, 1U, 1U};

static bool wall_positive(float value)
{
    return isfinite(value) && value > 0.0f;
}

static bool wall_neighbor_in_grid(const wall_grid* grid, size_t row, size_t column,
    size_t side, int* out_row, int* out_column)
{
    *out_row = (int)row + wall_neighbor_y[side];
    *out_column = (int)column + wall_neighbor_x[side];
    return *out_row >= 0 && *out_column >= 0 &&
        *out_row < (int)grid->ny - 1 && *out_column < (int)grid->nx - 1;
}

/* The native fan evaluator performs binary32 cross products and squared
 * lengths. Reject only dimensions whose rectangular face areas cannot
 * survive that representation, rather than applying an arbitrary size cap. */
static bool wall_area_representable(double a, double b)
{
    const double area = a * b;
    if (!(area > 0.0) || area > FLT_MAX || area * area > FLT_MAX)
        return false;
    const float rounded = (float)area;
    return isfinite(rounded * rounded) && rounded * rounded > 0.0f;
}

static henka_result wall_make_grid(const henka_authoring_wall_desc* wall, wall_grid* grid)
{
    *grid = (wall_grid){0};
    if (wall == NULL || !wall_positive(wall->length) || !wall_positive(wall->height) ||
        !wall_positive(wall->thickness) || !isfinite(wall->opening_left) ||
        !isfinite(wall->opening_width) || !isfinite(wall->opening_bottom) ||
        !isfinite(wall->opening_height))
        return HENKA_ERROR_INVALID_ARGUMENT;
    grid->half_thickness = wall->thickness * 0.5f;
    if (!wall_positive(grid->half_thickness))
        return HENKA_ERROR_NUMERIC_RANGE;

    grid->x[0] = 0.0f;
    grid->y[0] = 0.0f;
    if (wall->opening == HENKA_AUTHORING_WALL_SOLID)
    {
        if (wall->opening_left != 0.0f || wall->opening_width != 0.0f ||
            wall->opening_bottom != 0.0f || wall->opening_height != 0.0f)
            return HENKA_ERROR_INVALID_ARGUMENT;
        grid->nx = grid->ny = 2U;
        grid->x[1] = wall->length;
        grid->y[1] = wall->height;
    }
    else if (wall->opening == HENKA_AUTHORING_WALL_DOORWAY ||
             wall->opening == HENKA_AUTHORING_WALL_WINDOW)
    {
        const double right = (double)wall->opening_left + wall->opening_width;
        const double top = (double)wall->opening_bottom + wall->opening_height;
        if (!wall_positive(wall->opening_left) || !wall_positive(wall->opening_width) ||
            !wall_positive(wall->opening_height) || right >= wall->length || top >= wall->height ||
            (wall->opening == HENKA_AUTHORING_WALL_DOORWAY && wall->opening_bottom != 0.0f) ||
            (wall->opening == HENKA_AUTHORING_WALL_WINDOW && !wall_positive(wall->opening_bottom)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        grid->nx = 4U;
        grid->x[1] = wall->opening_left;
        grid->x[2] = (float)right;
        grid->x[3] = wall->length;
        if (wall->opening == HENKA_AUTHORING_WALL_DOORWAY)
        {
            grid->ny = 3U;
            grid->y[1] = (float)top;
            grid->y[2] = wall->height;
        }
        else
        {
            grid->ny = 4U;
            grid->y[1] = wall->opening_bottom;
            grid->y[2] = (float)top;
            grid->y[3] = wall->height;
        }
    }
    else
        return HENKA_ERROR_INVALID_ARGUMENT;

    for (size_t column = 0U; column + 1U < grid->nx; ++column)
        if (!(grid->x[column + 1U] > grid->x[column])) return HENKA_ERROR_NUMERIC_RANGE;
    for (size_t row = 0U; row + 1U < grid->ny; ++row)
        if (!(grid->y[row + 1U] > grid->y[row])) return HENKA_ERROR_NUMERIC_RANGE;

    for (size_t row = 0U; row + 1U < grid->ny; ++row)
        for (size_t column = 0U; column + 1U < grid->nx; ++column)
        {
            const bool opening_cell = column == 1U &&
                ((wall->opening == HENKA_AUTHORING_WALL_DOORWAY && row == 0U) ||
                 (wall->opening == HENKA_AUTHORING_WALL_WINDOW && row == 1U));
            grid->filled[row][column] = !opening_cell;
        }

    for (size_t row = 0U; row + 1U < grid->ny; ++row)
        for (size_t column = 0U; column + 1U < grid->nx; ++column)
        {
            if (!grid->filled[row][column]) continue;
            const double dx = (double)grid->x[column + 1U] - grid->x[column];
            const double dy = (double)grid->y[row + 1U] - grid->y[row];
            if (!wall_area_representable(dx, dy)) return HENKA_ERROR_NUMERIC_RANGE;
            grid->required.max_faces += 2U;
            for (size_t side = 0U; side < 4U; ++side)
            {
                const size_t vx = column + wall_corner_x[side];
                const size_t vy = row + wall_corner_y[side];
                if (!grid->used[vy][vx])
                {
                    grid->used[vy][vx] = true;
                    grid->required.max_vertices += 2U;
                }
                int nr, nc;
                if (!wall_neighbor_in_grid(grid,row,column,side,&nr,&nc) ||
                    !grid->filled[nr][nc])
                {
                    if (!wall_area_representable(side % 2U == 0U ? dx : dy,
                            (double)grid->half_thickness * 2.0))
                        return HENKA_ERROR_NUMERIC_RANGE;
                    ++grid->required.max_faces;
                }
            }
        }
    /* Each face has four edges, and a closed manifold shares every edge. */
    grid->required.max_edges = grid->required.max_faces * 2U;
    grid->required.max_face_corners = 4U;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_wall_requirements(
    const henka_authoring_wall_desc* wall, henka_authoring_mesh_desc* out)
{
    if (out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out = (henka_authoring_mesh_desc){0};
    wall_grid grid;
    const henka_result result = wall_make_grid(wall, &grid);
    if (result == HENKA_SUCCESS) *out = grid.required;
    return result;
}

/* Axis-aligned faces use a metre-space chart, continuous along each
 * coplanar strip. The back U direction is reversed to avoid mirroring. */
static henka_result wall_face(henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id ids[4], uint32_t region, size_t side)
{
    henka_authoring_face_id face;
    henka_result result = henka_authoring_mesh_add_face(mesh, ids, 4U, region, false, &face);
    for (size_t i = 0U; i < 4U && result == HENKA_SUCCESS; ++i)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, ids[i]);
        if (vertex == NULL) return HENKA_ERROR_INVALID_STATE;
        const henka_vec3 p = vertex->position;
        henka_vec2 uv;
        if (region == HENKA_AUTHORING_WALL_REGION_FRONT) uv = (henka_vec2){p.x,p.y};
        else if (region == HENKA_AUTHORING_WALL_REGION_BACK) uv = (henka_vec2){-p.x,p.y};
        else
        {
            const float along = side % 2U == 0U ? p.x : p.y;
            uv = (henka_vec2){side < 2U ? along : -along,p.z};
        }
        result = henka_authoring_mesh_set_face_corner_uv(mesh,face,i,uv);
    }
    return result;
}

static int wall_face_axis(const henka_authoring_mesh* mesh, const henka_authoring_face* face)
{
    const henka_vec3 a = henka_authoring_mesh_get_vertex(mesh,face->vertices[0])->position;
    bool x = true, y = true, z = true;
    for (size_t i = 1U; i < face->corner_count; ++i)
    {
        const henka_vec3 b = henka_authoring_mesh_get_vertex(mesh,face->vertices[i])->position;
        x = x && a.x == b.x;
        y = y && a.y == b.y;
        z = z && a.z == b.z;
    }
    return x ? 0 : y ? 1 : z ? 2 : -1;
}

static henka_result wall_mark_edges(henka_authoring_mesh* mesh, size_t edges)
{
    /* Newly populated physical slots have no holes. Avoid scanning unused
     * caller reserve. Coplanar subdivision edges remain soft/non-seams. */
    for (size_t i = 0U; i < edges; ++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id) != HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh,id);
        if (edge == NULL || edge->face_count != 2U) return HENKA_ERROR_INVALID_STATE;
        const henka_authoring_face* a = henka_authoring_mesh_get_face(mesh,edge->faces[0]);
        const henka_authoring_face* b = henka_authoring_mesh_get_face(mesh,edge->faces[1]);
        if (a == NULL || b == NULL) return HENKA_ERROR_INVALID_STATE;
        const int axis_a = wall_face_axis(mesh,a), axis_b = wall_face_axis(mesh,b);
        if (axis_a < 0 || axis_b < 0) return HENKA_ERROR_INVALID_STATE;
        const bool sharp = axis_a != axis_b;
        const bool seam = sharp || a->material_region != b->material_region;
        henka_result result = henka_authoring_mesh_set_edge_hard(mesh,id,sharp);
        if (result == HENKA_SUCCESS) result = henka_authoring_mesh_set_edge_seam(mesh,id,seam);
        if (result != HENKA_SUCCESS) return result;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_create_wall(const henka_authoring_mesh_desc* capacity,
    const henka_authoring_wall_desc* wall, henka_authoring_mesh** out_mesh)
{
    if (out_mesh == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh = NULL;
    if (capacity == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    wall_grid grid;
    henka_result result = wall_make_grid(wall,&grid);
    if (result != HENKA_SUCCESS) return result;
    if (capacity->max_vertices < grid.required.max_vertices ||
        capacity->max_edges < grid.required.max_edges ||
        capacity->max_faces < grid.required.max_faces || capacity->max_face_corners < 4U)
        return HENKA_ERROR_LIMIT;
    henka_authoring_mesh* mesh = NULL;
    result = henka_authoring_mesh_create(capacity,&mesh);
    if (result != HENKA_SUCCESS) return result;

    henka_authoring_vertex_id ids[WALL_MAX_COORDINATES][WALL_MAX_COORDINATES][2] = {0};
    for (size_t row = 0U; row < grid.ny && result == HENKA_SUCCESS; ++row)
        for (size_t column = 0U; column < grid.nx && result == HENKA_SUCCESS; ++column)
        {
            if (!grid.used[row][column]) continue;
            for (size_t side = 0U; side < 2U && result == HENKA_SUCCESS; ++side)
                result = henka_authoring_mesh_add_vertex(mesh,
                    (henka_vec3){grid.x[column],grid.y[row],
                        side == 0U ? -grid.half_thickness : grid.half_thickness},
                    (henka_vec2){grid.x[column],grid.y[row]},0U,&ids[row][column][side]);
        }

    for (size_t row = 0U; row + 1U < grid.ny && result == HENKA_SUCCESS; ++row)
        for (size_t column = 0U; column + 1U < grid.nx && result == HENKA_SUCCESS; ++column)
        {
            if (!grid.filled[row][column]) continue;
            henka_authoring_vertex_id front[4], back[4];
            for (size_t i = 0U; i < 4U; ++i)
            {
                front[i] = ids[row+wall_corner_y[i]][column+wall_corner_x[i]][1];
                back[i] = ids[row+wall_corner_y[i]][column+wall_corner_x[i]][0];
            }
            const henka_authoring_vertex_id reverse[4] = {back[3],back[2],back[1],back[0]};
            result = wall_face(mesh,front,HENKA_AUTHORING_WALL_REGION_FRONT,0U);
            if (result == HENKA_SUCCESS)
                result = wall_face(mesh,reverse,HENKA_AUTHORING_WALL_REGION_BACK,0U);
            for (size_t side = 0U; side < 4U && result == HENKA_SUCCESS; ++side)
            {
                int nr, nc;
                const bool interior = wall_neighbor_in_grid(&grid,row,column,side,&nr,&nc);
                if (interior && grid.filled[nr][nc]) continue;
                const size_t next = (side + 1U) % 4U;
                const henka_authoring_vertex_id boundary[4] = {
                    back[side],back[next],front[next],front[side]};
                result = wall_face(mesh,boundary,
                    interior ? HENKA_AUTHORING_WALL_REGION_REVEAL : HENKA_AUTHORING_WALL_REGION_OUTER_EDGE,
                    side);
            }
        }
    if (result == HENKA_SUCCESS)
    {
        const henka_authoring_mesh_counts actual = henka_authoring_mesh_get_counts(mesh);
        if (actual.vertices != grid.required.max_vertices ||
            actual.edges != grid.required.max_edges || actual.faces != grid.required.max_faces ||
            !henka_authoring_mesh_validate(mesh))
            result = HENKA_ERROR_INVALID_STATE;
        else result = wall_mark_edges(mesh,actual.edges);
    }
    if (result != HENKA_SUCCESS) henka_authoring_mesh_destroy(mesh);
    else *out_mesh = mesh;
    return result;
}
