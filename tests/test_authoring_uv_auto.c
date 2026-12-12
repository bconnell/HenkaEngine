#include <henka/authoring_modeling.h>
#include <henka/authoring_uv.h>

#include <math.h>
#include <float.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expression) do { if (!(expression)) { \
    fprintf(stderr,"Automatic UV regression line %d: %s\n",__LINE__,#expression); \
    return false; } } while (0)

static bool check_uv(const henka_authoring_mesh* mesh,double scale)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        double area=0;
        for (size_t j=0;j<f->corner_count;++j)
        {
            const size_t k=(j+1U)%f->corner_count;
            const henka_vec2 a=f->uvs[j],b=f->uvs[k];
            CHECK(a.x>0 && a.x<1 && a.y>0 && a.y<1);
            area+=(double)a.x*b.y-(double)a.y*b.x;
            if (scale>0)
            {
                const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
                const henka_vec3 q=henka_authoring_mesh_get_vertex(mesh,f->vertices[k])->position;
                const double length=hypot(hypot((double)p.x-q.x,(double)p.y-q.y),(double)p.z-q.z);
                CHECK(fabs(hypot((double)a.x-b.x,(double)a.y-b.y)-length*scale)<1e-6);
            }
        }
        CHECK(area>0);
    }
    return true;
}

static bool test_grid_and_box(void)
{
    const henka_authoring_mesh_desc d={128U,256U,128U,8U};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_uv_atlas_report report;
    CHECK(henka_authoring_mesh_create_grid(&d,4,2,4U,2U,&mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_unwrap_auto(mesh,0.01f,&report)==HENKA_SUCCESS);
    CHECK(report.chart_count==1U && report.added_seams==0U && report.atlas_scale>0);
    CHECK(check_uv(mesh,report.atlas_scale));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,4,2,1,&mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_unwrap_auto(mesh,0.01f,&report)==HENKA_SUCCESS);
    CHECK(report.chart_count==6U && report.added_seams==12U);
    CHECK(check_uv(mesh,report.atlas_scale));
    henka_vec2 before[6][4];
    for (size_t i=0;i<6U;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        for (size_t j=0;j<4U;++j) before[i][j]=f->uvs[j];
    }
    CHECK(henka_authoring_mesh_unwrap_auto(mesh,0.01f,&report)==HENKA_SUCCESS);
    CHECK(report.chart_count==6U && report.added_seams==0U);
    for (size_t i=0;i<6U;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        for (size_t j=0;j<4U;++j)
            CHECK(f->uvs[j].x==before[i][j].x && f->uvs[j].y==before[i][j].y);
    }
    CHECK(henka_authoring_mesh_unwrap_auto(mesh,0.49f,&report)==HENKA_ERROR_LIMIT);
    CHECK(report.chart_count==0U);
    for (size_t i=0;i<6U;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        for (size_t j=0;j<4U;++j)
            CHECK(f->uvs[j].x==before[i][j].x && f->uvs[j].y==before[i][j].y);
    }
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_curved_and_rejected(void)
{
    const henka_authoring_mesh_desc d={128U,256U,128U,8U};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_uv_atlas_report report;
    CHECK(henka_authoring_mesh_create_uv_sphere(&d,1,8U,4U,&mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_unwrap_auto(mesh,0.002f,&report)==HENKA_SUCCESS);
    CHECK(report.chart_count>6U && check_uv(mesh,0));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;

    CHECK(henka_authoring_mesh_create(&d,&mesh)==HENKA_SUCCESS);
    const henka_vec3 p[5]={{0,0,0},{2,0,0},{1,0,0.5f},{2,0,2},{0,0,2}};
    henka_authoring_vertex_id ids[5];
    for (size_t i=0;i<5U;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,p[i],(henka_vec2){0.25f,0.5f},0,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_add_face(mesh,ids,5U,0,false,&face)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_unwrap_auto(mesh,0.01f,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_authoring_mesh_get_face(mesh,face)->uvs[0].x==0.25f);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_affine_uv(void)
{
    const henka_authoring_mesh_desc d = {32U, 64U, 32U, 8U};
    henka_authoring_mesh* mesh = NULL;
    henka_authoring_face_id ids[2];
    henka_vec2 original[2][4];
    CHECK(henka_authoring_mesh_create_grid(&d, 2, 1, 2U, 1U, &mesh) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_unwrap_auto(mesh, 0.01f, NULL) == HENKA_SUCCESS);
    for (size_t i = 0U; i < 2U; ++i)
    {
        CHECK(henka_authoring_mesh_get_face_id_at(mesh, i, &ids[i]) == HENKA_SUCCESS);
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, ids[i]);
        CHECK(face->corner_count == 4U);
        for (size_t j = 0U; j < 4U; ++j) original[i][j] = face->uvs[j];
    }
    const henka_vec2 pivot = {0.5f, 0.5f};
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], true, (henka_vec2){1, 1},
        1.5707963267948966f, pivot, (henka_vec2){0.125f, -0.25f}) == HENKA_SUCCESS);
    henka_vec2 rotated[2][4];
    for (size_t i = 0U; i < 2U; ++i)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, ids[i]);
        for (size_t j = 0U; j < 4U; ++j)
        {
            rotated[i][j] = face->uvs[j];
            CHECK(fabsf(face->uvs[j].x - (1.125f - original[i][j].y)) < 1e-6f);
            CHECK(fabsf(face->uvs[j].y - (original[i][j].x - 0.25f)) < 1e-6f);
        }
    }
    CHECK(!henka_authoring_mesh_faces_share_uv_seam(mesh, ids[0], ids[1]));
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], true, (henka_vec2){FLT_MAX, FLT_MAX},
        0, (henka_vec2){-1, -1}, (henka_vec2){FLT_MAX, FLT_MAX}) == HENKA_ERROR_NUMERIC_RANGE);
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], false, (henka_vec2){0, 1},
        0, pivot, (henka_vec2){0, 0}) == HENKA_ERROR_INVALID_ARGUMENT);
    for (size_t i = 0U; i < 2U; ++i)
    {
        const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh, ids[i]);
        for (size_t j = 0U; j < 4U; ++j)
            CHECK(face->uvs[j].x == rotated[i][j].x && face->uvs[j].y == rotated[i][j].y);
    }
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], false, (henka_vec2){-1, 1},
        0, pivot, (henka_vec2){0, 0}) == HENKA_SUCCESS);
    const henka_authoring_face* first = henka_authoring_mesh_get_face(mesh, ids[0]);
    const henka_authoring_face* second = henka_authoring_mesh_get_face(mesh, ids[1]);
    for (size_t j = 0U; j < 4U; ++j)
    {
        CHECK(fabsf(first->uvs[j].x - (1.0f - rotated[0][j].x)) < 1e-6f);
        CHECK(second->uvs[j].x == rotated[1][j].x && second->uvs[j].y == rotated[1][j].y);
    }
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_authoring_mesh_destroy(mesh);
    return true;
}

int main(void)
{
    return test_grid_and_box() && test_curved_and_rejected() && test_affine_uv()?EXIT_SUCCESS:EXIT_FAILURE;
}
