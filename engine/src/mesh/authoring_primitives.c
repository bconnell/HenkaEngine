#include <henka/authoring_modeling.h>

#include <math.h>
#include <stdint.h>
#include <henka/core.h>
#include <henka/memory.h>
#include "../core/checked.h"
#include "authoring_ring_cap.h"

/* Native editable topology, not renderer-only tessellation. Ring vertices
 * are shared across seams, while each face owns its corner UV coordinates. */
typedef struct primitive_profile_point
{
    float radius;
    float height;
    float v;
} primitive_profile_point;

static bool primitive_positive(float v)
{
    return isfinite(v) && v>0.0f;
}

static henka_result primitive_face(henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* ids,const henka_vec2* uv,size_t count,bool smooth)
{
    henka_authoring_face_id face;
    henka_result r=henka_authoring_mesh_add_face(mesh,ids,count,0U,smooth,&face);
    for (size_t i=0;i<count && r==HENKA_SUCCESS;++i)
        r=henka_authoring_mesh_set_face_corner_uv(mesh,face,i,uv[i]);
    return r;
}

static henka_result primitive_finish(henka_authoring_mesh* mesh,henka_result r,
    henka_authoring_mesh** out)
{
    if (r==HENKA_SUCCESS && !henka_authoring_mesh_validate(mesh)) r=HENKA_ERROR_INVALID_STATE;
    if (r!=HENKA_SUCCESS) henka_authoring_mesh_destroy(mesh);
    else *out=mesh;
    return r;
}

static henka_result primitive_mark_edges(henka_authoring_mesh* mesh,henka_result r)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    /* Persist explicit seam and hard-edge intent. Geometry remains shared. */
    for (size_t i=0;i<d.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,id);
        if (!e || e->face_count!=2U) continue;
        const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,e->faces[0]);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(mesh,e->faces[1]);
        if (!a || !b) {r=HENKA_ERROR_INVALID_STATE;break;}
        bool seam=false;
        for (size_t k=0;k<2U;++k)
        {
            size_t ia=0,ib=0;
            while (ia<a->corner_count && a->vertices[ia]!=e->vertices[k]) ++ia;
            while (ib<b->corner_count && b->vertices[ib]!=e->vertices[k]) ++ib;
            if (ia==a->corner_count || ib==b->corner_count) {r=HENKA_ERROR_INVALID_STATE;break;}
            if (fabsf(a->uvs[ia].x-b->uvs[ib].x)>1e-5f ||
                fabsf(a->uvs[ia].y-b->uvs[ib].y)>1e-5f) seam=true;
        }
        if (r==HENKA_SUCCESS && seam) r=henka_authoring_mesh_set_edge_seam(mesh,id,true);
        if (r==HENKA_SUCCESS && a->smooth!=b->smooth) r=henka_authoring_mesh_set_edge_hard(mesh,id,true);
    }
    return r;
}

henka_result henka_authoring_mesh_create_grid(const henka_authoring_mesh_desc* desc,
    float width,float depth,size_t columns,size_t rows,henka_authoring_mesh** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!primitive_positive(width) || !primitive_positive(depth) || !columns || !rows)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t nx,nz,vertices,faces,horizontal,vertical,edges;
    if (!henka_checked_size_add(columns,1U,&nx) || !henka_checked_size_add(rows,1U,&nz) ||
        !henka_checked_size_multiply(nx,nz,&vertices) ||
        !henka_checked_size_multiply(columns,rows,&faces) ||
        !henka_checked_size_multiply(columns,nz,&horizontal) ||
        !henka_checked_size_multiply(rows,nx,&vertical) ||
        !henka_checked_size_add(horizontal,vertical,&edges))
        return HENKA_ERROR_LIMIT;
    henka_authoring_mesh* mesh=NULL;
    henka_result r=henka_authoring_mesh_create(desc,&mesh);
    if (r!=HENKA_SUCCESS) return r;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    if (vertices>d.max_vertices || edges>d.max_edges || faces>d.max_faces || d.max_face_corners<4U)
        return primitive_finish(mesh,HENKA_ERROR_LIMIT,out);
    henka_authoring_vertex_id* ids=henka_calloc(vertices,sizeof(*ids));
    if (!ids) return primitive_finish(mesh,HENKA_ERROR_OUT_OF_MEMORY,out);
    for (size_t z=0;z<nz && r==HENKA_SUCCESS;++z)
        for (size_t x=0;x<nx && r==HENKA_SUCCESS;++x)
        {
            const float u=(float)x/(float)columns,v=(float)z/(float)rows;
            r=henka_authoring_mesh_add_vertex(mesh,
                (henka_vec3){(u-0.5f)*width,0,(v-0.5f)*depth},(henka_vec2){u,v},0U,&ids[z*nx+x]);
        }
    for (size_t z=0;z<rows && r==HENKA_SUCCESS;++z)
        for (size_t x=0;x<columns && r==HENKA_SUCCESS;++x)
        {
            const henka_authoring_vertex_id quad[4]={ids[z*nx+x],ids[(z+1U)*nx+x],
                ids[(z+1U)*nx+x+1U],ids[z*nx+x+1U]};
            const float u=(float)x/(float)columns,u1=(float)(x+1U)/(float)columns;
            const float v=(float)z/(float)rows,v1=(float)(z+1U)/(float)rows;
            const henka_vec2 uv[4]={{u,v},{u,v1},{u1,v1},{u1,v}};
            r=primitive_face(mesh,quad,uv,4U,false);
        }
    henka_free(ids);
    return primitive_finish(mesh,r,out);
}

