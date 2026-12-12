/* UV component edits operate on face corners. A welded movement follows
 * only the UV-continuous fan of the selected geometric vertex. */
#define UV_COMPONENT_MAX_VISITS 4096U
#define UV_COMPONENT_MAX_FACE_CORNERS 4096U

typedef struct uv_component_ref
{
    henka_authoring_face_id face;
    size_t corner;
} uv_component_ref;

static bool uv_component_equal(henka_vec2 a,henka_vec2 b)
{
    return fabs((double)a.x-b.x)<=0.0001 && fabs((double)a.y-b.y)<=0.0001;
}

/* Follow one incident edge only when both of its endpoint UVs agree.
 * This avoids crossing a seam merely because one endpoint is coincident. */
static henka_result uv_component_neighbor(const henka_authoring_mesh* mesh,
    const henka_authoring_face* face,size_t corner,size_t edge_corner,
    uv_component_ref* out,bool* linked)
{
    *linked=false;
    const size_t next=(edge_corner+1U)%face->corner_count;
    const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,face->edges[edge_corner]);
    if (!e || (corner!=edge_corner && corner!=next) || e->face_count==0U || e->face_count>2U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (e->face_count!=2U || e->seam) return HENKA_SUCCESS;
    const henka_authoring_face_id other_id=e->faces[0]==face->id?e->faces[1]:e->faces[0];
    const henka_authoring_face* other=henka_authoring_mesh_get_face(mesh,other_id);
    if (!other) return HENKA_ERROR_INVALID_ARGUMENT;
    if (other->corner_count>UV_COMPONENT_MAX_FACE_CORNERS) return HENKA_ERROR_LIMIT;
    size_t k=0U;
    while (k<other->corner_count && other->edges[k]!=e->id) ++k;
    if (k==other->corner_count) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t n=(k+1U)%other->corner_count;
    size_t first,second;
    if (other->vertices[k]==face->vertices[edge_corner] &&
        other->vertices[n]==face->vertices[next])
    {first=k;second=n;}
    else if (other->vertices[n]==face->vertices[edge_corner] &&
        other->vertices[k]==face->vertices[next])
    {first=n;second=k;}
    else return HENKA_ERROR_INVALID_ARGUMENT;
    if (!uv_component_equal(face->uvs[edge_corner],other->uvs[first]) ||
        !uv_component_equal(face->uvs[next],other->uvs[second]))
        return HENKA_SUCCESS;
    out->face=other_id;
    out->corner=corner==edge_corner?first:second;
    *linked=true;
    return HENKA_SUCCESS;
}

static henka_result uv_component_collect(const henka_authoring_mesh* mesh,
    uv_component_ref seed,bool split,uv_component_ref* queue,size_t capacity,
    unsigned char* seen,size_t seen_capacity,size_t* out_count)
{
    size_t slot;
    if (henka_authoring_mesh_get_face_slot(mesh,seed.face,&slot)!=HENKA_SUCCESS ||
        slot>=seen_capacity || capacity==0U) return HENKA_ERROR_INVALID_ARGUMENT;
    queue[0]=seed;
    seen[slot]=1U;
    size_t count=1U;
    if (!split)
    {
        for (size_t i=0U;i<count;++i)
        {
            const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,queue[i].face);
            const size_t corner=queue[i].corner;
            if (!f || corner>=f->corner_count) return HENKA_ERROR_INVALID_ARGUMENT;
            if (f->corner_count>UV_COMPONENT_MAX_FACE_CORNERS) return HENKA_ERROR_LIMIT;
            const size_t incident[2]={corner,(corner+f->corner_count-1U)%f->corner_count};
            for (size_t j=0U;j<2U;++j)
            {
                uv_component_ref neighbor={0};
                bool linked=false;
                const henka_result r=uv_component_neighbor(mesh,f,corner,incident[j],&neighbor,&linked);
                if (r!=HENKA_SUCCESS) return r;
                if (!linked) continue;
                if (henka_authoring_mesh_get_face_slot(mesh,neighbor.face,&slot)!=HENKA_SUCCESS ||
                    slot>=seen_capacity) return HENKA_ERROR_INVALID_ARGUMENT;
                if (seen[slot]) continue;
                if (count==capacity) return HENKA_ERROR_LIMIT;
                seen[slot]=1U;
                queue[count++]=neighbor;
            }
        }
    }
    *out_count=count;
    return HENKA_SUCCESS;
}

