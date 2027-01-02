#include <henka/authoring_modeling.h>
#include <henka/authoring_modifiers.h>
#include <henka/authoring_topology.h>
#include <henka/authoring_sculpt.h>
#include <henka/memory.h>
#include <time.h>
#include <float.h>
#include <string.h>
#include "../engine/src/core/memory_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expression) do { if (!(expression)) { \
    fprintf(stderr,"Modifier regression at line %d: %s\n",__LINE__,#expression); \
    return false; } } while (0)

static bool test_duplicate(void)
{
    const henka_authoring_mesh_desc d={128U,256U,128U,8U};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,2,2,2,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id original;
    CHECK(henka_authoring_mesh_get_vertex_id_at(source,0,&original)==HENKA_SUCCESS);
    const henka_vec3 position=henka_authoring_mesh_get_vertex(source,original)->position;
    henka_authoring_modifier mods[3]={0};
    mods[0].type=HENKA_AUTHORING_MODIFIER_MIRROR;
    mods[0].axis=HENKA_AUTHORING_MODIFIER_X;
    mods[0].enabled=true;mods[0].origin.x=3;
    mods[1].type=HENKA_AUTHORING_MODIFIER_ARRAY;
    mods[1].enabled=true;mods[1].copies=3;mods[1].offset.z=3;
    mods[2].type=HENKA_AUTHORING_MODIFIER_BEND;
    mods[2].amount=999; /* disabled */
    henka_authoring_modifier_report report;
    CHECK(henka_authoring_modifier_stack_evaluate(source,mods,3,&out,&report)==HENKA_SUCCESS);
    CHECK(report.applied==2 && report.source.vertices==8 && report.evaluated.vertices==48);
    CHECK(report.evaluated.edges==72 && report.evaluated.faces==36);
    CHECK(henka_authoring_mesh_get_vertex(out,original)->position.x==position.x);
    CHECK(henka_authoring_mesh_get_counts(source).vertices==8);
    henka_authoring_topology_report topology;
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    CHECK(henka_authoring_topology_analyze(out,&options,&topology)==HENKA_SUCCESS);
    CHECK(topology.connected_component_count==6 && topology.boundary_edge_count==0 &&
        topology.inconsistent_winding_edge_count==0 && topology.nonmanifold_edge_count==0);
    henka_authoring_mesh_destroy(out);out=NULL;
    mods[1].copies=32;
    CHECK(henka_authoring_modifier_stack_evaluate(source,mods,2,&out,&report)==HENKA_ERROR_LIMIT && !out);
    CHECK(report.applied==0 && henka_authoring_mesh_get_counts(source).faces==6);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool test_array_admission(void)
{
    const henka_authoring_mesh_desc d={264U,396U,198U,4U};
    henka_authoring_mesh *mesh=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,1,1,1,&mesh)==HENKA_SUCCESS);
    henka_authoring_modifier_recipe recipe={.count=2,.items={
        {.type=HENKA_AUTHORING_MODIFIER_ARRAY,.copies=33U,.offset={2,0,0},.enabled=true},
        {.type=HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY,.amount=0.167f,.enabled=true}}};
    henka_settings* settings=NULL;
    henka_authoring_modifier_recipe loaded={0};
    CHECK(henka_settings_create(&settings)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_write_settings(&recipe,settings,"expanded")==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"expanded",&loaded)==HENKA_SUCCESS);
    CHECK(loaded.count==2 && loaded.items[0].copies==33 && loaded.items[1].amount==0.167f &&
        loaded.items[1].type==HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY);
    henka_settings_destroy(settings);
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,loaded.items,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_counts(out).vertices==264U && henka_authoring_mesh_get_counts(out).faces==198U);
    henka_authoring_mesh_destroy(out);out=NULL;
    henka_authoring_modifier many[HENKA_AUTHORING_MAX_MODIFIERS+1U]={0};
    const size_t length=sizeof(many)/sizeof(many[0]);
    for (size_t i=0;i<length;++i)
        many[i]=(henka_authoring_modifier){.type=HENKA_AUTHORING_MODIFIER_SHEAR,.enabled=true,.amount=0.01f};
    henka_authoring_modifier_report report={0};
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,many,length,&out,&report)==HENKA_SUCCESS);
    CHECK(report.applied==length && report.evaluated.faces==6U);
    henka_authoring_mesh_destroy(out);out=NULL;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,many,SIZE_MAX,&out,NULL)==HENKA_ERROR_LIMIT && !out);
    loaded.items[0].copies=34U;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,loaded.items,1,&out,NULL)==HENKA_ERROR_LIMIT && !out);
    loaded.items[0].copies=UINT32_MAX;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,loaded.items,1,&out,NULL)==HENKA_ERROR_LIMIT && !out);
    CHECK(henka_authoring_mesh_get_counts(mesh).vertices==8U);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_weld(void)
{
    const henka_authoring_mesh_desc d={16U,32U,16U,4U};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create(&d,&source)==HENKA_SUCCESS);
    const henka_vec3 p[4]={{0,0,0},{0,0,1},{1,0,1},{1,0,0}};
    henka_authoring_vertex_id ids[4];
    for (size_t i=0;i<4;++i)
        CHECK(henka_authoring_mesh_add_vertex(source,p[i],(henka_vec2){(float)i/4.0f,0},7,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_add_face(source,ids,4,7,false,&face)==HENKA_SUCCESS);
    const henka_authoring_edge_id seam=henka_authoring_mesh_get_face(source,face)->edges[0];
    CHECK(henka_authoring_mesh_set_edge_hard(source,seam,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_edge_seam(source,seam,true)==HENKA_SUCCESS);
    henka_authoring_modifier m={0};m.enabled=true;m.weld=true;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(out);
    CHECK(c.vertices==6 && c.edges==7 && c.faces==2);
    CHECK(henka_authoring_mesh_get_edge(out,seam)->face_count==2);
    CHECK(henka_authoring_mesh_get_edge(out,seam)->hard && henka_authoring_mesh_edge_is_seam(out,seam));
    CHECK(henka_authoring_mesh_get_face(out,face)->material_region==7);
    henka_authoring_topology_report topology;
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    CHECK(henka_authoring_topology_analyze(out,&options,&topology)==HENKA_SUCCESS);
    CHECK(topology.boundary_edge_count==6 && topology.inconsistent_winding_edge_count==0);
    henka_authoring_mesh_destroy(out);out=NULL;
    m.origin.x=0.5f;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    CHECK(henka_authoring_mesh_get_counts(source).vertices==4);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool test_polygon_twist(void)
{
    const henka_authoring_mesh_desc d={8U,8U,1U,5U};
    const henka_vec3 points[]={{0,1,0},{2,1,0},{3,1,1},{1,1,3},{0,1,1}};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create(&d,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id ids[5];
    for (size_t i=0;i<5;++i)
        CHECK(henka_authoring_mesh_add_vertex(source,points[i],(henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_add_face(source,ids,5,7,false,&face)==HENKA_SUCCESS);
    henka_authoring_modifier m={0};
    m.enabled=true;m.axis=HENKA_AUTHORING_MODIFIER_Y;
    m.type=HENKA_AUTHORING_MODIFIER_TWIST;m.amount=0.5f;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_face(out,face)->corner_count==5U);
    const henka_vec3 q=henka_authoring_mesh_get_vertex(out,ids[1])->position;
    CHECK(fabsf(q.x-2*cosf(0.5f))<1e-6f && fabsf(q.z+2*sinf(0.5f))<1e-6f);
    henka_authoring_mesh_destroy(out);
    out=NULL;
    CHECK(henka_authoring_mesh_set_vertex_position(source,ids[3],(henka_vec3){1,1,0.5f})==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    CHECK(henka_authoring_mesh_get_vertex(source,ids[3])->position.z==0.5f);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool test_deformation(void)
{
    const henka_authoring_mesh_desc d={64U,128U,64U,4U};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,2,2,2,&source)==HENKA_SUCCESS);
    henka_authoring_modifier m={0};
    m.enabled=true;m.type=HENKA_AUTHORING_MODIFIER_TWIST;m.axis=HENKA_AUTHORING_MODIFIER_Y;m.amount=0.3f;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    henka_authoring_face_id faces[6];
    for (size_t i=0;i<6;++i) CHECK(henka_authoring_mesh_get_face_id_at(source,i,&faces[i])==HENKA_SUCCESS);
    for (int axis=0;axis<3;++axis)
    {
        m.axis=(henka_authoring_modifier_axis)axis;
        m.type=HENKA_AUTHORING_MODIFIER_TAPER;
        m.amount=0.25f;
        CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_counts(out).faces==6U);
        for (size_t j=0;j<6U;++j)
        {
            const henka_authoring_face* f=henka_authoring_mesh_get_face(out,faces[j]);
            CHECK(f && f->corner_count==4U);
            for (size_t k=0;k<4U;++k)
            {
                const henka_vec3 a=henka_authoring_mesh_get_vertex(source,f->vertices[k])->position;
                const henka_vec3 b=henka_authoring_mesh_get_vertex(out,f->vertices[k])->position;
                const float before[]={a.x,a.y,a.z},after[]={b.x,b.y,b.z};
                for (int t=0;t<3;++t)
                    CHECK(after[t]==before[t]*(t==axis?1.0f:1.0f+0.25f*before[axis]));
            }
        }
        henka_authoring_mesh_destroy(out);
        out=NULL;
        m.type=HENKA_AUTHORING_MODIFIER_TWIST;
        CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    }
    m.axis=HENKA_AUTHORING_MODIFIER_Y;
    CHECK(henka_authoring_mesh_triangulate_faces(source,faces,6,NULL)==HENKA_SUCCESS);
    henka_authoring_vertex_id id;
    CHECK(henka_authoring_mesh_get_vertex_id_at(source,0,&id)==HENKA_SUCCESS);
    const henka_vec3 p=henka_authoring_mesh_get_vertex(source,id)->position;
    const henka_authoring_modifier_type types[]={HENKA_AUTHORING_MODIFIER_SHEAR,HENKA_AUTHORING_MODIFIER_TAPER,
        HENKA_AUTHORING_MODIFIER_TWIST,HENKA_AUTHORING_MODIFIER_BEND};
    for (size_t i=0;i<4;++i)
    {
        m.type=types[i];m.amount=0.2f;
        CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
        const henka_vec3 q=henka_authoring_mesh_get_vertex(out,id)->position;
        CHECK(fabsf(p.x-q.x)+fabsf(p.y-q.y)+fabsf(p.z-q.z)>0.01f);
        CHECK(henka_authoring_mesh_get_counts(out).faces==12);
        henka_authoring_mesh_destroy(out);out=NULL;
    }
    m.type=HENKA_AUTHORING_MODIFIER_TAPER;m.amount=3;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    CHECK(henka_authoring_mesh_get_vertex(source,id)->position.x==p.x);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool check_surface(const henka_authoring_mesh* mesh,size_t v,size_t e,size_t f,size_t boundary)
{
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(mesh);
    CHECK(c.vertices==v && c.edges==e && c.faces==f);
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    henka_authoring_topology_report report;
    CHECK(henka_authoring_topology_analyze(mesh,&options,&report)==HENKA_SUCCESS);
    CHECK(report.boundary_edge_count==boundary && report.inconsistent_winding_edge_count==0 &&
        report.nonmanifold_edge_count==0 && report.degenerate_face_count==0);
    return true;
}

static bool test_triangle_modifiers(void)
{
    const henka_authoring_mesh_desc d={128,256,128,3};
    henka_authoring_mesh *mesh=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create(&d,&mesh)==HENKA_SUCCESS);
    const henka_vec3 positions[5]={{0,0,1},{-1,-1,0},{1,-1,0},{1,1,0},{-1,1,0}};
    henka_authoring_vertex_id v[5];
    henka_authoring_face_id faces[4];
    for (size_t i=0;i<5;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,positions[i],
            (henka_vec2){positions[i].x,positions[i].y},7,&v[i])==HENKA_SUCCESS);
    for (size_t i=0;i<4;++i)
    {
        const henka_authoring_vertex_id ids[3]={v[0],v[i+1],v[1+(i+1)%4]};
        CHECK(henka_authoring_mesh_add_face(mesh,ids,3,7,true,&faces[i])==HENKA_SUCCESS);
    }
    henka_authoring_modifier m={0};
    m.enabled=true;m.type=HENKA_AUTHORING_MODIFIER_REFINE;m.amount=1.8f;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,9,16,8,8));
    henka_authoring_mesh_destroy(out);
    m.amount=2;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,5,8,4,4));
    henka_authoring_mesh_destroy(out);
    m.amount=1;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,13,28,16,8));
    henka_authoring_mesh_destroy(out);
    CHECK(henka_authoring_mesh_set_vertex_position(mesh,v[0],(henka_vec3){0,0,2})==HENKA_SUCCESS);
    m.amount=2;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,9,20,12,4));
    henka_authoring_mesh_destroy(out);
    CHECK(henka_authoring_mesh_set_vertex_position(mesh,v[0],positions[0])==HENKA_SUCCESS);
    m.amount=0;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)!=HENKA_SUCCESS);
    m.enabled=true;m.type=HENKA_AUTHORING_MODIFIER_LOOP;m.amount=1;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,13,28,16,8));
    CHECK(fabsf(henka_authoring_mesh_get_vertex(out,v[0])->position.z-0.515625f)<1e-6f);
    CHECK(henka_authoring_mesh_get_vertex(out,v[1])->position.x==-0.75f);
    size_t odd=0;
    for (size_t i=0;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(out,i,&id)!=HENKA_SUCCESS) continue;
        if (fabsf(henka_authoring_mesh_get_vertex(out,id)->position.z-0.375f)<1e-6f) ++odd;
    }
    CHECK(odd==4);
    henka_authoring_mesh_destroy(out);
    m.type=HENKA_AUTHORING_MODIFIER_RELAX;m.amount=0.25f;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,5,8,4,4));
    CHECK(henka_authoring_mesh_get_vertex(out,v[0])->position.z==0.75f);
    CHECK(henka_authoring_mesh_get_vertex(out,v[1])->position.x==-1);
    CHECK(henka_authoring_mesh_get_face(out,faces[0])->material_region==7);
    henka_authoring_mesh_destroy(out);
    const henka_authoring_edge_id edge=henka_authoring_mesh_get_face(mesh,faces[0])->edges[0];
    CHECK(henka_authoring_mesh_set_edge_seam(mesh,edge,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_vertex(out,v[0])->position.z==1);
    henka_authoring_mesh_destroy(out);
    CHECK(henka_authoring_mesh_set_edge_hard(mesh,edge,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_vertex_position(mesh,v[0],(henka_vec3){0,0,2})==HENKA_SUCCESS);
    m.type=HENKA_AUTHORING_MODIFIER_REFINE;m.amount=2;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    size_t inherited=0;
    for (size_t slot=0;slot<d.max_edges;++slot)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(out,slot,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(out,id);
        if (e->hard && e->seam) ++inherited;
    }
    CHECK(inherited==2);
    henka_authoring_mesh_destroy(out);
    CHECK(henka_authoring_mesh_set_vertex_position(mesh,v[0],positions[0])==HENKA_SUCCESS);
    m.type=HENKA_AUTHORING_MODIFIER_LOOP;m.amount=0;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_SUCCESS);
    size_t marked=0;
    for (size_t i=0;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(out,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(out,id);
        if (e->hard && e->seam) ++marked;
    }
    CHECK(marked==2);
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(out,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(out,id);
        CHECK(f->corner_count==3 && f->smooth && f->material_region==7);
        for (size_t j=0;j<3;++j)
        {
            const henka_vec3 p=henka_authoring_mesh_get_vertex(out,f->vertices[j])->position;
            CHECK(f->uvs[j].x==p.x && f->uvs[j].y==p.y);
        }
    }
    henka_authoring_mesh_destroy(out);
    m.amount=1.1f;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    CHECK(henka_authoring_mesh_get_vertex(mesh,v[0])->position.z==1);
    henka_authoring_mesh_destroy(mesh);
    const henka_authoring_mesh_desc box={32,80,48,4};
    CHECK(henka_authoring_mesh_create_box(&box,2,2,2,&mesh)==HENKA_SUCCESS);
    m.amount=0;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    henka_authoring_modifier stack[3]={m,m,m};
    stack[0].type=HENKA_AUTHORING_MODIFIER_TRIANGULATE;
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,stack,2,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,26,72,48,0));
    henka_authoring_mesh_destroy(out);
    CHECK(henka_authoring_modifier_stack_evaluate(mesh,stack,3,&out,NULL)==HENKA_ERROR_LIMIT && !out);
    CHECK(check_surface(mesh,8,12,6,0));
    henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_subdivision(void)
{
    const henka_authoring_mesh_desc d={128U,256U,128U,8U};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,2,2,2,&source)==HENKA_SUCCESS);
    henka_authoring_vertex_id original;
    CHECK(henka_authoring_mesh_get_vertex_id_at(source,0,&original)==HENKA_SUCCESS);
    const henka_vec3 p=henka_authoring_mesh_get_vertex(source,original)->position;
    for (size_t i=0;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)==HENKA_SUCCESS)
            CHECK(henka_authoring_mesh_set_edge_hard(source,id,false)==HENKA_SUCCESS);
    }
    henka_authoring_modifier m={0};
    m.type=HENKA_AUTHORING_MODIFIER_SUBDIVISION;m.enabled=true;m.amount=1;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,26U,48U,24U,0U));
    const henka_vec3 q=henka_authoring_mesh_get_vertex(out,original)->position;
    CHECK(fabsf(q.x-p.x*5.0f/9.0f)<0.0001f);
    CHECK(fabsf(q.y-p.y*5.0f/9.0f)<0.0001f);
    CHECK(fabsf(q.z-p.z*5.0f/9.0f)<0.0001f);
    CHECK(henka_authoring_mesh_get_counts(source).faces==6U);
    henka_authoring_mesh_destroy(out);out=NULL;
    for (size_t i=0;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)==HENKA_SUCCESS)
            CHECK(henka_authoring_mesh_set_edge_hard(source,id,true)==HENKA_SUCCESS);
    }
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    const henka_vec3 hard=henka_authoring_mesh_get_vertex(out,original)->position;
    CHECK(hard.x==p.x && hard.y==p.y && hard.z==p.z);
    henka_authoring_mesh_destroy(out);out=NULL;
    henka_authoring_mesh_destroy(source);source=NULL;

    CHECK(henka_authoring_mesh_create_grid(&d,2,2,2U,2U,&source)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_vertex_id_at(source,0,&original)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,25U,40U,16U,16U));
    const henka_vec3 corner=henka_authoring_mesh_get_vertex(out,original)->position;
    CHECK(fabsf(corner.x+0.875f)<0.0001f && fabsf(corner.z+0.875f)<0.0001f);
    henka_authoring_mesh_destroy(out);out=NULL;
    henka_authoring_mesh_destroy(source);source=NULL;

    /* Disconnected face fans meeting only at one vertex are not a
     * manifold subdivision source even though every edge is valid. */
    CHECK(henka_authoring_mesh_create(&d,&source)==HENKA_SUCCESS);
    const henka_vec3 points[]={{0,0,0},{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}};
    henka_authoring_vertex_id ids[5];
    for (size_t i=0;i<5U;++i)
        CHECK(henka_authoring_mesh_add_vertex(source,points[i],(henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
    const henka_authoring_vertex_id a[3]={ids[0],ids[1],ids[2]},b[3]={ids[0],ids[3],ids[4]};
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_add_face(source,a,3U,0,false,&face)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_face(source,b,3U,0,false,&face)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    CHECK(henka_authoring_mesh_get_counts(source).faces==2U);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool test_solidify(void)
{
    const henka_authoring_mesh_desc d={128U,256U,128U,8U};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_grid(&d,3,3,3U,3U,&source)==HENKA_SUCCESS);
    henka_authoring_face_id middle;
    CHECK(henka_authoring_mesh_get_face_id_at(source,4U,&middle)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_remove_face(source,middle)==HENKA_SUCCESS);
    henka_authoring_modifier m={0};
    m.type=HENKA_AUTHORING_MODIFIER_SOLIDIFY;m.enabled=true;m.amount=0.25f;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,32U,64U,32U,0U));
    henka_vec3 center,extent;
    CHECK(henka_authoring_mesh_get_bounds(out,&center,&extent)==HENKA_SUCCESS);
    CHECK(fabsf(center.y+0.125f)<0.0001f && fabsf(extent.y-0.125f)<0.0001f);
    CHECK(henka_authoring_mesh_get_counts(source).faces==8U);
    henka_authoring_mesh_destroy(out);out=NULL;
    henka_authoring_mesh_destroy(source);source=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,2,2,2,&source)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    henka_authoring_modifier stack[2]={0};
    stack[0].type=HENKA_AUTHORING_MODIFIER_TRIANGULATE;stack[0].enabled=true;
    stack[1].type=HENKA_AUTHORING_MODIFIER_TWIST;stack[1].enabled=true;
    stack[1].axis=HENKA_AUTHORING_MODIFIER_Y;stack[1].amount=0.1f;
    CHECK(henka_authoring_modifier_stack_evaluate(source,stack,2,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,8U,18U,12U,0U));
    CHECK(henka_authoring_mesh_get_counts(source).faces==6U);
    henka_authoring_mesh_destroy(out);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool test_solidify_uv_density(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc d={64U,128U,64U,8U};
    henka_authoring_mesh* source=NULL,*out=NULL,*loaded=NULL;
    CHECK(henka_authoring_mesh_create_plane(&d,4.0f,2.0f,&source)==HENKA_SUCCESS);
    henka_authoring_face_id face;
    CHECK(henka_authoring_mesh_get_face_id_at(source,0U,&face)==HENKA_SUCCESS);
    henka_vec2 original[4];
    for(size_t i=0U;i<4U;++i)
    {
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,face);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,f->vertices[i])->position;
        /* Offset and rotate the chart; uniform density is 2 UV units/m. */
        original[i]=(henka_vec2){10.0f+2.0f*p.z,-7.0f-2.0f*p.x};
        CHECK(henka_authoring_mesh_set_face_corner_uv(source,face,i,original[i])==HENKA_SUCCESS);
    }
    henka_authoring_material_slot_id material,got;
    CHECK(henka_authoring_mesh_set_face_material_region(source,face,19U)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_add_material_slot(source,"materials/solidify-test.hmat",&material)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_region_material_slot(source,19U,material)==HENKA_SUCCESS);
    henka_authoring_modifier m={0};
    m.type=HENKA_AUTHORING_MODIFIER_SOLIDIFY;m.enabled=true;m.amount=.25f;
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1U,&out,NULL)==HENKA_SUCCESS);
    CHECK(check_surface(out,8U,12U,6U,0U));
    CHECK(memcmp(henka_authoring_mesh_get_face(source,face)->uvs,original,sizeof(original))==0);
    CHECK(memcmp(henka_authoring_mesh_get_face(out,face)->uvs,original,sizeof(original))==0);
    CHECK(henka_authoring_mesh_get_region_material_slot(out,19U,&got)==HENKA_SUCCESS && got==material);
    size_t walls=0U,backs=0U;
    for(size_t i=0U;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(out,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(out,id);
        CHECK(f->material_region==19U && f->corner_count==4U);
        if(id==face) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(out,f->vertices[0])->position;
        const henka_vec3 q=henka_authoring_mesh_get_vertex(out,f->vertices[1])->position;
        const henka_vec3 r=henka_authoring_mesh_get_vertex(out,f->vertices[2])->position;
        if(p.y==r.y)
        {
            ++backs;
            CHECK(p.y==-.25f);
            for(size_t j=0U;j<4U;++j)
            {
                const henka_vec3 v=henka_authoring_mesh_get_vertex(out,f->vertices[j])->position;
                CHECK(f->uvs[j].x==10.0f+2.0f*v.z && f->uvs[j].y==-7.0f-2.0f*v.x);
            }
            continue;
        }
        ++walls;
        CHECK(p.y==0.0f && q.y==0.0f && r.y==-.25f);
        const float edge=henka_vec3_length(henka_vec3_subtract(q,p));
        const float uv_edge=hypotf(f->uvs[1].x-f->uvs[0].x,f->uvs[1].y-f->uvs[0].y);
        const float uv_depth=hypotf(f->uvs[3].x-f->uvs[0].x,f->uvs[3].y-f->uvs[0].y);
        printf("Solidify source edge %.2f m, UV %.3f, thickness %.2f m, UV %.3f\n",
            (double)edge,(double)uv_edge,(double)m.amount,(double)uv_depth);
        CHECK(fabsf(uv_edge-2.0f*edge)<1e-5f && fabsf(uv_depth-.5f)<1e-5f);
        CHECK(f->uvs[0].x==10.0f+2.0f*p.z && f->uvs[0].y==-7.0f-2.0f*p.x);
        CHECK(f->uvs[1].x==10.0f+2.0f*q.z && f->uvs[1].y==-7.0f-2.0f*q.x);
        const double du=(double)f->uvs[1].x-f->uvs[0].x,dv=(double)f->uvs[1].y-f->uvs[0].y;
        const double hu=(double)f->uvs[3].x-f->uvs[0].x,hv=(double)f->uvs[3].y-f->uvs[0].y;
        CHECK(fabs(du*hu+dv*hv)<1e-6 && du*hv-dv*hu>0.0);
    }
    CHECK(walls==4U && backs==1U);
    CHECK(henka_authoring_mesh_save_file_new(out,"solidify-uv-test.hams")==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_load_file_new("solidify-uv-test.hams",&loaded)==HENKA_SUCCESS);
    CHECK(remove("solidify-uv-test.hams")==0);
    CHECK(henka_authoring_mesh_get_region_material_slot(loaded,19U,&got)==HENKA_SUCCESS && got==material);
    for(size_t i=0U;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(out,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* a=henka_authoring_mesh_get_face(out,id);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(loaded,id);
        CHECK(b && a->material_region==b->material_region && a->corner_count==b->corner_count &&
            memcmp(a->uvs,b->uvs,a->corner_count*sizeof(*a->uvs))==0);
    }
    henka_authoring_mesh_destroy(loaded);henka_authoring_mesh_destroy(out);out=NULL;
    /* All source UVs coincide: side charts alone use metre-space fallback. */
    for(size_t i=0U;i<4U;++i)
        CHECK(henka_authoring_mesh_set_face_corner_uv(source,face,i,(henka_vec2){3,3})==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1U,&out,NULL)==HENKA_SUCCESS);
    for(size_t i=0U;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(out,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(out,id);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(out,f->vertices[0])->position;
        const henka_vec3 q=henka_authoring_mesh_get_vertex(out,f->vertices[1])->position;
        const henka_vec3 r=henka_authoring_mesh_get_vertex(out,f->vertices[2])->position;
        if(p.y==r.y)
        {
            for(size_t j=0U;j<4U;++j) CHECK(f->uvs[j].x==3.0f && f->uvs[j].y==3.0f);
        }
        else
        {
            CHECK(fabsf(hypotf(f->uvs[1].x-f->uvs[0].x,f->uvs[1].y-f->uvs[0].y)-
                henka_vec3_length(henka_vec3_subtract(q,p)))<1e-5f);
            CHECK(fabsf(hypotf(f->uvs[3].x-f->uvs[0].x,f->uvs[3].y-f->uvs[0].y)-.25f)<1e-5f);
        }
    }
    henka_authoring_mesh_destroy(out);out=NULL;
    /* Thickness chart extension cannot be stored on a far translated
     * binary32 UV chart. Fail rather than publish collapsed wall geometry. */
    henka_vec2 far_uv[4];
    for(size_t i=0U;i<4U;++i)
    {
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,face);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,f->vertices[i])->position;
        far_uv[i]=(henka_vec2){1e8f+8.0f*p.x,1e8f+8.0f*p.z};
        CHECK(henka_authoring_mesh_set_face_corner_uv(source,face,i,far_uv[i])==HENKA_SUCCESS);
    }
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1U,&out,NULL)==HENKA_ERROR_LIMIT && out==NULL);
    CHECK(memcmp(henka_authoring_mesh_get_face(source,face)->uvs,far_uv,sizeof(far_uv))==0);
    CHECK(henka_authoring_mesh_get_counts(source).faces==1U);
    /* Restore a valid chart and fail every actual allocation checkpoint. */
    for(size_t i=0U;i<4U;++i)
        CHECK(henka_authoring_mesh_set_face_corner_uv(source,face,i,original[i])==HENKA_SUCCESS);
    const size_t owning_source=henka_memory_get_allocation_count();
    size_t failure=0U;
    for(;failure<1024U;++failure)
    {
        henka_memory_test_fail_after(failure);
        const henka_result result=henka_authoring_modifier_stack_evaluate(source,&m,1U,&out,NULL);
        henka_memory_test_disable_failures();
        if(result==HENKA_SUCCESS) {CHECK(out!=NULL);henka_authoring_mesh_destroy(out);break;}
        CHECK(result==HENKA_ERROR_OUT_OF_MEMORY && out==NULL);
        CHECK(memcmp(henka_authoring_mesh_get_face(source,face)->uvs,original,sizeof(original))==0);
        CHECK(henka_memory_get_allocation_count()==owning_source);
    }
    CHECK(failure>0U && failure<1024U && henka_memory_get_allocation_count()==owning_source);
    printf("Solidify density rollback: %zu allocation checkpoints\n",failure);
    henka_authoring_mesh_destroy(source);
    CHECK(henka_memory_get_allocation_count()==baseline);
    return true;
}

