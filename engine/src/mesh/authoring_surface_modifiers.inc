/* Surface subdivision and planar thickness share a checked manifold
 * topology analysis. Corner union-find rejects disconnected vertex fans
 * even when local edge incidence alone would appear valid. */
typedef struct surface_vertex
{
    size_t edges,faces,boundary,creases,root;
    double face_sum[3],mid_sum[3],crease_sum[3];
    bool seen,pinned;
    henka_authoring_vertex_id generated;
} surface_vertex;

typedef struct surface_edge
{
    size_t endpoints[2],faces[2],corners[2][2],count;
    double midpoint[3];
    henka_authoring_vertex_id generated;
} surface_edge;

typedef struct surface_face
{
    size_t start,count;
    bool paired,diagonal_claimed,in_region;
    double center[3];
    henka_vec2 uv;
    henka_authoring_vertex_id generated;
} surface_face;

typedef struct surface_analysis
{
    henka_authoring_mesh_desc d;
    henka_authoring_mesh_counts c;
    surface_vertex* vertices;
    surface_edge* edges;
    surface_face* faces;
    size_t* parents;
    size_t corners,boundary;
} surface_analysis;

static void surface_release(surface_analysis* a)
{
    henka_free(a->vertices);henka_free(a->edges);
    henka_free(a->faces);henka_free(a->parents);
    *a=(surface_analysis){0};
}

static size_t surface_root(size_t* parents,size_t i)
{
    while (parents[i]!=i)
    {
        parents[i]=parents[parents[i]];
        i=parents[i];
    }
    return i;
}

static void surface_join(size_t* parents,size_t a,size_t b)
{
    a=surface_root(parents,a);b=surface_root(parents,b);
    if (a!=b) parents[b]=a;
}

static henka_result surface_collect_faces(const henka_authoring_mesh* source,surface_analysis* a)
{
    size_t cursor=0;
    for (size_t i=0;i<a->d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(source,id);
        surface_face* f=&a->faces[i];
        f->start=cursor;f->count=face->corner_count;
        double uv[2]={0};
        for (size_t j=0;j<f->count;++j)
        {
            const henka_vec3 p=henka_authoring_mesh_get_vertex(source,face->vertices[j])->position;
            for (size_t k=0;k<3U;++k) f->center[k]+=modifier_coord(p,k)/(double)f->count;
            uv[0]+=(double)face->uvs[j].x/(double)f->count;
            uv[1]+=(double)face->uvs[j].y/(double)f->count;
        }
        if (!isfinite(uv[0]) || !isfinite(uv[1]) || fabs(uv[0])>FLT_MAX || fabs(uv[1])>FLT_MAX)
            return HENKA_ERROR_NUMERIC_RANGE;
        f->uv=(henka_vec2){(float)uv[0],(float)uv[1]};
        for (size_t j=0;j<f->count;++j)
        {
            const size_t next=(j+1U)%f->count;
            size_t v,w,e;
            if (henka_authoring_mesh_get_vertex_slot(source,face->vertices[j],&v)!=HENKA_SUCCESS ||
                henka_authoring_mesh_get_vertex_slot(source,face->vertices[next],&w)!=HENKA_SUCCESS ||
                henka_authoring_mesh_get_edge_slot(source,face->edges[j],&e)!=HENKA_SUCCESS)
                return HENKA_ERROR_INVALID_STATE;
            surface_vertex* sv=&a->vertices[v];
            ++sv->faces;
            for (size_t k=0;k<3U;++k) sv->face_sum[k]+=f->center[k];
            surface_edge* se=&a->edges[e];
            if (se->count>=2U) return HENKA_ERROR_INVALID_ARGUMENT;
            if (!se->count)
            {
                se->endpoints[0]=v;se->endpoints[1]=w;
                se->corners[0][0]=cursor+j;se->corners[0][1]=cursor+next;
            }
            else
            {
                /* Adjacent polygon windings must oppose on their shared edge. */
                if (se->endpoints[0]!=w || se->endpoints[1]!=v) return HENKA_ERROR_INVALID_ARGUMENT;
                se->corners[1][0]=cursor+next;se->corners[1][1]=cursor+j;
                surface_join(a->parents,se->corners[0][0],se->corners[1][0]);
                surface_join(a->parents,se->corners[0][1],se->corners[1][1]);
            }
            se->faces[se->count++]=i;
        }
        cursor+=f->count;
    }
    return cursor==a->corners?HENKA_SUCCESS:HENKA_ERROR_INVALID_STATE;
}

