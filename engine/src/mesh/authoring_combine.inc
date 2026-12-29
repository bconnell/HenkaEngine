/* Candidate construction shares the storage, ID lookups and clone lineage
 * of the mesh implementation. No scene or source owner is consumed. */
#include <henka/authoring_modeling.h>

void henka_authoring_combination_destroy(henka_authoring_combination* result)
{
    if (!result) return;
    henka_authoring_mesh_destroy(result->mesh);
    henka_free(result->mappings);
    *result=(henka_authoring_combination){0};
}

static bool combine_transform_valid(henka_transform t)
{
    const henka_quat q=t.rotation;
    return isfinite(t.position.x) && isfinite(t.position.y) && isfinite(t.position.z) &&
        isfinite(t.scale.x) && isfinite(t.scale.y) && isfinite(t.scale.z) &&
        t.scale.x!=0 && t.scale.y!=0 && t.scale.z!=0 &&
        isfinite(q.x) && isfinite(q.y) && isfinite(q.z) && isfinite(q.w) &&
        (q.x!=0 || q.y!=0 || q.z!=0 || q.w!=0);
}

static bool combine_reflected(henka_vec3 scale)
{
    return ((scale.x<0)!=(scale.y<0))!=(scale.z<0);
}

static int combine_compare_region(const void* a,const void* b)
{
    const uint32_t left=*(const uint32_t*)a,right=*(const uint32_t*)b;
    return (left>right)-(left<right);
}

static size_t combine_regions(const henka_authoring_mesh* mesh,uint32_t* ids)
{
    size_t n=0;
    for (size_t i=0;i<mesh->desc.max_vertices;++i)
        if (mesh->vertices[i].active) ids[n++]=mesh->vertices[i].material_region;
    for (size_t i=0;i<mesh->desc.max_faces;++i)
        if (mesh->faces[i].active) ids[n++]=mesh->faces[i].material_region;
    for (size_t i=0;i<mesh->region_material_binding_count;++i)
        ids[n++]=mesh->region_material_bindings[i].region_id;
    qsort(ids,n,sizeof(*ids),combine_compare_region);
    size_t unique=0;
    for (size_t i=0;i<n;++i)
        if (!unique || ids[i]!=ids[unique-1]) ids[unique++]=ids[i];
    return unique;
}

static uint32_t combine_region_id(const uint32_t* ids,size_t count,
    const henka_authoring_combine_mapping* regions,uint32_t original)
{
    const uint32_t* match=bsearch(&original,ids,count,sizeof(*ids),combine_compare_region);
    return match ? regions[match-ids].combined : HENKA_AUTHORING_INVALID_ID;
}

static henka_result combine_slot(henka_authoring_mesh* mesh,const char* path,uint32_t* slot)
{
    if (!path) { *slot=HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID; return HENKA_SUCCESS; }
    for (size_t i=1;i<mesh->material_slot_count;++i)
        if (!strcmp(mesh->material_slots[i].asset_path,path))
        {
            *slot=mesh->material_slots[i].id;
            return HENKA_SUCCESS;
        }
    return henka_authoring_mesh_add_material_slot(mesh,path,slot);
}

