#include <henka/authoring_sculpt.h>
#include <henka/authoring_modeling.h>

#include <henka/memory.h>
#include "../engine/src/core/memory_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"Sculpt regression line %d: %s\n", \
    __LINE__,#x); return false; } } while (0)

static bool create_fan_with_desc(henka_authoring_mesh** out_mesh, henka_authoring_vertex_id ids[5],
    henka_authoring_mesh_desc desc)
{
    const henka_vec3 positions[5]={{0,0,0},{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}};
    CHECK(henka_authoring_mesh_create(&desc,out_mesh)==HENKA_SUCCESS);
    for (size_t i=0U;i<5U;++i)
        CHECK(henka_authoring_mesh_add_vertex(*out_mesh,positions[i],
            (henka_vec2){0.25f,0.75f},7U,&ids[i])==HENKA_SUCCESS);
    for (size_t i=0U;i<4U;++i)
    {
        const henka_authoring_vertex_id triangle[3]={ids[0],ids[i+1U],ids[1U+(i+1U)%4U]};
        henka_authoring_face_id face;
        CHECK(henka_authoring_mesh_add_face(*out_mesh,triangle,3U,7U,true,&face)==HENKA_SUCCESS);
    }
    return true;
}

static bool create_fan(henka_authoring_mesh** out_mesh, henka_authoring_vertex_id ids[5])
{
    return create_fan_with_desc(out_mesh,ids,(henka_authoring_mesh_desc){32U,64U,32U,8U});
}