static henka_result surface_collect_edges(const henka_authoring_mesh* source,surface_analysis* a)
{
    for (size_t i=0;i<a->d.max_edges;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(source,id);
        surface_edge* e=&a->edges[i];
        if (!e->count || e->count!=edge->face_count) return HENKA_ERROR_INVALID_ARGUMENT;
        henka_authoring_vertex_id v0,v1;
        if (henka_authoring_mesh_get_vertex_id_at(source,e->endpoints[0],&v0)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_vertex_id_at(source,e->endpoints[1],&v1)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,v0)->position;
        const henka_vec3 q=henka_authoring_mesh_get_vertex(source,v1)->position;
        const bool boundary=e->count==1U,crease=boundary || edge->hard;
        if (boundary) ++a->boundary;
        for (size_t j=0;j<2U;++j)
        {
            surface_vertex* v=&a->vertices[e->endpoints[j]];
            ++v->edges;
            if (crease || edge->seam) v->pinned=true;
            if (boundary) ++v->boundary;
            if (crease) ++v->creases;
            for (size_t k=0;k<3U;++k)
            {
                e->midpoint[k]=0.5*(modifier_coord(p,k)+modifier_coord(q,k));
                v->mid_sum[k]+=e->midpoint[k];
                if (crease) v->crease_sum[k]+=modifier_coord(j?p:q,k);
            }
        }
    }
    /* Every vertex must have one connected face fan and either a closed
     * ring or a single open fan with exactly two boundary edges. */
    for (size_t i=0;i<a->d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,id);
        for (size_t j=0;j<f->corner_count;++j)
        {
            size_t v;
            if (henka_authoring_mesh_get_vertex_slot(source,f->vertices[j],&v)!=HENKA_SUCCESS)
                return HENKA_ERROR_INVALID_STATE;
            const size_t root=surface_root(a->parents,a->faces[i].start+j);
            if (a->vertices[v].seen && a->vertices[v].root!=root) return HENKA_ERROR_INVALID_ARGUMENT;
            a->vertices[v].seen=true;a->vertices[v].root=root;
        }
    }
    for (size_t i=0;i<a->d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const surface_vertex* v=&a->vertices[i];
        if (!v->seen || v->edges<2U || !v->faces ||
            (v->boundary==0U?v->faces!=v->edges:
                (v->boundary!=2U || v->faces+1U!=v->edges)))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    return HENKA_SUCCESS;
}

static henka_result surface_analyze(const henka_authoring_mesh* source,surface_analysis* a)
{
    *a=(surface_analysis){0};
    a->d=henka_authoring_mesh_get_desc(source);
    a->c=henka_authoring_mesh_get_counts(source);
    if (!a->c.faces || !modifier_geometry_valid(source,false))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<a->d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const size_t corners=henka_authoring_mesh_get_face(source,id)->corner_count;
        if (!henka_checked_size_add(a->corners,corners,&a->corners) ||
            a->corners/2U+a->corners%2U>a->c.edges) return HENKA_ERROR_LIMIT;
    }
    a->vertices=henka_calloc(a->d.max_vertices,sizeof(*a->vertices));
    a->edges=henka_calloc(a->d.max_edges,sizeof(*a->edges));
    a->faces=henka_calloc(a->d.max_faces,sizeof(*a->faces));
    a->parents=henka_calloc(a->corners,sizeof(*a->parents));
    if (!a->vertices || !a->edges || !a->faces || !a->parents)
    {surface_release(a);return HENKA_ERROR_OUT_OF_MEMORY;}
    for (size_t i=0;i<a->corners;++i) a->parents[i]=i;
    henka_result r=surface_collect_faces(source,a);
    if (r==HENKA_SUCCESS) r=surface_collect_edges(source,a);
    if (r!=HENKA_SUCCESS) surface_release(a);
    return r;
}