static henka_result combine_append(const henka_authoring_combine_part* parts,size_t part,
    henka_authoring_combination* c,uint32_t* regions,size_t reserved,size_t* cursor,
    uint32_t* next,uint32_t* vertices,uint32_t* loop)
{
    const henka_authoring_mesh* src=parts[part].mesh;
    henka_authoring_mesh* dest=c->mesh;
    henka_transform world=parts[part].world, target=parts[0].world;
    world.rotation=henka_quat_normalize(world.rotation);
    const henka_quat q=henka_quat_normalize(target.rotation);
    const henka_quat inverse={-q.x,-q.y,-q.z,q.w};
    /* The two signs of a unit quaternion encode the same rotation.
     * Identical local frames require no floating point round trip. */
    const henka_quat w = world.rotation;
    const bool same_rotation =
        (w.x==q.x && w.y==q.y && w.z==q.z && w.w==q.w) ||
        (w.x==-q.x && w.y==-q.y && w.z==-q.z && w.w==-q.w);
    const bool same_frame = same_rotation &&
        world.position.x==target.position.x && world.position.y==target.position.y &&
        world.position.z==target.position.z && world.scale.x==target.scale.x &&
        world.scale.y==target.scale.y && world.scale.z==target.scale.z;
    const bool flip=combine_reflected(world.scale)!=combine_reflected(target.scale);
    henka_result r;
    henka_authoring_combine_mapping* slots=c->mappings+c->count;
    for (size_t i=0;i<src->material_slot_count;++i)
    {
        const char* path=i ? src->material_slots[i].asset_path : parts[part].default_material;
        uint32_t id=(uint32_t)i;
        if (part && (r=combine_slot(dest,path,&id))!=HENKA_SUCCESS) return r;
        c->mappings[c->count++]=(henka_authoring_combine_mapping){part,HENKA_COMBINE_SLOT,(uint32_t)i,id};
    }
    uint32_t* ids=regions+reserved;
    const size_t n=part ? combine_regions(src,ids) : reserved;
    if (!part) ids=regions;
    henka_authoring_combine_mapping* bindings=c->mappings+c->count;
    for (size_t i=0;i<n;++i)
    {
        uint32_t id=ids[i];
        if (part)
        {
            /* Assign monotonically, skipping even unused active bindings. */
            while (*cursor<reserved && regions[*cursor]==*next)
            {
                ++*cursor;
                ++*next;
            }
            if (*next==HENKA_AUTHORING_INVALID_ID) return HENKA_ERROR_LIMIT;
            id=(*next)++;
            /* All sources were validated before cloning the active mesh. */
            bool found=false;
            const size_t binding=authoring_region_binding_lower_bound(src,ids[i],&found);
            const uint32_t slot=found ? src->region_material_bindings[binding].slot_id
                : HENKA_AUTHORING_DEFAULT_MATERIAL_SLOT_ID;
            r=henka_authoring_mesh_set_region_material_slot(dest,id,slots[slot].combined);
            if (r!=HENKA_SUCCESS) return r;
        }
        c->mappings[c->count++]=(henka_authoring_combine_mapping){part,HENKA_COMBINE_REGION,ids[i],id};
    }
    for (size_t i=0;i<src->desc.max_vertices;++i)
    {
        const henka_authoring_vertex* v=&src->vertices[i];
        if (!v->active) continue;
        uint32_t id=v->id;
        if (part)
        {
            henka_vec3 local = v->position;
            if (!same_frame)
            {
                const henka_vec3 p={v->position.x*world.scale.x,v->position.y*world.scale.y,v->position.z*world.scale.z};
                const henka_vec3 delta=henka_vec3_subtract(world.position,target.position);
                const henka_vec3 a=henka_quat_rotate_vec3(inverse,
                    henka_vec3_add(delta,henka_quat_rotate_vec3(world.rotation,p)));
                local=(henka_vec3){a.x/target.scale.x,a.y/target.scale.y,a.z/target.scale.z};
            }
            if (!isfinite(local.x)||!isfinite(local.y)||!isfinite(local.z)) return HENKA_ERROR_NUMERIC_RANGE;
            r=henka_authoring_mesh_add_vertex(dest,local,v->uv,
                combine_region_id(ids,n,bindings,v->material_region),&id);
            if (r!=HENKA_SUCCESS) return r;
        }
        vertices[i]=id;
        c->mappings[c->count++]=(henka_authoring_combine_mapping){part,HENKA_COMBINE_VERTEX,v->id,id};
    }
    for (size_t i=0;i<src->desc.max_edges;++i)
    {
        const henka_authoring_edge* edge=&src->edges[i];
        if (!edge->active) continue;
        uint32_t id=edge->id;
        if (part)
        {
            /* A large relative translation can collapse distinct float positions. */
            const henka_vec3 a=henka_authoring_mesh_get_vertex(dest,
                vertices[authoring_vertex_slot(src,edge->vertices[0])])->position;
            const henka_vec3 b=henka_authoring_mesh_get_vertex(dest,
                vertices[authoring_vertex_slot(src,edge->vertices[1])])->position;
            if (a.x==b.x && a.y==b.y && a.z==b.z) return HENKA_ERROR_INVALID_ARGUMENT;
            r=henka_authoring_mesh_add_edge(dest,vertices[authoring_vertex_slot(src,edge->vertices[0])],
                vertices[authoring_vertex_slot(src,edge->vertices[1])],edge->hard,&id);
            if (r!=HENKA_SUCCESS) return r;
            r=henka_authoring_mesh_set_edge_seam(dest,id,edge->seam);
            if (r!=HENKA_SUCCESS) return r;
        }
        c->mappings[c->count++]=(henka_authoring_combine_mapping){part,HENKA_COMBINE_EDGE,edge->id,id};
    }
    for (size_t i=0;i<src->desc.max_faces;++i)
    {
        const henka_authoring_face* f=&src->faces[i];
        if (!f->active) continue;
        uint32_t id=f->id;
        if (part)
        {
            for (size_t k=0;k<f->corner_count;++k)
                loop[flip && k ? f->corner_count-k : k]=vertices[authoring_vertex_slot(src,f->vertices[k])];
            r=henka_authoring_mesh_add_face(dest,loop,f->corner_count,
                combine_region_id(ids,n,bindings,f->material_region),f->smooth,&id);
            if (r!=HENKA_SUCCESS) return r;
            for (size_t k=0;k<f->corner_count;++k)
            {
                r=henka_authoring_mesh_set_face_corner_uv(dest,id,flip && k ? f->corner_count-k : k,f->uvs[k]);
                if (r!=HENKA_SUCCESS) return r;
            }
            double normal[3];
            if (!henka_authoring_mesh_face_normal_area_internal(dest,
                    henka_authoring_mesh_get_face(dest,id),normal))
                return HENKA_ERROR_INVALID_ARGUMENT;
            henka_authoring_triangle_corners* triangles=NULL;
            r=henka_authoring_mesh_face_tessellation(dest,id,&triangles);
            henka_free(triangles);
            if (r!=HENKA_SUCCESS) return r;
        }
        c->mappings[c->count++]=(henka_authoring_combine_mapping){part,HENKA_COMBINE_FACE,f->id,id};
    }
    return HENKA_SUCCESS;
}

