#include <henka/authoring_simplify.h>
#include <henka/memory.h>
#include "../core/checked.h"
#include "authoring_mesh_internal.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* Work is expressed in physical slots only while the candidate is live.
 * Publication retains logical ids and the owning source lineage. */
typedef struct simplify_vertex
{
    henka_authoring_vertex_id id;
    henka_vec3 position;
    henka_vec2 uv,vertex_uv;
    uint32_t region,vertex_region;
    double q[10],position_error,uv_error;
    size_t count,start,write,boundaries;
    bool pinned,metadata;
} simplify_vertex;
typedef struct simplify_face
{
    henka_authoring_face_id id;
    size_t v[3],neighbor[3];
    henka_vec2 uv[3];
    double normal[3];
    uint32_t region;
    bool smooth;
} simplify_face;
typedef struct simplify_edge
{
    size_t a,b,faces[2],count;
} simplify_edge;
typedef struct simplify_choice
{
    size_t keep,drop;
    henka_authoring_vertex_id keep_id,drop_id;
    double cost,position_error,uv_error;
} simplify_choice;
typedef struct simplify_work
{
    simplify_vertex* v;
    simplify_face* f;
    simplify_edge* edges;
    size_t* face_map;
    size_t* incidence;
    size_t* seen;
    size_t* stack;
    size_t* redirect;
    bool* locked;
    simplify_choice* choices;
    henka_authoring_face_loop_update* updates;
    henka_authoring_vertex_id (*loops)[3];
    henka_vec2 (*uvs)[3];
    henka_authoring_vertex_id* removed;
    size_t vertex_slots,face_slots,face_capacity,edge_capacity,face_count,edge_count;
} simplify_work;

static henka_result simplify_allocate(size_t count,size_t size,void** out)
{
    size_t bytes;
    if (!henka_checked_size_multiply(count,size,&bytes)) return HENKA_ERROR_LIMIT;
    *out=henka_calloc(count,size);
    return *out?HENKA_SUCCESS:HENKA_ERROR_OUT_OF_MEMORY;
}
static void simplify_release(simplify_work* w)
{
    henka_free(w->removed);henka_free(w->uvs);henka_free(w->loops);henka_free(w->updates);
    henka_free(w->choices);henka_free(w->locked);henka_free(w->redirect);henka_free(w->stack);
    henka_free(w->seen);henka_free(w->incidence);henka_free(w->face_map);henka_free(w->edges);
    henka_free(w->f);henka_free(w->v);memset(w,0,sizeof(*w));
}
static henka_result simplify_work_create(const henka_authoring_mesh* source,simplify_work* w)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(source);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(source);
    size_t corners,choices;
    if (!henka_checked_size_multiply(c.faces,3U,&corners) ||
        !henka_checked_size_multiply(c.edges,2U,&choices)) return HENKA_ERROR_LIMIT;
    w->vertex_slots=d.max_vertices;w->face_slots=d.max_faces;w->face_capacity=c.faces;w->edge_capacity=c.edges;
    /* Allocations use the actual original live face/edge counts plus slot
     * maps for authoritative bounded source storage. Counts only decrease. */
#define COARSEN_ALLOC(member,count) do { void* data=NULL; const henka_result r=simplify_allocate(count,sizeof(*w->member),&data); if(r!=HENKA_SUCCESS){simplify_release(w);return r;}w->member=data; } while(0)
    COARSEN_ALLOC(v,d.max_vertices);COARSEN_ALLOC(f,c.faces);COARSEN_ALLOC(edges,c.edges);
    COARSEN_ALLOC(face_map,d.max_faces);COARSEN_ALLOC(incidence,corners);
    COARSEN_ALLOC(seen,c.faces);COARSEN_ALLOC(stack,c.faces);COARSEN_ALLOC(redirect,d.max_vertices);
    COARSEN_ALLOC(locked,d.max_vertices);COARSEN_ALLOC(choices,choices);COARSEN_ALLOC(updates,c.faces);
    COARSEN_ALLOC(loops,c.faces);COARSEN_ALLOC(uvs,c.faces);COARSEN_ALLOC(removed,c.vertices);
