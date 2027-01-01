#include <henka/authoring_modifiers.h>
#include "authoring_mesh_internal.h"
#include <henka/authoring_modeling.h>
#include <henka/authoring_simplify.h>

#include <float.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <henka/memory.h>
#include "../core/checked.h"

static double modifier_coord(henka_vec3 p,size_t axis)
{
    return axis==0U?p.x:axis==1U?p.y:p.z;
}

static bool modifier_vec(const double v[3],henka_vec3* out)
{
    for (size_t i=0;i<3U;++i)
        if (!isfinite(v[i]) || fabs(v[i])>FLT_MAX) return false;
    *out=(henka_vec3){(float)v[0],(float)v[1],(float)v[2]};
    return true;
}

static bool modifier_finite(henka_vec3 p)
{
    return isfinite(p.x) && isfinite(p.y) && isfinite(p.z);
}

static bool modifier_valid(const henka_authoring_modifier* m)
{
    if (m->type<HENKA_AUTHORING_MODIFIER_MIRROR || m->type>=HENKA_AUTHORING_MODIFIER_COUNT ||
        m->axis<HENKA_AUTHORING_MODIFIER_X || m->axis>HENKA_AUTHORING_MODIFIER_Z ||
        !modifier_finite(m->origin) || !modifier_finite(m->offset) || !isfinite(m->amount)) return false;
    if (m->type==HENKA_AUTHORING_MODIFIER_ARRAY)
        return m->copies>=1U && m->copies<=HENKA_AUTHORING_MAX_ARRAY_COPIES &&
            (m->copies==1U || m->offset.x!=0 || m->offset.y!=0 || m->offset.z!=0);
    if (m->type==HENKA_AUTHORING_MODIFIER_SIMPLIFY)
        return m->copies>=1U && m->copies<=HENKA_AUTHORING_MAX_ARRAY_COPIES &&
            m->offset.x>=0 && m->offset.y>=0 && m->offset.z>0 && m->offset.z<=1;
    if (m->type==HENKA_AUTHORING_MODIFIER_RETRIANGULATE || henka_authoring_modifier_uses_smoothing(m->type)) return m->amount>=0 && m->amount<=1;
    if (m->type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS || m->type==HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY) return m->amount>0;
    if (m->type==HENKA_AUTHORING_MODIFIER_SOLIDIFY || m->type==HENKA_AUTHORING_MODIFIER_REFINE) return m->amount>0;
    return true;
}

/* Geometry checks supplement the source topology validator. A modifier
 * must not collapse an edge or a polygon's area through float rounding. */
static bool modifier_geometry_valid(const henka_authoring_mesh* mesh, bool nonlinear)
{
    if (!henka_authoring_mesh_validate(mesh)) return false;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,id);
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,e->vertices[0])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,e->vertices[1])->position;
        if (a.x==b.x && a.y==b.y && a.z==b.z) return false;
    }
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,f->vertices[0])->position;
        double n[3]={0},extent=0;
        for (size_t j=1U;j+1U<f->corner_count;++j)
        {
            const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
            const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,f->vertices[j+1U])->position;
            const double x[3]={(double)a.x-p.x,(double)a.y-p.y,(double)a.z-p.z};
            const double y[3]={(double)b.x-p.x,(double)b.y-p.y,(double)b.z-p.z};
            n[0]+=x[1]*y[2]-x[2]*y[1];
            n[1]+=x[2]*y[0]-x[0]*y[2];
            n[2]+=x[0]*y[1]-x[1]*y[0];
            for (size_t k=0;k<3U;++k) extent=fmax(extent,fmax(fabs(x[k]),fabs(y[k])));
        }
        const double area=hypot(hypot(n[0],n[1]),n[2]);
        if (!(extent>0) || !isfinite(area) || area<=extent*extent*1e-10) return false;
        if (!nonlinear || f->corner_count==3U) continue;
        /* Test stored positions, including binary32 rounding. Require strict left
         * turns and positive fan triangles from p. Keeping every fan ray
         * in the first edge's left half plane prevents multiple windings. */
        double first_inward[3]={0};
        for (size_t j=0;j<f->corner_count;++j)
        {
            const size_t next=(j+1U)%f->corner_count;
            const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
            const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,f->vertices[next])->position;
            const double distance=n[0]*((double)a.x-p.x)+n[1]*((double)a.y-p.y)+n[2]*((double)a.z-p.z);
            if (fabs(distance)>8.0*FLT_EPSILON*extent*area) return false;
            const double x=(double)b.x-a.x,y=(double)b.y-a.y,z=(double)b.z-a.z;
            const double inward[3]={n[1]*z-n[2]*y,n[2]*x-n[0]*z,n[0]*y-n[1]*x};
            const double tolerance=area*extent*extent*1e-10;
            if (j==0U) memcpy(first_inward,inward,sizeof(inward));
            if (j>1U && first_inward[0]*((double)a.x-p.x)+first_inward[1]*((double)a.y-p.y)+
                first_inward[2]*((double)a.z-p.z)<=tolerance) return false;
            if (j && next && inward[0]*((double)p.x-a.x)+inward[1]*((double)p.y-a.y)+
                inward[2]*((double)p.z-a.z)<=tolerance) return false;
            const size_t third=(next+1U)%f->corner_count;
            const henka_vec3 c=henka_authoring_mesh_get_vertex(mesh,f->vertices[third])->position;
            if (inward[0]*((double)c.x-a.x)+inward[1]*((double)c.y-a.y)+
                inward[2]*((double)c.z-a.z)<=tolerance) return false;
        }
    }
    return true;
}