static bool test_brush_modes(void)
{
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id ids[5];
    CHECK(create_fan(&mesh,ids));
    const henka_authoring_mesh_counts before=henka_authoring_mesh_get_counts(mesh);
    henka_authoring_sculpt_report report;
    henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_INFLATE,{0,0,0},1.0f,
        0.2f,{0,0,0},true};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1U,&report)==HENKA_SUCCESS);
    CHECK(report.applied_dabs==1U && report.changed_vertices==1U);
    CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh,ids[0])->position.z-0.2f)<1e-6f);
    dab=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_SMOOTH,{0,0,0.2f},
        0.5f,0.5f,{0,0,0},true};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1U,&report)==HENKA_SUCCESS);
    CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh,ids[0])->position.z-0.1f)<1e-6f);
    dab=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_FLATTEN,{0,0,0},0.5f,
        1.0f,{0,0,2},true};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1U,&report)==HENKA_SUCCESS);
    const float flattened=henka_authoring_mesh_get_vertex(mesh,ids[0])->position.z;
    CHECK(flattened>=0 && flattened<0.1f);
    dab=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_GRAB,{0,0,flattened},0.5f,
        1.0f,{0.1f,0,0},true};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1U,&report)==HENKA_SUCCESS);
    CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh,ids[0])->position.x-0.1f)<1e-6f);
    dab=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_INFLATE,{-1,-1,0},0.1f,
        0.05f,{0,0,0},true};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1U,&report)==HENKA_SUCCESS);
    CHECK(report.changed_vertices==0U);
    for (size_t i=1U;i<5U;++i)
        CHECK(henka_authoring_mesh_get_vertex(mesh,ids[i])->position.z==0.0f);
    const henka_authoring_mesh_counts after=henka_authoring_mesh_get_counts(mesh);
    CHECK(after.vertices==before.vertices && after.edges==before.edges && after.faces==before.faces);
    for (size_t i=0U;i<4U;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        CHECK(face->corner_count==3U && face->material_region==7U);
        for (size_t j=0U;j<3U;++j)
            CHECK(face->uvs[j].x==0.25f && face->uvs[j].y==0.75f);
    }
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_atomic_stroke(void)
{
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id ids[5];
    CHECK(create_fan(&mesh,ids));
    const henka_authoring_sculpt_dab dabs[2]={
        {HENKA_AUTHORING_SCULPT_INFLATE,{0,0,0},0.8f,0.1f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_GRAB,{0,0,0.1f},1.3f,1.0f,{1.2f,0,0},true}};
    henka_authoring_sculpt_report report;
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,dabs,2U,&report)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(report.changed_vertices==0U && report.applied_dabs==0U);
    const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,ids[0])->position;
    CHECK(p.x==0.0f && p.y==0.0f && p.z==0.0f);
    const henka_authoring_sculpt_dab good[2]={
        {HENKA_AUTHORING_SCULPT_INFLATE,{0,0,0},0.8f,0.1f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_GRAB,{0,0,0.1f},0.8f,1.0f,{0.1f,0,0},true}};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,good,2U,&report)==HENKA_SUCCESS);
    CHECK(report.changed_vertices==1U && report.applied_dabs==2U);
    CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh,ids[0])->position.z-0.1f)<1e-6f);
    CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh,ids[0])->position.x-0.1f)<1e-6f);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_extended_brushes(void)
{
    const struct
    {
        henka_authoring_sculpt_mode mode;
        henka_vec3 start;
        henka_vec3 direction;
        henka_vec3 expected;
    } cases[]={
        {HENKA_AUTHORING_SCULPT_PINCH,{0.5f,0,0},{0,0,0},{0.25f,0,0}},
        {HENKA_AUTHORING_SCULPT_SPREAD,{0.5f,0,0},{0,0,0},{0.75f,0,0}},
        {HENKA_AUTHORING_SCULPT_TWIST,{0.5f,0,0},{0,0,2},{0.35355339f,0.35355339f,0}},
        {HENKA_AUTHORING_SCULPT_TWIST,{0.5f,0,0},{0,0,-2},{0.35355339f,-0.35355339f,0}},
        {HENKA_AUTHORING_SCULPT_TRIM,{0,0,0.5f},{0,0,3},{0,0,0.25f}},
        {HENKA_AUTHORING_SCULPT_TRIM,{0,0,0.5f},{0,0,-3},{0,0,0.5f}},
        {HENKA_AUTHORING_SCULPT_RELAX,{0.3f,0,0.4f},{0,0,0},{0.15f,0,0.4f}},
        {HENKA_AUTHORING_SCULPT_POLISH,{0.3f,0,0.4f},{0,0,0},{0.3f,0,0.2f}},
        {HENKA_AUTHORING_SCULPT_CREASE,{0.5f,0,0},{0,0,0},{0.25f,0,-0.125f}},
        {HENKA_AUTHORING_SCULPT_RIDGE,{0.5f,0,0},{0,0,0},{0.25f,0,0.125f}}
    };
    for (size_t i=0;i<sizeof(cases)/sizeof(cases[0]);++i)
    {
        henka_authoring_mesh* mesh=NULL;
        henka_authoring_vertex_id ids[5];
        CHECK(create_fan(&mesh,ids));
        CHECK(henka_authoring_mesh_set_vertex_position(mesh,ids[0],cases[i].start)==HENKA_SUCCESS);
        henka_authoring_sculpt_dab dab={cases[i].mode,{0,0,0},1,1,cases[i].direction,true};
        henka_authoring_sculpt_report report;
        CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1,&report)==HENKA_SUCCESS);
        const henka_vec3 actual=henka_authoring_mesh_get_vertex(mesh,ids[0])->position;
        CHECK(fabsf(actual.x-cases[i].expected.x)<1e-6f);
        CHECK(fabsf(actual.y-cases[i].expected.y)<1e-6f);
        CHECK(fabsf(actual.z-cases[i].expected.z)<1e-6f);
        CHECK(report.applied_dabs==1 && report.changed_vertices<=1);
        dab.center=(henka_vec3){-1,-1,0};
        dab.radius=0.2f;
        CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1,&report)==HENKA_SUCCESS);
        CHECK(!report.changed_vertices);
        if (dab.mode==HENKA_AUTHORING_SCULPT_TWIST || dab.mode==HENKA_AUTHORING_SCULPT_TRIM)
        {
            dab.direction=(henka_vec3){0,0,0};
            CHECK(henka_authoring_mesh_sculpt_stroke(mesh,&dab,1,&report)==HENKA_ERROR_INVALID_ARGUMENT);
            CHECK(!report.applied_dabs && !report.changed_vertices);
        }
        CHECK(henka_authoring_mesh_validate(mesh));
        henka_authoring_mesh_destroy(mesh);
    }
    return true;
}