#undef COARSEN_ALLOC
    return HENKA_SUCCESS;
}
static bool simplify_normal(henka_vec3 a,henka_vec3 b,henka_vec3 c,double n[3])
{
    const double x[3]={(double)b.x-a.x,(double)b.y-a.y,(double)b.z-a.z};
    const double y[3]={(double)c.x-a.x,(double)c.y-a.y,(double)c.z-a.z};
    n[0]=x[1]*y[2]-x[2]*y[1];n[1]=x[2]*y[0]-x[0]*y[2];n[2]=x[0]*y[1]-x[1]*y[0];
    const double length=hypot(hypot(n[0],n[1]),n[2]);
    const double scale=fmax(hypot(hypot(x[0],x[1]),x[2]),hypot(hypot(y[0],y[1]),y[2]));
    if (!isfinite(length)||!isfinite(scale)||scale==0||length<=scale*scale*1e-12) return false;
    for(size_t i=0;i<3U;++i)n[i]/=length;
    return true;
}
static bool simplify_contains(const simplify_face* f,size_t slot)
{
    return f->v[0]==slot||f->v[1]==slot||f->v[2]==slot;
}
static size_t simplify_corner(const simplify_face* f,size_t slot)
{
    for(size_t i=0;i<3U;++i)if(f->v[i]==slot)return i;
    return SIZE_MAX;
}
static void simplify_plane(simplify_vertex* v,const double n[3],double d)
{
    const double p[4]={n[0],n[1],n[2],d};size_t index=0;
    for(size_t i=0;i<4U;++i)for(size_t j=i;j<4U;++j)v->q[index++]+=p[i]*p[j];
}
static bool simplify_uv_equal(henka_vec2 a,henka_vec2 b){return a.x==b.x&&a.y==b.y;}
static double simplify_uv_area(const henka_vec2 p[3])
{
    return ((double)p[1].x-p[0].x)*((double)p[2].y-p[0].y)-((double)p[1].y-p[0].y)*((double)p[2].x-p[0].x);
}
static double simplify_bound_add(double a,double b)
{
    const double value=a+b;
    return value>0?nextafter(value,INFINITY):0;
}
static henka_result simplify_snapshot(const henka_authoring_mesh* mesh,simplify_work* w,bool initial)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(mesh);
    if (!henka_authoring_mesh_validate(mesh)||!c.faces||!c.edges||!c.vertices||
        c.faces>w->face_capacity||c.edges>w->edge_capacity||d.max_vertices!=w->vertex_slots||d.max_faces!=w->face_slots) return HENKA_ERROR_INVALID_ARGUMENT;
    w->face_count=0;w->edge_count=0;
    for(size_t i=0;i<d.max_vertices;++i)
    {
        simplify_vertex* v=&w->v[i];henka_authoring_vertex_id id;
        v->id=0;v->count=0;v->boundaries=0;v->pinned=false;v->metadata=false;
        if(henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* source=henka_authoring_mesh_get_vertex(mesh,id);
        if(!source)return HENKA_ERROR_INVALID_ARGUMENT;
        v->id=id;v->position=source->position;v->vertex_uv=source->uv;v->vertex_region=source->material_region;
    }
    for(size_t i=0;i<d.max_faces;++i)
    {
        w->face_map[i]=SIZE_MAX;henka_authoring_face_id id;
        if(henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS)continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,id);
        if(!face||face->corner_count!=3U||w->face_count>=c.faces)return HENKA_ERROR_INVALID_ARGUMENT;
        simplify_face* f=&w->f[w->face_count];w->face_map[i]=w->face_count++;
        f->id=id;f->region=face->material_region;f->smooth=face->smooth;
        for(size_t j=0;j<3U;++j)
        {
            if(henka_authoring_mesh_get_vertex_slot(mesh,face->vertices[j],&f->v[j])!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
            f->neighbor[j]=SIZE_MAX;f->uv[j]=face->uvs[j];simplify_vertex* v=&w->v[f->v[j]];
            ++v->count;
            if(!v->metadata){v->metadata=true;v->uv=f->uv[j];v->region=f->region;}
            else if(v->region!=f->region||!simplify_uv_equal(v->uv,f->uv[j]))v->pinned=true;
            if(!f->smooth)v->pinned=true;
        }
        if(!simplify_normal(w->v[f->v[0]].position,w->v[f->v[1]].position,w->v[f->v[2]].position,f->normal))return HENKA_ERROR_INVALID_ARGUMENT;
        if(initial)
        {
            const henka_vec3 p=w->v[f->v[0]].position;
            const double distance=-(f->normal[0]*p.x+f->normal[1]*p.y+f->normal[2]*p.z);
            for(size_t j=0;j<3U;++j)simplify_plane(&w->v[f->v[j]],f->normal,distance);
        }
    }
    if(w->face_count!=c.faces)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<d.max_edges;++i)
    {
        henka_authoring_edge_id id;if(henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS)continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,id);
        if(!edge||edge->face_count<1U||edge->face_count>2U||w->edge_count>=c.edges)return HENKA_ERROR_INVALID_ARGUMENT;
        simplify_edge* e=&w->edges[w->edge_count++];e->count=edge->face_count;
        if(henka_authoring_mesh_get_vertex_slot(mesh,edge->vertices[0],&e->a)!=HENKA_SUCCESS||
            henka_authoring_mesh_get_vertex_slot(mesh,edge->vertices[1],&e->b)!=HENKA_SUCCESS)return HENKA_ERROR_INVALID_ARGUMENT;
        size_t outgoing[2]={SIZE_MAX,SIZE_MAX};bool direction[2]={false,false};
        for(size_t j=0;j<e->count;++j)
        {
            size_t physical;if(henka_authoring_mesh_get_face_slot(mesh,edge->faces[j],&physical)!=HENKA_SUCCESS||w->face_map[physical]==SIZE_MAX)return HENKA_ERROR_INVALID_ARGUMENT;
            e->faces[j]=w->face_map[physical];simplify_face* f=&w->f[e->faces[j]];
            for(size_t k=0;k<3U;++k)
            {
                size_t a=f->v[k],b=f->v[(k+1U)%3U];
                if((a==e->a&&b==e->b)||(a==e->b&&b==e->a)){outgoing[j]=k;direction[j]=a==e->a;break;}
            }
            if(outgoing[j]==SIZE_MAX)return HENKA_ERROR_INVALID_ARGUMENT;
        }
        if(e->count==1U){++w->v[e->a].boundaries;++w->v[e->b].boundaries;}
        else
        {
            if(direction[0]==direction[1]||e->faces[0]==e->faces[1])return HENKA_ERROR_INVALID_ARGUMENT;
            w->f[e->faces[0]].neighbor[outgoing[0]]=e->faces[1];w->f[e->faces[1]].neighbor[outgoing[1]]=e->faces[0];
        }
        if(e->count==1U||edge->hard||edge->seam){w->v[e->a].pinned=true;w->v[e->b].pinned=true;}
    }
    if(w->edge_count!=c.edges)return HENKA_ERROR_INVALID_ARGUMENT;
    size_t prefix=0;
    for(size_t i=0;i<d.max_vertices;++i)
    {
        simplify_vertex* v=&w->v[i];v->start=prefix;v->write=prefix;
        if(v->id&&(!v->count||(v->boundaries!=0U&&v->boundaries!=2U)))return HENKA_ERROR_INVALID_ARGUMENT;
        if(!henka_checked_size_add(prefix,v->count,&prefix))return HENKA_ERROR_LIMIT;
    }
    if(prefix!=c.faces*3U)return HENKA_ERROR_INVALID_ARGUMENT;
    for(size_t i=0;i<c.faces;++i)for(size_t j=0;j<3U;++j){simplify_vertex* v=&w->v[w->f[i].v[j]];w->incidence[v->write++]=i;}
    memset(w->seen,0,c.faces*sizeof(*w->seen));
    /* Certify connected local face fans from actual edge adjacency, not just
     * edge manifoldness; disconnected bow-tie vertices are not admissible. */
    for(size_t i=0;i<d.max_vertices;++i)
    {
        const simplify_vertex* v=&w->v[i];if(!v->id)continue;
        size_t used=1,visited=0;w->stack[0]=w->incidence[v->start];w->seen[w->stack[0]]=i+1U;
        while(used)
        {
            size_t ix=w->stack[--used];const simplify_face* f=&w->f[ix];size_t k=simplify_corner(f,i);if(k==SIZE_MAX)return HENKA_ERROR_INVALID_ARGUMENT;
            ++visited;const size_t next[2]={f->neighbor[k],f->neighbor[(k+2U)%3U]};
            if(next[0]!=SIZE_MAX&&next[0]==next[1])return HENKA_ERROR_INVALID_ARGUMENT;
            for(size_t j=0;j<2U;++j)if(next[j]!=SIZE_MAX&&w->seen[next[j]]!=i+1U)
            {w->seen[next[j]]=i+1U;w->stack[used++]=next[j];}
        }
        if(visited!=v->count)return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}
