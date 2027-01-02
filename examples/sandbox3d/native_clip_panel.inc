/* Clip slots belong to the native authoring object. The ruler shows the
 * selected slot's bone track; playback borrows immutable slot contents. */
static uint32_t sandbox3d_clip_display_tick(const henka_skeletal_player* player)
{
    const uint64_t duration=henka_skeletal_clip_get_duration(player->active);
    const uint64_t phase=player->active_phase;
    return (uint32_t)(player->active_mode==HENKA_SKELETAL_PING_PONG && phase>duration?
        2U*duration-phase:phase);
}

static henka_result sandbox3d_clip_asset_path(henka_engine* engine,const char* name,char** out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    *out=NULL;
    const size_t n=strlen(name);
    if (!n || n>40U) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<n;++i)
    {
        const char c=name[i];
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || c=='_'))
            return HENKA_ERROR_INVALID_ARGUMENT;
    }
    char relative[80];
    const int written=snprintf(relative,sizeof(relative),"animations/%s.hclip",name);
    if (written<0 || (size_t)written>=sizeof(relative)) return HENKA_ERROR_LIMIT;
    return henka_path_resolve_confined(henka_engine_get_user_data_base_path(engine),relative,out);
}

static bool sandbox3d_clip_parse_slot(const char* text, size_t* out)
{
    if (!text || !text[0] || !out) return false;
    size_t value = 0U;
    for (const char* p = text; *p; ++p)
    {
        if (*p < '0' || *p > '9') return false;
        const size_t digit = (size_t)(*p - '0');
        if (value > (SIZE_MAX - digit) / 10U) return false;
        value = value * 10U + digit;
    }
    if (!value) return false;
    *out = value - 1U;
    return true;
}

static void sandbox3d_clip_set_tick(sandbox3d_state* state,uint32_t tick)
{
    (void)snprintf(state->native_clip_tick,sizeof(state->native_clip_tick),"%u",(unsigned)tick);
}

static void sandbox3d_clip_seek(sandbox3d_state* state,sandbox3d_authoring_object* object,uint32_t tick)
{
    const henka_result r=sandbox3d_authoring_object_start_animation(object,tick,HENKA_SKELETAL_CLAMP,false);
    if (r==HENKA_SUCCESS)
    {
        sandbox3d_clip_set_tick(state,tick);
        sandbox3d_rig_load_form(state,object);
    }
    sandbox3d_rig_result(state,"Clip seek",r);
}