static henka_result modifier_duplicate_capacity(const henka_authoring_mesh* source,
    const henka_authoring_modifier* m,size_t* copies)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(source);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(source);
    *copies=m->type==HENKA_AUTHORING_MODIFIER_ARRAY?m->copies:2U;
    if (!c.vertices) { *copies=1U; return HENKA_SUCCESS; }
    size_t v,e,f;
    if (!henka_checked_size_multiply(c.vertices,*copies,&v) ||
        !henka_checked_size_multiply(c.edges,*copies,&e) ||
        !henka_checked_size_multiply(c.faces,*copies,&f)) return HENKA_ERROR_LIMIT;
    if (m->type==HENKA_AUTHORING_MODIFIER_MIRROR && m->weld)
    {
        const size_t axis=(size_t)m->axis;
        const double plane=modifier_coord(m->origin,axis);
        bool positive=false,negative=false;
        for (size_t i=0;i<d.max_vertices;++i)
        {
            henka_authoring_vertex_id id;
            if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
            const double q=modifier_coord(henka_authoring_mesh_get_vertex(source,id)->position,axis)-plane;
            positive|=q>0;negative|=q<0;
            if (q==0) --v;
        }
        if (positive && negative) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!positive && !negative) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t i=0;i<d.max_edges;++i)
        {
            henka_authoring_edge_id id;
            if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(source,id);
            if (modifier_coord(henka_authoring_mesh_get_vertex(source,edge->vertices[0])->position,axis)==plane &&
                modifier_coord(henka_authoring_mesh_get_vertex(source,edge->vertices[1])->position,axis)==plane)
            {
                if (edge->face_count>1U) return HENKA_ERROR_INVALID_ARGUMENT;
                --e;
            }
        }
        for (size_t i=0;i<d.max_faces;++i)
        {
            henka_authoring_face_id id;
            if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_face* face=henka_authoring_mesh_get_face(source,id);
            bool off_plane=false;
            for (size_t k=0;k<face->corner_count;++k)
                if (modifier_coord(henka_authoring_mesh_get_vertex(source,face->vertices[k])->position,axis)!=plane)
                    off_plane=true;
            if (!off_plane) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return v>d.max_vertices || e>d.max_edges || f>d.max_faces?HENKA_ERROR_LIMIT:HENKA_SUCCESS;
}

static bool modifier_mapped_vertex(const henka_authoring_mesh* source,
    const henka_authoring_vertex_id* map,henka_authoring_vertex_id id,henka_authoring_vertex_id* out)
{
    size_t slot;
    if (henka_authoring_mesh_get_vertex_slot(source,id,&slot)!=HENKA_SUCCESS) return false;
    *out=map[slot];
    return *out!=0U && *out!=HENKA_AUTHORING_INVALID_ID;
}

