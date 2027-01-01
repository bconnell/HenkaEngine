#include <henka/authoring_simplify.h>
#include <henka/authoring_topology.h>
#include <henka/authoring_modeling.h>
#include <henka/authoring_modifiers.h>
#include "../engine/src/core/memory_internal.h"
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c) do { if (!(c)) { fprintf(stderr,"simplification line %d: %s\n",__LINE__,#c); goto done; } } while (0)

static bool grid(henka_authoring_mesh** out,henka_authoring_vertex_id ids[49])
{
    if (henka_authoring_mesh_create(&(henka_authoring_mesh_desc){64,180,100,4},out)!=HENKA_SUCCESS) return false;
    for (size_t y=0;y<7;++y) for (size_t x=0;x<7;++x)
        if (henka_authoring_mesh_add_vertex(*out,(henka_vec3){(float)x,(float)y,0},(henka_vec2){(float)x/6,(float)y/6},3,&ids[y*7+x])!=HENKA_SUCCESS) return false;
    for (size_t y=0;y<6;++y) for (size_t x=0;x<6;++x)
    {
        const size_t i=y*7+x;
        const henka_authoring_vertex_id t[2][3]={{ids[i],ids[i+1],ids[i+8]},{ids[i],ids[i+8],ids[i+7]}};
        for (size_t j=0;j<2;++j) { henka_authoring_face_id f; if (henka_authoring_mesh_add_face(*out,t[j],3,3,true,&f)!=HENKA_SUCCESS) return false; }
    }
    return true;
}
static bool test_grid(void)
{
    henka_authoring_mesh *src=NULL,*out=NULL,*repeat=NULL;henka_authoring_vertex_id ids[49];
    henka_authoring_simplify_report r={0},s={0};henka_authoring_topology_report t={0};
    henka_authoring_simplify_options options={56,2.0,0.34,0.99};
    const henka_authoring_topology_options topo=henka_authoring_topology_options_default();
    henka_authoring_triangle_geometry g={0};bool passed=false;
    CHECK(grid(&src,ids));
    CHECK(henka_authoring_mesh_simplify(src,&options,&out,&r)==HENKA_SUCCESS);
    CHECK(r.target_reached && r.source_triangles==72 && r.result_triangles==56 && r.collapsed_edges==8 && r.passes>0);
    CHECK(r.maximum_position_displacement<=options.max_position_displacement && r.maximum_uv_displacement<=options.max_uv_displacement);
    CHECK(henka_authoring_mesh_get_counts(src).vertices==49 && henka_authoring_mesh_get_counts(src).faces==72);
    CHECK(henka_authoring_mesh_validate(out) && henka_authoring_mesh_get_counts(out).vertices==41);
    CHECK(henka_authoring_topology_analyze(out,&topo,&t)==HENKA_SUCCESS && t.boundary_edge_count==24 && t.nonmanifold_edge_count==0 && t.inconsistent_winding_edge_count==0 && t.degenerate_face_count==0 && t.duplicate_face_count==0);
    for(size_t y=0;y<7;++y)for(size_t x=0;x<7;++x)if(x==0||x==6||y==0||y==6)
    {const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(out,ids[y*7+x]);CHECK(v && v->position.x==(float)x && v->position.y==(float)y);}
    CHECK(henka_authoring_mesh_export_triangle_geometry(out,&g)==HENKA_SUCCESS && g.index_count==56*3);
    CHECK(henka_authoring_mesh_simplify(src,&options,&repeat,&s)==HENKA_SUCCESS);
    CHECK(r.result_triangles==s.result_triangles && r.collapsed_edges==s.collapsed_edges && r.passes==s.passes);
    for(size_t i=0;i<49;++i)CHECK((henka_authoring_mesh_get_vertex(out,ids[i])!=NULL)==(henka_authoring_mesh_get_vertex(repeat,ids[i])!=NULL));
    for(size_t i=0;i<100;++i){henka_authoring_face_id a,b;henka_result ra=henka_authoring_mesh_get_face_id_at(out,i,&a),rb=henka_authoring_mesh_get_face_id_at(repeat,i,&b);CHECK(ra==rb);if(ra==HENKA_SUCCESS){CHECK(a==b);const henka_authoring_face *fa=henka_authoring_mesh_get_face(out,a),*fb=henka_authoring_mesh_get_face(repeat,b);CHECK(memcmp(fa->vertices,fb->vertices,3*sizeof(*fa->vertices))==0 && memcmp(fa->uvs,fb->uvs,3*sizeof(*fa->uvs))==0);}}
    passed=true;
done:
    henka_authoring_triangle_geometry_destroy(&g);henka_authoring_mesh_destroy(repeat);henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(src);return passed;
}
static bool test_constraints(void)
{
    henka_authoring_mesh *src=NULL,*out=NULL;henka_authoring_vertex_id ids[49];henka_authoring_simplify_report r={0};
    henka_authoring_simplify_options options={12,0,0,0.99};bool passed=false;henka_authoring_edge_id seam=0;
    CHECK(grid(&src,ids));CHECK(henka_authoring_mesh_simplify(src,&options,&out,&r)==HENKA_SUCCESS && !r.target_reached && r.result_triangles==72 && r.collapsed_edges==0);
    henka_authoring_mesh_destroy(out);out=NULL;
    for(size_t i=0;i<180;++i){henka_authoring_edge_id id;if(henka_authoring_mesh_get_edge_id_at(src,i,&id)==HENKA_SUCCESS){const henka_authoring_edge* e=henka_authoring_mesh_get_edge(src,id);if((e->vertices[0]==ids[16]&&e->vertices[1]==ids[17])||(e->vertices[0]==ids[17]&&e->vertices[1]==ids[16])){seam=id;break;}}}
    CHECK(seam!=0 && henka_authoring_mesh_set_edge_seam(src,seam,true)==HENKA_SUCCESS);
    options=(henka_authoring_simplify_options){48,2,0.5,0.99};CHECK(henka_authoring_mesh_simplify(src,&options,&out,&r)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_get_vertex(out,ids[16]) && henka_authoring_mesh_get_vertex(out,ids[17]) && henka_authoring_mesh_edge_is_seam(out,seam));
    henka_authoring_mesh_destroy(out);out=NULL;
    options.max_position_displacement=NAN;CHECK(henka_authoring_mesh_simplify(src,&options,&out,&r)==HENKA_ERROR_INVALID_ARGUMENT && out==NULL);
    passed=true;
done:henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(src);return passed;
}
static bool test_curved_roundtrip(void)
{
    const henka_authoring_mesh_desc desc={512,1800,1200,4};
    henka_authoring_mesh *src=NULL,*out=NULL,*reopened=NULL;
    henka_authoring_face_id polygons[1200];size_t n=0;bool saved=false,passed=false;
    henka_authoring_simplify_report report={0};henka_authoring_triangle_geometry geo={0};
    henka_authoring_topology_report topology={0};const henka_authoring_topology_options topo=henka_authoring_topology_options_default();
    const char* path="henka_simplified_sphere_roundtrip.hams";
    CHECK(henka_authoring_mesh_create_uv_sphere(&desc,1,24,12,&src)==HENKA_SUCCESS);
    for(size_t i=0;i<desc.max_faces;++i){henka_authoring_face_id id;if(henka_authoring_mesh_get_face_id_at(src,i,&id)==HENKA_SUCCESS&&henka_authoring_mesh_get_face(src,id)->corner_count>3U)polygons[n++]=id;}
    CHECK(n>0 && henka_authoring_mesh_triangulate_faces(src,polygons,n,NULL)==HENKA_SUCCESS);
    const size_t count=henka_authoring_mesh_get_counts(src).faces;
    const henka_authoring_simplify_options options={count*3U/4U,0.45,0.15,0.85};
    CHECK(henka_authoring_mesh_simplify(src,&options,&out,&report)==HENKA_SUCCESS);
    CHECK(report.result_triangles<count && report.collapsed_edges>0 && henka_authoring_mesh_get_counts(src).faces==count);
    CHECK(henka_authoring_topology_analyze(out,&topo,&topology)==HENKA_SUCCESS && topology.boundary_edge_count==0 && topology.nonmanifold_edge_count==0 && topology.inconsistent_winding_edge_count==0 && topology.duplicate_face_count==0 && topology.degenerate_face_count==0);
    CHECK(henka_authoring_mesh_export_triangle_geometry(out,&geo)==HENKA_SUCCESS && geo.index_count==report.result_triangles*3U);
    CHECK(henka_authoring_mesh_save_file_new(out,path)==HENKA_SUCCESS);saved=true;
    CHECK(henka_authoring_mesh_load_file_new(path,&reopened)==HENKA_SUCCESS && henka_authoring_mesh_validate(reopened));
    CHECK(henka_authoring_mesh_get_counts(reopened).faces==report.result_triangles);
    for(size_t i=0;i<desc.max_faces;++i){henka_authoring_face_id id;if(henka_authoring_mesh_get_face_id_at(out,i,&id)==HENKA_SUCCESS){const henka_authoring_face *a=henka_authoring_mesh_get_face(out,id),*b=henka_authoring_mesh_get_face(reopened,id);CHECK(b&&a->corner_count==b->corner_count&&memcmp(a->vertices,b->vertices,3*sizeof(*a->vertices))==0&&memcmp(a->uvs,b->uvs,3*sizeof(*a->uvs))==0);}}
    printf("native sphere: %zu -> %zu triangles, %zu passes, mapped error %.8g, UV %.8g, target=%d\n",count,report.result_triangles,report.passes,report.maximum_position_displacement,report.maximum_uv_displacement,report.target_reached);
    passed=true;
done:if(saved&&remove(path)!=0)passed=false;henka_authoring_triangle_geometry_destroy(&geo);henka_authoring_mesh_destroy(reopened);henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(src);return passed;
}
static bool test_tetrahedron_and_bowtie(void)
{
    henka_authoring_mesh *src=NULL,*out=NULL;henka_authoring_vertex_id ids[7];henka_authoring_simplify_report r={0};bool passed=false;
    const henka_authoring_mesh_desc desc={12,32,16,3};
    const henka_vec3 positions[7]={{0,0,0},{1,0,0},{0,1,0},{0,0,1},{-1,0,0},{0,-1,0},{0,0,-1}};
    const size_t tetra[4][3]={{0,2,1},{0,1,3},{0,3,2},{1,2,3}};
    CHECK(henka_authoring_mesh_create(&desc,&src)==HENKA_SUCCESS);
    for(size_t i=0;i<4U;++i)CHECK(henka_authoring_mesh_add_vertex(src,positions[i],(henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
    for(size_t i=0;i<4U;++i){henka_authoring_face_id f;henka_authoring_vertex_id v[3]={ids[tetra[i][0]],ids[tetra[i][1]],ids[tetra[i][2]]};CHECK(henka_authoring_mesh_add_face(src,v,3,0,true,&f)==HENKA_SUCCESS);}
    const henka_authoring_simplify_options options={2,4,1,0.1};
    CHECK(henka_authoring_mesh_simplify(src,&options,&out,&r)==HENKA_SUCCESS && r.result_triangles==4 && !r.target_reached && r.collapsed_edges==0);
    henka_authoring_mesh_destroy(out);out=NULL;
    for(size_t i=4U;i<7U;++i)CHECK(henka_authoring_mesh_add_vertex(src,positions[i],(henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
    for(size_t i=0;i<4U;++i){henka_authoring_face_id f;henka_authoring_vertex_id v[3];for(size_t j=0;j<3U;++j){size_t k=tetra[i][2U-j];v[j]=ids[k?k+3U:0U];}CHECK(henka_authoring_mesh_add_face(src,v,3,0,true,&f)==HENKA_SUCCESS);}
    CHECK(henka_authoring_mesh_validate(src));
    CHECK(henka_authoring_mesh_simplify(src,&options,&out,&r)==HENKA_ERROR_INVALID_ARGUMENT && out==NULL && henka_authoring_mesh_get_counts(src).faces==8);
    passed=true;
done:henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(src);return passed;
}
static bool test_allocation_rollback(void)
{
    henka_authoring_mesh* src=NULL;henka_authoring_mesh* out=NULL;henka_authoring_vertex_id ids[49];bool passed=false;
    CHECK(grid(&src,ids));const size_t baseline=henka_memory_get_allocation_count();
    const henka_authoring_simplify_options options={70,2,0.34,0.99};
    for(size_t budget=0;;++budget)
    {
        henka_authoring_simplify_report report={0};
        henka_memory_test_fail_after(budget);const henka_result result=henka_authoring_mesh_simplify(src,&options,&out,&report);henka_memory_test_disable_failures();
        CHECK(henka_authoring_mesh_validate(src)&&henka_authoring_mesh_get_counts(src).faces==72);
        if(result==HENKA_SUCCESS){CHECK(out&&report.result_triangles==70);henka_authoring_mesh_destroy(out);out=NULL;CHECK(henka_memory_get_allocation_count()==baseline);printf("allocation failure sweep: %zu consecutive failures, then success\n",budget);break;}
        CHECK(out==NULL&&report.source_triangles==0&&henka_memory_get_allocation_count()==baseline);
        CHECK(budget<SIZE_MAX);
    }
    passed=true;
done:henka_memory_test_disable_failures();henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(src);return passed;
}
static bool test_recipe(void)
{
    henka_authoring_mesh *src=NULL,*out=NULL;henka_settings* settings=NULL;henka_authoring_vertex_id ids[49];bool passed=false;
    const henka_authoring_modifier_recipe recipe={.count=1,.items={{.type=HENKA_AUTHORING_MODIFIER_SIMPLIFY,.enabled=true,.copies=56,.offset={2,0.34f,0.99f}}}};
    henka_authoring_modifier_recipe loaded={0};henka_authoring_modifier_report report={0};
    CHECK(grid(&src,ids) && henka_settings_create(&settings)==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_write_settings(&recipe,settings,"simplify")==HENKA_SUCCESS);
    CHECK(henka_authoring_modifier_recipe_read_settings(settings,"simplify",&loaded)==HENKA_SUCCESS && loaded.count==1 && loaded.items[0].type==HENKA_AUTHORING_MODIFIER_SIMPLIFY && loaded.items[0].copies==56 && loaded.items[0].offset.x==2 && loaded.items[0].offset.y==0.34f && loaded.items[0].offset.z==0.99f);
    CHECK(henka_authoring_modifier_stack_evaluate(src,loaded.items,loaded.count,&out,&report)==HENKA_SUCCESS && report.evaluated.faces==56 && report.applied==1);
    CHECK(henka_authoring_mesh_get_counts(src).faces==72);henka_authoring_mesh_destroy(out);out=NULL;
    loaded.items[0].offset.x=0;CHECK(henka_authoring_modifier_stack_evaluate(src,loaded.items,loaded.count,&out,&report)==HENKA_ERROR_LIMIT && out==NULL && henka_authoring_mesh_get_counts(src).faces==72);
    passed=true;
done:henka_settings_destroy(settings);henka_authoring_mesh_destroy(out);henka_authoring_mesh_destroy(src);return passed;
}
int main(void){const size_t before=henka_memory_get_allocation_count();bool a=test_grid(),b=test_constraints(),c=test_curved_roundtrip(),d=test_tetrahedron_and_bowtie(),e=test_allocation_rollback(),f=test_recipe();printf("coarsening grid=%d constraints=%d curved=%d topology=%d allocations=%d recipe=%d\n",a,b,c,d,e,f);return !(a&&b&&c&&d&&e&&f&&henka_memory_get_allocation_count()==before);}
