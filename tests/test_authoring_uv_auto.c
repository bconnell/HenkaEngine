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
    henka_vec2 low,high,part_low,part_high;
    CHECK(henka_authoring_mesh_get_uv_bounds(mesh,ids[0],true,&low,&high)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_uv_bounds(mesh,ids[0],false,&part_low,&part_high)==HENKA_SUCCESS);
    CHECK(fabsf((high.x-low.x)-2*(part_high.x-part_low.x))<1e-6f ||
        fabsf((high.y-low.y)-2*(part_high.y-part_low.y))<1e-6f);
    CHECK(low.x<=part_low.x && low.y<=part_low.y && high.x>=part_high.x && high.y>=part_high.y);
    henka_vec2 untouched={-7,9};
    CHECK(henka_authoring_mesh_get_uv_bounds(mesh,ids[0],true,&untouched,&untouched)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_authoring_mesh_get_uv_bounds(mesh,HENKA_AUTHORING_INVALID_ID,false,&untouched,&high)!=HENKA_SUCCESS);
    CHECK(untouched.x==-7 && untouched.y==9);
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
    /* Finite binary32 output can still erase the chart. */
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], true, (henka_vec2){1, 1},
        0, pivot, (henka_vec2){1e20f, 1e20f}) == HENKA_ERROR_NUMERIC_RANGE);
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], false, (henka_vec2){1e-20f, 1},
        0, pivot, (henka_vec2){0, 0}) == HENKA_ERROR_NUMERIC_RANGE);
    /* Identity must remain exact even when the pivot dwarfs the UVs. */
    CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], true, (henka_vec2){1, 1},
        0, (henka_vec2){FLT_MAX, -FLT_MAX}, (henka_vec2){0, 0}) == HENKA_SUCCESS);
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
    CHECK(henka_authoring_mesh_get_uv_bounds(mesh,ids[0],true,&low,&high)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_uv_bounds(mesh,ids[0],false,&part_low,&part_high)==HENKA_SUCCESS);
    CHECK(low.x==part_low.x && low.y==part_low.y && high.x==part_high.x && high.y==part_high.y);
    /* Four quarter turns about zero require only swaps and sign changes. */
    henka_vec2 before[4];
    for (size_t j = 0; j < 4U; ++j) before[j] = first->uvs[j];
    for (size_t i = 0; i < 4U; ++i)
        CHECK(henka_authoring_mesh_affine_uv(mesh, ids[0], false, (henka_vec2){1, 1},
            1.5707963267948966f, (henka_vec2){0, 0}, (henka_vec2){0, 0}) == HENKA_SUCCESS);
    first = henka_authoring_mesh_get_face(mesh, ids[0]);
    for (size_t j = 0; j < 4U; ++j)
        CHECK(first->uvs[j].x == before[j].x && first->uvs[j].y == before[j].y);
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool clear_chart_edges(henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0U;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        CHECK(henka_authoring_mesh_set_edge_hard(mesh,id,false)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_set_edge_seam(mesh,id,false)==HENKA_SUCCESS);
    }
    return true;
}