static void sandbox3d_draw_native_clip(henka_engine* engine,sandbox3d_state* state,
    henka_ui_rect viewport)
{
    if (state->native_rig_drag_active) return;
    sandbox3d_authoring_object* object=state->authoring_object;
    const henka_skeleton* rig=sandbox3d_authoring_object_get_rig(object);
    if (!rig || !rig->count) return;
    const henka_skeletal_clip* clip=sandbox3d_authoring_object_get_clip(object);
    const bool playing=sandbox3d_authoring_object_animation_playing(object);
    const size_t slot=sandbox3d_authoring_object_get_clip_slot(object);
    henka_skeletal_player cursor = {0};
    const bool have_player=sandbox3d_authoring_object_get_animation_player(object,&cursor)==HENKA_SUCCESS;
    const bool fading=have_player && cursor.incoming;
    if (state->native_clip_slot_seen!=slot)
    {
        state->native_clip_slot_seen=slot;
        state->native_clip_confirm_discard=false;
        (void)snprintf(state->native_clip_duration,sizeof(state->native_clip_duration),"%u",
            (unsigned)(clip?henka_skeletal_clip_get_duration(clip):1000U));
        (void)snprintf(state->native_clip_name,sizeof(state->native_clip_name),"clip_%zu",slot+1U);
        sandbox3d_clip_set_tick(state,have_player?sandbox3d_clip_display_tick(&cursor):0U);
    }
    if (sandbox3d_rig_button(state,viewport,"native_clip_expand",
        playing?"Animation Clip (playing)":state->native_clip_expanded?
        "Animation Clip (collapse)":"Animation Clip (expand)") && !playing)
    {
        state->native_clip_expanded=!state->native_clip_expanded;
        state->native_clip_confirm_discard=false;
    }
    if (!state->native_clip_expanded && !playing && !fading) return;
    char slot_label[96];
    const size_t slots = sandbox3d_authoring_object_get_clip_slot_count(object);
    (void)snprintf(slot_label,sizeof(slot_label),"Clip slot %zu / %zu (%s)",slot+1U,
        slots,clip?"occupied":"empty");
    sandbox3d_rig_label(state,viewport,slot_label);
    if (!playing && !fading)
    {
        /* Paginate presentation, not the underlying library. */
        const size_t first = slot - slot % 8U;
        const size_t end = slots - first > 8U ? first + 8U : slots;
        if (first && sandbox3d_rig_button(state,viewport,"native_clip_page_previous","Previous Clip Slots"))
        {
            const henka_result r = sandbox3d_authoring_object_select_clip_slot(object,first-8U);
            if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
            sandbox3d_rig_result(state,"Previous clip slots",r);
            return;
        }
        if (end < slots && sandbox3d_rig_button(state,viewport,"native_clip_page_next","Next Clip Slots"))
        {
            const henka_result r = sandbox3d_authoring_object_select_clip_slot(object,end);
            if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
            sandbox3d_rig_result(state,"Next clip slots",r);
            return;
        }
        if (sandbox3d_rig_button(state,viewport,"native_clip_append_slot","Add Empty Clip Slot"))
        {
            henka_result r = sandbox3d_authoring_object_append_clip_slot(object);
            if (r==HENKA_SUCCESS) r = sandbox3d_authoring_object_select_clip_slot(object,slots);
            if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
            sandbox3d_rig_result(state,"Add / select clip slot",r);
            return;
        }
        for (size_t i=first;i<end;++i)
        {
            char id[40],label[64];
            (void)snprintf(id,sizeof(id),"native_clip_slot_%zu",i);
            (void)snprintf(label,sizeof(label),"%sSlot %zu: %s",i==slot?"> ":"",i+1U,
                sandbox3d_authoring_object_get_clip_at(object,i)?"clip":"empty");
            if (sandbox3d_rig_button(state,viewport,id,label) && i!=slot)
            {
                const henka_result r=sandbox3d_authoring_object_select_clip_slot(object,i);
                if (r==HENKA_SUCCESS) sandbox3d_rig_load_form(state,object);
                sandbox3d_rig_result(state,"Select clip slot",r);
                return;
            }
        }
    }
    bool startup_enabled=false;
    size_t startup_slot=0U;
    henka_skeletal_playback startup_mode=HENKA_SKELETAL_CLAMP;
    if(sandbox3d_authoring_object_get_startup_clip(object,&startup_enabled,&startup_slot,&startup_mode)==HENKA_SUCCESS)
    {
        const char* modes[]={"Once","Loop","Ping-pong"};
        if(startup_enabled)
            (void)snprintf(slot_label,sizeof(slot_label),"Gameplay Start: slot %zu (%s)",startup_slot+1U,modes[(unsigned)startup_mode]);
        else
            (void)snprintf(slot_label,sizeof(slot_label),"Gameplay Start: Off");
        sandbox3d_rig_label(state,viewport,slot_label);
        if(!playing && !fading)
        {
            if(startup_enabled && sandbox3d_rig_button(state,viewport,"native_clip_startup_disable","Disable Gameplay Start"))
            {
                sandbox3d_rig_result(state,"Disable gameplay start",sandbox3d_authoring_object_set_startup_clip(
                    object,false,0U,HENKA_SKELETAL_CLAMP));
                return;
            }
            if(clip && sandbox3d_authoring_object_skin_binding_is_current(object) &&
                (!startup_enabled || startup_slot!=slot) &&
                sandbox3d_rig_button(state,viewport,"native_clip_startup_use","Use Selected Clip at Gameplay Start"))
            {
                sandbox3d_rig_result(state,"Set gameplay start",sandbox3d_authoring_object_set_startup_clip(
                    object,true,slot,startup_enabled?startup_mode:HENKA_SKELETAL_LOOP));
                return;
            }
            if(startup_enabled && sandbox3d_rig_button(state,viewport,"native_clip_startup_mode","Cycle Gameplay Playback Mode"))
            {
                const henka_skeletal_playback next=(henka_skeletal_playback)(((unsigned)startup_mode+1U)%3U);
                sandbox3d_rig_result(state,"Gameplay playback mode",sandbox3d_authoring_object_set_startup_clip(
                    object,true,startup_slot,next));
                return;
            }
        }
    }
    if (playing && sandbox3d_rig_button(state,viewport,"native_clip_pause","Pause Clip"))
    {
        const henka_result r=sandbox3d_authoring_object_pause_animation(object);
        henka_skeletal_player p = {0};
        if (r==HENKA_SUCCESS && sandbox3d_authoring_object_get_animation_player(object,&p)==HENKA_SUCCESS)
        {
            sandbox3d_clip_set_tick(state,sandbox3d_clip_display_tick(&p));
            sandbox3d_rig_load_form(state,object);
        }
        sandbox3d_rig_result(state,"Pause",r);
        return;
    }
    if (state->modeling_operator.active ||
        (sandbox3d_authoring_object_has_preview(object) && !sandbox3d_authoring_object_has_skin_preview(object)))
    {
        sandbox3d_rig_label(state,viewport,"Finish the active modeling preview first.");
        return;
    }
    if (fading)
    {
        (void)snprintf(slot_label,sizeof(slot_label),"Transition: %llu / %llu ms",
            (unsigned long long)cursor.fade_elapsed,(unsigned long long)cursor.fade_duration);
        sandbox3d_rig_label(state,viewport,slot_label);
        if (!playing && sandbox3d_rig_button(state,viewport,"native_clip_resume_fade","Resume Transition"))
            sandbox3d_rig_result(state,"Resume transition",sandbox3d_authoring_object_resume_animation(object));
        if (sandbox3d_rig_button(state,viewport,"native_clip_cancel_fade","Cancel Transition / Restore Rest"))
            sandbox3d_rig_result(state,"Cancel transition",sandbox3d_authoring_object_cancel_preview(object));
        return;
    }
    if (have_player && clip)
    {
        sandbox3d_rig_field(state,viewport,"native_clip_target","Target slot",state->native_clip_target,sizeof(state->native_clip_target));
        sandbox3d_rig_field(state,viewport,"native_clip_fade","Fade ms",state->native_clip_fade,sizeof(state->native_clip_fade));
        if (sandbox3d_rig_button(state,viewport,"native_clip_crossfade","Crossfade to Target Slot"))
        {
            size_t target;
            uint32_t duration;
            const henka_result r=sandbox3d_clip_parse_slot(state->native_clip_target,&target) &&
                sandbox3d_rig_uint(state->native_clip_fade,&duration)?
                sandbox3d_authoring_object_crossfade_clip(object,target,state->native_clip_mode,0U,duration):
                HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_rig_result(state,"Crossfade",r);
            return;
        }
    }
    if (!playing)
    {
        sandbox3d_rig_field(state,viewport,"native_clip_name","Clip file",state->native_clip_name,sizeof(state->native_clip_name));
        sandbox3d_rig_label(state,viewport,"Files: user data / animations / name.hclip");
    }
    if (!clip)
    {
        sandbox3d_rig_field(state,viewport,"native_clip_duration","Duration ms",state->native_clip_duration,sizeof(state->native_clip_duration));
        if (sandbox3d_rig_button(state,viewport,"native_clip_create","Create Clip"))
        {
            uint32_t duration;
            const henka_result r=sandbox3d_rig_uint(state->native_clip_duration,&duration)?
                sandbox3d_authoring_object_create_clip(object,duration):HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_rig_result(state,"Create clip",r);
        }
        if (sandbox3d_rig_button(state,viewport,"native_clip_load","Load Matching Clip File"))
        {
            char* path=NULL;
            henka_result r=sandbox3d_clip_asset_path(engine,state->native_clip_name,&path);
            if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_load_clip(object,path);
            henka_free(path);
            sandbox3d_rig_result(state,"Load clip",r);
            if (r==HENKA_SUCCESS)
                (void)snprintf(state->native_clip_duration,sizeof(state->native_clip_duration),"%u",
                    (unsigned)henka_skeletal_clip_get_duration(sandbox3d_authoring_object_get_clip(object)));
        }
        return;
    }
    const uint32_t duration=henka_skeletal_clip_get_duration(clip);
    const size_t count=henka_skeletal_clip_get_key_count(clip);
    char label[144];
    (void)snprintf(label,sizeof(label),"Clip: %u ms, %zu keys",(unsigned)duration,count);
    sandbox3d_rig_label(state,viewport,label);
    henka_skeletal_player player = {0};
    const bool has_cursor=sandbox3d_authoring_object_get_animation_player(object,&player)==HENKA_SUCCESS;
    const uint32_t shown=has_cursor?sandbox3d_clip_display_tick(&player):0U;
    if (has_cursor)
    {
        (void)snprintf(label,sizeof(label),"Visible sample: %u ms (%s)",(unsigned)shown,player.playing?"playing":"paused");
        sandbox3d_rig_label(state,viewport,label);
    }
    const bool current=sandbox3d_authoring_object_skin_binding_is_current(object);
    if (!current) sandbox3d_rig_label(state,viewport,"Bind the current rest mesh to preview the clip.");
    const uint32_t selected=state->native_rig_joint<rig->count?state->native_rig_joint:0U;
    (void)snprintf(label,sizeof(label),"Bone track: %s",rig->bones[selected].name);
    sandbox3d_rig_label(state,viewport,label);
    bool buckets[128]={0};
    uint32_t tick=0U;
    const bool tick_valid=sandbox3d_rig_uint(state->native_clip_tick,&tick) && tick<=duration;
    size_t track_count=0U;
    bool have_previous=false,have_next=false,has_key=false;
    uint32_t previous=0U,next=0U;
    size_t first = 0U, end = 0U;
    if (henka_skeletal_clip_get_track_range(clip,selected,&first,&end)==HENKA_SUCCESS)
    {
        track_count=end-first;
        if (track_count)
        {
            /* Visual buckets are presentation resolution, not stored-key limits.
             * Query each bucket by lower bound instead of walking every key. */
            for (size_t b=0U;b<128U;++b)
            {
                const uint32_t start=(uint32_t)(((uint64_t)b*duration+126U)/127U);
                size_t index = 0U;
                henka_skeletal_key key = {0};
                if (henka_skeletal_clip_lower_bound(clip,selected,start,&index)==HENKA_SUCCESS &&
                    index<end && henka_skeletal_clip_get_key(clip,index,&key)==HENKA_SUCCESS)
                    buckets[b]=((uint64_t)key.tick*127U)/duration==b;
            }
            size_t index = 0U;
            henka_skeletal_key key = {0};
            if (tick_valid && henka_skeletal_clip_lower_bound(clip,selected,tick,&index)==HENKA_SUCCESS)
            {
                if (index>first && henka_skeletal_clip_get_key(clip,index-1U,&key)==HENKA_SUCCESS)
                {previous=key.tick;have_previous=true;}
                if (index<end && henka_skeletal_clip_get_key(clip,index,&key)==HENKA_SUCCESS)
                {
                    has_key=key.tick==tick;
                    if (has_key) ++index;
                    if (index<end && henka_skeletal_clip_get_key(clip,index,&key)==HENKA_SUCCESS)
                    {next=key.tick;have_next=true;}
                }
            }
        }
    }
    henka_ui_rect row;
    if (sandbox3d_details_flow_next_row(state,viewport,44.0f,1U,&row) && row.width>=150.0f)
    {
        const henka_ui_rect bar={row.x+4.0f,row.y+4.0f,row.width-8.0f,30.0f};
        (void)henka_ui_overlay_rect(state->ui,bar,(henka_vec4){0.08f,0.10f,0.13f,1});
        for (size_t i=0U;i<=4U;++i)
        {
            const float x=bar.x+(bar.width-1.0f)*(float)i*0.25f;
            (void)henka_ui_overlay_line(state->ui,(henka_vec2){x,bar.y},
                (henka_vec2){x,bar.y+bar.height},1.0f,(henka_vec4){0.25f,0.28f,0.33f,1});
        }
        for (size_t i=0U;i<128U;++i)
            if (buckets[i])
            {
                const float x=bar.x+(bar.width-3.0f)*(float)i/127.0f;
                (void)henka_ui_overlay_rect(state->ui,(henka_ui_rect){x,bar.y+7.0f,3.0f,16.0f},
                    (henka_vec4){0.90f,0.65f,0.23f,1});
            }
        if (has_cursor || tick_valid)
        {
            const uint32_t ruler_cursor=has_cursor?shown:tick;
            const float x=bar.x+(bar.width-2.0f)*(float)((double)ruler_cursor/duration);
            (void)henka_ui_overlay_rect(state->ui,(henka_ui_rect){x,bar.y,2.0f,bar.height},
                (henka_vec4){0.25f,0.78f,1.0f,1});
        }
        const henka_vec2 mouse=henka_ui_get_mouse_position(state->ui);
        const bool inside=henka_ui_rect_contains(bar,mouse);
        henka_ui_interaction_state interaction={0};
        (void)henka_ui_custom_interaction(state->ui,"native_clip_ruler",inside,!playing && current,&interaction);
        if (inside && interaction.released && !playing && current)
        {
            const double fraction=fmin(1.0,fmax(0.0,((double)mouse.x-bar.x)/bar.width));
            sandbox3d_clip_seek(state,object,(uint32_t)floor(fraction*duration+0.5));
            return;
        }
    }
    (void)snprintf(label,sizeof(label),"%zu keys on selected bone; click ruler to seek",track_count);
    sandbox3d_rig_label(state,viewport,label);
    if (playing) return;
    if (sandbox3d_rig_button(state,viewport,"native_contact_expand",
        state->native_contact_expanded?"Contact Intent (collapse)":"Contact Intent (expand)"))
        state->native_contact_expanded=!state->native_contact_expanded;
    if (state->native_contact_expanded)
    {
        (void)snprintf(label,sizeof(label),"%zu intervals; metadata only, not foot locking",
            henka_skeletal_clip_get_contact_count(clip));
        sandbox3d_rig_label(state,viewport,label);
        sandbox3d_rig_field(state,viewport,"native_contact_index","Interval # (1+)",state->native_contact_index,sizeof(state->native_contact_index));
        if (sandbox3d_rig_button(state,viewport,"native_contact_read","Read Contact Interval"))
        {
            size_t index=0U;henka_skeletal_contact c = {0};
            henka_result r=sandbox3d_clip_parse_slot(state->native_contact_index,&index)?
                henka_skeletal_clip_get_contact(clip,index,&c):HENKA_ERROR_INVALID_ARGUMENT;
            if (r==HENKA_SUCCESS)
            {
                state->native_rig_joint=c.effector;
                sandbox3d_rig_load_form(state,object);
                (void)snprintf(state->native_contact_root,sizeof(state->native_contact_root),"%u",(unsigned)c.root);
                (void)snprintf(state->native_contact_start,sizeof(state->native_contact_start),"%u",(unsigned)c.start);
                (void)snprintf(state->native_contact_end,sizeof(state->native_contact_end),"%u",(unsigned)c.end);
                (void)snprintf(state->native_contact_sole,sizeof(state->native_contact_sole),"%.9g,%.9g,%.9g",
                    (double)c.sole.x,(double)c.sole.y,(double)c.sole.z);
                (void)snprintf(state->native_contact_weight,sizeof(state->native_contact_weight),"%.9g",(double)c.weight);
            }
            sandbox3d_rig_result(state,"Read contact",r);
            return;
        }
        sandbox3d_rig_label(state,viewport,"Selected bone is effector; root must be ancestor.");
        sandbox3d_rig_field(state,viewport,"native_contact_root","Chain root index",state->native_contact_root,sizeof(state->native_contact_root));
        sandbox3d_rig_field(state,viewport,"native_contact_start","Start ms (inclusive)",state->native_contact_start,sizeof(state->native_contact_start));
        sandbox3d_rig_field(state,viewport,"native_contact_end","End ms (exclusive)",state->native_contact_end,sizeof(state->native_contact_end));
        sandbox3d_rig_field(state,viewport,"native_contact_sole","Sole local X,Y,Z",state->native_contact_sole,sizeof(state->native_contact_sole));
        sandbox3d_rig_field(state,viewport,"native_contact_weight","Weight (0,1]",state->native_contact_weight,sizeof(state->native_contact_weight));
        if (sandbox3d_rig_button(state,viewport,"native_contact_add","Add Contact Interval"))
        {
            henka_skeletal_contact c={0};c.effector=selected;
            const bool valid=sandbox3d_rig_uint(state->native_contact_root,&c.root) &&
                sandbox3d_rig_uint(state->native_contact_start,&c.start) &&
                sandbox3d_rig_uint(state->native_contact_end,&c.end) &&
                sandbox3d_parse_modifier_vector(state->native_contact_sole,&c.sole) &&
                sandbox3d_sculpt_parse(state->native_contact_weight,&c.weight);
            const henka_result r=valid?sandbox3d_authoring_object_add_clip_contact(object,&c):HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_rig_result(state,"Add contact",r);return;
        }
        if (sandbox3d_rig_button(state,viewport,"native_contact_remove","Remove Selected Bone / Start"))
        {
            uint32_t start=0U;
            const henka_result r=sandbox3d_rig_uint(state->native_contact_start,&start)?
                sandbox3d_authoring_object_remove_clip_contact(object,selected,start):HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_rig_result(state,"Remove contact",r);return;
        }
    }
    if (sandbox3d_rig_button(state,viewport,"native_clip_save","Save / Replace Clip File"))
    {
        char* path=NULL;
        henka_result r=sandbox3d_clip_asset_path(engine,state->native_clip_name,&path);
        if (r==HENKA_SUCCESS) r=henka_path_ensure_parent_directory(path);
        if (r==HENKA_SUCCESS) r=sandbox3d_authoring_object_save_clip(object,path);
        henka_free(path);
        sandbox3d_rig_result(state,"Save clip",r);
    }
    if (sandbox3d_rig_button(state,viewport,"native_clip_discard",
        state->native_clip_confirm_discard?"Confirm discard clip draft":"Discard Clip Draft"))
    {
        if (!state->native_clip_confirm_discard) state->native_clip_confirm_discard=true;
        else
        {
            const henka_result r=sandbox3d_authoring_object_discard_clip(object);
            state->native_clip_confirm_discard=false;
            sandbox3d_rig_result(state,"Discard draft",r);
            return;
        }
    }
    if (state->native_clip_confirm_discard &&
        sandbox3d_rig_button(state,viewport,"native_clip_keep","Keep Clip Draft"))
        state->native_clip_confirm_discard=false;
    sandbox3d_rig_field(state,viewport,"native_clip_duration","Duration ms",state->native_clip_duration,sizeof(state->native_clip_duration));
    if (sandbox3d_rig_button(state,viewport,"native_clip_set_duration","Set Clip Duration"))
    {
        uint32_t value;
        const henka_result r=sandbox3d_rig_uint(state->native_clip_duration,&value)?
            sandbox3d_authoring_object_set_clip_duration(object,value):HENKA_ERROR_INVALID_ARGUMENT;
        sandbox3d_rig_result(state,"Set duration",r);
        return;
    }
    sandbox3d_rig_field(state,viewport,"native_clip_tick","Key / seek ms",state->native_clip_tick,sizeof(state->native_clip_tick));
    uint32_t requested=0U;
    const bool valid=sandbox3d_rig_uint(state->native_clip_tick,&requested) && requested<=duration;
    if (current)
    {
        if (sandbox3d_rig_button(state,viewport,"native_clip_seek","Seek to Entered Time"))
        {
            if (valid) sandbox3d_clip_seek(state,object,requested);
            else sandbox3d_rig_result(state,"Seek",HENKA_ERROR_INVALID_ARGUMENT);
            return;
        }
        if (have_previous && sandbox3d_rig_button(state,viewport,"native_clip_prev_key","Seek Previous Key"))
        {sandbox3d_clip_seek(state,object,previous);return;}
        if (have_next && sandbox3d_rig_button(state,viewport,"native_clip_next_key","Seek Next Key"))
        {sandbox3d_clip_seek(state,object,next);return;}
        const char* modes[]={"Playback: Clamp","Playback: Loop","Playback: Ping-Pong"};
        if (sandbox3d_rig_button(state,viewport,"native_clip_mode",modes[state->native_clip_mode]))
            state->native_clip_mode=(henka_skeletal_playback)(((unsigned)state->native_clip_mode+1U)%3U);
        if (sandbox3d_rig_button(state,viewport,"native_clip_play","Play from Entered Time"))
        {
            const henka_result r=valid?sandbox3d_authoring_object_start_animation(object,requested,state->native_clip_mode,true):
                HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_rig_result(state,"Play clip",r);
            return;
        }
        if (has_cursor && sandbox3d_rig_button(state,viewport,"native_clip_resume","Resume Visible Sample"))
        {
            const henka_result r=sandbox3d_authoring_object_resume_animation(object);
            sandbox3d_rig_result(state,"Resume",r);
            return;
        }
    }
    if (sandbox3d_rig_button(state,viewport,"native_clip_interpolation",
        state->native_clip_step?"Key interpolation: Step":"Key interpolation: Linear"))
        state->native_clip_step=!state->native_clip_step;
    if (sandbox3d_rig_button(state,viewport,"native_clip_record","Record Visible Bone Pose at Entered Time"))
    {
        const henka_result r=valid?sandbox3d_authoring_object_record_clip_key(object,selected,requested,
            state->native_clip_step?HENKA_SKELETAL_STEP:HENKA_SKELETAL_LINEAR):HENKA_ERROR_INVALID_ARGUMENT;
        sandbox3d_rig_result(state,"Record key",r);
        return;
    }
    if (has_key)
    {
        if (sandbox3d_rig_button(state,viewport,"native_clip_delete_key","Delete Key at Entered Time"))
        {
            const henka_result r=valid?sandbox3d_authoring_object_remove_clip_key(object,selected,requested):
                HENKA_ERROR_INVALID_ARGUMENT;
            sandbox3d_rig_result(state,"Delete key",r);
            return;
        }
        sandbox3d_rig_field(state,viewport,"native_clip_move","Move to ms",state->native_clip_move,sizeof(state->native_clip_move));
        if (sandbox3d_rig_button(state,viewport,"native_clip_move_key","Retime Selected Key"))
        {
            uint32_t target=0U;
            henka_result r=HENKA_ERROR_INVALID_ARGUMENT;
            if (valid && sandbox3d_rig_uint(state->native_clip_move,&target))
            {
                r=sandbox3d_authoring_object_move_clip_key(object,selected,requested,target);
                if (r==HENKA_SUCCESS) sandbox3d_clip_set_tick(state,target);
            }
            sandbox3d_rig_result(state,"Retime key",r);
        }
    }
}