static bool test_sparse_reserve_invariance(void)
{
    henka_authoring_mesh *small=NULL,*large=NULL;
    henka_authoring_vertex_id a[5],b[5];
    CHECK(create_fan(&small,a));
    CHECK(create_fan_with_desc(&large,b,(henka_authoring_mesh_desc){16384U,16384U,8192U,8U}));
    henka_authoring_sculpt_dab dabs[HENKA_AUTHORING_SCULPT_MAX_DABS];
    for (size_t i=0U;i<HENKA_AUTHORING_SCULPT_MAX_DABS;++i)
        dabs[i]=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_INFLATE,{0,0,0},1.0f,0.001f,{0,0,0},true};
    henka_authoring_sculpt_report ra,rb;
    CHECK(henka_authoring_mesh_sculpt_stroke(small,dabs,HENKA_AUTHORING_SCULPT_MAX_DABS,&ra)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_sculpt_stroke(large,dabs,HENKA_AUTHORING_SCULPT_MAX_DABS,&rb)==HENKA_SUCCESS);
    CHECK(ra.applied_dabs==rb.applied_dabs && ra.changed_vertices==rb.changed_vertices && ra.changed_vertices==1U);
    for (size_t i=0U;i<5U;++i)
    {
        const henka_vec3 x=henka_authoring_mesh_get_vertex(small,a[i])->position;
        const henka_vec3 y=henka_authoring_mesh_get_vertex(large,b[i])->position;
        CHECK(x.x==y.x && x.y==y.y && x.z==y.z);
    }
    CHECK(henka_authoring_mesh_validate(small) && henka_authoring_mesh_validate(large));
    CHECK(henka_authoring_mesh_sculpt_capacity(small) == henka_authoring_mesh_sculpt_capacity(large));
    henka_authoring_sculpt_dab extended[129];
    for (size_t i = 0; i < 129; ++i) extended[i] = dabs[0];
    CHECK(henka_authoring_mesh_sculpt_stroke(large, extended, 129, &ra) == HENKA_SUCCESS);
    CHECK(ra.applied_dabs == 129 && ra.changed_vertices == 1);
    for (size_t i = 0; i < 129; ++i)
        CHECK(henka_authoring_mesh_sculpt_stroke(small, extended + i, 1, &rb) == HENKA_SUCCESS);
    for (size_t i = 0; i < 5; ++i)
    {
        const henka_vec3 x = henka_authoring_mesh_get_vertex(small, a[i])->position;
        const henka_vec3 y = henka_authoring_mesh_get_vertex(large, b[i])->position;
        CHECK(x.x == y.x && x.y == y.y && x.z == y.z);
    }
    henka_authoring_mesh_destroy(large);
    henka_authoring_mesh_destroy(small);
    return true;
}

/* Inject failure at each successive allocation until the same two-dab edit
 * succeeds. Every retry reads the same source mesh and stable handles. */
static bool test_sculpt_allocation_recovery(void)
{
    const size_t initial=henka_memory_get_allocation_count();
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id ids[5];
    CHECK(create_fan(&mesh,ids));
    const size_t live=henka_memory_get_allocation_count();
    const henka_authoring_sculpt_dab path[]={
        {HENKA_AUTHORING_SCULPT_GRAB,{0,0,0},0.25f,1,{0,0,0.125f},false},
        {HENKA_AUTHORING_SCULPT_GRAB,{1,1,0},0.25f,1,{0,0,0.25f},false}};
    size_t budget=0;
    for (;;)
    {
        henka_authoring_sculpt_report report={1,1};
        henka_memory_test_fail_after(budget);
        const henka_result result=henka_authoring_mesh_sculpt_stroke(mesh,path,2,&report);
        henka_memory_test_disable_failures();
        CHECK(henka_authoring_mesh_validate(mesh));
        CHECK(henka_memory_get_allocation_count()==live);
        for (size_t i=0;i<5;++i)
        {
            const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,ids[i]);
            CHECK(v && v->material_region==7 && v->uv.x==0.25f && v->uv.y==0.75f);
            const float height=i==0?0.125f:(i==3?0.25f:0.0f);
            CHECK(v->position.z==(result==HENKA_SUCCESS?height:0.0f));
        }
        if (result==HENKA_SUCCESS)
        {
            CHECK(budget>0 && report.applied_dabs==2 && report.changed_vertices==2);
            break;
        }
        CHECK(result==HENKA_ERROR_OUT_OF_MEMORY);
        CHECK(report.applied_dabs==0 && report.changed_vertices==0);
        ++budget;
    }
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count()==initial);
    return true;
}