henka_result henka_authoring_mesh_combine_candidate(
    const henka_authoring_combine_part* parts,size_t count,henka_authoring_combination* out)
{
    if (!parts || count<2 || !out || out->mesh || out->mappings || out->count ||
        parts[0].default_material || count>SIZE_MAX/sizeof(*parts)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_authoring_mesh_desc d={0};
    size_t regions=0,maps=0,slots=0;
    for (size_t i=0;i<count;++i)
    {
        const henka_authoring_mesh* src=parts[i].mesh;
        if (!src || !henka_authoring_mesh_validate(src) || !combine_transform_valid(parts[i].world) ||
            (parts[i].default_material && !authoring_material_path_valid(parts[i].default_material)))
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (!henka_checked_size_add(d.max_vertices,src->active_vertices,&d.max_vertices) ||
            !henka_checked_size_add(d.max_edges,src->active_edges,&d.max_edges) ||
            !henka_checked_size_add(d.max_faces,src->active_faces,&d.max_faces) ||
            !henka_checked_size_add(regions,src->region_material_binding_count,&regions) ||
            !henka_checked_size_add(maps,src->material_slot_count,&maps)) return HENKA_ERROR_LIMIT;
        if (d.max_face_corners<src->desc.max_face_corners) d.max_face_corners=src->desc.max_face_corners;
        if (slots<src->desc.max_vertices) slots=src->desc.max_vertices;
    }
    if (!henka_checked_size_add(regions,d.max_vertices,&regions) ||
        !henka_checked_size_add(regions,d.max_faces,&regions) ||
        !henka_checked_size_add(maps,regions,&maps) ||
        !henka_checked_size_add(maps,d.max_vertices,&maps) ||
        !henka_checked_size_add(maps,d.max_edges,&maps) ||
        !henka_checked_size_add(maps,d.max_faces,&maps)) return HENKA_ERROR_LIMIT;
    const henka_authoring_mesh* active=parts[0].mesh;
    if (d.max_vertices<active->desc.max_vertices) d.max_vertices=active->desc.max_vertices;
    if (d.max_edges<active->desc.max_edges) d.max_edges=active->desc.max_edges;
    if (d.max_faces<active->desc.max_faces) d.max_faces=active->desc.max_faces;
    henka_authoring_combination c={0};
    henka_result r=authoring_clone_with_space(active,&d,&c.mesh);
    if (r!=HENKA_SUCCESS) return r;
    c.mappings=henka_calloc(maps,sizeof(*c.mappings));
    uint32_t* ids=henka_calloc(regions ? regions : 1,sizeof(*ids));
    uint32_t* vertices=henka_calloc(slots,sizeof(*vertices));
    uint32_t* loop=henka_calloc(d.max_face_corners,sizeof(*loop));
    if (!ids || !vertices || !loop || !c.mappings) r=HENKA_ERROR_OUT_OF_MEMORY;
    else
    {
        const size_t reserved=combine_regions(active,ids);
        size_t cursor=0;
        uint32_t next=0;
        for (size_t i=0;i<count && r==HENKA_SUCCESS;++i)
            r=combine_append(parts,i,&c,ids,reserved,&cursor,&next,vertices,loop);
        if (r==HENKA_SUCCESS && !henka_authoring_mesh_validate(c.mesh)) r=HENKA_ERROR_INVALID_STATE;
    }
    henka_free(loop);
    henka_free(vertices);
    henka_free(ids);
    if (r!=HENKA_SUCCESS) henka_authoring_combination_destroy(&c);
    else *out=c;
    return r;
}
