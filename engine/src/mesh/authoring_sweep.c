#include <henka/authoring_sweep.h>
#include <henka/memory.h>
#include <float.h>
#include <math.h>
#include "../core/checked.h"

typedef struct sweep_vector { double x, y, z; } sweep_vector;
typedef struct sweep_frame { sweep_vector tangent, u, v; float arc; } sweep_frame;

static sweep_vector sweep_from(henka_vec3 value)
{ return (sweep_vector){value.x,value.y,value.z}; }

static sweep_vector sweep_sub(sweep_vector a,sweep_vector b)
{ return (sweep_vector){a.x-b.x,a.y-b.y,a.z-b.z}; }

static sweep_vector sweep_add(sweep_vector a,sweep_vector b)
{ return (sweep_vector){a.x+b.x,a.y+b.y,a.z+b.z}; }

static sweep_vector sweep_scale(sweep_vector a,double s)
{ return (sweep_vector){a.x*s,a.y*s,a.z*s}; }

static double sweep_dot(sweep_vector a,sweep_vector b)
{ return a.x*b.x+a.y*b.y+a.z*b.z; }

static sweep_vector sweep_cross(sweep_vector a,sweep_vector b)
{ return (sweep_vector){a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }

static double sweep_length(sweep_vector a)
{ return hypot(hypot(a.x,a.y),a.z); }

static bool sweep_unit(sweep_vector a,sweep_vector* out)
{
    const double length=sweep_length(a);
    if (!(length>0.0) || !isfinite(length)) return false;
    *out=sweep_scale(a,1.0/length);
    return true;
}

static bool sweep_finite(henka_vec3 p)
{ return isfinite(p.x)&&isfinite(p.y)&&isfinite(p.z); }

static bool sweep_store(sweep_vector a,henka_vec3* out)
{
    if (!isfinite(a.x)||!isfinite(a.y)||!isfinite(a.z)||
        fabs(a.x)>FLT_MAX||fabs(a.y)>FLT_MAX||fabs(a.z)>FLT_MAX) return false;
    *out=(henka_vec3){(float)a.x,(float)a.y,(float)a.z};
    return true;
}

henka_result henka_authoring_profile_sweep_requirements(size_t profile_count,
    size_t path_count,bool capped,henka_authoring_mesh_desc* out,size_t* out_pair_budget)
{
    if (out) *out=(henka_authoring_mesh_desc){0};
    if (out_pair_budget) *out_pair_budget=0U;
    if (!out||!out_pair_budget||profile_count<3U||path_count<2U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t vertices,sides,edges,faces,pairs,storage;
    if (!henka_checked_size_multiply(profile_count,path_count,&vertices)||
        !henka_checked_size_multiply(profile_count,path_count-1U,&sides)||
        !henka_checked_size_add(vertices,sides,&edges)||
        !henka_checked_size_add(sides,capped?2U:0U,&faces)||
        !henka_checked_size_multiply(profile_count%2U?profile_count:profile_count/2U,
            profile_count%2U?(profile_count-1U)/2U:profile_count-1U,&pairs))
        return HENKA_ERROR_LIMIT;
    const henka_authoring_mesh_desc needed={vertices,edges,faces,
        capped&&profile_count>4U?profile_count:4U};
    const henka_result r=henka_authoring_mesh_desc_storage_bytes(&needed,&storage);
    if (r!=HENKA_SUCCESS) return r;
    *out=needed;
    *out_pair_budget=pairs;
    return HENKA_SUCCESS;
}

static double sweep_turn(henka_vec2 a,henka_vec2 b,henka_vec2 c)
{ return ((double)b.x-a.x)*((double)c.y-a.y)-((double)b.y-a.y)*((double)c.x-a.x); }

static bool sweep_on_segment(henka_vec2 a,henka_vec2 b,henka_vec2 p)
{
    return p.x>=fminf(a.x,b.x)&&p.x<=fmaxf(a.x,b.x)&&
        p.y>=fminf(a.y,b.y)&&p.y<=fmaxf(a.y,b.y);
}

static bool sweep_intersects(henka_vec2 a,henka_vec2 b,henka_vec2 c,henka_vec2 d)
{
    const double ac=sweep_turn(a,b,c),ad=sweep_turn(a,b,d);
    const double ca=sweep_turn(c,d,a),cb=sweep_turn(c,d,b);
    if ((ac==0.0&&sweep_on_segment(a,b,c))||(ad==0.0&&sweep_on_segment(a,b,d))||
        (ca==0.0&&sweep_on_segment(c,d,a))||(cb==0.0&&sweep_on_segment(c,d,b))) return true;
    return ((ac>0.0&&ad<0.0)||(ac<0.0&&ad>0.0))&&
        ((ca>0.0&&cb<0.0)||(ca<0.0&&cb>0.0));
}

static henka_result sweep_profile(const henka_vec2* profile,size_t count,
    bool* reverse,double* perimeter,henka_vec2* lower,double* chart_scale)
{
    for (size_t j=0;j<count;++j)
        if (!isfinite(profile[j].x)||!isfinite(profile[j].y))
            return HENKA_ERROR_INVALID_ARGUMENT;
    henka_vec2 upper=profile[0];
    *lower=profile[0];
    double area=0.0,length=0.0;
    for (size_t j=0;j<count;++j)
    {
        const henka_vec2 a=profile[j],b=profile[(j+1U)%count];
        const henka_vec2 previous=profile[j?j-1U:count-1U];
        if ((a.x==b.x&&a.y==b.y)||
            (sweep_turn(previous,a,b)==0.0&&
            ((double)previous.x-a.x)*((double)b.x-a.x)+
            ((double)previous.y-a.y)*((double)b.y-a.y)>0.0))
            return HENKA_ERROR_INVALID_ARGUMENT;
        area+=sweep_turn(profile[0],a,b);
        length+=hypot((double)b.x-a.x,(double)b.y-a.y);
        lower->x=fminf(lower->x,a.x);lower->y=fminf(lower->y,a.y);
        upper.x=fmaxf(upper.x,a.x);upper.y=fmaxf(upper.y,a.y);
        for (size_t k=j+2U;k<count;++k)
        {
            if (j==0U&&k+1U==count) continue;
            if (sweep_intersects(a,b,profile[k],profile[(k+1U)%count]))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (area==0.0||!isfinite(area)||!(length>0.0)||!isfinite(length))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *reverse=area<0.0;
    *perimeter=length;
    *chart_scale=fmax((double)upper.x-lower->x,(double)upper.y-lower->y);
    return *chart_scale>0.0?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}

/* Input segment tangents are formed in double precision from stored floats.
 * The frame transports the previous U by the unique shortest rotation
 * between consecutive ring tangents, then restores orthogonality. */
static bool sweep_transport(const sweep_frame* old,sweep_frame* frame)
{
    sweep_vector axis=sweep_cross(old->tangent,frame->tangent);
    const double sine=sweep_length(axis);
    const double cosine=fmax(-1.0,fmin(1.0,sweep_dot(old->tangent,frame->tangent)));
    sweep_vector u=old->u;
    if (sine>0.0)
    {
        axis=sweep_scale(axis,1.0/sine);
        u=sweep_add(sweep_add(sweep_scale(u,cosine),
            sweep_scale(sweep_cross(axis,u),sine)),
            sweep_scale(axis,sweep_dot(axis,u)*(1.0-cosine)));
    }
    else if (cosine<0.0) return false;
    if (!sweep_unit(sweep_sub(u,sweep_scale(frame->tangent,
        sweep_dot(u,frame->tangent))),&frame->u)) return false;
    return sweep_unit(sweep_cross(frame->tangent,frame->u),&frame->v);
}

static henka_result sweep_frames(const henka_vec3* path,size_t count,
    henka_vec3 initial_up,sweep_frame* frames)
{
    double distance=0.0;
    sweep_vector before={0},after={0},before_delta={0},after_delta={0};
    for (size_t i=0;i<count;++i)
    {
        if (!sweep_finite(path[i])) return HENKA_ERROR_INVALID_ARGUMENT;
        if (i)
        {
            before_delta=sweep_sub(sweep_from(path[i]),sweep_from(path[i-1U]));
            const double length=sweep_length(before_delta);
            if (!sweep_unit(before_delta,&before)) return HENKA_ERROR_INVALID_ARGUMENT;
            distance+=length;
        }
        if (i+1U<count)
        {
            if (!sweep_finite(path[i+1U])) return HENKA_ERROR_INVALID_ARGUMENT;
            after_delta=sweep_sub(sweep_from(path[i+1U]),sweep_from(path[i]));
            if (!sweep_unit(after_delta,&after)) return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if (i==0U)
        {
            frames[i].tangent=after;
            if (!sweep_unit(sweep_cross(sweep_from(initial_up),after_delta),&frames[i].u)||
                !sweep_unit(sweep_cross(after,frames[i].u),&frames[i].v))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
        else
        {
            if (i+1U==count) frames[i].tangent=before;
            else if ((sweep_length(sweep_cross(before_delta,after_delta))==0.0&&
                    sweep_dot(before_delta,after_delta)<0.0)||
                !sweep_unit(sweep_add(before,after),&frames[i].tangent))
                return HENKA_ERROR_INVALID_ARGUMENT;
            if (!sweep_transport(&frames[i-1U],&frames[i])) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    if (!(distance>0.0)||!isfinite(distance)) return HENKA_ERROR_NUMERIC_RANGE;
    double arc=0.0;
    frames[0].arc=0.0f;
    for (size_t i=1;i<count;++i)
    {
        arc+=sweep_length(sweep_sub(sweep_from(path[i]),sweep_from(path[i-1U])));
        frames[i].arc=i+1U==count?1.0f:(float)(arc/distance);
        if (!(frames[i].arc>frames[i-1U].arc)||
            (i+1U<count&&!(frames[i].arc<1.0f))) return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}

static henka_vec2 sweep_point(const henka_vec2* p,size_t n,size_t i,bool reverse)
{ return p[reverse?(n-i)%n:i]; }

static henka_result sweep_face(henka_authoring_mesh* mesh,const henka_authoring_vertex_id* ids,
    const henka_vec2* uv,size_t count,bool smooth,sweep_vector outward,henka_authoring_face_id* face_id)
{
    henka_result r=henka_authoring_mesh_add_face(mesh,ids,count,0U,smooth,face_id);
    for (size_t i=0;i<count&&r==HENKA_SUCCESS;++i)
        r=henka_authoring_mesh_set_face_corner_uv(mesh,*face_id,i,uv[i]);
    if (r!=HENKA_SUCCESS) return r;
    henka_authoring_triangle_corners* triangles=NULL;
    r=henka_authoring_mesh_face_tessellation(mesh,*face_id,&triangles);
    for (size_t i=0;i<count-2U&&r==HENKA_SUCCESS;++i)
    {
        const henka_authoring_triangle_corners t=henka_authoring_triangle_at(triangles,i);
        const sweep_vector a=sweep_from(henka_authoring_mesh_get_vertex(mesh,ids[t.corner[0]])->position);
        const sweep_vector b=sweep_from(henka_authoring_mesh_get_vertex(mesh,ids[t.corner[1]])->position);
        const sweep_vector c=sweep_from(henka_authoring_mesh_get_vertex(mesh,ids[t.corner[2]])->position);
        const double orientation=sweep_dot(sweep_cross(sweep_sub(b,a),sweep_sub(c,a)),outward);
        if (!(orientation>0.0)||!isfinite(orientation)) r=HENKA_ERROR_NUMERIC_RANGE;
    }
    henka_free(triangles);
    return r;
}

static sweep_vector sweep_position(const henka_authoring_mesh* mesh,henka_authoring_vertex_id id)
{ return sweep_from(henka_authoring_mesh_get_vertex(mesh,id)->position); }

static henka_result sweep_edges(henka_authoring_mesh* mesh,
    henka_authoring_face_id first_cap,henka_authoring_face_id last_cap)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        if (!edge||edge->face_count!=2U) continue;
        const henka_authoring_face* a=henka_authoring_mesh_get_face(mesh,edge->faces[0]);
        const henka_authoring_face* b=henka_authoring_mesh_get_face(mesh,edge->faces[1]);
        if (!a||!b) return HENKA_ERROR_INVALID_STATE;
        bool seam=false;
        const bool cap=a->id==first_cap||a->id==last_cap||b->id==first_cap||b->id==last_cap;
        for (size_t k=0;k<2U;++k)
        {
            size_t ai=0U,bi=0U;
            while (ai<a->corner_count&&a->vertices[ai]!=edge->vertices[k]) ++ai;
            while (bi<b->corner_count&&b->vertices[bi]!=edge->vertices[k]) ++bi;
            if (ai==a->corner_count||bi==b->corner_count) return HENKA_ERROR_INVALID_STATE;
            if (a->uvs[ai].x!=b->uvs[bi].x||a->uvs[ai].y!=b->uvs[bi].y) seam=true;
        }
        henka_result r=HENKA_SUCCESS;
        if (seam||cap) r=henka_authoring_mesh_set_edge_seam(mesh,id,true);
        if (r==HENKA_SUCCESS&&cap) r=henka_authoring_mesh_set_edge_hard(mesh,id,true);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_create_profile_sweep(
    const henka_authoring_mesh_desc* desc,const henka_vec2* profile,
    size_t profile_count,const henka_vec3* path,size_t path_count,
    henka_vec3 initial_up,bool capped,bool smooth_sides,
    size_t validation_pair_budget,henka_authoring_mesh** out_mesh)
{
    if (!out_mesh) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_mesh=NULL;
    if (!desc||!profile||!path||!sweep_finite(initial_up)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh_desc needed;
    size_t pairs;
    henka_result r=henka_authoring_profile_sweep_requirements(profile_count,path_count,capped,&needed,&pairs);
    if (r!=HENKA_SUCCESS) return r;
    if (desc->max_vertices<needed.max_vertices||desc->max_edges<needed.max_edges||
        desc->max_faces<needed.max_faces||desc->max_face_corners<needed.max_face_corners||
        validation_pair_budget<pairs) return HENKA_ERROR_LIMIT;
    bool reverse=false;
    double perimeter=0.0,chart_scale=0.0;
    henka_vec2 lower;
    r=sweep_profile(profile,profile_count,&reverse,&perimeter,&lower,&chart_scale);
    if (r!=HENKA_SUCCESS) return r;
    size_t arc_count;
    if (!henka_checked_size_add(profile_count,1U,&arc_count)) return HENKA_ERROR_LIMIT;
    sweep_frame* frames=henka_calloc(path_count,sizeof(*frames));
    float* arc=henka_calloc(arc_count,sizeof(*arc));
    henka_authoring_vertex_id* ids=henka_calloc(needed.max_vertices,sizeof(*ids));
    henka_authoring_vertex_id* cap_ids=capped?henka_calloc(profile_count,sizeof(*cap_ids)):NULL;
    henka_vec2* cap_uv=capped?henka_calloc(profile_count,sizeof(*cap_uv)):NULL;
    henka_authoring_mesh* mesh=NULL;
    if (!frames||!arc||!ids||(capped&&(!cap_ids||!cap_uv))) {r=HENKA_ERROR_OUT_OF_MEMORY;goto cleanup;}
    r=sweep_frames(path,path_count,initial_up,frames);
    if (r!=HENKA_SUCCESS) goto cleanup;
    double profile_length=0.0;
    for (size_t i=1;i<=profile_count;++i)
    {
        const henka_vec2 a=sweep_point(profile,profile_count,i-1U,reverse);
        const henka_vec2 b=sweep_point(profile,profile_count,i%profile_count,reverse);
        profile_length+=hypot((double)b.x-a.x,(double)b.y-a.y);
        arc[i]=i==profile_count?1.0f:(float)(profile_length/perimeter);
        if (!(arc[i]>arc[i-1U])||(i<profile_count&&!(arc[i]<1.0f)))
        {r=HENKA_ERROR_NUMERIC_RANGE;goto cleanup;}
    }
    r=henka_authoring_mesh_create(desc,&mesh);
    if (r!=HENKA_SUCCESS) goto cleanup;
    for (size_t j=0;j<path_count&&r==HENKA_SUCCESS;++j)
    {
        for (size_t i=0;i<profile_count&&r==HENKA_SUCCESS;++i)
        {
            const henka_vec2 q=sweep_point(profile,profile_count,i,reverse);
            const sweep_vector p=sweep_add(sweep_from(path[j]),sweep_add(
                sweep_scale(frames[j].u,q.x),sweep_scale(frames[j].v,q.y)));
            henka_vec3 stored;
            if (!sweep_store(p,&stored)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
            r=henka_authoring_mesh_add_vertex(mesh,stored,
                (henka_vec2){arc[i],frames[j].arc},0U,&ids[j*profile_count+i]);
        }
    }
    for (size_t j=0;j+1U<path_count&&r==HENKA_SUCCESS;++j)
    {
        const sweep_vector segment=sweep_sub(sweep_from(path[j+1U]),sweep_from(path[j]));
        for (size_t i=0;i<profile_count&&r==HENKA_SUCCESS;++i)
        {
            const size_t next=(i+1U)%profile_count;
            const henka_authoring_vertex_id quad[4]={ids[j*profile_count+i],ids[j*profile_count+next],
                ids[(j+1U)*profile_count+next],ids[(j+1U)*profile_count+i]};
            const sweep_vector a=sweep_position(mesh,quad[0]),b=sweep_position(mesh,quad[1]);
            const sweep_vector c=sweep_position(mesh,quad[2]),d=sweep_position(mesh,quad[3]);
            if (!(sweep_dot(sweep_sub(d,a),segment)>0.0)||
                !(sweep_dot(sweep_sub(c,b),segment)>0.0))
            {r=HENKA_ERROR_NUMERIC_RANGE;break;}
            const sweep_vector outward=sweep_cross(sweep_add(sweep_sub(b,a),sweep_sub(c,d)),segment);
            const henka_vec2 uv[4]={{arc[i],frames[j].arc},{arc[i+1U],frames[j].arc},
                {arc[i+1U],frames[j+1U].arc},{arc[i],frames[j+1U].arc}};
            henka_authoring_face_id face;
            r=sweep_face(mesh,quad,uv,4U,smooth_sides,outward,&face);
        }
    }
    henka_authoring_face_id caps[2]={HENKA_AUTHORING_INVALID_ID,HENKA_AUTHORING_INVALID_ID};
    for (size_t cap=0;cap<2U&&capped&&r==HENKA_SUCCESS;++cap)
    {
        const size_t ring=cap?path_count-1U:0U;
        for (size_t j=0;j<profile_count;++j)
        {
            const size_t i=cap?j:(profile_count-j)%profile_count;
            const henka_vec2 q=sweep_point(profile,profile_count,i,reverse);
            cap_ids[j]=ids[ring*profile_count+i];
            cap_uv[j]=(henka_vec2){(float)(((double)q.x-lower.x)/chart_scale),
                (float)(((double)q.y-lower.y)/chart_scale)};
        }
        r=sweep_face(mesh,cap_ids,cap_uv,profile_count,false,
            sweep_scale(frames[ring].tangent,cap?1.0:-1.0),&caps[cap]);
    }
    if (r==HENKA_SUCCESS) r=sweep_edges(mesh,caps[0],caps[1]);
    if (r==HENKA_SUCCESS&&!henka_authoring_mesh_validate(mesh)) r=HENKA_ERROR_INVALID_STATE;
cleanup:
    henka_free(cap_uv);henka_free(cap_ids);henka_free(ids);henka_free(arc);henka_free(frames);
    if (r!=HENKA_SUCCESS) henka_authoring_mesh_destroy(mesh);
    else *out_mesh=mesh;
    return r;
}