static double signed_volume(const henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    double volume=0;
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,f->vertices[0])->position;
        for (size_t j=1;j+1U<f->corner_count;++j)
        {
            const henka_vec3 q=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
            const henka_vec3 t=henka_authoring_mesh_get_vertex(mesh,f->vertices[j+1U])->position;
            volume+=((double)p.x*((double)q.y*t.z-(double)q.z*t.y)+
                (double)p.y*((double)q.z*t.x-(double)q.x*t.z)+
                (double)p.z*((double)q.x*t.y-(double)q.y*t.x))/6.0;
        }
    }
    return volume;
}

static bool test_boolean(void)
{
    const henka_authoring_mesh_desc d={256U,512U,256U,8U};
    henka_authoring_mesh* source=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_box(&d,2,2,2,&source)==HENKA_SUCCESS);
    CHECK(fabs(signed_volume(source)-8.0)<1e-9);
    henka_authoring_modifier m={0};
    m.enabled=true;m.origin=(henka_vec3){0.5f,0,0};m.offset=(henka_vec3){1,0.5f,0.5f};
    m.cut_material_region=7U;
    const henka_authoring_modifier_type types[]={HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION,
        HENKA_AUTHORING_MODIFIER_BOOLEAN_DIFFERENCE,HENKA_AUTHORING_MODIFIER_BOOLEAN_INTERSECTION};
    const double volumes[]={8.5,6.5,1.5};
    for (size_t i=0;i<3U;++i)
    {
        m.type=types[i];
        CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
        CHECK(fabs(signed_volume(out)-volumes[i])<1e-8);
        const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(out);
        CHECK(check_surface(out,c.vertices,c.edges,c.faces,0U));
        bool cut=false;
        for (size_t j=0;j<d.max_faces;++j)
        {
            henka_authoring_face_id id;
            if (henka_authoring_mesh_get_face_id_at(out,j,&id)!=HENKA_SUCCESS) continue;
            if (henka_authoring_mesh_get_face(out,id)->material_region==7U) cut=true;
        }
        CHECK(cut);
        henka_authoring_mesh_destroy(out);out=NULL;
    }
    m.type=HENKA_AUTHORING_MODIFIER_BOOLEAN_DIFFERENCE;
    m.origin=(henka_vec3){0,0,0};m.offset=(henka_vec3){0.5f,0.5f,2};
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(fabs(signed_volume(out)-6.0)<1e-8);
    const henka_authoring_mesh_counts through=henka_authoring_mesh_get_counts(out);
    CHECK(check_surface(out,through.vertices,through.edges,through.faces,0U));
    CHECK(through.vertices+through.faces==through.edges);
    henka_authoring_mesh_destroy(out);out=NULL;
    m.offset=(henka_vec3){0.5f,0.5f,0.5f};
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_SUCCESS);
    CHECK(fabs(signed_volume(out)-7.0)<1e-8);
    henka_authoring_mesh_destroy(out);out=NULL;
    m.offset=(henka_vec3){2,2,2};
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    CHECK(fabs(signed_volume(source)-8.0)<1e-9);
    m.type=HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION;
    m.origin=(henka_vec3){2,2,2};m.offset=(henka_vec3){1,1,1};
    CHECK(henka_authoring_modifier_stack_evaluate(source,&m,1,&out,NULL)==HENKA_ERROR_INVALID_ARGUMENT && !out);
    henka_authoring_mesh_destroy(source);
    return true;
}

