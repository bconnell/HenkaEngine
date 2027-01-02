#include <henka/authoring_stairs.h>
#include <henka/authoring_topology.h>
#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"

#include <errno.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(e) do { if (!(e)) { fprintf(stderr,"stairs line %d: %s\n",__LINE__,#e); return false; } } while (0)

static bool close_value(double a, double b, double tolerance)
{
    return isfinite(a) && isfinite(b) && fabs(a - b) <= tolerance;
}

static bool geometry(henka_authoring_stairs_desc d)
{
    const size_t n = d.step_count;
    const size_t allocations = henka_memory_get_allocation_count();
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_mesh_desc needed = {0};
    CHECK(henka_authoring_stairs_requirements(&d,&needed)==HENKA_SUCCESS);
    CHECK(needed.max_vertices==6U*n+2U && needed.max_edges==13U*n-1U &&
        needed.max_faces==7U*n-1U && needed.max_face_corners==4U);
    CHECK(henka_memory_get_allocation_count()==allocations);
    CHECK(henka_authoring_mesh_create_stairs(&d, &mesh) == HENKA_SUCCESS);
    CHECK(mesh && henka_authoring_mesh_validate(mesh));
    const henka_authoring_mesh_counts counts = henka_authoring_mesh_get_counts(mesh);
    CHECK(counts.vertices == 6U*n+2U && counts.edges == 13U*n-1U && counts.faces == 7U*n-1U);
    const henka_authoring_mesh_desc reserve = henka_authoring_mesh_get_desc(mesh);
    CHECK(reserve.max_vertices == counts.vertices && reserve.max_edges == counts.edges &&
        reserve.max_faces == counts.faces && reserve.max_face_corners == 4U);
    henka_vec3 center, half;
    CHECK(henka_authoring_mesh_get_bounds(mesh, &center, &half) == HENKA_SUCCESS);
    CHECK(close_value(center.x, 0, 1e-5) && close_value(center.z, 0, 1e-5));
    CHECK(close_value(center.y-half.y, 0, 1e-5));
    CHECK(close_value(2.0*half.x,d.width,1e-5) &&
        close_value(2.0*half.y,(double)n*d.rise,1e-4) &&
        close_value(2.0*half.z,(double)n*d.run,1e-4));
    henka_authoring_topology_report report;
    const henka_authoring_topology_options options = henka_authoring_topology_options_default();
    CHECK(henka_authoring_topology_analyze(mesh, &options, &report) == HENKA_SUCCESS);
    CHECK(report.connected_component_count == 1U && report.boundary_edge_count == 0U &&
        report.nonmanifold_edge_count == 0U && report.inconsistent_winding_edge_count == 0U &&
        report.degenerate_face_count == 0U && report.duplicate_face_count == 0U &&
        report.coincident_vertex_pair_count == 0U && report.isolated_vertex_count == 0U);
    CHECK(report.triangle_count == 2U*n-2U && report.quad_count == 5U*n+1U &&
        report.ngon_count == 0U);
    CHECK(report.hard_edge_count > 0U && report.uv_seam_edge_count == report.hard_edge_count);

    henka_authoring_triangle_geometry triangles = {0};
    CHECK(henka_authoring_mesh_export_triangle_geometry(mesh, &triangles) == HENKA_SUCCESS);
    CHECK(triangles.vertex_count == counts.vertices && triangles.index_count == 36U*n);
    henka_authoring_render_data render = {0};
    render.vertex_capacity = 26U*n-2U;
    render.index_capacity = 36U*n;
    render.vertices = henka_calloc(render.vertex_capacity, sizeof(*render.vertices));
    render.indices = henka_calloc(render.index_capacity, sizeof(*render.indices));
    CHECK(render.vertices && render.indices);
    CHECK(henka_authoring_mesh_evaluate(mesh, &render) == HENKA_SUCCESS);
    CHECK(render.index_count == triangles.index_count);
    double volume = 0.0;
    size_t upwards = 0U, downwards = 0U, fronts = 0U, backs = 0U;
    for (size_t i = 0U; i < render.index_count; i += 3U)
    {
        const henka_authoring_render_vertex a = render.vertices[render.indices[i]];
        const henka_authoring_render_vertex b = render.vertices[render.indices[i+1U]];
        const henka_authoring_render_vertex c = render.vertices[render.indices[i+2U]];
        const henka_vec3 cross = henka_vec3_cross(henka_vec3_subtract(b.position,a.position),
            henka_vec3_subtract(c.position,a.position));
        const double geometric_twice_area = henka_vec3_length(cross);
        const double uv_twice_area = ((double)b.uv.x-a.uv.x)*((double)c.uv.y-a.uv.y)-
            ((double)b.uv.y-a.uv.y)*((double)c.uv.x-a.uv.x);
        CHECK(geometric_twice_area > 0.0 &&
            close_value(uv_twice_area, geometric_twice_area, 1e-4));
        CHECK(henka_vec3_dot(a.normal,cross)>0.0f && henka_vec3_dot(b.normal,cross)>0.0f &&
            henka_vec3_dot(c.normal,cross)>0.0f);
        CHECK(a.material_region == d.material_region && b.material_region == d.material_region &&
            c.material_region == d.material_region);
        if (a.normal.y > 0.99f) ++upwards;
        if (a.normal.y < -0.99f) ++downwards;
        if (a.normal.z < -0.99f) ++fronts;
        if (a.normal.z > 0.99f) ++backs;
        volume += (double)henka_vec3_dot(a.position,henka_vec3_cross(b.position,c.position))/6.0;
    }
    CHECK(upwards == 2U*n && downwards == 2U*n && fronts == 2U*n && backs == 2U);
    const double expected = (double)d.width*d.rise*d.run*(double)n*(double)(n+1U)/2.0;
    CHECK(close_value(volume, expected, expected*1e-5+1e-6));
    printf("stairs n=%zu vertices=%zu edges=%zu faces=%zu triangles=%u closed volume=%.8f expected=%.8f\n",
        n,counts.vertices,counts.edges,counts.faces,triangles.index_count/3U,volume,expected);
    henka_free(render.vertices); henka_free(render.indices);
    henka_authoring_triangle_geometry_destroy(&triangles);

    if (n == 12U)
    {
        char path[96];
        FILE* fixture = NULL;
        for (unsigned i = 0U;;++i)
        {
            const int printed = snprintf(path,sizeof(path),"henka-stairs-owned-%u.hams",i);
            CHECK(printed>0 && (size_t)printed<sizeof(path));
#ifdef _WIN32
            const errno_t error = fopen_s(&fixture,path,"wbx");
#else
            errno = 0;
            fixture = fopen(path,"wbx");
            const int error = errno;
#endif
            if (fixture) break;
            CHECK(error == EEXIST && i != UINT32_MAX);
        }
        CHECK(fclose(fixture)==0);
        CHECK(henka_authoring_mesh_save_file(mesh,path)==HENKA_SUCCESS);
        henka_authoring_mesh* loaded = NULL;
        CHECK(henka_authoring_mesh_load_file_new(path,&loaded)==HENKA_SUCCESS);
        bool matches = false;
        CHECK(henka_authoring_mesh_matches_file(loaded,path,&matches)==HENKA_SUCCESS && matches);
        const henka_authoring_mesh_counts lc = henka_authoring_mesh_get_counts(loaded);
        CHECK(lc.vertices==counts.vertices && lc.edges==counts.edges && lc.faces==counts.faces);
        henka_authoring_vertex_id vertex;
        CHECK(henka_authoring_mesh_get_vertex_id_at(loaded,0U,&vertex)==HENKA_SUCCESS);
        const henka_vec3 initial = henka_authoring_mesh_get_vertex(loaded,vertex)->position;
        henka_authoring_mesh_history* history = NULL;
        CHECK(henka_authoring_mesh_history_create(loaded,0U,&history)==HENKA_SUCCESS);
        const henka_vec3 moved = {initial.x-0.1f,initial.y,initial.z};
        CHECK(henka_authoring_mesh_set_vertex_position(loaded,vertex,moved)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_history_checkpoint(history,loaded)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_history_undo(history,loaded)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_vertex(loaded,vertex)->position.x==initial.x);
        CHECK(henka_authoring_mesh_history_redo(history,loaded)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_vertex(loaded,vertex)->position.x==moved.x);
        henka_authoring_mesh_history_destroy(history);
        henka_authoring_mesh_destroy(loaded);
        CHECK(henka_authoring_mesh_save_stl(mesh,path)==HENKA_SUCCESS);
        fixture = NULL;
#ifdef _WIN32
        CHECK(fopen_s(&fixture,path,"rb")==0);
#else
        fixture = fopen(path,"rb");
#endif
        CHECK(fixture);
        unsigned char header[84];
        CHECK(fread(header,1U,sizeof(header),fixture)==sizeof(header));
        CHECK(fclose(fixture)==0);
        const uint32_t count = (uint32_t)header[80] | ((uint32_t)header[81]<<8) |
            ((uint32_t)header[82]<<16) | ((uint32_t)header[83]<<24);
        CHECK(count == 12U*n && remove(path)==0);
    }
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count() == allocations);
    return true;
}

