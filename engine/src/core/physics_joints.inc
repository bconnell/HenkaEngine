/* Runtime constraint rows share the existing world transaction. No
 * independent poses, allocations, or secondary simulation world. */
static henka_quat physics_joint_conjugate(henka_quat q)
{
    return (henka_quat){-q.x,-q.y,-q.z,q.w};
}

static double physics_joint_dot(henka_vec3 a,henka_vec3 b)
{
    return (double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z;
}

static double physics_joint_length(henka_vec3 v)
{
    return hypot(hypot((double)v.x,v.y),v.z);
}

static bool physics_joint_unit(henka_vec3 v,henka_vec3* out)
{
    const double length=physics_joint_length(v);
    return length>1e-8 && henka_physics_try_scale_vec3(v,1.0/length,out);
}

static bool physics_joint_desc_valid(const henka_physics_joint_desc* d)
{
    if (!d || d->type<HENKA_PHYSICS_JOINT_DISTANCE || d->type>HENKA_PHYSICS_JOINT_SLIDER ||
        !d->body_a || !d->body_b || d->body_a==d->body_b ||
        !henka_physics_is_finite_vec3(d->anchor_a) || !henka_physics_is_finite_vec3(d->anchor_b) ||
        !henka_physics_is_finite_vec3(d->axis) || !isfinite(d->rest_length) ||
        !isfinite(d->stiffness) || !isfinite(d->damping) ||
        !isfinite(d->lower_limit) || !isfinite(d->upper_limit) ||
        d->rest_length<0 || d->stiffness<0 || d->damping<0 ||
        (d->limits_enabled && (d->type!=HENKA_PHYSICS_JOINT_SLIDER || d->lower_limit>d->upper_limit)))
        return false;
    if (d->type==HENKA_PHYSICS_JOINT_SPRING && d->stiffness<=0) return false;
    if ((d->type==HENKA_PHYSICS_JOINT_HINGE || d->type==HENKA_PHYSICS_JOINT_SLIDER) &&
        fabs(physics_joint_length(d->axis)-1.0)>0.001) return false;
    return true;
}

henka_result henka_physics_joint_validate_desc(const henka_physics_joint_desc* d)
{
    return physics_joint_desc_valid(d)?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_physics_joint_create(henka_physics_world* w,
    const henka_physics_joint_desc* desc,henka_physics_joint_id* out)
{
    if (!w || !out || !physics_joint_desc_valid(desc)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_physics_body_record* a=henka_physics_find_body_const(w,desc->body_a);
    const henka_physics_body_record* b=henka_physics_find_body_const(w,desc->body_b);
    if (!a || !b || (a->state.type!=HENKA_PHYSICS_BODY_DYNAMIC && b->state.type!=HENKA_PHYSICS_BODY_DYNAMIC))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (w->joint_count>=HENKA_PHYSICS_MAX_JOINTS || !w->next_joint_id) return HENKA_ERROR_LIMIT;
    henka_physics_joint_state j={0};
    j.id=w->next_joint_id;j.desc=*desc;
    const henka_quat qa=physics_joint_conjugate(a->state.transform.rotation);
    const henka_quat qb=physics_joint_conjugate(b->state.transform.rotation);
    j.axis_a=henka_quat_rotate_vec3(qa,desc->axis);
    j.axis_b=henka_quat_rotate_vec3(qb,desc->axis);
    j.relative_rotation=henka_quat_normalize(henka_quat_multiply(qa,b->state.transform.rotation));
    if (!henka_physics_is_finite_vec3(j.axis_a) || !henka_physics_is_finite_vec3(j.axis_b) ||
        !henka_physics_quaternion_normalized(j.relative_rotation)) return HENKA_ERROR_NUMERIC_RANGE;
    w->joints[w->joint_count++]=j;
    ++w->next_joint_id;
    *out=j.id;return HENKA_SUCCESS;
}

static void physics_joint_remove_at(henka_physics_world* w,size_t index)
{
    memmove(&w->joints[index],&w->joints[index+1U],
        (w->joint_count-index-1U)*sizeof(w->joints[0]));
    --w->joint_count;
    memset(&w->joints[w->joint_count],0,sizeof(w->joints[0]));
}

static void physics_joint_remove_incident(henka_physics_world* w,henka_physics_body_id body)
{
    size_t i=0;
    while (i<w->joint_count)
    {
        const henka_physics_joint_desc* d=&w->joints[i].desc;
        if (d->body_a==body || d->body_b==body) physics_joint_remove_at(w,i);
        else ++i;
    }
}

henka_result henka_physics_joint_destroy(henka_physics_world* w,henka_physics_joint_id id)
{
    if (!w || !id) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<w->joint_count;++i)
        if (w->joints[i].id==id) {physics_joint_remove_at(w,i);return HENKA_SUCCESS;}
    return HENKA_ERROR_INVALID_ARGUMENT;
}

henka_result henka_physics_joint_get_state(const henka_physics_world* w,
    henka_physics_joint_id id,henka_physics_joint_state* out)
{
    if (!w || !id || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<w->joint_count;++i)
        if (w->joints[i].id==id) {*out=w->joints[i];return HENKA_SUCCESS;}
    return HENKA_ERROR_INVALID_ARGUMENT;
}

size_t henka_physics_world_get_joint_count(const henka_physics_world* w)
{
    return w?w->joint_count:0U;
}

/* The existing geometry contract permits full sphere rotation, upright
 * capsule yaw, and no AABB rotation. Respect those angular DOFs rather
 * than producing a pose the narrowphase cannot represent. Sphere and
 * capsule axial moments use their scaled collider dimensions. */
static bool physics_joint_inverse_inertia(const henka_physics_body_state* b,henka_vec3 axis,henka_vec3* out)
{
    const double inv=henka_physics_inverse_mass(b);
    *out=(henka_vec3){0,0,0};
    if (inv==0) return true;
    if (b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND)
        return physics_compound_inverse_inertia(b,axis,out);
    if (b->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        return physics_obb_inverse_inertia(b,axis,out);
    if (b->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
    {
        const double r=henka_physics_sphere_radius(b);
        return henka_physics_try_scale_vec3(axis,2.5*inv/(r*r),out);
    }
    if (b->collider.shape==HENKA_PHYSICS_SHAPE_CAPSULE)
    {
        const double r=henka_physics_capsule_radius(b),half=henka_physics_capsule_half_height(b);
        const double cylinder=half/(half+(2.0/3.0)*r);
        const double moment=r*r*(0.5*cylinder+0.4*(1-cylinder));
        return henka_physics_try_vec3(0,(double)axis.y*inv/moment,0,out);
    }
    return true;
}

static henka_vec3 physics_joint_velocity(const henka_physics_body_state* b,henka_vec3 arm)
{
    if (b->type==HENKA_PHYSICS_BODY_STATIC) return (henka_vec3){0,0,0};
    return henka_vec3_add(b->linear_velocity,henka_vec3_cross(b->angular_velocity,arm));
}

static double physics_joint_bias(double error,double dt)
{
    return fmax(-100.0,fmin(100.0,0.25*error/dt));
}

/* A linear Jacobian row includes the off-center anchor angular term.
 * Soft rows use an implicit damped spring update once per fixed tick;
 * hard rows are solved repeatedly in stable joint order. */
static henka_result physics_joint_linear(henka_physics_body_state* a,henka_physics_body_state* b,
    henka_vec3 ra,henka_vec3 rb,henka_vec3 n,double error,double dt,
    bool include_position_bias,bool spring,double stiffness,double damping,int unilateral)
{
    const double ma=henka_physics_inverse_mass(a),mb=henka_physics_inverse_mass(b);
    const henka_vec3 ja=henka_vec3_cross(ra,n),jb=henka_vec3_cross(rb,n);
    henka_vec3 ia,ib;
    if (!physics_joint_inverse_inertia(a,ja,&ia) || !physics_joint_inverse_inertia(b,jb,&ib))
        return HENKA_ERROR_NUMERIC_RANGE;
    const double k=ma+mb+physics_joint_dot(ja,ia)+physics_joint_dot(jb,ib);
    const henka_vec3 relative=henka_vec3_subtract(physics_joint_velocity(b,rb),physics_joint_velocity(a,ra));
    const double speed=physics_joint_dot(relative,n);
    if (!isfinite(k) || k<=0 || !isfinite(speed) || !isfinite(error)) return HENKA_ERROR_NUMERIC_RANGE;
    double impulse;
    if (spring)
    {
        const double soft=dt*(damping+dt*stiffness);
        impulse=-(dt*stiffness*error+soft*speed)/(1+soft*k);
    }
    else impulse=-(speed+(include_position_bias?physics_joint_bias(error,dt):0.0))/k;
    if (unilateral>0) impulse=fmax(0,impulse);
    if (unilateral<0) impulse=fmin(0,impulse);
    henka_vec3 va,vb,wa,wb;
    if (!henka_physics_try_add_scaled_vec3(a->linear_velocity,n,-impulse*ma,&va) ||
        !henka_physics_try_add_scaled_vec3(b->linear_velocity,n,impulse*mb,&vb) ||
        !henka_physics_try_add_scaled_vec3(a->angular_velocity,ia,-impulse,&wa) ||
        !henka_physics_try_add_scaled_vec3(b->angular_velocity,ib,impulse,&wb))
        return HENKA_ERROR_NUMERIC_RANGE;
    a->linear_velocity=va;b->linear_velocity=vb;a->angular_velocity=wa;b->angular_velocity=wb;
    return HENKA_SUCCESS;
}

static henka_result physics_joint_angular(henka_physics_body_state* a,henka_physics_body_state* b,
    henka_vec3 n,double error,double dt,bool include_position_bias)
{
    henka_vec3 ia,ib;
    if (!physics_joint_inverse_inertia(a,n,&ia) || !physics_joint_inverse_inertia(b,n,&ib))
        return HENKA_ERROR_NUMERIC_RANGE;
    const double k=physics_joint_dot(n,ia)+physics_joint_dot(n,ib);
    const henka_vec3 wa=a->type==HENKA_PHYSICS_BODY_STATIC?(henka_vec3){0,0,0}:a->angular_velocity;
    const henka_vec3 wb=b->type==HENKA_PHYSICS_BODY_STATIC?(henka_vec3){0,0,0}:b->angular_velocity;
    const double speed=physics_joint_dot(henka_vec3_subtract(wb,wa),n);
    if (!isfinite(k) || !isfinite(speed) || !isfinite(error)) return HENKA_ERROR_NUMERIC_RANGE;
    /* Geometry-locked axes have no impulse DOF. Reject an incompatible
     * prescribed relative rotation instead of pretending to solve it. */
    if (k<=0)
        return fabs(error)<=0.0001 && fabs(speed)<=0.0001?HENKA_SUCCESS:HENKA_ERROR_LIMIT;
    const double impulse=-(speed+(include_position_bias?physics_joint_bias(error,dt):0.0))/k;
    henka_vec3 na,nb;
    if (!henka_physics_try_add_scaled_vec3(a->angular_velocity,ia,-impulse,&na) ||
        !henka_physics_try_add_scaled_vec3(b->angular_velocity,ib,impulse,&nb))
        return HENKA_ERROR_NUMERIC_RANGE;
    a->angular_velocity=na;b->angular_velocity=nb;return HENKA_SUCCESS;
}

static henka_result physics_joint_rows(henka_physics_world* w,const henka_physics_joint_state* j,
    double dt,bool include_position_bias)
{
    henka_physics_body_record* first=henka_physics_find_body(w,j->desc.body_a);
    henka_physics_body_record* second=henka_physics_find_body(w,j->desc.body_b);
    if (!first || !second) return HENKA_ERROR_INVALID_STATE;
    henka_physics_body_state* a=&first->state,*b=&second->state;
    const henka_physics_joint_desc* d=&j->desc;
    const henka_vec3 ra=henka_quat_rotate_vec3(a->transform.rotation,d->anchor_a);
    const henka_vec3 rb=henka_quat_rotate_vec3(b->transform.rotation,d->anchor_b);
    henka_vec3 separation;
    if (!henka_physics_try_vec3((double)b->transform.position.x+rb.x-a->transform.position.x-ra.x,
        (double)b->transform.position.y+rb.y-a->transform.position.y-ra.y,
        (double)b->transform.position.z+rb.z-a->transform.position.z-ra.z,&separation))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (d->type==HENKA_PHYSICS_JOINT_DISTANCE || d->type==HENKA_PHYSICS_JOINT_SPRING)
    {
        henka_vec3 n;
        const double length=physics_joint_length(separation);
        if (d->rest_length==0 && d->type==HENKA_PHYSICS_JOINT_DISTANCE)
        {
            const henka_vec3 axes[3]={{1,0,0},{0,1,0},{0,0,1}};
            for (size_t i=0;i<3U;++i)
            {
                henka_result r=physics_joint_linear(a,b,ra,rb,axes[i],
                    physics_joint_dot(separation,axes[i]),dt,include_position_bias,false,0,0,0);
                if (r!=HENKA_SUCCESS) return r;
            }
            return HENKA_SUCCESS;
        }
        if (!physics_joint_unit(separation,&n)) n=(henka_vec3){1,0,0};
        return physics_joint_linear(a,b,ra,rb,n,length-d->rest_length,dt,
            include_position_bias,d->type==HENKA_PHYSICS_JOINT_SPRING,d->stiffness,d->damping,0);
    }
    const henka_vec3 world_axes[3]={{1,0,0},{0,1,0},{0,0,1}};
    henka_vec3 axis={1,0,0},u={0,1,0},v={0,0,1};
    if (d->type==HENKA_PHYSICS_JOINT_SLIDER || d->type==HENKA_PHYSICS_JOINT_HINGE)
    {
        if (!physics_joint_unit(henka_quat_rotate_vec3(a->transform.rotation,j->axis_a),&axis))
            return HENKA_ERROR_NUMERIC_RANGE;
        const henka_vec3 seed=fabsf(axis.x)<0.7f?world_axes[0]:world_axes[1];
        if (!physics_joint_unit(henka_vec3_cross(axis,seed),&u)) return HENKA_ERROR_NUMERIC_RANGE;
        v=henka_vec3_cross(axis,u);
    }
    if (d->type==HENKA_PHYSICS_JOINT_SLIDER)
    {
        const henka_vec3 tangents[2]={u,v};
        for (size_t i=0;i<2U;++i)
        {
            henka_result r=physics_joint_linear(a,b,ra,rb,tangents[i],physics_joint_dot(separation,tangents[i]),
                dt,include_position_bias,false,0,0,0);
            if (r!=HENKA_SUCCESS) return r;
        }
        if (d->limits_enabled)
        {
            const double x=physics_joint_dot(separation,axis);
            const double speed=physics_joint_dot(henka_vec3_subtract(physics_joint_velocity(b,rb),
                physics_joint_velocity(a,ra)),axis);
            const double predicted=x+speed*dt;
            if (x<d->lower_limit || predicted<d->lower_limit)
            {
                const double error=x-d->lower_limit;
                henka_result r=physics_joint_linear(a,b,ra,rb,axis,error>=0?4*error:error,dt,
                    include_position_bias,false,0,0,1);
                if (r!=HENKA_SUCCESS) return r;
            }
            else if (x>d->upper_limit || predicted>d->upper_limit)
            {
                const double error=x-d->upper_limit;
                henka_result r=physics_joint_linear(a,b,ra,rb,axis,error<=0?4*error:error,dt,
                    include_position_bias,false,0,0,-1);
                if (r!=HENKA_SUCCESS) return r;
            }
        }
    }
    else
    {
        for (size_t i=0;i<3U;++i)
        {
            const henka_vec3 n=world_axes[i];
            henka_result r=physics_joint_linear(a,b,ra,rb,n,physics_joint_dot(separation,n),dt,
                include_position_bias,false,0,0,0);
            if (r!=HENKA_SUCCESS) return r;
        }
    }
    if (d->type==HENKA_PHYSICS_JOINT_HINGE)
    {
        henka_vec3 other;
        if (!physics_joint_unit(henka_quat_rotate_vec3(b->transform.rotation,j->axis_b),&other))
            return HENKA_ERROR_NUMERIC_RANGE;
        const henka_vec3 cross=henka_vec3_cross(axis,other);
        const double length=physics_joint_length(cross),dot=physics_joint_dot(axis,other);
        henka_vec3 error={0,0,0};
        if (length>1e-8)
        {
            if (!henka_physics_try_scale_vec3(cross,atan2(length,dot)/length,&error))
                return HENKA_ERROR_NUMERIC_RANGE;
        }
        else if (dot<0) error=henka_vec3_scale(u,3.14159265358979323846f);
        henka_result r=physics_joint_angular(a,b,u,physics_joint_dot(error,u),dt,include_position_bias);
        if (r!=HENKA_SUCCESS) return r;
        return physics_joint_angular(a,b,v,physics_joint_dot(error,v),dt,include_position_bias);
    }
    const henka_quat desired=henka_quat_multiply(a->transform.rotation,j->relative_rotation);
    henka_quat q=henka_quat_normalize(henka_quat_multiply(b->transform.rotation,physics_joint_conjugate(desired)));
    if (q.w<0) q=(henka_quat){-q.x,-q.y,-q.z,-q.w};
    const henka_vec3 xyz={q.x,q.y,q.z};
    const double length=physics_joint_length(xyz);
    henka_vec3 error={0,0,0};
    if (length>1e-8 && !henka_physics_try_scale_vec3(xyz,2*atan2(length,q.w)/length,&error))
        return HENKA_ERROR_NUMERIC_RANGE;
    for (size_t i=0;i<3U;++i)
    {
        const henka_result r=physics_joint_angular(a,b,world_axes[i],
            physics_joint_dot(error,world_axes[i]),dt,include_position_bias);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static henka_result physics_joint_solve(henka_physics_world* w,double dt)
{
    if (w->body_capacity>HENKA_PHYSICS_CCD_MAX_BODY_SLOTS) return HENKA_ERROR_LIMIT;
    for (unsigned iteration=0;iteration<HENKA_PHYSICS_JOINT_ITERATIONS;++iteration)
        for (size_t i=0;i<w->joint_count;++i)
        {
            const henka_physics_joint_state* j=&w->joints[i];
            if (iteration && j->desc.type==HENKA_PHYSICS_JOINT_SPRING) continue;
            const henka_result r=physics_joint_rows(w,j,dt,true);
            if (r!=HENKA_SUCCESS) return r;
        }
    return HENKA_SUCCESS;
}

static bool physics_joint_has_solid_contact(const henka_physics_world* w,henka_physics_body_id id)
{
    for (size_t i=0;i<w->contact_count;++i)
        if (!w->contacts[i].is_trigger &&
            (w->contacts[i].body_a==id || w->contacts[i].body_b==id)) return true;
    return false;
}

static bool physics_joint_has_static_support(const henka_physics_world* w,henka_physics_body_id id)
{
    const henka_physics_body_record* body=henka_physics_find_body_const(w,id);
    if (!body || !body->state.grounded) return false;
    for (size_t i=0;i<w->contact_count;++i)
    {
        const henka_physics_contact* contact=&w->contacts[i];
        if (contact->is_trigger || (contact->body_a!=id && contact->body_b!=id)) continue;
        const henka_physics_body_id other_id=contact->body_a==id?contact->body_b:contact->body_a;
        const henka_physics_body_record* other=henka_physics_find_body_const(w,other_id);
        if (other && henka_physics_inverse_mass(&other->state)<=0.0f) return true;
    }
    return false;
}

/* The final coupled pass runs after positions were integrated. Convert the
 * distance-joint portion of Baumgarte correction into a bounded positional
 * correction when a static support prevents its normal velocity correction
 * from moving one endpoint. The free endpoint then satisfies the same hard
 * constraint without publishing a velocity that the completed tick cannot
 * integrate. */
static henka_result physics_joint_correct_supported_distance_positions(henka_physics_world* w,double dt)
{
    if (!(dt>0.0) || !isfinite(dt)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<w->joint_count;++i)
    {
        const henka_physics_joint_state* joint=&w->joints[i];
        const henka_physics_joint_desc* desc=&joint->desc;
        if (desc->type!=HENKA_PHYSICS_JOINT_DISTANCE) continue;
        const bool supported_a=physics_joint_has_static_support(w,desc->body_a);
        const bool supported_b=physics_joint_has_static_support(w,desc->body_b);
        if (supported_a==supported_b) continue;
        const henka_physics_body_id moving_id=supported_a?desc->body_b:desc->body_a;
        if (physics_joint_has_solid_contact(w,moving_id)) continue;
        henka_physics_body_record* a=henka_physics_find_body(w,desc->body_a);
        henka_physics_body_record* b=henka_physics_find_body(w,desc->body_b);
        if (!a || !b) return HENKA_ERROR_INVALID_STATE;
        henka_physics_body_record* moving=supported_a?b:a;
        if (henka_physics_inverse_mass(&moving->state)<=0.0f) continue;
        const henka_vec3 ra=henka_quat_rotate_vec3(a->state.transform.rotation,desc->anchor_a);
        const henka_vec3 rb=henka_quat_rotate_vec3(b->state.transform.rotation,desc->anchor_b);
        henka_vec3 separation;
        if (!henka_physics_try_vec3(
            (double)b->state.transform.position.x+rb.x-a->state.transform.position.x-ra.x,
            (double)b->state.transform.position.y+rb.y-a->state.transform.position.y-ra.y,
            (double)b->state.transform.position.z+rb.z-a->state.transform.position.z-ra.z,&separation))
            return HENKA_ERROR_NUMERIC_RANGE;
        const double length=physics_joint_length(separation);
        henka_vec3 axis;
        if (!(length>1e-8) || !physics_joint_unit(separation,&axis)) continue;
        const double error=length-desc->rest_length;
        const double correction=physics_joint_bias(error,dt)*dt;
        henka_vec3 position;
        if (!henka_physics_try_add_scaled_vec3(moving->state.transform.position,axis,
            supported_a?-correction:correction,&position))
            return HENKA_ERROR_NUMERIC_RANGE;
        moving->state.transform.position=position;
        if (!henka_physics_body_candidate_valid(moving)) return HENKA_ERROR_NUMERIC_RANGE;
    }
    return HENKA_SUCCESS;
}
