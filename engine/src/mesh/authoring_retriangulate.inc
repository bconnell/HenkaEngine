/* A pass over independent compatible triangle pairs. Use the same face-loop
 * transaction as manual Rotate Edge so face identifiers and outer edge
 * attributes survive. Never rotate across a crease or change texture mapping. */
typedef struct retopo_triangle
{
    henka_authoring_vertex_id vertices[3];
    henka_vec2 uv[3];
} retopo_triangle;

static uint64_t retopo_key(uint32_t a, uint32_t b)
{
    return a < b ? ((uint64_t)a << 32) | b : ((uint64_t)b << 32) | a;
}

static int retopo_compare(const void* left, const void* right)
{
    const uint64_t a = *(const uint64_t*)left;
    const uint64_t b = *(const uint64_t*)right;
    return (a > b) - (a < b);
}

/* Signed double area in the original tangent plane. The mean ratio is
 * scale independent and reaches one for an equilateral triangle. */
static double retopo_quality(henka_vec3 a, henka_vec3 b, henka_vec3 c,
    const double normal[3], double* area)
{
    double u[3] = {0}, v[3] = {0}, sum = 0;
    for (size_t k = 0; k < 3; ++k)
    {
        u[k] = modifier_coord(b,k) - modifier_coord(a,k);
        v[k] = modifier_coord(c,k) - modifier_coord(a,k);
        const double delta = u[k] - v[k];
        sum += u[k]*u[k] + v[k]*v[k] + delta*delta;
    }
    *area = normal[0]*(u[1]*v[2]-u[2]*v[1]) + normal[1]*(u[2]*v[0]-u[0]*v[2]) +
        normal[2]*(u[0]*v[1]-u[1]*v[0]);
    return sum > 0 ? 2.0*sqrt(3.0)*(*area)/sum : 0;
}

static double retopo_uv_area(henka_vec2 a,henka_vec2 b,henka_vec2 c)
{
    return ((double)b.x-a.x)*((double)c.y-a.y)-((double)b.y-a.y)*((double)c.x-a.x);
}

/* A common convex UV quadrilateral parameterizes both triangulations. Their
 * difference is affine on each of the four triangles cut by the diagonals.
 * It vanishes on the perimeter, so its maximum norm occurs at the crossing.
 * For a constant UV use the projection onto the average tangent plane. */
static bool retopo_bounded_flip(const henka_vec3 p[4],const henka_vec2 uv[4],
    const double n[3],const double other[3],double tolerance)
{
    if (!(n[0]*other[0]+n[1]*other[1]+n[2]*other[2]>0.0)) return false;
    const unsigned char loops[4][3]={{0,1,2},{1,0,3},{2,0,3},{2,3,1}};
    double area[4],quality[4];
    bool constant=true;
    for (size_t i=1;i<4;++i)
        if (uv[i].x!=uv[0].x || uv[i].y!=uv[0].y) constant=false;
    for (size_t i=0;i<4;++i)
    {
        const size_t a=loops[i][0],b=loops[i][1],c=loops[i][2];
        double u[3],v[3],sum=0;
        for (size_t k=0;k<3;++k)
        {
            u[k]=modifier_coord(p[b],k)-modifier_coord(p[a],k);
            v[k]=modifier_coord(p[c],k)-modifier_coord(p[a],k);
            const double delta=u[k]-v[k];
            sum+=u[k]*u[k]+v[k]*v[k]+delta*delta;
        }
        const double cross[3]={u[1]*v[2]-u[2]*v[1],u[2]*v[0]-u[0]*v[2],u[0]*v[1]-u[1]*v[0]};
        double first=0,second=0,length2=0;
        for (size_t k=0;k<3;++k)
        {
            first+=cross[k]*n[k];
            second+=cross[k]*other[k];
            length2+=cross[k]*cross[k];
        }
        if (!(first>0 && second>0 && sum>0)) return false;
        quality[i]=2.0*sqrt(3.0)*sqrt(length2)/sum;
        area[i]=constant ? first+second : retopo_uv_area(uv[a],uv[b],uv[c]);
        if (!isfinite(area[i]) || area[i]==0 || (area[i]<0)!=(area[0]<0)) return false;
    }
    if (!(fmin(quality[2],quality[3])>fmin(quality[0],quality[1])+64.0*DBL_EPSILON)) return false;
    const double t=area[2]/(area[2]+area[3]),s=area[0]/(area[0]+area[1]);
    double error2=0;
    for (size_t k=0;k<3;++k)
    {
        const double a=modifier_coord(p[0],k),c=modifier_coord(p[2],k);
        const double delta=(a-c)+t*(modifier_coord(p[1],k)-a)-s*(modifier_coord(p[3],k)-c);
        error2+=delta*delta;
    }
    return error2<=tolerance*tolerance;
}

