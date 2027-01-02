#include <henka/authoring_curbside.h>
#include <henka/memory.h>
#include <henka/physics.h>
#include <string.h>
#include "../engine/src/core/memory_internal.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "curbside line %d: %s\n", __LINE__, #x); return false; } } while (0)

static const henka_authoring_curbside_desc section={8.0f,3.5f,0.20f,1.5f,0.15f,0.25f,0.03f};

static double volume_term(henka_vec3 a,henka_vec3 b,henka_vec3 c)
{
    return (double)a.x*((double)b.y*c.z-(double)b.z*c.y)+
           (double)a.y*((double)b.z*c.x-(double)b.x*c.z)+
           (double)a.z*((double)b.x*c.y-(double)b.y*c.x);
}

static bool check_geometry(const henka_authoring_mesh* mesh,const henka_authoring_curbside_desc* d)
{
    const henka_authoring_mesh_counts count=henka_authoring_mesh_get_counts(mesh);
    CHECK(count.vertices==18U && count.edges==33U && count.faces==17U);
    CHECK(henka_authoring_mesh_validate(mesh));
    henka_vec3 center,extent;
    CHECK(henka_authoring_mesh_get_bounds(mesh,&center,&extent)==HENKA_SUCCESS);
    CHECK(fabs((double)center.x-extent.x+d->road_width)<1e-5);
    CHECK(fabs((double)center.x+extent.x-d->curb_width-d->sidewalk_width)<1e-5);
    CHECK(fabs((double)center.y-extent.y+d->foundation_depth)<1e-5);
    CHECK(fabs((double)center.y+extent.y-(d->curb_height+fmaxf(d->sidewalk_rise,0.0f)))<1e-5);
    CHECK(fabs((double)center.z)<1e-5 && fabs((double)extent.z*2.0-d->length)<1e-5);
    double volume6=0.0;
    unsigned int regions[4]={0};
    unsigned int caps=0U,upward_walk=0U,curb_face=0U;
    unsigned int seam_count=0U;
    for (size_t i=0U;i<count.edges;++i)
    {
        henka_authoring_edge_id id;
        CHECK(henka_authoring_mesh_get_edge_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,id);
        CHECK(e && e->face_count==2U && e->faces[0]!=e->faces[1]);
        if(e->seam)++seam_count;
    }
    CHECK(seam_count>0U);
    for (size_t i=0U;i<count.faces;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        CHECK(f && f->material_region<4U && !f->smooth && (f->corner_count==3U||f->corner_count==4U));
        ++regions[f->material_region];
        henka_vec3 n;
        CHECK(henka_authoring_mesh_get_face_normal(mesh,id,&n)==HENKA_SUCCESS);
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,f->vertices[0])->position;
        if(fabsf(n.z)>0.999f){ CHECK(a.z*n.z>0.0f); ++caps; }
        if(f->material_region==HENKA_CURBSIDE_REGION_SIDEWALK && n.y>0.99f){
            ++upward_walk; CHECK(fabsf(n.x+d->sidewalk_rise/hypotf(d->sidewalk_width,d->sidewalk_rise))<1e-5f); }
        if(f->material_region==HENKA_CURBSIDE_REGION_CURB && n.x<-.999f){
            ++curb_face; CHECK(a.x==0.0f); }
        for(size_t j=0U;j<f->corner_count;++j){CHECK(isfinite(f->uvs[j].x)&&isfinite(f->uvs[j].y));}
        for(size_t j=1U;j+1U<f->corner_count;++j)
        {
            const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
            const henka_vec3 c=henka_authoring_mesh_get_vertex(mesh,f->vertices[j+1U])->position;
            const henka_vec3 u=henka_vec3_subtract(b,a),v=henka_vec3_subtract(c,a);
            CHECK(henka_vec3_dot(henka_vec3_cross(u,v),n)>0.0f);
            volume6+=volume_term(a,b,c);
        }
    }
    CHECK(caps==8U && upward_walk==1U && curb_face==1U);
    for(size_t i=0U;i<4U;++i)CHECK(regions[i]>0U);
    const double expected=d->length*((double)d->road_width*d->foundation_depth+
        (double)d->curb_width*(d->foundation_depth+d->curb_height)+
        (double)d->sidewalk_width*(d->foundation_depth+d->curb_height+d->sidewalk_rise/2.0));
    CHECK(fabs(volume6/6.0-expected)<1e-5*expected);
    henka_authoring_render_vertex vertices[66];uint32_t indices[96];
    henka_authoring_render_data render={0};render.vertices=vertices;render.vertex_capacity=66;
    render.indices=indices;render.index_capacity=96;
    CHECK(henka_authoring_mesh_evaluate(mesh,&render)==HENKA_SUCCESS);
    CHECK(render.vertex_count==66U && render.index_count==96U);
    for(size_t i=0U;i<96U;++i)CHECK(indices[i]<66U);
    for(size_t i=0U;i<66U;++i)CHECK(fabsf(henka_vec3_length(vertices[i].normal)-1.0f)<1e-4f);
    return true;
}