static henka_result primitive_revolve_requirements(const henka_authoring_mesh_desc* desc,
    size_t rings,size_t segments,bool closed,bool flat_caps,size_t* out_ring_vertices)
{
    if (!desc || !out_ring_vertices) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t vertices,faces,edges,ring_vertices;
    if (!henka_checked_size_multiply(rings,segments,&ring_vertices) ||
        !henka_checked_size_multiply(ring_vertices,2U,&edges)) return HENKA_ERROR_LIMIT;
    vertices=ring_vertices;faces=ring_vertices;
    if (!closed)
    {
        if (flat_caps)
        {
            const size_t cap_faces=segments<=4U?1U:segments/2U+segments%2U;
            const size_t spokes=segments<=4U?0U:cap_faces;
            size_t both_faces,both_spokes;
            if (!henka_checked_size_add(vertices,segments<=4U?0U:2U,&vertices) ||
                !henka_checked_size_multiply(cap_faces,2U,&both_faces) ||
                !henka_checked_size_multiply(spokes,2U,&both_spokes) ||
                !henka_checked_size_add(faces-segments,both_faces,&faces) ||
                !henka_checked_size_add(edges-segments,both_spokes,&edges))
                return HENKA_ERROR_LIMIT;
        }
        else if (!henka_checked_size_add(vertices,2U,&vertices) ||
                 !henka_checked_size_add(faces,segments,&faces) ||
                 !henka_checked_size_add(edges,segments,&edges)) return HENKA_ERROR_LIMIT;
    }
    if (vertices>desc->max_vertices || faces>desc->max_faces ||
        edges>desc->max_edges || desc->max_face_corners<4U) return HENKA_ERROR_LIMIT;
    *out_ring_vertices=ring_vertices;
    return HENKA_SUCCESS;
}

/* A closed profile creates a genus-one surface. An open profile
 * closes with two actual shared poles, not degenerate collapsed quads. */