static bool test_recipe(void)
{
    henka_settings* settings=NULL;
    CHECK(henka_settings_create(&settings)==HENKA_SUCCESS);
    henka_authoring_modifier_recipe recipe={0},loaded={0};
    recipe.count=3;
    recipe.items[0].type=HENKA_AUTHORING_MODIFIER_BOOLEAN_DIFFERENCE;
    recipe.items[0].enabled=true;recipe.items[0].origin=(henka_vec3){-0.125f,0.33333334f,0};
    recipe.items[0].offset=(henka_vec3){0.5f,0.25f,2};
    recipe.items[0].cut_material_region=UINT32_MAX;
    recipe.items[1].type=HENKA_AUTHORING_MODIFIER_SUBDIVISION;
    recipe.items[1].enabled=true;recipe.items[1].amount=0.25f;
    recipe.items[2].type=HENKA_AUTHORING_MODIFIER_ARRAY;
    recipe.items[2].copies=3;recipe.items[2].offset.x=4;
    CHECK(henka_authoring_modifier_recipe_validate(&recipe));
    CHECK(henka_authoring_modifier_recipe_write_settings(&recipe,settings,"part.0.modifiers")==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"part.0.modifiers",&loaded)==HENKA_SUCCESS);
    CHECK(loaded.count==3 && loaded.items[0].cut_material_region==UINT32_MAX &&
        loaded.items[0].origin.y==recipe.items[0].origin.y && !loaded.items[2].enabled &&
        loaded.items[2].copies==3 && loaded.items[1].amount==0.25f);
    CHECK(henka_settings_set_string(settings,"part.0.modifiers.1","bad")==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"part.0.modifiers",&loaded)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(loaded.count==3 && loaded.items[1].amount==0.25f);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"missing",&loaded)==HENKA_ERROR_ASSET_SOURCE);
    recipe.items[1].type=HENKA_AUTHORING_MODIFIER_LOOP;
    recipe.items[2].type=HENKA_AUTHORING_MODIFIER_RELAX;
    recipe.items[2].amount=0.5f;
    recipe.items[2].enabled=true;
    CHECK(henka_authoring_modifier_recipe_write_settings(&recipe,settings,"mesh.stack")==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"mesh.stack",&loaded)==HENKA_SUCCESS);
    CHECK(loaded.items[1].type==HENKA_AUTHORING_MODIFIER_LOOP && loaded.items[1].amount==0.25f);
    CHECK(loaded.items[2].type==HENKA_AUTHORING_MODIFIER_RELAX && loaded.items[2].amount==0.5f);
    recipe.items[0].offset.x=0;
    CHECK(!henka_authoring_modifier_recipe_validate(&recipe));
    const henka_authoring_modifier_recipe topology = {.count=2,.items={
        {.type=HENKA_AUTHORING_MODIFIER_RETRIANGULATE,.enabled=true,.amount=0.05f},
        {.type=HENKA_AUTHORING_MODIFIER_RECOVER_QUADS,.enabled=true,.amount=1.1f}}};
    CHECK(henka_authoring_modifier_recipe_write_settings(&topology,settings,"topology")==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"topology",&loaded)==HENKA_SUCCESS);
    CHECK(loaded.count==2 && loaded.items[0].type==HENKA_AUTHORING_MODIFIER_RETRIANGULATE &&
        loaded.items[1].type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS &&
        loaded.items[0].amount==0.05f && loaded.items[1].amount==1.1f);
    henka_settings_destroy(settings);
    return true;
}

