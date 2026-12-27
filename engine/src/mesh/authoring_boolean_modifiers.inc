/* Exact-coordinate orthogonal CSG. Coordinate compression partitions
 * the source and cutter into rectangular cells, not sampled voxels.
 * A directed face raster certifies the complete source boundary before
 * occupancy classification or any candidate mutation. */
#define BOOLEAN_MAX_COORDS 33U
#define BOOLEAN_MAX_FACE_TILES 262144U
#define BOOLEAN_MAX_SOURCE_FACES 4096U

typedef struct boolean_grid
{
    float coord[3][BOOLEAN_MAX_COORDS];
    size_t count[3],slots;
    int32_t* boundary[3];
    unsigned char* inside;
    henka_authoring_vertex_id* vertices;
    size_t tiles;
} boolean_grid;

static void boolean_release(boolean_grid* g)
{
    for (size_t k=0;k<3U;++k) henka_free(g->boundary[k]);
    henka_free(g->inside);henka_free(g->vertices);
}

static bool boolean_coord_add(boolean_grid* g,size_t axis,float value)
{
    size_t i=0;
    while (i<g->count[axis] && g->coord[axis][i]<value) ++i;
    if (i<g->count[axis] && g->coord[axis][i]==value) return true;
    if (g->count[axis]>=BOOLEAN_MAX_COORDS) return false;
    for (size_t j=g->count[axis];j>i;--j) g->coord[axis][j]=g->coord[axis][j-1U];
    g->coord[axis][i]=value;++g->count[axis];
    return true;
}

static size_t boolean_coord_index(const boolean_grid* g,size_t axis,float value)
{
    for (size_t i=0;i<g->count[axis];++i)
        if (g->coord[axis][i]==value) return i;
    return SIZE_MAX;
}

static size_t boolean_index(const boolean_grid* g,const size_t p[3])
{
    return (p[0]*g->count[1]+p[1])*g->count[2]+p[2];
}

static bool boolean_cell_valid(const boolean_grid* g,const size_t p[3])
{
    for (size_t k=0;k<3U;++k) if (p[k]>=g->count[k]-1U) return false;
    return true;
}

static bool boolean_cell(const boolean_grid* g,const size_t p[3])
{
    return boolean_cell_valid(g,p) && g->inside[boolean_index(g,p)]!=0U;
}

/* Each source face must be a genuine axis-aligned rectangle, with
 * four unique corners and an outward/inward orientation encoded by
 * its winding. No slanted or concave polygon is silently approximated. */
static bool boolean_rectangle(const henka_authoring_mesh* source,const henka_authoring_face* f,
    size_t* axis,int* sign,float low[3],float high[3])
{
    if (f->corner_count!=4U) return false;
    for (size_t k=0;k<3U;++k) {low[k]=FLT_MAX;high[k]=-FLT_MAX;}
    for (size_t i=0;i<4U;++i)
    {
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,f->vertices[i])->position;
        for (size_t k=0;k<3U;++k)
        {
            const float q=(float)modifier_coord(p,k);
            low[k]=fminf(low[k],q);high[k]=fmaxf(high[k],q);
        }
    }
    *axis=SIZE_MAX;
    for (size_t k=0;k<3U;++k)
        if (low[k]==high[k])
        {
            if (*axis!=SIZE_MAX) return false;
            *axis=k;
        }
    if (*axis==SIZE_MAX) return false;
    const size_t u=(*axis+1U)%3U,v=(*axis+2U)%3U;
    unsigned seen=0;
    for (size_t i=0;i<4U;++i)
    {
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,f->vertices[i])->position;
        const double x=modifier_coord(p,u),y=modifier_coord(p,v);
        if ((x!=low[u] && x!=high[u]) || (y!=low[v] && y!=high[v])) return false;
        const unsigned bit=1U<<((x==high[u]?1U:0U)+(y==high[v]?2U:0U));
        if (seen&bit) return false;
        seen|=bit;
        const henka_vec3 next=henka_authoring_mesh_get_vertex(source,f->vertices[(i+1U)%4U])->position;
        if ((x!=modifier_coord(next,u))==(y!=modifier_coord(next,v))) return false;
    }
    double normal[3];
    if (!henka_authoring_mesh_face_normal_area_internal(source,f,normal) || fabs(normal[*axis])<1-1e-12) return false;
    *sign=normal[*axis]>0?1:-1;
    return seen==15U;
}

