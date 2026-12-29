#ifndef HENKA_AUTHORING_RING_CAP_H
#define HENKA_AUTHORING_RING_CAP_H

#include <henka/authoring_mesh.h>
#include <henka/core.h>
#include <math.h>

/* Convex planar ring closure. Three/four rim vertices are already one
 * logical polygon; larger rims pair the old fan sectors into true quads.
 * An odd rim requires one triangle. Radial UVs preserve an independent
 * planar cap chart. The caller owns the candidate and handles rollback. */
static inline henka_vec2 henka_authoring_ring_cap_uv(size_t i,size_t segments)
{
    const float a=2.0f*HENKA_PI*(float)i/(float)segments;
    return (henka_vec2){0.5f+0.5f*cosf(a),0.5f+0.5f*sinf(a)};
}

static inline henka_result henka_authoring_ring_cap_add_face(henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* ids,const henka_vec2* uv,size_t count,uint32_t region)
{
    henka_authoring_face_id face;
    henka_result r=henka_authoring_mesh_add_face(mesh,ids,count,region,false,&face);
    for (size_t i=0U;i<count && r==HENKA_SUCCESS;++i)
        r=henka_authoring_mesh_set_face_corner_uv(mesh,face,i,uv[i]);
    return r;
}

static inline henka_result henka_authoring_ring_cap(henka_authoring_mesh* mesh,
    const henka_authoring_vertex_id* ring,size_t segments,henka_vec3 center,
    bool reverse,uint32_t region)
{
    if (!mesh || !ring || segments<3U) return HENKA_ERROR_INVALID_ARGUMENT;
    if (segments<=4U)
    {
        henka_authoring_vertex_id face[4];henka_vec2 uv[4];
        for (size_t j=0U;j<segments;++j)
        {
            const size_t k=reverse?(segments-j)%segments:j;
            face[j]=ring[k];uv[j]=henka_authoring_ring_cap_uv(k,segments);
        }
        return henka_authoring_ring_cap_add_face(mesh,face,uv,segments,region);
    }
    henka_authoring_vertex_id pole;
    henka_result r=henka_authoring_mesh_add_vertex(mesh,center,(henka_vec2){0.5f,0.5f},region,&pole);
    for (size_t j=0U;j<segments && r==HENKA_SUCCESS;j+=2U)
    {
        const size_t count=j+1U<segments?4U:3U;
        henka_authoring_vertex_id face[4]={pole};henka_vec2 uv[4]={{0.5f,0.5f}};
        for (size_t k=1U;k<count;++k)
        {
            const size_t rim=(j+(reverse?count-1U-k:k-1U))%segments;
            face[k]=ring[rim];uv[k]=henka_authoring_ring_cap_uv(rim,segments);
        }
        r=henka_authoring_ring_cap_add_face(mesh,face,uv,count,region);
    }
    return r;
}

#endif