static henka_result surface_add_quad(henka_authoring_mesh* target,const henka_authoring_vertex_id ids[4],
    const henka_vec2 uv[4],uint32_t region,bool smooth,henka_authoring_face_id* face)
{
    henka_result r=henka_authoring_mesh_add_face(target,ids,4U,region,smooth,face);
    for (size_t i=0;i<4U && r==HENKA_SUCCESS;++i)
        r=henka_authoring_mesh_set_face_corner_uv(target,*face,i,uv[i]);
    return r;
}

static henka_vec2 surface_uv_mid(henka_vec2 a,henka_vec2 b)
{
    return (henka_vec2){(float)(((double)a.x+b.x)*0.5),(float)(((double)a.y+b.y)*0.5)};
}

static henka_result surface_set_edge_flags(henka_authoring_mesh* target,
    henka_authoring_edge_id id,bool hard,bool seam)
{
    henka_result r=HENKA_SUCCESS;
    if (hard) r=henka_authoring_mesh_set_edge_hard(target,id,true);
    if (r==HENKA_SUCCESS && seam) r=henka_authoring_mesh_set_edge_seam(target,id,true);
    return r;
}

static bool surface_face_normal(const henka_authoring_mesh* source,const henka_authoring_face* f,
    double out[3])
{
    const henka_vec3 origin=henka_authoring_mesh_get_vertex(source,f->vertices[0])->position;
    out[0]=out[1]=out[2]=0;
    for (size_t j=1U;j+1U<f->corner_count;++j)
    {
        const henka_vec3 a=henka_authoring_mesh_get_vertex(source,f->vertices[j])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(source,f->vertices[j+1U])->position;
        const double u[3]={(double)a.x-origin.x,(double)a.y-origin.y,(double)a.z-origin.z};
        const double v[3]={(double)b.x-origin.x,(double)b.y-origin.y,(double)b.z-origin.z};
        out[0]+=u[1]*v[2]-u[2]*v[1];out[1]+=u[2]*v[0]-u[0]*v[2];out[2]+=u[0]*v[1]-u[1]*v[0];
    }
    const double length=hypot(hypot(out[0],out[1]),out[2]);
    if (!(length>0) || !isfinite(length)) return false;
    for (size_t k=0;k<3U;++k) out[k]/=length;
    return true;
}

static bool surface_preserves_orientation(const henka_authoring_mesh* source,
    const henka_authoring_face* parent,const henka_authoring_mesh* target,
    henka_authoring_face_id child)
{
    double before[3],after[3];
    const henka_authoring_face* face=henka_authoring_mesh_get_face(target,child);
    return face && surface_face_normal(source,parent,before) && surface_face_normal(target,face,after) &&
        before[0]*after[0]+before[1]*after[1]+before[2]*after[2]>0;
}

