/* Play owns this projection and its immutable graph arrays. No new scene
 * identity, transform or clock authority is persisted. */
typedef struct document2d_play_world
{
    henka_world2d_config config;
    henka_world2d committed,candidate,scratch;
    size_t authored_count;
    henka_entity entities[HENKA_WORLD2D_MAX_BODIES];
    bool proxy[HENKA_WORLD2D_MAX_BODIES];
    size_t proxy_slots[HENKA_PLAY2D_MAX_CONTROLLERS+1U];
    bool coupled;
} document2d_play_world;

typedef struct document2d_controller_triggers
{
    uint64_t *overlaps,*next_overlaps;
    henka_play2d_trigger_event *events,*next_events;
    size_t overlap_count,event_count,next_overlap_count,next_event_count;
} document2d_controller_triggers;

typedef struct document2d_play_controller
{
    henka_entity entity;
    henka_controller2d_config config;
    henka_play2d_controller_status status;
    bool original_flip;
    henka_play2d_nav_grid nav_grid;
    uint16_t nav_path[HENKA_PLAY2D_NAV_MAX_CELLS];
    document2d_controller_triggers triggers;
} document2d_play_controller;

typedef struct document2d_play_audio_cue
{
    henka_play2d_audio_cue cue;
    henka_entity emitter;
    henka_audio_voice_id voice;
} document2d_play_audio_cue;

typedef enum document2d_attachment_kind
{
    DOCUMENT2D_ATTACH_PARTICLE,DOCUMENT2D_ATTACH_POINT,DOCUMENT2D_ATTACH_OCCLUDER
} document2d_attachment_kind;
typedef struct document2d_attachment
{
    henka_entity entity,target;
    henka_vec2 offset,half;
    document2d_attachment_kind kind;
    size_t index;
} document2d_attachment;

struct henka_play2d
{
    henka_scene_document2d* projection;
    henka_scene_document_player2d authored;
    henka_scene_sprite2d original_sprite;
    henka_entity entity;
    henka_camera2d_viewport viewport;
    henka_camera continuous_camera;
    henka_camera2d_effect camera_effect,committed_camera_effect;
    uint64_t camera_effect_start,committed_camera_effect_start;
    bool camera_effect_pending,camera_effect_visible;
    henka_animation2d_graph graph;
    henka_play2d_status status;
    henka_physics2d_box* triggers;
    size_t trigger_count,overlap_count,event_count;
    uint64_t *overlaps,*next_overlaps;
    henka_play2d_trigger_event *events,*next_events;
    document2d_play_world* world;
    document2d_play_controller* controllers;
    size_t controller_count;
    henka_script_behavior_runtime* behaviors;
    henka_scene_behavior_runtime* owned_behaviors;
    bool owned_behavior_attempted,owned_behavior_started;
    henka_audio_system* audio;
    document2d_play_audio_cue* cues;
    size_t cue_count;
    bool dispatching;
    henka_play2d_gameplay_report gameplay;
    document2d_attachment attachments[HENKA_PLAY2D_MAX_ATTACHMENTS];
    size_t attachment_count;
};

static void play_controller_triggers_release(document2d_controller_triggers* t)
{
    henka_free(t->overlaps);henka_free(t->next_overlaps);
    henka_free(t->events);henka_free(t->next_events);
    *t=(document2d_controller_triggers){0};
}

void henka_play2d_destroy(henka_play2d* p)
{
    if (!p || p->dispatching) return;
    if (p->owned_behaviors)
    {
        p->dispatching=true;
        if (p->owned_behavior_attempted)
        {
            henka_script_behavior_batch_report batch={0};
            (void)henka_scene_behavior_runtime_dispatch(p->owned_behaviors,
                HENKA_SCRIPT_LIFECYCLE_DESTROY,0.0f,p->status.tick,&batch);
            (void)henka_scene_behavior_runtime_dispatch(p->owned_behaviors,
                HENKA_SCRIPT_LIFECYCLE_STOP,0.0f,p->status.tick,&batch);
        }
        henka_scene_behavior_runtime_destroy(p->owned_behaviors);
        p->owned_behaviors=NULL;p->dispatching=false;
    }
    for (size_t i=0;i<p->cue_count;++i)
        if (henka_audio_voice_is_valid(p->audio,p->cues[i].voice))
            (void)henka_audio_voice_stop(p->audio,p->cues[i].voice);
    henka_free(p->cues);
    henka_scene_document2d_destroy(p->projection);
    for (size_t i=0;i<p->controller_count;++i)
        play_controller_triggers_release(&p->controllers[i].triggers);
    henka_free(p->controllers);
    henka_free(p->world);
    henka_free(p->next_events);henka_free(p->events);
    henka_free(p->next_overlaps);henka_free(p->overlaps);henka_free(p->triggers);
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

henka_result henka_play2d_camera_effect(henka_play2d* p,const henka_camera2d_effect* effect)
{
    if (!p || henka_camera2d_effect_validate(effect)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->dispatching || p->status.tick==UINT64_MAX) return HENKA_ERROR_INVALID_STATE;
    if (p->authored.camera_profile_enabled && p->authored.camera_profile.pixel_aligned &&
        effect->zoom_delta!=0) return HENKA_ERROR_INVALID_ARGUMENT;
    p->camera_effect=*effect;p->camera_effect_start=p->status.tick+1U;
    p->camera_effect_pending=true;return HENKA_SUCCESS;
}

henka_result henka_play2d_cancel_camera_effect(henka_play2d* p)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->dispatching) return HENKA_ERROR_INVALID_STATE;
    p->camera_effect_pending=false;return HENKA_SUCCESS;
}

henka_result henka_play2d_resize(henka_play2d* p,henka_camera2d_viewport viewport)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->dispatching) return HENKA_ERROR_INVALID_STATE;
    henka_camera continuous,view;
    const henka_camera2d_profile profile=p->authored.camera_profile_enabled?p->authored.camera_profile:
        (henka_camera2d_profile){.follow={{1,1},0.1f,8}};
    henka_result r=henka_camera2d_apply_profile(&p->continuous_camera,viewport,&profile,false,
        (henka_vec2){0,0},(henka_vec2){0,0},0,&continuous,&view);
    if (r==HENKA_SUCCESS && p->camera_effect_visible)
        r=henka_camera2d_effect_sample(&continuous,viewport,&profile,&p->committed_camera_effect,
            p->status.tick-p->committed_camera_effect_start,&view);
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

static henka_result play_trigger_diff(const henka_play2d* p,henka_vec2 position,
    const henka_controller2d_config* config,const uint64_t* prior,size_t prior_count,
    uint64_t* overlaps,size_t* overlap_count,henka_play2d_trigger_event* events,size_t* event_count)
{
    *overlap_count=0U;*event_count=0U;
    if (!p->trigger_count) return HENKA_SUCCESS;
    henka_result r=henka_physics2d_overlap_box(p->triggers,p->trigger_count,position,
        config->half,config->mask,overlaps,p->trigger_count,overlap_count);
    if (r!=HENKA_SUCCESS) return r;
    size_t i=0U,j=0U;
    while (i<prior_count || j<*overlap_count)
    {
        henka_play2d_trigger_event event;
        if (j==*overlap_count || (i<prior_count && prior[i]<overlaps[j]))
            event=(henka_play2d_trigger_event){prior[i++],HENKA_PLAY2D_TRIGGER_END};
        else if (i==prior_count || overlaps[j]<prior[i])
            event=(henka_play2d_trigger_event){overlaps[j++],HENKA_PLAY2D_TRIGGER_BEGIN};
        else
        {
            event=(henka_play2d_trigger_event){prior[i++],HENKA_PLAY2D_TRIGGER_STAY};
            ++j;
        }
        if (*event_count>=p->trigger_count) return HENKA_ERROR_INVALID_STATE;
        events[(*event_count)++]=event;
    }
    return HENKA_SUCCESS;
}

static henka_result play_trigger_candidate(henka_play2d* p,henka_vec2 position,size_t* overlap_count,size_t* event_count)
{
    return play_trigger_diff(p,position,&p->authored.controller,p->overlaps,p->overlap_count,
        p->next_overlaps,overlap_count,p->next_events,event_count);
}

static henka_result play_controller_trigger_candidates(henka_play2d* p,const henka_play2d_controller_status* statuses)
{
    for (size_t i=0;i<p->controller_count;++i)
    {
        document2d_play_controller* actor=&p->controllers[i];
        document2d_controller_triggers* t=&actor->triggers;
        const henka_result r=play_trigger_diff(p,statuses[i].motion.position,&actor->config,
            t->overlaps,t->overlap_count,t->next_overlaps,&t->next_overlap_count,
            t->next_events,&t->next_event_count);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static void play_publish_controller_triggers(document2d_controller_triggers* t)
{
    uint64_t* old=t->overlaps;t->overlaps=t->next_overlaps;t->next_overlaps=old;
    henka_play2d_trigger_event* events=t->events;t->events=t->next_events;t->next_events=events;
    t->overlap_count=t->next_overlap_count;t->event_count=t->next_event_count;
}

static henka_result play_region(const henka_play2d* p,uint64_t region,henka_scene_sprite2d* sprite)
{
    return document2d_graph_region(&p->original_sprite,region,sprite);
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
    const document2d_graph_asset* asset=NULL;
    henka_result r=document2d_graph_resolve(p->projection,root,p->authored.animation_path,&asset);
    henka_scene_sprite2d sprite;
    if (r==HENKA_SUCCESS) r=document2d_graph_start(asset,&p->original_sprite,p->authored.initial_state,
        &p->status.animation,&p->status.animation_step,&sprite);
    if (r==HENKA_SUCCESS) r=henka_scene_set_entity_sprite2d(p->projection->scene,p->entity,&sprite);
    if (r==HENKA_SUCCESS) p->graph=asset->graph;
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
    uint64_t epochs[HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS],
    const henka_scene_frame2d_pose_update* poses,size_t pose_count,
    henka_particle2d_birth_origin* births)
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
        if (r==HENKA_SUCCESS)
            for (size_t j=0;j<pose_count;++j)
                if (poses[j].entity==p->projection->entries[emitter->entry].entity)
                {source.world=poses[j].transform;break;}
        size_t n=0;
        births[i]=(henka_particle2d_birth_origin){0};
        if (r==HENKA_SUCCESS && emitter->history)
        {
            const henka_particle2d_config* config=&emitter->config;
            henka_particle2d_birth_origin candidate[HENKA_PARTICLE2D_MAX_LIVE];
            memcpy(candidate,emitter->history,emitter->history_capacity*sizeof(*candidate));
            if (age>config->delay_ticks)
            {
                const uint64_t elapsed=age-config->delay_ticks-1U;
                if (elapsed%config->interval_ticks==0 &&
                    (!config->duration_ticks || elapsed<config->duration_ticks))
                {
                    const uint64_t group=elapsed/config->interval_ticks;
                    births[i]=(henka_particle2d_birth_origin){group,
                        {source.world.position.x,source.world.position.y},true};
                    candidate[group%emitter->history_capacity]=births[i];
                }
            }
            r=henka_particle2d_sample_history(config,&source,age,candidate,emitter->history_capacity,NULL,0,&n);
        }
        else if (r==HENKA_SUCCESS) r=henka_particle2d_sample(&emitter->config,&source,age,NULL,0,&n);
        if (r!=HENKA_SUCCESS) return r;
        if (n>emitter->maximum) return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}

static henka_result play_authoring_leaf(const henka_scene_document* document,
    const henka_scene_document_object* o,bool unit_scale)
{
    henka_scene2d_transform pose;
    if (!supported(o,true) || !o->sprite2d.enabled || o->parallax2d_enabled || o->particle2d_enabled ||
        o->parent_id!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        henka_scene2d_transform_decode(&o->transform,&pose)!=HENKA_SUCCESS ||
        (unit_scale && (pose.scale.x!=1 || pose.scale.y!=1))) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<henka_scene_document_get_object_count(document);++i)
    {
        henka_scene_document_object child;
        henka_result r=henka_scene_document_get_object_at(document,i,&child);
        if (r!=HENKA_SUCCESS) return r;
        if (child.parent_id==o->id) return HENKA_ERROR_INVALID_STATE;
    }
    return HENKA_SUCCESS;
}