static henka_result primitive_revolve(const henka_authoring_mesh_desc* desc,
    const primitive_profile_point* profile,size_t rings,size_t segments,
    bool closed,bool tube,float bottom,float top,henka_authoring_mesh** out)
{
    size_t ring_vertices;
    henka_result r=primitive_revolve_requirements(desc,rings,segments,closed,!closed&&tube,&ring_vertices);
    if (r!=HENKA_SUCCESS) return r;
    henka_authoring_mesh* mesh=NULL;
    r=henka_authoring_mesh_create(desc,&mesh);
    if (r!=HENKA_SUCCESS) return r;
    henka_authoring_vertex_id* ids=henka_calloc(ring_vertices,sizeof(*ids));
    if (!ids) return primitive_finish(mesh,HENKA_ERROR_OUT_OF_MEMORY,out);
    for (size_t j=0;j<rings && r==HENKA_SUCCESS;++j)
        for (size_t i=0;i<segments && r==HENKA_SUCCESS;++i)
        {
            const float u=(float)i/(float)segments;
            const float angle=2.0f*HENKA_PI*u;
            const henka_vec3 p={profile[j].radius*cosf(angle),profile[j].height,
                profile[j].radius*sinf(angle)};
            r=henka_authoring_mesh_add_vertex(mesh,p,(henka_vec2){u,profile[j].v},0U,&ids[j*segments+i]);
        }
    for (size_t j=0;j<(closed?rings:rings-1U) && r==HENKA_SUCCESS;++j)
        for (size_t i=0;i<segments && r==HENKA_SUCCESS;++i)
        {
            const size_t next=(i+1U)%segments,next_ring=(j+1U)%rings;
            const float u=(float)i/(float)segments,u1=(float)(i+1U)/(float)segments;
            const float v=profile[j].v,v1=next_ring?profile[next_ring].v:1.0f;
            const henka_authoring_vertex_id quad[4]={ids[j*segments+i],ids[next_ring*segments+i],
                ids[next_ring*segments+next],ids[j*segments+next]};
            const henka_vec2 uv[4]={{u,v},{u,v1},{u1,v1},{u1,v}};
            r=primitive_face(mesh,quad,uv,4U,!tube || j%2U==0U);
        }
    if (!closed && tube && r==HENKA_SUCCESS)
    {
        /* The vessel floor and base are flat caps, not curved poles. */
        r=henka_authoring_ring_cap(mesh,ids,segments,(henka_vec3){0,bottom,0},false,0U);
        if (r==HENKA_SUCCESS)
            r=henka_authoring_ring_cap(mesh,&ids[(rings-1U)*segments],segments,(henka_vec3){0,top,0},true,0U);
    }
    else if (!closed && r==HENKA_SUCCESS)
    {
        henka_authoring_vertex_id low=0U,high=0U;
        r=henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,bottom,0},
            (henka_vec2){0.5f,0},0U,&low);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,top,0},
            (henka_vec2){0.5f,1},0U,&high);
        for (size_t i=0;i<segments && r==HENKA_SUCCESS;++i)
        {
            const size_t next=(i+1U)%segments;
            const float u=(float)i/(float)segments,u1=(float)(i+1U)/(float)segments;
            const henka_authoring_vertex_id lower[3]={low,ids[i],ids[next]};
            const henka_vec2 uv0[3]={{(u+u1)*0.5f,0},{u,profile[0].v},{u1,profile[0].v}};
            const henka_authoring_vertex_id upper[3]={ids[(rings-1U)*segments+i],high,ids[(rings-1U)*segments+next]};
            const henka_vec2 uv1[3]={{u,profile[rings-1U].v},{(u+u1)*0.5f,1},{u1,profile[rings-1U].v}};
            r=primitive_face(mesh,lower,uv0,3U,!tube);
            if (r==HENKA_SUCCESS) r=primitive_face(mesh,upper,uv1,3U,!tube);
        }
    }
    r=primitive_mark_edges(mesh,r);
    henka_free(ids);
    return primitive_finish(mesh,r,out);
}