/* Insert edges before faces to retain loose edges and edge metadata.
 * Reflected winding and per-corner UV order are reversed together. */
static henka_result modifier_duplicate(const henka_authoring_mesh* source,henka_authoring_mesh* target,
    const henka_authoring_modifier* m)
{
    size_t copies;
    henka_result r=modifier_duplicate_capacity(source,m,&copies);
    if (r!=HENKA_SUCCESS || copies==1U) return r;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(source);
    henka_authoring_vertex_id* map=henka_calloc(d.max_vertices,sizeof(*map));
    henka_authoring_vertex_id* corners=henka_calloc(d.max_face_corners,sizeof(*corners));
    if (!map || !corners) {henka_free(map);henka_free(corners);return HENKA_ERROR_OUT_OF_MEMORY;}
    const bool mirror=m->type==HENKA_AUTHORING_MODIFIER_MIRROR;
    const size_t axis=(size_t)m->axis;
    const double plane=modifier_coord(m->origin,axis);
    for (size_t copy=1U;copy<copies && r==HENKA_SUCCESS;++copy)
    {
        for (size_t i=0;i<d.max_vertices && r==HENKA_SUCCESS;++i)
        {
            henka_authoring_vertex_id id;
            if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(source,id);
            if (mirror && m->weld && modifier_coord(v->position,axis)==plane)
            {map[i]=id;continue;}
            double p[3]={v->position.x,v->position.y,v->position.z};
            if (mirror) p[axis]=2*plane-p[axis];
            else for (size_t k=0;k<3U;++k) p[k]+=(double)copy*modifier_coord(m->offset,k);
            henka_vec3 position;
            if (!modifier_vec(p,&position)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
            r=henka_authoring_mesh_add_vertex(target,position,v->uv,v->material_region,&map[i]);
        }
        for (size_t i=0;i<d.max_edges && r==HENKA_SUCCESS;++i)
        {
            henka_authoring_edge_id id,next;
            if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(source,id);
            henka_authoring_vertex_id a,b;
            if (!modifier_mapped_vertex(source,map,edge->vertices[0],&a) ||
                !modifier_mapped_vertex(source,map,edge->vertices[1],&b))
            {r=HENKA_ERROR_INVALID_STATE;break;}
            if (a==edge->vertices[0] && b==edge->vertices[1]) continue;
            r=henka_authoring_mesh_add_edge(target,a,b,edge->hard,&next);
            if (r==HENKA_SUCCESS && edge->seam) r=henka_authoring_mesh_set_edge_seam(target,next,true);
        }
        for (size_t i=0;i<d.max_faces && r==HENKA_SUCCESS;++i)
        {
            henka_authoring_face_id id,next;
            if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
            const henka_authoring_face* face=henka_authoring_mesh_get_face(source,id);
            for (size_t k=0;k<face->corner_count;++k)
            {
                const size_t j=mirror?face->corner_count-1U-k:k;
                if (!modifier_mapped_vertex(source,map,face->vertices[j],&corners[k]))
                {r=HENKA_ERROR_INVALID_STATE;break;}
            }
            if (r!=HENKA_SUCCESS) break;
            r=henka_authoring_mesh_add_face(target,corners,face->corner_count,
                face->material_region,face->smooth,&next);
            for (size_t k=0;k<face->corner_count && r==HENKA_SUCCESS;++k)
            {
                const size_t j=mirror?face->corner_count-1U-k:k;
                r=henka_authoring_mesh_set_face_corner_uv(target,next,k,face->uvs[j]);
            }
        }
    }
    henka_free(corners);henka_free(map);
    return r;
}

static henka_result modifier_deform(henka_authoring_mesh* target,const henka_authoring_modifier* m)
{
    if (m->amount==0) return HENKA_SUCCESS;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(target);
    const size_t q=(size_t)m->axis,u=(q+1U)%3U,v=(q+2U)%3U;
    for (size_t i=0;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(target,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 old=henka_authoring_mesh_get_vertex(target,id)->position;
        double p[3]={(double)old.x-m->origin.x,(double)old.y-m->origin.y,(double)old.z-m->origin.z};
        const double t=(double)m->amount*p[q];
        switch (m->type)
        {
            case HENKA_AUTHORING_MODIFIER_SHEAR:p[u]+=t;break;
            case HENKA_AUTHORING_MODIFIER_TAPER:
                if (1+t<=0) return HENKA_ERROR_INVALID_ARGUMENT;
                p[u]*=1+t;p[v]*=1+t;break;
            case HENKA_AUTHORING_MODIFIER_TWIST:
            {
                const double x=p[u],y=p[v];
                p[u]=x*cos(t)-y*sin(t);p[v]=x*sin(t)+y*cos(t);break;
            }
            case HENKA_AUTHORING_MODIFIER_BEND:
            {
                const double k=m->amount;
                if (fabs(t)>=3.14159265358979323846 || 1+k*p[u]<=0) return HENKA_ERROR_INVALID_ARGUMENT;
                const double radius=1/k+p[u],s=sin(t*0.5);
                p[q]=radius*sin(t);
                p[u]=p[u]-2*radius*s*s;
                break;
            }
            default:return HENKA_ERROR_INVALID_ARGUMENT;
        }
        for (size_t k=0;k<3U;++k) p[k]+=modifier_coord(m->origin,k);
        henka_vec3 position;
        if (!modifier_vec(p,&position)) return HENKA_ERROR_NUMERIC_RANGE;
        const henka_result r=henka_authoring_mesh_set_vertex_position(target,id,position);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

#include "authoring_modifier_recipe.inc"
#include "authoring_surface_modifiers.inc"
#include "authoring_retriangulate.inc"
#include "authoring_boolean_modifiers.inc"

static henka_result modifier_evaluate(
    const henka_authoring_mesh* source,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_mesh** out_mesh,henka_authoring_modifier_report* out_report,
    const henka_authoring_face_id* region,size_t region_count,size_t* flips)
{
    if (out_mesh) *out_mesh=NULL;
    if (out_report) *out_report=(henka_authoring_modifier_report){0};
    if (!source || !out_mesh || (count && !modifiers) || !henka_authoring_mesh_validate(source))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (count>SIZE_MAX/sizeof(*modifiers)) return HENKA_ERROR_LIMIT;
    for (size_t i=0;i<count;++i)
        if (modifiers[i].enabled && !modifier_valid(&modifiers[i])) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh* current=NULL;
    henka_result r=henka_authoring_mesh_clone(source,&current);
    if (r!=HENKA_SUCCESS) return r;
    size_t applied=0;
    for (size_t i=0;i<count && r==HENKA_SUCCESS;++i)
    {
        const henka_authoring_modifier* m=&modifiers[i];
        if (!m->enabled) continue;
        if (m->type==HENKA_AUTHORING_MODIFIER_MIRROR || m->type==HENKA_AUTHORING_MODIFIER_ARRAY ||
            henka_authoring_modifier_uses_smoothing(m->type) || m->type==HENKA_AUTHORING_MODIFIER_SOLIDIFY ||
            m->type==HENKA_AUTHORING_MODIFIER_REFINE ||
            henka_authoring_modifier_is_boolean(m->type))
        {
            henka_authoring_mesh* next=NULL;
            r=henka_authoring_mesh_clone(current,&next);
            if (r==HENKA_SUCCESS)
            {
                if (m->type==HENKA_AUTHORING_MODIFIER_RELAX)
                    r=surface_relax(current,next,m->amount);
                else if (henka_authoring_modifier_uses_smoothing(m->type))
                    r=surface_subdivide(current,next,m->amount,m->type==HENKA_AUTHORING_MODIFIER_LOOP);
                else if (m->type==HENKA_AUTHORING_MODIFIER_REFINE)
                    r=surface_refine(current,next,m->amount);
                else if (m->type==HENKA_AUTHORING_MODIFIER_SOLIDIFY)
                    r=surface_solidify(current,next,m->amount);
                else if (henka_authoring_modifier_is_boolean(m->type))
                    r=boolean_apply(current,next,m);
                else r=modifier_duplicate(current,next,m);
            }
            if (r==HENKA_SUCCESS)
            {henka_authoring_mesh_destroy(current);current=next;}
            else henka_authoring_mesh_destroy(next);
        }
        else if (m->type==HENKA_AUTHORING_MODIFIER_SIMPLIFY)
        {
            const henka_authoring_simplify_options options={m->copies,m->offset.x,m->offset.y,m->offset.z};
            henka_authoring_simplify_report report={0};henka_authoring_mesh* next=NULL;
            r=henka_authoring_mesh_simplify(current,&options,&next,&report);
            /* A persistent recipe is exact: the standalone API exposes a
             * constrained partial result explicitly, but a recipe cannot
             * silently bake a different triangle target. */
            if (r==HENKA_SUCCESS && !report.target_reached)r=HENKA_ERROR_LIMIT;
            if (r==HENKA_SUCCESS){henka_authoring_mesh_destroy(current);current=next;}
            else henka_authoring_mesh_destroy(next);
        }
        else if (m->type==HENKA_AUTHORING_MODIFIER_RECOVER_QUADS)
        {
            size_t merged = 0;
            r = henka_authoring_mesh_recover_quads_internal(current, 1.0f, m->amount, 0.0f,
                region, region_count, &merged);
            if (r==HENKA_SUCCESS && flips) *flips=merged;
        }
        else if (m->type==HENKA_AUTHORING_MODIFIER_RETRIANGULATE) r=surface_retriangulate(current,m->amount,0,region,region_count,flips);
        else if (m->type==HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY) r=surface_retriangulate(current,0,m->amount,region,region_count,flips);
        else if (m->type==HENKA_AUTHORING_MODIFIER_TRIANGULATE) r=surface_triangulate(current);
        else r=modifier_deform(current,m);
        const bool nonlinear=m->amount!=0 && (m->type==HENKA_AUTHORING_MODIFIER_TAPER ||
            m->type==HENKA_AUTHORING_MODIFIER_TWIST || m->type==HENKA_AUTHORING_MODIFIER_BEND);
        if (r==HENKA_SUCCESS && !modifier_geometry_valid(current,nonlinear)) r=HENKA_ERROR_INVALID_ARGUMENT;
        if (r==HENKA_SUCCESS) ++applied;
    }
    if (r!=HENKA_SUCCESS) {henka_authoring_mesh_destroy(current);return r;}
    if (out_report)
        *out_report=(henka_authoring_modifier_report){applied,henka_authoring_mesh_get_counts(source),
            henka_authoring_mesh_get_counts(current)};
    *out_mesh=current;
    return HENKA_SUCCESS;
}

henka_result henka_authoring_modifier_stack_evaluate(
    const henka_authoring_mesh* source,const henka_authoring_modifier* modifiers,
    size_t count,henka_authoring_mesh** out_mesh,henka_authoring_modifier_report* out_report)
{
    return modifier_evaluate(source,modifiers,count,out_mesh,out_report,NULL,0,NULL);
}

henka_result henka_authoring_retopology_region_evaluate(
    const henka_authoring_mesh* source,const henka_authoring_modifier* operation,
    const henka_authoring_face_id* faces,size_t face_count,
    henka_authoring_mesh** out_mesh,size_t* out_flips)
{
    if (out_mesh) *out_mesh=NULL;
    if (out_flips) *out_flips=0;
    if (!source || !operation || !operation->enabled || !faces || !face_count ||
        face_count>henka_authoring_mesh_get_counts(source).faces ||
        (operation->type!=HENKA_AUTHORING_MODIFIER_RECOVER_QUADS &&
         operation->type!=HENKA_AUTHORING_MODIFIER_RETRIANGULATE &&
         operation->type!=HENKA_AUTHORING_MODIFIER_CURVED_RETOPOLOGY))
        return HENKA_ERROR_INVALID_ARGUMENT;
    size_t flips=0;
    const henka_result result=modifier_evaluate(source,operation,1,out_mesh,NULL,faces,face_count,&flips);
    if (result==HENKA_SUCCESS && out_flips) *out_flips=flips;
    return result;
}