henka_result henka_scene_document2d_prepare_initial_physics(const henka_scene_document* document,
    const char* root,henka_world2d* initial,henka_world2d_config* config,bool* has_world)
{
    if (!document || !root || !*root || !initial || !config || !has_world)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result r=henka_scene_document_validate(document);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene_document_object player={0};
    size_t controllers=0,coupled_controllers=0;
    for (size_t i=0;i<henka_scene_document_get_object_count(document);++i)
    {
        henka_scene_document_object o;
        r=henka_scene_document_get_object_at(document,i,&o);
        if (r!=HENKA_SUCCESS) return r;
        if (o.player2d.enabled)
        {
            if (player.player2d.enabled) return HENKA_ERROR_INVALID_STATE;
            player=o;
        }
        if (o.controller2d.enabled)
        {
            if (++controllers>HENKA_PLAY2D_MAX_CONTROLLERS) return HENKA_ERROR_LIMIT;
            if (o.controller2d.collision_layer) ++coupled_controllers;
            r=play_authoring_leaf(document,&o,false);
            if (r!=HENKA_SUCCESS) return r;
        }
    }
    if (controllers && !player.player2d.enabled) return HENKA_ERROR_INVALID_STATE;
    const bool coupled=player.player2d.collision_layer!=0U;
    if (coupled_controllers!=(coupled?controllers:0U)) return HENKA_ERROR_INVALID_STATE;
    if (player.player2d.enabled)
    {
        r=play_authoring_leaf(document,&player,false);
        if (r!=HENKA_SUCCESS) return r;
    }
    if (!player.player2d.physics_world_path[0])
    {
        memset(initial,0,sizeof(*initial));*config=(henka_world2d_config){0};*has_world=false;
        return HENKA_SUCCESS;
    }
    henka_world2d* candidate=henka_calloc(1U,sizeof(*candidate));
    henka_world2d* scratch=henka_calloc(1U,sizeof(*scratch));
    void* bytes=henka_malloc(HENKA_WORLD2D_CHECKPOINT_MAX_BYTES);
    henka_world2d_config next={0};
    r=HENKA_ERROR_OUT_OF_MEMORY;
    if (!candidate || !scratch || !bytes) goto cleanup;
    r=henka_world2d_checkpoint_load_file(root,player.player2d.physics_world_path,bytes,
        HENKA_WORLD2D_CHECKPOINT_MAX_BYTES,candidate,scratch,&next);
    if (r!=HENKA_SUCCESS) goto cleanup;
    if (candidate->tick || candidate->contact_count || candidate->event_count || candidate->warm_count ||
        candidate->warm_dt!=0 || next.dt!=1.0f/(float)HENKA_PLAY2D_HZ)
    {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
    if (coupled && candidate->body_count+controllers+1U>HENKA_WORLD2D_MAX_BODIES)
    {r=HENKA_ERROR_LIMIT;goto cleanup;}
    for (size_t i=0;i<candidate->body_count;++i)
    {
        henka_world2d_body* b=&candidate->bodies[i];
        henka_scene_document_object o;
        if (b->asleep || b->quiet_ticks || b->force.x!=0 || b->force.y!=0 || b->torque!=0 ||
            henka_scene_document_get_object(document,b->id,&o)!=HENKA_SUCCESS ||
            o.player2d.enabled || o.controller2d.enabled)
        {r=HENKA_ERROR_INVALID_STATE;goto cleanup;}
        r=play_authoring_leaf(document,&o,true);
        if (r!=HENKA_SUCCESS) goto cleanup;
        henka_scene2d_transform pose;
        r=henka_scene2d_transform_decode(&o.transform,&pose);
        if (r!=HENKA_SUCCESS) goto cleanup;
        b->position=pose.position;b->angle=pose.rotation_radians;
    }
    r=henka_world2d_validate(candidate,&next);
    if (r==HENKA_SUCCESS) {*initial=*candidate;*config=next;*has_world=true;}
cleanup:
    henka_free(bytes);henka_free(scratch);henka_free(candidate);
    return r;
}

static henka_result play_bind_authored_physics(henka_play2d* p,const henka_scene_document* document,const char* root)
{
    henka_play2d_collision_binding bindings[HENKA_PLAY2D_MAX_CONTROLLERS+1U];
    size_t count=1U;
    const bool coupled=p->authored.collision_layer!=0U;
    bindings[0]=(henka_play2d_collision_binding){p->status.player,p->authored.collision_layer,p->authored.collision_friction};
    for (size_t i=0;i<henka_scene_document_get_object_count(document);++i)
    {
        henka_scene_document_object o;
        henka_result r=henka_scene_document_get_object_at(document,i,&o);
        if (r!=HENKA_SUCCESS) return r;
        if (!o.controller2d.enabled) continue;
        if ((o.controller2d.collision_layer!=0U)!=coupled) return HENKA_ERROR_INVALID_STATE;
        if (count>=HENKA_PLAY2D_MAX_CONTROLLERS+1U) return HENKA_ERROR_LIMIT;
        r=henka_play2d_bind_controller(p,o.id,&o.controller2d.config);
        if (r!=HENKA_SUCCESS) return r;
        bindings[count++]=(henka_play2d_collision_binding){o.id,o.controller2d.collision_layer,o.controller2d.collision_friction};
    }
    if (!p->authored.physics_world_path[0]) return HENKA_SUCCESS;
    henka_world2d* initial=henka_calloc(1U,sizeof(*initial));
    henka_world2d_config config={0};
    bool has_world=false;
    henka_result r=HENKA_ERROR_OUT_OF_MEMORY;
    if (initial)
    {
        r=henka_scene_document2d_prepare_initial_physics(document,root,initial,&config,&has_world);
        if (r==HENKA_SUCCESS && !has_world) r=HENKA_ERROR_INVALID_STATE;
        if (r==HENKA_SUCCESS) r=henka_play2d_bind_world(p,initial,&config);
        if (r==HENKA_SUCCESS && coupled) r=henka_play2d_enable_coupled_physics(p,bindings,count);
    }
    henka_free(initial);
    return r;
}

static henka_result play2d_create_internal(const henka_scene_document* document,
    henka_asset_manager* assets,const char* root,henka_camera2d_viewport viewport,
    henka_script_host* host,uint32_t instruction_budget,henka_play2d** out)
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
    r=document2d_create_internal(document,assets,root,viewport,host!=NULL,&p->projection);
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
    if (r==HENKA_SUCCESS) r=play_bind_authored_physics(p,document,root);
    if (r==HENKA_SUCCESS && host)
        r=henka_scene_behavior_runtime_create_with_host(document,root,instruction_budget,host,&p->owned_behaviors);
    if (r!=HENKA_SUCCESS) {henka_play2d_destroy(p);return r;}
    *out=p;return HENKA_SUCCESS;
}


henka_result henka_play2d_create(const henka_scene_document* document,
    henka_asset_manager* assets,const char* root,henka_camera2d_viewport viewport,henka_play2d** out)
{
    return play2d_create_internal(document,assets,root,viewport,NULL,0U,out);
}

henka_result henka_play2d_create_with_behaviors(const henka_scene_document* document,
    henka_asset_manager* assets,const char* root,henka_camera2d_viewport viewport,
    henka_script_host* dedicated_host,uint32_t instruction_budget,henka_play2d** out)
{
    if (!dedicated_host) return HENKA_ERROR_INVALID_ARGUMENT;
    return play2d_create_internal(document,assets,root,viewport,dedicated_host,instruction_budget,out);
}

static int play_compare_bodies(const void* a,const void* b)
{
    const uint64_t x=((const henka_world2d_body*)a)->id,y=((const henka_world2d_body*)b)->id;
    return x<y?-1:x>y?1:0;
}

/* Play exclusively owns the private projection; reject objects whose
 * presentation is separately sampled (particles, parallax, lights/layers)
 * by requiring an ordinary canonical sprite and checking its entry. */
