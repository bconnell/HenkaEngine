#include <henka/authoring_modeling.h>
#include <henka/authoring_modifiers.h>
#include <henka/authoring_topology.h>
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

int main(void)
{
    return test_duplicate() && test_weld() && test_deformation()?EXIT_SUCCESS:EXIT_FAILURE;
}
