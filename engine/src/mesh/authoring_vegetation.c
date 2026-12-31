#include <henka/authoring_vegetation.h>
#include <henka/authoring_uv.h>
#include <henka/memory.h>
#include "../core/checked.h"
#include "authoring_ring_cap.h"

#include <math.h>

#define VEGETATION_STACK_SEGMENTS 12U
/* The existing baked profile generators use at most four rings per tube. */
#define VEGETATION_PROFILE_RINGS 4U
#define VEGETATION_PI 3.14159265358979323846f

typedef struct vegetation_ring
{
    henka_vec3 center;
    float radius_u;
    float radius_v;
} vegetation_ring;

static henka_vec3 vegetation_add(henka_vec3 a,henka_vec3 b)
{
    return (henka_vec3){a.x+b.x,a.y+b.y,a.z+b.z};
}

static henka_vec3 vegetation_sub(henka_vec3 a,henka_vec3 b)
{
    return (henka_vec3){a.x-b.x,a.y-b.y,a.z-b.z};
}

static henka_vec3 vegetation_scale(henka_vec3 a,float f)
{
    return (henka_vec3){a.x*f,a.y*f,a.z*f};
}

static henka_vec3 vegetation_cross(henka_vec3 a,henka_vec3 b)
{
    return (henka_vec3){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
}

static henka_vec3 vegetation_unit(henka_vec3 a)
{
    const double length=sqrt((double)a.x*a.x+(double)a.y*a.y+(double)a.z*a.z);
    if (!isfinite(length) || length<=0.0) return (henka_vec3){0};
    return (henka_vec3){(float)(a.x/length),(float)(a.y/length),(float)(a.z/length)};
}

static float vegetation_random(uint32_t* state)
{
    uint32_t x=*state?*state:UINT32_C(0xa341316c);
    x^=x<<13U;x^=x>>17U;x^=x<<5U;
    *state=x;
    return (float)(x>>8U)*(1.0f/16777216.0f);
}

static bool vegetation_dimension(float v)
{
    return isfinite(v) && v>=0.0001f && v<=100000.0f;
}

static henka_result vegetation_face(henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* ids,const henka_vec2* uvs,
    size_t count,uint32_t region,bool smooth)
{
    henka_authoring_face_id face;
    henka_result result=henka_authoring_mesh_add_face(mesh,ids,count,region,smooth,&face);
    for (size_t i=0U;i<count && result==HENKA_SUCCESS;++i)
        result=henka_authoring_mesh_set_face_corner_uv(mesh,face,i,uvs[i]);
    return result;
}

static henka_result vegetation_tube(henka_authoring_mesh* mesh,
    const vegetation_ring* rings,size_t ring_count,size_t segments,float spin,
    uint32_t region,henka_authoring_vertex_id* ids)
{
    if (!mesh||!rings||!ids||ring_count<2U||ring_count>VEGETATION_PROFILE_RINGS||segments<4U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec3 axis=vegetation_unit(vegetation_sub(rings[ring_count-1U].center,
        rings[0].center));
    const henka_vec3 reference=fabsf(axis.y)>0.9f?(henka_vec3){1,0,0}:(henka_vec3){0,1,0};
    const henka_vec3 first=vegetation_unit(vegetation_cross(reference,axis));
    const henka_vec3 second=vegetation_cross(axis,first);
    const henka_vec3 u=vegetation_add(vegetation_scale(first,cosf(spin)),
        vegetation_scale(second,sinf(spin)));
    const henka_vec3 v=vegetation_cross(axis,u);
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0U;i<ring_count && result==HENKA_SUCCESS;++i)
        for (size_t j=0U;j<segments && result==HENKA_SUCCESS;++j)
        {
            const float angle=2.0f*VEGETATION_PI*(float)j/(float)segments;
            const henka_vec3 offset=vegetation_add(
                vegetation_scale(u,rings[i].radius_u*cosf(angle)),
                vegetation_scale(v,rings[i].radius_v*sinf(angle)));
            result=henka_authoring_mesh_add_vertex(mesh,vegetation_add(rings[i].center,offset),
                (henka_vec2){(float)j/(float)segments,(float)i/(float)(ring_count-1U)},
                region,&ids[i*segments+j]);
        }
    for (size_t i=0U;i+1U<ring_count && result==HENKA_SUCCESS;++i)
        for (size_t j=0U;j<segments && result==HENKA_SUCCESS;++j)
        {
            const size_t k=(j+1U)%segments;
            const float u0=(float)j/(float)segments,u1=(float)(j+1U)/(float)segments;
            const float v0=(float)i/(float)(ring_count-1U),v1=(float)(i+1U)/(float)(ring_count-1U);
            /* One authored quad per side panel. The render fan uses the
             * same diagonal, vertices and corner UVs as the old two triangles. */
            const henka_authoring_vertex_id face[4]={ids[i*segments+j],ids[i*segments+k],ids[(i+1U)*segments+k],ids[(i+1U)*segments+j]};
            const henka_vec2 uv[4]={{u0,v0},{u1,v0},{u1,v1},{u0,v1}};
            result=vegetation_face(mesh,face,uv,4U,region,true);
        }
    for (size_t cap=0U;cap<2U && result==HENKA_SUCCESS;++cap)
    {
        const size_t row=cap?ring_count-1U:0U;
        result=henka_authoring_ring_cap(mesh,ids+row*segments,segments,rings[row].center,cap==0U,region);
    }
    return result;
}

static henka_result vegetation_lobe(henka_authoring_mesh* mesh,henka_vec3 center,
    float radius,float vertical,size_t segments,float spin,henka_authoring_vertex_id* ids)
{
    const vegetation_ring rings[4]={
        {{center.x,center.y-vertical,center.z},radius*0.15f,radius*0.15f},
        {{center.x,center.y-vertical*0.5f,center.z},radius*0.86f,radius*0.86f},
        {{center.x,center.y+vertical*0.5f,center.z},radius*0.86f,radius*0.86f},
        {{center.x,center.y+vertical,center.z},radius*0.15f,radius*0.15f}};
    return vegetation_tube(mesh,rings,4U,segments,spin,1U,ids);
}

static henka_result vegetation_finish(henka_authoring_mesh* mesh,
    const henka_authoring_mesh_desc* capacity,henka_result result,
    henka_authoring_mesh** out)
{
    if (result==HENKA_SUCCESS)
    {
        for (size_t i=0U;i<capacity->max_faces && result==HENKA_SUCCESS;++i)
        {
            henka_authoring_face_id id;
            if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
            if (!face || (face->corner_count!=3U && face->corner_count!=4U))
            {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            henka_vec3 normal;
            result=henka_authoring_mesh_get_face_normal(mesh,id,&normal);
            if (result!=HENKA_SUCCESS) break;
            const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(mesh,face->vertices[0]);
            if (!a) {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            /* Validate each render-fan triangle, not just the polygon normal. */
            for (size_t k=1U;k+1U<face->corner_count;++k)
            {
                const henka_authoring_vertex* b=henka_authoring_mesh_get_vertex(mesh,face->vertices[k]);
                const henka_authoring_vertex* c=henka_authoring_mesh_get_vertex(mesh,face->vertices[k+1U]);
                if (!b || !c) {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
                const henka_vec3 ab=vegetation_sub(b->position,a->position);
                const henka_vec3 ac=vegetation_sub(c->position,a->position);
                const double x=(double)ab.y*ac.z-(double)ab.z*ac.y;
                const double y=(double)ab.z*ac.x-(double)ab.x*ac.z;
                const double z=(double)ab.x*ac.y-(double)ab.y*ac.x;
                const double alignment=x*normal.x+y*normal.y+z*normal.z;
                if (!isfinite(x*x+y*y+z*z) || x*x+y*y+z*z<=0.0 || !(alignment>0.0))
                {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            }
        }
        for (size_t i=0U;i<capacity->max_edges && result==HENKA_SUCCESS;++i)
        {
            henka_authoring_edge_id id;
            if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
            if (!edge || edge->face_count!=2U)
            {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,edge->faces[0]);
            const henka_authoring_face* b=henka_authoring_mesh_get_face(mesh,edge->faces[1]);
            if (!a || !b)
            {result=HENKA_ERROR_INVALID_ARGUMENT;break;}
            if (a->smooth!=b->smooth) result=henka_authoring_mesh_set_edge_hard(mesh,id,true);
            if (result==HENKA_SUCCESS && henka_authoring_mesh_faces_share_uv_seam(mesh,a->id,b->id))
                result=henka_authoring_mesh_set_edge_seam(mesh,id,true);
        }
        if (result==HENKA_SUCCESS && !henka_authoring_mesh_validate(mesh))
            result=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (result==HENKA_SUCCESS) *out=mesh;
    else henka_authoring_mesh_destroy(mesh);
    return result;
}

static bool vegetation_capacity(const henka_authoring_mesh_desc* capacity,
    size_t vertices,size_t edges,size_t faces)
{
    return capacity->max_vertices>=vertices && capacity->max_edges>=edges &&
        capacity->max_faces>=faces && capacity->max_face_corners>=4U;
}

/* Compute exact topology demand before allocating any mesh or scratch.
 * A tube with N rim vertices and R rings has N*R rim vertices,
 * N*(2R-1) shell edges and N*(R-1) side faces. Larger planar
 * caps each add a pole, ceil(N/2) spokes and that many faces. */
static bool vegetation_tube_counts(size_t segments,size_t rings,
    henka_authoring_mesh_counts* out)
{
    const size_t cap_faces=segments==4U?1U:segments/2U+segments%2U;
    const size_t cap_spokes=segments==4U?0U:cap_faces;
    size_t spokes,faces;
    return henka_checked_size_multiply(segments,rings,&out->vertices) &&
        henka_checked_size_add(out->vertices,segments==4U?0U:2U,&out->vertices) &&
        henka_checked_size_multiply(segments,2U*rings-1U,&out->edges) &&
        henka_checked_size_multiply(2U,cap_spokes,&spokes) &&
        henka_checked_size_add(out->edges,spokes,&out->edges) &&
        henka_checked_size_multiply(segments,rings-1U,&out->faces) &&
        henka_checked_size_multiply(2U,cap_faces,&faces) &&
        henka_checked_size_add(out->faces,faces,&out->faces);
}

static bool vegetation_add_scaled(henka_authoring_mesh_counts* total,
    henka_authoring_mesh_counts part,size_t copies)
{
    size_t vertices,edges,faces;
    return henka_checked_size_multiply(part.vertices,copies,&vertices) &&
        henka_checked_size_multiply(part.edges,copies,&edges) &&
        henka_checked_size_multiply(part.faces,copies,&faces) &&
        henka_checked_size_add(total->vertices,vertices,&total->vertices) &&
        henka_checked_size_add(total->edges,edges,&total->edges) &&
        henka_checked_size_add(total->faces,faces,&total->faces);
}

henka_result henka_authoring_mesh_create_tree(const henka_authoring_mesh_desc* capacity,
    const henka_authoring_tree_desc* tree,henka_authoring_mesh** out_mesh)
{
    if (!out_mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh=NULL;
    if (!capacity || !tree || !vegetation_dimension(tree->height) ||
        !vegetation_dimension(tree->trunk_radius) || !vegetation_dimension(tree->crown_radius) ||
        tree->trunk_radius>tree->height*0.2f || tree->crown_radius<tree->trunk_radius ||
        tree->crown_radius>tree->height || tree->branches<1U ||
        tree->radial_segments<4U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t n=tree->radial_segments;
    henka_authoring_mesh_counts four={0},two={0},total={0};
    size_t scratch_count,scratch_bytes;
    if (!vegetation_tube_counts(n,4U,&four) ||
        !vegetation_tube_counts(n,2U,&two) ||
        !vegetation_add_scaled(&total,four,2U) ||
        !vegetation_add_scaled(&total,two,tree->branches) ||
        !vegetation_add_scaled(&total,four,tree->branches) ||
        !henka_checked_size_multiply(n,VEGETATION_PROFILE_RINGS,&scratch_count) ||
        !henka_checked_size_multiply(scratch_count,sizeof(henka_authoring_vertex_id),&scratch_bytes))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (!vegetation_capacity(capacity,total.vertices,total.edges,total.faces))
        return HENKA_ERROR_LIMIT;
    henka_authoring_mesh* mesh=NULL;
    henka_result result=henka_authoring_mesh_create(capacity,&mesh);
    if (result!=HENKA_SUCCESS) return result;
    henka_authoring_vertex_id small[VEGETATION_PROFILE_RINGS*VEGETATION_STACK_SEGMENTS];
    henka_authoring_vertex_id* ids=scratch_count<=sizeof(small)/sizeof(small[0])?small:henka_malloc(scratch_bytes);
    if (!ids) {henka_authoring_mesh_destroy(mesh);return HENKA_ERROR_OUT_OF_MEMORY;}
    uint32_t random=tree->seed;
    const float h=tree->height,r=tree->trunk_radius,crown=tree->crown_radius;
    const float lean_x=(vegetation_random(&random)-0.5f)*r;
    const float lean_z=(vegetation_random(&random)-0.5f)*r;
    const vegetation_ring trunk[4]={
        {{0,0,0},r,r},
        {{lean_x*0.32f,h*0.32f,lean_z*0.32f},r*0.8f,r*0.8f},
        {{lean_x*0.65f,h*0.65f,lean_z*0.65f},r*0.48f,r*0.48f},
        {{lean_x,h,lean_z},r*0.10f,r*0.10f}};
    result=vegetation_tube(mesh,trunk,4U,n,0,0U,ids);
    const float initial_angle=vegetation_random(&random)*2.0f*VEGETATION_PI;
    for (size_t i=0U;i<tree->branches && result==HENKA_SUCCESS;++i)
    {
        const float t=(float)i/(float)tree->branches;
        const float base_y=0.43f+0.42f*t+0.04f*vegetation_random(&random);
        const float angle=initial_angle+2.39996323f*(float)i+
            (vegetation_random(&random)-0.5f)*0.35f;
        const float length=crown*(0.65f+0.25f*vegetation_random(&random))*(1.0f-0.35f*t);
        const henka_vec3 start={lean_x*base_y,h*base_y,lean_z*base_y};
        const henka_vec3 end={start.x+cosf(angle)*length,
            start.y+h*(0.12f+0.06f*vegetation_random(&random)),start.z+sinf(angle)*length};
        const float br=r*(0.22f-0.09f*t);
        const vegetation_ring branch[2]={{start,br,br},{end,br*0.18f,br*0.18f}};
        result=vegetation_tube(mesh,branch,2U,n,0,0U,ids);
        if (result==HENKA_SUCCESS)
        {
            const float width=crown*(0.32f+0.16f*vegetation_random(&random));
            result=vegetation_lobe(mesh,end,width,width*0.7f,n,angle,ids);
        }
    }
    if (result==HENKA_SUCCESS)
        result=vegetation_lobe(mesh,(henka_vec3){lean_x,h,lean_z},crown*0.42f,
            crown*0.30f,n,initial_angle,ids);
    if (ids!=small) henka_free(ids);
    return vegetation_finish(mesh,capacity,result,out_mesh);
}

henka_result henka_authoring_mesh_create_grass(const henka_authoring_mesh_desc* capacity,
    const henka_authoring_grass_desc* grass,henka_authoring_mesh** out_mesh)
{
    if (!out_mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh=NULL;
    if (!capacity || !grass || !vegetation_dimension(grass->height) ||
        !vegetation_dimension(grass->blade_width) || !vegetation_dimension(grass->spread_radius) ||
        grass->blade_width>grass->height*0.4f || grass->spread_radius>grass->height*4.0f ||
        grass->blades<1U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh_counts blade_counts={0},total={0};
    if (!vegetation_tube_counts(4U,3U,&blade_counts) ||
        !vegetation_add_scaled(&total,blade_counts,grass->blades))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (!vegetation_capacity(capacity,total.vertices,total.edges,total.faces))
        return HENKA_ERROR_LIMIT;
    henka_authoring_mesh* mesh=NULL;
    henka_result result=henka_authoring_mesh_create(capacity,&mesh);
    if (result!=HENKA_SUCCESS) return result;
    henka_authoring_vertex_id ids[3U*4U];
    uint32_t random=grass->seed;
    for (size_t i=0U;i<grass->blades && result==HENKA_SUCCESS;++i)
    {
        const float angle=2.0f*VEGETATION_PI*vegetation_random(&random);
        const float radial=grass->spread_radius*sqrtf(vegetation_random(&random));
        const float x=cosf(angle)*radial,z=sinf(angle)*radial;
        const float height=grass->height*(0.55f+0.45f*vegetation_random(&random));
        const float width=grass->blade_width*(0.35f+0.15f*vegetation_random(&random));
        const float bend=height*(0.12f+0.22f*vegetation_random(&random));
        const float bx=cosf(angle)*bend,bz=sinf(angle)*bend;
        const vegetation_ring blade[3]={
            {{x,0,z},width,width*0.07f},
            {{x+bx*0.25f,height*0.55f,z+bz*0.25f},width*0.65f,width*0.045f},
            {{x+bx,height,z+bz},width*0.035f,width*0.02f}};
        result=vegetation_tube(mesh,blade,3U,4U,
            2.0f*VEGETATION_PI*vegetation_random(&random),0U,ids);
    }
    return vegetation_finish(mesh,capacity,result,out_mesh);
}