static henka_result play_moving_entity(const henka_play2d* p,uint64_t id,
    bool unit_scale,henka_entity* entity,henka_scene2d_transform* pose)
{
    const henka_scene_document2d* projection=p->projection;
    const size_t entry=find_id(projection,id);
    if (entry==SIZE_MAX || id==p->status.player) return HENKA_ERROR_INVALID_ARGUMENT;
    const document2d_entry* e=&projection->entries[entry];
    if (e->parallax || e->parent!=HENKA_INVALID_SCENE_DOCUMENT_ID ||
        !henka_scene_has_entity_sprite2d(projection->scene,e->entity)) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<projection->count;++i)
        if (projection->entries[i].parent==id) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<projection->emitter_count;++i)
        if (projection->emitters[i].entry==entry) return HENKA_ERROR_INVALID_STATE;
    henka_transform t;
    henka_result r=henka_scene_get_entity_local_transform(projection->scene,e->entity,&t);
    if (r==HENKA_SUCCESS) r=henka_scene2d_transform_decode(&t,pose);
    if (r!=HENKA_SUCCESS) return r;
    if (unit_scale && (pose->scale.x!=1.0f || pose->scale.y!=1.0f)) return HENKA_ERROR_INVALID_ARGUMENT;
    *entity=e->entity;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_attach_presentation(henka_play2d* p,henka_scene_document_id object,
    henka_scene_document_id target,henka_vec2 offset)
{
    if (!p || object==target || !isfinite(offset.x) || !isfinite(offset.y) ||
        fabsf(offset.x)>100000.0f || fabsf(offset.y)>100000.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    if (p->attachment_count>=HENKA_PLAY2D_MAX_ATTACHMENTS) return HENKA_ERROR_LIMIT;
    henka_scene_document2d* q=p->projection;
    document2d_attachment a={0};
    const size_t entry=find_id(q,object);
    if (entry==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
    a.entity=q->entries[entry].entity;
    if (q->entries[entry].parent!=HENKA_INVALID_SCENE_DOCUMENT_ID || q->entries[entry].parallax)
        return HENKA_ERROR_INVALID_STATE;
    for (size_t j=0;j<q->count;++j)
        if (q->entries[j].parent==object) return HENKA_ERROR_INVALID_STATE;
    for (size_t j=0;j<p->attachment_count;++j)
        if (p->attachments[j].entity==a.entity) return HENKA_ERROR_INVALID_STATE;
    bool found=false;
    for (size_t j=0;j<q->emitter_count;++j)
        if (q->emitters[j].entry==entry)
        {a.kind=DOCUMENT2D_ATTACH_PARTICLE;a.index=j;found=true;break;}
    if (!found && q->lighting)
    {
        for (size_t j=0;j<q->lighting->point_count;++j)
            if (q->point_ids[j]==object)
            {a.kind=DOCUMENT2D_ATTACH_POINT;a.index=j;found=true;break;}
        for (size_t j=0;!found && j<q->lighting->occluder_count;++j)
            if (q->occluder_ids[j]==object)
            {
                const henka_light2d_occluder* o=&q->lighting->occluders[j];
                a.kind=DOCUMENT2D_ATTACH_OCCLUDER;a.index=j;found=true;
                a.half=(henka_vec2){(o->maximum.x-o->minimum.x)*0.5f,(o->maximum.y-o->minimum.y)*0.5f};
            }
    }
    if (!found) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_scene2d_transform pose;
    henka_result r;
    if (target==p->status.player) a.target=p->entity;
    else
    {
        r=play_moving_entity(p,target,false,&a.target,&pose);
        if (r!=HENKA_SUCCESS) return r;
    }
    a.offset=offset;
    p->attachments[p->attachment_count++]=a;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_particle_world_space(henka_play2d* p,henka_scene_document_id id)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<p->attachment_count;++i)
    {
        const document2d_attachment* a=&p->attachments[i];
        if (a->kind!=DOCUMENT2D_ATTACH_PARTICLE) continue;
        document2d_emitter* e=&p->projection->emitters[a->index];
        if (p->projection->entries[e->entry].id!=id) continue;
        if (e->history) return HENKA_ERROR_INVALID_STATE;
        const size_t capacity=e->maximum/e->config.burst_count;
        henka_particle2d_birth_origin* history=henka_calloc(capacity,sizeof(*history));
        if (!history) return HENKA_ERROR_OUT_OF_MEMORY;
        e->history=history;e->history_capacity=capacity;
        return HENKA_SUCCESS;
    }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_play2d_light_softness(henka_play2d* p,henka_scene_document_id light,float radius)
{
    if (!p || !isfinite(radius) || radius<0) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    henka_scene_document2d* q=p->projection;
    if (!q->lighting) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<q->lighting->point_count;++i)
        if (q->point_ids[i]==light)
        {
            if (radius>q->lighting->points[i].radius) return HENKA_ERROR_INVALID_ARGUMENT;
            q->lighting->soft_radius[i]=radius;return HENKA_SUCCESS;
        }
    return HENKA_ERROR_INVALID_ARGUMENT;
}

static henka_result play_attachment_candidates(const henka_play2d* p,const henka_transform* player,
    henka_scene_frame2d_pose_update* poses,size_t* count,henka_light2d_frame* lighting)
{
    const henka_scene_document2d* q=p->projection;
    if (q->lighting) *lighting=*q->lighting;
    for (size_t i=0;i<p->attachment_count;++i)
    {
        const document2d_attachment* a=&p->attachments[i];
        henka_transform target,own;
        henka_result r=henka_scene_get_entity_local_transform(q->scene,a->target,&target);
        if (r!=HENKA_SUCCESS) return r;
        if (a->target==p->entity) target=*player;
        else for (size_t j=0;j<*count;++j)
            if (poses[j].entity==a->target) {target=poses[j].transform;break;}
        r=henka_scene_get_entity_local_transform(q->scene,a->entity,&own);
        if (r!=HENKA_SUCCESS) return r;
        const henka_vec2 position={target.position.x+a->offset.x,target.position.y+a->offset.y};
        own.position.x=position.x;own.position.y=position.y;
        if (*count>=HENKA_SCENE_FRAME2D_MAX_POSES) return HENKA_ERROR_LIMIT;
        poses[(*count)++]=(henka_scene_frame2d_pose_update){a->entity,own};
        if (a->kind==DOCUMENT2D_ATTACH_POINT) lighting->points[a->index].position=position;
        else if (a->kind==DOCUMENT2D_ATTACH_OCCLUDER)
        {
            henka_light2d_occluder* o=&lighting->occluders[a->index];
            o->minimum=(henka_vec2){position.x-a->half.x,position.y-a->half.y};
            o->maximum=(henka_vec2){position.x+a->half.x,position.y+a->half.y};
        }
    }
    return q->lighting?henka_light2d_validate(lighting):HENKA_SUCCESS;
}

henka_result henka_play2d_bind_world(henka_play2d* p,const henka_world2d* initial,
    const henka_world2d_config* config)
{
    if (!p || !initial || !config || initial->tick ||
        initial->contact_count || initial->event_count || initial->warm_count || initial->warm_dt!=0.0f ||
        config->dt!=1.0f/(float)HENKA_PLAY2D_HZ) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->world) return HENKA_ERROR_INVALID_STATE;
    henka_result r=henka_world2d_validate(initial,config);
    if (r!=HENKA_SUCCESS) return r;
    document2d_play_world* w=henka_calloc(1U,sizeof(*w));
    if (!w) return HENKA_ERROR_OUT_OF_MEMORY;
    w->config=*config;w->committed=*initial;w->authored_count=initial->body_count;
    uint32_t masks=0U;
    for (size_t i=0;i<initial->body_count;++i)
    {
        henka_world2d_body* body=&w->committed.bodies[i];
        henka_scene2d_transform pose;
        if (body->asleep || body->quiet_ticks) {r=HENKA_ERROR_INVALID_ARGUMENT;goto fail;}
        for (size_t j=0;j<p->controller_count;++j)
            if (p->controllers[j].status.object==body->id) {r=HENKA_ERROR_INVALID_STATE;goto fail;}
        r=play_moving_entity(p,body->id,true,&w->entities[i],&pose);
        if (r!=HENKA_SUCCESS) goto fail;
        body->position=pose.position;body->angle=pose.rotation_radians;
        masks|=body->mask;
    }
    for (size_t i=0;i<p->projection->tile_box_count;++i)
    {
        const henka_physics2d_box* box=&p->projection->tile_boxes[i];
        if (!(box->layer&masks)) continue;
        if (w->committed.body_count>=HENKA_WORLD2D_MAX_BODIES) {r=HENKA_ERROR_LIMIT;goto fail;}
        henka_world2d_body body={0};
        body.id=box->id;body.position=box->center;body.layer=box->layer;
        body.mask=UINT32_MAX;body.trigger=box->trigger;body.one_way=box->one_way;body.friction=0.5f;
        r=henka_world2d_box(box->half,&body.shape);
        if (r!=HENKA_SUCCESS) goto fail;
        w->committed.bodies[w->committed.body_count++]=body;
    }
    qsort(w->committed.bodies,w->committed.body_count,sizeof(w->committed.bodies[0]),play_compare_bodies);
    r=henka_world2d_validate(&w->committed,config);
    if (r!=HENKA_SUCCESS) goto fail;
    /* Rebuild the mapping after sorting; a zero/invalid handle marks tiles. */
    for (size_t i=0;i<w->committed.body_count;++i)
    {
        w->entities[i]=HENKA_INVALID_ENTITY;
        for (size_t j=0;j<initial->body_count;++j)
            if (w->committed.bodies[i].id==initial->bodies[j].id)
            {
                henka_scene2d_transform pose;
                r=play_moving_entity(p,initial->bodies[j].id,true,&w->entities[i],&pose);
                if (r!=HENKA_SUCCESS) goto fail;
                break;
            }
    }
    p->world=w;return HENKA_SUCCESS;
fail:
    henka_free(w);return r;
}

const henka_world2d* henka_play2d_world(const henka_play2d* p)
{
    return p && p->world?&p->world->committed:NULL;
}