static bool test_recipe_edits(void)
{
    henka_authoring_modifier_recipe recipe={0};
    henka_authoring_modifier array={0},shear={0},bad={0};
    array.type=HENKA_AUTHORING_MODIFIER_ARRAY;
    array.enabled=true;array.copies=3U;array.offset.x=3.0f;
    shear.type=HENKA_AUTHORING_MODIFIER_SHEAR;
    shear.enabled=true;shear.amount=0.25f;
    CHECK(henka_authoring_modifier_recipe_insert(&recipe,0U,&array)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_insert(&recipe,0U,&shear)==HENKA_SUCCESS);
    CHECK(recipe.count==2U && recipe.items[0].type==shear.type && recipe.items[1].type==array.type);
    CHECK(henka_authoring_modifier_recipe_move(&recipe,1U,0U)==HENKA_SUCCESS);
    CHECK(recipe.items[0].type==array.type && recipe.items[1].type==shear.type);
    CHECK(henka_authoring_modifier_recipe_move(&recipe,0U,1U)==HENKA_SUCCESS);
    CHECK(recipe.items[0].type==shear.type && recipe.items[1].type==array.type);
    bad=array;bad.copies=0U;
    CHECK(henka_authoring_modifier_recipe_replace(&recipe,1U,&bad)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(recipe.items[1].copies==3U && recipe.items[1].enabled);
    array.enabled=false;
    CHECK(henka_authoring_modifier_recipe_replace(&recipe,1U,&array)==HENKA_SUCCESS);
    CHECK(!recipe.items[1].enabled);
    CHECK(henka_authoring_modifier_recipe_insert(&recipe,1U,&recipe.items[0])==HENKA_SUCCESS);
    CHECK(recipe.count==3U && recipe.items[1].type==shear.type && !recipe.items[2].enabled);
    CHECK(henka_authoring_modifier_recipe_remove(&recipe,0U)==HENKA_SUCCESS);
    CHECK(recipe.count==2U && recipe.items[0].type==shear.type);
    CHECK(henka_authoring_modifier_recipe_move(&recipe,0U,recipe.count)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_authoring_modifier_recipe_remove(&recipe,recipe.count)==HENKA_ERROR_INVALID_ARGUMENT);
    while (recipe.count<HENKA_AUTHORING_MAX_MODIFIERS)
        CHECK(henka_authoring_modifier_recipe_insert(&recipe,recipe.count,&shear)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_insert(&recipe,0U,&array)==HENKA_ERROR_LIMIT);
    CHECK(recipe.count==HENKA_AUTHORING_MAX_MODIFIERS && recipe.items[0].type==shear.type);
    CHECK(henka_authoring_modifier_recipe_validate(&recipe));
    return true;
}

/* A square with a discontinuous UV chart along its only long edge.
 * The split has a single geometric midpoint but two independent corner UVs. */
static bool test_refine_shared_seam(void)
{
    const henka_vec3 p[]={{0,0,0},{1,0,0},{1,1,0},{0,1,0}};
    const henka_authoring_modifier op={.type=HENKA_AUTHORING_MODIFIER_REFINE,
        .enabled=true,.amount=1.0f};
    for (unsigned shortage=0;shortage<4;++shortage)
    {
        const henka_authoring_mesh_desc d={5U-(shortage==1),8U-(shortage==2),4U-(shortage==3),3};
        henka_authoring_mesh *source=NULL,*out=NULL;
        CHECK(henka_authoring_mesh_create(&d,&source)==HENKA_SUCCESS);
        henka_authoring_vertex_id v[4];
        for (size_t i=0;i<4;++i)
            CHECK(henka_authoring_mesh_add_vertex(source,p[i],(henka_vec2){p[i].x,p[i].y},0,&v[i])==HENKA_SUCCESS);
        henka_authoring_face_id a,b;
        const henka_authoring_vertex_id first[]={v[0],v[1],v[2]},second[]={v[0],v[2],v[3]};
        CHECK(henka_authoring_mesh_add_face(source,first,3,3,false,&a)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_add_face(source,second,3,5,true,&b)==HENKA_SUCCESS);
        for (size_t i=0;i<3;++i)
        {
            const henka_vec3 pos=henka_authoring_mesh_get_vertex(source,second[i])->position;
            CHECK(henka_authoring_mesh_set_face_corner_uv(source,b,i,(henka_vec2){pos.x+2,pos.y})==HENKA_SUCCESS);
        }
        const henka_authoring_edge_id diagonal=henka_authoring_mesh_get_face(source,a)->edges[2];
        CHECK(henka_authoring_mesh_set_edge_hard(source,diagonal,true)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_set_edge_seam(source,diagonal,true)==HENKA_SUCCESS);
        henka_authoring_modifier_report report={0};
        report.applied=1;
        const henka_result result=henka_authoring_modifier_stack_evaluate(source,&op,1,&out,&report);
        CHECK(check_surface(source,4,5,2,4));
        CHECK(henka_authoring_mesh_get_face(source,b)->uvs[0].x==2);
        CHECK(henka_authoring_mesh_get_edge(source,diagonal)->hard);
        if (shortage)
        {
            CHECK(result==HENKA_ERROR_LIMIT && !out && !report.applied);
            henka_authoring_mesh_destroy(source);
            continue;
        }
        CHECK(result==HENKA_SUCCESS && report.applied==1 && check_surface(out,5,8,4,4));
        henka_authoring_vertex_id mid=HENKA_AUTHORING_INVALID_ID;
        unsigned sides[2]={0},marked=0;
        for (size_t i=0;i<4;++i)
        {
            henka_authoring_face_id id;
            CHECK(henka_authoring_mesh_get_face_id_at(out,i,&id)==HENKA_SUCCESS);
            const henka_authoring_face* f=henka_authoring_mesh_get_face(out,id);
            CHECK(f && f->corner_count==3 && f->material_region==(f->smooth?5U:3U));
            for (size_t k=0;k<3;++k)
            {
                const henka_vec3 q=henka_authoring_mesh_get_vertex(out,f->vertices[k])->position;
                CHECK(f->uvs[k].x==q.x+(f->smooth?2.0f:0.0f) && f->uvs[k].y==q.y);
                if (q.x==0.5f && q.y==0.5f)
                {
                    if (mid==HENKA_AUTHORING_INVALID_ID) mid=f->vertices[k];
                    CHECK(mid==f->vertices[k]);
                    ++sides[f->smooth?1:0];
                }
            }
        }
        CHECK(sides[0]==2 && sides[1]==2);
        for (size_t i=0;i<8;++i)
        {
            henka_authoring_edge_id id;
            CHECK(henka_authoring_mesh_get_edge_id_at(out,i,&id)==HENKA_SUCCESS);
            const henka_authoring_edge* e=henka_authoring_mesh_get_edge(out,id);
            CHECK(e->hard==e->seam);
            if (!e->seam) continue;
            CHECK(e->face_count==2 && (e->vertices[0]==mid || e->vertices[1]==mid));
            ++marked;
        }
        CHECK(marked==2);
        henka_authoring_mesh_destroy(out);
        henka_authoring_mesh_destroy(source);
    }
    return true;
}

static bool test_retriangulate(void)
{
    for (int sparse = 0; sparse < 2; ++sparse)
    for (int barrier = 0; barrier < 9; ++barrier)
    {
        henka_authoring_mesh *mesh = NULL, *out = NULL;
        const henka_authoring_mesh_desc d = {sparse ? 5U : 4U,5,2,3};
        CHECK(henka_authoring_mesh_create(&d,&mesh)==HENKA_SUCCESS);
        henka_authoring_vertex_id tombstone = 0;
        if (sparse)
            CHECK(henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,0,4},
                (henka_vec2){0,0},0,&tombstone)==HENKA_SUCCESS);
        henka_vec3 p[]={{0,0,0},{2,0,0},{2,2,0},{0,1,0}};
        if (barrier == 6) p[3].z = 0.25f;
        if (barrier == 8) p[3].y = 2;
        henka_authoring_vertex_id v[4];
        for (size_t i=0;i<4;++i)
            CHECK(henka_authoring_mesh_add_vertex(mesh,p[i],(henka_vec2){p[i].x,p[i].y},0,&v[i])==HENKA_SUCCESS);
        if (sparse)
        {
            CHECK(henka_authoring_mesh_remove_vertex(mesh,tombstone)==HENKA_SUCCESS);
            size_t last_slot = SIZE_MAX;
            CHECK(henka_authoring_mesh_get_vertex_slot(mesh,v[3],&last_slot)==HENKA_SUCCESS);
            CHECK(last_slot==4U);
        }
        henka_authoring_face_id ids[2];
        const uint32_t first[]={v[0],v[1],v[2]}, second[]={v[0],v[2],v[3]};
        CHECK(henka_authoring_mesh_add_face(mesh,first,3,7,true,&ids[0])==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_add_face(mesh,second,3,barrier==3?8U:7U,barrier!=4,&ids[1])==HENKA_SUCCESS);
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,ids[0]);
        const uint32_t old=face->edges[2], outer=face->edges[0];
        CHECK(henka_authoring_mesh_set_edge_hard(mesh,outer,true)==HENKA_SUCCESS);
        if (barrier==1) CHECK(henka_authoring_mesh_set_edge_seam(mesh,old,true)==HENKA_SUCCESS);
        if (barrier==2) CHECK(henka_authoring_mesh_set_edge_hard(mesh,old,true)==HENKA_SUCCESS);
        if (barrier==5) CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,ids[1],2,(henka_vec2){1,1})==HENKA_SUCCESS);
        const henka_authoring_modifier op={.type=HENKA_AUTHORING_MODIFIER_RETRIANGULATE,
            .enabled=true,.amount=barrier==7?1.0f:0.0f};
        CHECK(henka_authoring_modifier_stack_evaluate(mesh,&op,1,&out,NULL)==HENKA_SUCCESS);
        CHECK(check_surface(out,4,5,2,4));
        CHECK(henka_authoring_mesh_get_edge(mesh,old)->face_count==2);
        CHECK(henka_authoring_mesh_get_edge(out,outer) && henka_authoring_mesh_get_edge(out,outer)->hard);
        for (size_t i=0;i<2;++i)
        {
            const henka_authoring_face* f=henka_authoring_mesh_get_face(out,ids[i]);
            CHECK(f && f->corner_count==3);
            size_t ends=0;
            for (size_t j=0;j<3;++j)
            {
                const uint32_t vertex=f->vertices[j];
                if (vertex==v[1] || vertex==v[3]) ++ends;
                if (!barrier)
                {
                    const henka_vec3 q=henka_authoring_mesh_get_vertex(out,vertex)->position;
                    CHECK(f->uvs[j].x==q.x && f->uvs[j].y==q.y && f->smooth && f->material_region==7);
                }
            }
            CHECK(ends==(barrier?1U:2U));
        }
        henka_authoring_mesh_destroy(out);
        /* At the old and new UV diagonal intersection the lifted corner
         * contributes 2/3 of 0.25, hence a maximum displacement of 1/6. */
        for (int pass=0;pass<2;++pass)
        {
            out=NULL;
            const henka_authoring_modifier curved={
                .type=HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY,.enabled=true,
                .amount=pass ? 0.167f : 0.166f};
            CHECK(henka_authoring_modifier_stack_evaluate(mesh,&curved,1,&out,NULL)==HENKA_SUCCESS);
            const bool flipped=barrier==0 || barrier==7 || (barrier==6 && pass);
            CHECK((henka_authoring_mesh_get_edge(out,old)==NULL)==flipped);
            CHECK(check_surface(out,4,5,2,4));
            CHECK(henka_authoring_mesh_get_edge(out,outer)->hard);
            CHECK(henka_authoring_mesh_get_edge(mesh,old)->face_count==2);
            henka_authoring_mesh_destroy(out);
        }
        henka_authoring_mesh_destroy(mesh);
    }
    return true;
}

