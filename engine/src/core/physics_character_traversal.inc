/* Swept step and snap remain on the existing world candidate. Static
 * scenes retain their original pre-motion step path. With translating
 * kinematic geometry, resolve actual world motion first, then certify
 * a bounded residual step/snap against final, frozen obstacle poses.
 * Dynamic or rotating matching bodies and incident joints retain CCD. */
typedef struct physics_traversal_tick
{
    bool stepped;
    bool deferred;
    henka_vec3 velocity;
    henka_vec3 start;
    henka_vec3 delta;
} physics_traversal_tick;
typedef struct physics_traversal_hit
{
    bool hit;
    double fraction;
    size_t obstacle;
    henka_physics_contact contact;
} physics_traversal_hit;

static bool physics_traversal_allowed(const henka_physics_world* w,size_t at,bool kinematic)
{
    const henka_physics_body_record* b=&w->bodies[at];
    if (!b->active || !b->traversal.active || b->state.type!=HENKA_PHYSICS_BODY_DYNAMIC ||
        b->state.collider.shape!=HENKA_PHYSICS_SHAPE_CAPSULE || b->state.collider.is_trigger) return false;
    for (size_t i=0;i<w->joint_count;++i)
        if (w->joints[i].desc.body_a==b->state.id || w->joints[i].desc.body_b==b->state.id) return false;
    for (size_t i=0;i<w->body_capacity;++i)
    {
        const henka_physics_body_record* other=&w->bodies[i];
        if (i==at || !physics_ccd_pair(b,other) ||
            other->state.type==HENKA_PHYSICS_BODY_STATIC) continue;
        if (!kinematic || other->state.type!=HENKA_PHYSICS_BODY_KINEMATIC ||
            physics_angular_length(other->state.angular_velocity)>0) return false;
    }
    return true;
}

static henka_result physics_traversal_sweep(const henka_physics_world* w,size_t at,
    const henka_physics_body_state* pose,henka_vec3 delta,size_t* budget,physics_traversal_hit* out)
{
    *out=(physics_traversal_hit){0};
    henka_physics_body_state moving=*pose;
    moving.type=HENKA_PHYSICS_BODY_KINEMATIC;moving.linear_velocity=delta;
    moving.angular_velocity=(henka_vec3){0,0,0};
    for (size_t i=0;i<w->body_capacity;++i)
    {
        const henka_physics_body_record* obstacle=&w->bodies[i];
        if (i==at || !physics_ccd_pair(&w->bodies[at],obstacle) || obstacle->state.collider.is_trigger)
            continue;
        henka_physics_body_state frozen=obstacle->state;
        frozen.type=HENKA_PHYSICS_BODY_STATIC;
        bool supported,hit;double f;henka_physics_contact contact;
        henka_result r=physics_ccd_cast(&moving,&frozen,0,PHYSICS_CCD_MESH_OBSERVE,
            budget,&supported,&hit,&f,&contact);
        if (r!=HENKA_SUCCESS) return r;
        if (!supported) return HENKA_ERROR_INVALID_STATE;
        if (hit && contact.penetration>0.001f)
        {
            /* A substantially overlapped pose is not a certified step
             * starting point; ordinary contact recovery must handle it. */
            *out=(physics_traversal_hit){true,0,i,contact};return HENKA_SUCCESS;
        }
        r=physics_ccd_cast(&moving,&frozen,1,PHYSICS_CCD_MESH_BLOCK,
            budget,&supported,&hit,&f,&contact);
        if (r!=HENKA_SUCCESS) return r;
        if (!supported) return HENKA_ERROR_INVALID_STATE;
        if (!hit || physics_contact_dot(delta,contact.normal)<=1e-6) continue;
        if (!out->hit || f<out->fraction || (f==out->fraction && obstacle->state.id<out->contact.body_b))
            *out=(physics_traversal_hit){true,f,i,contact};
    }
    return HENKA_SUCCESS;
}

static bool physics_traversal_advance(henka_physics_body_state* pose,henka_vec3 delta,double fraction)
{
    return henka_physics_try_add_scaled_vec3(pose->transform.position,delta,fraction,&pose->transform.position) &&
        henka_physics_geometry_valid(pose->transform,pose->collider);
}

static bool physics_traversal_walkable(const physics_traversal_hit* hit,float slope)
{
    return hit->hit && hit->contact.penetration<=0.001f &&
        hit->contact.normal.y< -0.0001f && -hit->contact.normal.y+0.0001f>=slope;
}

static bool physics_traversal_observe_contact(henka_physics_world* w,size_t at,size_t obstacle,
    henka_physics_contact contact)
{
    /* Pair history uses slot traversal order. Preserve that orientation. */
    if (at>obstacle)
    {
        const henka_physics_body_id id=contact.body_a;
        contact.body_a=contact.body_b;contact.body_b=id;
        contact.normal=henka_vec3_scale(contact.normal,-1);
    }
    return physics_ccd_observe(w,contact);
}

