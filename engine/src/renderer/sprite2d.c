#include <henka/sprite2d.h>

#include <henka/model.h>

henka_result henka_sprite2d_create_mesh(
    henka_engine* engine, const henka_sprite2d_region* region, henka_mesh** out_mesh)
{
    henka_sprite2d_quad quad;
    henka_model_vertex vertices[4] = {0};
    henka_model_data model = {0};
    henka_result result;
    if (engine == NULL || out_mesh == NULL || *out_mesh != NULL)
        return HENKA_ERROR_INVALID_ARGUMENT;
    result = henka_sprite2d_build_quad(region, &quad);
    if (result != HENKA_SUCCESS)
        return result;
    for (unsigned int index = 0U; index < 4U; ++index)
    {
        vertices[index].position = (henka_vec3){quad.position[index].x, quad.position[index].y, 0.0f};
        vertices[index].normal = (henka_vec3){0.0f, 0.0f, 1.0f};
        vertices[index].uv = quad.uv[index];
        vertices[index].uv1 = quad.uv[index];
        vertices[index].uv1_valid = true;
        vertices[index].color = (henka_vec4){1.0f, 1.0f, 1.0f, 1.0f};
    }
    model.vertices = vertices;
    model.vertex_count = 4U;
    model.indices = quad.indices;
    model.index_count = 6U;
    return henka_mesh_create_from_model_data(engine, &model, out_mesh);
}
