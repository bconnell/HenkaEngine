#include <henka/authoring_architecture.h>
#include <henka/authoring_topology.h>
#include <henka/memory.h>
#include <henka/physics.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../engine/src/core/memory_internal.h"

#define CHECK(v) do { if (!(v)) { fprintf(stderr,"wall regression %d: %s\n",__LINE__,#v); return false; } } while (0)

static bool close_float(float a,float b)
{
    return fabsf(a-b) < 1e-5f;
}

static bool ray_hits(const henka_physics_world* world,float x,float y,bool expect)
{
    henka_physics_raycast_hit hit={0};
    const henka_ray ray={{x,y,1.0f},{0,0,-1.0f}};
    CHECK(henka_physics_world_raycast(world,ray,2.0f,UINT32_MAX,&hit)==HENKA_SUCCESS);
    CHECK(hit.hit==expect);
    if (expect) CHECK(close_float(hit.point.z,0.09f));
    return true;
}

static bool test_wall(const henka_authoring_wall_desc* spec,size_t expected_v,size_t expected_f)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_authoring_mesh_desc required;
    CHECK(henka_authoring_wall_requirements(spec,&required)==HENKA_SUCCESS);
    CHECK(required.max_vertices==expected_v && required.max_faces==expected_f &&
        required.max_edges==expected_f*2U && required.max_face_corners==4U);
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create_wall(&required,spec,&mesh)==HENKA_SUCCESS);
    CHECK(mesh!=NULL && henka_authoring_mesh_validate(mesh));
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    henka_authoring_topology_report report;
    CHECK(henka_authoring_topology_analyze(mesh,&options,&report)==HENKA_SUCCESS);
    CHECK(report.connected_component_count==1U && report.boundary_edge_count==0U &&
        report.nonmanifold_edge_count==0U && report.inconsistent_winding_edge_count==0U &&
        report.degenerate_face_count==0U && report.duplicate_face_count==0U &&
        report.coincident_vertex_pair_count==0U && report.isolated_vertex_count==0U &&
        report.quad_count==expected_f);
    CHECK(report.vertex_count==expected_v && report.edge_count==expected_f*2U);
    const int euler=(int)report.vertex_count-(int)report.edge_count+(int)report.face_count;
    CHECK(euler==(spec->opening==HENKA_AUTHORING_WALL_WINDOW?0:2));
    size_t regions[4]={0};
    double area_xy=0.0;
    float min_x=FLT_MAX,min_y=FLT_MAX,min_z=FLT_MAX;
    float max_x=-FLT_MAX,max_y=-FLT_MAX,max_z=-FLT_MAX;
    for(size_t i=0;i<expected_v;++i)
    {
        henka_authoring_vertex_id id;
        CHECK(henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,id)->position;
        min_x=fminf(min_x,p.x);min_y=fminf(min_y,p.y);min_z=fminf(min_z,p.z);
        max_x=fmaxf(max_x,p.x);max_y=fmaxf(max_y,p.y);max_z=fmaxf(max_z,p.z);
    }
    CHECK(min_x==0.0f && max_x==spec->length && min_y==0.0f && max_y==spec->height);
    CHECK(close_float(min_z,-spec->thickness*.5f) && close_float(max_z,spec->thickness*.5f));
    for(size_t i=0;i<expected_f;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        CHECK(f->corner_count==4U && f->material_region<4U && !f->smooth);
        ++regions[f->material_region];
        double uv_area=0.0;
        for(size_t j=0;j<4U;++j)
        {
            size_t k=(j+1U)%4U;
            const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
            const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,f->vertices[k])->position;
            const henka_vec2 u=f->uvs[j],v=f->uvs[k];
            const float xyz=henka_vec3_length(henka_vec3_subtract(a,b));
            CHECK(close_float(xyz,hypotf(u.x-v.x,u.y-v.y)));
            uv_area+=(double)u.x*v.y-(double)u.y*v.x;
            if(f->material_region==HENKA_AUTHORING_WALL_REGION_FRONT)
                area_xy+=((double)a.x*b.y-(double)a.y*b.x)*0.5;
        }
        CHECK(uv_area>0.0);
    }
    CHECK(regions[HENKA_AUTHORING_WALL_REGION_FRONT]==regions[HENKA_AUTHORING_WALL_REGION_BACK]);
    const size_t reveal_count=spec->opening==HENKA_AUTHORING_WALL_SOLID?0U:
        spec->opening==HENKA_AUTHORING_WALL_DOORWAY?3U:4U;
    CHECK(regions[HENKA_AUTHORING_WALL_REGION_REVEAL]==reveal_count);
    const double opening_area=(double)spec->opening_width*spec->opening_height;
    CHECK(fabs(area_xy-((double)spec->length*spec->height-opening_area))<1e-5);

    /* Evaluate the true native source into the exact triangle-collider API.
     * Rays crossing an opening must miss; adjacent material must hit. */
    henka_authoring_triangle_geometry triangles={0};
    CHECK(henka_authoring_mesh_export_triangle_geometry(mesh,&triangles)==HENKA_SUCCESS);
    CHECK(triangles.vertex_count==expected_v && triangles.index_count==expected_f*6U);
    double volume_six=0.0;
    for(uint32_t i=0U;i<triangles.index_count;i+=3U)
    {
        const henka_vec3 a=triangles.positions[triangles.indices[i]];
        const henka_vec3 b=triangles.positions[triangles.indices[i+1U]];
        const henka_vec3 c=triangles.positions[triangles.indices[i+2U]];
        volume_six+=(double)a.x*((double)b.y*c.z-(double)b.z*c.y)+
            (double)a.y*((double)b.z*c.x-(double)b.x*c.z)+
            (double)a.z*((double)b.x*c.y-(double)b.y*c.x);
    }
    CHECK(fabs(volume_six/6.0-area_xy*spec->thickness)<1e-5);
    henka_physics_world* world=NULL;
    CHECK(henka_physics_world_create(&world)==HENKA_SUCCESS);
    henka_physics_body_desc desc={0};
    desc.type=HENKA_PHYSICS_BODY_STATIC;
    desc.transform=henka_transform_identity();
    desc.mass=1.0f;
    desc.material=henka_physics_material_default();
    desc.collider=henka_physics_collider_triangle_mesh(triangles.positions,
        triangles.vertex_count,triangles.indices,triangles.index_count);
    henka_physics_body_id body;
    CHECK(henka_physics_body_create(world,&desc,&body)==HENKA_SUCCESS);
    henka_authoring_triangle_geometry_destroy(&triangles);
    CHECK(ray_hits(world,0.25f,1.5f,true));
    CHECK(ray_hits(world,2.75f,1.5f,true));
    CHECK(ray_hits(world,1.5f,2.5f,true));
    CHECK(ray_hits(world,1.5f,1.5f,spec->opening==HENKA_AUTHORING_WALL_SOLID));
    CHECK(ray_hits(world,1.5f,0.25f,spec->opening!=HENKA_AUTHORING_WALL_DOORWAY));
    /* Window sill/header and doorway lintel are solid; no box visual proxy
     * may fill the open passage. */
    if(spec->opening!=HENKA_AUTHORING_WALL_SOLID)
    {
        const float x=spec->opening_left+spec->opening_width*.5f;
        CHECK(ray_hits(world,x,spec->opening_bottom+spec->opening_height*.5f,false));
        CHECK(ray_hits(world,x,spec->opening_bottom+spec->opening_height+.1f,true));
    }
    henka_physics_world_destroy(world);

    const char* path="architecture-wall-test.hams";
    CHECK(henka_authoring_mesh_save_file_new(mesh,path)==HENKA_SUCCESS);
    henka_authoring_mesh* reopened=NULL;
    CHECK(henka_authoring_mesh_load_file_new(path,&reopened)==HENKA_SUCCESS);
    CHECK(remove(path)==0);
    CHECK(henka_authoring_mesh_validate(reopened));
    for(size_t i=0;i<expected_f;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,id);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(reopened,id);
        CHECK(b!=NULL && a->corner_count==b->corner_count && a->material_region==b->material_region);
        CHECK(memcmp(a->uvs,b->uvs,a->corner_count*sizeof(*a->uvs))==0);
        CHECK(memcmp(a->vertices,b->vertices,a->corner_count*sizeof(*a->vertices))==0);
    }
    henka_authoring_mesh_destroy(reopened);
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count()==baseline);
    printf("wall opening %d: V=%zu E=%zu F=%zu Euler=%d area=%.6f volume=%.6f collision opening PASS\n",
        (int)spec->opening,expected_v,expected_f*2U,expected_f,euler,area_xy,volume_six/6.0);
    return true;
}