static bool test_harmonic_curved_disk(void)
{
    const henka_authoring_mesh_desc d={32U,64U,32U,8U};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create(&d,&mesh)==HENKA_SUCCESS);
    const henka_vec3 points[6]={{0,0,0.4f},{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0},{0,-2,0}};
    henka_authoring_vertex_id ids[6];
    for (size_t i=0U;i<6U;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,points[i],(henka_vec2){0.25f,0.5f},0U,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id faces[5];
    for (size_t i=0U;i<4U;++i)
    {
        const henka_authoring_vertex_id tri[3]={ids[0],ids[i+1U],ids[1U+(i+1U)%4U]};
        CHECK(henka_authoring_mesh_add_face(mesh,tri,3U,0U,true,&faces[i])==HENKA_SUCCESS);
    }
    const henka_authoring_vertex_id outside[3]={ids[2],ids[1],ids[5]};
    CHECK(henka_authoring_mesh_add_face(mesh,outside,3U,0U,true,&faces[4])==HENKA_SUCCESS);
    CHECK(clear_chart_edges(mesh));
    const henka_authoring_edge_id seam=henka_authoring_mesh_get_face(mesh,faces[0])->edges[1];
    CHECK(henka_authoring_mesh_set_edge_seam(mesh,seam,true)==HENKA_SUCCESS);
    henka_authoring_uv_harmonic_report report;
    CHECK(henka_authoring_mesh_unwrap_harmonic(mesh,faces[0],0.02f,&report)==HENKA_SUCCESS);
    CHECK(report.faces==4U && report.chart_vertices==5U && report.boundary_vertices==4U);
    CHECK(report.iterations>0U && report.iterations<=4096U);
    henka_vec2 prior[4][3];
    for (size_t i=0U;i<4U;++i)
    {
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,faces[i]);
        CHECK(fabsf(f->uvs[0].x-0.5f)<1e-6f && fabsf(f->uvs[0].y-0.5f)<1e-6f);
        CHECK(fabs(hypot((double)f->uvs[1].x-0.5,(double)f->uvs[1].y-0.5)-0.48)<1e-6);
        const henka_authoring_face* next=henka_authoring_mesh_get_face(mesh,faces[(i+1U)%4U]);
        CHECK(f->uvs[2].x==next->uvs[1].x && f->uvs[2].y==next->uvs[1].y);
        for (size_t j=0U;j<3U;++j) prior[i][j]=f->uvs[j];
    }
    CHECK(henka_authoring_mesh_edge_is_seam(mesh,seam));
    CHECK(henka_authoring_mesh_get_face(mesh,faces[4])->uvs[0].x==0.25f);
    CHECK(henka_authoring_mesh_get_vertex(mesh,ids[0])->position.z==0.4f);
    CHECK(henka_authoring_mesh_unwrap_harmonic(mesh,faces[0],0.02f,NULL)==HENKA_SUCCESS);
    for (size_t i=0U;i<4U;++i)
        for (size_t j=0U;j<3U;++j)
        {
            const henka_vec2 uv=henka_authoring_mesh_get_face(mesh,faces[i])->uvs[j];
            CHECK(uv.x==prior[i][j].x && uv.y==prior[i][j].y);
        }
    CHECK(henka_authoring_mesh_unwrap_harmonic(mesh,faces[0],0.5f,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(report.faces==0U);
    CHECK(henka_authoring_mesh_get_face(mesh,faces[0])->uvs[1].x==prior[0][1].x);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_harmonic_closed_and_seam_cut(void)
{
    const henka_authoring_mesh_desc d={16U,32U,16U,8U};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create(&d,&mesh)==HENKA_SUCCESS);
    const henka_vec3 p[4]={{0,0,0},{1,0,0},{0,1,0},{0,0,1}};
    const size_t triangles[4][3]={{0,2,1},{0,1,3},{1,2,3},{2,0,3}};
    henka_authoring_vertex_id ids[4];
    henka_authoring_face_id faces[4];
    for (size_t i=0U;i<4U;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,p[i],(henka_vec2){0.25f,0.5f},0U,&ids[i])==HENKA_SUCCESS);
    for (size_t i=0U;i<4U;++i)
    {
        const henka_authoring_vertex_id tri[3]={ids[triangles[i][0]],ids[triangles[i][1]],ids[triangles[i][2]]};
        CHECK(henka_authoring_mesh_add_face(mesh,tri,3U,0U,true,&faces[i])==HENKA_SUCCESS);
    }
    CHECK(clear_chart_edges(mesh));
    henka_authoring_uv_harmonic_report report;
    CHECK(henka_authoring_mesh_unwrap_harmonic(mesh,faces[0],0.02f,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(report.faces==0U && henka_authoring_mesh_get_face(mesh,faces[0])->uvs[0].x==0.25f);
    for (size_t i=0U;i<3U;++i)
        CHECK(henka_authoring_mesh_set_edge_seam(mesh,henka_authoring_mesh_get_face(mesh,faces[0])->edges[i],true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_unwrap_harmonic(mesh,faces[0],0.02f,&report)==HENKA_SUCCESS);
    CHECK(report.faces==1U && report.chart_vertices==3U && report.boundary_vertices==3U);
    CHECK(henka_authoring_mesh_get_face(mesh,faces[1])->uvs[0].x==0.25f);
    CHECK(henka_authoring_mesh_get_face(mesh,faces[0])->uvs[0].x!=0.25f);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_uv_component_moves(void)
{
    const henka_authoring_mesh_desc d={16U,32U,16U,8U};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create(&d,&mesh)==HENKA_SUCCESS);
    const henka_vec3 points[4]={{0,0,0},{1,0,0},{1,1,0},{0,1,0}};
    henka_authoring_vertex_id ids[4];
    for (size_t i=0U;i<4U;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,points[i],
            (henka_vec2){points[i].x,points[i].y},0U,&ids[i])==HENKA_SUCCESS);
    const henka_authoring_vertex_id a[3]={ids[0],ids[1],ids[2]};
    const henka_authoring_vertex_id b[3]={ids[0],ids[2],ids[3]};
    henka_authoring_face_id first,second;
    CHECK(henka_authoring_mesh_add_face(mesh,a,3U,0U,true,&first)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_face(mesh,b,3U,0U,true,&second)==HENKA_SUCCESS);
    CHECK(clear_chart_edges(mesh));
    size_t moved=0U;
    /* Nearly equal UVs belong to the same welded fan. Their final target
     * must be bit-identical, not independently rounded. */
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,second,0U,
        (henka_vec2){0.00005f,0})==HENKA_SUCCESS);
    CHECK(!henka_authoring_mesh_faces_share_uv_seam(mesh,first,second));
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,0U,false,false,
        (henka_vec2){0.125f,0.25f},&moved)==HENKA_SUCCESS && moved==2U);
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[0].x==0.125f);
    CHECK(henka_authoring_mesh_get_face(mesh,second)->uvs[0].x==0.125f);
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[1].x==1.0f);
    CHECK(!henka_authoring_mesh_faces_share_uv_seam(mesh,first,second));
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,2U,true,false,
        (henka_vec2){0.25f,0},&moved)==HENKA_SUCCESS && moved==4U);
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[0].x==0.375f);
    CHECK(henka_authoring_mesh_get_face(mesh,second)->uvs[0].x==0.375f);
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[2].x==1.25f);
    CHECK(henka_authoring_mesh_get_face(mesh,second)->uvs[1].x==1.25f);
    const henka_authoring_edge_id shared=henka_authoring_mesh_get_face(mesh,first)->edges[2];
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,0U,false,true,
        (henka_vec2){0.125f,0},&moved)==HENKA_SUCCESS && moved==1U);
    CHECK(henka_authoring_mesh_edge_is_seam(mesh,shared));
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[0].x==0.5f);
    CHECK(henka_authoring_mesh_get_face(mesh,second)->uvs[0].x==0.375f);
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,2U,false,false,
        (henka_vec2){0.125f,0},&moved)==HENKA_SUCCESS && moved==1U);
    CHECK(henka_authoring_mesh_get_face(mesh,second)->uvs[1].x==1.25f);
    CHECK(henka_authoring_mesh_set_edge_seam(mesh,shared,false)==HENKA_SUCCESS);
    /* An implicit discontinuity at either endpoint also blocks the weld. */
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,second,1U,
        henka_authoring_mesh_get_face(mesh,first)->uvs[2])==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,2U,false,false,
        (henka_vec2){0.125f,0},&moved)==HENKA_SUCCESS && moved==1U);
    CHECK(henka_authoring_mesh_get_face(mesh,second)->uvs[1].x==1.375f);
    const henka_vec2 prior=henka_authoring_mesh_get_face(mesh,first)->uvs[0];
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,first,1U,
        (henka_vec2){FLT_MAX,0})==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,0U,true,true,
        (henka_vec2){FLT_MAX,0},&moved)==HENKA_ERROR_NUMERIC_RANGE && moved==0U);
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[0].x==prior.x);
    CHECK(henka_authoring_mesh_get_face(mesh,first)->uvs[0].y==prior.y);
    CHECK(!henka_authoring_mesh_edge_is_seam(mesh,shared));
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,3U,false,false,
        (henka_vec2){0.1f,0},&moved)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_authoring_mesh_move_uv_component(mesh,first,0U,false,true,
        (henka_vec2){0,0},&moved)==HENKA_SUCCESS && moved==0U);
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_authoring_mesh_destroy(mesh);
    return true;
}