static bool retopo_pair(const henka_authoring_mesh* mesh, const henka_authoring_edge* edge,
    const uint64_t* keys, size_t key_count, double gain, double tolerance, retopo_triangle* out)
{
    const henka_authoring_face* f = henka_authoring_mesh_get_face(mesh,edge->faces[0]);
    const henka_authoring_face* g = henka_authoring_mesh_get_face(mesh,edge->faces[1]);
    if (!f || !g || f->corner_count != 3 || g->corner_count != 3 ||
        f->smooth != g->smooth || f->material_region != g->material_region) return false;
    size_t i = 0, j = 0;
    while (i < 3 && f->edges[i] != edge->id) ++i;
    while (j < 3 && g->edges[j] != edge->id) ++j;
    if (i == 3 || j == 3) return false;
    const uint32_t id[] = {f->vertices[i], f->vertices[(i+1)%3],
        f->vertices[(i+2)%3], g->vertices[(j+2)%3]};
    const henka_vec2 uv[] = {f->uvs[i], f->uvs[(i+1)%3], f->uvs[(i+2)%3], g->uvs[(j+2)%3]};
    if (id[0] != g->vertices[(j+1)%3] || id[1] != g->vertices[j] || id[2] == id[3] ||
        uv[0].x != g->uvs[(j+1)%3].x || uv[0].y != g->uvs[(j+1)%3].y ||
        uv[1].x != g->uvs[j].x || uv[1].y != g->uvs[j].y) return false;
    const uint64_t key = retopo_key(id[2], id[3]);
    if (bsearch(&key, keys, key_count, sizeof(key), retopo_compare)) return false;
    double n[3], other[3];
    if (!surface_face_normal(mesh,f,n) || !surface_face_normal(mesh,g,other)) return false;
    henka_vec3 p[4] = {0};
    for (size_t k = 0; k < 4; ++k) p[k] = henka_authoring_mesh_get_vertex(mesh,id[k])->position;
    if (tolerance>0)
    {
        if (!retopo_bounded_flip(p,uv,n,other,tolerance)) return false;
    }
    else
    {
        for (size_t k = 0; k < 3; ++k)
            if (fabs(n[k]-other[k]) > 64.0*DBL_EPSILON) return false;
        double abc, bad, cad, cdb;
        const double old_a = retopo_quality(p[0],p[1],p[2],n,&abc);
        const double old_b = retopo_quality(p[1],p[0],p[3],n,&bad);
        const double new_a = retopo_quality(p[2],p[0],p[3],n,&cad);
        const double new_b = retopo_quality(p[2],p[3],p[1],n,&cdb);
        if (!(fmin(new_a,new_b) > fmin(old_a,old_b) + gain + 64.0*DBL_EPSILON)) return false;

        /* Both diagonals must interpolate the same UV at their intersection.
         * With fixed boundary values this preserves the entire piecewise map. */
        for (size_t k = 0; k < 2; ++k)
        {
            const double a = k ? uv[0].y : uv[0].x, b = k ? uv[1].y : uv[1].x;
            const double c = k ? uv[2].y : uv[2].x, d = k ? uv[3].y : uv[3].x;
            const double lhs = cdb*a + cad*b, rhs = bad*c + abc*d;
            const double scale = fabs(cdb*a) + fabs(cad*b) + fabs(bad*c) + fabs(abc*d);
            if (fabs(lhs-rhs) > 64.0*DBL_EPSILON*scale) return false;
        }
    }
    out[0] = (retopo_triangle){{id[2],id[0],id[3]}, {uv[2],uv[0],uv[3]}};
    out[1] = (retopo_triangle){{id[2],id[3],id[1]}, {uv[2],uv[3],uv[1]}};
    return true;
}

