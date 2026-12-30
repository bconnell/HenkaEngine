/* Shared final-pose contact convergence for advanced shape worlds.
 * Impact response still runs inside time-resolved CCD. The pair workspace
 * is world-owned reusable scratch, sized to the observed dynamic contacts;
 * it is never part of candidate state or published simulation authority. */
#include "physics_contact_groups.inc"
#include "physics_mesh_manifolds.inc"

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
    const henka_physics_contact* contact,const physics_contact_patch* patch,bool final_pose,physics_global_contact* out)
{
    henka_physics_body_record* first=henka_physics_find_body(world,contact->body_a);
    henka_physics_body_record* second=henka_physics_find_body(world,contact->body_b);
    if (!first || !second || !henka_physics_contact_valid(contact) || !patch->count ||
        patch->count>PHYSICS_PATCH_MAX_POINTS)
        return HENKA_ERROR_INVALID_STATE;
    henka_physics_body_state* a=&first->state;
    henka_physics_body_state* b=&second->state;
    const bool angular=physics_global_angular(a) || physics_global_angular(b) || physics_sphere_contact_pair(a,b);
    *out=(physics_global_contact){0};
    out->first=first;out->second=second;
    out->start_a=a->transform.position;out->start_b=b->transform.position;
    out->penetration=contact->penetration;
    out->mu_static=sqrt((double)a->material.static_friction*b->material.static_friction);
    out->mu_dynamic=sqrt((double)a->material.dynamic_friction*b->material.dynamic_friction);
    if (!physics_patch_basis(contact->normal,out->axes)) return HENKA_ERROR_NUMERIC_RANGE;
    const double restitution=physics_contact_restitution(world,first,second,contact);
    for (size_t i=0;i<patch->count;++i)
        if (!physics_patch_prepare(a,b,patch->points[i],out->axes,restitution,angular,&out->rows[i]))
            return HENKA_ERROR_NUMERIC_RANGE;
    out->count=patch->count;
    /* Grounding must also consider a walkable child normal when the
     * representative pair witness happens to be a side contact. */
    if (final_pose)
    {
        if (contact->normal.y< -0.5f && a->type==HENKA_PHYSICS_BODY_DYNAMIC) a->grounded=true;
        if (contact->normal.y>0.5f && b->type==HENKA_PHYSICS_BODY_DYNAMIC) b->grounded=true;
    }
    return HENKA_SUCCESS;
}

static henka_result physics_global_append(henka_physics_world* world,
    const henka_physics_contact* contact,const physics_contact_patch* patch,bool final_pose,
    physics_global_contact** rows,size_t* capacity,size_t* used)
{
    size_t required;
    if (!henka_checked_size_add(*used,1U,&required))
        return HENKA_ERROR_OUT_OF_MEMORY;
    if (!henka_physics_reserve((void**)rows,sizeof(**rows),capacity,required))
        return HENKA_ERROR_OUT_OF_MEMORY;
    physics_global_contact* row=&(*rows)[*used];
    *row=(physics_global_contact){0};
    const henka_result r=physics_global_prepare(
        world,contact,patch,final_pose,row);
    if (r!=HENKA_SUCCESS) *row=(physics_global_contact){0};
    if (r==HENKA_SUCCESS) ++*used;
    return r;
}