static henka_result boolean_raster(const henka_authoring_mesh* source,boolean_grid* g,
    henka_authoring_mesh_desc d)
{
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        size_t axis;int sign;float low[3],high[3];
        if (!boolean_rectangle(source,henka_authoring_mesh_get_face(source,id),&axis,&sign,low,high))
            return HENKA_ERROR_INVALID_ARGUMENT;
        const size_t u=(axis+1U)%3U,v=(axis+2U)%3U;
        size_t p[3];p[axis]=boolean_coord_index(g,axis,low[axis]);
        const size_t lo_u=boolean_coord_index(g,u,low[u]),hi_u=boolean_coord_index(g,u,high[u]);
        const size_t lo_v=boolean_coord_index(g,v,low[v]),hi_v=boolean_coord_index(g,v,high[v]);
        if (p[axis]==SIZE_MAX || lo_u==SIZE_MAX || hi_u==SIZE_MAX || lo_v==SIZE_MAX || hi_v==SIZE_MAX)
            return HENKA_ERROR_INVALID_STATE;
        for (p[u]=lo_u;p[u]<hi_u;++p[u])
            for (p[v]=lo_v;p[v]<hi_v;++p[v])
            {
                if (++g->tiles>BOOLEAN_MAX_FACE_TILES) return HENKA_ERROR_LIMIT;
                int32_t* slot=&g->boundary[axis][boolean_index(g,p)];
                if (*slot) return HENKA_ERROR_INVALID_ARGUMENT;
                *slot=sign*(int32_t)(i+1U);
            }
    }
    /* Sweep exact cell intervals along X. A valid closed outward
     * boundary alternates entering (negative X) and leaving (+X). */
    for (size_t y=0;y+1U<g->count[1];++y)
        for (size_t z=0;z+1U<g->count[2];++z)
        {
            bool inside=false;
            for (size_t x=0;x<g->count[0];++x)
            {
                const size_t p[3]={x,y,z},index=boolean_index(g,p);
                const int32_t face=g->boundary[0][index];
                if (face)
                {
                    if ((face<0)==inside) return HENKA_ERROR_INVALID_ARGUMENT;
                    inside=face<0;
                }
                if (x+1U<g->count[0]) g->inside[index]=(unsigned char)inside;
            }
            if (inside) return HENKA_ERROR_INVALID_ARGUMENT;
        }
    /* Independent verification of every plane on all three axes.
     * This rejects overlapping, inverted, incomplete or extraneous
     * surfaces instead of trusting the one-axis classifier alone. */
    for (size_t axis=0;axis<3U;++axis)
    {
        const size_t u=(axis+1U)%3U,v=(axis+2U)%3U;
        size_t p[3];
        for (p[axis]=0;p[axis]<g->count[axis];++p[axis])
            for (p[u]=0;p[u]+1U<g->count[u];++p[u])
                for (p[v]=0;p[v]+1U<g->count[v];++p[v])
                {
                    size_t left[3]={p[0],p[1],p[2]};
                    if (left[axis]) --left[axis];else left[axis]=SIZE_MAX;
                    const bool a=boolean_cell(g,left),b=boolean_cell(g,p);
                    const int32_t face=g->boundary[axis][boolean_index(g,p)];
                    if (a==b ? face!=0 : (a?face<=0:face>=0)) return HENKA_ERROR_INVALID_ARGUMENT;
                }
    }
    return HENKA_SUCCESS;
}

static henka_result boolean_vertex(henka_authoring_mesh* target,boolean_grid* g,
    const size_t p[3],henka_authoring_vertex_id* out)
{
    henka_authoring_vertex_id* id=&g->vertices[boolean_index(g,p)];
    if (!*id)
    {
        const henka_result r=henka_authoring_mesh_add_vertex(target,
            (henka_vec3){g->coord[0][p[0]],g->coord[1][p[1]],g->coord[2][p[2]]},
            (henka_vec2){0,0},0U,id);
        if (r!=HENKA_SUCCESS) return r;
    }
    *out=*id;
    return HENKA_SUCCESS;
}

/* Bilinear interpolation on an original rectangular chart. Cutter
 * surfaces use local [0,1] UVs; source material regions survive. */