static henka_result surface_retriangulate(henka_authoring_mesh* mesh, float gain,float tolerance,
    const henka_authoring_face_id* region,size_t region_count,size_t* changed)
{
    surface_analysis a;
    henka_result r = surface_analyze(mesh,&a);
    if (r != HENKA_SUCCESS) return r;
    for (size_t i=0;i<region_count;++i)
    {
        size_t slot=0;
        if (henka_authoring_mesh_get_face_slot(mesh,region[i],&slot)!=HENKA_SUCCESS ||
            slot>=a.d.max_faces || a.faces[slot].in_region)
        {
            surface_release(&a);
            return HENKA_ERROR_INVALID_ARGUMENT;
        }
        a.faces[slot].in_region=true;
    }
    uint64_t* keys = henka_calloc(a.c.edges,sizeof(*keys));
    retopo_triangle* triangles = henka_calloc(a.c.faces,sizeof(*triangles));
    henka_authoring_face_loop_update* updates = henka_calloc(a.c.faces,sizeof(*updates));
    if (!keys || !triangles || !updates) r = HENKA_ERROR_OUT_OF_MEMORY;
    size_t count = 0, used = 0;
    for (size_t i = 0; r == HENKA_SUCCESS && i < a.d.max_edges; ++i)
    {
        henka_authoring_edge_id id;
        if (henka_authoring_mesh_get_edge_id_at(mesh,i,&id) != HENKA_SUCCESS) continue;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh,id);
        keys[count++] = retopo_key(edge->vertices[0],edge->vertices[1]);
    }
    if (r == HENKA_SUCCESS) qsort(keys,count,sizeof(*keys),retopo_compare);
    for (size_t i = 0; r == HENKA_SUCCESS && i < a.d.max_edges; ++i)
    {
        const surface_edge* pair = &a.edges[i];
        if (pair->count != 2 || a.faces[pair->faces[0]].paired || a.faces[pair->faces[1]].paired) continue;
        if (region && (!a.faces[pair->faces[0]].in_region || !a.faces[pair->faces[1]].in_region)) continue;
        henka_authoring_edge_id id;
        r = henka_authoring_mesh_get_edge_id_at(mesh,i,&id);
        if (r != HENKA_SUCCESS) break;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh,id);
        if (edge->hard || edge->seam || !retopo_pair(mesh,edge,keys,count,gain,tolerance,&triangles[used])) continue;
        for (size_t k = 0; k < 2; ++k)
        {
            const henka_authoring_face* face = henka_authoring_mesh_get_face(mesh,edge->faces[k]);
            updates[used] = (henka_authoring_face_loop_update){face->id,false,
                triangles[used].vertices,triangles[used].uv,3,face->material_region,face->smooth};
            a.faces[pair->faces[k]].paired = true;
            ++used;
        }
    }
    if (r == HENKA_SUCCESS && used)
    {
        /* One proposal per source edge at most. Reuse the edge index
         * after all existing-edge queries have finished. Only identical
         * unordered pairs conflict, not distinct spokes in a vertex fan.
         * Keep the first proposal in traversal order for each pair. */
        const size_t proposals=used/2;
        for (size_t i=0;i<proposals;++i)
            keys[i]=retopo_key(triangles[2*i].vertices[0],triangles[2*i].vertices[2]);
        qsort(keys,proposals,sizeof(*keys),retopo_compare);
        size_t unique=0;
        for (size_t i=0;i<proposals;++i)
            if (!unique || keys[i]!=keys[unique-1]) keys[unique++]=keys[i];
        size_t accepted=0;
        for (size_t i=0;i<used;i+=2)
        {
            const uint64_t key=retopo_key(triangles[i].vertices[0],triangles[i].vertices[2]);
            const uint64_t* match=bsearch(&key,keys,unique,sizeof(key),retopo_compare);
            if (!match) { r=HENKA_ERROR_INVALID_STATE; break; }
            const size_t slot=(size_t)(match-keys);
            if (a.faces[slot].diagonal_claimed) continue;
            a.faces[slot].diagonal_claimed=true;
            updates[accepted++]=updates[i];
            updates[accepted++]=updates[i+1];
        }
        if (r==HENKA_SUCCESS)
            r=henka_authoring_mesh_apply_face_loop_updates_internal(mesh,updates,accepted);
        if (r==HENKA_SUCCESS && changed) *changed=accepted/2;
    }
    henka_free(updates);
    henka_free(triangles);
    henka_free(keys);
    surface_release(&a);
    return r;
}
