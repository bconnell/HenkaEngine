/* Shared final-pose contact convergence for advanced shape worlds.
 * Impact response still runs inside time-resolved CCD. The pair workspace
 * is world-owned reusable scratch, sized to the observed dynamic contacts;
 * it is never part of candidate state or published simulation authority. */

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
    const double restitution=physics_contact_restitution(first,second,contact);
    for (size_t i=0;i<patch.count;++i)
        if (!physics_patch_prepare(a,b,patch.points[i],out->axes,restitution,angular,&out->rows[i]))
            return HENKA_ERROR_NUMERIC_RANGE;
    out->count=patch.count;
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
            const henka_result r=physics_joint_rows(world,joint,dt,false);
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

static henka_result physics_global_contacts_solve(henka_physics_world* world,
    henka_physics_world* scratch_owner,double dt,size_t* budget)
{
    size_t count=0;
    if (!world || !scratch_owner) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<world->contact_count;++i)
    {
        const henka_physics_contact* c=&world->contacts[i];
        if (c->is_trigger) continue;
        const henka_physics_body_record* a=henka_physics_find_body_const(world,c->body_a);
        const henka_physics_body_record* b=henka_physics_find_body_const(world,c->body_b);
        if (!a || !b) return HENKA_ERROR_INVALID_STATE;
        if (henka_physics_inverse_mass(&a->state)+henka_physics_inverse_mass(&b->state)<=0) continue;
        if (!henka_checked_size_add(count,1U,&count)) return HENKA_ERROR_OUT_OF_MEMORY;
    }
    if (!count) return HENKA_SUCCESS;
    if (!henka_physics_reserve((void**)&scratch_owner->global_contact_scratch,
        sizeof(*scratch_owner->global_contact_scratch),
        &scratch_owner->global_contact_scratch_capacity,count))
        return HENKA_ERROR_OUT_OF_MEMORY;
    physics_global_contact* pairs=scratch_owner->global_contact_scratch;
    size_t used=0;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0;i<world->contact_count && result==HENKA_SUCCESS;++i)
    {
        const henka_physics_contact* c=&world->contacts[i];
        if (c->is_trigger) continue;
        const henka_physics_body_record* a=henka_physics_find_body_const(world,c->body_a);
        const henka_physics_body_record* b=henka_physics_find_body_const(world,c->body_b);
        if (henka_physics_inverse_mass(&a->state)+henka_physics_inverse_mass(&b->state)<=0) continue;
        memset(&pairs[used],0,sizeof(pairs[used]));
        result=physics_global_prepare(world,c,budget,&pairs[used]);
        ++used;
    }
    if (result==HENKA_SUCCESS) result=physics_global_iterate(world,dt,pairs,used);
    /* Pair records borrow candidate body addresses. Clear even partially
     * prepared records before the candidate can be committed or released. */
    memset(pairs,0,used*sizeof(*pairs));
    return result;
}