/* A mixed brush stroke must match independent committed dabs exactly. The
 * surface becomes nonplanar after the first dab: later normal-dependent and
 * neighborhood-dependent brushes must see the new authoritative geometry. */
static bool test_mixed_stroke_equivalence(void)
{
    const size_t initial=henka_memory_get_allocation_count();
    henka_authoring_mesh *batch=NULL,*single=NULL;
    henka_authoring_vertex_id ids[5],other[5];
    CHECK(create_fan(&batch,ids));
    CHECK(create_fan(&single,other));
    const henka_authoring_sculpt_dab dabs[]={
        {HENKA_AUTHORING_SCULPT_INFLATE,{0,0,0},1,0.12f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_GRAB,{0,0,0},1,0.5f,{0.08f,0.02f,0.01f},true},
        {HENKA_AUTHORING_SCULPT_SMOOTH,{0,0,0},1,0.3f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_RIDGE,{0,0,0},1,0.1f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_TWIST,{0,0,0},1,0.1f,{0,0,1},true},
        {HENKA_AUTHORING_SCULPT_POLISH,{0,0,0},1,0.3f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_RELAX,{0,0,0},1,0.1f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_FLATTEN,{0,0,0},1,0.1f,{0,0,1},true}};
    const size_t count=sizeof(dabs)/sizeof(dabs[0]);
    henka_authoring_sculpt_report report;
    CHECK(henka_authoring_mesh_sculpt_stroke(batch,dabs,count,&report)==HENKA_SUCCESS);
    CHECK(report.applied_dabs==count && report.changed_vertices==1);
    for (size_t i=0;i<count;++i)
        CHECK(henka_authoring_mesh_sculpt_stroke(single,dabs+i,1,&report)==HENKA_SUCCESS);
    for (size_t i=0;i<5;++i)
    {
        const henka_authoring_vertex *a=henka_authoring_mesh_get_vertex(batch,ids[i]),
            *b=henka_authoring_mesh_get_vertex(single,other[i]);
        CHECK(a && b && a->position.x==b->position.x && a->position.y==b->position.y &&
            a->position.z==b->position.z && a->uv.x==b->uv.x && a->uv.y==b->uv.y &&
            a->material_region==b->material_region);
    }
    CHECK(henka_authoring_mesh_validate(batch) && henka_authoring_mesh_validate(single));
    henka_authoring_mesh_destroy(batch);
    henka_authoring_mesh_destroy(single);
    CHECK(henka_memory_get_allocation_count()==initial);
    return true;
}

