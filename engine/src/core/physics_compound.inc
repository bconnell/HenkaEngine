/* Expand one bounded part into an ephemeral body state. The original
 * body ID and filter policy remain the authority. No child is registered
 * with the scene or independently integrated. */
static bool physics_compound_child(const henka_physics_body_state* parent,size_t i,
    henka_physics_body_state* out)
{
    *out=*parent;
    if (parent->collider.shape!=HENKA_PHYSICS_SHAPE_COMPOUND) return i==0;
    if (i>=parent->collider.data.compound.count) return false;
    const henka_physics_compound_part* part=&parent->collider.data.compound.parts[i];
    const float scale=parent->transform.scale.x;
    const henka_vec3 offset=henka_quat_rotate_vec3(parent->transform.rotation,part->position);
    if (!henka_physics_try_add_scaled_vec3(parent->transform.position,offset,scale,&out->transform.position))
        return false;
    out->transform.rotation=henka_quat_normalize(henka_quat_multiply(parent->transform.rotation,part->rotation));
    out->collider=(henka_physics_collider_desc){0};
    out->collider.shape=part->shape;
    out->collider.layer=parent->collider.layer;out->collider.mask=parent->collider.mask;
    out->collider.is_trigger=parent->collider.is_trigger;
    if (part->shape==HENKA_PHYSICS_SHAPE_SPHERE) out->collider.data.sphere.radius=part->radius;
    else out->collider.data.box.half_extents=part->half_extents;
    return henka_physics_quaternion_normalized(out->transform.rotation) &&
        henka_physics_geometry_valid(out->transform,out->collider);
}

/* Unit-mass inertia in the parent frame: volume fractions, rotated
 * local tensors and the parallel-axis term for each child. The
 * validated local center of mass is the parent origin. */
static bool physics_compound_inverse_inertia(const henka_physics_body_state* body,henka_vec3 torque,henka_vec3* out)
{
    *out=(henka_vec3){0,0,0};
    const double inverse=henka_physics_inverse_mass(body);
    if (inverse==0) return true;
    const double scale=body->transform.scale.x;
    double inertia[3][3]={{0}},total=0;
    const henka_vec3 unit[3]={{1,0,0},{0,1,0},{0,0,1}};
    for (size_t i=0;i<body->collider.data.compound.count;++i)
    {
        const henka_physics_compound_part* p=&body->collider.data.compound.parts[i];
        double volume,diag[3];
        if (p->shape==HENKA_PHYSICS_SHAPE_SPHERE)
        {
            const double r=p->radius;
            volume=4.1887902047863909846*r*r*r;
            diag[0]=diag[1]=diag[2]=0.4*r*r;
        }
        else
        {
            const double x=p->half_extents.x,y=p->half_extents.y,z=p->half_extents.z;
            volume=8*x*y*z;
            diag[0]=(y*y+z*z)/3;diag[1]=(x*x+z*z)/3;diag[2]=(x*x+y*y)/3;
        }
        total+=volume;
        const double center[3]={p->position.x,p->position.y,p->position.z};
        const double distance=physics_ccd_dot(center,center);
        for (size_t k=0;k<3U;++k)
        {
            const henka_vec3 rotated=henka_quat_rotate_vec3(p->rotation,unit[k]);
            const double axis[3]={rotated.x,rotated.y,rotated.z};
            for (size_t a=0;a<3U;++a)
                for (size_t b=0;b<3U;++b)
                    inertia[a][b]+=volume*diag[k]*axis[a]*axis[b];
        }
        for (size_t a=0;a<3U;++a)
            for (size_t b=0;b<3U;++b)
                inertia[a][b]+=volume*((a==b?distance:0)-center[a]*center[b]);
    }
    if (!(total>0) || !isfinite(total)) return false;
    double matrix[3][4];
    const henka_quat rotation=body->transform.rotation;
    const henka_vec3 local=henka_quat_rotate_vec3((henka_quat){-rotation.x,-rotation.y,-rotation.z,rotation.w},torque);
    const double rhs[3]={local.x,local.y,local.z};
    double magnitude=0;
    for (size_t a=0;a<3U;++a)
        for (size_t b=0;b<3U;++b)
        {
            matrix[a][b]=inertia[a][b]/total;
            magnitude=fmax(magnitude,fabs(matrix[a][b]));
        }
    if (!(magnitude>0) || !isfinite(magnitude)) return false;
    for (size_t a=0;a<3U;++a)
    {
        for (size_t b=0;b<3U;++b) matrix[a][b]/=magnitude;
        matrix[a][3]=rhs[a]*inverse/(scale*scale*magnitude);
    }
    /* Pivoted solve, avoiding an unchecked determinant or singular tensor. */
    for (size_t a=0;a<3U;++a)
    {
        size_t pivot=a;
        for (size_t k=a+1;k<3U;++k) if (fabs(matrix[k][a])>fabs(matrix[pivot][a])) pivot=k;
        if (fabs(matrix[pivot][a])<1e-12) return false;
        for (size_t k=0;k<4U;++k)
        {const double temp=matrix[a][k];matrix[a][k]=matrix[pivot][k];matrix[pivot][k]=temp;}
        const double divisor=matrix[a][a];
        for (size_t k=a;k<4U;++k) matrix[a][k]/=divisor;
        for (size_t b=0;b<3U;++b)
        {
            if (b==a) continue;
            const double factor=matrix[b][a];
            for (size_t k=a;k<4U;++k) matrix[b][k]-=factor*matrix[a][k];
        }
    }
    henka_vec3 result;
    if (!henka_physics_try_vec3(matrix[0][3],matrix[1][3],matrix[2][3],&result)) return false;
    *out=henka_quat_rotate_vec3(rotation,result);
    return henka_physics_is_finite_vec3(*out);
}