static henka_result physics_traversal_observe_path(henka_physics_world* w,size_t at,
    henka_physics_body_state pose,const henka_vec3* ends,size_t count,size_t* budget)
{
    for (size_t segment=0;segment<count;++segment)
    {
        pose.type=HENKA_PHYSICS_BODY_KINEMATIC;
        if (!henka_physics_try_vec3((double)ends[segment].x-pose.transform.position.x,
            (double)ends[segment].y-pose.transform.position.y,(double)ends[segment].z-pose.transform.position.z,
            &pose.linear_velocity)) return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t i=0;i<w->body_capacity;++i)
        {
            const henka_physics_body_record* b=&w->bodies[i];
            if (i==at || !physics_ccd_pair(&w->bodies[at],b) || !b->state.collider.is_trigger) continue;
            henka_physics_body_state frozen=b->state;
            frozen.type=HENKA_PHYSICS_BODY_STATIC;
            bool supported,hit;double f;henka_physics_contact contact;
            const henka_result r=physics_ccd_cast(&pose,&frozen,1,PHYSICS_CCD_MESH_OBSERVE,
                budget,&supported,&hit,&f,&contact);
            if (r!=HENKA_SUCCESS) return r;
            if (!supported) return HENKA_ERROR_INVALID_STATE;
            if (hit && !physics_traversal_observe_contact(w,at,i,contact)) return HENKA_ERROR_OUT_OF_MEMORY;
        }
        pose.transform.position=ends[segment];
    }
    return HENKA_SUCCESS;
}

/* Try the same actual up/forward/down path for a full static step or
 * an unconsumed endpoint displacement. No pose is changed on refusal. */
static henka_result physics_traversal_step(henka_physics_world* w,size_t i,
    henka_vec3 delta,size_t* budget,bool* accepted,size_t* support)
{
    *accepted=false;
    henka_physics_body_record* b=&w->bodies[i];
    const henka_physics_traversal_request request=b->traversal;
    if (request.step_height<=0 || (delta.x==0 && delta.z==0)) return HENKA_SUCCESS;
    physics_traversal_hit ground;
    henka_result r=physics_traversal_sweep(w,i,&b->state,(henka_vec3){0,-0.01f,0},budget,&ground);
    if (r!=HENKA_SUCCESS) return r;
    if (!physics_traversal_walkable(&ground,request.slope_cosine)) return HENKA_SUCCESS;
    physics_traversal_hit direct;
    r=physics_traversal_sweep(w,i,&b->state,delta,budget,&direct);
    if (r!=HENKA_SUCCESS) return r;
    if (!direct.hit || direct.contact.penetration>0.001f ||
        physics_traversal_walkable(&direct,request.slope_cosine)) return HENKA_SUCCESS;
    henka_physics_body_state pose=b->state;
    const float skin=0.0002f;
    const henka_vec3 lift={0,request.step_height+skin,0};
    physics_traversal_hit ceiling;
    r=physics_traversal_sweep(w,i,&pose,lift,budget,&ceiling);
    if (r!=HENKA_SUCCESS) return r;
    if (ceiling.hit) return HENKA_SUCCESS;
    if (!physics_traversal_advance(&pose,lift,1)) return HENKA_ERROR_NUMERIC_RANGE;
    henka_vec3 ends[3];ends[0]=pose.transform.position;
    physics_traversal_hit horizontal;
    r=physics_traversal_sweep(w,i,&pose,delta,budget,&horizontal);
    if (r!=HENKA_SUCCESS) return r;
    if (horizontal.hit) return HENKA_SUCCESS;
    if (!physics_traversal_advance(&pose,delta,1)) return HENKA_ERROR_NUMERIC_RANGE;
    ends[1]=pose.transform.position;
    const henka_vec3 down={0,-(request.step_height+request.snap_distance+skin),0};
    physics_traversal_hit landing;
    r=physics_traversal_sweep(w,i,&pose,down,budget,&landing);
    if (r!=HENKA_SUCCESS) return r;
    if (!physics_traversal_walkable(&landing,request.slope_cosine)) return HENKA_SUCCESS;
    if (!physics_traversal_advance(&pose,down,landing.fraction)) return HENKA_ERROR_NUMERIC_RANGE;
    const double rise=(double)pose.transform.position.y-b->state.transform.position.y;
    if (rise>request.step_height+skin || rise<-(double)request.snap_distance-skin) return HENKA_SUCCESS;
    ends[2]=pose.transform.position;
    r=physics_traversal_observe_path(w,i,b->state,ends,3,budget);
    if (r!=HENKA_SUCCESS) return r;
    if (!physics_traversal_observe_contact(w,i,landing.obstacle,landing.contact)) return HENKA_ERROR_OUT_OF_MEMORY;
    b->state.transform.position=pose.transform.position;
    *accepted=true;*support=landing.obstacle;
    return HENKA_SUCCESS;
}

