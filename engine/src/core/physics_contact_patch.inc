/* Fixed-size contact patches for explicit oriented-box face contacts.
 * The canonical pair witness and events remain unchanged. No persistent
 * cache, extra rigid bodies, or allocation is needed for these rows. */
#define PHYSICS_PATCH_MAX_POINTS 8U
#define PHYSICS_PATCH_SKIN 0.0001

typedef struct physics_patch_point
{
    henka_vec3 point;
    henka_vec3 ra,rb;
    henka_vec3 ia[3],ib[3];
    double effective[3][3];
    double lambda[3];
    double bounce;
    double initial_speed;
    bool angular;
} physics_patch_point;

typedef struct physics_contact_patch
{
    henka_vec3 points[PHYSICS_PATCH_MAX_POINTS];
    size_t count;
} physics_contact_patch;

static bool physics_patch_box_shape(henka_physics_shape_type shape)
{
    return shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX || shape==HENKA_PHYSICS_SHAPE_BOX;
}

static bool physics_patch_add(physics_contact_patch* patch,const double p[3])
{
    henka_vec3 point;
    if (!henka_physics_try_vec3(p[0],p[1],p[2],&point)) return false;
    for (size_t i=0;i<patch->count;++i)
        if (hypot(hypot((double)point.x-patch->points[i].x,
            (double)point.y-patch->points[i].y),(double)point.z-patch->points[i].z)<1e-6)
            return true;
    if (patch->count>=PHYSICS_PATCH_MAX_POINTS) return false;
    patch->points[patch->count++]=point;
    return true;
}

static bool physics_patch_plane(const henka_physics_body_state* body,
    const henka_physics_body_state* plane,physics_contact_patch* patch)
{
    physics_obb box;
    if (!physics_obb_build(body,&box)) return false;
    const henka_vec3 n=henka_physics_plane_world_normal(plane);
    const henka_vec3 origin=henka_physics_collider_center(plane);
    const double normal[3]={n.x,n.y,n.z};
    const double offset=physics_ccd_dot(normal,box.center)-
        physics_contact_dot(n,origin)-plane->collider.data.plane.offset;
    const double minimum=offset-physics_obb_support(&box,normal);
    if (minimum>PHYSICS_PATCH_SKIN) return true;
    for (size_t i=0;i<8U;++i)
    {
        const double local[3]={i&1U?box.half[0]:-box.half[0],
            i&2U?box.half[1]:-box.half[1],i&4U?box.half[2]:-box.half[2]};
        double p[3];physics_obb_world(&box,local,p);
        const double gap=offset+physics_ccd_dot(normal,p);
        /* Only the actual supporting feature. A buried opposite face
         * is not an independent support contact. */
        if (gap>minimum+PHYSICS_PATCH_SKIN || gap>PHYSICS_PATCH_SKIN) continue;
        for (size_t k=0;k<3U;++k) p[k]+=box.center[k];
        if (!physics_patch_add(patch,p)) return false;
    }
    return true;
}

static size_t physics_patch_axis(const physics_obb* box,const double normal[3],double* alignment)
{
    size_t best=0;*alignment=physics_ccd_dot(box->axes[0],normal);
    for (size_t i=1;i<3U;++i)
    {
        const double dot=physics_ccd_dot(box->axes[i],normal);
        if (fabs(dot)>fabs(*alignment)) {best=i;*alignment=dot;}
    }
    return best;
}

/* Clip a convex quadrilateral against four reference-face side planes.
 * A rectangle clipped by four halfplanes has at most eight vertices. */
static bool physics_patch_clip(double polygon[PHYSICS_PATCH_MAX_POINTS][3],size_t* count,
    size_t axis,double sign,double limit)
{
    double next[PHYSICS_PATCH_MAX_POINTS][3];
    size_t n=0;
    if (!*count) return true;
    for (size_t i=0;i<*count;++i)
    {
        const double* a=polygon[(i+*count-1U)%*count];
        const double* b=polygon[i];
        const double da=sign*a[axis]-limit,db=sign*b[axis]-limit;
        if (!isfinite(da) || !isfinite(db)) return false;
        if ((da>0 && db<0) || (da<0 && db>0))
        {
            if (n>=PHYSICS_PATCH_MAX_POINTS) return false;
            const double t=da/(da-db);
            for (size_t k=0;k<3U;++k) next[n][k]=a[k]+(b[k]-a[k])*t;
            ++n;
        }
        if (db<=0)
        {
            if (n>=PHYSICS_PATCH_MAX_POINTS) return false;
            memcpy(next[n++],b,sizeof(next[0]));
        }
    }
    memcpy(polygon,next,n*sizeof(next[0]));*count=n;
    return true;
}

