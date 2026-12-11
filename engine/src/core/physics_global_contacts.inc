/* Shared final-pose contact convergence for advanced shape worlds.
 * Impact response still runs inside time-resolved CCD. Scratch storage
 * is allocated only for actual solid pairs and released on every path.
 * Fixed ceilings bound memory and work before any velocity publication. */
#define PHYSICS_GLOBAL_MAX_PAIRS 256U

typedef struct physics_global_contact
{
    henka_physics_body_record* first;
    henka_physics_body_record* second;
    henka_vec3 axes[3];
    henka_vec3 start_a,start_b;
    double mu_static,mu_dynamic,penetration;
    size_t count;
    physics_patch_point rows[PHYSICS_PATCH_MAX_POINTS];
} physics_global_contact;

static bool physics_global_angular(const henka_physics_body_state* body)
{
    return body->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        body->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
}

static bool physics_global_contacts_enabled(const henka_physics_world* world)
{
    for (size_t i=0;i<world->body_capacity;++i)
        if (world->bodies[i].active && physics_global_angular(&world->bodies[i].state))
            return true;
    return false;
}

static henka_result physics_global_prepare(henka_physics_world* world,
    const henka_physics_contact* contact,size_t* budget,physics_global_contact* out)
{
    henka_physics_body_record* first=henka_physics_find_body(world,contact->body_a);
    henka_physics_body_record* second=henka_physics_find_body(world,contact->body_b);
    if (!first || !second || !henka_physics_contact_valid(contact))
        return HENKA_ERROR_INVALID_STATE;
    henka_physics_body_state* a=&first->state;
    henka_physics_body_state* b=&second->state;
    if (henka_physics_inverse_mass(a)+henka_physics_inverse_mass(b)<=0)
        return HENKA_SUCCESS;
    const bool angular=physics_global_angular(a) || physics_global_angular(b);
    physics_contact_patch patch={0};
    if (a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND ||
        b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND)
    {
        const henka_result r=physics_compound_contact_patch(a,b,contact,budget,&patch);
        if (r!=HENKA_SUCCESS) return r;
    }
    else if (angular && !physics_patch_build(a,b,contact,&patch))
        return HENKA_ERROR_NUMERIC_RANGE;
    /* Retain the exact existing witness for isolated and legacy
     * primitive contacts. Angular inertia stays shape-policy compatible. */
    if (patch.count<2U)
    {
        patch.count=1U;patch.points[0]=contact->point;
    }
    out->first=first;out->second=second;
    out->start_a=a->transform.position;out->start_b=b->transform.position;
    out->penetration=contact->penetration;
    out->mu_static=sqrt((double)a->material.static_friction*b->material.static_friction);
    out->mu_dynamic=sqrt((double)a->material.dynamic_friction*b->material.dynamic_friction);
    if (!physics_patch_basis(contact->normal,out->axes)) return HENKA_ERROR_NUMERIC_RANGE;
    const double restitution=fmax(a->material.restitution,b->material.restitution);
    for (size_t i=0;i<patch.count;++i)
        if (!physics_patch_prepare(a,b,patch.points[i],out->axes,restitution,angular,&out->rows[i]))
            return HENKA_ERROR_NUMERIC_RANGE;
    out->count=patch.count;
    return HENKA_SUCCESS;
}

#if PHYSICS_WARM_MAX_POINTS != PHYSICS_PATCH_MAX_POINTS
#error "Contact cache and patch capacities must match"
#endif

/* Match only adjacent committed ticks and actual body-local anchors.
 * A feature crossing, shape replacement, teleport or changed normal
 * must not transfer an impulse to an unrelated contact point. */
#define PHYSICS_WARM_ANCHOR_TOLERANCE 0.01
#define PHYSICS_WARM_SPEED_LIMIT 1.0
#define PHYSICS_WARM_BOUNCE_LIMIT 0.05
#define PHYSICS_WARM_SCALE 0.85

static bool physics_warm_anchors(const physics_global_contact* pair,const physics_patch_point* row,
    henka_vec3* a,henka_vec3* b)
{
    const henka_vec3 ra=henka_vec3_subtract(row->point,pair->start_a);
    const henka_vec3 rb=henka_vec3_subtract(row->point,pair->start_b);
    *a=henka_quat_rotate_vec3(physics_joint_conjugate(pair->first->state.transform.rotation),ra);
    *b=henka_quat_rotate_vec3(physics_joint_conjugate(pair->second->state.transform.rotation),rb);
    return henka_physics_is_finite_vec3(*a) && henka_physics_is_finite_vec3(*b);
}

static double physics_warm_distance_squared(henka_vec3 a,henka_vec3 b)
{
    const double x=(double)a.x-b.x,y=(double)a.y-b.y,z=(double)a.z-b.z;
    return x*x+y*y+z*z;
}