static henka_result physics_traversal_begin(henka_physics_world* w,double dt,size_t* budget,
    physics_traversal_tick* ticks)
{
    for (size_t i=0;i<w->body_capacity;++i)
    {
        if (!physics_traversal_allowed(w,i,true)) continue;
        henka_physics_body_record* b=&w->bodies[i];
        const henka_physics_traversal_request request=b->traversal;
        if (request.step_height<=0) continue;
        henka_vec3 drive,delta;
        const double damping=fmax(0,fmin(1,1-(double)b->state.material.linear_damping*dt));
        if (!henka_physics_try_vec3(request.drive.x*damping,0,request.drive.z*damping,&drive) ||
            !henka_physics_try_scale_vec3(drive,dt,&delta)) return HENKA_ERROR_NUMERIC_RANGE;
        if (delta.x==0 && delta.z==0) continue;
        if (!physics_traversal_allowed(w,i,false))
        {
            ticks[i].deferred=true;
            ticks[i].start=b->state.transform.position;
            ticks[i].delta=delta;
            ticks[i].velocity=drive;
            continue;
        }
        bool accepted;
        size_t support;
        const henka_result r=physics_traversal_step(w,i,delta,budget,&accepted,&support);
        if (r!=HENKA_SUCCESS) return r;
        if (accepted)
        {
            ticks[i].stepped=true;ticks[i].velocity=drive;
            b->state.linear_velocity=(henka_vec3){0,0,0};
        }
    }
    return HENKA_SUCCESS;
}

static float physics_traversal_support_y(const henka_physics_world* w,size_t support)
{
    const henka_physics_body_state* b=&w->bodies[support].state;
    return b->type==HENKA_PHYSICS_BODY_KINEMATIC?b->linear_velocity.y:0;
}

static henka_result physics_traversal_end(henka_physics_world* w,size_t* budget,const physics_traversal_tick* ticks)
{
    for (size_t i=0;i<w->body_capacity;++i)
    {
        henka_physics_body_record* b=&w->bodies[i];
        if (ticks[i].stepped)
        {
            b->state.linear_velocity=ticks[i].velocity;
            continue;
        }
        if (!physics_traversal_allowed(w,i,true)) continue;
        if (ticks[i].deferred)
        {
            /* Do not consume the intended displacement twice. Preserve
             * the ordinary CCD slide and only recover the portion of
             * forward travel that was blocked. */
            const henka_vec3 delta=ticks[i].delta;
            const double length=hypot((double)delta.x,delta.z);
            const henka_vec3 start=ticks[i].start,end=b->state.transform.position;
            const double progress=((end.x-(double)start.x)*delta.x+
                (end.z-(double)start.z)*delta.z)/length;
            if (!isfinite(progress) || !(length>0)) return HENKA_ERROR_NUMERIC_RANGE;
            const double remaining=length-fmax(0,fmin(length,progress));
            if (remaining>0.0001)
            {
                henka_vec3 residual;
                if (!henka_physics_try_scale_vec3(delta,remaining/length,&residual))
                    return HENKA_ERROR_NUMERIC_RANGE;
                bool accepted;
                size_t support;
                const henka_result r=physics_traversal_step(w,i,residual,budget,&accepted,&support);
                if (r!=HENKA_SUCCESS) return r;
                if (accepted)
                {
                    b->state.linear_velocity=ticks[i].velocity;
                    b->state.linear_velocity.y=physics_traversal_support_y(w,support);
                    continue;
                }
            }
        }
        if (b->traversal.snap_distance<=0 ||
            (physics_traversal_allowed(w,i,false) && b->state.linear_velocity.y>0.0001f)) continue;
        const henka_vec3 down={0,-b->traversal.snap_distance,0};
        physics_traversal_hit hit;
        henka_result r=physics_traversal_sweep(w,i,&b->state,down,budget,&hit);
        if (r!=HENKA_SUCCESS) return r;
        if (!physics_traversal_walkable(&hit,b->traversal.slope_cosine) || hit.fraction==0) continue;
        const float support_y=physics_traversal_support_y(w,hit.obstacle);
        /* The request already excludes a queued jump. A descending
         * support can separate from a stationary grounded character;
         * that is exactly the gap snap is intended to close. */
        if ((double)b->state.linear_velocity.y>fmax(0,support_y)+0.0001) continue;
        henka_physics_body_state pose=b->state;
        if (!physics_traversal_advance(&pose,down,hit.fraction)) return HENKA_ERROR_NUMERIC_RANGE;
        r=physics_traversal_observe_path(w,i,b->state,&pose.transform.position,1,budget);
        if (r!=HENKA_SUCCESS) return r;
        if (!physics_traversal_observe_contact(w,i,hit.obstacle,hit.contact)) return HENKA_ERROR_OUT_OF_MEMORY;
        b->state.transform.position=pose.transform.position;b->state.linear_velocity.y=support_y;
    }
    return HENKA_SUCCESS;
}