henka_result henka_play2d_world_force(henka_play2d* p,uint64_t id,henka_vec2 force,henka_vec2 offset)
{
    if (!p || !p->world || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    return henka_world2d_add_force(&p->world->committed,id,force,offset);
}

henka_result henka_play2d_world_impulse(henka_play2d* p,uint64_t id,henka_vec2 impulse,henka_vec2 offset)
{
    if (!p || !p->world || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    return henka_world2d_add_impulse(&p->world->committed,id,impulse,offset);
}

henka_result henka_play2d_world_set_kinematic_velocity(henka_play2d* p,uint64_t id,
    henka_vec2 velocity,float angular_velocity)
{
    if (!p || !p->world || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<p->world->committed.body_count;++i)
        if (p->world->committed.bodies[i].id==id && p->world->proxy[i])
            return HENKA_ERROR_INVALID_STATE;
    return henka_world2d_set_kinematic_velocity(&p->world->committed,id,velocity,angular_velocity);
}

static bool play_pair_masks(const henka_world2d_body* a,const henka_world2d_body* b)
{
    return (a->layer&b->mask)!=0U && (b->layer&a->mask)!=0U;
}

static henka_result play_world_candidate(henka_play2d* p,const henka_physics2d_linear_motion* motions,
    henka_scene_frame2d_pose_update* poses,size_t* count)
{
    *count=0U;
    document2d_play_world* w=p->world;
    if (!w) return HENKA_SUCCESS;
    w->candidate=w->committed;
    henka_scene2d_transform planar[HENKA_WORLD2D_MAX_BODIES];
    for (size_t i=0;i<w->candidate.body_count;++i)
    {
        if (w->entities[i]==HENKA_INVALID_ENTITY) continue;
        if (w->proxy[i])
        {
            size_t at=0;
            while (at<=p->controller_count && w->proxy_slots[at]!=i) ++at;
            if (!motions || at>p->controller_count) return HENKA_ERROR_INVALID_STATE;
            henka_world2d_body* b=&w->candidate.bodies[i];
            if (b->position.x!=motions[at].start.x || b->position.y!=motions[at].start.y)
                return HENKA_ERROR_INVALID_STATE;
            b->velocity=(henka_vec2){(motions[at].target.x-motions[at].start.x)/w->config.dt,
                (motions[at].target.y-motions[at].start.y)/w->config.dt};
            b->angular_velocity=0;
            continue;
        }
        henka_transform transform;
        henka_result r=henka_scene_get_entity_local_transform(p->projection->scene,w->entities[i],&transform);
        if (r==HENKA_SUCCESS) r=henka_scene2d_transform_decode(&transform,&planar[i]);
        if (r!=HENKA_SUCCESS) return r;
        /* The private scene is the pose authority. No external mutable scene
         * is exposed; tolerate quaternion round-trip angle rounding only. */
        henka_world2d_body* b=&w->candidate.bodies[i];
        if (b->position.x!=planar[i].position.x || b->position.y!=planar[i].position.y ||
            fabs(remainder((double)b->angle-planar[i].rotation_radians,6.283185307179586))>1e-6)
            return HENKA_ERROR_INVALID_STATE;
    }
    henka_result r=henka_world2d_step(&w->candidate,&w->scratch,&w->config);
    if (r!=HENKA_SUCCESS) return r;
    if (w->coupled)
    {
        for (size_t i=0;i<=p->controller_count;++i)
        {
            henka_world2d_body* b=&w->candidate.bodies[w->proxy_slots[i]];
            const henka_vec2 target=motions[i].target;
            /* A float integration split by CCD can differ by a few ulps.
             * The swept endpoint is the canonical controller position.
             * Snap only within a small tolerance, then recheck geometry. */
            if (fabsf(b->position.x-target.x)>0.0005f || fabsf(b->position.y-target.y)>0.0005f)
                return HENKA_ERROR_NUMERIC_RANGE;
            b->position=target;
        }
        for (size_t i=0;i<w->candidate.body_count;++i)
            for (size_t j=i+1;j<w->candidate.body_count;++j)
            {
                const henka_world2d_body *a=&w->candidate.bodies[i],*b=&w->candidate.bodies[j];
                if ((!w->proxy[i] && !w->proxy[j]) || a->trigger || b->trigger ||
                    a->one_way || b->one_way || !play_pair_masks(a,b)) continue;
                /* Tile overlap is governed by the controller sweep, not
                 * the proxy's solid contact constraint. */
                if (w->entities[i]==HENKA_INVALID_ENTITY || w->entities[j]==HENKA_INVALID_ENTITY) continue;
                henka_world2d_manifold hit;
                r=henka_world2d_measure_contact(a,b,&hit);
                if (r!=HENKA_SUCCESS) return r;
                if (hit.separation < -0.002f) return HENKA_ERROR_LIMIT;
            }
    }
    for (size_t i=0;i<w->candidate.body_count;++i)
    {
        const henka_world2d_body* b=&w->candidate.bodies[i];
        if (w->entities[i]==HENKA_INVALID_ENTITY || w->proxy[i] ||
            (b->inverse_mass==0.0f && !b->kinematic)) continue;
        planar[i].position=b->position;planar[i].rotation_radians=b->angle;
        poses[*count].entity=w->entities[i];
        r=henka_scene2d_transform_encode(&planar[i],&poses[*count].transform);
        if (r!=HENKA_SUCCESS) return r;
        ++*count;
    }
    return HENKA_SUCCESS;
}


static size_t play_find_controller(const henka_play2d* p,henka_scene_document_id id)
{
    for (size_t i=0;i<p->controller_count;++i)
        if (p->controllers[i].status.object==id) return i;
    return SIZE_MAX;
}

henka_result henka_play2d_bind_controller(henka_play2d* p,henka_scene_document_id id,
    const henka_controller2d_config* config)
{
    if (!p || !config) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->dispatching || (p->world && p->world->coupled) ||
        play_find_controller(p,id)!=SIZE_MAX) return HENKA_ERROR_INVALID_STATE;
    if (p->controller_count>=HENKA_PLAY2D_MAX_CONTROLLERS) return HENKA_ERROR_LIMIT;
    henka_result r=henka_controller2d_validate_config(config);
    if (r!=HENKA_SUCCESS) return r;
    if (p->world)
        for (size_t i=0;i<p->world->committed.body_count;++i)
            if (p->world->committed.bodies[i].id==id) return HENKA_ERROR_INVALID_STATE;
    document2d_play_controller next={0};
    henka_scene2d_transform pose;
    r=play_moving_entity(p,id,false,&next.entity,&pose);
    if (r!=HENKA_SUCCESS) return r;
    henka_scene_sprite2d sprite;
    r=henka_scene_get_entity_sprite2d(p->projection->scene,next.entity,&sprite);
    if (r!=HENKA_SUCCESS) return r;
    next.original_flip=sprite.region.flip_x;next.config=*config;next.status.object=id;
    r=henka_physics2d_move_box(p->projection->tile_boxes,p->projection->tile_box_count,
        pose.position,config->half,(henka_vec2){0,0},config->mask,false,&next.status.motion);
    if (r!=HENKA_SUCCESS) return r;
    next.status.controller.grounded=config->mode==HENKA_CONTROLLER2D_PLATFORMER && next.status.motion.grounded;
    next.status.animation_flags=play_flags(&next.status.controller,&next.status.motion,config->mode);
    if (!p->controllers)
    {
        p->controllers=henka_calloc(HENKA_PLAY2D_MAX_CONTROLLERS,sizeof(*p->controllers));
        if (!p->controllers) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (p->trigger_count)
    {
        document2d_controller_triggers* t=&next.triggers;
        const size_t n=p->trigger_count;
        t->overlaps=henka_calloc(n,sizeof(*t->overlaps));
        t->next_overlaps=henka_calloc(n,sizeof(*t->next_overlaps));
        t->events=henka_calloc(n,sizeof(*t->events));
        t->next_events=henka_calloc(n,sizeof(*t->next_events));
        if (!t->overlaps || !t->next_overlaps || !t->events || !t->next_events)
        {play_controller_triggers_release(t);return HENKA_ERROR_OUT_OF_MEMORY;}
    }
    size_t at=p->controller_count;
    while (at && p->controllers[at-1U].status.object>id)
    {p->controllers[at]=p->controllers[at-1U];--at;}
    p->controllers[at]=next;++p->controller_count;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_enable_coupled_physics(henka_play2d* p,
    const henka_play2d_collision_binding* bindings,size_t count)
{
    if (!p || !bindings || count!=p->controller_count+1U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!p->world || p->world->coupled || p->status.tick || p->dispatching)
        return HENKA_ERROR_INVALID_STATE;
    document2d_play_world* w=p->world;
    if (count>HENKA_WORLD2D_MAX_BODIES-w->committed.body_count) return HENKA_ERROR_LIMIT;
    w->candidate=w->committed;
    bool seen[HENKA_PLAY2D_MAX_CONTROLLERS+1U]={false};
    for (size_t i=0;i<count;++i)
    {
        const henka_play2d_collision_binding* binding=&bindings[i];
        if (!binding->layer || !isfinite(binding->friction) || binding->friction<0 || binding->friction>1)
            return HENKA_ERROR_INVALID_ARGUMENT;
        size_t at=0;
        if (binding->object!=p->status.player)
        {
            const size_t actor=play_find_controller(p,binding->object);
            if (actor==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
            at=actor+1U;
        }
        if (seen[at]) return HENKA_ERROR_INVALID_ARGUMENT;
        seen[at]=true;
        const henka_controller2d_config* config=at?&p->controllers[at-1U].config:&p->authored.controller;
        const henka_vec2 position=at?p->controllers[at-1U].status.motion.position:p->status.motion.position;
        henka_world2d_body body={0};
        body.id=binding->object;body.position=position;body.layer=binding->layer;
        body.mask=config->mask;body.kinematic=true;body.friction=binding->friction;
        henka_result r=henka_world2d_box(config->half,&body.shape);
        if (r!=HENKA_SUCCESS) return r;
        w->candidate.bodies[w->candidate.body_count++]=body;
    }
    qsort(w->candidate.bodies,w->candidate.body_count,sizeof(w->candidate.bodies[0]),play_compare_bodies);
    henka_result r=henka_world2d_validate(&w->candidate,&w->config);
    if (r!=HENKA_SUCCESS) return r;
    henka_entity entities[HENKA_WORLD2D_MAX_BODIES]={0};
    bool proxies[HENKA_WORLD2D_MAX_BODIES]={false};
    size_t slots[HENKA_PLAY2D_MAX_CONTROLLERS+1U]={0};
    for (size_t i=0;i<w->candidate.body_count;++i)
    {
        const uint64_t id=w->candidate.bodies[i].id;
        size_t original=0;
        while (original<w->committed.body_count && w->committed.bodies[original].id!=id) ++original;
        if (original<w->committed.body_count) entities[i]=w->entities[original];
        else
        {
            const size_t at=id==p->status.player?0U:play_find_controller(p,id)+1U;
            if (id!=p->status.player && (at==0U || at>p->controller_count)) return HENKA_ERROR_INVALID_STATE;
            entities[i]=at?p->controllers[at-1U].entity:p->entity;
            proxies[i]=true;slots[at]=i;
        }
    }
    /* Refuse an initially penetrating solid actor/body configuration.
     * Static tiles have already been checked by each controller binding. */
    for (size_t i=0;i<w->candidate.body_count;++i)
        for (size_t j=i+1;j<w->candidate.body_count;++j)
        {
            const henka_world2d_body *a=&w->candidate.bodies[i],*b=&w->candidate.bodies[j];
            if ((!proxies[i] && !proxies[j]) || entities[i]==HENKA_INVALID_ENTITY ||
                entities[j]==HENKA_INVALID_ENTITY || a->trigger || b->trigger ||
                a->one_way || b->one_way || !play_pair_masks(a,b)) continue;
            henka_world2d_manifold hit;
            r=henka_world2d_measure_contact(a,b,&hit);
            if (r!=HENKA_SUCCESS) return r;
            if (hit.separation < (proxies[i] && proxies[j]?0.0f:-0.0001f))
                return HENKA_ERROR_INVALID_STATE;
        }
    w->committed=w->candidate;
    memcpy(w->entities,entities,sizeof(entities));
    memcpy(w->proxy,proxies,sizeof(proxies));
    memcpy(w->proxy_slots,slots,sizeof(slots));
    w->coupled=true;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_get_controller(const henka_play2d* p,henka_scene_document_id id,
    henka_play2d_controller_status* out)
{
    if (!p || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t i=play_find_controller(p,id);
    if (i==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=p->controllers[i].status;
    return HENKA_SUCCESS;
}

const henka_play2d_trigger_event* henka_play2d_controller_trigger_events(
    const henka_play2d* p,henka_scene_document_id id,size_t* count)
{
    if (!count) return NULL;
    *count=0;
    if (!p) return NULL;
    const size_t i=play_find_controller(p,id);
    if (i==SIZE_MAX || !p->controllers[i].triggers.event_count) return NULL;
    *count=p->controllers[i].triggers.event_count;
    return p->controllers[i].triggers.events;
}

static henka_vec2 play_nav_point(const henka_play2d_nav_grid* grid,uint32_t cell)
{
    return (henka_vec2){
        (float)((double)grid->origin.x+(double)(cell%grid->width)*grid->cell_size),
        (float)((double)grid->origin.y+(double)(cell/grid->width)*grid->cell_size)};
}

static henka_result play_nav_clear(const document2d_play_controller* actor,
    const henka_physics2d_box* boxes,size_t count,henka_vec2 from,henka_vec2 to,bool* clear)
{
    henka_physics2d_motion motion;
    henka_result r=henka_physics2d_move_box(boxes,count,from,actor->config.half,
        (henka_vec2){to.x-from.x,to.y-from.y},actor->config.mask,false,&motion);
    if (r==HENKA_ERROR_INVALID_STATE) {*clear=false;return HENKA_SUCCESS;}
    if (r!=HENKA_SUCCESS) return r;
    *clear=!motion.blocked_x && !motion.blocked_y;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_navigate(henka_play2d* p,henka_scene_document_id object,
    const henka_play2d_nav_grid* grid,uint32_t goal_x,uint32_t goal_y)
{
    if (!p || !grid || !grid->width || !grid->height ||
        grid->width>HENKA_PLAY2D_NAV_MAX_CELLS/grid->height ||
        goal_x>=grid->width || goal_y>=grid->height ||
        !isfinite(grid->origin.x) || !isfinite(grid->origin.y) ||
        !isfinite(grid->cell_size) || grid->cell_size<0.001f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t cells=grid->width*grid->height;
    const henka_vec2 end=play_nav_point(grid,cells-1U);
    if (!isfinite(end.x) || !isfinite(end.y) || fabsf(grid->origin.x)>100000.0f ||
        fabsf(grid->origin.y)>100000.0f || fabsf(end.x)>100000.0f || fabsf(end.y)>100000.0f ||
        (grid->width>1U && (play_nav_point(grid,1U).x==grid->origin.x ||
            play_nav_point(grid,cells-2U).x==end.x)) ||
        (grid->height>1U && (play_nav_point(grid,grid->width).y==grid->origin.y ||
            play_nav_point(grid,cells-1U-grid->width).y==end.y)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->dispatching) return HENKA_ERROR_INVALID_STATE;
    const size_t at=play_find_controller(p,object);
    if (at==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
    document2d_play_controller* actor=&p->controllers[at];
    if (actor->config.mode!=HENKA_CONTROLLER2D_TOP_DOWN || actor->config.speed<=0.0f)
        return HENKA_ERROR_INVALID_STATE;
    henka_transform transform;
    henka_scene2d_transform pose;
    henka_result r=henka_scene_get_entity_local_transform(p->projection->scene,actor->entity,&transform);
    if (r==HENKA_SUCCESS) r=henka_scene2d_transform_decode(&transform,&pose);
    if (r!=HENKA_SUCCESS) return r;
    const double sx=floor(((double)pose.position.x-grid->origin.x)/grid->cell_size+0.5);
    const double sy=floor(((double)pose.position.y-grid->origin.y)/grid->cell_size+0.5);
    if (sx<0 || sy<0 || sx>=grid->width || sy>=grid->height)
        return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t start=(uint32_t)sy*grid->width+(uint32_t)sx;
    const uint32_t goal=goal_y*grid->width+goal_x;
    henka_play2d_nav_status next={HENKA_PLAY2D_NAV_UNREACHABLE,0,0,play_nav_point(grid,goal)};
    uint16_t predecessor[HENKA_PLAY2D_NAV_MAX_CELLS],queue[HENKA_PLAY2D_NAV_MAX_CELLS];
    for (uint32_t i=0;i<cells;++i) predecessor[i]=UINT16_MAX;
    size_t box_count=0;
    henka_physics2d_box* boxes=NULL;
    if (p->projection->tile_box_count)
    {
        boxes=henka_malloc(p->projection->tile_box_count*sizeof(*boxes));
        if (!boxes) return HENKA_ERROR_OUT_OF_MEMORY;
        for (size_t i=0;i<p->projection->tile_box_count;++i)
        {
            henka_physics2d_box box=p->projection->tile_boxes[i];
            if (box.trigger || !(box.layer&actor->config.mask)) continue;
            box.one_way=false;boxes[box_count++]=box;
        }
    }
    bool clear=false;
    r=play_nav_clear(actor,boxes,box_count,pose.position,play_nav_point(grid,start),&clear);
    if (r==HENKA_SUCCESS && clear)
    {
        size_t head=0,tail=1;
        queue[0]=(uint16_t)start;predecessor[start]=(uint16_t)start;
        while (head<tail && predecessor[goal]==UINT16_MAX)
        {
            const uint32_t current=queue[head++];
            const uint32_t x=current%grid->width,y=current/grid->width;
            const uint32_t neighbors[4]={
                y+1U<grid->height?current+grid->width:UINT32_MAX,
                x+1U<grid->width?current+1U:UINT32_MAX,
                y?current-grid->width:UINT32_MAX,x?current-1U:UINT32_MAX};
            for (size_t k=0;k<4U;++k)
            {
                const uint32_t n=neighbors[k];
                if (n==UINT32_MAX || predecessor[n]!=UINT16_MAX) continue;
                r=play_nav_clear(actor,boxes,box_count,play_nav_point(grid,current),
                    play_nav_point(grid,n),&clear);
                if (r!=HENKA_SUCCESS) break;
                if (clear) {predecessor[n]=(uint16_t)current;queue[tail++]=(uint16_t)n;}
            }
            if (r!=HENKA_SUCCESS) break;
        }
        if (r==HENKA_SUCCESS && predecessor[goal]!=UINT16_MAX)
        {
            size_t n=0;
            for (uint32_t cell=goal;;cell=predecessor[cell])
            {
                queue[n++]=(uint16_t)cell;
                if (cell==start) break;
            }
            next.count=n;next.state=HENKA_PLAY2D_NAV_FOLLOWING;
            const henka_vec2 first=play_nav_point(grid,start);
            if (pose.position.x==first.x && pose.position.y==first.y) next.waypoint=1U;
            if (next.waypoint==n) next.state=HENKA_PLAY2D_NAV_ARRIVED;
        }
    }
    henka_free(boxes);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0;i<next.count;++i) actor->nav_path[i]=queue[next.count-1U-i];
    actor->nav_grid=*grid;actor->status.navigation=next;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_cancel_navigation(henka_play2d* p,henka_scene_document_id object)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t at=play_find_controller(p,object);
    if (at==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->dispatching) return HENKA_ERROR_INVALID_STATE;
    p->controllers[at].status.navigation=(henka_play2d_nav_status){0};
    return HENKA_SUCCESS;
}

static henka_result play_nav_step(const henka_play2d* p,const document2d_play_controller* actor,
    henka_vec2* position,henka_play2d_controller_status* next)
{
    const float dt=1.0f/(float)HENKA_PLAY2D_HZ;
    henka_play2d_nav_status* nav=&next->navigation;
    henka_vec2 displacement={0,0};
    bool reaches=false;
    if (nav->state==HENKA_PLAY2D_NAV_FOLLOWING)
    {
        const henka_vec2 target=play_nav_point(&actor->nav_grid,actor->nav_path[nav->waypoint]);
        const double dx=(double)target.x-position->x,dy=(double)target.y-position->y;
        const double distance=hypot(dx,dy),budget=(double)actor->config.speed*dt;
        reaches=distance<=budget;
        const double ratio=reaches?1.0:budget/distance;
        displacement=(henka_vec2){(float)(dx*ratio),(float)(dy*ratio)};
    }
    henka_result r=p->world && p->world->coupled?
        henka_physics2d_move_box_linear(p->projection->tile_boxes,p->projection->tile_box_count,
            *position,actor->config.half,displacement,actor->config.mask,false,&next->motion):
        henka_physics2d_move_box(p->projection->tile_boxes,p->projection->tile_box_count,
            *position,actor->config.half,displacement,actor->config.mask,false,&next->motion);
    if (r!=HENKA_SUCCESS) return r;
    next->controller.velocity=(henka_vec2){(next->motion.position.x-position->x)/dt,
        (next->motion.position.y-position->y)/dt};
    if (next->controller.velocity.x!=0) next->controller.facing_left=next->controller.velocity.x<0;
    next->controller.grounded=false;next->controller.coyote_left=0;next->controller.buffer_left=0;
    *position=next->motion.position;
    if (nav->state==HENKA_PLAY2D_NAV_FOLLOWING)
    {
        if (next->motion.blocked_x || next->motion.blocked_y ||
            (!reaches && next->controller.velocity.x==0 && next->controller.velocity.y==0))
            nav->state=HENKA_PLAY2D_NAV_BLOCKED;
        else if (reaches && ++nav->waypoint==nav->count) nav->state=HENKA_PLAY2D_NAV_ARRIVED;
    }
    return HENKA_SUCCESS;
}

/* Directional authored rectangles share the same top-only swept-box
 * policy as tile platforms; no full-solid proxy check may override drop. */
static henka_physics2d_box play_oneway_box(const henka_world2d_body* b)
{
    const henka_vec2 lo=b->shape.vertices[0],hi=b->shape.vertices[2];
    return (henka_physics2d_box){{b->position.x+(lo.x+hi.x)*0.5f,b->position.y+(lo.y+hi.y)*0.5f},
        {(hi.x-lo.x)*0.5f,(hi.y-lo.y)*0.5f},b->id,b->layer,false,true};
}

static henka_result play_support_contact(const henka_world2d_body* proxy,
    const henka_world2d_body* b,henka_vec2 half,bool drop,bool* supported)
{
    *supported=false;
    if (b->trigger || b->inverse_mass>0 || !play_pair_masks(proxy,b)) return HENKA_SUCCESS;
    if (b->one_way)
    {
        const henka_physics2d_box box=play_oneway_box(b);
        henka_physics2d_motion ground;
        henka_result r=henka_physics2d_move_box(&box,1,proxy->position,half,(henka_vec2){0,0},proxy->mask,drop,&ground);
        if (r==HENKA_SUCCESS) *supported=ground.grounded;
        return r;
    }
    henka_world2d_manifold hit;
    henka_result r=henka_world2d_measure_contact(proxy,b,&hit);
    if (r==HENKA_SUCCESS)
        *supported=hit.separation<=0.0002f && hit.separation>=-0.002f && hit.normal.y< -0.5f;
    return r;
}

/* Capture support from the committed world, including before the first
 * tick. Translation is inherited for this tick only, not accumulated
 * in the controller's input velocity. Moving rotation is intentionally
 * not carried by an axis-aligned controller. */
static henka_result play_start_support(const henka_play2d* p,size_t at,
    const henka_controller2d_config* config,bool drop,henka_controller2d_state* state,
    henka_vec2* carry)
{
    *carry=(henka_vec2){0,0};
    if (!p->world || !p->world->coupled || config->mode!=HENKA_CONTROLLER2D_PLATFORMER)
        return HENKA_SUCCESS;
    const document2d_play_world* w=p->world;
    const henka_world2d_body* proxy=&w->committed.bodies[w->proxy_slots[at]];
    henka_physics2d_motion ground;
    henka_result r=henka_physics2d_move_box(p->projection->tile_boxes,p->projection->tile_box_count,
        proxy->position,config->half,(henka_vec2){0,0},config->mask,drop,&ground);
    if (r!=HENKA_SUCCESS) return r;
    state->grounded=ground.grounded;
    uint64_t support=ground.grounded?ground.ground_id:UINT64_MAX;
    for (size_t i=0;i<w->committed.body_count;++i)
    {
        const henka_world2d_body* b=&w->committed.bodies[i];
        if (i==w->proxy_slots[at] || w->entities[i]==HENKA_INVALID_ENTITY || b->id>=support ||
            (b->kinematic && b->angular_velocity!=0)) continue;
        bool supported;
        r=play_support_contact(proxy,b,config->half,drop,&supported);
        if (r!=HENKA_SUCCESS) return r;
        if (supported)
        {
            support=b->id;state->grounded=true;
            *carry=b->kinematic && !w->proxy[i]?
                (henka_vec2){b->velocity.x*w->config.dt,b->velocity.y*w->config.dt}:(henka_vec2){0,0};
        }
    }
    return HENKA_SUCCESS;
}

static henka_result play_controller_candidates(const henka_play2d* p,
    const henka_play2d_controller_input* inputs,size_t count,
    henka_play2d_controller_status* statuses,henka_scene_frame2d_pose_update* poses)
{
    if (count>p->controller_count || (count && !inputs)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_controller2d_input selected[HENKA_PLAY2D_MAX_CONTROLLERS]={0};
    bool seen[HENKA_PLAY2D_MAX_CONTROLLERS]={0};
    for (size_t i=0;i<count;++i)
    {
        const size_t at=play_find_controller(p,inputs[i].object);
        if (at==SIZE_MAX || seen[at]) return HENKA_ERROR_INVALID_ARGUMENT;
        if (p->controllers[at].status.navigation.state!=HENKA_PLAY2D_NAV_IDLE) return HENKA_ERROR_INVALID_STATE;
        seen[at]=true;selected[at]=inputs[i].input;
    }
    for (size_t i=0;i<p->controller_count;++i)
    {
        const document2d_play_controller* actor=&p->controllers[i];
        henka_play2d_controller_status next=actor->status;
        henka_transform transform;
        henka_scene2d_transform pose;
        henka_result r=henka_scene_get_entity_local_transform(p->projection->scene,actor->entity,&transform);
        if (r==HENKA_SUCCESS) r=henka_scene2d_transform_decode(&transform,&pose);
        if (r!=HENKA_SUCCESS) return r;
        henka_vec2 carry;
        r=play_start_support(p,i+1U,&actor->config,selected[i].drop_through,&next.controller,&carry);
        if (r!=HENKA_SUCCESS) return r;
        if (next.navigation.state==HENKA_PLAY2D_NAV_IDLE)
            r=p->world && p->world->coupled?
                henka_controller2d_step_linear(&actor->config,p->projection->tile_boxes,p->projection->tile_box_count,
                    selected[i],1.0f/(float)HENKA_PLAY2D_HZ,&pose.position,&next.controller,&next.motion):
                henka_controller2d_step(&actor->config,p->projection->tile_boxes,p->projection->tile_box_count,
                    selected[i],1.0f/(float)HENKA_PLAY2D_HZ,&pose.position,&next.controller,&next.motion);
        else r=play_nav_step(p,actor,&pose.position,&next);
        if (r!=HENKA_SUCCESS) return r;
        pose.position.x+=carry.x;pose.position.y+=carry.y;next.motion.position=pose.position;
        next.animation_flags=play_flags(&next.controller,&next.motion,actor->config.mode);
        transform.position.x=pose.position.x;transform.position.y=pose.position.y;
        poses[i]=(henka_scene_frame2d_pose_update){actor->entity,transform};
        statuses[i]=next;
    }
    return HENKA_SUCCESS;
}

static const henka_controller2d_config* play_controller_config(const henka_play2d* p,size_t at)
{
    return at?&p->controllers[at-1U].config:&p->authored.controller;
}

static henka_result play_clip_convex_path(const henka_play2d* p,size_t at,bool drop,bool block_dynamic,
    henka_physics2d_linear_motion* motion)
{
    const document2d_play_world* w=p->world;
    const henka_controller2d_config* config=play_controller_config(p,at);
    henka_world2d_body proxy=w->committed.bodies[w->proxy_slots[at]];
    proxy.velocity=(henka_vec2){0,0};
    for (size_t pass=0;pass<=2U*w->committed.body_count;++pass)
    {
        bool changed=false;
        henka_vec2 delta={motion->target.x-motion->start.x,motion->target.y-motion->start.y};
        /* Static convex tangent projections may change direction; certify
         * the new chord against the existing tile sweep before casting. */
        henka_physics2d_motion tile;
        henka_result r=henka_physics2d_move_box_linear(p->projection->tile_boxes,p->projection->tile_box_count,
            motion->start,config->half,delta,config->mask,drop,&tile);
        if (r!=HENKA_SUCCESS) return r;
        motion->blocked_x=motion->blocked_x || tile.blocked_x;
        motion->blocked_y=motion->blocked_y || tile.blocked_y;
        motion->target=tile.position;
        for (size_t i=0;i<w->committed.body_count;++i)
        {
            henka_world2d_body obstacle=w->committed.bodies[i];
            if (w->proxy[i] || w->entities[i]==HENKA_INVALID_ENTITY || obstacle.trigger ||
                (!block_dynamic && obstacle.inverse_mass>0) || !play_pair_masks(&proxy,&obstacle)) continue;
            delta=(henka_vec2){motion->target.x-motion->start.x,motion->target.y-motion->start.y};
            if (obstacle.one_way)
            {
                const henka_physics2d_box box=play_oneway_box(&obstacle);
                henka_physics2d_motion top;
                r=henka_physics2d_move_box_linear(&box,1,motion->start,config->half,delta,config->mask,drop,&top);
                if (r!=HENKA_SUCCESS) return r;
                if (top.position.x!=motion->target.x || top.position.y!=motion->target.y)
                {
                    motion->target=top.position;motion->blocked_y=motion->blocked_y || top.blocked_y;
                    changed=true;
                }
                continue;
            }
            /* Translating kinematic obstacles are solved in relative
             * coordinates. Dynamics are stationary blockers only on
             * the fallback pass. Rotation is checked separately. */
            const henka_vec2 travel=obstacle.kinematic && obstacle.angular_velocity==0?
                (henka_vec2){obstacle.velocity.x*w->config.dt,obstacle.velocity.y*w->config.dt}:(henka_vec2){0,0};
            obstacle.velocity=(henka_vec2){0,0};obstacle.angular_velocity=0;
            delta.x-=travel.x;delta.y-=travel.y;
            henka_world2d_manifold initial;
            r=henka_world2d_measure_contact(&proxy,&obstacle,&initial);
            if (r!=HENKA_SUCCESS) return r;
            if (initial.separation < -0.002f) return HENKA_ERROR_INVALID_STATE;
            if (delta.x==0.0f && delta.y==0.0f) continue;
            henka_vec2 target=motion->target;
            henka_vec2 normal=initial.normal;
            if (initial.separation<=0.0001f)
            {
                const double inward=(double)delta.x*normal.x+(double)delta.y*normal.y;
                if (inward<=0.0000001) continue;
                target.x=(float)(motion->start.x+delta.x-inward*normal.x+travel.x);
                target.y=(float)(motion->start.y+delta.y-inward*normal.y+travel.y);
                /* Float rounding on an oblique contact can retain a tiny
                 * inward component. Stop rather than loop on no progress. */
                if (target.x==motion->target.x && target.y==motion->target.y)
                    return HENKA_ERROR_NUMERIC_RANGE;
            }
            else
            {
                henka_world2d_body cast=proxy;
                cast.velocity=(henka_vec2){delta.x/w->config.dt,delta.y/w->config.dt};
                henka_world2d_cast_result hit;
                r=henka_world2d_cast_pair(&cast,&obstacle,w->config.dt,&hit);
                if (r!=HENKA_SUCCESS) return r;
                if (!hit.hit) continue;
                normal=hit.manifold.normal;
                const double fraction=fmax(0.0,hit.time/w->config.dt-0.000001);
                target=(henka_vec2){(float)(motion->start.x+delta.x*fraction+travel.x),
                    (float)(motion->start.y+delta.y*fraction+travel.y)};
                if (target.x==motion->target.x && target.y==motion->target.y)
                {
                    if (hit.time>=w->config.dt*0.999999) continue;
                    return HENKA_ERROR_NUMERIC_RANGE;
                }
            }
            motion->target=target;
            if (fabsf(normal.x)>0.001f) motion->blocked_x=true;
            if (fabsf(normal.y)>0.001f) motion->blocked_y=true;
            changed=true;
        }
        if (!changed) return HENKA_SUCCESS;
    }
    return HENKA_ERROR_LIMIT;
}

static henka_result play_validate_kinematic_paths(const henka_play2d* p,
    const henka_physics2d_linear_motion* motions)
{
    const document2d_play_world* w=p->world;
    for (size_t a=0;a<=p->controller_count;++a)
    {
        henka_world2d_body proxy=w->committed.bodies[w->proxy_slots[a]];
        proxy.velocity=(henka_vec2){(motions[a].target.x-motions[a].start.x)/w->config.dt,
            (motions[a].target.y-motions[a].start.y)/w->config.dt};
        for (size_t i=0;i<w->committed.body_count;++i)
        {
            const henka_world2d_body* b=&w->committed.bodies[i];
            if (w->proxy[i] || !b->kinematic || b->trigger || !play_pair_masks(&proxy,b) ||
                (b->velocity.x==0 && b->velocity.y==0 && b->angular_velocity==0)) continue;
            henka_world2d_manifold initial;
            henka_result r=henka_world2d_measure_contact(&proxy,b,&initial);
            if (r!=HENKA_SUCCESS) return r;
            if (initial.separation<=0.0001f && b->angular_velocity==0)
            {
                const double inward=((double)proxy.velocity.x-b->velocity.x)*initial.normal.x+
                    ((double)proxy.velocity.y-b->velocity.y)*initial.normal.y;
                if (inward<=0.00001) continue;
                return HENKA_ERROR_LIMIT;
            }
            henka_world2d_cast_result hit;
            r=henka_world2d_cast_pair(&proxy,b,w->config.dt,&hit);
            if (r!=HENKA_SUCCESS) return r;
            if (hit.hit && hit.time<w->config.dt*0.999999) return HENKA_ERROR_LIMIT;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result play_finalize_coupled_motion(const henka_play2d* p,size_t at,bool drop,
    const henka_physics2d_linear_motion* motions,henka_controller2d_state* state,henka_physics2d_motion* motion)
{
    const document2d_play_world* w=p->world;
    const henka_controller2d_config* config=play_controller_config(p,at);
    const henka_physics2d_linear_motion* path=&motions[at];
    henka_physics2d_motion ground;
    henka_result r=henka_physics2d_move_box(p->projection->tile_boxes,p->projection->tile_box_count,
        path->target,config->half,(henka_vec2){0,0},config->mask,drop,&ground);
    if (r!=HENKA_SUCCESS) return r;
    motion->remaining=(henka_vec2){motion->remaining.x+motion->position.x-path->target.x,
        motion->remaining.y+motion->position.y-path->target.y};
    motion->position=path->target;motion->grounded=ground.grounded;motion->ground_id=ground.ground_id;
    motion->blocked_x=motion->blocked_x || path->blocked_x;
    motion->blocked_y=motion->blocked_y || path->blocked_y;
    if (path->blocked_y && state->velocity.y>0) motion->ceiling=true;
    if (config->mode==HENKA_CONTROLLER2D_PLATFORMER)
    {
        henka_world2d_body proxy=w->committed.bodies[w->proxy_slots[at]];
        proxy.position=path->target;
        for (size_t i=0;i<w->committed.body_count;++i)
        {
            henka_world2d_body b=w->committed.bodies[i];
            if (i==w->proxy_slots[at] || w->entities[i]==HENKA_INVALID_ENTITY || b.trigger ||
                b.inverse_mass>0 || !play_pair_masks(&proxy,&b)) continue;
            if (w->proxy[i])
            {
                size_t j=0;
                while (j<=p->controller_count && w->proxy_slots[j]!=i) ++j;
                if (j>p->controller_count) return HENKA_ERROR_INVALID_STATE;
                b.position=motions[j].target;
            }
            else if (b.kinematic)
            {
                if (b.angular_velocity!=0) continue;
                b.position.x+=b.velocity.x*w->config.dt;
                b.position.y+=b.velocity.y*w->config.dt;
            }
            bool supported;
            r=play_support_contact(&proxy,&b,config->half,drop,&supported);
            if (r!=HENKA_SUCCESS) return r;
            if (supported && (!motion->grounded || b.id<motion->ground_id))
            {motion->grounded=true;motion->ground_id=b.id;}
        }
    }
    if (path->blocked_x) state->velocity.x=0;
    if (path->blocked_y) state->velocity.y=0;
    state->grounded=config->mode==HENKA_CONTROLLER2D_PLATFORMER && motion->grounded;
    return HENKA_SUCCESS;
}

static henka_result play_resolve_coupled(henka_play2d* p,henka_controller2d_input input,
    const henka_play2d_controller_input* inputs,size_t count,bool block_dynamic,
    henka_play2d_status* player,henka_play2d_controller_status* actors,
    henka_transform* transform,henka_scene_frame2d_pose_update* poses,
    henka_physics2d_linear_motion* motions)
{
    document2d_play_world* w=p->world;
    bool drops[HENKA_PLAY2D_MAX_CONTROLLERS+1U]={false};
    drops[0]=input.drop_through;
    for (size_t i=0;i<count;++i)
    {
        const size_t at=play_find_controller(p,inputs[i].object);
        if (at==SIZE_MAX) return HENKA_ERROR_INVALID_ARGUMENT;
        drops[at+1U]=inputs[i].input.drop_through;
    }
    for (size_t i=0;i<=p->controller_count;++i)
    {
        const henka_world2d_body* b=&w->committed.bodies[w->proxy_slots[i]];
        const henka_physics2d_motion* proposed=i?&actors[i-1U].motion:&player->motion;
        const henka_controller2d_config* config=play_controller_config(p,i);
        motions[i]=(henka_physics2d_linear_motion){b->id,b->layer,b->mask,b->position,
            config->half,proposed->position,false,false};
        henka_result r=play_clip_convex_path(p,i,drops[i],block_dynamic,&motions[i]);
        if (r!=HENKA_SUCCESS) return r;
    }
    henka_result r=henka_physics2d_resolve_linear_motions(motions,p->controller_count+1U);
    if (r==HENKA_SUCCESS) r=play_validate_kinematic_paths(p,motions);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0;i<=p->controller_count;++i)
    {
        henka_physics2d_motion* motion=i?&actors[i-1U].motion:&player->motion;
        henka_controller2d_state* state=i?&actors[i-1U].controller:&player->controller;
        const henka_vec2 proposed=motion->position;
        r=play_finalize_coupled_motion(p,i,drops[i],motions,state,motion);
        if (r!=HENKA_SUCCESS) return r;
        const henka_controller2d_config* config=play_controller_config(p,i);
        const uint32_t flags=play_flags(state,motion,config->mode);
        henka_transform* target=i?&poses[i-1U].transform:transform;
        target->position.x=motion->position.x;target->position.y=motion->position.y;
        if (i)
        {
            henka_play2d_controller_status* actor=&actors[i-1U];
            actor->animation_flags=flags;
            if (p->controllers[i-1U].status.navigation.state==HENKA_PLAY2D_NAV_FOLLOWING &&
                (proposed.x!=motion->position.x || proposed.y!=motion->position.y))
            {
                actor->navigation=p->controllers[i-1U].status.navigation;
                actor->navigation.state=HENKA_PLAY2D_NAV_BLOCKED;
            }
        }
        else player->animation_flags=flags;
    }
    return HENKA_SUCCESS;
}

static henka_result play_prepare_actor_appearances(const henka_play2d* p,
    const henka_play2d_animation_input* inputs,size_t count,
    const henka_play2d_controller_status* controllers,
    henka_document2d_animation_status* statuses,henka_scene_frame2d_sprite_update* updates,size_t* update_count)
{
    const henka_scene_document2d* projection=p->projection;
    if (count>projection->actor_count || (count && !inputs)) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_play2d_animation_input merged[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES];
    bool seen[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES]={0};
    for (size_t i=0;i<projection->actor_count;++i)
        merged[i]=(henka_play2d_animation_input){projection->actors[i].id,projection->actors[i].status.flags};
    for (size_t i=0;i<count;++i)
    {
        size_t j=0U;
        while (j<projection->actor_count && merged[j].object!=inputs[i].object) ++j;
        if (j==projection->actor_count || seen[j]) return HENKA_ERROR_INVALID_ARGUMENT;
        seen[j]=true;merged[j].flags=inputs[i].flags;
    }
    const uint32_t movement=HENKA_PLAY2D_MOVING|HENKA_PLAY2D_GROUNDED|HENKA_PLAY2D_FACING_LEFT|
        HENKA_PLAY2D_RISING|HENKA_PLAY2D_FALLING|HENKA_PLAY2D_BLOCKED;
    for (size_t i=0;i<p->controller_count;++i)
        for (size_t j=0;j<projection->actor_count;++j)
            if (merged[j].object==controllers[i].object)
                merged[j].flags=(merged[j].flags&~movement)|controllers[i].animation_flags;
    henka_result r=document2d_prepare_actors(projection,false,merged,projection->actor_count,statuses,updates);
    if (r!=HENKA_SUCCESS) return r;
    *update_count=projection->actor_count;
    for (size_t i=0;i<p->controller_count;++i)
    {
        const document2d_play_controller* actor=&p->controllers[i];
        size_t j=0U;
        while (j<*update_count && updates[j].entity!=actor->entity) ++j;
        if (j==*update_count)
        {
            if (*update_count>=HENKA_SCENE_FRAME2D_MAX_SPRITES) return HENKA_ERROR_LIMIT;
            updates[j].entity=actor->entity;
            r=henka_scene_get_entity_sprite2d(projection->scene,actor->entity,&updates[j].sprite);
            if (r!=HENKA_SUCCESS) return r;
            ++*update_count;
        }
        updates[j].sprite.region.flip_x=actor->original_flip!=controllers[i].controller.facing_left;
    }
    return HENKA_SUCCESS;
}

henka_result henka_play2d_bind_behaviors(henka_play2d* p,henka_script_behavior_runtime* runtime)
{
    if (!p || !runtime) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->behaviors || p->owned_behaviors || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    p->behaviors=runtime;
    return HENKA_SUCCESS;
}

static size_t play_world_body_slot(const document2d_play_world* w,uint64_t id)
{
    if (!w) return SIZE_MAX;
    for (size_t i=0;i<w->committed.body_count;++i)
        if (w->committed.bodies[i].id==id) return i;
    return SIZE_MAX;
}

static bool play_authored_body(const henka_play2d* p,uint64_t id)
{
    const size_t i=play_world_body_slot(p->world,id);
    return i!=SIZE_MAX && p->world->entities[i]!=HENKA_INVALID_ENTITY;
}

static bool play_body_signal_eligible(const henka_play2d* p,uint64_t source,uint64_t other)
{
    const size_t a=play_world_body_slot(p->world,source),b=play_world_body_slot(p->world,other);
    if (a==SIZE_MAX || b==SIZE_MAX || p->world->entities[a]==HENKA_INVALID_ENTITY) return false;
    /* Controller tile transitions already have their own canonical
     * final-pose dispatch. Only convex object contacts are additional. */
    return !(p->world->proxy[a] && p->world->entities[b]==HENKA_INVALID_ENTITY);
}

static henka_result play_contact_object(const henka_play2d* p,uint64_t id,henka_scene_document_id* out)
{
    const size_t i=play_world_body_slot(p->world,id);
    if (i==SIZE_MAX) return HENKA_ERROR_INVALID_STATE;
    if (p->world->entities[i]!=HENKA_INVALID_ENTITY) {*out=id;return HENKA_SUCCESS;}
    int32_t x,y;
    return henka_scene_document2d_tile_cell(p->projection,id,out,&x,&y);
}

henka_result henka_play2d_bind_audio_cues(henka_play2d* p,henka_audio_system* audio,
    const henka_play2d_audio_cue* cues,size_t count)
{
    if (!p || !audio || !cues || !count || count>HENKA_PLAY2D_MAX_AUDIO_CUES)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->status.tick || p->audio || p->dispatching) return HENKA_ERROR_INVALID_STATE;
    document2d_play_audio_cue* next=henka_calloc(count,sizeof(*next));
    if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
    henka_result r=HENKA_SUCCESS;
    for (size_t i=0;i<count;++i)
    {
        const henka_play2d_audio_cue* cue=&cues[i];
        const henka_audio_voice_desc* v=&cue->voice;
        henka_audio_clip_info info;
        henka_audio_emitter_config validated=henka_audio_emitter_config_default();
        validated.bus=v->bus;validated.gain=v->gain;validated.pitch=v->pitch;
        validated.min_distance=v->min_distance;validated.max_distance=v->max_distance;
        validated.spatial=v->spatial;validated.looping=v->looping;
        if (!cue->clip || v->looping ||
            henka_audio_emitter_config_validate(&validated)!=HENKA_SUCCESS ||
            henka_audio_clip_get_info(cue->clip,&info)!=HENKA_SUCCESS || !info.resident || !info.frame_count)
        {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
        bool valid=false;
        if (cue->event==HENKA_PLAY2D_AUDIO_PLAYER_TRIGGER)
        {
            if (cue->source==p->status.player)
                for (size_t j=0;j<p->trigger_count;++j)
                    if (!cue->event_id || cue->event_id==p->triggers[j].id) {valid=true;break;}
        }
        else if (cue->event==HENKA_PLAY2D_AUDIO_GRAPH_ENTRY)
        {
            if (cue->source==p->status.player) valid=p->graph.state_count>0;
            else for (size_t j=0;j<p->projection->actor_count;++j)
                if (p->projection->actors[j].id==cue->source) {valid=true;break;}
        }
        else if (cue->event==HENKA_PLAY2D_AUDIO_NAV_ARRIVAL)
            valid=!cue->event_id && play_find_controller(p,cue->source)!=SIZE_MAX;
        else if (cue->event==HENKA_PLAY2D_AUDIO_CONTROLLER_TRIGGER)
        {
            if (play_find_controller(p,cue->source)!=SIZE_MAX)
                for (size_t j=0;j<p->trigger_count;++j)
                    if (!cue->event_id || cue->event_id==p->triggers[j].id) {valid=true;break;}
        }
        else if (cue->event==HENKA_PLAY2D_AUDIO_BODY_CONTACT || cue->event==HENKA_PLAY2D_AUDIO_BODY_TRIGGER)
        {
            if (play_authored_body(p,cue->source))
                for (size_t j=0;j<p->world->committed.body_count;++j)
                {
                    const uint64_t other=p->world->committed.bodies[j].id;
                    henka_scene_document_id object;
                    if (other!=cue->source && play_contact_object(p,other,&object)==HENKA_SUCCESS &&
                        (!cue->event_id || cue->event_id==object)) {valid=true;break;}
                }
        }
        if (!valid) {r=HENKA_ERROR_INVALID_ARGUMENT;break;}
        r=henka_scene_document2d_entity(p->projection,cue->emitter,&next[i].emitter);
        if (r!=HENKA_SUCCESS) break;
        next[i].cue=*cue;
    }
    if (r!=HENKA_SUCCESS) {henka_free(next);return r;}
    p->cues=next;p->cue_count=count;p->audio=audio;
    return HENKA_SUCCESS;
}

henka_result henka_play2d_get_gameplay_report(const henka_play2d* p,henka_play2d_gameplay_report* out)
{
    if (!p || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=p->gameplay;return HENKA_SUCCESS;
}

static bool play_audio_matches(const henka_play2d* p,const henka_play2d_audio_cue* cue,
    const henka_play2d_status* next,size_t events,
    const henka_document2d_animation_status* actors,const henka_play2d_controller_status* controllers)
{
    if (cue->event==HENKA_PLAY2D_AUDIO_PLAYER_TRIGGER)
    {
        for (size_t i=0;i<events;++i)
            if (p->next_events[i].kind==HENKA_PLAY2D_TRIGGER_BEGIN &&
                (!cue->event_id || p->next_events[i].cell_id==cue->event_id)) return true;
    }
    else if (cue->event==HENKA_PLAY2D_AUDIO_GRAPH_ENTRY)
    {
        if (cue->source==next->player)
            return next->animation_step.transitioned &&
                (!cue->event_id || next->animation.state_id==cue->event_id);
        for (size_t i=0;i<p->projection->actor_count;++i)
            if (actors[i].object==cue->source)
                return actors[i].step.transitioned && (!cue->event_id || actors[i].animation.state_id==cue->event_id);
    }
    else if (cue->event==HENKA_PLAY2D_AUDIO_NAV_ARRIVAL)
    {
        const size_t i=play_find_controller(p,cue->source);
        return i!=SIZE_MAX && p->controllers[i].status.navigation.state==HENKA_PLAY2D_NAV_FOLLOWING &&
            controllers[i].navigation.state==HENKA_PLAY2D_NAV_ARRIVED;
    }
    else if (cue->event==HENKA_PLAY2D_AUDIO_CONTROLLER_TRIGGER)
    {
        const size_t i=play_find_controller(p,cue->source);
        if (i!=SIZE_MAX)
        {
            const document2d_controller_triggers* t=&p->controllers[i].triggers;
            for (size_t j=0;j<t->next_event_count;++j)
                if (t->next_events[j].kind==HENKA_PLAY2D_TRIGGER_BEGIN &&
                    (!cue->event_id || t->next_events[j].cell_id==cue->event_id)) return true;
        }
    }
    else if ((cue->event==HENKA_PLAY2D_AUDIO_BODY_CONTACT || cue->event==HENKA_PLAY2D_AUDIO_BODY_TRIGGER) && p->world)
    {
        const henka_world2d* w=&p->world->candidate;
        for (size_t i=0;i<w->event_count;++i)
        {
            const henka_world2d_event* e=&w->events[i];
            if (e->kind!=HENKA_WORLD2D_BEGIN ||
                e->contact.trigger!=(cue->event==HENKA_PLAY2D_AUDIO_BODY_TRIGGER)) continue;
            uint64_t other=0;
            if (e->contact.first_id==cue->source) other=e->contact.second_id;
            else if (e->contact.second_id==cue->source) other=e->contact.first_id;
            if (!other) continue;
            henka_scene_document_id object;
            if (play_contact_object(p,other,&object)==HENKA_SUCCESS &&
                (!cue->event_id || cue->event_id==object)) return true;
        }
    }
    return false;
}

static void play_gameplay_error(henka_play2d_gameplay_report* report,henka_result r)
{
    if (report->first_error==HENKA_SUCCESS && r!=HENKA_SUCCESS) report->first_error=r;
}

static void play_behavior_report(henka_play2d_gameplay_report* report,henka_result r,
    const henka_script_behavior_batch_report* batch)
{
    report->behavior_attempted+=batch->attempted;
    report->behavior_failed+=batch->failed;
    if (r!=HENKA_SUCCESS && !batch->failed) ++report->behavior_failed;
    play_gameplay_error(report,r!=HENKA_SUCCESS?r:batch->first_error);
}

henka_result henka_play2d_start_behaviors(henka_play2d* p)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (!p->owned_behaviors || p->owned_behavior_attempted || p->status.tick || p->dispatching)
        return HENKA_ERROR_INVALID_STATE;
    p->owned_behavior_attempted=true;p->dispatching=true;
    henka_play2d_gameplay_report report={0};
    henka_script_behavior_batch_report batch={0};
    henka_result r=henka_scene_behavior_runtime_dispatch(p->owned_behaviors,
        HENKA_SCRIPT_LIFECYCLE_CREATE,0.0f,0U,&batch);
    play_behavior_report(&report,r,&batch);
    if (report.first_error==HENKA_SUCCESS)
    {
        batch=(henka_script_behavior_batch_report){0};
        r=henka_scene_behavior_runtime_dispatch(p->owned_behaviors,
            HENKA_SCRIPT_LIFECYCLE_START,0.0f,0U,&batch);
        play_behavior_report(&report,r,&batch);
    }
    p->owned_behavior_started=report.first_error==HENKA_SUCCESS && !report.behavior_failed;
    p->gameplay=report;p->dispatching=false;
    return p->owned_behavior_started?HENKA_SUCCESS:
        (report.first_error!=HENKA_SUCCESS?report.first_error:HENKA_ERROR_INVALID_STATE);
}

static henka_result play_behavior_dispatch_signal(henka_play2d* p,uint64_t entity,
    henka_script_lifecycle_event event,float dt,uint64_t tick,uint32_t event_id,
    uint64_t source,uint64_t other,uint32_t type,henka_script_behavior_batch_report* batch)
{
    if (p->owned_behaviors)
        return henka_scene_behavior_runtime_dispatch_signal_for_entity(p->owned_behaviors,
            entity,event,dt,tick,event_id,source,other,type,batch);
    return henka_script_behavior_runtime_dispatch_signal_for_entity(p->behaviors,
        entity,event,dt,tick,event_id,source,other,type,batch);
}

static henka_result play_behavior_signal_budget(const henka_play2d* p,size_t player_events)
{
    if (!p->behaviors && !p->owned_behaviors) return HENKA_SUCCESS;
    size_t count=player_events;
    for (size_t i=0;i<p->controller_count;++i) count+=p->controllers[i].triggers.next_event_count;
    if (p->world)
        for (size_t i=0;i<p->world->candidate.event_count;++i)
        {
            const henka_world2d_contact* contact=&p->world->candidate.events[i].contact;
            if (play_body_signal_eligible(p,contact->first_id,contact->second_id)) ++count;
            if (play_body_signal_eligible(p,contact->second_id,contact->first_id)) ++count;
        }
    return count<=HENKA_PLAY2D_MAX_BEHAVIOR_SIGNALS?HENKA_SUCCESS:HENKA_ERROR_LIMIT;
}

static void play_dispatch_tile_signals(henka_play2d* p,henka_scene_document_id source,
    const henka_play2d_trigger_event* events,size_t count,henka_play2d_gameplay_report* report)
{
    const float dt=1.0f/(float)HENKA_PLAY2D_HZ;
    for (size_t i=0;i<count;++i)
    {
        henka_scene_document_id layer;int32_t x,y;
        henka_result r=henka_scene_document2d_tile_cell(p->projection,events[i].cell_id,&layer,&x,&y);
        if (r!=HENKA_SUCCESS) {++report->behavior_failed;play_gameplay_error(report,r);continue;}
        const henka_script_lifecycle_event event=events[i].kind==HENKA_PLAY2D_TRIGGER_BEGIN?
            HENKA_SCRIPT_LIFECYCLE_TRIGGER_ENTER:events[i].kind==HENKA_PLAY2D_TRIGGER_STAY?
            HENKA_SCRIPT_LIFECYCLE_TRIGGER_STAY:HENKA_SCRIPT_LIFECYCLE_TRIGGER_EXIT;
        henka_script_behavior_batch_report batch={0};
        r=play_behavior_dispatch_signal(p,source,event,
            dt,report->tick,0,source,layer,0,&batch);
        play_behavior_report(report,r,&batch);
    }
}

static void play_dispatch_body_signal(henka_play2d* p,const henka_world2d_event* e,
    uint64_t source,uint64_t other,henka_play2d_gameplay_report* report)
{
    if (!play_body_signal_eligible(p,source,other)) return;
    henka_scene_document_id object;
    henka_result r=play_contact_object(p,other,&object);
    if (r!=HENKA_SUCCESS) {++report->behavior_failed;play_gameplay_error(report,r);return;}
    const henka_script_lifecycle_event event=e->contact.trigger?
        (e->kind==HENKA_WORLD2D_BEGIN?HENKA_SCRIPT_LIFECYCLE_TRIGGER_ENTER:
         e->kind==HENKA_WORLD2D_STAY?HENKA_SCRIPT_LIFECYCLE_TRIGGER_STAY:HENKA_SCRIPT_LIFECYCLE_TRIGGER_EXIT):
        (e->kind==HENKA_WORLD2D_BEGIN?HENKA_SCRIPT_LIFECYCLE_COLLISION_ENTER:
         e->kind==HENKA_WORLD2D_STAY?HENKA_SCRIPT_LIFECYCLE_COLLISION_STAY:HENKA_SCRIPT_LIFECYCLE_COLLISION_EXIT);
    henka_script_behavior_batch_report batch={0};
    r=play_behavior_dispatch_signal(p,source,event,
        1.0f/(float)HENKA_PLAY2D_HZ,report->tick,0,source,object,(uint32_t)e->kind,&batch);
    play_behavior_report(report,r,&batch);
}

static void play_dispatch_gameplay(henka_play2d* p,const bool* fire)
{
    henka_play2d_gameplay_report report={0};report.tick=p->status.tick;
    p->dispatching=true;
    if (p->behaviors || p->owned_behaviors)
    {
        henka_script_behavior_batch_report batch={0};
        const float dt=1.0f/(float)HENKA_PLAY2D_HZ;
        henka_result r=p->owned_behaviors?
            henka_scene_behavior_runtime_dispatch(p->owned_behaviors,
                HENKA_SCRIPT_LIFECYCLE_FIXED_UPDATE,dt,report.tick,&batch):
            henka_script_behavior_runtime_dispatch_all(p->behaviors,
                HENKA_SCRIPT_LIFECYCLE_FIXED_UPDATE,dt,report.tick,&batch);
        play_behavior_report(&report,r,&batch);
        play_dispatch_tile_signals(p,p->status.player,p->events,p->event_count,&report);
        for (size_t i=0;i<p->controller_count;++i)
        {
            const document2d_play_controller* actor=&p->controllers[i];
            play_dispatch_tile_signals(p,actor->status.object,actor->triggers.events,actor->triggers.event_count,&report);
        }
        if (p->world)
            for (size_t i=0;i<p->world->committed.event_count;++i)
            {
                const henka_world2d_event* e=&p->world->committed.events[i];
                play_dispatch_body_signal(p,e,e->contact.first_id,e->contact.second_id,&report);
                play_dispatch_body_signal(p,e,e->contact.second_id,e->contact.first_id,&report);
            }
        if (p->owned_behaviors)
        {
            batch=(henka_script_behavior_batch_report){0};
            r=henka_scene_behavior_runtime_dispatch_events(p->owned_behaviors,&batch);
            play_behavior_report(&report,r,&batch);
        }
    }
    for (size_t i=0;i<p->cue_count;++i)
    {
        if (!fire[i]) continue;
        document2d_play_audio_cue* cue=&p->cues[i];++report.audio_attempted;
        henka_result r;
        if (henka_audio_voice_is_valid(p->audio,cue->voice))
            r=henka_audio_voice_restart(p->audio,cue->voice);
        else r=henka_audio_voice_play(p->audio,p->projection->scene,cue->emitter,
            cue->cue.clip,&cue->cue.voice,&cue->voice);
        if (r!=HENKA_SUCCESS) {++report.audio_failed;play_gameplay_error(&report,r);}
    }
    p->gameplay=report;p->dispatching=false;
}

henka_result henka_play2d_step_with_inputs(henka_play2d* p,henka_controller2d_input input,
    const henka_play2d_controller_input* controller_inputs,size_t controller_count,
    const henka_play2d_animation_input* animation_inputs,size_t animation_count)
{
    if (!p) return HENKA_ERROR_INVALID_ARGUMENT;
    if (p->dispatching || (p->owned_behaviors && !p->owned_behavior_started)) return HENKA_ERROR_INVALID_STATE;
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
    const bool coupled=p->world && p->world->coupled;
    const henka_vec2 start=planar.position;
    henka_scene_frame2d_pose_update poses[HENKA_SCENE_FRAME2D_MAX_POSES];
    henka_play2d_controller_status controller_statuses[HENKA_PLAY2D_MAX_CONTROLLERS];
    henka_physics2d_linear_motion motions[HENKA_PLAY2D_MAX_CONTROLLERS+1U];
    size_t world_poses=0U;
    for (unsigned attempt=0;attempt<(coupled?2U:1U);++attempt)
    {
        next=p->status;planar.position=start;
        henka_vec2 carry;
        r=play_start_support(p,0,&p->authored.controller,input.drop_through,&next.controller,&carry);
        if (r!=HENKA_SUCCESS) return r;
        r=coupled?
            henka_controller2d_step_linear(&p->authored.controller,p->projection->tile_boxes,
                p->projection->tile_box_count,input,dt,&planar.position,&next.controller,&next.motion):
            henka_controller2d_step(&p->authored.controller,p->projection->tile_boxes,
                p->projection->tile_box_count,input,dt,&planar.position,&next.controller,&next.motion);
        if (r!=HENKA_SUCCESS) return r;
        planar.position.x+=carry.x;planar.position.y+=carry.y;next.motion.position=planar.position;
        transform.position.x=planar.position.x;transform.position.y=planar.position.y;
        next.animation_flags=play_flags(&next.controller,&next.motion,p->authored.controller.mode);
        r=play_controller_candidates(p,controller_inputs,controller_count,controller_statuses,poses);
        if (r!=HENKA_SUCCESS) return r;
        if (coupled)
        {
            r=play_resolve_coupled(p,input,controller_inputs,controller_count,attempt!=0U,
                &next,controller_statuses,&transform,poses,motions);
            if (r!=HENKA_SUCCESS) return r;
            planar.position=next.motion.position;
        }
        r=play_world_candidate(p,coupled?motions:NULL,poses+p->controller_count,&world_poses);
        if (r==HENKA_SUCCESS) break;
        if (!coupled || attempt || r!=HENKA_ERROR_LIMIT) return r;
        /* A jammed push cannot consume forces or publish any actor state.
         * Retry once from the same committed state with dynamics blocking. */
    }
    if (r!=HENKA_SUCCESS) return r;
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
    const bool effect_now=p->camera_effect_pending &&
        next.tick+1U-p->camera_effect_start<p->camera_effect.duration_ticks;
    if (p->authored.follow_camera || p->authored.camera_profile_enabled ||
        effect_now || p->camera_effect_visible)
    {
        const henka_camera2d_profile profile=p->authored.camera_profile_enabled?p->authored.camera_profile:
            (henka_camera2d_profile){.follow={{1,1},0.1f,8}};
        r=henka_camera2d_apply_profile(&p->continuous_camera,p->viewport,&profile,p->authored.follow_camera,
            planar.position,next.controller.velocity,dt,&continuous,&camera);
        if (r==HENKA_SUCCESS && effect_now)
            r=henka_camera2d_effect_sample(&continuous,p->viewport,&profile,&p->camera_effect,
                next.tick+1U-p->camera_effect_start,&camera);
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
    henka_document2d_animation_status actor_statuses[HENKA_SCENE_DOCUMENT2D_MAX_ANIMATED_SPRITES];
    henka_scene_frame2d_sprite_update actor_updates[HENKA_SCENE_FRAME2D_MAX_SPRITES];
    r=play_controller_trigger_candidates(p,controller_statuses);
    if (r!=HENKA_SUCCESS) return r;
    size_t update_count;
    r=play_prepare_actor_appearances(p,animation_inputs,animation_count,controller_statuses,actor_statuses,
        actor_updates,&update_count);
    if (r!=HENKA_SUCCESS) return r;
    r=play_behavior_signal_budget(p,events);
    if (r!=HENKA_SUCCESS) return r;
    size_t pose_count=p->controller_count+world_poses;
    henka_light2d_frame lighting;
    r=play_attachment_candidates(p,&transform,poses,&pose_count,&lighting);
    if (r!=HENKA_SUCCESS) return r;
    henka_particle2d_birth_origin births[HENKA_SCENE_DOCUMENT2D_MAX_EMITTERS];
    r=play_particle_candidate(p,next.tick+1U,events,&next.animation_step,active,epochs,poses,pose_count,births);
    if (r!=HENKA_SUCCESS) return r;
    bool fire[HENKA_PLAY2D_MAX_AUDIO_CUES]={0};
    for (size_t i=0;i<p->cue_count;++i)
        fire[i]=play_audio_matches(p,&p->cues[i].cue,&next,events,actor_statuses,controller_statuses);
    r=henka_scene_apply_2d_frame_with_poses(scene,p->entity,&transform,&sprite,follow,actor_updates,
        update_count,poses,pose_count);
    if (r!=HENKA_SUCCESS) return r;
    if (p->world) p->world->committed=p->world->candidate;
    if (p->projection->lighting) *p->projection->lighting=lighting;
    for (size_t i=0;i<p->controller_count;++i)
    {
        p->controllers[i].status=controller_statuses[i];
        play_publish_controller_triggers(&p->controllers[i].triggers);
    }
    uint64_t* old_overlaps=p->overlaps;
    p->overlaps=p->next_overlaps;p->next_overlaps=old_overlaps;p->overlap_count=overlaps;
    henka_play2d_trigger_event* old_events=p->events;
    p->events=p->next_events;p->next_events=old_events;p->event_count=events;
    ++next.tick;
    document2d_publish_actors(p->projection,actor_statuses);
    for (size_t i=0;i<p->projection->emitter_count;++i)
    {
        document2d_emitter* e=&p->projection->emitters[i];
        e->active=active[i];e->epoch=epochs[i];
        if (births[i].valid) e->history[births[i].group%e->history_capacity]=births[i];
    }
    p->projection->particle_tick=next.tick;
    p->continuous_camera=continuous;
    p->camera_effect_visible=effect_now;
    if (effect_now)
    {
        p->committed_camera_effect=p->camera_effect;
        p->committed_camera_effect_start=p->camera_effect_start;
    }
    else p->camera_effect_pending=false;
    p->status=next;
    play_dispatch_gameplay(p,fire);
    return HENKA_SUCCESS;
}

henka_result henka_play2d_step_with_animation_inputs(henka_play2d* p,henka_controller2d_input input,
    const henka_play2d_animation_input* animations,size_t count)
{
    return henka_play2d_step_with_inputs(p,input,NULL,0U,animations,count);
}

henka_result henka_play2d_step(henka_play2d* p,henka_controller2d_input input)
{
    return henka_play2d_step_with_inputs(p,input,NULL,0U,NULL,0U);
}
