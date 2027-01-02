#include <henka/authoring_module_join.h>
#include <henka/authoring_modeling.h>
#include <henka/authoring_topology.h>
#include <henka/memory.h>
#include "../core/checked.h"
#include <float.h>
#include <math.h>
#include <string.h>

static float axis_value(henka_vec3 p,unsigned int axis)
{return axis==0U?p.x:axis==1U?p.y:p.z;}
static bool same_position(henka_vec3 a,henka_vec3 b)
{return a.x==b.x && a.y==b.y && a.z==b.z;}

static henka_result closed_admission(const henka_authoring_mesh* mesh)
{
    const henka_authoring_topology_options options=henka_authoring_topology_options_default();
    henka_authoring_topology_report report;
    henka_result r=henka_authoring_topology_analyze(mesh,&options,&report);
    if (r==HENKA_SUCCESS && (report.connected_component_count!=1U ||
        report.isolated_vertex_count || report.boundary_edge_count || report.nonmanifold_edge_count ||
        report.inconsistent_winding_edge_count || report.degenerate_face_count ||
        report.duplicate_face_count || report.coincident_vertex_pair_count))
        r=HENKA_ERROR_INVALID_ARGUMENT;
    if (r==HENKA_SUCCESS)
    {
        const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
        for (size_t i=0U;i<desc.max_edges;++i)
        {
            henka_authoring_edge_id id;
            if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
            if (henka_authoring_mesh_get_edge_face_count(mesh,id)!=2U) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return r;
}

/* Refuse a translation that silently loses the requested separation in
 * float-space. A matching native exact plane is an admission condition. */
static henka_result translate_exact(henka_authoring_mesh* mesh,henka_vec3 t)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0U;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(mesh,id)->position;
        const double x=(double)p.x+t.x,y=(double)p.y+t.y,z=(double)p.z+t.z;
        if (fabs(x)>FLT_MAX || fabs(y)>FLT_MAX || fabs(z)>FLT_MAX) return HENKA_ERROR_NUMERIC_RANGE;
        const henka_vec3 q={(float)x,(float)y,(float)z};
        if (!isfinite(q.x) || !isfinite(q.y) || !isfinite(q.z) ||
            (double)q.x!=x || (double)q.y!=y || (double)q.z!=z) return HENKA_ERROR_NUMERIC_RANGE;
        henka_result r=henka_authoring_mesh_set_vertex_position(mesh,id,q);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static henka_result remove_full_cap(henka_authoring_mesh* mesh,unsigned int axis,float plane,int* side)
{
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    *side=0;
    for (size_t i=0U;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const float p=axis_value(henka_authoring_mesh_get_vertex(mesh,id)->position,axis);
        const int sign=p<plane?-1:p>plane?1:0;
        if (sign && *side && sign!=*side) return HENKA_ERROR_INVALID_ARGUMENT;
        if (sign) *side=sign;
    }
    if (!*side) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t removed=0;
    for (size_t i=0U;i<desc.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        bool cap=true;
        for (size_t j=0U;j<f->corner_count;++j)
            if (axis_value(henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position,axis)!=plane)
                {cap=false;break;}
        if (cap)
        {
            henka_result r=henka_authoring_mesh_remove_face(mesh,id);
            if (r!=HENKA_SUCCESS) return r;
            ++removed;
        }
    }
    if (!removed) return HENKA_ERROR_INVALID_ARGUMENT;
    /* Remove only cap-interior vertices disconnected by that explicit
     * deletion; the retained interface must still be one simple loop. */
    for (size_t i=0U;i<desc.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        if (!henka_authoring_mesh_get_vertex_edge_count(mesh,id))
        {
            if (axis_value(henka_authoring_mesh_get_vertex(mesh,id)->position,axis)!=plane)
                return HENKA_ERROR_INVALID_ARGUMENT;
            henka_result r=henka_authoring_mesh_remove_vertex(mesh,id);
            if (r!=HENKA_SUCCESS) return r;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result plane_loop(const henka_authoring_mesh* mesh,unsigned int axis,float plane,
    henka_authoring_vertex_id** output,size_t* count)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    size_t n=0U;
    henka_authoring_vertex_id start=HENKA_AUTHORING_INVALID_ID;
    for (size_t i=0U;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        if (axis_value(henka_authoring_mesh_get_vertex(mesh,id)->position,axis)==plane)
        {++n;if (id<start) start=id;}
    }
    if (n<3U) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t bytes;
    if (!henka_checked_size_multiply(n,sizeof(**output),&bytes)) return HENKA_ERROR_LIMIT;
    henka_authoring_vertex_id* loop=henka_malloc(bytes);
    if (!loop) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_authoring_vertex_id previous=HENKA_AUTHORING_INVALID_ID,current=start;
    henka_result r=HENKA_SUCCESS;
    for (size_t i=0U;i<n && r==HENKA_SUCCESS;++i)
    {
        loop[i]=current;
        henka_authoring_vertex_id next=HENKA_AUTHORING_INVALID_ID;
        size_t degree=0;
        for (size_t j=0U;j<henka_authoring_mesh_get_vertex_edge_count(mesh,current);++j)
        {
            henka_authoring_edge_id edge;
            r=henka_authoring_mesh_get_vertex_edge_at(mesh,current,j,&edge);
            if (r!=HENKA_SUCCESS) break;
            const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,edge);
            const henka_authoring_vertex_id other=e->vertices[e->vertices[0]==current?1U:0U];
            if (e->face_count!=1U || axis_value(henka_authoring_mesh_get_vertex(mesh,other)->position,axis)!=plane) continue;
            ++degree;
            if (other!=previous && other<next) next=other;
        }
        if (r!=HENKA_SUCCESS) break;
        if (degree!=2U || next==HENKA_AUTHORING_INVALID_ID ||
            (next==start)!=(i==n-1U)) {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
        previous=current;current=next;
    }
    if (r==HENKA_SUCCESS) {*output=loop;*count=n;}
    else henka_free(loop);
    return r;
}

static bool region_find(const henka_authoring_module_region_map* map,size_t count,
    uint32_t source,uint32_t* dest)
{
    for (size_t i=0U;i<count;++i)
        if (map[i].source_region==source) {*dest=map[i].destination_region;return true;}
    return false;
}
static bool region_used(const henka_authoring_mesh* mesh,uint32_t region)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    for (size_t i=0U;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)==HENKA_SUCCESS &&
            henka_authoring_mesh_get_face(mesh,id)->material_region==region) return true;
    }
    for (size_t i=0U;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)==HENKA_SUCCESS &&
            henka_authoring_mesh_get_vertex(mesh,id)->material_region==region) return true;
    }
    return false;
}