static bool simplify_neighbor(const simplify_work* w,size_t a,size_t b)
{
    const simplify_vertex* v=&w->v[a];for(size_t i=v->start;i<v->write;++i)if(simplify_contains(&w->f[w->incidence[i]],b))return true;return false;
}
static bool simplify_choice_make(const simplify_work* w,const simplify_edge* e,size_t keep,size_t drop,const henka_authoring_simplify_options* options,simplify_choice* choice)
{
    const simplify_vertex *a=&w->v[keep],*b=&w->v[drop];
    if(a->pinned||b->pinned||e->count!=2U||a->region!=b->region||a->vertex_region!=b->vertex_region)return false;
    size_t opposite[2]={SIZE_MAX,SIZE_MAX};
    for(size_t j=0;j<2U;++j)for(size_t k=0;k<3U;++k){size_t v=w->f[e->faces[j]].v[k];if(v!=keep&&v!=drop)opposite[j]=v;}
    if(opposite[0]==SIZE_MAX||opposite[1]==SIZE_MAX||opposite[0]==opposite[1])return false;
    const double distance=hypot(hypot((double)a->position.x-b->position.x,(double)a->position.y-b->position.y),(double)a->position.z-b->position.z);
    const double uv=fmax(hypot((double)a->uv.x-b->uv.x,(double)a->uv.y-b->uv.y),hypot((double)a->vertex_uv.x-b->vertex_uv.x,(double)a->vertex_uv.y-b->vertex_uv.y));
    const double error=fmax(a->position_error,simplify_bound_add(b->position_error,distance)),
        uv_error=fmax(a->uv_error,simplify_bound_add(b->uv_error,uv));
    if(!isfinite(error)||!isfinite(uv_error)||error>options->max_position_displacement||uv_error>options->max_uv_displacement)return false;
    for(size_t i=b->start;i<b->write;++i)
    {
        const simplify_face* f=&w->f[w->incidence[i]];
        for(size_t k=0;k<3U;++k)
        {
            size_t v=f->v[k];if(v!=drop&&v!=keep&&v!=opposite[0]&&v!=opposite[1]&&simplify_neighbor(w,keep,v))return false;
        }
        if(simplify_contains(f,keep))continue;
        size_t other[2]={0,0},n=0;henka_vec3 p[3];henka_vec2 new_uv[3];
        for(size_t k=0;k<3U;++k){size_t v=f->v[k];p[k]=w->v[v==drop?keep:v].position;new_uv[k]=v==drop?a->uv:f->uv[k];if(v!=drop)other[n++]=v;}
        if(n!=2U)return false;
        const double old_area=simplify_uv_area(f->uv),new_area=simplify_uv_area(new_uv);
        if((old_area>0&&new_area<=0)||(old_area<0&&new_area>=0)||(old_area==0&&new_area!=0))return false;
        /* The full triangle link rejects duplicate surviving faces (e.g. a tetrahedron). */
        for(size_t j=a->start;j<a->write;++j){const simplify_face* g=&w->f[w->incidence[j]];if(simplify_contains(g,other[0])&&simplify_contains(g,other[1]))return false;}
        double nn[3];if(!simplify_normal(p[0],p[1],p[2],nn)||nn[0]*f->normal[0]+nn[1]*f->normal[1]+nn[2]*f->normal[2]<options->minimum_normal_dot)return false;
    }
    const double p[4]={a->position.x,a->position.y,a->position.z,1};size_t index=0;double cost=0;
    for(size_t i=0;i<4U;++i)for(size_t j=i;j<4U;++j)
    {cost+=(a->q[index]+b->q[index])*(i==j?1.0:2.0)*p[i]*p[j];++index;}
    if(!isfinite(cost))return false;
    *choice=(simplify_choice){keep,drop,a->id,b->id,fmax(0,cost),error,uv_error};return true;
}
static int simplify_compare(const void* left,const void* right)
{
    const simplify_choice *a=left,*b=right;
    if(a->cost!=b->cost)return a->cost<b->cost?-1:1;
    if(a->position_error!=b->position_error)return a->position_error<b->position_error?-1:1;
    if(a->keep_id!=b->keep_id)return a->keep_id<b->keep_id?-1:1;
    return (a->drop_id>b->drop_id)-(a->drop_id<b->drop_id);
}
static bool simplify_ring(simplify_work* w,size_t slot,bool lock)
{
    const simplify_vertex* v=&w->v[slot];
    for(size_t i=v->start;i<v->write;++i)for(size_t j=0;j<3U;++j)
    {const size_t other=w->f[w->incidence[i]].v[j];if(lock)w->locked[other]=true;else if(w->locked[other])return false;}
    return true;
}
static henka_result simplify_pass(henka_authoring_mesh* mesh,simplify_work* w,const henka_authoring_simplify_options* options,henka_authoring_simplify_report* report,size_t* collapsed)
{
    *collapsed=0;size_t n=0,chosen=0,updates=0;
    for(size_t i=0;i<w->edge_count;++i)
    {
        const simplify_edge* e=&w->edges[i];
        if(simplify_choice_make(w,e,e->a,e->b,options,&w->choices[n]))++n;
        if(simplify_choice_make(w,e,e->b,e->a,options,&w->choices[n]))++n;
    }
    qsort(w->choices,n,sizeof(*w->choices),simplify_compare);
    for(size_t i=0;i<w->vertex_slots;++i){w->redirect[i]=SIZE_MAX;w->locked[i]=false;}
    /* Independent one-rings are applied in a single native topology rebuild. */
    for(size_t i=0;i<n&&chosen<(w->face_count-options->target_triangles)/2U;++i)
    {
        simplify_choice c=w->choices[i];
        if(!simplify_ring(w,c.keep,false)||!simplify_ring(w,c.drop,false))continue;
        (void)simplify_ring(w,c.keep,true);(void)simplify_ring(w,c.drop,true);w->redirect[c.drop]=c.keep;
        w->removed[chosen++]=w->v[c.drop].id;
        for(size_t j=0;j<10U;++j)w->v[c.keep].q[j]+=w->v[c.drop].q[j];
        w->v[c.keep].position_error=c.position_error;w->v[c.keep].uv_error=c.uv_error;
        report->maximum_position_displacement=fmax(report->maximum_position_displacement,c.position_error);
        report->maximum_uv_displacement=fmax(report->maximum_uv_displacement,c.uv_error);
    }
    if(!chosen)return HENKA_SUCCESS;
    for(size_t i=0;i<w->face_count;++i)
    {
        const simplify_face* f=&w->f[i];bool affected=false;size_t v[3];
        for(size_t j=0;j<3U;++j){size_t old=f->v[j];v[j]=w->redirect[old]==SIZE_MAX?old:w->redirect[old];affected=affected||v[j]!=old;}
        if(!affected)continue;
        henka_authoring_face_loop_update* u=&w->updates[updates];memset(u,0,sizeof(*u));u->face_id=f->id;
        u->remove=v[0]==v[1]||v[0]==v[2]||v[1]==v[2];
        if(!u->remove)
        {
            for(size_t j=0;j<3U;++j){w->loops[updates][j]=w->v[v[j]].id;w->uvs[updates][j]=v[j]==f->v[j]?f->uv[j]:w->v[v[j]].uv;}
            u->vertices=w->loops[updates];u->uvs=w->uvs[updates];u->corner_count=3U;u->material_region=f->region;u->smooth=f->smooth;
        }
        ++updates;
    }
    henka_result result=henka_authoring_mesh_apply_face_loop_updates_internal(mesh,w->updates,updates);
    if(result==HENKA_SUCCESS)result=henka_authoring_mesh_remove_unreferenced_vertices_internal(mesh,w->removed,chosen);
    if(result==HENKA_SUCCESS&&henka_authoring_mesh_get_counts(mesh).faces!=w->face_count-2U*chosen)result=HENKA_ERROR_INVALID_STATE;
    if(result==HENKA_SUCCESS)*collapsed=chosen;
    return result;
}
henka_result henka_authoring_mesh_simplify(const henka_authoring_mesh* source,const henka_authoring_simplify_options* options,henka_authoring_mesh** out_mesh,henka_authoring_simplify_report* out_report)
{
    if(out_report)memset(out_report,0,sizeof(*out_report));
    if(!source||!options||!out_mesh||*out_mesh||!options->target_triangles||
        !isfinite(options->max_position_displacement)||options->max_position_displacement<0||
        !isfinite(options->max_uv_displacement)||options->max_uv_displacement<0||
        !isfinite(options->minimum_normal_dot)||options->minimum_normal_dot<=0||options->minimum_normal_dot>1||
        !henka_authoring_mesh_validate(source))return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(source);if(!c.faces||!c.vertices||!c.edges)return HENKA_ERROR_INVALID_ARGUMENT;
    simplify_work w={0};henka_authoring_mesh* candidate=NULL;henka_authoring_simplify_report report={0};report.source_triangles=c.faces;
    henka_result result=simplify_work_create(source,&w);if(result!=HENKA_SUCCESS)return result;
    result=henka_authoring_mesh_clone(source,&candidate);
    bool initial=true;
    while(result==HENKA_SUCCESS)
    {
        result=simplify_snapshot(candidate,&w,initial);initial=false;if(result!=HENKA_SUCCESS)break;
        report.result_triangles=w.face_count;if(w.face_count<=options->target_triangles||w.face_count-options->target_triangles<2U)break;
        size_t count=0;result=simplify_pass(candidate,&w,options,&report,&count);if(result!=HENKA_SUCCESS||!count)break;
        report.collapsed_edges+=count;++report.passes;
    }
    if(result==HENKA_SUCCESS){report.target_reached=report.result_triangles<=options->target_triangles;*out_mesh=candidate;candidate=NULL;if(out_report)*out_report=report;}
    henka_authoring_mesh_destroy(candidate);simplify_release(&w);return result;
}
