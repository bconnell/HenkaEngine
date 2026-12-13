/* A body pair can support independent normals without blending them
 * into a fictitious contact surface. Each group retains actual extremal
 * witnesses; allocation failures reject the candidate transaction. */
#define PHYSICS_CONTACT_GROUP_ALIGNMENT 0.99999

typedef struct physics_contact_group
{
    henka_physics_contact witness;
    henka_vec3 axes[3];
    physics_compound_patch_selection selection;
    physics_contact_patch patch;
} physics_contact_group;

typedef struct physics_contact_groups
{
    size_t count;
    size_t capacity;
    physics_contact_group* groups;
} physics_contact_groups;

static henka_result physics_contact_groups_offer(physics_contact_groups* groups,
    const henka_physics_contact* witness,const physics_contact_patch* patch)
{
    size_t index=SIZE_MAX;
    double best=PHYSICS_CONTACT_GROUP_ALIGNMENT;
    if (!henka_physics_contact_valid(witness) || witness->is_trigger)
        return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0;i<groups->count;++i)
    {
        const double alignment=physics_contact_dot(groups->groups[i].axes[0],witness->normal);
        if (alignment>=best) {index=i;best=alignment;}
    }
    if (index==SIZE_MAX)
    {
        size_t required;
        if (!henka_checked_size_add(groups->count,1U,&required) ||
            !henka_physics_reserve(
                (void**)&groups->groups,sizeof(*groups->groups),
                &groups->capacity,required))
            return HENKA_ERROR_OUT_OF_MEMORY;
        index=groups->count++;
        physics_contact_group* group=&groups->groups[index];
        *group=(physics_contact_group){0};
        group->witness=*witness;
        if (!physics_patch_basis(witness->normal,group->axes)) return HENKA_ERROR_NUMERIC_RANGE;
    }
    physics_contact_group* group=&groups->groups[index];
    /* Keep the group's original normal and selection origin stable.
     * Penetration is the deepest actual witness in the group. */
    group->witness.penetration=fmaxf(group->witness.penetration,witness->penetration);
    if (!patch->count)
    {
        if (!physics_compound_patch_offer(&group->selection,witness->point,
            group->witness.point,group->axes[1],group->axes[2]))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    for (size_t i=0;i<patch->count;++i)
        if (!physics_compound_patch_offer(&group->selection,patch->points[i],
            group->witness.point,group->axes[1],group->axes[2]))
            return HENKA_ERROR_NUMERIC_RANGE;
    return HENKA_SUCCESS;
}

static henka_result physics_contact_groups_finalize(physics_contact_groups* groups)
{
    for (size_t i=0;i<groups->count;++i)
    {
        physics_contact_group* group=&groups->groups[i];
        group->patch.count=0;
        for (size_t j=0;j<PHYSICS_PATCH_MAX_POINTS;++j)
            if (group->selection.present[j])
            {
                const henka_vec3 point=group->selection.points[j];
                const double p[3]={point.x,point.y,point.z};
                if (!physics_patch_add(&group->patch,p)) return HENKA_ERROR_NUMERIC_RANGE;
            }
        if (!group->patch.count)
        {
            group->patch.count=1;
            group->patch.points[0]=group->witness.point;
        }
    }
    return HENKA_SUCCESS;
}

static henka_result physics_compound_contact_groups(const henka_physics_body_state* a,
    const henka_physics_body_state* b,size_t* budget,physics_contact_groups* groups)
{
    groups->count=0;
    const size_t na=a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?a->collider.data.compound.count:1U;
    const size_t nb=b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?b->collider.data.compound.count:1U;
    for (size_t i=0;i<na;++i)
    {
        henka_physics_body_state x;
        if (!physics_compound_child(a,i,&x)) return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t j=0;j<nb;++j)
        {
            if (!*budget) return HENKA_ERROR_LIMIT;
            --*budget;
            henka_physics_body_state y;
            if (!physics_compound_child(b,j,&y)) return HENKA_ERROR_NUMERIC_RANGE;
            bool supported,hit;
            double fraction;
            henka_physics_contact witness;
            const henka_result cast=physics_ccd_cast_single(&x,&y,0,PHYSICS_CCD_MESH_OBSERVE,
                budget,&supported,&hit,&fraction,&witness);
            if (cast!=HENKA_SUCCESS) return cast;
            if (!supported || !hit) continue;
            physics_contact_patch patch;
            if (!physics_patch_build(&x,&y,&witness,&patch)) return HENKA_ERROR_NUMERIC_RANGE;
            const henka_result offered=physics_contact_groups_offer(groups,&witness,&patch);
            if (offered!=HENKA_SUCCESS) return offered;
        }
    }
    return physics_contact_groups_finalize(groups);
}
