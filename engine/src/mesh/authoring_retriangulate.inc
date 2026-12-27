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

static bool retopo_pair(const henka_authoring_mesh* mesh, const henka_authoring_edge* edge,
    const uint64_t* keys, size_t key_count, double gain, retopo_triangle* out)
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
    for (size_t k = 0; k < 3; ++k)
        if (fabs(n[k]-other[k]) > 64.0*DBL_EPSILON) return false;
    henka_vec3 p[4] = {0};
    for (size_t k = 0; k < 4; ++k) p[k] = henka_authoring_mesh_get_vertex(mesh,id[k])->position;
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
    out[0] = (retopo_triangle){{id[2],id[0],id[3]}, {uv[2],uv[0],uv[3]}};
    out[1] = (retopo_triangle){{id[2],id[3],id[1]}, {uv[2],uv[3],uv[1]}};
    return true;
}

static henka_result surface_retriangulate(henka_authoring_mesh* mesh, float gain)
{
    surface_analysis a;
    henka_result r = surface_analyze(mesh,&a);
    if (r != HENKA_SUCCESS) return r;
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
        henka_authoring_edge_id id;
        r = henka_authoring_mesh_get_edge_id_at(mesh,i,&id);
        if (r != HENKA_SUCCESS) break;
        const henka_authoring_edge* edge = henka_authoring_mesh_get_edge(mesh,id);
        if (edge->hard || edge->seam || !retopo_pair(mesh,edge,keys,count,gain,&triangles[used])) continue;
        /* Avoid duplicate new diagonals even on overlapping charts. */
        size_t left = SIZE_MAX, right = SIZE_MAX;
        r = henka_authoring_mesh_get_vertex_slot(mesh,triangles[used].vertices[0],&left);
        if (r != HENKA_SUCCESS) break;
        r = henka_authoring_mesh_get_vertex_slot(mesh,triangles[used].vertices[2],&right);
        if (r != HENKA_SUCCESS) break;
        if (left >= a.d.max_vertices || right >= a.d.max_vertices)
        {
            r = HENKA_ERROR_INVALID_ARGUMENT;
            break;
        }
        if (a.vertices[left].diagonal_endpoint || a.vertices[right].diagonal_endpoint) continue;
        a.vertices[left].diagonal_endpoint = a.vertices[right].diagonal_endpoint = true;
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
        r = henka_authoring_mesh_apply_face_loop_updates_internal(mesh,updates,used);
    henka_free(updates);
    henka_free(triangles);
    henka_free(keys);
    surface_release(&a);
    return r;
}