static bool physics_patch_boxes(const henka_physics_body_state* a,const henka_physics_body_state* b,
    const henka_physics_contact* contact,physics_contact_patch* patch)
{
    physics_obb x,y;
    if (!physics_obb_build(a,&x) || !physics_obb_build(b,&y)) return false;
    const double n[3]={contact->normal.x,contact->normal.y,contact->normal.z};
    double dot_x,dot_y;
    const size_t ax=physics_patch_axis(&x,n,&dot_x),ay=physics_patch_axis(&y,n,&dot_y);
    /* A cross-product SAT axis is an edge-edge witness; do not invent
     * a face manifold when neither box has the selected face normal. */
    if (fmax(fabs(dot_x),fabs(dot_y))<1.0-1e-6) return true;
    const bool reverse=fabs(dot_y)>fabs(dot_x)+1e-7;
    const physics_obb* ref=reverse?&y:&x;
    const physics_obb* inc=reverse?&x:&y;
    const size_t axis=reverse?ay:ax;
    const double sign=(reverse?-dot_y:dot_x)<0?-1:1;
    double outward[3];
    for (size_t i=0;i<3U;++i) outward[i]=sign*ref->axes[axis][i];
    double incident_dot;
    const size_t incident_axis=physics_patch_axis(inc,outward,&incident_dot);
    const double incident_sign=incident_dot>0?-1:1;
    const size_t u=(axis+1U)%3U,v=(axis+2U)%3U;
    const size_t iu=(incident_axis+1U)%3U,iv=(incident_axis+2U)%3U;
    const int corner[4][2]={{-1,-1},{1,-1},{1,1},{-1,1}};
    double polygon[PHYSICS_PATCH_MAX_POINTS][3];
    size_t count=4;
    for (size_t i=0;i<4U;++i)
    {
        double local[3],world[3];
        local[incident_axis]=incident_sign*inc->half[incident_axis];
        local[iu]=corner[i][0]*inc->half[iu];local[iv]=corner[i][1]*inc->half[iv];
        physics_obb_world(inc,local,world);
        for (size_t k=0;k<3U;++k) world[k]+=inc->center[k]-ref->center[k];
        physics_obb_local(ref,world,polygon[i]);
    }
    if (!physics_patch_clip(polygon,&count,u,1,ref->half[u]) ||
        !physics_patch_clip(polygon,&count,u,-1,ref->half[u]) ||
        !physics_patch_clip(polygon,&count,v,1,ref->half[v]) ||
        !physics_patch_clip(polygon,&count,v,-1,ref->half[v])) return false;
    for (size_t i=0;i<count;++i)
    {
        const double gap=sign*polygon[i][axis]-ref->half[axis];
        if (gap>PHYSICS_PATCH_SKIN) continue;
        /* Midpoint of the two actual contacting surfaces. */
        polygon[i][axis]-=sign*gap*0.5;
        double world[3];physics_obb_world(ref,polygon[i],world);
        for (size_t k=0;k<3U;++k) world[k]+=ref->center[k];
        if (!physics_patch_add(patch,world)) return false;
    }
    return true;
}

static bool physics_patch_build(const henka_physics_body_state* a,const henka_physics_body_state* b,
    const henka_physics_contact* contact,physics_contact_patch* patch)
{
    patch->count=0;
    const bool box_a=physics_patch_box_shape(a->collider.shape);
    const bool box_b=physics_patch_box_shape(b->collider.shape);
    if (box_a && b->collider.shape==HENKA_PHYSICS_SHAPE_PLANE)
        return physics_patch_plane(a,b,patch);
    if (box_b && a->collider.shape==HENKA_PHYSICS_SHAPE_PLANE)
        return physics_patch_plane(b,a,patch);
    if (box_a && box_b) return physics_patch_boxes(a,b,contact,patch);
    return true;
}

