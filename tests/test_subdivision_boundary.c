#include <henka/authoring_mesh.h>
#include <henka/authoring_modeling.h>
#include <henka/memory.h>

#include <math.h>
#include <stdio.h>

#define CHECK(condition)                                      \
    do                                                        \
    {                                                         \
        if (!(condition))                                     \
        {                                                     \
            fprintf(stderr, "subdivision boundary regression at %d: %s\n", __LINE__, #condition); \
            goto done;                                        \
        }                                                     \
    } while (0)

static int run_case(size_t max_corners, bool expected_success)
{
    henka_authoring_mesh* mesh = NULL;
    int status = 1;
    const henka_authoring_mesh_desc config = {64U, 128U, 64U, max_corners};
    henka_authoring_vertex_id ids[6] = {0};
    henka_authoring_vertex_id center = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_vertex_id midpoint = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id first = HENKA_AUTHORING_INVALID_ID;
    henka_authoring_face_id second = HENKA_AUTHORING_INVALID_ID;
    const henka_vec3 positions[] = {
        {0, 0, 0}, {2, 0, 0}, {2, 1, 0}, {0, 1, 0}, {0, 0, 1}, {2, 0, 1}
    };

    CHECK(henka_authoring_mesh_create(&config, &mesh) == HENKA_SUCCESS);
    for (size_t i = 0U; i < 6U; ++i)
    {
        CHECK(henka_authoring_mesh_add_vertex(mesh, positions[i], (henka_vec2){0, 0}, 0U, &ids[i]) ==
              HENKA_SUCCESS);
    }
    CHECK(henka_authoring_mesh_add_face(mesh, (henka_authoring_vertex_id[]){ids[0], ids[1], ids[2], ids[3]},
                                      4U, 0U, true, &first) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_face(mesh, (henka_authoring_vertex_id[]){ids[1], ids[0], ids[4], ids[5]},
                                      4U, 0U, true, &second) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh, second, 0U, (henka_vec2){0.9f, 0.2f}) ==
          HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh, second, 1U, (henka_vec2){0.3f, 0.6f}) ==
          HENKA_SUCCESS);

    const henka_authoring_edge_id shared = henka_authoring_mesh_get_face(mesh, first)->edges[0];
    CHECK(henka_authoring_mesh_set_edge_seam(mesh, shared, true) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_edge_hard(mesh, shared, true) == HENKA_SUCCESS);
    const henka_authoring_mesh_counts before = henka_authoring_mesh_get_counts(mesh);
    const henka_result result = henka_authoring_mesh_subdivide_face(mesh, first, &center);

    if (!expected_success)
    {
        const henka_authoring_mesh_counts after = henka_authoring_mesh_get_counts(mesh);
        CHECK(result == HENKA_ERROR_LIMIT && center == HENKA_AUTHORING_INVALID_ID);
        CHECK(before.vertices == after.vertices && before.edges == after.edges && before.faces == after.faces);
        CHECK(henka_authoring_mesh_get_face(mesh, first)->corner_count == 4U);
        CHECK(henka_authoring_mesh_get_face(mesh, second)->corner_count == 4U);
        CHECK(henka_authoring_mesh_get_edge(mesh, shared)->hard && henka_authoring_mesh_get_edge(mesh, shared)->seam);
        CHECK(henka_authoring_mesh_validate(mesh));
        puts("Insufficient neighbor capacity rejected without mutation");
        status = 0;
        goto done;
    }

    CHECK(result == HENKA_SUCCESS);
    const henka_authoring_face* neighbor = henka_authoring_mesh_get_face(mesh, second);
    CHECK(neighbor != NULL && neighbor->corner_count == 5U && neighbor->smooth);
    for (size_t i = 0U; i < neighbor->corner_count; ++i)
    {
        const henka_authoring_vertex* vertex = henka_authoring_mesh_get_vertex(mesh, neighbor->vertices[i]);
        CHECK(vertex != NULL);
        if (fabsf(vertex->position.x - 1.0f) < 1e-6f && fabsf(vertex->position.y) < 1e-6f &&
            fabsf(vertex->position.z) < 1e-6f)
        {
            midpoint = vertex->id;
            CHECK(fabsf(neighbor->uvs[i].x - 0.6f) < 1e-6f &&
                  fabsf(neighbor->uvs[i].y - 0.4f) < 1e-6f);
        }
    }
    CHECK(midpoint != HENKA_AUTHORING_INVALID_ID);

    size_t connected = 0U;
    for (size_t i = 0U; i < config.max_edges; ++i)
    {
        henka_authoring_edge_id edge_id;
        if (henka_authoring_mesh_get_edge_id_at(mesh, i, &edge_id) != HENKA_SUCCESS)
        {
            continue;
        }
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh, edge_id);
        CHECK(edge != NULL);
        CHECK(!((edge->vertices[0] == ids[0] && edge->vertices[1] == ids[1]) ||
                (edge->vertices[0] == ids[1] && edge->vertices[1] == ids[0])));
        if ((edge->vertices[0] == midpoint && (edge->vertices[1] == ids[0] || edge->vertices[1] == ids[1])) ||
            (edge->vertices[1] == midpoint && (edge->vertices[0] == ids[0] || edge->vertices[0] == ids[1])))
        {
            CHECK(edge->face_count == 2U && edge->seam && edge->hard);
            ++connected;
        }
    }
    CHECK(connected == 2U && henka_authoring_mesh_validate(mesh));
    puts("Subdivided shared edge remains conforming, UV/hard/seam preserved");
    status = 0;

done:
    henka_authoring_mesh_destroy(mesh);
    return status || henka_memory_get_allocation_count() != 0U;
}

int main(void)
{
    return run_case(8U, true) || run_case(4U, false);
}