static henka_result physics_global_collect_pair(henka_physics_world* world,henka_physics_world* scratch_owner,
    const henka_physics_body_state* a,const henka_physics_body_state* b,
    const henka_physics_contact* contact,size_t* budget,bool final_pose,
    physics_global_contact** rows,size_t* capacity,size_t* used)
{
    const bool advanced=physics_global_angular(a) || physics_global_angular(b);
    const bool mesh=a->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
        b->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH;
    const bool compound=a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND ||
        b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND;
    const bool spherical_mesh=mesh && physics_sphere_contact_pair(a,b);
    if ((mesh && (advanced || !final_pose)) || compound)
    {
        physics_contact_groups groups={0};
        groups.groups=scratch_owner->contact_group_scratch;
        groups.capacity=scratch_owner->contact_group_scratch_capacity;
        const henka_result r=mesh?
            physics_mesh_contact_groups(a,b,budget,final_pose||spherical_mesh,&groups):
            physics_compound_contact_groups(a,b,budget,&groups);
        scratch_owner->contact_group_scratch=groups.groups;
        scratch_owner->contact_group_scratch_capacity=groups.capacity;
        if (r!=HENKA_SUCCESS) return r;
        if (groups.count)
        {
            bool canonical=false;
            size_t closest=SIZE_MAX;
            double best=PHYSICS_CONTACT_GROUP_ALIGNMENT;
            if (spherical_mesh && !final_pose)
                for (size_t i=0;i<groups.count;++i)
                {
                    const double alignment=physics_contact_dot(groups.groups[i].witness.normal,contact->normal);
                    if (alignment>=best){closest=i;best=alignment;}
                }
            for (size_t i=0;i<groups.count;++i)
            {
                const physics_contact_group* g=&groups.groups[i];
                if (physics_contact_dot(g->witness.normal,contact->normal)>=PHYSICS_CONTACT_GROUP_ALIGNMENT)
                    canonical=true;
                /* A near-aligned mesh skin group must not substitute its
                 * tilted edge normal for the exact timed spherical blocker.
                 * At sub-millimetre seams that leaves an inward normal
                 * velocity and can eternally repeat the same zero-time
                 * cast. A sphere has one radial row per normal; use the
                 * actual timed witness, retaining distinct
                 * contact groups and the independent final-pose solver. */
                henka_result appended;
                if(i==closest)
                {
                    physics_contact_patch exact={0};
                    exact.count=1U;exact.points[0]=contact->point;
                    appended=physics_global_append(world,contact,&exact,final_pose,rows,capacity,used);
                }
                else appended=physics_global_append(world,&g->witness,&g->patch,final_pose,
                    rows,capacity,used);
                if (appended!=HENKA_SUCCESS) return appended;
            }
            /* A conservative angular interval may yield a near-contact
             * witness outside the exact skin. Do not lose that blocker. */
            if (final_pose || canonical) return HENKA_SUCCESS;
        }
    }
    physics_contact_patch patch={0};
    if ((physics_global_angular(a) || physics_global_angular(b)) &&
        !physics_patch_build(a,b,contact,&patch)) return HENKA_ERROR_NUMERIC_RANGE;
    if (!patch.count) {patch.count=1;patch.points[0]=contact->point;}
    return physics_global_append(world,contact,&patch,final_pose,rows,capacity,used);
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

static size_t physics_warm_find(const henka_physics_world* world,
    const physics_global_contact* pair,const bool* used)
{
    size_t match=SIZE_MAX;
    double best=0.999;
    for (size_t i=0;i<world->warm_source_count;++i)
    {
        const physics_warm_pair* previous=&world->warm_source[i];
        if (used[i] || previous->a!=pair->first->state.id || previous->b!=pair->second->state.id)
            continue;
        const double alignment=physics_contact_dot(previous->normal,pair->axes[0]);
        if (alignment>best) {match=i;best=alignment;}
    }
    return match;
}

static henka_result physics_warm_start(henka_physics_world* world,henka_physics_world* scratch_owner,physics_global_contact* pairs,size_t count,bool impact)
{
    /* A cached impulse is a guess for one solve, not an additional
     * force. Never warm start the final CCD solve after an impact. */
    if (world->continuous_collision!=impact) return HENKA_SUCCESS;
    if (!world->warm_source_count) return HENKA_SUCCESS;
    if (!henka_physics_reserve(
        (void**)&scratch_owner->warm_match_scratch,
        sizeof(*scratch_owner->warm_match_scratch),
        &scratch_owner->warm_match_scratch_capacity,
        world->warm_source_count))
        return HENKA_ERROR_OUT_OF_MEMORY;
    bool* used_groups=scratch_owner->warm_match_scratch;
    memset(used_groups,0,
        world->warm_source_count*sizeof(*used_groups));
    for (size_t i=0;i<count;++i)
    {
        physics_global_contact* pair=&pairs[i];
        const size_t match_group=physics_warm_find(world,pair,used_groups);
        if (match_group==SIZE_MAX) continue;
        used_groups[match_group]=true;
        const physics_warm_pair* previous=&world->warm_source[match_group];
        henka_physics_body_state* a=&pair->first->state;
        henka_physics_body_state* b=&pair->second->state;
        bool used[PHYSICS_WARM_MAX_POINTS]={0};
        for (size_t j=0;j<pair->count;++j)
        {
            physics_patch_point* row=&pair->rows[j];
            const double speed=physics_contact_dot(physics_patch_relative(a,b,row),pair->axes[0]);
            if (!isfinite(speed)) return HENKA_ERROR_NUMERIC_RANGE;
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
            if (!isfinite(n) || !isfinite(demand) || !isfinite(limit)) return HENKA_ERROR_NUMERIC_RANGE;
            if (demand>limit && demand>0) {u*=limit/demand;v*=limit/demand;}
            if (n==0) continue;
            if (!physics_patch_apply(a,b,row,pair->axes,0,n) ||
                !physics_patch_apply(a,b,row,pair->axes,1,u) ||
                !physics_patch_apply(a,b,row,pair->axes,2,v)) return HENKA_ERROR_NUMERIC_RANGE;
            row->lambda[0]=n;row->lambda[1]=u;row->lambda[2]=v;
            ++world->solver_stats.warm_started_rows;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result physics_warm_store(henka_physics_world* world,
    const physics_global_contact* pairs,size_t count,bool impact)
{
    if (world->continuous_collision!=impact || !count) return HENKA_SUCCESS;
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
                row->initial_speed< -PHYSICS_WARM_SPEED_LIMIT ||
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
    physics_warm_clear(world);
    world->warm_cache=next;world->warm_count=used;
    return HENKA_SUCCESS;
}

static henka_result physics_global_iterate(henka_physics_world* world,double dt,
    physics_global_contact* pairs,size_t count,bool include_position_bias)
{
    for (unsigned iteration=0;iteration<HENKA_PHYSICS_JOINT_ITERATIONS;++iteration)
    {
        for (size_t i=0;i<world->joint_count;++i)
        {
            const henka_physics_joint_state* joint=&world->joints[i];
            if (joint->desc.type==HENKA_PHYSICS_JOINT_SPRING) continue;
            const henka_result r=physics_joint_rows(world,joint,dt,include_position_bias);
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
    if (!henka_physics_reserve(
        (void**)&scratch_owner->global_contact_scratch,
        sizeof(*scratch_owner->global_contact_scratch),
        &scratch_owner->global_contact_scratch_capacity,count))
        return HENKA_ERROR_OUT_OF_MEMORY;
    physics_global_contact* pairs=scratch_owner->global_contact_scratch;
    size_t capacity=scratch_owner->global_contact_scratch_capacity;
    size_t used=0;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0;i<world->contact_count && result==HENKA_SUCCESS;++i)
    {
        const henka_physics_contact* c=&world->contacts[i];
        if (c->is_trigger) continue;
        const henka_physics_body_record* a=henka_physics_find_body_const(world,c->body_a);
        const henka_physics_body_record* b=henka_physics_find_body_const(world,c->body_b);
        if (henka_physics_inverse_mass(&a->state)+henka_physics_inverse_mass(&b->state)<=0) continue;
        result=physics_global_collect_pair(world,scratch_owner,&a->state,&b->state,c,budget,true,&pairs,&capacity,&used);
    }
    if (result==HENKA_SUCCESS)
    {
        world->solver_stats.solid_pairs=count;
        world->solver_stats.manifold_groups=used;
        world->solver_stats.iterations=HENKA_PHYSICS_JOINT_ITERATIONS;
        for (size_t i=0;i<used;++i) world->solver_stats.contact_rows+=pairs[i].count;
        result=physics_warm_start(world,scratch_owner,pairs,used,false);
    }
    if (result==HENKA_SUCCESS) result=physics_global_iterate(world,dt,pairs,used,false);
    if (result==HENKA_SUCCESS) result=physics_warm_store(world,pairs,used,false);
    scratch_owner->global_contact_scratch=pairs;
    scratch_owner->global_contact_scratch_capacity=capacity;
    if (used) memset(pairs,0,used*sizeof(*pairs));
    return result;
}

/* Resolve all earliest-time blockers at one pose. Capture every row
 * before velocity updates so restitution cannot depend on pair order.
 * A single primitive non-mesh pair retains its legacy impulse path. */
static henka_result physics_solve_impact_batch(henka_physics_world* world,henka_physics_world* scratch_owner,double dt,
    const henka_physics_contact* contacts,size_t count,size_t* budget,bool initial_contact)
{
    if (!count || !scratch_owner) return HENKA_ERROR_INVALID_STATE;
    henka_physics_body_record* first=henka_physics_find_body(world,contacts[0].body_a);
    henka_physics_body_record* second=henka_physics_find_body(world,contacts[0].body_b);
    if (!first || !second) return HENKA_ERROR_INVALID_STATE;
    if (count==1U && !physics_global_angular(&first->state) && !physics_global_angular(&second->state) &&
        first->state.collider.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH &&
        second->state.collider.shape!=HENKA_PHYSICS_SHAPE_TRIANGLE_MESH)
    {
        const henka_result r=physics_ccd_resolve(world,first,second,contacts,budget);
        if (r!=HENKA_SUCCESS) return r;
        if (!henka_physics_body_candidate_valid(first) || !henka_physics_body_candidate_valid(second))
            return HENKA_ERROR_NUMERIC_RANGE;
        const henka_result coupled=physics_coupled_impact_solve(world,dt,contacts);
        if (coupled==HENKA_SUCCESS)
        {
            ++world->solver_stats.impact_batches;
            ++world->solver_stats.impact_pairs;
            ++world->solver_stats.impact_rows;
        }
        return coupled;
    }
    physics_global_contact* pairs=scratch_owner->global_contact_scratch;
    size_t capacity=scratch_owner->global_contact_scratch_capacity;
    size_t used=0;
    henka_result result=HENKA_SUCCESS;
    for (size_t i=0;i<count && result==HENKA_SUCCESS;++i)
    {
        const henka_physics_contact* c=&contacts[i];
        const henka_physics_body_record* a=henka_physics_find_body_const(world,c->body_a);
        const henka_physics_body_record* b=henka_physics_find_body_const(world,c->body_b);
        if (!a || !b || c->is_trigger) {result=HENKA_ERROR_INVALID_STATE;break;}
        result=physics_global_collect_pair(world,scratch_owner,&a->state,&b->state,c,budget,false,&pairs,&capacity,&used);
    }
    if (result==HENKA_SUCCESS && initial_contact)
    {
        const size_t before=world->solver_stats.warm_started_rows;
        result=physics_warm_start(world,scratch_owner,pairs,used,true);
        world->solver_stats.impact_warm_started_rows+=world->solver_stats.warm_started_rows-before;
    }
    if (result==HENKA_SUCCESS) result=physics_global_iterate(world,dt,pairs,used,true);
    if (result==HENKA_SUCCESS && initial_contact)
        result=physics_warm_store(world,pairs,used,true);
    if (result==HENKA_SUCCESS)
    {
        ++world->solver_stats.impact_batches;
        world->solver_stats.impact_pairs+=count;
        for (size_t i=0;i<used;++i) world->solver_stats.impact_rows+=pairs[i].count;
    }
    scratch_owner->global_contact_scratch=pairs;
    scratch_owner->global_contact_scratch_capacity=capacity;
    if (used) memset(pairs,0,used*sizeof(*pairs));
    return result;
}