/* Adjacent trapezoids share the vertical edge 1-2. Both better
 * diagonals start at 1, but end at different outer vertices. */
static bool test_retopology_fan(void)
{
    const henka_authoring_mesh_desc desc={6,9,4,3};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    const henka_vec3 p[]={{0,0,0},{2,0,0},{2,2,0},{0,1,0},{4,0,0},{4,1,0}};
    henka_authoring_vertex_id v[6];
    for (size_t i=0;i<6;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,p[i],(henka_vec2){p[i].x,p[i].y},0,&v[i])==HENKA_SUCCESS);
    const uint32_t loops[][3]={{v[0],v[1],v[2]},{v[0],v[2],v[3]},
        {v[4],v[2],v[1]},{v[4],v[5],v[2]}};
    henka_authoring_face_id ids[4];
    for (size_t i=0;i<4;++i)
        CHECK(henka_authoring_mesh_add_face(mesh,loops[i],3,(uint32_t)(i/2),true,&ids[i])==HENKA_SUCCESS);
    const uint32_t left=henka_authoring_mesh_get_face(mesh,ids[0])->edges[2];
    const uint32_t right=henka_authoring_mesh_get_face(mesh,ids[2])->edges[0];
    for (int curved=0;curved<2;++curved)
    {
        henka_authoring_mesh* out=NULL;
        const henka_authoring_modifier op={.enabled=true,.amount=curved?0.01f:0,
            .type=curved?HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY:HENKA_AUTHORING_MODIFIER_RETRIANGULATE};
        CHECK(henka_authoring_modifier_stack_evaluate(mesh,&op,1,&out,NULL)==HENKA_SUCCESS);
        CHECK(check_surface(out,6,9,4,6));
        CHECK(!henka_authoring_mesh_get_edge(out,left));
        CHECK(!henka_authoring_mesh_get_edge(out,right));
        CHECK(henka_authoring_mesh_get_edge(mesh,left) && henka_authoring_mesh_get_edge(mesh,right));
        henka_authoring_mesh_destroy(out);
        out=NULL;
        size_t flips=0;
        CHECK(henka_authoring_retopology_region_evaluate(mesh,&op,ids,3,&out,&flips)==HENKA_SUCCESS);
        CHECK(flips==1 && !henka_authoring_mesh_get_edge(out,left) && henka_authoring_mesh_get_edge(out,right));
        CHECK(check_surface(out,6,9,4,6));
        henka_authoring_mesh_destroy(out);
        out=NULL;
        const henka_authoring_face_id repeated[]={ids[2],ids[2]};
        CHECK(henka_authoring_retopology_region_evaluate(mesh,&op,repeated,2,&out,&flips)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(!out && !flips);
        const henka_authoring_face_id stale[]={ids[0],HENKA_AUTHORING_INVALID_ID};
        CHECK(henka_authoring_retopology_region_evaluate(mesh,&op,stale,2,&out,&flips)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(!out && !flips);
        CHECK(henka_authoring_retopology_region_evaluate(mesh,&op,ids+2,2,&out,&flips)==HENKA_SUCCESS);
        CHECK(flips==1 && henka_authoring_mesh_get_edge(out,left) && !henka_authoring_mesh_get_edge(out,right));
        henka_authoring_mesh_destroy(out);
    }
    const henka_authoring_modifier join={.enabled=true,.type=HENKA_AUTHORING_MODIFIER_RECOVER_QUADS,.amount=1.1f};
    henka_authoring_mesh* joined=NULL;
    size_t pairs=0;
    CHECK(henka_authoring_retopology_region_evaluate(mesh,&join,ids+1,2,&joined,&pairs)==HENKA_SUCCESS);
    CHECK(!pairs && check_surface(joined,6,9,4,6));
    henka_authoring_mesh_destroy(joined);
    CHECK(henka_authoring_retopology_region_evaluate(mesh,&join,ids,3,&joined,&pairs)==HENKA_ERROR_LIMIT);
    CHECK(!joined && !pairs);
    henka_authoring_mesh_destroy(mesh);
    const henka_authoring_mesh_desc wide={6,9,4,4};
    CHECK(henka_authoring_mesh_create(&wide,&mesh)==HENKA_SUCCESS);
    for (size_t i=0;i<6;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,p[i],(henka_vec2){p[i].x,p[i].y},0,&v[i])==HENKA_SUCCESS);
    for (size_t i=0;i<4;++i)
        CHECK(henka_authoring_mesh_add_face(mesh,loops[i],3,(uint32_t)(i/2),true,&ids[i])==HENKA_SUCCESS);
    const henka_authoring_face_id invalid[]={ids[0],ids[0],HENKA_AUTHORING_INVALID_ID};
    for (size_t i=0;i<2;++i)
    {
        CHECK(henka_authoring_retopology_region_evaluate(mesh,&join,invalid+i,2,&joined,&pairs)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(!joined && !pairs);
    }
    CHECK(henka_authoring_retopology_region_evaluate(mesh,&join,ids,3,&joined,&pairs)==HENKA_SUCCESS);
    CHECK(pairs==1 && check_surface(joined,6,8,3,6));
    CHECK(henka_authoring_mesh_get_edge(joined,right) && !henka_authoring_mesh_get_edge(joined,left));
    CHECK(check_surface(mesh,6,9,4,6));
    henka_authoring_mesh_destroy(joined);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

/* The opposite patches of this closed fan both propose the same pole
 * pair. The side patches have separate materials and must remain intact. */
static bool test_retopology_duplicate_diagonal(void)
{
    const henka_authoring_mesh_desc desc={6,12,8,3};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    const henka_vec3 p[]={{0,0,0},{2,0,0},{2,2,0},{0,1,0},{0,0,0.1f},{2,2,-0.1f}};
    henka_authoring_vertex_id v[6];
    for (size_t i=0;i<6;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,p[i],(henka_vec2){p[i].x,p[i].y},0,&v[i])==HENKA_SUCCESS);
    const uint32_t ring[]={v[0],v[2],v[4],v[5]};
    henka_authoring_face_id ids[8];
    for (size_t i=0;i<4;++i)
    {
        const uint32_t a=ring[i],b=ring[(i+1)%4];
        const uint32_t top[]={a,v[1],b},bottom[]={a,b,v[3]};
        CHECK(henka_authoring_mesh_add_face(mesh,top,3,(uint32_t)i,true,&ids[2*i])==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_add_face(mesh,bottom,3,(uint32_t)(i+i%2*4),true,&ids[2*i+1])==HENKA_SUCCESS);
    }
    const uint32_t first=henka_authoring_mesh_get_face(mesh,ids[0])->edges[2];
    const uint32_t other=henka_authoring_mesh_get_face(mesh,ids[4])->edges[2];
    const henka_authoring_modifier op={.enabled=true,.amount=0.2f,
        .type=HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY};
    for (int protect=0;protect<2;++protect)
    {
        if (protect) CHECK(henka_authoring_mesh_set_edge_seam(mesh,first,true)==HENKA_SUCCESS);
        henka_authoring_mesh* out=NULL;
        CHECK(henka_authoring_modifier_stack_evaluate(mesh,&op,1,&out,NULL)==HENKA_SUCCESS);
        CHECK(check_surface(out,6,12,8,0));
        CHECK((henka_authoring_mesh_get_edge(out,first)!=NULL)==(protect!=0));
        CHECK((henka_authoring_mesh_get_edge(out,other)!=NULL)==(protect==0));
        henka_authoring_mesh_destroy(out);
    }
    henka_authoring_mesh_destroy(mesh);
    return true;
}

/* Exercise the same native stack and regional evaluator as the visible
 * editor. Timings are observations, never a reason to skip geometry. */
static bool test_modeling_workload(unsigned levels)
{
    size_t faces=12;
    for (unsigned i=0;i<levels;++i) faces*=4;
    const size_t edges=faces*3/2,vertices=faces/2+2;
    const henka_authoring_mesh_desc desc={vertices,edges,faces,4};
    henka_authoring_mesh *source=NULL,*mesh=NULL,*out=NULL;
    CHECK(henka_authoring_mesh_create_box(&desc,2,2,2,&source)==HENKA_SUCCESS);
    const henka_authoring_modifier setup[]={
        {.enabled=true,.type=HENKA_AUTHORING_MODIFIER_SHEAR,.amount=0.25f},
        {.enabled=true,.type=HENKA_AUTHORING_MODIFIER_TRIANGULATE}};
    CHECK(henka_authoring_modifier_stack_evaluate(source,setup,2,&mesh,NULL)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(source);
    const henka_authoring_modifier refine={.enabled=true,.type=HENKA_AUTHORING_MODIFIER_LOOP};
    for (unsigned i=0;i<levels;++i)
    {
        CHECK(henka_authoring_modifier_stack_evaluate(mesh,&refine,1,&out,NULL)==HENKA_SUCCESS);
        henka_authoring_mesh_destroy(mesh);
        mesh=out;
        out=NULL;
    }
    CHECK(check_surface(mesh,vertices,edges,faces,0));
    henka_authoring_face_id* ids=henka_calloc(faces,sizeof(*ids));
    CHECK(ids!=NULL);
    for (size_t i=0;i<faces;++i)
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&ids[i])==HENKA_SUCCESS);
    const henka_authoring_modifier improve={.enabled=true,.type=HENKA_AUTHORING_MODIFIER_RETRIANGULATE};
    size_t flips=0;
    const clock_t begin=clock();
    CHECK(henka_authoring_retopology_region_evaluate(mesh,&improve,ids,faces,&out,&flips)==HENKA_SUCCESS);
    const clock_t evaluated=clock();
    CHECK(flips>0 && check_surface(out,vertices,edges,faces,0));
    henka_free(ids);
    henka_authoring_sculpt_dab dabs[8]={0};
    for (size_t i=0;i<8;++i)
        dabs[i]=(henka_authoring_sculpt_dab){HENKA_AUTHORING_SCULPT_GRAB,
            {-1.0f+0.25f*(float)i,-0.25f,1},0.45f,0.2f,{0,0,0.01f},false};
    henka_authoring_sculpt_report report={0};
    const clock_t start=clock();
    CHECK(henka_authoring_mesh_sculpt_stroke(out,dabs,8,&report)==HENKA_SUCCESS);
    const clock_t end=clock();
    CHECK(report.applied_dabs==8 && check_surface(out,vertices,edges,faces,0));
    if (levels) CHECK(report.changed_vertices>0);
    if (levels==5)
    {
        /* A single offline stroke may span multiple interactive frames. */
        henka_authoring_mesh* reference=NULL;
        CHECK(henka_authoring_mesh_clone(out,&reference)==HENKA_SUCCESS);
        henka_authoring_sculpt_dab path[64];
        for (size_t i=0;i<64;++i)
        {
            path[i]=dabs[i%8];
            path[i].direction.z=0.0001f;
        }
        henka_authoring_sculpt_report long_report={0};
        path[63].radius=NAN;
        CHECK(henka_authoring_mesh_sculpt_stroke(out,path,64,&long_report)==HENKA_ERROR_INVALID_ARGUMENT);
        CHECK(!long_report.applied_dabs && !long_report.changed_vertices);
        path[63].radius=dabs[7].radius;
        CHECK(henka_authoring_mesh_sculpt_stroke(out,path,64,&long_report)==HENKA_SUCCESS);
        CHECK(long_report.applied_dabs==64 && long_report.changed_vertices>0);
        for (size_t i=0;i<64;i+=8)
            CHECK(henka_authoring_mesh_sculpt_stroke(reference,path+i,8,NULL)==HENKA_SUCCESS);
        for (size_t i=0;i<vertices;++i)
        {
            henka_authoring_vertex_id id;
            CHECK(henka_authoring_mesh_get_vertex_id_at(reference,i,&id)==HENKA_SUCCESS);
            const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(out,id);
            const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(reference,id);
            CHECK(a && b && a->position.x==b->position.x &&
                a->position.y==b->position.y && a->position.z==b->position.z);
        }
        CHECK(check_surface(out,vertices,edges,faces,0));
        henka_authoring_mesh_destroy(reference);
    }
    CHECK(begin!=(clock_t)-1 && evaluated>=begin && start>=evaluated && end>=start);
    printf("HENKA_MODEL_SAMPLE faces=%zu vertices=%zu flips=%zu changed=%zu retopo_ms=%.3f sculpt_ms=%.3f\n",
        faces,vertices,flips,report.changed_vertices,1000.0*(double)(evaluated-begin)/CLOCKS_PER_SEC,
        1000.0*(double)(end-start)/CLOCKS_PER_SEC);
    henka_authoring_mesh_destroy(out);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

int main(void)
{
    return test_solidify_uv_density() && test_modeling_workload(0) && test_modeling_workload(4) && test_modeling_workload(5) &&
        test_retopology_duplicate_diagonal() && test_retopology_fan() && test_array_admission() && test_retriangulate() && test_refine_shared_seam() && test_duplicate() && test_weld() && test_polygon_twist() && test_deformation() &&
        test_triangle_modifiers() && test_subdivision() && test_solidify() && test_boolean() && test_recipe() && test_recipe_edits()?EXIT_SUCCESS:EXIT_FAILURE;
}
