/* Positive-weight harmonic parameterization of a seam-cut triangular disk.
 * Face corners, not physical vertex IDs, define the cut topology. */
#define UV_HARMONIC_MAX_FACES 1024U
#define UV_HARMONIC_MAX_ITERATIONS 4096U
#define UV_HARMONIC_PI 3.14159265358979323846

typedef struct uv_harmonic_face
{
    henka_authoring_face_id id;
    size_t adjacent[3];
    size_t adjacent_corner[3];
    size_t vertex[3];
} uv_harmonic_face;

typedef struct uv_harmonic_vertex
{
    henka_vec3 position;
    size_t next, previous, degree;
    double u, v, sum_u, sum_v;
    bool boundary;
    henka_vec2 final;
} uv_harmonic_vertex;

typedef struct uv_harmonic_edge
{
    size_t a,b;
} uv_harmonic_edge;

static size_t uv_harmonic_root(size_t* parent,size_t i)
{
    while (parent[i]!=i)
    {
        parent[i]=parent[parent[i]];
        i=parent[i];
    }
    return i;
}

static void uv_harmonic_union(size_t* parent,size_t a,size_t b)
{
    a=uv_harmonic_root(parent,a);
    b=uv_harmonic_root(parent,b);
    if (a<b) parent[b]=a;
    else if (b<a) parent[a]=b;
}

static double uv_harmonic_length(henka_vec3 a,henka_vec3 b)
{
    return hypot(hypot((double)a.x-b.x,(double)a.y-b.y),(double)a.z-b.z);
}

static int uv_harmonic_edge_compare(const void* left,const void* right)
{
    const uv_harmonic_edge* a=left;
    const uv_harmonic_edge* b=right;
    if (a->a!=b->a) return a->a<b->a?-1:1;
    return a->b<b->b?-1:a->b>b->b?1:0;
}

static double uv_harmonic_turn(henka_vec2 a,henka_vec2 b,henka_vec2 c)
{
    return ((double)b.x-a.x)*((double)c.y-a.y)-((double)b.y-a.y)*((double)c.x-a.x);
}

static bool uv_harmonic_separated(const henka_vec2 a[3],const henka_vec2 b[3])
{
    for (size_t i=0U;i<3U;++i)
    {
        bool outside=true;
        for (size_t j=0U;j<3U;++j)
            if (uv_harmonic_turn(a[i],a[(i+1U)%3U],b[j])>0.0)
            {outside=false;break;}
        if (outside) return true;
    }
    return false;
}

static henka_result uv_harmonic_collect(const henka_authoring_mesh* mesh,
    henka_authoring_face_id seed,uv_harmonic_face* faces,size_t capacity,
    size_t* face_map,size_t* out_count)
{
    size_t seed_slot;
    if (henka_authoring_mesh_get_face_slot(mesh,seed,&seed_slot)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    faces[0].id=seed;
    face_map[seed_slot]=1U;
    size_t count=1U;
    for (size_t i=0U;i<count;++i)
    {
        const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,faces[i].id);
        if (!face || face->corner_count!=3U) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_vec3 a=henka_authoring_mesh_get_vertex(mesh,face->vertices[0])->position;
        const henka_vec3 b=henka_authoring_mesh_get_vertex(mesh,face->vertices[1])->position;
        const henka_vec3 c=henka_authoring_mesh_get_vertex(mesh,face->vertices[2])->position;
        const double ab[3]={(double)b.x-a.x,(double)b.y-a.y,(double)b.z-a.z};
        const double ac[3]={(double)c.x-a.x,(double)c.y-a.y,(double)c.z-a.z};
        double normal[3];
        uv_auto_cross(ab,ac,normal);
        if (!uv_auto_normalize(normal)) return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<3U;++j)
        {
            const henka_authoring_edge* edge=henka_authoring_mesh_get_edge(mesh,face->edges[j]);
            if (!edge || edge->face_count==0U || edge->face_count>2U)
                return HENKA_ERROR_INVALID_ARGUMENT;
            if (edge->face_count!=2U || edge->seam || edge->hard) continue;
            const henka_authoring_face_id other_id=edge->faces[0]==face->id?edge->faces[1]:edge->faces[0];
            const henka_authoring_face* other=henka_authoring_mesh_get_face(mesh,other_id);
            if (!other) return HENKA_ERROR_INVALID_ARGUMENT;
            if (other->material_region!=face->material_region) continue;
            if (other->corner_count!=3U) return HENKA_ERROR_INVALID_ARGUMENT;
            size_t k=0U;
            while (k<3U && other->edges[k]!=edge->id) ++k;
            if (k==3U || other->vertices[k]!=face->vertices[(j+1U)%3U] ||
                other->vertices[(k+1U)%3U]!=face->vertices[j])
                return HENKA_ERROR_INVALID_ARGUMENT;
            size_t slot;
            if (henka_authoring_mesh_get_face_slot(mesh,other_id,&slot)!=HENKA_SUCCESS)
                return HENKA_ERROR_INVALID_ARGUMENT;
            if (!face_map[slot])
            {
                if (count>=capacity) return HENKA_ERROR_LIMIT;
                faces[count].id=other_id;
                face_map[slot]=++count;
            }
            faces[i].adjacent[j]=face_map[slot];
            faces[i].adjacent_corner[j]=k;
        }
    }
    *out_count=count;
    return HENKA_SUCCESS;
}

