#include <henka/authoring_sweep.h>
#include <henka/memory.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../engine/src/core/memory_internal.h"
#include "../engine/src/mesh/authoring_mesh_stream.h"

#define CHECK(condition) do { if (!(condition)) {fprintf(stderr,"Sweep regression line %d: %s\n",__LINE__,#condition);goto cleanup;} } while(0)

static const henka_vec2 rectangle[4]={{-.3f,-.2f},{.3f,-.2f},{.3f,.2f},{-.3f,.2f}};
static const henka_vec2 concave[6]={{-.3f,-.3f},{.3f,-.3f},{.3f,-.15f},{-.15f,-.15f},{-.15f,.3f},{-.3f,.3f}};
static const henka_vec3 straight[2]={{0,0,0},{0,0,4}};
static const henka_vec3 bent[4]={{0,0,0},{0,0,3},{3,0,3},{3,2,3}};
static const henka_vec3 up={0,1,0};

static bool same_float(float a,float b)
{ return fabsf(a-b)<0.00002f; }

static bool valid_render(const henka_authoring_mesh* mesh)
{
    henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    /* Exact bound for triangulated native polygon corner streams. */
    size_t capacity=counts.faces*henka_authoring_mesh_get_desc(mesh).max_face_corners*3U;
    henka_authoring_render_vertex* vertices=henka_calloc(capacity,sizeof(*vertices));
    uint32_t* indices=henka_calloc(capacity,sizeof(*indices));
    bool okay=vertices&&indices;
    henka_authoring_render_data render={0};
    render.vertices=vertices;render.vertex_capacity=capacity;
    render.indices=indices;render.index_capacity=capacity;
    if (okay) okay=henka_authoring_mesh_evaluate(mesh,&render)==HENKA_SUCCESS&&render.index_count>0U;
    for (size_t i=0;i<render.vertex_count&&okay;++i)
    {
        const henka_authoring_render_vertex* v=&vertices[i];
        const double length=hypot(hypot(v->normal.x,v->normal.y),v->normal.z);
        okay=isfinite(length)&&fabs(length-1.0)<0.0001&&
            isfinite(v->uv.x)&&isfinite(v->uv.y)&&
            v->uv.x>=0.0f&&v->uv.x<=1.0f&&v->uv.y>=0.0f&&v->uv.y<=1.0f;
    }
    for (size_t i=0;i<render.index_count&&okay;++i) okay=indices[i]<render.vertex_count;
    henka_free(indices);henka_free(vertices);
    return okay;
}

static bool check_topology(const henka_authoring_mesh* mesh,size_t n,size_t m,bool capped)
{
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    if (counts.vertices!=n*m||counts.edges!=n*m+n*(m-1U)||
        counts.faces!=n*(m-1U)+(capped?2U:0U)||!henka_authoring_mesh_validate(mesh)) return false;
    size_t boundary=0U,hard=0U,seams=0U;
    for (size_t i=0;i<counts.edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) return false;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        if (!edge||edge->face_count<1U||edge->face_count>2U) return false;
        if (edge->face_count==1U) ++boundary;
        if (edge->hard) ++hard;
        if (edge->seam) ++seams;
    }
    return boundary==(capped?0U:2U*n)&&hard==(capped?2U*n:0U)&&
        seams==(capped?2U*n:0U)+m-1U&&valid_render(mesh);
}

static bool check_ring_shape(const henka_authoring_mesh* mesh,const henka_vec2* profile,
    size_t n,size_t m)
{
    /* A transported frame must not shrink, shear or flip the cross-section.
     * Check every edge length in the stored rings, not only analytic inputs. */
    for (size_t j=0;j<m;++j) for (size_t i=0;i<n;++i)
    {
        henka_authoring_vertex_id a,b;
        size_t next=(i+1U)%n;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,j*n+i,&a)!=HENKA_SUCCESS||
            henka_authoring_mesh_get_vertex_id_at(mesh,j*n+next,&b)!=HENKA_SUCCESS) return false;
        henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,a)->position;
        henka_vec3 q=henka_authoring_mesh_get_vertex(mesh,b)->position;
        double actual=hypot(hypot((double)p.x-q.x,(double)p.y-q.y),(double)p.z-q.z);
        double expected=hypot((double)profile[i].x-profile[next].x,(double)profile[i].y-profile[next].y);
        if (fabs(actual-expected)>0.00002) return false;
    }
    return true;
}

