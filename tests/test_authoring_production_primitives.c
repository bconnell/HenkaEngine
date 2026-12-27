#include <henka/authoring_modeling.h>
#include <henka/authoring_topology.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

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
    CHECK(henka_authoring_mesh_create_vessel(&desc,1,2,4,0.25f,8,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,34,64,32,0,true));
    CHECK(henka_authoring_topology_analyze(mesh,&options,&report)==HENKA_SUCCESS);
    CHECK(report.hard_edge_count==32);
    size_t poles=0;
    for (size_t i=0;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 point=henka_authoring_mesh_get_vertex(mesh,id)->position;
        if (point.x==0 && point.z==0)
        {
            CHECK(point.y==-2 || point.y==-1.75f);
            ++poles;
        }
    }
    CHECK(poles==2);
    for (size_t i=0U;i<henka_authoring_mesh_get_counts(mesh).faces;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_face(mesh,id)->corner_count==4U);
    }
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_authoring_mesh_create_vessel(&desc,1,2,4,1,8,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    CHECK(henka_authoring_mesh_create_vessel(&desc,1,2,4,NAN,8,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    CHECK(henka_authoring_mesh_create_vessel(&desc,1,2,4,0.25f,SIZE_MAX,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    CHECK(henka_authoring_mesh_create_torus(&desc,2,0.5f,8U,8U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,64U,128U,64U,0U,true));
    henka_authoring_mesh_destroy(mesh);
    CHECK(henka_authoring_mesh_create_capsule(&desc,0.5f,2,8U,3U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,50U,104U,56U,0U,true));
    CHECK(henka_authoring_mesh_get_bounds(mesh,&center,&extents)==HENKA_SUCCESS);
    CHECK(fabsf(center.y)<0.0001f && fabsf(extents.y-1.5f)<0.0001f);
    henka_authoring_mesh_destroy(mesh);
    mesh=NULL;
    CHECK(henka_authoring_mesh_create_cone_rings(&desc,1,2,8U,3U,&mesh)==HENKA_SUCCESS);
    CHECK(check_mesh(mesh,26U,52U,28U,0U,true));
    size_t quads=0U,triangles=0U;
    for(size_t i=0U;i<henka_authoring_mesh_get_counts(mesh).faces;++i)
    {
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        CHECK(f);
        if(f->corner_count==4U)++quads;
        else{CHECK(f->corner_count==3U&&f->smooth);++triangles;}
    }
    CHECK(quads==20U && triangles==8U);
    CHECK(henka_authoring_mesh_get_bounds(mesh,&center,&extents)==HENKA_SUCCESS);
    CHECK(fabsf(center.y)<0.0001f && fabsf(extents.y-1.0f)<0.0001f);
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    CHECK(henka_authoring_mesh_create_cone_rings(&desc,1,2,8U,SIZE_MAX,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    CHECK(henka_authoring_mesh_create_cone_rings(&desc,1,2,8U,0U,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    CHECK(henka_authoring_mesh_create_grid(&desc,1,1,SIZE_MAX,2U,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    CHECK(henka_authoring_mesh_create_tube(&desc,1,2,1,8U,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    CHECK(henka_authoring_mesh_create_torus(&desc,1,0.25f,64U,64U,&mesh)==HENKA_ERROR_LIMIT && !mesh);
    CHECK(henka_authoring_mesh_create_capsule(&desc,1,1,8U,1U,&mesh)==HENKA_ERROR_INVALID_ARGUMENT && !mesh);
    return true;
}

static FILE* export_test_open(const char* path,const char* mode)
{
#ifdef _WIN32
    FILE* file=NULL;
    return fopen_s(&file,path,mode)==0 ? file : NULL;
#else
    return fopen(path,mode);
#endif
}

static uint32_t export_u32(const unsigned char* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1]<<8) | ((uint32_t)p[2]<<16) | ((uint32_t)p[3]<<24);
}

static float export_float(const unsigned char* p)
{
    const uint32_t bits=export_u32(p);
    float x;
    memcpy(&x,&bits,sizeof(x));
    return x;
}

static bool test_binary_exports(void)
{
    const char* path="henka_primitive_export_test.bin";
    FILE* file=export_test_open(path,"wbx");
    CHECK(file && fclose(file)==0);
    const henka_authoring_mesh_desc desc={8,12,6,4};
    henka_authoring_mesh* mesh=NULL;
    CHECK(henka_authoring_mesh_create_box(&desc,2,2,2,&mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_save_stl(mesh,path)==HENKA_SUCCESS);
    unsigned char bytes[2048]={0};
    file=export_test_open(path,"rb");
    CHECK(file && fread(bytes,1,sizeof(bytes),file)==684 && fclose(file)==0);
    CHECK(export_u32(bytes+80)==12);
    for (size_t i=0;i<12;++i)
    {
        const unsigned char* triangle=bytes+84+i*50;
        float dot=0, length2=0;
        for (size_t j=0;j<3;++j)
        {
            const float n=export_float(triangle+4*j);
            dot+=n*export_float(triangle+12+4*j);
            length2+=n*n;
        }
        CHECK(dot==1 && length2==1 && triangle[48]==0 && triangle[49]==0);
    }
    CHECK(henka_authoring_mesh_get_counts(mesh).faces==6);
    /* Carry marks and an independent chart through the editable format
     * before inspecting the external records. */
    henka_authoring_face_id chart;
    CHECK(henka_authoring_mesh_get_face_id_at(mesh,0,&chart)==HENKA_SUCCESS);
    const henka_authoring_face* original=henka_authoring_mesh_get_face(mesh,chart);
    const henka_authoring_edge_id seam=original->edges[0],hard=original->edges[1];
    CHECK(henka_authoring_mesh_set_edge_seam(mesh,seam,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_edge_hard(mesh,hard,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_face_corner_uv(mesh,chart,0,(henka_vec2){-0.125f,1.25f})==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_set_face_smoothing(mesh,chart,true)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_save_file(mesh,path)==HENKA_SUCCESS);
    henka_authoring_mesh_destroy(mesh);
    mesh=NULL;
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_load_file(mesh,path)==HENKA_SUCCESS);
    const henka_authoring_face* reloaded=henka_authoring_mesh_get_face(mesh,chart);
    CHECK(reloaded && reloaded->smooth && reloaded->uvs[0].x==-0.125f && reloaded->uvs[0].y==1.25f);
    CHECK(reloaded->edges[0]==seam && reloaded->edges[1]==hard);
    CHECK(henka_authoring_mesh_get_edge(mesh,seam)->seam && henka_authoring_mesh_get_edge(mesh,hard)->hard);
    CHECK(henka_authoring_mesh_save_ply(mesh,path)==HENKA_SUCCESS);
    file=export_test_open(path,"rb");
    CHECK(file);
    const size_t size=fread(bytes,1,sizeof(bytes)-1,file);
    CHECK(fclose(file)==0);
    bytes[size]=0;
    const char* header=(const char*)bytes;
    CHECK(strstr(header,"ply\nformat binary_little_endian 1.0\n")==header);
    CHECK(strstr(header,"element vertex 8\n") && strstr(header,"element face 6\n") &&
        strstr(header,"element edge 12\n"));
    const char* end=strstr(header,"end_header\n");
    CHECK(end);
    const size_t start=(size_t)(end-header)+11U;
    CHECK(size==start+8*12+6*61+12*10);
    henka_authoring_vertex_id vertices[8];
    for (size_t i=0;i<8;++i)
    {
        CHECK(henka_authoring_mesh_get_vertex_id_at(mesh,i,&vertices[i])==HENKA_SUCCESS);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,vertices[i])->position;
        const unsigned char* record=bytes+start+12*i;
        CHECK(export_float(record)==p.x && export_float(record+4)==p.y && export_float(record+8)==p.z);
    }
    for (size_t i=0;i<12;++i)
    {
        const unsigned char* record=bytes+start+96+6*61+10*i;
        const uint32_t x=export_u32(record),y=export_u32(record+4);
        CHECK(x<8 && y<8 && x!=y);
        henka_authoring_edge_id edge;
        CHECK(henka_authoring_mesh_get_edge_id_at(mesh,i,&edge)==HENKA_SUCCESS);
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,edge);
        CHECK(e && e->vertices[0]==vertices[x] && e->vertices[1]==vertices[y]);
        CHECK(record[8]==(edge==hard) && record[9]==(edge==seam));
    }
    for (size_t i=0;i<6;++i)
    {
        const unsigned char* f=bytes+start+96+61*i;
        CHECK(export_u32(f)==4 && export_u32(f+20)==8);
        henka_authoring_face_id id;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        CHECK(export_u32(f+56)==face->material_region && f[60]==(id==chart));
        for (size_t j=0;j<4;++j)
        {
            CHECK(export_u32(f+4+j*4)<8);
            CHECK(vertices[export_u32(f+4+j*4)]==face->vertices[j]);
            CHECK(export_float(f+24+j*8)==face->uvs[j].x);
            CHECK(export_float(f+28+j*8)==face->uvs[j].y);
        }
    }
    henka_authoring_mesh_destroy(mesh);
    mesh=NULL;
    CHECK(henka_authoring_mesh_create(&desc,&mesh)==HENKA_SUCCESS);
    henka_authoring_vertex_id ids[3];
    for (size_t i=0;i<3;++i)
        CHECK(henka_authoring_mesh_add_vertex(mesh,(henka_vec3){(float)i,0,0},
            (henka_vec2){0,0},0,&ids[i])==HENKA_SUCCESS);
    henka_authoring_face_id face_id;
    CHECK(henka_authoring_mesh_add_face(mesh,ids,3,0,false,&face_id)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_save_stl(mesh,path)!=HENKA_SUCCESS);
    unsigned char previous[2048];
    file=export_test_open(path,"rb");
    CHECK(file && fread(previous,1,sizeof(previous),file)==size && fclose(file)==0);
    CHECK(memcmp(bytes,previous,size)==0);
    CHECK(remove(path)==0);
    henka_authoring_mesh_destroy(mesh);
    return true;
}

int main(void)
{
    return run() && test_binary_exports()?EXIT_SUCCESS:EXIT_FAILURE;
}