static const physics_warm_pair* physics_warm_find(const henka_physics_world* world,
    const physics_global_contact* pair)
{
    for (size_t i=0;i<world->warm_source_count;++i)
    {
        const physics_warm_pair* previous=&world->warm_source[i];
        if (previous->a==pair->first->state.id && previous->b==pair->second->state.id &&
            physics_contact_dot(previous->normal,pair->axes[0])>0.999)
            return previous;
    }
    return NULL;
}

static bool physics_warm_start(henka_physics_world* world,physics_global_contact* pairs,size_t count)
{
    /* The final-pose cache excludes CCD because impulses applied earlier
     * in its time-resolved impact loop are not represented by these rows. */
    if (world->continuous_collision) return true;
    for (size_t i=0;i<count;++i)
    {
        physics_global_contact* pair=&pairs[i];
        const physics_warm_pair* previous=physics_warm_find(world,pair);
        if (!previous) continue;
        henka_physics_body_state* a=&pair->first->state;
        henka_physics_body_state* b=&pair->second->state;
        bool used[PHYSICS_WARM_MAX_POINTS]={0};
        for (size_t j=0;j<pair->count;++j)
        {
            physics_patch_point* row=&pair->rows[j];
            const double speed=physics_contact_dot(physics_patch_relative(a,b,row),pair->axes[0]);
            if (!isfinite(speed)) return false;
            if (speed>0.05 || speed< -PHYSICS_WARM_SPEED_LIMIT ||
                row->bounce>PHYSICS_WARM_BOUNCE_LIMIT) continue;
            henka_vec3 local_a,local_b;
            if (!physics_warm_anchors(pair,row,&local_a,&local_b)) continue;
            size_t match=SIZE_MAX;
            double best=DBL_MAX;
            const double tolerance=PHYSICS_WARM_ANCHOR_TOLERANCE*PHYSICS_WARM_ANCHOR_TOLERANCE;
            for (size_t k=0;k<previous->count;++k)
            {
                if (used[k]) continue;
                const double da=physics_warm_distance_squared(local_a,previous->points[k].anchor_a);
                const double db=physics_warm_distance_squared(local_b,previous->points[k].anchor_b);
                if (da<=tolerance && db<=tolerance && da+db<best)
                {match=k;best=da+db;}
            }
            if (match==SIZE_MAX) continue;
            used[match]=true;
            const henka_vec3 impulse=previous->points[match].impulse;
            const double n=fmax(0,physics_contact_dot(impulse,pair->axes[0])*PHYSICS_WARM_SCALE);
            double u=physics_contact_dot(impulse,pair->axes[1])*PHYSICS_WARM_SCALE;
            double v=physics_contact_dot(impulse,pair->axes[2])*PHYSICS_WARM_SCALE;
            const double demand=hypot(u,v),limit=pair->mu_static*n;
            if (!isfinite(n) || !isfinite(demand) || !isfinite(limit)) return false;
            if (demand>limit && demand>0) {u*=limit/demand;v*=limit/demand;}
            if (n==0) continue;
            if (!physics_patch_apply(a,b,row,pair->axes,0,n) ||
                !physics_patch_apply(a,b,row,pair->axes,1,u) ||
                !physics_patch_apply(a,b,row,pair->axes,2,v)) return false;
            row->lambda[0]=n;row->lambda[1]=u;row->lambda[2]=v;
            ++world->solver_stats.warm_started_rows;
        }
    }
    return true;
}

static henka_result physics_warm_store(henka_physics_world* world,
    const physics_global_contact* pairs,size_t count)
{
    if (world->continuous_collision || !count) return HENKA_SUCCESS;
    physics_warm_pair* next=henka_calloc(count,sizeof(*next));
    if (!next) return HENKA_ERROR_OUT_OF_MEMORY;
    size_t used=0;
    for (size_t i=0;i<count;++i)
    {
        const physics_global_contact* pair=&pairs[i];
        physics_warm_pair* saved=&next[used];
        *saved=(physics_warm_pair){0};
        saved->a=pair->first->state.id;saved->b=pair->second->state.id;
        saved->normal=pair->axes[0];
        for (size_t j=0;j<pair->count;++j)
        {
            const physics_patch_point* row=&pair->rows[j];
            const double speed=physics_contact_dot(physics_patch_relative(
                &pair->first->state,&pair->second->state,row),pair->axes[0]);
            if (!isfinite(speed) || fabs(speed)>0.05 ||
                row->bounce>PHYSICS_WARM_BOUNCE_LIMIT || row->lambda[0]<=1e-8) continue;
            physics_warm_point point;
            if (!physics_warm_anchors(pair,row,&point.anchor_a,&point.anchor_b)) continue;
            const henka_vec3 n=pair->axes[0],u=pair->axes[1],v=pair->axes[2];
            if (!henka_physics_try_vec3(n.x*row->lambda[0]+u.x*row->lambda[1]+v.x*row->lambda[2],
                n.y*row->lambda[0]+u.y*row->lambda[1]+v.y*row->lambda[2],
                n.z*row->lambda[0]+u.z*row->lambda[1]+v.z*row->lambda[2],&point.impulse)) continue;
            saved->points[saved->count++]=point;
        }
        if (saved->count) ++used;
    }
    if (!used) {henka_free(next);return HENKA_SUCCESS;}
    world->warm_cache=next;world->warm_count=used;
    return HENKA_SUCCESS;
}

