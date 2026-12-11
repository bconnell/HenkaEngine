/* One projection-owned, immutable decoded HAG2 asset per path. Player
 * and passive actors share the same resource and region validation. */
static void document2d_graph_release(document2d_graph_asset* a)
{
    henka_free(a->storage.transitions);henka_free(a->storage.frames);henka_free(a->storage.states);
    *a=(document2d_graph_asset){0};
}

static henka_result document2d_graph_resolve(henka_scene_document2d* p,const char* root,const char* path,
    const document2d_graph_asset** out)
{
    if (!p || !root || !*root || !path || !*path || !out || strlen(path)>=HENKA_SCENE_DOCUMENT_MAX_PATH_BYTES)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<p->graph_count;++i)
        if (strcmp(p->graphs[i].path,path)==0) {*out=&p->graphs[i];return HENKA_SUCCESS;}
    if (p->graph_count>=p->graph_capacity) return HENKA_ERROR_LIMIT;
    unsigned char* bytes=henka_malloc(HENKA_ANIMATION2D_ASSET_MAX_BYTES);
    if (!bytes) return HENKA_ERROR_OUT_OF_MEMORY;
    document2d_graph_asset a={0};
    size_t size;
    henka_animation2d_asset_counts counts;
    henka_result r=henka_animation2d_asset_read_file(root,path,bytes,HENKA_ANIMATION2D_ASSET_MAX_BYTES,&size,&counts);
    if (r==HENKA_SUCCESS && (counts.frames>HENKA_SCENE_DOCUMENT2D_MAX_GRAPH_FRAMES-p->graph_frames ||
        counts.transitions>HENKA_SCENE_DOCUMENT2D_MAX_GRAPH_TRANSITIONS-p->graph_transitions)) r=HENKA_ERROR_LIMIT;
    if (r==HENKA_SUCCESS)
    {
        a.storage.capacity=counts;
        a.storage.states=henka_calloc(counts.states,sizeof(*a.storage.states));
        a.storage.frames=henka_calloc(counts.frames,sizeof(*a.storage.frames));
        if (counts.transitions) a.storage.transitions=henka_calloc(counts.transitions,sizeof(*a.storage.transitions));
        if (!a.storage.states || !a.storage.frames || (counts.transitions && !a.storage.transitions))
            r=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (r==HENKA_SUCCESS) r=henka_animation2d_asset_decode(bytes,size,&a.storage,&a.graph);
    henka_free(bytes);
    if (r!=HENKA_SUCCESS) {document2d_graph_release(&a);return r;}
    memcpy(a.path,path,strlen(path)+1U);
    p->graph_frames+=counts.frames;p->graph_transitions+=counts.transitions;
    p->graphs[p->graph_count]=a;
    *out=&p->graphs[p->graph_count++];
    return HENKA_SUCCESS;
}

static henka_result document2d_graph_region(const henka_scene_sprite2d* original,uint64_t region,henka_scene_sprite2d* sprite)
{
    const henka_sprite2d_region* r=&original->region;
    if (!r->width || !r->height) return HENKA_ERROR_ASSET_SOURCE;
    const uint32_t columns=r->texture_width/r->width,rows=r->texture_height/r->height;
    if (!columns || !rows || !region || region>(uint64_t)columns*rows) return HENKA_ERROR_ASSET_SOURCE;
    const uint64_t index=region-1U;
    sprite->region=*r;
    sprite->region.x=(uint32_t)(index%columns)*r->width;
    sprite->region.y=(uint32_t)(index/columns)*r->height;
    return HENKA_SUCCESS;
}

static henka_result document2d_graph_start(const document2d_graph_asset* asset,const henka_scene_sprite2d* original,
    uint64_t initial,henka_animation2d_state* state,henka_animation2d_step_result* step,henka_scene_sprite2d* sprite)
{
    for (size_t i=0;i<asset->storage.capacity.frames;++i)
    {
        henka_scene_sprite2d candidate=*original;
        henka_result r=document2d_graph_region(original,asset->storage.frames[i].region_id,&candidate);
        if (r!=HENKA_SUCCESS) return r;
    }
    henka_animation2d_state next;
    henka_sprite2d_sample sample;
    henka_result r=henka_animation2d_start(&asset->graph,initial,&next,&sample);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene_sprite2d candidate=*original;
    r=document2d_graph_region(original,sample.region_id,&candidate);
    if (r!=HENKA_SUCCESS) return r;
    *state=next;*step=(henka_animation2d_step_result){next.state_id,next.state_id,false,sample,sample};
    *sprite=candidate;return HENKA_SUCCESS;
}

static henka_result document2d_actor_create(henka_scene_document2d* p,const henka_scene_document_object* o,
    henka_entity entity,const char* root)
{
    if (p->actor_count>=HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES) return HENKA_ERROR_LIMIT;
    document2d_actor a={0};
    a.id=o->id;a.entity=entity;a.initial_state=o->animation2d_initial_state;a.flags=o->animation2d_flags;
    a.status.object=o->id;
    henka_result r=henka_scene_get_entity_sprite2d(p->scene,entity,&a.original);
    if (r==HENKA_SUCCESS) r=document2d_graph_resolve(p,root,o->animation2d_path,&a.asset);
    henka_scene_sprite2d sprite;
    if (r==HENKA_SUCCESS) r=document2d_graph_start(a.asset,&a.original,a.initial_state,&a.status.animation,&a.status.step,&sprite);
    if (r==HENKA_SUCCESS) r=henka_scene_set_entity_sprite2d(p->scene,entity,&sprite);
    if (r!=HENKA_SUCCESS) return r;
    p->actors[p->actor_count++]=a;return HENKA_SUCCESS;
}

size_t henka_scene_document2d_animation_count(const henka_scene_document2d* p)
{
    return p?p->actor_count:0U;
}

size_t henka_scene_document2d_graph_count(const henka_scene_document2d* p)
{
    return p?p->graph_count:0U;
}

henka_result henka_scene_document2d_animation_status(const henka_scene_document2d* p,
    henka_scene_document_id object,henka_document2d_animation_status* out)
{
    if (!p || !out || !object) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<p->actor_count;++i)
        if (p->actors[i].id==object) {*out=p->actors[i].status;return HENKA_SUCCESS;}
    return HENKA_ERROR_INVALID_ARGUMENT;
}