static bool test_invalid_and_rollback(const henka_authoring_wall_desc* window)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_authoring_mesh_desc capacity;
    CHECK(henka_authoring_wall_requirements(window,&capacity)==HENKA_SUCCESS);
    const henka_authoring_wall_desc invalid[]={
        {3,2.7f,0,HENKA_AUTHORING_WALL_SOLID,0,0,0,0},
        {3,2.7f,.18f,HENKA_AUTHORING_WALL_WINDOW,0,1.2f,.9f,1.2f},
        {3,2.7f,.18f,HENKA_AUTHORING_WALL_WINDOW,.9f,2.1f,.9f,1.2f},
        {3,2.7f,.18f,HENKA_AUTHORING_WALL_DOORWAY,.9f,1.2f,.2f,1.2f},
        {3,2.7f,.18f,HENKA_AUTHORING_WALL_WINDOW,.9f,1.2f,0,1.2f},
        {3,2.7f,.18f,HENKA_AUTHORING_WALL_SOLID,1,0,0,0},
        {NAN,2.7f,.18f,HENKA_AUTHORING_WALL_SOLID,0,0,0,0},
        {FLT_MAX,FLT_MAX,FLT_MAX,HENKA_AUTHORING_WALL_SOLID,0,0,0,0},
        {3,2.7f,.18f,HENKA_AUTHORING_WALL_WINDOW,.9f,FLT_MIN,.9f,1.2f}
    };
    for(size_t i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i)
    {
        henka_authoring_mesh_desc req={1U,2U,3U,4U};
        henka_authoring_mesh* mesh=NULL;
        CHECK(henka_authoring_wall_requirements(&invalid[i],&req)!=HENKA_SUCCESS);
        CHECK(req.max_vertices==0U && req.max_edges==0U && req.max_faces==0U && req.max_face_corners==0U);
        CHECK(henka_authoring_mesh_create_wall(&capacity,&invalid[i],&mesh)!=HENKA_SUCCESS && mesh==NULL);
        CHECK(henka_memory_get_allocation_count()==baseline);
    }
    henka_authoring_mesh_desc tight=capacity;
    --tight.max_edges;
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create_wall(&tight,window,&mesh)==HENKA_ERROR_LIMIT && mesh==NULL);
    /* Fail every allocation until the actual full constructor succeeds. */
    size_t failure=0U;
    bool success=false;
    for(;failure<1024U;++failure)
    {
        henka_memory_test_fail_after(failure);
        const henka_result r=henka_authoring_mesh_create_wall(&capacity,window,&mesh);
        henka_memory_test_disable_failures();
        if(r==HENKA_SUCCESS)
        {
            CHECK(mesh!=NULL);
            henka_authoring_mesh_destroy(mesh);
            mesh=NULL;
            success=true;
            break;
        }
        CHECK(r==HENKA_ERROR_OUT_OF_MEMORY && mesh==NULL);
        CHECK(henka_memory_get_allocation_count()==baseline);
    }
    CHECK(success && failure>0U && henka_memory_get_allocation_count()==baseline);
    printf("rejected %zu allocation checkpoints with zero leaked owner\n",failure);
    return true;
}

int main(void)
{
    const henka_authoring_wall_desc solid={3,2.7f,.18f,HENKA_AUTHORING_WALL_SOLID,0,0,0,0};
    const henka_authoring_wall_desc door={3,2.7f,.18f,HENKA_AUTHORING_WALL_DOORWAY,1.05f,.9f,0,2.1f};
    const henka_authoring_wall_desc window={3,2.7f,.18f,HENKA_AUTHORING_WALL_WINDOW,.9f,1.2f,.9f,1.2f};
    return test_wall(&solid,8,6)&&test_wall(&door,24,22)&&test_wall(&window,32,32)&&
        test_invalid_and_rollback(&window)?EXIT_SUCCESS:EXIT_FAILURE;
}