static bool check_persistence(const henka_authoring_mesh* mesh)
{
    FILE* file=NULL;
#if defined(_WIN32)
    if (tmpfile_s(&file)!=0) return false;
#else
    file=tmpfile();
#endif
    if (!file) return false;
    henka_authoring_mesh* copy=NULL;
    bool okay=henka_authoring_mesh_write_stream(mesh,file)==HENKA_SUCCESS&&
        fflush(file)==0&&fseek(file,0,SEEK_SET)==0&&
        henka_authoring_mesh_read_stream_new(file,true,&copy)==HENKA_SUCCESS;
    if (fclose(file)!=0) okay=false;
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    if (okay)
    {
        const henka_authoring_mesh_counts loaded=henka_authoring_mesh_get_counts(copy);
        okay=counts.vertices==loaded.vertices&&counts.edges==loaded.edges&&counts.faces==loaded.faces;
    }
    for (size_t j=0;j<counts.vertices&&okay;++j)
    {
        henka_authoring_vertex_id original=HENKA_AUTHORING_INVALID_ID,restored=HENKA_AUTHORING_INVALID_ID;
        okay=henka_authoring_mesh_get_vertex_id_at(mesh,j,&original)==HENKA_SUCCESS&&
            henka_authoring_mesh_get_vertex_id_at(copy,j,&restored)==HENKA_SUCCESS&&original==restored;
        if (!okay) break;
        const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(mesh,original);
        const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(copy,restored);
        okay=a&&b&&memcmp(&a->position,&b->position,sizeof(a->position))==0&&
            memcmp(&a->uv,&b->uv,sizeof(a->uv))==0;
    }
    for (size_t j=0;j<counts.faces&&okay;++j)
    {
        henka_authoring_face_id original=HENKA_AUTHORING_INVALID_ID,restored=HENKA_AUTHORING_INVALID_ID;
        okay=henka_authoring_mesh_get_face_id_at(mesh,j,&original)==HENKA_SUCCESS&&
            henka_authoring_mesh_get_face_id_at(copy,j,&restored)==HENKA_SUCCESS&&original==restored;
        if (!okay) break;
        const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,original);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(copy,restored);
        okay=a&&b&&a->corner_count==b->corner_count&&a->smooth==b->smooth&&
            memcmp(a->vertices,b->vertices,a->corner_count*sizeof(*a->vertices))==0&&
            memcmp(a->uvs,b->uvs,a->corner_count*sizeof(*a->uvs))==0;
    }
    for (size_t j=0;j<counts.edges&&okay;++j)
    {
        henka_authoring_edge_id original=HENKA_AUTHORING_INVALID_ID,restored=HENKA_AUTHORING_INVALID_ID;
        okay=henka_authoring_mesh_get_edge_id_at(mesh,j,&original)==HENKA_SUCCESS&&
            henka_authoring_mesh_get_edge_id_at(copy,j,&restored)==HENKA_SUCCESS&&original==restored;
        if (!okay) break;
        const henka_authoring_edge* a=henka_authoring_mesh_get_edge(mesh,original);
        const henka_authoring_edge* b=henka_authoring_mesh_get_edge(copy,restored);
        okay=a&&b&&a->hard==b->hard&&a->seam==b->seam;
    }
    if (okay) okay=check_topology(copy,6U,4U,true);
    henka_authoring_mesh_destroy(copy);
    return okay;
}