static bool test_polygon_stroke(void)
{
    const size_t initial = henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc = {9, 12, 4, 4};
    henka_authoring_mesh* mesh = NULL;
    CHECK(henka_authoring_mesh_create(&desc, &mesh) == HENKA_SUCCESS);
    henka_authoring_vertex_id ids[9];
    henka_authoring_face_id faces[4];
    for (size_t i = 0; i < 9; ++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh, (henka_vec3){(float)(i%3), (float)(i/3), 0},
            (henka_vec2){(float)(i%3)/2, (float)(i/3)/2}, 7, &ids[i]) == HENKA_SUCCESS);
    for (size_t f = 0; f < 4; ++f)
    {
        const size_t b = f + f/2;
        const henka_authoring_vertex_id loop[4] = {ids[b], ids[b+1], ids[b+4], ids[b+3]};
        CHECK(henka_authoring_mesh_add_face(mesh, loop, 4, 7, true, &faces[f]) == HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_set_face_corner_uv(mesh, faces[f], 1, (henka_vec2){.17f,.29f}) == HENKA_SUCCESS);
    }
    const henka_authoring_sculpt_dab dabs[] = {
        {HENKA_AUTHORING_SCULPT_INFLATE,{1,1,0},.8f,.1f,{0,0,0},true},
        {HENKA_AUTHORING_SCULPT_INFLATE,{1,1,.1f},.8f,.1f,{0,0,0},true}};
    henka_authoring_sculpt_report report;
    henka_authoring_mesh* original = NULL;
    CHECK(henka_authoring_mesh_clone(mesh, &original) == HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,dabs,2,&report)==HENKA_SUCCESS);
    CHECK(report.changed_vertices==1 && report.applied_dabs==2);
    CHECK(fabsf(henka_authoring_mesh_get_vertex(mesh, ids[4])->position.z-.2f)<1e-6f);
    for (size_t f = 0; f < 4; ++f)
    {
        const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,faces[f]);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(original,faces[f]);
        CHECK(a && b && a->corner_count==4 && a->material_region==7 && a->smooth);
        for(size_t k=0;k<4;++k)
            CHECK(a->vertices[k]==b->vertices[k] && a->uvs[k].x==b->uvs[k].x && a->uvs[k].y==b->uvs[k].y);
    }
    for (size_t i=0;i<2;++i)
        CHECK(henka_authoring_mesh_sculpt_stroke(original,&dabs[i],1,&report)==HENKA_SUCCESS);
    for (size_t i=0;i<9;++i)
    {
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,ids[i])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(original,ids[i])->position;
        CHECK(a.x==b.x && a.y==b.y && a.z==b.z);
    }
    /* Two distant corners, an empty dab, then a shared vertex whose
     * normal depends on both previously changed faces. */
    const henka_authoring_sculpt_dab local[] = {
        {HENKA_AUTHORING_SCULPT_GRAB,{0,0,0},.25f,1,{0,0,.08f},false},
        {HENKA_AUTHORING_SCULPT_INFLATE,{8,8,8},.25f,.1f,{0,0,0},false},
        {HENKA_AUTHORING_SCULPT_GRAB,{2,2,0},.25f,1,{0,0,-.06f},false},
        {HENKA_AUTHORING_SCULPT_INFLATE,{1,1,.2f},.25f,.1f,{0,0,0},false}};
    CHECK(henka_authoring_mesh_sculpt_stroke(mesh,local,4,&report)==HENKA_SUCCESS);
    CHECK(report.changed_vertices==3 && report.applied_dabs==4);
    for (size_t i=0; i<4; ++i)
        CHECK(henka_authoring_mesh_sculpt_stroke(original,&local[i],1,&report)==HENKA_SUCCESS);
    for (size_t i=0; i<9; ++i)
    {
        const henka_vec3 actual=henka_authoring_mesh_get_vertex(mesh,ids[i])->position;
        const henka_vec3 expected=henka_authoring_mesh_get_vertex(original,ids[i])->position;
        CHECK(actual.x==expected.x && actual.y==expected.y && actual.z==expected.z);
    }
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_authoring_mesh_destroy(mesh);
    henka_authoring_mesh_destroy(original);
    CHECK(henka_memory_get_allocation_count()==initial);
    return true;
}

