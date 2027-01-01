#include <henka/authoring_mesh.h>
#include <henka/memory.h>

#include <math.h>
#include <stdio.h>

#define CHECK(condition)                                                        \
    do                                                                          \
    {                                                                           \
        if (!(condition))                                                       \
        {                                                                       \
            fprintf(stderr, "tessellation regression at %d: %s\n", __LINE__, #condition); \
            goto cleanup;                                                       \
        }                                                                       \
    } while (0)

static double triangle_area(henka_vec3 p, henka_vec3 q, henka_vec3 r)
{
    const double a[] = {(double)q.x - p.x, (double)q.y - p.y, (double)q.z - p.z};
    const double b[] = {(double)r.x - p.x, (double)r.y - p.y, (double)r.z - p.z};
    return 0.5 * hypot(hypot(a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2]),
        a[0]*b[1] - a[1]*b[0]);
}

static int check_loop(const henka_vec3* positions, size_t corners, bool exact_collinear)
{
    const henka_authoring_mesh_desc desc = {16U, 32U, 16U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_vertex_id ids[8];
    henka_authoring_face_id face;
    henka_authoring_render_vertex evaluated[8];
    uint32_t indices[18];
    henka_authoring_render_data render = {0};
    henka_authoring_triangle_geometry geometry = {0};
    int status = 1;
    henka_vec3 face_normal;
    size_t boundary_hits[8] = {0};
    render.vertices = evaluated;
    render.vertex_capacity = 8U;
    render.indices = indices;
    render.index_capacity = 18U;
    CHECK(corners >= 3U && corners <= 8U);
    CHECK(henka_authoring_mesh_create(&desc, &mesh) == HENKA_SUCCESS);
    for (size_t i = 0U; i < corners; ++i)
    {
        CHECK(henka_authoring_mesh_add_vertex(mesh, positions[i],
            (henka_vec2){(float)i, 0.0f}, 0U, &ids[i]) == HENKA_SUCCESS);
    }
    CHECK(henka_authoring_mesh_add_face(mesh, ids, corners, 0U, false, &face) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_face_normal(mesh, face, &face_normal) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_evaluate(mesh, &render) == HENKA_SUCCESS);
    CHECK(render.vertex_count == corners && render.index_count == 3U*(corners - 2U));
    for (size_t i = 0U; i < corners; ++i)
    {
        CHECK(henka_vec3_dot(render.vertices[i].normal, face_normal) > 0.999999f);
    }
    double old_fan_area = 0.0, evaluated_area = 0.0;
    for (size_t i = 1U; i + 1U < corners; ++i)
    {
        old_fan_area += triangle_area(positions[0], positions[i], positions[i + 1U]);
    }
    for (size_t i = 0U; i < render.index_count; i += 3U)
    {
        const size_t id[] = {indices[i], indices[i + 1U], indices[i + 2U]};
        CHECK(id[0] < corners && id[1] < corners && id[2] < corners);
        const double area = triangle_area(evaluated[id[0]].position, evaluated[id[1]].position,
            evaluated[id[2]].position);
        if (exact_collinear) CHECK(area > 0.0);
        evaluated_area += area;
        for (size_t j = 0U; j < 3U; ++j)
        {
            const size_t a = id[j], b = id[(j + 1U) % 3U];
            if (b == (a + 1U) % corners && area > 0.0) ++boundary_hits[a];
        }
    }
    if (exact_collinear)
    {
        CHECK(fabs(evaluated_area - old_fan_area) < 1e-12);
        for (size_t i = 0U; i < corners; ++i) CHECK(boundary_hits[i] == 1U);
        CHECK(henka_authoring_mesh_export_triangle_geometry(mesh, &geometry) == HENKA_SUCCESS);
        CHECK(geometry.vertex_count == corners && geometry.index_count == render.index_count);
        for (size_t i = 0U; i < geometry.index_count; i += 3U)
        {
            CHECK(geometry.indices[i] < geometry.vertex_count &&
                geometry.indices[i + 1U] < geometry.vertex_count &&
                geometry.indices[i + 2U] < geometry.vertex_count);
            CHECK(triangle_area(geometry.positions[geometry.indices[i]],
                geometry.positions[geometry.indices[i + 1U]],
                geometry.positions[geometry.indices[i + 2U]]) > 0.0);
        }
    }
    CHECK(henka_authoring_mesh_validate(mesh));
    status = 0;
cleanup:
    henka_authoring_triangle_geometry_destroy(&geometry);
    henka_authoring_mesh_destroy(mesh);
    return status || henka_memory_get_allocation_count() != 0U;
}

int main(void)
{
    const henka_vec3 planar[] = {{0,0,0},{1,0,0},{2,0,0},{2,1,0},{0,1,0}};
    const henka_vec3 warped_prefix[] = {{0,0,0},{1,0,0},{2,0,0},{2,1,0.3f},{0,1,0}};
    const henka_vec3 warped_suffix[] = {{2,0,0},{2,1,0.3f},{0,1,0},{0,0,0},{1,0,0}};
    const henka_vec3 warped_both[] = {{0,0,0},{1,0,0},{2,0,0},{2,1,0.3f},{0,1,0},{0,0.5f,0}};
    const henka_vec3 near_collinear[] =
        {{0,0,0},{1,1,1.00000011920928955f},{2,2,2},{2,3,2},{0,1,0}};
    if (check_loop(planar, 5U, true) ||
        check_loop(warped_prefix, 5U, true) ||
        check_loop(warped_suffix, 5U, true) ||
        check_loop(warped_both, 6U, true) ||
        check_loop(near_collinear, 5U, false))
    {
        return 1;
    }
    puts("Native tessellation and canonical normals preserve planar/warped boundaries.");
    return 0;
}