int main(void)
{
    const size_t allocations=henka_memory_get_allocation_count();
    henka_authoring_mesh* mesh=NULL;
    henka_authoring_mesh_desc desc;
    size_t pairs;
    int result=1;
    CHECK(henka_authoring_profile_sweep_requirements(4U,2U,true,&desc,&pairs)==HENKA_SUCCESS);
    CHECK(desc.max_vertices==8U&&desc.max_edges==12U&&desc.max_faces==6U&&desc.max_face_corners==4U&&pairs==6U);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,straight,2U,up,true,true,pairs,&mesh)==HENKA_SUCCESS);
    CHECK(check_topology(mesh,4U,2U,true)&&check_ring_shape(mesh,rectangle,4U,2U));
    const henka_vec3 expected_normals[6]={{0,-1,0},{1,0,0},{0,1,0},{-1,0,0},{0,0,-1},{0,0,1}};
    for (size_t i=0;i<6U;++i)
    {
        henka_authoring_face_id id;
        henka_vec3 normal;
        CHECK(henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS);
        CHECK(henka_authoring_mesh_get_face_normal(mesh,id,&normal)==HENKA_SUCCESS);
        CHECK(same_float(normal.x,expected_normals[i].x)&&same_float(normal.y,expected_normals[i].y)&&same_float(normal.z,expected_normals[i].z));
    }
    henka_authoring_mesh_destroy(mesh);mesh=NULL;

    CHECK(henka_authoring_profile_sweep_requirements(4U,2U,false,&desc,&pairs)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,straight,2U,up,false,false,pairs,&mesh)==HENKA_SUCCESS);
    CHECK(check_topology(mesh,4U,2U,false));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;

    CHECK(henka_authoring_profile_sweep_requirements(6U,4U,true,&desc,&pairs)==HENKA_SUCCESS);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,concave,6U,bent,4U,up,true,true,pairs,&mesh)==HENKA_SUCCESS);
    CHECK(check_topology(mesh,6U,4U,true)&&check_ring_shape(mesh,concave,6U,4U));
    /* Verify nonuniform path arc breaks are 3/(3+3+2) and 6/(3+3+2). */
    for (size_t ring=0;ring<4U;++ring)
    {
        const float expected[4]={0.f,.375f,.75f,1.f};
        henka_authoring_vertex_id id;
        CHECK(henka_authoring_mesh_get_vertex_id_at(mesh,ring*6U,&id)==HENKA_SUCCESS);
        CHECK(same_float(henka_authoring_mesh_get_vertex(mesh,id)->uv.y,expected[ring]));
    }
    CHECK(henka_authoring_mesh_get_desc(mesh).max_face_corners==6U&&check_persistence(mesh));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    henka_vec2 clockwise[6];
    for (size_t i=0;i<6U;++i) clockwise[i]=concave[(6U-i)%6U];
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,clockwise,6U,bent,4U,up,true,true,pairs,&mesh)==HENKA_SUCCESS);
    CHECK(check_topology(mesh,6U,4U,true)&&check_ring_shape(mesh,concave,6U,4U));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;

    /* Explicit 65-corner cap exceeds the historical corner compatibility value. */
    henka_vec2 many[65];
    for (size_t i=0;i<65U;++i)
    {
        const double angle=6.283185307179586*(double)i/65.0;
        many[i]=(henka_vec2){(float)(.2*cos(angle)),(float)(.2*sin(angle))};
    }
    CHECK(henka_authoring_profile_sweep_requirements(65U,2U,true,&desc,&pairs)==HENKA_SUCCESS);
    CHECK(desc.max_face_corners==65U);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,many,65U,straight,2U,up,true,true,pairs,&mesh)==HENKA_SUCCESS);
    CHECK(check_topology(mesh,65U,2U,true));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;

    CHECK(henka_authoring_profile_sweep_requirements(4U,3U,true,&desc,&pairs)==HENKA_SUCCESS);
    const henka_vec3 reversed[3]={{0,0,0},{0,0,1},{0,0,0}};
    const henka_vec3 repeated[3]={{0,0,0},{0,0,0},{0,0,1}};
    const henka_vec3 diagonal[3]={{0,0,0},{1,2,3},{2,4,6}};
    const henka_vec3 diagonal_reversed[3]={{0,0,0},{1,2,3},{-.5f,-1,-1.5f}};
    const henka_vec3 tight_fold[3]={{0,0,0},{0,0,.01f},{.01f,0,.01f}};
    const henka_vec2 bowtie[4]={{0,0},{1,1},{1,0},{0,1}};
    const henka_vec2 repeated_profile[4]={{0,0},{1,0},{1,1},{0,0}};
    const henka_vec3 huge[3]={{1e20f,0,0},{1e20f,0,3},{1e20f,0,6}};
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,reversed,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,repeated,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,diagonal,3U,(henka_vec3){1,2,3},true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,diagonal_reversed,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,bowtie,4U,bent,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,repeated_profile,4U,bent,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,bent,3U,(henka_vec3){0,0,1},true,true,pairs,&mesh)==HENKA_ERROR_INVALID_ARGUMENT&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,tight_fold,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_NUMERIC_RANGE&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,huge,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_NUMERIC_RANGE&&!mesh);
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,bent,3U,up,true,true,pairs-1U,&mesh)==HENKA_ERROR_LIMIT&&!mesh);
    --desc.max_edges;
    CHECK(henka_authoring_mesh_create_profile_sweep(&desc,rectangle,4U,bent,3U,up,true,true,pairs,&mesh)==HENKA_ERROR_LIMIT&&!mesh);
    CHECK(henka_authoring_profile_sweep_requirements(SIZE_MAX,3U,true,&desc,&pairs)==HENKA_ERROR_LIMIT&&desc.max_vertices==0U&&pairs==0U);

    CHECK(henka_authoring_profile_sweep_requirements(6U,4U,true,&desc,&pairs)==HENKA_SUCCESS);
    size_t failure=0U;
    for (;failure<1024U;++failure)
    {
        henka_memory_test_fail_after(failure);
        const henka_result r=henka_authoring_mesh_create_profile_sweep(&desc,concave,6U,bent,4U,up,true,true,pairs,&mesh);
        henka_memory_test_disable_failures();
        if (r==HENKA_SUCCESS) break;
        CHECK(r==HENKA_ERROR_OUT_OF_MEMORY&&!mesh&&henka_memory_get_allocation_count()==allocations);
    }
    CHECK(mesh&&failure<1024U&&check_topology(mesh,6U,4U,true));
    henka_authoring_mesh_destroy(mesh);mesh=NULL;
    CHECK(henka_memory_get_allocation_count()==allocations);
    printf("Profile sweep: straight, bent, concave, opposite winding, open/capped, 65-corner cap, UV, normals and exact HAMS ownership round-trip passed; %zu allocation failure checkpoints rejected without tracked leaks.\n",failure);
    result=0;
cleanup:
    henka_memory_test_disable_failures();
    henka_authoring_mesh_destroy(mesh);
    return result;
}