static henka_vec2 boolean_source_uv(const henka_authoring_mesh* source,const henka_authoring_face* f,
    size_t u,size_t v,double x,double y)
{
    double lo[2]={DBL_MAX,DBL_MAX},hi[2]={-DBL_MAX,-DBL_MAX},uv[2]={0};
    for (size_t i=0;i<4U;++i)
    {
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,f->vertices[i])->position;
        const double a=modifier_coord(p,u),b=modifier_coord(p,v);
        lo[0]=fmin(lo[0],a);hi[0]=fmax(hi[0],a);lo[1]=fmin(lo[1],b);hi[1]=fmax(hi[1],b);
    }
    const double a=(x-lo[0])/(hi[0]-lo[0]),b=(y-lo[1])/(hi[1]-lo[1]);
    for (size_t i=0;i<4U;++i)
    {
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,f->vertices[i])->position;
        const double w=(modifier_coord(p,u)==hi[0]?a:1-a)*(modifier_coord(p,v)==hi[1]?b:1-b);
        uv[0]+=w*f->uvs[i].x;uv[1]+=w*f->uvs[i].y;
    }
    return (henka_vec2){(float)uv[0],(float)uv[1]};
}

static henka_result boolean_emit_face(const henka_authoring_mesh* source,henka_authoring_mesh* target,
    boolean_grid* g,const size_t cell[3],size_t axis,bool positive,const henka_authoring_modifier* m)
{
    const size_t u=(axis+1U)%3U,v=(axis+2U)%3U;
    size_t p[3]={cell[0],cell[1],cell[2]};
    if (positive) ++p[axis];
    const int32_t provenance=g->boundary[axis][boolean_index(g,p)];
    const henka_authoring_face* f=NULL;
    if ((positive && provenance>0) || (!positive && provenance<0))
    {
        const size_t slot=(size_t)(provenance>0?provenance:-provenance)-1U;
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,slot,&id)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_STATE;
        f=henka_authoring_mesh_get_face(source,id);
    }
    const unsigned corners[4][2]={{0,0},{1,0},{1,1},{0,1}};
    henka_authoring_vertex_id ids[4];henka_vec2 uv[4];
    for (size_t i=0;i<4U;++i)
    {
        const size_t j=positive?i:3U-i;
        p[u]=cell[u]+corners[j][0];p[v]=cell[v]+corners[j][1];
        const henka_result r=boolean_vertex(target,g,p,&ids[i]);
        if (r!=HENKA_SUCCESS) return r;
        uv[i]=f?boolean_source_uv(source,f,u,v,g->coord[u][p[u]],g->coord[v][p[v]]):
            (henka_vec2){(float)corners[j][0],(float)corners[j][1]};
    }
    henka_authoring_face_id id;
    henka_result r=surface_add_quad(target,ids,uv,f?f->material_region:m->cut_material_region,false,&id);
    if (r!=HENKA_SUCCESS) return r;
    const henka_authoring_face* face=henka_authoring_mesh_get_face(target,id);
    /* Conservative hard/seam intent on newly partitioned faces.
     * No original source edge identity is asserted for rebuilt CSG. */
    for (size_t i=0;i<4U && r==HENKA_SUCCESS;++i)
        r=surface_set_edge_flags(target,face->edges[i],true,true);
    return r;
}