static bool test_geometry(void)
{
    const henka_authoring_mesh_desc capacity=henka_authoring_curbside_requirements();
    CHECK(capacity.max_vertices==18U && capacity.max_edges==33U && capacity.max_faces==17U && capacity.max_face_corners==4U);
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&section,&mesh)==HENKA_SUCCESS);
    CHECK(check_geometry(mesh,&section));
    henka_vec3 a,b;
    CHECK(henka_authoring_curbside_connectors(&section,&a,&b)==HENKA_SUCCESS);
    CHECK(a.x==0.0f && a.y==0.0f && a.z==-4.0f && b.x==0.0f && b.y==0.0f && b.z==4.0f);
    /* Independently created matching modules align all nine end-ring
     * vertices when the next start connector is moved onto this end. */
    henka_authoring_mesh* adjacent=NULL;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&section,&adjacent)==HENKA_SUCCESS);
    const henka_vec3 translate=henka_vec3_subtract(b,a);
    for(size_t i=0U;i<9U;++i)
    {
        henka_authoring_vertex_id near_id,far_id;
        CHECK(henka_authoring_mesh_get_vertex_id_at(adjacent,i,&near_id)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_vertex_id_at(mesh,9U+i,&far_id)==HENKA_SUCCESS);
        const henka_vec3 near=henka_vec3_add(henka_authoring_mesh_get_vertex(adjacent,near_id)->position,translate);
        const henka_vec3 far=henka_authoring_mesh_get_vertex(mesh,far_id)->position;
        CHECK(near.x==far.x && near.y==far.y && near.z==far.z);
    }
    henka_authoring_mesh_destroy(adjacent);henka_authoring_mesh_destroy(mesh);
    henka_authoring_curbside_desc inverse=section;inverse.sidewalk_rise=-0.04f;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&inverse,&mesh)==HENKA_SUCCESS);
    CHECK(check_geometry(mesh,&inverse));henka_authoring_mesh_destroy(mesh);
    return true;
}

