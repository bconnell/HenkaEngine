/* Play owns this projection and its immutable graph arrays. No new scene
 * identity, transform or clock authority is persisted. */
struct henka_play2d
{
    henka_scene_document2d* projection;
    henka_scene_document_player2d authored;
    henka_scene_sprite2d original_sprite;
    henka_entity entity;
    henka_camera2d_viewport viewport;
    henka_camera continuous_camera;
    henka_animation2d_graph graph;
    henka_animation2d_asset_storage graph_storage;
    henka_play2d_status status;
    henka_physics2d_box* triggers;
    size_t trigger_count,overlap_count,event_count;
    uint64_t *overlaps,*next_overlaps;
    henka_play2d_trigger_event *events,*next_events;
};

void henka_play2d_destroy(henka_play2d* p)
{
    if (!p) return;
    henka_scene_document2d_destroy(p->projection);
    henka_free(p->next_events);henka_free(p->events);
    henka_free(p->next_overlaps);henka_free(p->overlaps);henka_free(p->triggers);
    henka_free(p->graph_storage.transitions);
    henka_free(p->graph_storage.frames);
    henka_free(p->graph_storage.states);
    henka_free(p);
}

const henka_scene_document2d* henka_play2d_projection(const henka_play2d* p)
{
    return p?p->projection:NULL;
}