static henka_result physics_global_iterate(henka_physics_world* world,double dt,
    physics_global_contact* pairs,size_t count)
{
    for (unsigned iteration=0;iteration<HENKA_PHYSICS_JOINT_ITERATIONS;++iteration)
    {
        for (size_t i=0;i<world->joint_count;++i)
        {
            const henka_physics_joint_state* joint=&world->joints[i];
            if (joint->desc.type==HENKA_PHYSICS_JOINT_SPRING) continue;
            const henka_result r=physics_joint_rows(world,joint,dt);
            if (r!=HENKA_SUCCESS) return r;
        }
        /* Deterministic alternating traversal reduces pair-order bias
         * while retaining the same accumulated impulses. */
        for (size_t i=0;i<count;++i)
        {
            physics_global_contact* pair=&pairs[(iteration&1U)?count-1U-i:i];
            for (size_t j=0;j<pair->count;++j)
            {
                const size_t row=(iteration&1U)?pair->count-1U-j:j;
                if (!physics_patch_iterate(&pair->first->state,&pair->second->state,
                    &pair->rows[row],pair->axes,pair->mu_static,pair->mu_dynamic))
                    return HENKA_ERROR_NUMERIC_RANGE;
            }
        }
    }
    /* Use the displacement already introduced by earlier corrections
     * to reduce remaining penetration. Never correct once per vertex. */
    for (size_t i=0;i<count;++i)
    {
        physics_global_contact* p=&pairs[i];
        if (!p->count) continue;
        henka_physics_body_state* a=&p->first->state;
        henka_physics_body_state* b=&p->second->state;
        const henka_vec3 n=p->axes[0];
        const double shift=((double)b->transform.position.x-p->start_b.x-
            ((double)a->transform.position.x-p->start_a.x))*n.x+
            ((double)b->transform.position.y-p->start_b.y-
            ((double)a->transform.position.y-p->start_a.y))*n.y+
            ((double)b->transform.position.z-p->start_b.z-
            ((double)a->transform.position.z-p->start_a.z))*n.z;
        if (!isfinite(shift) || !physics_patch_correct(a,b,n,p->penetration-shift))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    for (size_t i=0;i<world->body_capacity;++i)
        if (world->bodies[i].active && !henka_physics_body_candidate_valid(&world->bodies[i]))
            return HENKA_ERROR_NUMERIC_RANGE;
    return HENKA_SUCCESS;
}

static henka_result physics_global_contacts_solve(henka_physics_world* world,double dt,size_t* budget)
{
    size_t count=0;
    for (size_t i=0;i<world->contact_count;++i)
    {
        const henka_physics_contact* c=&world->contacts[i];
        if (c->is_trigger) continue;
        const henka_physics_body_record* a=henka_physics_find_body_const(world,c->body_a);
        const henka_physics_body_record* b=henka_physics_find_body_const(world,c->body_b);
        if (!a || !b) return HENKA_ERROR_INVALID_STATE;
        if (henka_physics_inverse_mass(&a->state)+henka_physics_inverse_mass(&b->state)<=0) continue;
        if (++count>PHYSICS_GLOBAL_MAX_PAIRS) return HENKA_ERROR_LIMIT;
    }
    if (!count) return HENKA_SUCCESS;
    physics_global_contact* pairs=henka_calloc(count,sizeof(*pairs));
    if (!pairs) return HENKA_ERROR_OUT_OF_MEMORY;
    size_t used=0;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0;i<world->contact_count && result==HENKA_SUCCESS;++i)
    {
        const henka_physics_contact* c=&world->contacts[i];
        if (c->is_trigger) continue;
        const henka_physics_body_record* a=henka_physics_find_body_const(world,c->body_a);
        const henka_physics_body_record* b=henka_physics_find_body_const(world,c->body_b);
        if (henka_physics_inverse_mass(&a->state)+henka_physics_inverse_mass(&b->state)<=0) continue;
        result=physics_global_prepare(world,c,budget,&pairs[used++]);
    }
    if (result==HENKA_SUCCESS)
    {
        world->solver_stats.solid_pairs=used;
        world->solver_stats.iterations=HENKA_PHYSICS_JOINT_ITERATIONS;
        for (size_t i=0;i<used;++i) world->solver_stats.contact_rows+=pairs[i].count;
        if (!physics_warm_start(world,pairs,used)) result=HENKA_ERROR_NUMERIC_RANGE;
    }
    if (result==HENKA_SUCCESS) result=physics_global_iterate(world,dt,pairs,used);
    if (result==HENKA_SUCCESS) result=physics_warm_store(world,pairs,used);
    henka_free(pairs);
    return result;
}
