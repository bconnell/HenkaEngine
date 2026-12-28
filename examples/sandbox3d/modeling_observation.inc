/* Diagnostics only. The observer never queues input or invokes an edit.
 * Geometry comes from controls actually submitted in the current frame. */
static void sandbox3d_observe_rect(sandbox3d_state* state,const char* id,
    henka_ui_rect rect,bool clicked)
{
    if (!state->observe_modeling) return;
    printf("MODEL_RECT %llu %s %.3f %.3f %.3f %.3f %d\n",
        (unsigned long long)henka_engine_get_frame_index(state->engine),id,
        rect.x,rect.y,rect.width,rect.height,clicked?1:0);
}

static bool sandbox3d_model_button(sandbox3d_state* state,const char* id,
    henka_ui_rect rect,const char* label)
{
    const bool clicked=henka_ui_button(state->ui,id,rect,label);
    sandbox3d_observe_rect(state,id,rect,clicked);
    return clicked;
}

/* Regression fingerprints over explicit fields only. Keep positions separate
 * from topology and corner data so sculpt checks can distinguish the two. */
static uint64_t sandbox3d_observe_bytes(uint64_t h,const void* data,size_t size)
{
    const unsigned char* bytes=data;
    for (size_t i=0;i<size;++i) h=(h^bytes[i])*UINT64_C(1099511628211);
    return h;
}

static void sandbox3d_observe_mesh(const henka_authoring_mesh* mesh)
{
    const henka_authoring_mesh_desc d=henka_authoring_mesh_get_desc(mesh);
    const henka_authoring_mesh_counts c=henka_authoring_mesh_get_counts(mesh);
    uint64_t pos=1,attr=1;
    size_t triangles=0;
    for (size_t i=0;i<d.max_vertices;++i)
    {
        henka_authoring_vertex_id id;
        if (henka_authoring_mesh_get_vertex_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_vertex* v=henka_authoring_mesh_get_vertex(mesh,id);
        const float p[]={v->position.x,v->position.y,v->position.z};
        pos=sandbox3d_observe_bytes(pos,p,sizeof(p));
        attr=sandbox3d_observe_bytes(attr,&id,sizeof(id));
    }
    for (size_t i=0;i<d.max_faces;++i)
    {
        henka_authoring_face_id id;
        if (henka_authoring_mesh_get_face_id_at(mesh,i,&id)!=HENKA_SUCCESS) continue;
        const henka_authoring_face* f=henka_authoring_mesh_get_face(mesh,id);
        triangles+=f->corner_count-2U;
        attr=sandbox3d_observe_bytes(attr,&f->material_region,sizeof(f->material_region));
        attr=sandbox3d_observe_bytes(attr,&f->corner_count,sizeof(f->corner_count));
        for (size_t j=0;j<f->corner_count;++j)
        {
            const henka_authoring_edge* e=henka_authoring_mesh_get_edge(mesh,f->edges[j]);
            const float uv[]={f->uvs[j].x,f->uvs[j].y};
            const unsigned flags=(e->hard?1U:0U)|(e->seam?2U:0U)|(f->smooth?4U:0U);
            attr=sandbox3d_observe_bytes(attr,&f->vertices[j],sizeof(f->vertices[j]));
            attr=sandbox3d_observe_bytes(attr,uv,sizeof(uv));
            attr=sandbox3d_observe_bytes(attr,&flags,sizeof(flags));
        }
    }
    printf(" %zu,%zu,%zu,%zu,%llx,%llx",c.vertices,c.edges,c.faces,triangles,
        (unsigned long long)pos,(unsigned long long)attr);
}

static void sandbox3d_observe_modeling(sandbox3d_state* state)
{
    sandbox3d_authoring_object* obj=state->authoring_object;
    if (!state->observe_modeling || !obj) return;
    sandbox3d_tile composite;
    sandbox3d_paint_composite(sandbox3d_authoring_paint(obj),NULL,&composite);
    const sandbox3d_tile* image=&composite;
    henka_transform world;
    if (henka_scene_get_entity_world_transform(state->scene,
            sandbox3d_authoring_object_get_entity(obj), &world) != HENKA_SUCCESS) return;
    const float world_components[]={world.position.x,world.position.y,world.position.z,
        world.rotation.x,world.rotation.y,world.rotation.z,world.rotation.w,
        world.scale.x,world.scale.y,world.scale.z};
    printf("MODEL_FRAME %llu %llu %llu %d %zu %zu %d %llx",
        (unsigned long long)henka_engine_get_frame_index(state->engine),
        (unsigned long long)sandbox3d_authoring_object_get_entity(obj),
        (unsigned long long)sandbox3d_authoring_object_get_geometry_revision(obj),
        sandbox3d_authoring_object_has_preview(obj)?1:0,
        sandbox3d_authoring_object_get_selected_component_count(obj),
        state->native_modifier_count,(int)state->native_modifier_type,
        (unsigned long long)sandbox3d_observe_bytes(1,image->pixel,sizeof(image->pixel)));
    sandbox3d_observe_mesh(sandbox3d_authoring_object_get_mesh(obj));
    sandbox3d_observe_mesh(sandbox3d_authoring_object_get_display_mesh(obj));
    const henka_entity entity=sandbox3d_authoring_object_get_entity(obj);
    const bool owned=state->native_authoring_material_asset && state->native_authoring_material_entity==entity;
    henka_material effective={0};
    const void* pixels=NULL;
    size_t bytes=0;
    /* Read the effective scene material independently of the editable tile. */
    printf(" %d ",owned?1:0);
    if (owned && henka_scene_get_entity_material(state->scene,entity,&effective)==HENKA_SUCCESS &&
        effective.use_texture && effective.base_color_texture &&
        henka_assets_get_runtime_texture_recipe(henka_engine_get_asset_manager(state->engine),
            effective.base_color_texture,&pixels,&bytes)==HENKA_SUCCESS &&
        pixels && bytes==sizeof(sandbox3d_tile) && sandbox3d_tile_valid(pixels))
        printf("%llx",(unsigned long long)sandbox3d_observe_bytes(1,pixels,bytes));
    else printf("none");
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(obj);
    const henka_skeletal_clip* clip=sandbox3d_authoring_object_get_clip(obj);
    size_t coverage=0;
    for (size_t y=0;y<SANDBOX3D_TILE;++y)
        for (size_t x=0;x<SANDBOX3D_TILE;++x)
            if (image->pixel[y][x]) ++coverage;
    const sandbox3d_paint* paint=sandbox3d_authoring_paint(obj);
    printf(" %zu %d %zu %zu %zu %zu %zu %zu %llx\n",rig?(size_t)rig->count:0U,
        sandbox3d_authoring_object_skin_binding_is_current(obj)?1:0,
        sandbox3d_authoring_object_get_clip_slot(obj),
        sandbox3d_authoring_object_get_clip_slot_count(obj),
        clip?henka_skeletal_clip_get_key_count(clip):0U,coverage,paint->extra+1,paint->active,
        (unsigned long long)sandbox3d_observe_bytes(1,world_components,sizeof(world_components)));
    fflush(stdout);
}