static bool physics_patch_apply(henka_physics_body_state* a,henka_physics_body_state* b,
    const physics_patch_point* row,const henka_vec3 axes[3],size_t axis,double impulse)
{
    const double ma=henka_physics_inverse_mass(a),mb=henka_physics_inverse_mass(b);
    henka_vec3 va,vb,wa,wb;
    if (!henka_physics_try_add_scaled_vec3(a->linear_velocity,axes[axis],-impulse*ma,&va) ||
        !henka_physics_try_add_scaled_vec3(b->linear_velocity,axes[axis],impulse*mb,&vb) ||
        !henka_physics_try_add_scaled_vec3(a->angular_velocity,row->ia[axis],-impulse,&wa) ||
        !henka_physics_try_add_scaled_vec3(b->angular_velocity,row->ib[axis],impulse,&wb)) return false;
    a->linear_velocity=va;b->linear_velocity=vb;a->angular_velocity=wa;b->angular_velocity=wb;
    return true;
}

static henka_vec3 physics_patch_relative(const henka_physics_body_state* a,
    const henka_physics_body_state* b,const physics_patch_point* row)
{
    const henka_vec3 zero={0,0,0};
    const henka_vec3 va=row->angular?physics_contact_velocity(a,row->ra):
        (a->type==HENKA_PHYSICS_BODY_STATIC?zero:a->linear_velocity);
    const henka_vec3 vb=row->angular?physics_contact_velocity(b,row->rb):
        (b->type==HENKA_PHYSICS_BODY_STATIC?zero:b->linear_velocity);
    return henka_vec3_subtract(vb,va);
}

static bool physics_patch_prepare(henka_physics_body_state* a,henka_physics_body_state* b,
    henka_vec3 point,const henka_vec3 axes[3],double restitution,bool angular,physics_patch_point* row)
{
    *row=(physics_patch_point){0};
    row->point=point;row->angular=angular;
    if (angular)
    {
        row->ra=henka_vec3_subtract(point,henka_physics_collider_center(a));
        row->rb=henka_vec3_subtract(point,henka_physics_collider_center(b));
        if (!henka_physics_is_finite_vec3(row->ra) || !henka_physics_is_finite_vec3(row->rb)) return false;
    }
    const double mass=henka_physics_inverse_mass(a)+henka_physics_inverse_mass(b);
    henka_vec3 ja[3],jb[3];
    for (size_t i=0;i<3U;++i)
    {
        ja[i]=henka_vec3_cross(row->ra,axes[i]);jb[i]=henka_vec3_cross(row->rb,axes[i]);
        if (angular && (!physics_joint_inverse_inertia(a,ja[i],&row->ia[i]) ||
            !physics_joint_inverse_inertia(b,jb[i],&row->ib[i]))) return false;
    }
    for (size_t i=0;i<3U;++i)
        for (size_t j=0;j<3U;++j)
        {
            row->effective[i][j]=mass*physics_contact_dot(axes[i],axes[j])+
                physics_contact_dot(ja[i],row->ia[j])+physics_contact_dot(jb[i],row->ib[j]);
            if (!isfinite(row->effective[i][j])) return false;
        }
    const henka_vec3 relative=physics_patch_relative(a,b,row);
    const double speed=physics_contact_dot(relative,axes[0]);
    if (!isfinite(speed) || row->effective[0][0]<=0) return false;
    row->initial_speed=speed;
    row->bounce=fmax(0,-speed*restitution);
    return true;
}

/* One accumulated row, reusable by both the impact patch and the global
 * final-pose solver. Signed increments can release previous impulses. */