henka_result henka_authoring_mesh_create_cone_rings(const henka_authoring_mesh_desc* desc,
    float radius,float height,size_t segments,size_t rings,henka_authoring_mesh** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!desc || !primitive_positive(radius) || !primitive_positive(height) ||
        segments<3U || rings==0U) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t ring_vertices,vertices,edges,faces;
    const size_t cap_faces=segments<=4U?1U:segments/2U+segments%2U;
    const size_t spokes=segments<=4U?0U:cap_faces;
    if (!henka_checked_size_multiply(rings,segments,&ring_vertices) ||
        !henka_checked_size_add(ring_vertices,segments<=4U?1U:2U,&vertices) ||
        !henka_checked_size_multiply(ring_vertices,2U,&edges) ||
        !henka_checked_size_add(edges,spokes,&edges) ||
        !henka_checked_size_add(ring_vertices,cap_faces,&faces) ||
        vertices>desc->max_vertices || edges>desc->max_edges ||
        faces>desc->max_faces || desc->max_face_corners<4U) return HENKA_ERROR_LIMIT;
    henka_authoring_mesh* mesh=NULL;
    henka_result r=henka_authoring_mesh_create(desc,&mesh);
    if (r!=HENKA_SUCCESS)return r;
    henka_authoring_vertex_id* ids=henka_calloc(ring_vertices,sizeof(*ids));
    if (!ids) return primitive_finish(mesh,HENKA_ERROR_OUT_OF_MEMORY,out);
    const float half=height*.5f;
    for(size_t j=0U;j<rings && r==HENKA_SUCCESS;++j)
        for(size_t i=0U;i<segments && r==HENKA_SUCCESS;++i)
        {
            const float u=(float)i/(float)segments,v=(float)j/(float)rings;
            const float a=2.0f*HENKA_PI*u,rr=radius*(1.0f-v);
            if (!(rr>0.0f)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
            r=henka_authoring_mesh_add_vertex(mesh,
                (henka_vec3){rr*cosf(a),-half+height*v,rr*sinf(a)},(henka_vec2){u,v},0U,&ids[j*segments+i]);
        }
    for(size_t j=0U;j+1U<rings && r==HENKA_SUCCESS;++j)
        for(size_t i=0U;i<segments && r==HENKA_SUCCESS;++i)
        {
            const size_t k=(i+1U)%segments;
            const float u=(float)i/(float)segments,u1=(float)(i+1U)/(float)segments;
            const float v=(float)j/(float)rings,v1=(float)(j+1U)/(float)rings;
            const henka_authoring_vertex_id face[4]={ids[j*segments+i],ids[(j+1U)*segments+i],
                ids[(j+1U)*segments+k],ids[j*segments+k]};
            const henka_vec2 uv[4]={{u,v},{u,v1},{u1,v1},{u1,v}};
            r=primitive_face(mesh,face,uv,4U,true);
        }
    henka_authoring_vertex_id apex = HENKA_AUTHORING_INVALID_ID;
    if (r==HENKA_SUCCESS)
        r=henka_authoring_mesh_add_vertex(mesh,(henka_vec3){0,half,0},(henka_vec2){.5f,1},0U,&apex);
    for(size_t i=0U;i<segments && r==HENKA_SUCCESS;++i)
    {
        const size_t k=(i+1U)%segments,base=(rings-1U)*segments;
        const float u=(float)i/(float)segments,u1=(float)(i+1U)/(float)segments,v=(float)(rings-1U)/(float)rings;
        const henka_authoring_vertex_id face[3]={ids[base+i],apex,ids[base+k]};
        const henka_vec2 uv[3]={{u,v},{(u+u1)*.5f,1},{u1,v}};
        r=primitive_face(mesh,face,uv,3U,true);
    }
    if (r==HENKA_SUCCESS) r=henka_authoring_ring_cap(mesh,ids,segments,(henka_vec3){0,-half,0},false,0U);
    if (r==HENKA_SUCCESS)
    {
        /* Validate every face normal to reject numeric collapsed rings. */
        const size_t count=henka_authoring_mesh_get_counts(mesh).faces;
        for(size_t i=0U;i<count && r==HENKA_SUCCESS;++i)
        {
            henka_authoring_face_id id;henka_vec3 normal;
            r=henka_authoring_mesh_get_face_id_at(mesh,i,&id);
            if (r==HENKA_SUCCESS) r=henka_authoring_mesh_get_face_normal(mesh,id,&normal);
        }
    }
    r=primitive_mark_edges(mesh,r);
    henka_free(ids);
    return primitive_finish(mesh,r,out);
}

henka_result henka_authoring_mesh_create_vessel(const henka_authoring_mesh_desc* desc,
    float foot_radius,float rim_radius,float height,float thickness,size_t segments,
    henka_authoring_mesh** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!primitive_positive(foot_radius) || !primitive_positive(rim_radius) ||
        !primitive_positive(height) || !primitive_positive(thickness) ||
        thickness>=height || thickness>=foot_radius || thickness>=rim_radius || segments<3U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const float half=height*0.5f;
    const float floor_y=thickness-half;
    const float inside_rim=rim_radius-thickness;
    if (!(floor_y>-half && floor_y<half && inside_rim<rim_radius))
        return HENKA_ERROR_NUMERIC_RANGE;
    const double fraction=((double)floor_y+half)/(2.0*(double)half);
    const double outside=(1.0-fraction)*foot_radius+fraction*rim_radius;
    const float inside_foot=(float)(outside-thickness);
    if (!(inside_foot>0 && inside_foot<outside)) return HENKA_ERROR_NUMERIC_RANGE;
    /* Follow the cross section from the underside across the lip and back
     * down into the cavity. The two axis poles are separated by the floor. */
    const primitive_profile_point profile[]={
        {foot_radius,-half,0.125f},{rim_radius,half,0.4375f},
        {inside_rim,half,0.5625f},{inside_foot,floor_y,0.875f}};
    return primitive_revolve(desc,profile,4U,segments,false,true,-half,floor_y,out);
}