static henka_result uv_harmonic_topology(const henka_authoring_mesh* mesh,
    uv_harmonic_face* faces,size_t face_count,size_t* parent,size_t* root_map,
    uv_harmonic_vertex* vertices,uv_harmonic_edge* edges,
    size_t* out_vertices,size_t* out_edges,size_t* out_boundary)
{
    const size_t corners=face_count*3U;
    for (size_t i=0U;i<corners;++i) parent[i]=i;
    for (size_t i=0U;i<face_count;++i)
        for (size_t j=0U;j<3U;++j)
        {
            if (!faces[i].adjacent[j]) continue;
            const size_t other=faces[i].adjacent[j]-1U,k=faces[i].adjacent_corner[j];
            if (other>=face_count || k>=3U || faces[other].adjacent[k]!=i+1U ||
                faces[other].adjacent_corner[k]!=j) return HENKA_ERROR_INVALID_ARGUMENT;
            uv_harmonic_union(parent,3U*i+j,3U*other+(k+1U)%3U);
            uv_harmonic_union(parent,3U*i+(j+1U)%3U,3U*other+k);
        }
    size_t vertex_count=0U;
    for (size_t i=0U;i<face_count;++i)
    {
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,faces[i].id);
        for (size_t j=0U;j<3U;++j)
        {
            const size_t root=uv_harmonic_root(parent,3U*i+j);
            if (!root_map[root])
            {
                uv_harmonic_vertex* v=&vertices[vertex_count];
                v->position=henka_authoring_mesh_get_vertex(mesh,f->vertices[j])->position;
                v->next=SIZE_MAX;v->previous=SIZE_MAX;
                v->u=0.5;v->v=0.5;
                root_map[root]=++vertex_count;
            }
            faces[i].vertex[j]=root_map[root]-1U;
        }
        if (faces[i].vertex[0]==faces[i].vertex[1] ||
            faces[i].vertex[1]==faces[i].vertex[2] ||
            faces[i].vertex[0]==faces[i].vertex[2])
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    size_t edge_count=0U,boundary_count=0U;
    for (size_t i=0U;i<face_count;++i)
        for (size_t j=0U;j<3U;++j)
        {
            const size_t a=faces[i].vertex[j],b=faces[i].vertex[(j+1U)%3U];
            if (faces[i].adjacent[j])
            {
                if (faces[i].adjacent[j]-1U<i) continue;
            }
            else
            {
                if (vertices[a].next!=SIZE_MAX || vertices[b].previous!=SIZE_MAX)
                    return HENKA_ERROR_INVALID_ARGUMENT;
                vertices[a].next=b;vertices[b].previous=a;
                vertices[a].boundary=true;vertices[b].boundary=true;
                ++boundary_count;
            }
            edges[edge_count++]=(uv_harmonic_edge){a<b?a:b,a<b?b:a};
            ++vertices[a].degree;++vertices[b].degree;
        }
    if (boundary_count<3U || vertex_count+face_count!=edge_count+1U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    qsort(edges,edge_count,sizeof(*edges),uv_harmonic_edge_compare);
    for (size_t i=1U;i<edge_count;++i)
        if (edges[i].a==edges[i-1U].a && edges[i].b==edges[i-1U].b)
            return HENKA_ERROR_INVALID_ARGUMENT;
    size_t boundary_vertices=0U;
    for (size_t i=0U;i<vertex_count;++i)
    {
        if (!vertices[i].degree) return HENKA_ERROR_INVALID_ARGUMENT;
        if (!vertices[i].boundary) continue;
        if (vertices[i].next==SIZE_MAX || vertices[i].previous==SIZE_MAX)
            return HENKA_ERROR_INVALID_ARGUMENT;
        ++boundary_vertices;
    }
    if (boundary_vertices!=boundary_count) return HENKA_ERROR_INVALID_ARGUMENT;
    *out_vertices=vertex_count;*out_edges=edge_count;*out_boundary=boundary_count;
    return HENKA_SUCCESS;
}

static henka_result uv_harmonic_boundary(uv_harmonic_vertex* vertices,
    size_t vertex_count,size_t boundary_count,float padding)
{
    size_t start=0U;
    while (start<vertex_count && !vertices[start].boundary) ++start;
    if (start==vertex_count) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t current=start;
    double perimeter=0.0;
    for (size_t i=0U;i<boundary_count;++i)
    {
        const size_t next=vertices[current].next;
        if (next>=vertex_count || (i>0U && current==start))
            return HENKA_ERROR_INVALID_ARGUMENT;
        const double length=uv_harmonic_length(vertices[current].position,vertices[next].position);
        if (!(length>0.0) || !isfinite(length)) return HENKA_ERROR_INVALID_ARGUMENT;
        perimeter+=length;
        current=next;
    }
    if (current!=start || !(perimeter>0.0) || !isfinite(perimeter))
        return HENKA_ERROR_INVALID_ARGUMENT;
    double distance=0.0;
    const double radius=0.5-(double)padding;
    for (size_t i=0U;i<boundary_count;++i)
    {
        const double angle=2.0*UV_HARMONIC_PI*distance/perimeter;
        vertices[current].u=0.5+radius*cos(angle);
        vertices[current].v=0.5+radius*sin(angle);
        const size_t next=vertices[current].next;
        distance+=uv_harmonic_length(vertices[current].position,vertices[next].position);
        current=next;
    }
    return HENKA_SUCCESS;
}

static henka_result uv_harmonic_solve(uv_harmonic_vertex* vertices,size_t count,
    const uv_harmonic_edge* edges,size_t edge_count,size_t* out_iterations)
{
    for (size_t iteration=1U;iteration<=UV_HARMONIC_MAX_ITERATIONS;++iteration)
    {
        for (size_t i=0U;i<count;++i)
        {vertices[i].sum_u=0.0;vertices[i].sum_v=0.0;}
        for (size_t i=0U;i<edge_count;++i)
        {
            uv_harmonic_vertex* a=&vertices[edges[i].a];
            uv_harmonic_vertex* b=&vertices[edges[i].b];
            a->sum_u+=b->u;a->sum_v+=b->v;
            b->sum_u+=a->u;b->sum_v+=a->v;
        }
        double residual=0.0;
        for (size_t i=0U;i<count;++i)
        {
            uv_harmonic_vertex* v=&vertices[i];
            if (v->boundary) continue;
            const double u=v->sum_u/(double)v->degree,w=v->sum_v/(double)v->degree;
            residual=fmax(residual,fmax(fabs(u-v->u),fabs(w-v->v)));
            v->u=u;v->v=w;
        }
        if (residual<=1e-10)
        {
            *out_iterations=iteration;
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_LIMIT;
}

static henka_result uv_harmonic_certify(uv_harmonic_vertex* vertices,size_t vertex_count,
    const uv_harmonic_face* faces,size_t face_count,float padding)
{
    for (size_t i=0U;i<vertex_count;++i)
    {
        const henka_vec2 uv={(float)vertices[i].u,(float)vertices[i].v};
        if (!isfinite(uv.x) || !isfinite(uv.y) ||
            uv.x<padding-1e-7f || uv.x>1.0f-padding+1e-7f ||
            uv.y<padding-1e-7f || uv.y>1.0f-padding+1e-7f)
            return HENKA_ERROR_NUMERIC_RANGE;
        vertices[i].final=uv;
    }
    for (size_t i=0U;i<face_count;++i)
    {
        henka_vec2 a[3];
        for (size_t k=0U;k<3U;++k) a[k]=vertices[faces[i].vertex[k]].final;
        if (uv_harmonic_turn(a[0],a[1],a[2])<=1e-14)
            return HENKA_ERROR_INVALID_ARGUMENT;
        for (size_t j=0U;j<i;++j)
        {
            henka_vec2 b[3];
            for (size_t k=0U;k<3U;++k) b[k]=vertices[faces[j].vertex[k]].final;
            if (!uv_harmonic_separated(a,b) && !uv_harmonic_separated(b,a))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_unwrap_harmonic(henka_authoring_mesh* mesh,
    henka_authoring_face_id seed,float padding,henka_authoring_uv_harmonic_report* out_report)
{
    henka_authoring_uv_harmonic_report report={0};
    if (out_report) *out_report=report;
    if (!mesh || !isfinite(padding) || padding<0.000001f || padding>=0.5f ||
        !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_mesh_desc desc=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    if (!counts.faces) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t limit=counts.faces<UV_HARMONIC_MAX_FACES?counts.faces:UV_HARMONIC_MAX_FACES;
    uv_harmonic_face* faces=henka_calloc(limit,sizeof(*faces));
    size_t* face_map=henka_calloc(desc.max_faces,sizeof(*face_map));
    size_t* parent=henka_calloc(3U*limit,sizeof(*parent));
    size_t* root_map=henka_calloc(3U*limit,sizeof(*root_map));
    uv_harmonic_vertex* vertices=henka_calloc(3U*limit,sizeof(*vertices));
    uv_harmonic_edge* edges=henka_calloc(3U*limit,sizeof(*edges));
    henka_authoring_mesh* candidate=NULL;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    size_t edge_count=0U;
    if (faces && face_map && parent && root_map && vertices && edges)
    {
        r=uv_harmonic_collect(mesh,seed,faces,limit,face_map,&report.faces);
        if (r==HENKA_SUCCESS)
            r=uv_harmonic_topology(mesh,faces,report.faces,parent,root_map,vertices,edges,
                &report.chart_vertices,&edge_count,&report.boundary_vertices);
        if (r==HENKA_SUCCESS)
            r=uv_harmonic_boundary(vertices,report.chart_vertices,report.boundary_vertices,padding);
        if (r==HENKA_SUCCESS)
            r=uv_harmonic_solve(vertices,report.chart_vertices,edges,edge_count,&report.iterations);
        if (r==HENKA_SUCCESS)
            r=uv_harmonic_certify(vertices,report.chart_vertices,faces,report.faces,padding);
        if (r==HENKA_SUCCESS) r=henka_authoring_mesh_clone(mesh,&candidate);
        for (size_t i=0U;i<report.faces && r==HENKA_SUCCESS;++i)
        {
            const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,faces[i].id);
            for (size_t j=0U;j<3U && r==HENKA_SUCCESS;++j)
            {
                r=henka_authoring_mesh_set_face_corner_uv(candidate,face->id,j,
                    vertices[faces[i].vertex[j]].final);
                if (r==HENKA_SUCCESS && !faces[i].adjacent[j])
                {
                    const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,face->edges[j]);
                    if (e->face_count==2U)
                        r=henka_authoring_mesh_set_edge_seam(candidate,e->id,true);
                }
            }
        }
        if (r==HENKA_SUCCESS)
        {
            r=uv_commit(mesh,candidate);
            candidate=NULL;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(edges);henka_free(vertices);henka_free(root_map);
    henka_free(parent);henka_free(face_map);henka_free(faces);
    if (r==HENKA_SUCCESS && out_report) *out_report=report;
    return r;
}
