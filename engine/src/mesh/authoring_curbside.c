#include <henka/authoring_curbside.h>
#include <henka/authoring_uv.h>
#include <float.h>
#include <math.h>

/* Counter-clockwise section, viewed from +Z. The two extra bottom
 * vertices and the road-height curb vertex partition the cap into convex
 * faces that share their edges. No overlapping cuboid sub-meshes exist. */
enum { CURBSIDE_RING = 9, CURBSIDE_FACE_COUNT = 17, CURBSIDE_EDGE_COUNT = 33 };

typedef struct curbside_profile
{
    henka_vec2 xy[CURBSIDE_RING];
    float lengths[CURBSIDE_RING];
    float half_length;
} curbside_profile;

henka_authoring_mesh_desc henka_authoring_curbside_requirements(void)
{
    return (henka_authoring_mesh_desc){2U * CURBSIDE_RING, CURBSIDE_EDGE_COUNT,
        CURBSIDE_FACE_COUNT, 4U};
}

static bool positive(float v)
{
    return isfinite(v) && v > 0.0f;
}

static henka_result make_profile(const henka_authoring_curbside_desc* d,curbside_profile* p)
{
    if (!d || !p || !positive(d->length) || !positive(d->road_width) ||
        !positive(d->curb_width) || !positive(d->sidewalk_width) ||
        !positive(d->curb_height) || !positive(d->foundation_depth) ||
        !isfinite(d->sidewalk_rise))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const double outer_x=(double)d->curb_width+d->sidewalk_width;
    const double outer_y=(double)d->curb_height+d->sidewalk_rise;
    if (!(outer_y>0.0)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (outer_x+d->road_width>FLT_MAX ||
        fmax(outer_y,d->curb_height)+d->foundation_depth>FLT_MAX)
        return HENKA_ERROR_NUMERIC_RANGE;
    const float right=(float)outer_x,walk=(float)outer_y;
    const float z=d->length*0.5f;
    if (!(right>d->curb_width) || !(walk>0.0f) || !(z>0.0f) || (double)z*2.0!=(double)d->length)
        return HENKA_ERROR_NUMERIC_RANGE;
    /* A non-zero requested crossfall must not silently collapse when
     * converted to the native position format. */
    if (d->sidewalk_rise!=0.0f && walk==d->curb_height)
        return HENKA_ERROR_NUMERIC_RANGE;
    *p=(curbside_profile){
        {{-d->road_width,-d->foundation_depth},{0,-d->foundation_depth},
         {d->curb_width,-d->foundation_depth},{right,-d->foundation_depth},
         {right,walk},{d->curb_width,d->curb_height},{0,d->curb_height},
         {0,0},{-d->road_width,0}},
        {0},z};
    for(size_t i=0U;i<CURBSIDE_RING;++i)
    {
        const henka_vec2 a=p->xy[i],b=p->xy[(i+1U)%CURBSIDE_RING];
        const double span=hypot((double)b.x-a.x,(double)b.y-a.y);
        if (!(span>0.0) || !isfinite(span) || span>FLT_MAX)
            return HENKA_ERROR_NUMERIC_RANGE;
        p->lengths[i]=(float)span;
        if (!(p->lengths[i]>0.0f)) return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_curbside_connectors(const henka_authoring_curbside_desc* section,
    henka_vec3* out_start,henka_vec3* out_end)
{
    if (!out_start || !out_end || out_start==out_end) return HENKA_ERROR_INVALID_ARGUMENT;
    curbside_profile profile;
    const henka_result result=make_profile(section,&profile);
    if (result!=HENKA_SUCCESS) return result;
    *out_start=(henka_vec3){0,0,-profile.half_length};
    *out_end=(henka_vec3){0,0,profile.half_length};
    return HENKA_SUCCESS;
}

static henka_result add_face(henka_authoring_mesh* mesh,const henka_authoring_vertex_id* ids,
    const henka_vec2* uv,size_t count,uint32_t region)
{
    henka_authoring_face_id face;
    henka_result result=henka_authoring_mesh_add_face(mesh,ids,count,region,false,&face);
    for(size_t i=0U;i<count && result==HENKA_SUCCESS;++i)
        result=henka_authoring_mesh_set_face_corner_uv(mesh,face,i,uv[i]);
    return result;
}

static henka_result add_caps(henka_authoring_mesh* mesh,const curbside_profile* p,
    const henka_authoring_vertex_id* ring,bool reverse)
{
    /* Convex cap pieces: road, lower curb, upper curb, sidewalk. A diagonal
     * from 7 to 5 splits the curb without a collinear polygon fan corner. */
    static const unsigned int pieces[4][4]={{0,1,7,8},{1,2,5,7},{5,6,7,0},{2,3,4,5}};
    static const size_t corners[4]={4U,4U,3U,4U};
    static const uint32_t regions[4]={HENKA_CURBSIDE_REGION_ROAD,HENKA_CURBSIDE_REGION_CURB,
        HENKA_CURBSIDE_REGION_CURB,HENKA_CURBSIDE_REGION_SIDEWALK};
    henka_result result=HENKA_SUCCESS;
    for(size_t i=0U;i<4U && result==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id ids[4];henka_vec2 uv[4];
        for(size_t j=0U;j<corners[i];++j)
        {
            const size_t index=pieces[i][reverse?corners[i]-1U-j:j];
            ids[j]=ring[index];uv[j]=p->xy[index];
        }
        result=add_face(mesh,ids,uv,corners[i],regions[i]);
    }
    return result;
}

static henka_result finish(henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_counts count=henka_authoring_mesh_get_counts(mesh);
    if (count.vertices!=2U*CURBSIDE_RING || count.edges!=CURBSIDE_EDGE_COUNT ||
        count.faces!=CURBSIDE_FACE_COUNT || !henka_authoring_mesh_validate(mesh))
        return HENKA_ERROR_INVALID_ARGUMENT;
    /* Validate the actual render triangles, not only the polygon normals.
     * This rejects a representationally collapsed or folded cap/side. */
    for(size_t i=0U;i<count.faces;++i)
    {
        henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        henka_vec3 n;
        if(!f || henka_authoring_mesh_get_face_normal(mesh,id,&n)!=HENKA_SUCCESS)
            return HENKA_ERROR_NUMERIC_RANGE;
        const henka_authoring_vertex* a=henka_authoring_mesh_get_vertex(mesh,f->vertices[0]);
        if(!a)return HENKA_ERROR_INVALID_ARGUMENT;
        for(size_t j=1U;j+1U<f->corner_count;++j)
        {
            const henka_authoring_vertex *b=henka_authoring_mesh_get_vertex(mesh,f->vertices[j]),
                *c=henka_authoring_mesh_get_vertex(mesh,f->vertices[j+1U]);
            if(!b||!c)return HENKA_ERROR_INVALID_ARGUMENT;
            const double ux=(double)b->position.x-a->position.x,uy=(double)b->position.y-a->position.y,
                uz=(double)b->position.z-a->position.z;
            const double vx=(double)c->position.x-a->position.x,vy=(double)c->position.y-a->position.y,
                vz=(double)c->position.z-a->position.z;
            const double alignment=(uy*vz-uz*vy)*n.x+(uz*vx-ux*vz)*n.y+(ux*vy-uy*vx)*n.z;
            if(!isfinite(alignment)||!(alignment>0.0))return HENKA_ERROR_NUMERIC_RANGE;
        }
    }
    for(size_t i=0U;i<count.edges;++i)
    {
        henka_authoring_edge_id id;
        if(henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,id);
        if(!e || e->face_count!=2U)return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,e->faces[0]);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(mesh,e->faces[1]);
        henka_vec3 an,bn;
        if(!a||!b || henka_authoring_mesh_get_face_normal(mesh,a->id,&an)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_normal(mesh,b->id,&bn)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_ARGUMENT;
        const bool seam=henka_authoring_mesh_faces_share_uv_seam(mesh,a->id,b->id);
        const bool hard=henka_vec3_dot(an,bn)<1.0f-1e-6f;
        henka_result result=hard?henka_authoring_mesh_set_edge_hard(mesh,id,true):HENKA_SUCCESS;
        if(result==HENKA_SUCCESS && seam)result=henka_authoring_mesh_set_edge_seam(mesh,id,true);
        if(result!=HENKA_SUCCESS)return result;
    }
    return henka_authoring_mesh_validate(mesh)?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_authoring_mesh_create_curbside(const henka_authoring_mesh_desc* capacity,
    const henka_authoring_curbside_desc* section,henka_authoring_mesh** out_mesh)
{
    if(!out_mesh)return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh=NULL;
    if(!capacity)return HENKA_ERROR_INVALID_ARGUMENT;
    curbside_profile profile;
    henka_result result=make_profile(section,&profile);
    if(result!=HENKA_SUCCESS)return result;
    const henka_authoring_mesh_desc minimum=henka_authoring_curbside_requirements();
    if(capacity->max_vertices<minimum.max_vertices || capacity->max_edges<minimum.max_edges ||
        capacity->max_faces<minimum.max_faces || capacity->max_face_corners<minimum.max_face_corners)
        return HENKA_ERROR_LIMIT;
    henka_authoring_mesh* mesh=NULL;
    result=henka_authoring_mesh_create(capacity,&mesh);
    henka_authoring_vertex_id ids[2][CURBSIDE_RING];
    for(size_t ring=0U;ring<2U && result==HENKA_SUCCESS;++ring)
        for(size_t i=0U;i<CURBSIDE_RING && result==HENKA_SUCCESS;++i)
        {
            const henka_vec2 xy=profile.xy[i];
            result=henka_authoring_mesh_add_vertex(mesh,
                (henka_vec3){xy.x,xy.y,ring?profile.half_length:-profile.half_length},
                xy,HENKA_CURBSIDE_REGION_FOUNDATION,&ids[ring][i]);
        }
    static const uint32_t regions[CURBSIDE_RING]={HENKA_CURBSIDE_REGION_FOUNDATION,
        HENKA_CURBSIDE_REGION_FOUNDATION,HENKA_CURBSIDE_REGION_FOUNDATION,
        HENKA_CURBSIDE_REGION_FOUNDATION,HENKA_CURBSIDE_REGION_SIDEWALK,
        HENKA_CURBSIDE_REGION_CURB,HENKA_CURBSIDE_REGION_CURB,HENKA_CURBSIDE_REGION_ROAD,
        HENKA_CURBSIDE_REGION_FOUNDATION};
    for(size_t i=0U;i<CURBSIDE_RING && result==HENKA_SUCCESS;++i)
    {
        const size_t j=(i+1U)%CURBSIDE_RING;
        const henka_authoring_vertex_id face[4]={ids[0][i],ids[0][j],ids[1][j],ids[1][i]};
        const float u=profile.lengths[i],v=profile.half_length*2.0f;
        const henka_vec2 uv[4]={{0,0},{u,0},{u,v},{0,v}};
        result=add_face(mesh,face,uv,4U,regions[i]);
    }
    if(result==HENKA_SUCCESS)result=add_caps(mesh,&profile,ids[0],true);
    if(result==HENKA_SUCCESS)result=add_caps(mesh,&profile,ids[1],false);
    if(result==HENKA_SUCCESS)result=finish(mesh);
    if(result==HENKA_SUCCESS)*out_mesh=mesh;
    else henka_authoring_mesh_destroy(mesh);
    return result;
}