henka_result henka_play2d_get_status(const henka_play2d* p,henka_play2d_status* out)
{
    if (!p || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=p->status;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_resize(henka_play2d* p,henka_camera2d_viewport viewport)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_camera continuous,view;
    const henka_camera2d_profile profile=p->authored.camera_profile_enabled?p->authored.camera_profile:
        (henka_camera2d_profile){.follow={{1,1},0.1f,8}};
    henka_result r=henka_camera2d_apply_profile(&p->continuous_camera,viewport,&profile,false,
        (henka_vec2){0,0},(henka_vec2){0,0},0,&continuous,&view);
    if (r==HENKA_SUCCESS) r=henka_scene_document2d_set_view_camera(p->projection,&view,viewport);
    if (r==HENKA_SUCCESS) {p->viewport=viewport;p->continuous_camera=continuous;}
    return r;
}

const henka_play2d_trigger_event* henka_play2d_trigger_events(const henka_play2d* p,size_t* count)
{
    if (!count) return NULL;
    *count=p?p->event_count:0U;
    return p?p->events:NULL;
}

static int compare_trigger(const void* a,const void* b)
{
    const uint64_t x=((const henka_physics2d_box*)a)->id,y=((const henka_physics2d_box*)b)->id;
    return x<y?-1:x>y?1:0;
}

static henka_result play_prepare_triggers(henka_play2d* p)
{
    const henka_scene_document2d* scene=p->projection;
    for (size_t i=0U;i<scene->tile_box_count;++i)
        if (scene->tile_boxes[i].trigger) ++p->trigger_count;
    const size_t n=p->trigger_count;
    if (!n) return HENKA_SUCCESS;
    p->triggers=henka_calloc(n,sizeof(*p->triggers));
    p->overlaps=henka_calloc(n,sizeof(*p->overlaps));
    p->next_overlaps=henka_calloc(n,sizeof(*p->next_overlaps));
    p->events=henka_calloc(n,sizeof(*p->events));
    p->next_events=henka_calloc(n,sizeof(*p->next_events));
    if (!p->triggers || !p->overlaps || !p->next_overlaps || !p->events || !p->next_events)
        return HENKA_ERROR_OUT_OF_MEMORY;
    size_t at=0U;
    for (size_t i=0U;i<scene->tile_box_count;++i)
        if (scene->tile_boxes[i].trigger) p->triggers[at++]=scene->tile_boxes[i];
    qsort(p->triggers,n,sizeof(*p->triggers),compare_trigger);
    return HENKA_SUCCESS;
}

static henka_result play_trigger_candidate(henka_play2d* p,henka_vec2 position,size_t* overlap_count,size_t* event_count)
{
    *overlap_count=0U;*event_count=0U;
    if (!p->trigger_count) return HENKA_SUCCESS;
    henka_result r=henka_physics2d_overlap_box(p->triggers,p->trigger_count,position,
        p->authored.controller.half,p->authored.controller.mask,p->next_overlaps,p->trigger_count,overlap_count);
    if (r!=HENKA_SUCCESS) return r;
    size_t i=0U,j=0U;
    while (i<p->overlap_count || j<*overlap_count)
    {
        henka_play2d_trigger_event event;
        if (j==*overlap_count || (i<p->overlap_count && p->overlaps[i]<p->next_overlaps[j]))
            event=(henka_play2d_trigger_event){p->overlaps[i++],HENKA_PLAY2D_TRIGGER_END};
        else if (i==p->overlap_count || p->next_overlaps[j]<p->overlaps[i])
            event=(henka_play2d_trigger_event){p->next_overlaps[j++],HENKA_PLAY2D_TRIGGER_BEGIN};
        else
        {
            event=(henka_play2d_trigger_event){p->overlaps[i++],HENKA_PLAY2D_TRIGGER_STAY};
            ++j;
        }
        if (*event_count>=p->trigger_count) return HENKA_ERROR_INVALID_STATE;
        p->next_events[(*event_count)++]=event;
    }
    return HENKA_SUCCESS;
}

static henka_result play_region(const henka_play2d* p,uint64_t region,henka_scene_sprite2d* sprite)
{
    const henka_sprite2d_region* original=&p->original_sprite.region;
    const uint32_t columns=original->texture_width/original->width;
    const uint32_t rows=original->texture_height/original->height;
    if (!columns || !rows || !region || region>(uint64_t)columns*rows)
        return HENKA_ERROR_ASSET_SOURCE;
    const uint64_t index=region-1U;
    sprite->region=*original;
    sprite->region.x=(uint32_t)(index%columns)*original->width;
    sprite->region.y=(uint32_t)(index/columns)*original->height;
    return HENKA_SUCCESS;
}

static uint32_t play_flags(const henka_controller2d_state* state,const henka_physics2d_motion* motion,
    henka_controller2d_mode mode)
{
    uint32_t flags=0U;
    if (fabsf(state->velocity.x)>0.001f ||
        (mode==HENKA_CONTROLLER2D_TOP_DOWN && fabsf(state->velocity.y)>0.001f))
        flags|=HENKA_PLAY2D_MOVING;
    if (state->grounded) flags|=HENKA_PLAY2D_GROUNDED;
    if (state->facing_left) flags|=HENKA_PLAY2D_FACING_LEFT;
    if (mode==HENKA_CONTROLLER2D_PLATFORMER)
    {
        if (state->velocity.y>0.001f) flags|=HENKA_PLAY2D_RISING;
        if (state->velocity.y<-0.001f) flags|=HENKA_PLAY2D_FALLING;
    }
    if (motion->blocked_x || motion->blocked_y) flags|=HENKA_PLAY2D_BLOCKED;
    return flags;
}

static henka_result play_graph_load(henka_play2d* p,const char* root)
{
    if (!p->authored.animation_path[0]) return HENKA_SUCCESS;
    unsigned char* bytes=henka_malloc(HENKA_ANIMATION2D_ASSET_MAX_BYTES);
    if (!bytes) return HENKA_ERROR_OUT_OF_MEMORY;
    size_t size;
    henka_animation2d_asset_counts counts;
    henka_result r=henka_animation2d_asset_read_file(root,p->authored.animation_path,
        bytes,HENKA_ANIMATION2D_ASSET_MAX_BYTES,&size,&counts);
    if (r==HENKA_SUCCESS)
    {
        p->graph_storage.capacity=counts;
        p->graph_storage.states=henka_calloc(counts.states,sizeof(*p->graph_storage.states));
        p->graph_storage.frames=henka_calloc(counts.frames,sizeof(*p->graph_storage.frames));
        if (counts.transitions) p->graph_storage.transitions=henka_calloc(counts.transitions,sizeof(*p->graph_storage.transitions));
        if (!p->graph_storage.states || !p->graph_storage.frames ||
            (counts.transitions && !p->graph_storage.transitions)) r=HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (r==HENKA_SUCCESS) r=henka_animation2d_asset_decode(bytes,size,&p->graph_storage,&p->graph);
    henka_free(bytes);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0U;i<counts.frames;++i)
    {
        henka_scene_sprite2d sprite=p->original_sprite;
        r=play_region(p,p->graph_storage.frames[i].region_id,&sprite);
        if (r!=HENKA_SUCCESS) return r;
    }
    henka_sprite2d_sample sample;
    r=henka_animation2d_start(&p->graph,p->authored.initial_state,&p->status.animation,&sample);
    if (r!=HENKA_SUCCESS) return r;
    p->status.animation_step=(henka_animation2d_step_result){
        p->status.animation.state_id,p->status.animation.state_id,false,sample,sample};
    henka_scene_sprite2d sprite=p->original_sprite;
    r=play_region(p,sample.region_id,&sprite);
    if (r==HENKA_SUCCESS)
        r=henka_scene_set_entity_sprite2d(p->projection->scene,p->entity,&sprite);
    return r;
}

/* Validate event sources only in Play: the independent inspection preview
 * can sample the authored effect without requiring a player or event. */
static henka_result play_prepare_emitter_bindings(henka_play2d* p)
{
    for (size_t i=0;i<p->projection->emitter_count;++i)
    {
        const document2d_emitter* emitter=&p->projection->emitters[i];
        if (emitter->activation==HENKA_PARTICLE2D_AUTOSTART) continue;
        bool found=false;
        if (emitter->activation==HENKA_PARTICLE2D_TRIGGER_BEGIN)
        {
            for (size_t j=0;j<p->trigger_count;++j)
            {
                henka_scene_document_id owner;
                int32_t x,y;
                if (henka_scene_document2d_tile_cell(p->projection,p->triggers[j].id,&owner,&x,&y)!=HENKA_SUCCESS)
                    return HENKA_ERROR_INVALID_STATE;
                if (!emitter->event_id || owner==emitter->event_id) {found=true;break;}
            }
        }
        else if (emitter->activation==HENKA_PARTICLE2D_GRAPH_ENTRY)
        {
            for (size_t j=0;j<p->graph.transition_count;++j)
                if (!emitter->event_id || p->graph.transitions[j].to_id==emitter->event_id) {found=true;break;}
        }
        if (!found) return HENKA_ERROR_INVALID_STATE;
    }
    p->projection->particle_play_mode=true;
    return HENKA_SUCCESS;
}

static henka_result play_particle_candidate(const henka_play2d* p,uint64_t tick,size_t event_count,
    const henka_animation2d_step_result* graph,bool active[HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS],
    uint64_t epochs[HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS])
{
    for (size_t i=0;i<p->projection->emitter_count;++i)
    {
        const document2d_emitter* emitter=&p->projection->emitters[i];
        active[i]=emitter->active;epochs[i]=emitter->epoch;
        bool fire=false;
        if (emitter->activation==HENKA_PARTICLE2D_TRIGGER_BEGIN)
        {
            for (size_t j=0;j<event_count;++j)
            {
                if (p->next_events[j].kind!=HENKA_PLAY2D_TRIGGER_BEGIN) continue;
                henka_scene_document_id owner;
                int32_t x,y;
                if (henka_scene_document2d_tile_cell(p->projection,p->next_events[j].cell_id,&owner,&x,&y)!=HENKA_SUCCESS)
                    return HENKA_ERROR_INVALID_STATE;
                if (!emitter->event_id || owner==emitter->event_id) {fire=true;break;}
            }
        }
        else if (emitter->activation==HENKA_PARTICLE2D_GRAPH_ENTRY)
            fire=graph->transitioned && (!emitter->event_id || graph->current_id==emitter->event_id);
        if (fire) {active[i]=true;epochs[i]=tick-1U;}
        const uint64_t age=emitter->activation==HENKA_PARTICLE2D_AUTOSTART?tick:
            active[i]?tick-epochs[i]:0U;
        henka_sprite2d_item source;
        henka_result r=document2d_source_item(p->projection,&p->projection->entries[emitter->entry],&source);
        size_t n=0;
        if (r==HENKA_SUCCESS) r=henka_particle2d_sample(&emitter->config,&source,age,NULL,0,&n);
        if (r!=HENKA_SUCCESS) return r;
        if (n>emitter->maximum) return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_play2d_create(const henka_scene_document* document,
    henka_asset_manager* assets,const char* root,henka_camera2d_viewport viewport,henka_play2d** out)
{
    if (!document || !assets || !root || !*root || !out || *out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_document_validate(document);
    if (r!=HENKA_SUCCESS) return r;
    const size_t count=henka_scene_document_get_object_count(document);
    henka_scene_document_object player={0};
    for (size_t i=0U;i<count;++i)
    {
        henka_scene_document_object object;
        r=henka_scene_document_get_object_at(document,i,&object);
        if (r!=HENKA_SUCCESS) return r;
        if (!object.player2d.enabled) continue;
        if (player.player2d.enabled) return HENKA_ERROR_INVALID_STATE;
        player=object;
    }
    if (!player.player2d.enabled) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<count;++i)
    {
        henka_scene_document_object object;
        r=henka_scene_document_get_object_at(document,i,&object);
        if (r!=HENKA_SUCCESS) return r;
        if (object.parent_id==player.id) return HENKA_ERROR_INVALID_STATE;
    }
    henka_play2d* p=henka_calloc(1U,sizeof(*p));
    if (!p) return HENKA_ERROR_OUT_OF_MEMORY;
    p->authored=player.player2d;p->viewport=viewport;p->status.player=player.id;
    r=henka_scene_document2d_create_with_root(document,assets,root,viewport,&p->projection);
    if (r==HENKA_SUCCESS) r=henka_scene_document2d_entity(p->projection,player.id,&p->entity);
    if (r==HENKA_SUCCESS) r=henka_scene_get_entity_sprite2d(p->projection->scene,p->entity,&p->original_sprite);
    if (r==HENKA_SUCCESS)
    {
        const henka_controller2d_config* c=&p->authored.controller;
        r=henka_physics2d_move_box(p->projection->tile_boxes,p->projection->tile_box_count,
            (henka_vec2){player.transform.position.x,player.transform.position.y},c->half,(henka_vec2){0,0},
            c->mask,false,&p->status.motion);
        p->status.controller.grounded=c->mode==HENKA_CONTROLLER2D_PLATFORMER && p->status.motion.grounded;
        p->status.animation_flags=play_flags(&p->status.controller,&p->status.motion,c->mode);
    }
    if (r==HENKA_SUCCESS) r=henka_scene_get_camera(p->projection->scene,&p->continuous_camera);
    if (r==HENKA_SUCCESS) r=henka_play2d_resize(p,viewport);
    if (r==HENKA_SUCCESS) r=play_prepare_triggers(p);
    if (r==HENKA_SUCCESS) r=play_graph_load(p,root);
    if (r==HENKA_SUCCESS) r=play_prepare_emitter_bindings(p);
    if (r!=HENKA_SUCCESS) {henka_play2d_destroy(p);return r;}
    *out=p;return HENKA_SUCCESS;
}

henka_result henka_play2d_step(henka_play2d* p,henka_controller2d_input input)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick==UINT64_MAX) return HENKA_ERROR_LIMIT;
    henka_scene* scene=p->projection->scene;
    henka_play2d_status next=p->status;
    henka_transform transform;
    henka_result r=henka_scene_get_entity_local_transform(scene,p->entity,&transform);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene2d_transform planar;
    r=henka_scene2d_transform_decode(&transform,&planar);
    if (r!=HENKA_SUCCESS) return r;
    const float dt=1.0f/(float)HENKA_PLAY2D_HZ;
    r=henka_controller2d_step(&p->authored.controller,p->projection->tile_boxes,
        p->projection->tile_box_count,input,dt,&planar.position,&next.controller,&next.motion);
    if (r!=HENKA_SUCCESS) return r;
    transform.position.x=planar.position.x;transform.position.y=planar.position.y;
    next.animation_flags=play_flags(&next.controller,&next.motion,p->authored.controller.mode);
    henka_scene_sprite2d sprite;
    r=henka_scene_get_entity_sprite2d(scene,p->entity,&sprite);
    if (r!=HENKA_SUCCESS) return r;
    if (p->graph.state_count)
    {
        next.animation_event=(henka_sprite2d_event){0};
        r=henka_animation2d_step(&p->graph,&p->status.animation,next.animation_flags,1U,&next.animation_event,1U,
            &next.animation_event_count,&next.animation,&next.animation_step);
        if (r==HENKA_SUCCESS) r=play_region(p,next.animation_step.sample.region_id,&sprite);
        if (r!=HENKA_SUCCESS) return r;
    }
    sprite.region.flip_x=p->original_sprite.region.flip_x!=next.controller.facing_left;
    henka_camera camera,continuous=p->continuous_camera;
    const henka_camera* follow=NULL;
    if (p->authored.follow_camera || p->authored.camera_profile_enabled)
    {
        const henka_camera2d_profile profile=p->authored.camera_profile_enabled?p->authored.camera_profile:
            (henka_camera2d_profile){.follow={{1,1},0.1f,8}};
        r=henka_camera2d_apply_profile(&p->continuous_camera,p->viewport,&profile,p->authored.follow_camera,
            planar.position,next.controller.velocity,dt,&continuous,&camera);
        if (r!=HENKA_SUCCESS) return r;
        if (p->projection->has_parallax)
        {
            size_t extra;
            r=document2d_preflight_presentation(p->projection,&camera,&extra);
            if (r!=HENKA_SUCCESS) return r;
        }
        follow=&camera;
    }
    size_t overlaps,events;
    r=play_trigger_candidate(p,planar.position,&overlaps,&events);
    if (r!=HENKA_SUCCESS) return r;
    bool active[HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS];
    uint64_t epochs[HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS];
    r=play_particle_candidate(p,next.tick+1U,events,&next.animation_step,active,epochs);
    if (r!=HENKA_SUCCESS) return r;
    r=henka_scene_apply_player2d_frame(scene,p->entity,&transform,&sprite,follow);
    if (r!=HENKA_SUCCESS) return r;
    uint64_t* old_overlaps=p->overlaps;
    p->overlaps=p->next_overlaps;p->next_overlaps=old_overlaps;p->overlap_count=overlaps;
    henka_play2d_trigger_event* old_events=p->events;
    p->events=p->next_events;p->next_events=old_events;p->event_count=events;
    ++next.tick;
    for (size_t i=0;i<p->projection->emitter_count;++i)
    {
        p->projection->emitters[i].active=active[i];p->projection->emitters[i].epoch=epochs[i];
    }
    p->projection->particle_tick=next.tick;
    p->continuous_camera=continuous;
    p->status=next;
    return HENKA_SUCCESS;
}