static henka_result uv_component_apply(const henka_authoring_mesh* source,
    henka_authoring_mesh* candidate,const uv_component_ref* queue,size_t count,
    bool split,henka_vec2 offset,size_t* moved)
{
    if (!count) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_face* seed=henka_authoring_mesh_get_face(source,queue[0].face);
    if (!seed || queue[0].corner>=seed->corner_count) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec2 seed_uv=seed->uvs[queue[0].corner];
    const double x=(double)seed_uv.x+offset.x,y=(double)seed_uv.y+offset.y;
    if (!isfinite(x) || !isfinite(y) || fabs(x)>FLT_MAX || fabs(y)>FLT_MAX)
        return HENKA_ERROR_NUMERIC_RANGE;
    /* Welded corners use one identical stored target, avoiding new seams
     * caused by independent rounding of previously near-equal UVs. */
    const henka_vec2 next={(float)x,(float)y};
    for (size_t i=0U;i<count;++i)
    {
        const henka_authoring_face* f=henka_authoring_mesh_get_face(source,queue[i].face);
        const size_t corner=queue[i].corner;
        if (!f || corner>=f->corner_count) return HENKA_ERROR_INVALID_ARGUMENT;
        const henka_vec2 old=f->uvs[corner];
        if (old.x==next.x && old.y==next.y) continue;
        henka_result r=henka_authoring_mesh_set_face_corner_uv(candidate,f->id,corner,next);
        if (r!=HENKA_SUCCESS) return r;
        if (split)
        {
            const size_t incident[2]={corner,(corner+f->corner_count-1U)%f->corner_count};
            for (size_t j=0U;j<2U;++j)
            {
                const henka_authoring_edge* e=henka_authoring_mesh_get_edge(source,f->edges[incident[j]]);
                if (!e) return HENKA_ERROR_INVALID_ARGUMENT;
                if (e->face_count==2U)
                {
                    r=henka_authoring_mesh_set_edge_seam(candidate,e->id,true);
                    if (r!=HENKA_SUCCESS) return r;
                }
            }
        }
        ++*moved;
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_move_uv_component(henka_authoring_mesh* mesh,
    henka_authoring_face_id face_id,size_t corner,bool edge,bool split,
    henka_vec2 offset,size_t* out_moved)
{
    if (out_moved) *out_moved=0U;
    if (!mesh || !isfinite(offset.x) || !isfinite(offset.y) ||
        !henka_authoring_mesh_validate(mesh)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_authoring_face* face=henka_authoring_mesh_get_face(mesh,face_id);
    if (!face || corner>=face->corner_count) return HENKA_ERROR_INVALID_ARGUMENT;
    if (face->corner_count>UV_COMPONENT_MAX_FACE_CORNERS) return HENKA_ERROR_LIMIT;
    if (offset.x==0.0f && offset.y==0.0f) return HENKA_SUCCESS;
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts counts=henka_authoring_mesh_get_counts(mesh);
    const size_t limit=counts.faces<UV_COMPONENT_MAX_VISITS?counts.faces:UV_COMPONENT_MAX_VISITS;
    uv_component_ref* queue=henka_calloc(limit,sizeof(*queue));
    unsigned char* seen=henka_calloc(d.max_faces,sizeof(*seen));
    henka_authoring_mesh* candidate=NULL;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    size_t moved=0U;
    if (queue && seen)
    {
        r=henka_authoring_mesh_clone(mesh,&candidate);
        const size_t seeds=edge?2U:1U;
        for (size_t i=0U;i<seeds && r==HENKA_SUCCESS;++i)
        {
            for (size_t j=0U;j<d.max_faces;++j) seen[j]=0U;
            size_t count=0U;
            const uv_component_ref seed={face_id,(corner+i)%face->corner_count};
            r=uv_component_collect(mesh,seed,split,queue,limit,seen,d.max_faces,&count);
            if (r==HENKA_SUCCESS)
                r=uv_component_apply(mesh,candidate,queue,count,split,offset,&moved);
        }
        if (r==HENKA_SUCCESS && moved)
        {
            r=uv_commit(mesh,candidate);
            candidate=NULL;
        }
    }
    henka_authoring_mesh_destroy(candidate);
    henka_free(seen);henka_free(queue);
    if (r==HENKA_SUCCESS && out_moved) *out_moved=moved;
    return r;
}