static henka_result surface_loop_children(const henka_authoring_mesh* source,
    henka_authoring_mesh* target,const surface_analysis* a,const henka_authoring_face* face)
{
    henka_authoring_vertex_id mid[3];
    henka_vec2 uv[3];
    for (size_t j=0;j<3U;++j)
    {
        size_t slot;
        if (henka_authoring_mesh_get_edge_slot(source,face->edges[j],&slot)!=HENKA_SUCCESS)
            return HENKA_ERROR_INVALID_STATE;
        mid[j]=a->edges[slot].generated;
        uv[j]=surface_uv_mid(face->uvs[j],face->uvs[(j+1U)%3U]);
    }
    for (size_t j=0;j<4U;++j)
    {
        const size_t prev=(j+2U)%3U;
        henka_authoring_vertex_id ids[3]={mid[0],mid[1],mid[2]};
        henka_vec2 corners[3]={uv[0],uv[1],uv[2]};
        if (j<3U)
        {
            ids[0]=face->vertices[j];ids[1]=mid[j];ids[2]=mid[prev];
            corners[0]=face->uvs[j];corners[1]=uv[j];corners[2]=uv[prev];
        }
        henka_authoring_face_id added;
        henka_result r=henka_authoring_mesh_add_face(target,ids,3U,face->material_region,face->smooth,&added);
        for (size_t k=0;k<3U && r==HENKA_SUCCESS;++k)
            r=henka_authoring_mesh_set_face_corner_uv(target,added,k,corners[k]);
        if (r!=HENKA_SUCCESS) return r;
        if (!surface_preserves_orientation(source,face,target,added))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (j==3U) continue;
        const henka_authoring_face* child=henka_authoring_mesh_get_face(target,added);
        const henka_authoring_edge* out=henka_authoring_mesh_get_edge(source,face->edges[j]);
        const henka_authoring_edge* in=henka_authoring_mesh_get_edge(source,face->edges[prev]);
        r=surface_set_edge_flags(target,child->edges[0],out->hard,out->seam);
        if (r==HENKA_SUCCESS) r=surface_set_edge_flags(target,child->edges[2],in->hard,in->seam);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static henka_result surface_relax(const henka_authoring_mesh* source,
    henka_authoring_mesh* target,float amount)
{
    surface_analysis a;
    henka_result r=surface_analyze(source,&a);
    if (r!=HENKA_SUCCESS) return r;
    if (a.corners%3U || a.corners/3U!=a.c.faces) r=HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<a.d.max_vertices && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        const surface_vertex* v=&a.vertices[i];
        if (v->pinned || henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 old=henka_authoring_mesh_get_vertex(source,id)->position;
        double point[3];
        for (size_t k=0;k<3U;++k)
        {
            const double x=modifier_coord(old,k);
            point[k]=x+2.0*amount*(v->mid_sum[k]/(double)v->edges-x);
        }
        henka_vec3 pos;
        if (!modifier_vec(point,&pos)) r=HENKA_ERROR_NUMERIC_RANGE;
        else r=henka_authoring_mesh_set_vertex_position(target,id,pos);
    }
    for (size_t i=0;i<a.d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        if (!surface_preserves_orientation(source,henka_authoring_mesh_get_face(source,id),target,id))
            r=HENKA_ERROR_INVALID_ARGUMENT;
    }
    surface_release(&a);
    return r;
}

static henka_result surface_subdivide(const henka_authoring_mesh* source,
    henka_authoring_mesh* target,float smoothing,bool loop)
{
    if (!loop && henka_authoring_mesh_get_desc(source).max_face_corners<4U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (smoothing<0 || smoothing>1) return HENKA_ERROR_INVALID_ARGUMENT;
    surface_analysis a;
    henka_result r=surface_analyze(source,&a);
    if (r!=HENKA_SUCCESS) return r;
    if (loop && (a.corners%3U || a.corners/3U!=a.c.faces))
    {surface_release(&a);return HENKA_ERROR_INVALID_ARGUMENT;}
    size_t vertices,edges,faces=a.corners;
    if (!henka_checked_size_add(a.c.vertices,a.c.edges,&vertices) ||
        (!loop && !henka_checked_size_add(vertices,a.c.faces,&vertices)) ||
        (loop && !henka_checked_size_multiply(a.c.faces,4U,&faces)) ||
        !henka_checked_size_multiply(a.c.edges,2U,&edges) ||
        !henka_checked_size_add(edges,a.corners,&edges) ||
        vertices>a.d.max_vertices || edges>a.d.max_edges || faces>a.d.max_faces)
    {surface_release(&a);return HENKA_ERROR_LIMIT;}
    for (size_t i=0;i<a.d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)==HENKA_SUCCESS)
            r=henka_authoring_mesh_remove_face(target,id);
    }
    for (size_t i=0;i<a.d.max_vertices && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 old=henka_authoring_mesh_get_vertex(source,id)->position;
        const surface_vertex* v=&a.vertices[i];
        double p[3];
        const double n=(double)v->edges;
        double beta=0;
        if (loop && v->creases<2U)
        {
            const double t=0.375+0.25*cos(6.283185307179586/n);
            beta=(0.625-t*t)/n;
        }
        for (size_t k=0;k<3U;++k)
        {
            const double x=modifier_coord(old,k);
            double smooth=x;
            if (v->creases==2U) smooth=0.75*x+0.125*v->crease_sum[k];
            else if (v->creases<2U)
            {
                /* Twice the midpoint sum minus n*x is the one-ring sum. */
                smooth=loop ? x+2*beta*(v->mid_sum[k]-n*x) :
                    (v->face_sum[k]/(double)v->faces+2*v->mid_sum[k]/n+(n-3)*x)/n;
            }
            p[k]=x+smoothing*(smooth-x);
        }
        henka_vec3 out;
        if (!modifier_vec(p,&out)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
        r=henka_authoring_mesh_set_vertex_position(target,id,out);
    }
    for (size_t i=0;i<a.d.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(source,id);
        surface_edge* e=&a.edges[i];
        double p[3];
        for (size_t k=0;k<3U;++k)
        {
            double smooth=e->midpoint[k];
            if (e->count==2U && !edge->hard)
            {
                const double centers=a.faces[e->faces[0]].center[k]+a.faces[e->faces[1]].center[k];
                /* Loop weights are 3/8 per endpoint and 1/8 per opposite vertex. */
                smooth=loop ? 0.25*e->midpoint[k]+0.375*centers :
                    (2*e->midpoint[k]+centers)*0.25;
            }
            p[k]=e->midpoint[k]+smoothing*(smooth-e->midpoint[k]);
        }
        const henka_authoring_vertex* x=henka_authoring_mesh_get_vertex(source,edge->vertices[0]);
        const henka_authoring_vertex* y=henka_authoring_mesh_get_vertex(source,edge->vertices[1]);
        henka_vec3 out;
        if (!modifier_vec(p,&out)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
        r=henka_authoring_mesh_add_vertex(target,out,surface_uv_mid(x->uv,y->uv),
            x->material_region,&e->generated);
    }
    for (size_t i=0;i<a.d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* face=henka_authoring_mesh_get_face(source,id);
        if (loop)
        {
            r=surface_loop_children(source,target,&a,face);
            continue;
        }
        surface_face* f=&a.faces[i];
        henka_vec3 p;
        if (!modifier_vec(f->center,&p)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
        r=henka_authoring_mesh_add_vertex(target,p,f->uv,face->material_region,&f->generated);
        for (size_t j=0;j<f->count && r==HENKA_SUCCESS;++j)
        {
            const size_t previous=(j+f->count-1U)%f->count,next=(j+1U)%f->count;
            size_t outgoing,incoming;
            if (henka_authoring_mesh_get_edge_slot(source,face->edges[j],&outgoing)!=HENKA_SUCCESS ||
                henka_authoring_mesh_get_edge_slot(source,face->edges[previous],&incoming)!=HENKA_SUCCESS)
            {r=HENKA_ERROR_INVALID_STATE;break;}
            const henka_authoring_vertex_id quad[4]={face->vertices[j],
                a.edges[outgoing].generated,f->generated,a.edges[incoming].generated};
            const henka_vec2 uv[4]={face->uvs[j],surface_uv_mid(face->uvs[j],face->uvs[next]),
                f->uv,surface_uv_mid(face->uvs[previous],face->uvs[j])};
            henka_authoring_face_id added;
            r=surface_add_quad(target,quad,uv,face->material_region,face->smooth,&added);
            if (r!=HENKA_SUCCESS) break;
            const henka_authoring_face* new_face=henka_authoring_mesh_get_face(target,added);
            const henka_authoring_edge* out_edge=henka_authoring_mesh_get_edge(source,face->edges[j]);
            const henka_authoring_edge* in_edge=henka_authoring_mesh_get_edge(source,face->edges[previous]);
            r=surface_set_edge_flags(target,new_face->edges[0],out_edge->hard,out_edge->seam);
            if (r==HENKA_SUCCESS)
                r=surface_set_edge_flags(target,new_face->edges[3],in_edge->hard,in_edge->seam);
        }
    }
    surface_release(&a);
    return r;
}

/* A planar sheet is a safe bounded thickness domain. Curved shells
 * require offset self-intersection handling and are not approximated. */
static bool surface_planar(const henka_authoring_mesh* source,const surface_analysis* a,
    double thickness,double normal[3])
{
    henka_vec3 origin={0};
    bool found=false;
    for (size_t i=0;i<a->d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,id);
        double n[3];
        if (!henka_authoring_mesh_face_normal_area_internal(source,f,n)) return false;
        if (!found)
        {
            origin=henka_authoring_mesh_get_vertex(source,f->vertices[0])->position;
            for (size_t k=0;k<3U;++k) normal[k]=n[k];
            found=true;
        }
        else if (n[0]*normal[0]+n[1]*normal[1]+n[2]*normal[2]<1-1e-10) return false;
    }
    if (!found) return false;
    double extent=0,deviation=0;
    for (size_t i=0;i<a->d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,id)->position;
        const double x=(double)p.x-origin.x,y=(double)p.y-origin.y,z=(double)p.z-origin.z;
        extent=fmax(extent,hypot(hypot(x,y),z));
        deviation=fmax(deviation,fabs(x*normal[0]+y*normal[1]+z*normal[2]));
    }
    return isfinite(extent) && isfinite(deviation) && extent>0 &&
        deviation<=extent*1e-7 && deviation<thickness*0.25;
}

static henka_result surface_solidify(const henka_authoring_mesh* source,
    henka_authoring_mesh* target,float thickness)
{
    if (henka_authoring_mesh_get_desc(source).max_face_corners<4U || !(thickness>0) || !isfinite(thickness)) return HENKA_ERROR_INVALID_ARGUMENT;
    surface_analysis a;
    henka_result r=surface_analyze(source,&a);
    if (r!=HENKA_SUCCESS) return r;
    double normal[3]={0.0,0.0,0.0};
    if (!a.boundary || !surface_planar(source,&a,thickness,normal))
    {surface_release(&a);return HENKA_ERROR_INVALID_ARGUMENT;}
    size_t vertices,edges,faces;
    if (!henka_checked_size_multiply(a.c.vertices,2U,&vertices) ||
        !henka_checked_size_multiply(a.c.edges,2U,&edges) ||
        !henka_checked_size_add(edges,a.boundary,&edges) ||
        !henka_checked_size_multiply(a.c.faces,2U,&faces) ||
        !henka_checked_size_add(faces,a.boundary,&faces) ||
        vertices>a.d.max_vertices || edges>a.d.max_edges || faces>a.d.max_faces)
    {surface_release(&a);return HENKA_ERROR_LIMIT;}
    henka_authoring_vertex_id* corners=henka_calloc(a.d.max_face_corners,sizeof(*corners));
    if (!corners) {surface_release(&a);return HENKA_ERROR_OUT_OF_MEMORY;}
    for (size_t i=0;i<a.d.max_vertices && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(source,id);
        double p[3];
        for (size_t k=0;k<3U;++k) p[k]=modifier_coord(v->position,k)-(double)thickness*normal[k];
        henka_vec3 position;
        if (!modifier_vec(p,&position)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
        if (position.x==v->position.x && position.y==v->position.y && position.z==v->position.z)
        {r=HENKA_ERROR_NUMERIC_RANGE;break;}
        r=henka_authoring_mesh_add_vertex(target,position,v->uv,v->material_region,&a.vertices[i].generated);
    }
    for (size_t i=0;i<a.d.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id,added;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* e=henka_authoring_mesh_get_edge(source,id);
        const surface_edge* info=&a.edges[i];
        const bool boundary=info->count==1U;
        r=henka_authoring_mesh_add_edge(target,a.vertices[info->endpoints[0]].generated,
            a.vertices[info->endpoints[1]].generated,e->hard || boundary,&added);
        if (r==HENKA_SUCCESS) r=surface_set_edge_flags(target,added,e->hard || boundary,e->seam || boundary);
        if (r==HENKA_SUCCESS && boundary) r=surface_set_edge_flags(target,id,true,true);
    }
    for (size_t i=0;i<a.d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id,added;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,id);
        for (size_t j=0;j<f->corner_count;++j)
        {
            size_t slot;
            if (henka_authoring_mesh_get_vertex_slot(source,f->vertices[f->corner_count-1U-j],&slot)!=HENKA_SUCCESS)
            {r=HENKA_ERROR_INVALID_STATE;break;}
            corners[j]=a.vertices[slot].generated;
        }
        if (r!=HENKA_SUCCESS) break;
        r=henka_authoring_mesh_add_face(target,corners,f->corner_count,f->material_region,f->smooth,&added);
        for (size_t j=0;j<f->corner_count && r==HENKA_SUCCESS;++j)
            r=henka_authoring_mesh_set_face_corner_uv(target,added,j,f->uvs[f->corner_count-1U-j]);
    }
    for (size_t i=0;i<a.d.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const surface_edge* e=&a.edges[i];
        if (e->count!=1U) continue;
        henka_authoring_vertex_id x,y;
        henka_authoring_face_id face,added=HENKA_AUTHORING_INVALID_ID;
        if (henka_authoring_mesh_get_vertex_id_at(source,e->endpoints[0],&x)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_vertex_id_at(source,e->endpoints[1],&y)!=HENKA_SUCCESS ||
            henka_authoring_mesh_get_face_id_at(source,e->faces[0],&face)!=HENKA_SUCCESS)
        {r=HENKA_ERROR_INVALID_STATE;break;}
        const henka_authoring_vertex_id quad[4]={y,x,a.vertices[e->endpoints[0]].generated,
            a.vertices[e->endpoints[1]].generated};
        const henka_authoring_face* boundary_face=henka_authoring_mesh_get_face(source,face);
        const size_t first=e->corners[0][0]-a.faces[e->faces[0]].start;
        const size_t second=e->corners[0][1]-a.faces[e->faces[0]].start;
        if (!boundary_face || first>=boundary_face->corner_count ||
            second>=boundary_face->corner_count ||
            boundary_face->vertices[first]!=x || boundary_face->vertices[second]!=y)
        {r=HENKA_ERROR_INVALID_STATE;break;}
        /* The strip begins with y,x, opposite to the original boundary
         * winding. Reuse extrusion's measured edge-density chart and
         * rounded-storage guards, rather than mapping every wall to 1x1. */
        henka_vec2 uv[4];
        r=henka_authoring_mesh_wall_uvs_internal(target,quad,boundary_face->uvs[second],
            boundary_face->uvs[first],uv);
        if (r==HENKA_SUCCESS)
            r=surface_add_quad(target,quad,uv,boundary_face->material_region,false,&added);
        if (r!=HENKA_SUCCESS) break;
        const henka_authoring_face* side=henka_authoring_mesh_get_face(target,added);
        if (side==NULL || side->corner_count!=4U) {r=HENKA_ERROR_INVALID_STATE;break;}
        for (size_t k=0;k<4U && r==HENKA_SUCCESS;++k)
            r=surface_set_edge_flags(target,side->edges[k],true,true);
    }
    henka_free(corners);surface_release(&a);
    return r;
}

static henka_result surface_triangulate(henka_authoring_mesh* target)
{
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(target);
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(target);
    if (!c.faces) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_face_id* ids=henka_calloc(c.faces,sizeof(*ids));
    if (!ids) return HENKA_ERROR_OUT_OF_MEMORY;
    size_t used=0;
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(target,i,&id)==HENKA_SUCCESS &&
            henka_authoring_mesh_get_face(target,id)->corner_count>3U) ids[used++]=id;
    }
    const henka_result r=used ? henka_authoring_mesh_triangulate_faces(target,ids,used,NULL) : HENKA_SUCCESS;
    henka_free(ids);
    return r;
}