static henka_result boolean_apply(const henka_authoring_mesh* source,henka_authoring_mesh* target,
    const henka_authoring_modifier* m)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(source);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(source);
    if (c.faces>BOOLEAN_MAX_SOURCE_FACES) return HENKA_ERROR_LIMIT;
    surface_analysis a;
    henka_result r=surface_analyze(source,&a);
    if (r!=HENKA_SUCCESS) return r;
    const bool closed=a.boundary==0U;surface_release(&a);
    if (!closed) return HENKA_ERROR_INVALID_ARGUMENT;
    boolean_grid g={0};
    float low[3],high[3];
    for (size_t k=0;k<3U;++k)
    {
        const double center=modifier_coord(m->origin,k),extent=modifier_coord(m->offset,k);
        if (!(extent>0) || fabs(center-extent)>FLT_MAX || fabs(center+extent)>FLT_MAX)
            return HENKA_ERROR_INVALID_ARGUMENT;
        low[k]=(float)(center-extent);high[k]=(float)(center+extent);
        if (!(low[k]<high[k])) return HENKA_ERROR_NUMERIC_RANGE;
        (void)boolean_coord_add(&g,k,low[k]);(void)boolean_coord_add(&g,k,high[k]);
    }
    for (size_t i=0;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)!=HENKA_SUCCESS) continue;
        const henka_vec3 p=henka_authoring_mesh_get_vertex(source,id)->position;
        for (size_t k=0;k<3U;++k)
            if (!boolean_coord_add(&g,k,(float)modifier_coord(p,k))) return HENKA_ERROR_LIMIT;
    }
    g.slots=g.count[0]*g.count[1]*g.count[2]; /* each <=33 */
    for (size_t k=0;k<3U;++k) g.boundary[k]=henka_calloc(g.slots,sizeof(*g.boundary[k]));
    g.inside=henka_calloc(g.slots,sizeof(*g.inside));
    g.vertices=henka_calloc(g.slots,sizeof(*g.vertices));
    if (!g.boundary[0] || !g.boundary[1] || !g.boundary[2] || !g.inside || !g.vertices)
    {boolean_release(&g);return HENKA_ERROR_OUT_OF_MEMORY;}
    r=boolean_raster(source,&g,d);
    size_t p[3],occupied=0;
    for (p[0]=0;p[0]+1U<g.count[0] && r==HENKA_SUCCESS;++p[0])
        for (p[1]=0;p[1]+1U<g.count[1];++p[1])
            for (p[2]=0;p[2]+1U<g.count[2];++p[2])
            {
                bool cutter=true;
                for (size_t k=0;k<3U;++k)
                    cutter&=g.coord[k][p[k]]>=low[k] && g.coord[k][p[k]+1U]<=high[k];
                const size_t index=boolean_index(&g,p);
                const bool in=g.inside[index]!=0U;
                const bool result=m->type==HENKA_AUTHORING_MODIFIER_BOOLEAN_UNION?in||cutter:
                    m->type==HENKA_AUTHORING_MODIFIER_BOOLEAN_DIFFERENCE?in&&!cutter:in&&cutter;
                g.inside[index]=(unsigned char)result;
                if (result) ++occupied;
            }
    if (r==HENKA_SUCCESS && !occupied) r=HENKA_ERROR_INVALID_ARGUMENT;
    size_t faces=0;
    for (p[0]=0;p[0]+1U<g.count[0] && r==HENKA_SUCCESS;++p[0])
        for (p[1]=0;p[1]+1U<g.count[1];++p[1])
            for (p[2]=0;p[2]+1U<g.count[2];++p[2])
                if (boolean_cell(&g,p))
                    for (size_t k=0;k<3U;++k)
                    {
                        size_t neighbor[3]={p[0],p[1],p[2]};
                        neighbor[k]=p[k]?p[k]-1U:SIZE_MAX;
                        if (!boolean_cell(&g,neighbor)) ++faces;
                        neighbor[k]=p[k]+1U;
                        if (!boolean_cell(&g,neighbor)) ++faces;
                    }
    if (r==HENKA_SUCCESS && (faces>d.max_faces || faces>d.max_edges/2U))
        r=HENKA_ERROR_LIMIT;
    for (size_t i=0;i<d.max_faces && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(source,i,&id)==HENKA_SUCCESS)
            r=henka_authoring_mesh_remove_face(target,id);
    }
    for (size_t i=0;i<d.max_vertices && r==HENKA_SUCCESS;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(source,i,&id)==HENKA_SUCCESS)
            r=henka_authoring_mesh_remove_vertex(target,id);
    }
    for (p[0]=0;p[0]+1U<g.count[0] && r==HENKA_SUCCESS;++p[0])
        for (p[1]=0;p[1]+1U<g.count[1] && r==HENKA_SUCCESS;++p[1])
            for (p[2]=0;p[2]+1U<g.count[2] && r==HENKA_SUCCESS;++p[2])
                if (boolean_cell(&g,p))
                    for (size_t k=0;k<3U && r==HENKA_SUCCESS;++k)
                    {
                        size_t neighbor[3]={p[0],p[1],p[2]};
                        neighbor[k]=p[k]?p[k]-1U:SIZE_MAX;
                        if (!boolean_cell(&g,neighbor)) r=boolean_emit_face(source,target,&g,p,k,false,m);
                        neighbor[k]=p[k]+1U;
                        if (r==HENKA_SUCCESS && !boolean_cell(&g,neighbor))
                            r=boolean_emit_face(source,target,&g,p,k,true,m);
                    }
    boolean_release(&g);
    if (r==HENKA_SUCCESS)
    {
        /* Edge/vertex-only touching solids and nonmanifold contacts
         * are rejected; never publish an invalid CSG mesh. */
        r=surface_analyze(target,&a);
        if (r==HENKA_SUCCESS)
        {
            if (a.boundary) r=HENKA_ERROR_INVALID_STATE;
            surface_release(&a);
        }
    }
    return r;
}