static henka_result map_materials(henka_authoring_mesh* dest,const henka_authoring_mesh* source,
    const henka_authoring_module_region_map* map,size_t count,bool shared_default)
{
    for (size_t i=0U;i<count;++i)
    {
        for (size_t j=0U;j<i;++j)
            if (map[i].source_region==map[j].source_region ||
                map[i].destination_region==map[j].destination_region) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!region_used(source,map[i].source_region)) continue;
        henka_authoring_material_slot_id a=HENKA_AUTHORING_INVALID_ID,b=HENKA_AUTHORING_INVALID_ID;
        const char *ap=NULL,*bp=NULL;
        henka_result r=henka_authoring_mesh_get_region_material_slot(dest,map[i].destination_region,&a);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_get_region_material_slot(source,map[i].source_region,&b);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_get_material_slot_path(dest,a,&ap);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_get_material_slot_path(source,b,&bp);
        if (r!=HENKA_SUCCESS) return r;
        if (!b && !shared_default) return HENKA_ERROR_INVALID_ARGUMENT;
        if (strcmp(ap,bp)==0) continue;
        if (a || region_used(dest,map[i].destination_region)) return HENKA_ERROR_INVALID_ARGUMENT;
        /* Find identical path rather than silently reuse another material
         * merely because source and destination numeric slots coincide. */
        henka_authoring_material_slot_id chosen=HENKA_AUTHORING_INVALID_ID;
        for (size_t j=0U;j<henka_authoring_mesh_get_material_slot_count(dest);++j)
        {
            henka_authoring_material_slot slot;
            if (henka_authoring_mesh_get_material_slot_at(dest,j,&slot)==HENKA_SUCCESS &&
                strcmp(slot.material_asset_path,bp)==0) {chosen=slot.id;break;}
        }
        if (chosen==HENKA_AUTHORING_INVALID_ID)
            r=henka_authoring_mesh_add_material_slot(dest,bp,&chosen);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_set_region_material_slot(dest,map[i].destination_region,chosen);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static henka_authoring_edge_id find_edge(const henka_authoring_mesh* mesh,
    henka_authoring_vertex_id a,henka_authoring_vertex_id b)
{
    for (size_t i=0U;i<henka_authoring_mesh_get_vertex_edge_count(mesh,a);++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_vertex_edge_at(mesh,a,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,id);
        if (e->vertices[0]==b || e->vertices[1]==b) return id;
    }
    return HENKA_AUTHORING_INVALID_ID;
}
static henka_authoring_vertex_id mapped(const henka_authoring_mesh* source,
    const henka_authoring_vertex_id* vertices,henka_authoring_vertex_id id)
{
    size_t slot;
    return henka_authoring_mesh_get_vertex_slot(source,id,&slot)==HENKA_SUCCESS?
        vertices[slot]:HENKA_AUTHORING_INVALID_ID;
}

static henka_result append_open(henka_authoring_mesh* dest,const henka_authoring_mesh* source,
    const henka_authoring_module_region_map* map,size_t count,henka_authoring_vertex_id** output)
{
    const henka_authoring_mesh_desc sd=henka_authoring_mesh_get_desc(source),dd=henka_authoring_mesh_get_desc(dest);
    const henka_authoring_mesh_counts sc=henka_authoring_mesh_get_counts(source),dc=henka_authoring_mesh_get_counts(dest);
    henka_authoring_mesh_desc needed=dd;
    if (!henka_checked_size_add(sc.vertices,dc.vertices,&needed.max_vertices) ||
        !henka_checked_size_add(sc.edges,dc.edges,&needed.max_edges) ||
        !henka_checked_size_add(sc.faces,dc.faces,&needed.max_faces)) return HENKA_ERROR_LIMIT;
    if (needed.max_vertices<dd.max_vertices) needed.max_vertices=dd.max_vertices;
    if (needed.max_edges<dd.max_edges) needed.max_edges=dd.max_edges;
    if (needed.max_faces<dd.max_faces) needed.max_faces=dd.max_faces;
    if (needed.max_face_corners<sd.max_face_corners) needed.max_face_corners=sd.max_face_corners;
    henka_result r=henka_authoring_mesh_reserve(dest,&needed);
    if (r!=HENKA_SUCCESS) return r;
    size_t bytes,face_bytes;
    if (!henka_checked_size_multiply(sd.max_vertices,sizeof(henka_authoring_vertex_id),&bytes) ||
        !henka_checked_size_multiply(sd.max_face_corners,sizeof(henka_authoring_vertex_id),&face_bytes))
        return HENKA_ERROR_LIMIT;
    henka_authoring_vertex_id* vertices=henka_malloc(bytes);
    henka_authoring_vertex_id* face=henka_malloc(face_bytes);
    if (!vertices || !face) {henka_free(vertices);henka_free(face);return HENKA_ERROR_OUT_OF_MEMORY;}
    for (size_t i=0U;i<sd.max_vertices && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;vertices[i]=HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(source,id);
        uint32_t region;
        if (!region_find(map,count,v->material_region,&region)) {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
        r=henka_authoring_mesh_add_vertex(dest,v->position,v->uv,region,&vertices[i]);
    }
    for (size_t i=0U;i<sd.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id,new_id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,id);
        uint32_t region;
        if (!region_find(map,count,f->material_region,&region)) {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
        for (size_t j=0U;j<f->corner_count;++j) face[j]=mapped(source,vertices,f->vertices[j]);
        r=henka_authoring_mesh_add_face(dest,face,f->corner_count,region,f->smooth,&new_id);
        for (size_t j=0U;j<f->corner_count && r==HENKA_SUCCESS;++j)
            r=henka_authoring_mesh_set_face_corner_uv(dest,new_id,j,f->uvs[j]);
    }
    for (size_t i=0U;i<sd.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(source,id);
        const henka_authoring_edge_id dst=find_edge(dest,mapped(source,vertices,e->vertices[0]),
            mapped(source,vertices,e->vertices[1]));
        if (dst==HENKA_AUTHORING_INVALID_ID) {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
        if (e->hard) r=henka_authoring_mesh_set_edge_hard(dest,dst,true);
        if (r==HENKA_SUCCESS && e->seam) r=henka_authoring_mesh_set_edge_seam(dest,dst,true);
    }
    henka_free(face);
    if (r==HENKA_SUCCESS) *output=vertices;
    else henka_free(vertices);
    return r;
}

henka_result henka_authoring_mesh_evaluate_planar_module_join(
    const henka_authoring_mesh* first,const henka_authoring_mesh* second,
    henka_vec3 translation,unsigned int axis,float plane,
    const henka_authoring_module_region_map* map,size_t count,bool shared_default,
    henka_authoring_mesh** output)
{
    if (!first || !second || !output || *output || !map || !count ||
        axis>2U || !isfinite(plane) || !isfinite(translation.x) || !isfinite(translation.y) ||
        !isfinite(translation.z)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=closed_admission(first);
    if (r==HENKA_SUCCESS) r=closed_admission(second);
    henka_authoring_mesh *a=NULL,*b=NULL;
    henka_authoring_vertex_id *la=NULL,*lb=NULL,*ids=NULL,*paired=NULL;
    size_t na=0,nb=0;
    int sa=0,sb=0;
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(first,&a);
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(second,&b);
    if (r==HENKA_SUCCESS) r=translate_exact(b,translation);
    if (r==HENKA_SUCCESS) r=remove_full_cap(a,axis,plane,&sa);
    if (r==HENKA_SUCCESS) r=remove_full_cap(b,axis,plane,&sb);
    if (r==HENKA_SUCCESS && sa!=-sb) r=HENKA_ERROR_INVALID_ARGUMENT;
    if (r==HENKA_SUCCESS) r=plane_loop(a,axis,plane,&la,&na);
    if (r==HENKA_SUCCESS) r=plane_loop(b,axis,plane,&lb,&nb);
    if (r==HENKA_SUCCESS && na!=nb) r=HENKA_ERROR_INVALID_ARGUMENT;
    if (r==HENKA_SUCCESS) r=map_materials(a,b,map,count,shared_default);
    if (r==HENKA_SUCCESS) r=append_open(a,b,map,count,&ids);
    if (r==HENKA_SUCCESS)
    {
        paired=henka_malloc(na*sizeof(*paired)); /* size proved by plane_loop */
        if (!paired) r=HENKA_ERROR_OUT_OF_MEMORY;
    }
    for (size_t i=0U;i<na && r==HENKA_SUCCESS;++i)
    {
        const henka_vec3 p=henka_authoring_mesh_get_vertex(a,la[i])->position;
        paired[i]=HENKA_AUTHORING_INVALID_ID;
        for (size_t j=0U;j<nb;++j)
        {
            if (!same_position(p,henka_authoring_mesh_get_vertex(b,lb[j])->position)) continue;
            if (paired[i]!=HENKA_AUTHORING_INVALID_ID) {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
            paired[i]=mapped(b,ids,lb[j]);
        }
        if (paired[i]==HENKA_AUTHORING_INVALID_ID) r=HENKA_ERROR_INVALID_ARGUMENT;
    }
    if (r==HENKA_SUCCESS) r=henka_authoring_mesh_stitch_coincident_boundary_loops(a,la,paired,na,axis,NULL);
    if (r==HENKA_SUCCESS) r=closed_admission(a);
    if (r==HENKA_SUCCESS) {*output=a;a=NULL;}
    henka_free(paired);henka_free(ids);henka_free(lb);henka_free(la);
    henka_authoring_mesh_destroy(b);henka_authoring_mesh_destroy(a);
    return r;
}