/* Corner indices 0..2 are original vertices, 3..5 are edge midpoints.
 * Intersecting the endpoint masks identifies inherited boundary segments. */
static henka_result surface_transition(const henka_authoring_mesh* source,
    henka_authoring_mesh* target,const henka_authoring_face* face,
    const henka_authoring_vertex_id points[6],size_t x,size_t y,size_t z)
{
    static const unsigned masks[]={5,3,6,1,2,4};
    const size_t indices[]={x,y,z};
    const henka_authoring_vertex_id ids[]={points[x],points[y],points[z]};
    henka_authoring_face_id id;
    henka_result r=henka_authoring_mesh_add_face(target,ids,3,face->material_region,face->smooth,&id);
    if (r!=HENKA_SUCCESS) return r;
    if (!surface_preserves_orientation(source,face,target,id)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_face* child=henka_authoring_mesh_get_face(target,id);
    for (size_t k=0;k<3 && r==HENKA_SUCCESS;++k)
    {
        const size_t i=indices[k];
        const henka_vec2 uv=i<3 ? face->uvs[i] :
            surface_uv_mid(face->uvs[i-3],face->uvs[(i+1)%3]);
        r=henka_authoring_mesh_set_face_corner_uv(target,id,k,uv);
        const unsigned shared=masks[i]&masks[indices[(k+1)%3]];
        if (r==HENKA_SUCCESS && shared)
        {
            const size_t slot=shared==1?0U:(shared==2?1U:2U);
            const henka_authoring_edge* e=henka_authoring_mesh_get_edge(source,face->edges[slot]);
            r=surface_set_edge_flags(target,child->edges[k],e->hard,e->seam);
        }
    }
    return r;
}

static henka_result surface_refine(const henka_authoring_mesh* source,
    henka_authoring_mesh* target,float threshold)
{
    surface_analysis a;
    henka_result r=surface_analyze(source,&a);
    if (r!=HENKA_SUCCESS) return r;
    if (a.corners%3U || a.corners/3U!=a.c.faces) r=HENKA_ERROR_INVALID_ARGUMENT;
    size_t edges=a.c.edges,faces=a.c.faces;
    for (size_t i=0;i<a.d.max_edges && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(source,id);
        const henka_authoring_vertex* x=henka_authoring_mesh_get_vertex(source,edge->vertices[0]);
        const henka_authoring_vertex* y=henka_authoring_mesh_get_vertex(source,edge->vertices[1]);
        const henka_vec3 p=x->position,q=y->position;
        surface_edge* e=&a.edges[i];
        e->generated=HENKA_AUTHORING_INVALID_ID;
        if (hypot(hypot((double)p.x-q.x,(double)p.y-q.y),(double)p.z-q.z)<=threshold) continue;
        if (!henka_checked_size_add(edges,1U+e->count,&edges) || edges>a.d.max_edges ||
            !henka_checked_size_add(faces,e->count,&faces) || faces>a.d.max_faces)
        {r=HENKA_ERROR_LIMIT;break;}
        henka_vec3 mid;
        if (!modifier_vec(e->midpoint,&mid)) {r=HENKA_ERROR_NUMERIC_RANGE;break;}
        r=henka_authoring_mesh_add_vertex(target,mid,surface_uv_mid(x->uv,y->uv),
            x->material_region,&e->generated);
    }
    /* Remove all affected faces first so old edges do not consume temporary capacity. */
    for (unsigned pass=0;pass<2 && r==HENKA_SUCCESS;++pass)
    for (size_t i=0;i<a.d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,id);
        henka_authoring_vertex_id pts[6];
        size_t count=0,last=0,missing=0;
        for (size_t k=0;k<3;++k)
        {
            size_t slot;
            r=henka_authoring_mesh_get_edge_slot(source,f->edges[k],&slot);
            if (r!=HENKA_SUCCESS) break;
            pts[k]=f->vertices[k];
            pts[k+3]=a.edges[slot].generated;
            if (pts[k+3]==HENKA_AUTHORING_INVALID_ID) missing=k;
            else {last=k;++count;}
        }
        if (r!=HENKA_SUCCESS || !count) continue;
        if (!pass) {r=henka_authoring_mesh_remove_face(target,id);continue;}
        if (count==3) {r=surface_loop_children(source,target,&a,f);continue;}
        const size_t x=count==1?last:(missing+1)%3,y=(x+1)%3,z=(x+2)%3;
        const size_t end=count==1?z:y+3;
        r=surface_transition(source,target,f,pts,x+3,y,end);
        if (r==HENKA_SUCCESS) r=surface_transition(source,target,f,pts,x,x+3,end);
        if (r==HENKA_SUCCESS && count==2) r=surface_transition(source,target,f,pts,x,end,z);
    }
    surface_release(&a);
    return r;
}