/* A translated UV rectangle must pack identically to its origin-local
 * counterpart; wide finite coordinates must not overflow extent arithmetic. */
static bool test_pack_numeric_range(void)
{
    const henka_authoring_mesh_desc d={16U,32U,16U,8U};
    const henka_vec2 rectangles[][4]={
        {{100000000.0f,-100000000.0f},{100000032.0f,-100000000.0f},
         {100000032.0f,-99999984.0f},{100000000.0f,-99999984.0f}},
        {{-FLT_MAX,-FLT_MAX/2.0f},{FLT_MAX,-FLT_MAX/2.0f},
         {FLT_MAX,FLT_MAX/2.0f},{-FLT_MAX,FLT_MAX/2.0f}}
    };
    for (size_t sample=0U;sample<sizeof(rectangles)/sizeof(rectangles[0]);++sample)
    {
        for (size_t mode=0U;mode<3U;++mode)
        {
            henka_authoring_mesh* mesh=NULL;
            henka_authoring_face_id face;
            henka_vec2 minimum,maximum;
            CHECK(henka_authoring_mesh_create_plane(&d,2,1,&mesh)==HENKA_SUCCESS);
            CHECK(henka_authoring_mesh_get_face_id_at(mesh,0U,&face)==HENKA_SUCCESS);
            for (size_t j=0U;j<4U;++j)
                CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,face,j,
                    rectangles[sample][j])==HENKA_SUCCESS);
            const henka_result result=mode==0U?
                henka_authoring_mesh_pack_face_uv(mesh,face,0.1f):
                mode==1U?henka_authoring_mesh_pack_uv_island(mesh,face,0.1f):
                henka_authoring_mesh_pack_uv_islands(mesh,0.1f);
            fprintf(stderr,"Pack sample %zu mode %zu result %d\n",sample,mode,(int)result);
            CHECK(result==HENKA_SUCCESS);
            CHECK(henka_authoring_mesh_get_uv_bounds(mesh,face,false,&minimum,&maximum)==HENKA_SUCCESS);
            fprintf(stderr,"Packed bounds %.9g %.9g .. %.9g %.9g\n",
                (double)minimum.x,(double)minimum.y,(double)maximum.x,(double)maximum.y);
            CHECK(fabsf(minimum.x-0.1f)<1e-6f && fabsf(maximum.x-0.9f)<1e-6f);
            CHECK(fabsf(minimum.y-(mode==2U?0.3f:0.1f))<1e-6f);
            CHECK(fabsf(maximum.y-minimum.y-0.4f)<1e-6f);
            CHECK(henka_authoring_mesh_validate(mesh));
            henka_authoring_mesh_destroy(mesh);
        }
    }
    /* The normalized minor axis cannot be represented around nonzero
     * padding in binary32. Reject the entire transaction instead of
     * silently converting the rectangle into a line. */
    for (size_t mode=0U;mode<3U;++mode)
    {
        henka_authoring_mesh* mesh=NULL;
        henka_authoring_face_id face;
        const henka_vec2 thin[4]={{-FLT_MAX,0},{FLT_MAX,0},{FLT_MAX,1},{-FLT_MAX,1}};
        CHECK(henka_authoring_mesh_create_plane(&d,2,1,&mesh)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,0U,&face)==HENKA_SUCCESS);
        for (size_t j=0U;j<4U;++j)
            CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,face,j,thin[j])==HENKA_SUCCESS);
        const henka_result result=mode==0U?
            henka_authoring_mesh_pack_face_uv(mesh,face,0.1f):
            mode==1U?henka_authoring_mesh_pack_uv_island(mesh,face,0.1f):
            henka_authoring_mesh_pack_uv_islands(mesh,0.1f);
        CHECK(result==HENKA_ERROR_NUMERIC_RANGE);
        for (size_t j=0U;j<4U;++j)
        {
            const henka_vec2 uv=henka_authoring_mesh_get_face(mesh,face)->uvs[j];
            CHECK(uv.x==thin[j].x && uv.y==thin[j].y);
        }
        CHECK(henka_authoring_mesh_validate(mesh));
        henka_authoring_mesh_destroy(mesh);
    }
    return true;
}

int main(void)
{
    return test_pack_numeric_range() && test_grid_and_box() && test_curved_and_rejected() && test_affine_uv() && test_harmonic_curved_disk() && test_harmonic_closed_and_seam_cut() && test_uv_component_moves()?EXIT_SUCCESS:EXIT_FAILURE;
}