static bool test_concave_polygon_recovery(void)
{
    const size_t initial=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc desc={5,5,1,5};
    const henka_vec3 positions[5]={{0,0,0},{2,0,0},{2,2,0},{1,.8f,0},{0,2,0}};
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_vertex_id ids[5];
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    for (size_t i=0;i<5;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,positions[i],(henka_vec2){.1f,.8f},7,&ids[i])==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_face(mesh,ids,5,7,true,&face)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,face,2,(henka_vec2){.7f,.4f})==HENKA_SUCCESS);
    const henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,positions[3],.25f,1,{0,.1f,0},false};
    const size_t live=henka_memory_get_allocation_count();
    henka_authoring_sculpt_report report={0};
    for (size_t budget=0;;++budget)
    {
        henka_memory_test_fail_after(budget);
        const henka_result result=henka_authoring_mesh_sculpt_stroke(mesh,&dab,1,&report);
        henka_memory_test_disable_failures();
        CHECK(henka_memory_get_allocation_count()==live && henka_authoring_mesh_validate(mesh));
        if (result==HENKA_SUCCESS)
        {
            printf("Concave polygon allocation failures: %zu\n",budget);
            break;
        }
        CHECK(result==HENKA_ERROR_OUT_OF_MEMORY && !report.changed_vertices && !report.applied_dabs);
        CHECK(henka_authoring_mesh_get_vertex(mesh,ids[3])->position.y==positions[3].y);
        henka_authoring_mesh* probe=NULL;
        CHECK(henka_authoring_mesh_clone(mesh,&probe)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_sculpt_stroke(probe,&dab,1,NULL)==HENKA_SUCCESS);
        henka_authoring_mesh_destroy(probe);
    }
    CHECK(report.changed_vertices==1 && report.applied_dabs==1);
    CHECK(henka_authoring_mesh_get_vertex(mesh,ids[3])->position.y>.8f);
    henka_authoring_render_vertex vertices[9];
    uint32_t indices[9];
    henka_authoring_render_data data={0};
    data.vertices=vertices; data.vertex_capacity=9;
    data.indices=indices; data.index_capacity=9;
    CHECK(henka_authoring_mesh_evaluate(mesh,&data)==HENKA_SUCCESS && data.index_count==9);
    const char* path="henka_sculpt_polygon_roundtrip.hams";
    CHECK(henka_authoring_mesh_save_file_new(mesh,path)==HENKA_SUCCESS);
    henka_authoring_mesh* reopened=NULL;
    CHECK(henka_authoring_mesh_load_file_new(path,&reopened)==HENKA_SUCCESS);
    CHECK(remove(path)==0);
    const henka_authoring_face* saved=henka_authoring_mesh_get_face(reopened,face);
    CHECK(saved && saved->corner_count==5 && saved->uvs[2].x==.7f && saved->uvs[2].y==.4f);
    CHECK(henka_authoring_mesh_get_vertex(reopened,ids[3])->position.y==
        henka_authoring_mesh_get_vertex(mesh,ids[3])->position.y);
    henka_authoring_mesh_destroy(reopened);
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count()==initial);
    return true;
}

static bool mirrored_x(const henka_authoring_mesh* mesh,const henka_authoring_vertex_id ids[5])
{
    const henka_vec3 center=henka_authoring_mesh_get_vertex(mesh,ids[0])->position;
    CHECK(fabsf(center.x)<2.0e-6f);
    const size_t pairs[2][2]={{1U,2U},{4U,3U}};
    for(size_t j=0U;j<2U;++j)
    {
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,ids[pairs[j][0]])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,ids[pairs[j][1]])->position;
        CHECK(fabsf(a.x+b.x)<2.0e-6f && fabsf(a.y-b.y)<2.0e-6f && fabsf(a.z-b.z)<2.0e-6f);
    }
    return true;
}