static bool physics_patch_iterate(henka_physics_body_state* a,henka_physics_body_state* b,
    physics_patch_point* row,const henka_vec3 axes[3],double mu_static,double mu_dynamic)
{
    henka_vec3 relative=physics_patch_relative(a,b,row);
    const double speed=physics_contact_dot(relative,axes[0]);
    const double next=fmax(0,row->lambda[0]+(row->bounce-speed)/row->effective[0][0]);
    if (!isfinite(speed) || !isfinite(next) ||
        !physics_patch_apply(a,b,row,axes,0,next-row->lambda[0])) return false;
    row->lambda[0]=next;
    if (mu_static==0 && mu_dynamic==0) return true;
    relative=physics_patch_relative(a,b,row);
    const double u=physics_contact_dot(relative,axes[1]),v=physics_contact_dot(relative,axes[2]);
    const double k11=row->effective[1][1],k12=row->effective[1][2];
    const double k21=row->effective[2][1],k22=row->effective[2][2];
    const double determinant=k11*k22-k12*k21;
    if (!isfinite(determinant) || determinant<=0 || !isfinite(u) || !isfinite(v)) return false;
    double fu=row->lambda[1]+(-k22*u+k12*v)/determinant;
    double fv=row->lambda[2]+(k21*u-k11*v)/determinant;
    const double demand=hypot(fu,fv),limit=mu_dynamic*next;
    if (!isfinite(demand) || !isfinite(limit)) return false;
    if (demand>mu_static*next && demand>0)
    {
        const double factor=fmin(1,limit/demand);
        fu*=factor;fv*=factor;
    }
    if (!physics_patch_apply(a,b,row,axes,1,fu-row->lambda[1]) ||
        !physics_patch_apply(a,b,row,axes,2,fv-row->lambda[2])) return false;
    row->lambda[1]=fu;row->lambda[2]=fv;
    return true;
}

static bool physics_patch_basis(henka_vec3 normal,henka_vec3 axes[3])
{
    const henka_vec3 seed=fabsf(normal.x)<0.7f?(henka_vec3){1,0,0}:(henka_vec3){0,1,0};
    const henka_vec3 cross=henka_vec3_cross(normal,seed);
    const double length=hypot(hypot((double)cross.x,cross.y),cross.z);
    axes[0]=normal;
    if (!(length>0) || !henka_physics_try_scale_vec3(cross,1/length,&axes[1])) return false;
    axes[2]=henka_vec3_cross(normal,axes[1]);
    return true;
}

static bool physics_patch_correct(henka_physics_body_state* a,henka_physics_body_state* b,
    henka_vec3 normal,double penetration)
{
    const double ma=henka_physics_inverse_mass(a),mb=henka_physics_inverse_mass(b);
    if (ma+mb<=0) return true;
    const double correction=fmax(0,penetration-0.001)*0.75/(ma+mb);
    henka_vec3 pa,pb;
    if (!henka_physics_try_add_scaled_vec3(a->transform.position,normal,-correction*ma,&pa) ||
        !henka_physics_try_add_scaled_vec3(b->transform.position,normal,correction*mb,&pb)) return false;
    a->transform.position=pa;b->transform.position=pb;
    return true;
}

/* The impact path uses the same accumulated rows in a single pair. */
static bool physics_patch_solve(henka_physics_body_state* a,henka_physics_body_state* b,
    const physics_contact_patch* patch,const henka_physics_contact* contact)
{
    if (henka_physics_inverse_mass(a)+henka_physics_inverse_mass(b)<=0 || contact->is_trigger) return true;
    henka_vec3 axes[3];
    if (!physics_patch_basis(contact->normal,axes)) return false;
    physics_patch_point rows[PHYSICS_PATCH_MAX_POINTS];
    const double restitution=fmax(a->material.restitution,b->material.restitution);
    const double mu_static=sqrt((double)a->material.static_friction*b->material.static_friction);
    const double mu_dynamic=sqrt((double)a->material.dynamic_friction*b->material.dynamic_friction);
    for (size_t i=0;i<patch->count;++i)
        if (!physics_patch_prepare(a,b,patch->points[i],axes,restitution,true,&rows[i])) return false;
    for (unsigned iteration=0;iteration<HENKA_PHYSICS_JOINT_ITERATIONS;++iteration)
        for (size_t i=0;i<patch->count;++i)
            if (!physics_patch_iterate(a,b,&rows[i],axes,mu_static,mu_dynamic)) return false;
    return physics_patch_correct(a,b,contact->normal,contact->penetration);
}
