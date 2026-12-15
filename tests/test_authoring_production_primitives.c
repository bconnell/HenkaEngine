#include <henka/authoring_modeling.h>
#include <henka/authoring_topology.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expression) do { if (!(expression)) { \
    fprintf(stderr,"Primitive regression at line %d: %s\n",__LINE__,#expression); \
    return false; } } while (0)

static bool check_mesh(const henka_authoring_mesh* mesh,size_t vertices,size_t edges,
    size_t faces,size_t boundaries,bool seams)
{
    CHECK(mesh && henka_authoring_mesh_validate(mesh));
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(mesh);
    CHECK(c.vertices==vertices && c.edges==edges && c.faces==faces);
    henka_authoring_topology_report report;
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    CHECK(henka_authoring_topology_analyze(mesh,&options,&report)==HENKA_SUCCESS);
    CHECK(report.connected_component_count==1U && report.boundary_edge_count==boundaries);
    CHECK(report.nonmanifold_edge_count==0U && report.inconsistent_winding_edge_count==0U);
    CHECK(report.degenerate_face_count==0U && report.duplicate_face_count==0U);
    CHECK(report.coincident_vertex_pair_count==0U && report.isolated_vertex_count==0U);
    if (seams) CHECK(report.uv_seam_edge_count>0U);
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        CHECK(face && (face->corner_count==3U || face->corner_count==4U));
        for (size_t j=0;j<face->corner_count;++j)
        {
            const henka_vec2 uv=face->uvs[j];
            CHECK(isfinite(uv.x) && isfinite(uv.y));
            CHECK(uv.x>=0 && uv.x<=1 && uv.y>=0 && uv.y<=1);
        }
    }
    return true;
}

static bool run(void)
{
    henka_authoring_mesh* mesh=NULL;
    henka_vec3 center,extents;
    const henka_authoring_mesh_desc desc={128U,256U,128U,4U};
    CHECK(henka_authoring_mesh_create_grid(&desc,4,2,4U,2U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,15U,22U,8U,12U,false));
    CHECK(henka_authoring_mesh_get_bounds(mesh,&center,&extents)==HENKA_SUCCESS);
    CHECK(fabsf(center.x)<0.0001f && fabsf(center.z)<0.0001f);
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_authoring_mesh_create_tube(&desc,2,1,4,8U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,32U,64U,32U,0U,true));
    henka_authoring_topology_report report;
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    CHECK(henka_authoring_topology_analyze(mesh,&options,&report)==HENKA_SUCCESS);
    CHECK(report.hard_edge_count==32U);
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_authoring_mesh_create_torus(&desc,2,0.5f,8U,8U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,64U,128U,64U,0U,true));
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_authoring_mesh_create_capsule(&desc,0.5f,2,8U,3U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,50U,104U,56U,0U,true));
    CHECK(henka_authoring_mesh_get_bounds(mesh,&center,&extents)==HENKA_SUCCESS);
    CHECK(fabsf(center.y)<0.0001f && fabsf(extents.y-1.5f)<0.0001f);
    henka_authoring_mesh_destroy(mesh);
    mesh=NULL;
    CHECK(henka_authoring_mesh_create_grid(&desc,1,1,SIZE_MAX,2U,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    CHECK(henka_authoring_mesh_create_tube(&desc,1,2,1,8U,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    CHECK(henka_authoring_mesh_create_torus(&desc,1,0.25f,64U,64U,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    CHECK(henka_authoring_mesh_create_capsule(&desc,1,1,8U,1U,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    return true;
}

int main(void)
{
    return run()?EXIT_SUCCESS:EXIT_FAILURE;
}