static bool invalid_and_failure(void)
{
    henka_authoring_stairs_desc d = henka_authoring_stairs_desc_default();
    henka_authoring_mesh* mesh = NULL;
    CHECK(henka_authoring_mesh_create_stairs(NULL,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    d.step_count=0U;
    CHECK(henka_authoring_mesh_create_stairs(&d,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    d.step_count=SIZE_MAX;
    CHECK(henka_authoring_mesh_create_stairs(&d,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    d.step_count=2U;
    d.rise=FLT_MAX;
    CHECK(henka_authoring_mesh_create_stairs(&d,&mesh)==HENKA_ERROR_NUMERIC_RANGE && !mesh);
    d.rise=NAN;
    CHECK(henka_authoring_mesh_create_stairs(&d,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    d.rise=0.18f;
    d.width=0.0f;
    CHECK(henka_authoring_mesh_create_stairs(&d,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    d.width=1.0f;
    d.run=-0.28f;
    CHECK(henka_authoring_mesh_create_stairs(&d,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    d.run=0.28f;
    const size_t baseline=henka_memory_get_allocation_count();
    size_t failures=0U;
    bool succeeded=false;
    for (size_t i=0U;i<512U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result result=henka_authoring_mesh_create_stairs(&d,&mesh);
        henka_memory_test_disable_failures();
        if (result==HENKA_SUCCESS) { succeeded=true; break; }
        ++failures;
        CHECK(!mesh && henka_memory_get_allocation_count()==baseline);
    }
    CHECK(succeeded && failures>0U && mesh);
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count()==baseline);
    printf("stairs transactional allocation failures=%zu\n",failures);
    return true;
}

int main(void)
{
    const henka_authoring_stairs_desc d = henka_authoring_stairs_desc_default();
    return geometry((henka_authoring_stairs_desc){1.0f,0.18f,0.28f,1U,7U}) &&
           geometry(d) && geometry((henka_authoring_stairs_desc){1.25f,0.16f,0.31f,1024U,42U}) &&
           invalid_and_failure() ? EXIT_SUCCESS : EXIT_FAILURE;
}