static bool test_sculpt_local_axis_symmetry(void)
{
    const size_t initial=henka_memory_get_allocation_count();
    henka_authoring_mesh* source=NULL;
    henka_authoring_vertex_id ids[5];
    CHECK(create_fan(&source,ids));
    const henka_authoring_mesh_counts original=henka_authoring_mesh_get_counts(source);
    CHECK(henka_authoring_mesh_sculpt_capacity_with_symmetry(source,0U)==henka_authoring_mesh_sculpt_capacity(source));
    CHECK(henka_authoring_mesh_sculpt_capacity_with_symmetry(source,HENKA_AUTHORING_SCULPT_SYMMETRY_X)<
          henka_authoring_mesh_sculpt_capacity(source));
    CHECK(henka_authoring_mesh_sculpt_capacity_with_symmetry(source,UINT32_C(8))==0U);
    for(int mode=HENKA_AUTHORING_SCULPT_INFLATE;mode<=HENKA_AUTHORING_SCULPT_RIDGE;++mode)
    {
        henka_authoring_mesh *mesh=NULL;
        CHECK(henka_authoring_mesh_clone(source,&mesh)==HENKA_SUCCESS);
        if(mode==HENKA_AUTHORING_SCULPT_POLISH)
            CHECK(henka_authoring_mesh_set_vertex_position(mesh,ids[0],(henka_vec3){0,0,.12f})==HENKA_SUCCESS);
        const henka_authoring_sculpt_dab dab={(henka_authoring_sculpt_mode)mode,
            {0.75f,-0.75f,0.0f},1.7f,0.08f,
            mode==HENKA_AUTHORING_SCULPT_GRAB?(henka_vec3){.15f,0,.1f}:
            mode==HENKA_AUTHORING_SCULPT_TWIST?(henka_vec3){0,0,1}:(henka_vec3){0,1,0},false};
        henka_authoring_sculpt_report report={0};
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(mesh,&dab,1U,
            HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report)==HENKA_SUCCESS);
        CHECK(report.applied_dabs==1U && report.changed_vertices>0U);
        CHECK(mirrored_x(mesh,ids));
        const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
        CHECK(counts.vertices==original.vertices && counts.edges==original.edges && counts.faces==original.faces);
        CHECK(henka_authoring_mesh_validate(mesh));
        henka_authoring_mesh_destroy(mesh);
    }
    {
        henka_authoring_mesh *legacy=NULL,*explicit_none=NULL;
        CHECK(henka_authoring_mesh_clone(source,&legacy)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_clone(source,&explicit_none)==HENKA_SUCCESS);
        const henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,{1,-1,0},1.8f,.4f,{.12f,0,.16f},false};
        henka_authoring_sculpt_report ra={0},rb={0};
        CHECK(henka_authoring_mesh_sculpt_stroke(legacy,&dab,1U,&ra)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(explicit_none,&dab,1U,0U,&rb)==HENKA_SUCCESS);
        CHECK(ra.applied_dabs==rb.applied_dabs&&ra.changed_vertices==rb.changed_vertices);
        for(size_t i=0U;i<5U;++i)
        {
            const henka_vec3 a=henka_authoring_mesh_get_vertex(legacy,ids[i])->position;
            const henka_vec3 b=henka_authoring_mesh_get_vertex(explicit_none,ids[i])->position;
            CHECK(memcmp(&a,&b,sizeof(a))==0);
        }
        henka_authoring_mesh_destroy(legacy);henka_authoring_mesh_destroy(explicit_none);
    }
    {
        henka_authoring_mesh* mesh=NULL;
        CHECK(henka_authoring_mesh_clone(source,&mesh)==HENKA_SUCCESS);
        /* Coincident reflected center: one brush, not doubled. Its normal
         * component across the symmetry plane must cancel at the seam. */
        const henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,{0,0,0},.7f,1.0f,{.2f,0,.1f},false};
        henka_authoring_sculpt_report report={0};
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(mesh,&dab,1U,
            HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report)==HENKA_SUCCESS);
        const henka_vec3 center=henka_authoring_mesh_get_vertex(mesh,ids[0])->position;
        CHECK(center.x==0.0f&&fabsf(center.z-.1f)<1.0e-6f&&report.changed_vertices==1U);
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(mesh,&dab,1U,UINT32_C(8),&report)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(report.changed_vertices==0U&&report.applied_dabs==0U);
        const size_t live=henka_memory_get_allocation_count();
        henka_memory_test_fail_after(0U);
        const henka_result failed=henka_authoring_mesh_sculpt_stroke_with_symmetry(mesh,&dab,1U,
            HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report);
        henka_memory_test_disable_failures();
        CHECK(failed==HENKA_ERROR_OUT_OF_MEMORY&&report.changed_vertices==0U&&report.applied_dabs==0U);
        CHECK(henka_memory_get_allocation_count()==live);
        const henka_vec3 after=henka_authoring_mesh_get_vertex(mesh,ids[0])->position;
        CHECK(memcmp(&after,&center,sizeof(center))==0);
        henka_authoring_mesh_destroy(mesh);
    }
    {
        henka_authoring_mesh* failed=NULL;
        CHECK(henka_authoring_mesh_clone(source,&failed)==HENKA_SUCCESS);
        const henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,{1,-1,0},1.4f,1.0f,{-1,0,0},false};
        henka_authoring_sculpt_report report={0};
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(failed,&dab,1U,
            HENKA_AUTHORING_SCULPT_SYMMETRY_X,&report)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(report.applied_dabs==0U&&report.changed_vertices==0U&&henka_authoring_mesh_validate(failed));
        for(size_t i=0U;i<5U;++i)
        {
            const henka_vec3 before=henka_authoring_mesh_get_vertex(source,ids[i])->position;
            const henka_vec3 after=henka_authoring_mesh_get_vertex(failed,ids[i])->position;
            CHECK(memcmp(&before,&after,sizeof(before))==0);
        }
        henka_authoring_mesh_destroy(failed);
    }
    {
        henka_authoring_mesh* asymmetric=NULL;
        CHECK(henka_authoring_mesh_clone(source,&asymmetric)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_set_vertex_position(asymmetric,ids[1],(henka_vec3){-.8f,-1,0})==HENKA_SUCCESS);
        const henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_SMOOTH,{0,0,0},.8f,.5f,{0,0,0},false};
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(asymmetric,&dab,1U,
            HENKA_AUTHORING_SCULPT_SYMMETRY_X,NULL)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_vertex(asymmetric,ids[0])->position.x==0.0f);
        CHECK(henka_authoring_mesh_validate(asymmetric));
        henka_authoring_mesh_destroy(asymmetric);
    }
    {
        const henka_authoring_mesh_desc desc={16U,32U,8U,8U};
        henka_authoring_mesh* box=NULL;
        CHECK(henka_authoring_mesh_create_box(&desc,2,2,2,&box)==HENKA_SUCCESS);
        const henka_authoring_sculpt_dab dab={HENKA_AUTHORING_SCULPT_GRAB,{1,1,1},1.0f,.5f,{.15f,.15f,.15f},false};
        henka_authoring_sculpt_report report={0};
        CHECK(henka_authoring_mesh_sculpt_stroke_with_symmetry(box,&dab,1U,
            HENKA_AUTHORING_SCULPT_SYMMETRY_X|HENKA_AUTHORING_SCULPT_SYMMETRY_Y|
            HENKA_AUTHORING_SCULPT_SYMMETRY_Z,&report)==HENKA_SUCCESS);
        CHECK(report.applied_dabs==1U&&report.changed_vertices==8U);
        for(size_t i=0U;i<8U;++i)
        {
            henka_authoring_vertex_id id;
            CHECK(henka_authoring_mesh_get_vertex_id_at(box,i,&id)==HENKA_SUCCESS);
            const henka_vec3 p=henka_authoring_mesh_get_vertex(box,id)->position;
            CHECK(fabsf(fabsf(p.x)-1.075f)<1e-6f&&fabsf(fabsf(p.y)-1.075f)<1e-6f&&fabsf(fabsf(p.z)-1.075f)<1e-6f);
        }
        CHECK(henka_authoring_mesh_validate(box));
        henka_authoring_mesh_destroy(box);
    }
    henka_authoring_mesh_destroy(source);
    CHECK(henka_memory_get_allocation_count()==initial);
    return true;
}

int main(void)
{
    return test_sculpt_local_axis_symmetry() && test_concave_polygon_recovery() && test_polygon_stroke() && test_mixed_stroke_equivalence() && test_sculpt_allocation_recovery() && test_brush_modes() && test_atomic_stroke() && test_extended_brushes() && test_sparse_reserve_invariance()?EXIT_SUCCESS:EXIT_FAILURE;
}