static bool test_persistence_and_collision(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    henka_authoring_mesh_desc capacity=henka_authoring_curbside_requirements();
    capacity.max_vertices+=2U;capacity.max_edges+=4U;capacity.max_faces+=2U;
    henka_authoring_mesh *mesh=NULL,*loaded=NULL;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&section,&mesh)==HENKA_SUCCESS);
    const henka_authoring_mesh_desc retained=henka_authoring_mesh_get_desc(mesh);
    CHECK(retained.max_vertices==capacity.max_vertices && retained.max_edges==capacity.max_edges && retained.max_faces==capacity.max_faces);
    henka_authoring_material_slot_id slot;
    CHECK(henka_authoring_mesh_add_material_slot(mesh,"materials/curbside_fixture.hmat",&slot)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_region_material_slot(mesh,HENKA_CURBSIDE_REGION_CURB,slot)==HENKA_SUCCESS);
    const char* path="henka_native_curbside_regression.hams";
    CHECK(henka_authoring_mesh_save_file_new(mesh,path)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_load_file_new(path,&loaded)==HENKA_SUCCESS);
    bool matched=false;
    CHECK(henka_authoring_mesh_matches_file(loaded,path,&matched)==HENKA_SUCCESS && matched);
    CHECK(remove(path)==0);
    CHECK(check_geometry(loaded,&section));
    henka_authoring_material_slot_id loaded_slot;
    CHECK(henka_authoring_mesh_get_region_material_slot(loaded,HENKA_CURBSIDE_REGION_CURB,&loaded_slot)==HENKA_SUCCESS && loaded_slot==slot);
    const char* material_path=NULL;
    CHECK(henka_authoring_mesh_get_material_slot_path(loaded,loaded_slot,&material_path)==HENKA_SUCCESS &&
        material_path && strcmp(material_path,"materials/curbside_fixture.hmat")==0);
    henka_authoring_render_vertex rendered[66];uint32_t rendered_indices[96];
    henka_authoring_render_section groups[2];
    henka_authoring_render_data draw={0};draw.vertices=rendered;draw.vertex_capacity=66U;
    draw.indices=rendered_indices;draw.index_capacity=96U;draw.sections=groups;draw.section_capacity=2U;
    CHECK(henka_authoring_mesh_evaluate(loaded,&draw)==HENKA_SUCCESS && draw.section_count==2U);
    CHECK(groups[0].material_slot_id==HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID && groups[0].first_index==0U && groups[0].index_count==66U);
    CHECK(groups[1].material_slot_id==slot && groups[1].first_index==66U && groups[1].index_count==30U);
    henka_authoring_triangle_geometry triangles={0};
    CHECK(henka_authoring_mesh_export_triangle_geometry(loaded,&triangles)==HENKA_SUCCESS);
    CHECK(triangles.vertex_count==18U && triangles.index_count==96U);
    henka_physics_world* world=NULL;
    CHECK(henka_physics_world_create(&world)==HENKA_SUCCESS);
    henka_physics_body_desc body={0};body.type=HENKA_PHYSICS_BODY_STATIC;
    body.transform=henka_transform_identity();body.mass=1.0f;body.material=henka_physics_material_default();
    body.collider=henka_physics_collider_triangle_mesh(triangles.positions,triangles.vertex_count,triangles.indices,triangles.index_count);
    henka_physics_body_id id;
    CHECK(henka_physics_body_create(world,&body,&id)==HENKA_SUCCESS);
    henka_authoring_triangle_geometry_destroy(&triangles);
    henka_physics_raycast_hit hit;
    CHECK(henka_physics_world_raycast(world,(henka_ray){{-1,2,0},{0,-1,0}},4,HENKA_PHYSICS_ALL_LAYERS,&hit)==HENKA_SUCCESS &&
        hit.hit && hit.body==id && fabsf(hit.point.y)<1e-5f && hit.normal.y>.99f);
    CHECK(henka_physics_world_raycast(world,(henka_ray){{0.1f,2,0},{0,-1,0}},4,HENKA_PHYSICS_ALL_LAYERS,&hit)==HENKA_SUCCESS &&
        hit.hit && fabsf(hit.point.y-section.curb_height)<1e-5f);
    CHECK(henka_physics_world_raycast(world,(henka_ray){{0.95f,2,0},{0,-1,0}},4,HENKA_PHYSICS_ALL_LAYERS,&hit)==HENKA_SUCCESS &&
        hit.hit && fabsf(hit.point.y-(section.curb_height+section.sidewalk_rise*0.5f))<1e-5f);
    CHECK(henka_physics_world_raycast(world,(henka_ray){{-0.5f,0.075f,0},{1,0,0}},1,HENKA_PHYSICS_ALL_LAYERS,&hit)==HENKA_SUCCESS &&
        hit.hit && fabsf(hit.point.x)<1e-5f && hit.normal.x<-.99f);
    henka_physics_world_destroy(world);
    henka_authoring_mesh_destroy(loaded);henka_authoring_mesh_destroy(mesh);
    CHECK(henka_memory_get_allocation_count()==baseline);
    puts("Curbside exact HAMS roundtrip, region assignment and native static triangle collider raycasts PASS");
    return true;
}

static bool test_failures(void)
{
    const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_mesh_desc capacity=henka_authoring_curbside_requirements();
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_mesh_desc small=capacity;--small.max_edges;
    CHECK(henka_authoring_mesh_create_curbside(&small,&section,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    henka_authoring_curbside_desc invalid=section;invalid.length=NAN;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&invalid,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    invalid=section;invalid.curb_width=FLT_MAX;invalid.sidewalk_width=1.0f;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&invalid,&mesh)==HENKA_ERROR_NUMERIC_RANGE && !mesh);
    invalid=section;invalid.sidewalk_rise=-section.curb_height;
    CHECK(henka_authoring_mesh_create_curbside(&capacity,&invalid,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    size_t failures=0U;
    for(size_t i=0U;i<256U;++i)
    {
        henka_memory_test_fail_after(i);
        const henka_result r=henka_authoring_mesh_create_curbside(&capacity,&section,&mesh);
        henka_memory_test_disable_failures();
        if(r==HENKA_SUCCESS){CHECK(mesh);henka_authoring_mesh_destroy(mesh);mesh=NULL;break;}
        CHECK(!mesh && henka_memory_get_allocation_count()==baseline); ++failures;
    }
    CHECK(failures>0U && failures<256U);
    CHECK(henka_memory_get_allocation_count()==baseline);
    printf("Curbside transactional allocation failures=%zu\n",failures);
    return true;
}

int main(void)
{
    if(!test_geometry()||!test_persistence_and_collision()||!test_failures()) return EXIT_FAILURE;
    puts("Native curbside module topology, volume, render, connectors and ownership PASS");return EXIT_SUCCESS;
}