henka_result henka_authoring_mesh_create_tube(const henka_authoring_mesh_desc* desc,
    float outer_radius,float inner_radius,float height,size_t segments,henka_authoring_mesh** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!primitive_positive(outer_radius) || !primitive_positive(inner_radius) ||
        !primitive_positive(height) || inner_radius>=outer_radius || segments<3U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const float h=height*0.5f;
    const primitive_profile_point profile[4]={{outer_radius,-h,0},{outer_radius,h,0.25f},
        {inner_radius,h,0.5f},{inner_radius,-h,0.75f}};
    return primitive_revolve(desc,profile,4U,segments,true,true,0,0,out);
}

henka_result henka_authoring_mesh_create_torus(const henka_authoring_mesh_desc* desc,
    float major_radius,float minor_radius,size_t segments,size_t ring_segments,henka_authoring_mesh** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!primitive_positive(major_radius) || !primitive_positive(minor_radius) ||
        minor_radius>=major_radius || segments<3U || ring_segments<3U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t ring_vertices,bytes;
    const henka_result preflight=primitive_revolve_requirements(desc,ring_segments,segments,true,false,&ring_vertices);
    if (preflight!=HENKA_SUCCESS) return preflight;
    if (!henka_checked_size_multiply(ring_segments,sizeof(primitive_profile_point),&bytes))
        return HENKA_ERROR_LIMIT;
    primitive_profile_point* profile=henka_malloc(bytes);
    if (!profile) return HENKA_ERROR_OUT_OF_MEMORY;
    for (size_t i=0;i<ring_segments;++i)
    {
        const float v=(float)i/(float)ring_segments,angle=2.0f*HENKA_PI*v;
        profile[i]=(primitive_profile_point){major_radius+minor_radius*cosf(angle),minor_radius*sinf(angle),v};
    }
    const henka_result r=primitive_revolve(desc,profile,ring_segments,segments,true,false,0,0,out);
    henka_free(profile);
    return r;
}

henka_result henka_authoring_mesh_create_capsule(const henka_authoring_mesh_desc* desc,
    float radius,float cylinder_height,size_t segments,size_t hemisphere_segments,henka_authoring_mesh** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    if (!primitive_positive(radius) || !primitive_positive(cylinder_height) ||
        segments<3U || hemisphere_segments<2U) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t rings,ring_vertices,bytes;
    if (!henka_checked_size_multiply(hemisphere_segments,2U,&rings)) return HENKA_ERROR_LIMIT;
    const henka_result preflight=primitive_revolve_requirements(desc,rings,segments,false,false,&ring_vertices);
    if (preflight!=HENKA_SUCCESS) return preflight;
    if (!henka_checked_size_multiply(rings,sizeof(primitive_profile_point),&bytes))
        return HENKA_ERROR_LIMIT;
    primitive_profile_point* profile=henka_malloc(bytes);
    if (!profile) return HENKA_ERROR_OUT_OF_MEMORY;
    const float h=cylinder_height*0.5f,total=2.0f*(h+radius);
    if (!isfinite(total)) {henka_free(profile);return HENKA_ERROR_INVALID_ARGUMENT;}
    for (size_t j=0;j<hemisphere_segments;++j)
    {
        const float a=(float)(j+1U)/(float)hemisphere_segments*HENKA_PI*0.5f;
        const float y=-h-radius*cosf(a);
        profile[j]=(primitive_profile_point){radius*sinf(a),y,(y+h+radius)/total};
        profile[rings-1U-j]=(primitive_profile_point){radius*sinf(a),-y,(-y+h+radius)/total};
    }
    const henka_result r=primitive_revolve(desc,profile,rings,segments,false,false,-h-radius,h+radius,out);
    henka_free(profile);
    return r;
}
