/* Conservative angular motion, using actual midpoint poses and
 * enclosures of every point's motion over a time interval. This is not
 * endpoint sampling: a clear envelope certifies the entire interval. */
static double physics_angular_length(henka_vec3 v)
{
    return hypot(hypot((double)v.x,v.y),v.z);
}

static bool physics_angular_changes_geometry(const henka_physics_body_state* b)
{
    return b->type!=HENKA_PHYSICS_BODY_STATIC &&
        (b->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX || b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND) &&
        physics_angular_length(b->angular_velocity)>0;
}

static bool physics_angular_pose(const henka_physics_body_state* b,double time,henka_physics_body_state* out)
{
    *out=*b;
    if (b->type==HENKA_PHYSICS_BODY_STATIC || time==0) return true;
    if (!henka_physics_try_add_scaled_vec3(b->transform.position,b->linear_velocity,time,&out->transform.position))
        return false;
    const double speed=physics_angular_length(b->angular_velocity);
    if (speed>0)
    {
        henka_vec3 axis;
        float angle;
        if (!henka_physics_try_scale_vec3(b->angular_velocity,1/speed,&axis) ||
            !henka_physics_try_float(speed*time,&angle)) return false;
        const henka_quat q=henka_quat_from_axis_angle(axis,angle);
        out->transform.rotation=henka_quat_normalize(henka_quat_multiply(q,b->transform.rotation));
    }
    return henka_physics_quaternion_normalized(out->transform.rotation) &&
        henka_physics_geometry_valid(out->transform,out->collider);
}

/* Optional center orbit for the existing interval certifier. Store the
 * initial radial vector in double precision: a large shared world origin
 * must not lose the local hinge radius through float subtraction. */
typedef struct physics_angular_orbit
{
    henka_vec3 pivot;
    double radial[3],axis[3],radius,speed;
} physics_angular_orbit;

static bool physics_angular_pose_path(const henka_physics_body_state* body,double time,
    const physics_angular_orbit* orbit,henka_physics_body_state* out)
{
    if (!orbit) return physics_angular_pose(body,time,out);
    *out=*body;
    if(time==0) return true;
    const double half=orbit->speed*time*0.5;
    if (!isfinite(half)) return false;
    const double sn=sin(half),cs=cos(half);
    henka_quat delta;
    if (!henka_physics_try_float(orbit->axis[0]*sn,&delta.x) ||
        !henka_physics_try_float(orbit->axis[1]*sn,&delta.y) ||
        !henka_physics_try_float(orbit->axis[2]*sn,&delta.z) ||
        !henka_physics_try_float(cs,&delta.w)) return false;
    delta=henka_quat_normalize(delta);
    if (!henka_physics_quaternion_normalized(delta)) return false;
    /* Rotate the center using the same delta quaternion as the rendered
     * box orientation. Evaluate q*v*q^-1 in double precision. */
    const double x=delta.x,y=delta.y,z=delta.z,w=delta.w;
    const double a=orbit->radial[0],b=orbit->radial[1],c=orbit->radial[2];
    const double tx=2*(y*c-z*b),ty=2*(z*a-x*c),tz=2*(x*b-y*a);
    if (!henka_physics_try_vec3(
            (double)orbit->pivot.x+a+w*tx+y*tz-z*ty,
            (double)orbit->pivot.y+b+w*ty+z*tx-x*tz,
            (double)orbit->pivot.z+c+w*tz+x*ty-y*tx,
            &out->transform.position)) return false;
    out->transform.rotation=henka_quat_normalize(
        henka_quat_multiply(delta,body->transform.rotation));
    return henka_physics_quaternion_normalized(out->transform.rotation) &&
        henka_physics_geometry_valid(out->transform,out->collider);
}

static bool physics_angular_radius(const henka_physics_body_state* b,double* radius)
{
    *radius=0;
    if (b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND)
    {
        const double scale=b->transform.scale.x;
        for (size_t i=0;i<b->collider.data.compound.count;++i)
        {
            const henka_physics_compound_part* p=&b->collider.data.compound.parts[i];
            const double r=p->shape==HENKA_PHYSICS_SHAPE_SPHERE?p->radius:physics_angular_length(p->half_extents);
            *radius=fmax(*radius,scale*(physics_angular_length(p->position)+r));
        }
    }
    else if (b->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX || b->collider.shape==HENKA_PHYSICS_SHAPE_BOX)
        *radius=physics_angular_length(henka_physics_box_extents(b));
    else if (b->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
        *radius=henka_physics_sphere_radius(b);
    else if (b->collider.shape==HENKA_PHYSICS_SHAPE_CAPSULE)
        *radius=henka_physics_capsule_radius(b)+henka_physics_capsule_half_height(b);
    else return false;
    return isfinite(*radius) && *radius>0;
}

/* A fixed separating axis can certify the entire remaining linear center
 * segment after a resolved impact. The centered sphere is rotation
 * invariant; every centered OBB point moves at most radius*angular_speed
 * along that axis per second. A strictly larger outward relative speed
 * therefore cannot create a new penetration beyond the declared angular
 * skin. Include float pose publication error, and decline every shape or
 * motion not covered by this proof. This is not a permissive grazing skip. */
static bool physics_angular_separating_after_impact(
    const henka_physics_body_state* a,const henka_physics_body_state* b,
    henka_vec3 normal,double remaining)
{
    const henka_physics_body_state* sphere=a->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE?a:b;
    const henka_physics_body_state* box=sphere==a?b:a;
    if (sphere->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE ||
        box->collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        sphere->type!=HENKA_PHYSICS_BODY_DYNAMIC || box->type!=HENKA_PHYSICS_BODY_KINEMATIC ||
        physics_angular_length(box->collider.offset)!=0 ||
        physics_angular_length(sphere->collider.offset)!=0 ||
        !(remaining>0) || !isfinite(remaining))
        return false;
    physics_obb obb;
    double radius;
    if (!physics_obb_build(box,&obb) || !physics_angular_radius(box,&radius)) return false;
    const double length=physics_angular_length(normal);
    if (!(length>0) || !isfinite(length)) return false;
    const double sign=sphere==a?1.0:-1.0;
    const double n[]={sign*normal.x/length,sign*normal.y/length,sign*normal.z/length};
    const henka_vec3 sc=henka_physics_collider_center(sphere);
    const double gap=(obb.center[0]-sc.x)*n[0]+(obb.center[1]-sc.y)*n[1]+
        (obb.center[2]-sc.z)*n[2]-physics_obb_support(&obb,n)-henka_physics_sphere_radius(sphere);
    const double relative=((double)box->linear_velocity.x-sphere->linear_velocity.x)*n[0]+
        ((double)box->linear_velocity.y-sphere->linear_velocity.y)*n[1]+
        ((double)box->linear_velocity.z-sphere->linear_velocity.z)*n[2];
    const double rate=(1+8.0*FLT_EPSILON)*physics_angular_length(box->angular_velocity)*radius;
    const double padding=16.0*FLT_EPSILON*fmax(1.0,
        physics_angular_length(box->transform.position)+physics_angular_length(sphere->transform.position)+
        radius+henka_physics_sphere_radius(sphere)+
        (physics_angular_length(box->linear_velocity)+physics_angular_length(sphere->linear_velocity))*remaining);
    return isfinite(gap) && isfinite(relative) && isfinite(rate) && isfinite(padding) &&
        gap>=padding-HENKA_PHYSICS_ANGULAR_SKIN && relative>rate &&
        (relative-rate)*remaining>padding;
}

static bool physics_angular_bound(const henka_physics_body_state* body,double half_time,double* bound)
{
    *bound=0;
    if (body->type==HENKA_PHYSICS_BODY_STATIC || half_time==0) return true;
    double radius;
    if (!physics_angular_radius(body,&radius)) return false;
    const double translation=physics_angular_length(body->linear_velocity)*half_time;
    const double rotation=physics_angular_changes_geometry(body)?
        radius*fmin(2.0,physics_angular_length(body->angular_velocity)*half_time):0;
    if (translation==0 && rotation==0) return true;
    /* Include float publication and quaternion evaluation error. Very
     * large coordinates may refuse a close interval, never claim clear
     * from an unrepresentable spatial tolerance. */
    const double magnitude=fmax(1.0,physics_angular_length(body->transform.position)+radius+translation);
    *bound=translation+rotation+8.0*FLT_EPSILON*magnitude;
    return isfinite(*bound);
}

static bool physics_angular_bound_path(const henka_physics_body_state* body,double half_time,
    const physics_angular_orbit* orbit,double* bound)
{
    if (!physics_angular_bound(body,half_time,bound)) return false;
    if (!orbit || half_time==0) return true;
    /* The center's traveled arc length bounds its chord displacement in
     * either direction from the midpoint. Adding the existing box-surface
     * rotation bound certifies every point on the exact orbital interval.
     * Include float pose/quaternion publication error at the pivot scale;
     * an unresolvable numerical envelope must fail closed. */
    const double travel=orbit->radius*orbit->speed*half_time;
    const double magnitude=fmax(1.0,physics_angular_length(orbit->pivot)+
        physics_angular_length(body->transform.position)+orbit->radius+travel);
    *bound+=travel+16.0*FLT_EPSILON*magnitude;
    return isfinite(*bound);
}

static bool physics_angular_inflate(henka_physics_body_state* b,double padding)
{
    if (padding==0) return true;
    if (b->collider.shape==HENKA_PHYSICS_SHAPE_PLANE || b->collider.shape==HENKA_PHYSICS_SHAPE_TRIANGLE_MESH ||
        b->collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD) return false;
    const henka_vec3 center=henka_physics_collider_center(b);
    switch (b->collider.shape)
    {
        case HENKA_PHYSICS_SHAPE_SPHERE:
        {
            float radius;
            if (!henka_physics_try_float(henka_physics_sphere_radius(b)+padding,&radius)) return false;
            b->collider.data.sphere.radius=nextafterf(radius,INFINITY);break;
        }
        case HENKA_PHYSICS_SHAPE_CAPSULE:
        {
            const float half=henka_physics_capsule_half_height(b);
            float radius;
            if (!henka_physics_try_float(henka_physics_capsule_radius(b)+padding,&radius)) return false;
            b->collider.data.capsule.radius=nextafterf(radius,INFINITY);
            b->collider.data.capsule.half_height=half;break;
        }
        case HENKA_PHYSICS_SHAPE_BOX:
        case HENKA_PHYSICS_SHAPE_ORIENTED_BOX:
        {
            const henka_vec3 e=henka_physics_box_extents(b);
            henka_vec3 next;
            if (!henka_physics_try_vec3((double)e.x+padding,(double)e.y+padding,(double)e.z+padding,&next)) return false;
            b->collider.data.box.half_extents=(henka_vec3){nextafterf(next.x,INFINITY),
                nextafterf(next.y,INFINITY),nextafterf(next.z,INFINITY)};
            break;
        }
        default:return false;
    }
    b->transform.position=center;b->transform.scale=(henka_vec3){1,1,1};
    b->collider.offset=(henka_vec3){0,0,0};
    return henka_physics_geometry_valid(b->transform,b->collider);
}

/* Certify the sampled terrain contract over the horizontal interval of
 * one moving probe. A bilinear function has its extrema at the corners
 * of a clipped rectangle, so this is a bound on all possible probe
 * positions, not temporal sampling or a replacement triangle mesh. */
static henka_result physics_angular_terrain_probe(const henka_physics_body_state* field,
    const henka_physics_body_state* body,const double p[3],double radius,double padding,
    size_t* budget,bool* hit,henka_physics_contact* contact)
{
    const uint32_t nx=field->collider.data.heightfield.samples_x;
    const uint32_t nz=field->collider.data.heightfield.samples_z;
    const double spacing=field->collider.data.heightfield.cell_spacing;
    const henka_vec3 origin=henka_vec3_add(henka_physics_collider_center(field),
        field->collider.data.heightfield.origin);
    const int32_t* heights=field->collider.data.heightfield.heights_millimeters;
    const double px=(p[0]-origin.x)/spacing,pz=(p[2]-origin.z)/spacing;
    const double pad=padding/spacing;
    if (!isfinite(px) || !isfinite(pz) || !isfinite(pad) ||
        DBL_EPSILON*fmax(fmax(fabs(px),fabs(pz)),pad)>1e-7)
        return HENKA_ERROR_NUMERIC_RANGE;
    const double xlo=fmax(0,px-pad),xhi=fmin((double)nx-1,px+pad);
    const double zlo=fmax(0,pz-pad),zhi=fmin((double)nz-1,pz+pad);
    if (xlo>xhi || zlo>zhi) return HENKA_SUCCESS;
    const uint32_t x0=physics_height_cell(xlo,0,nx),x1=physics_height_cell(xhi,0,nx);
    const uint32_t z0=physics_height_cell(zlo,0,nz),z1=physics_height_cell(zhi,0,nz);
    const double bottom=p[1]-radius-padding;
    if (!isfinite(bottom)) return HENKA_ERROR_NUMERIC_RANGE;
    for (uint32_t z=z0;;++z)
    {
        for (uint32_t x=x0;;++x)
        {
            if (!*budget) return HENKA_ERROR_LIMIT;
            --*budget;
            const double h00=heights[(size_t)z*nx+x]/1000.0+origin.y;
            const double h10=heights[(size_t)z*nx+x+1U]/1000.0+origin.y;
            const double h01=heights[(size_t)(z+1U)*nx+x]/1000.0+origin.y;
            const double h11=heights[(size_t)(z+1U)*nx+x+1U]/1000.0+origin.y;
            const double hx=h10-h00,hz=h01-h00,mixed=h00-h10-h01+h11;
            const double us[2]={fmax(0,xlo-x),fmin(1,xhi-x)};
            const double vs[2]={fmax(0,zlo-z),fmin(1,zhi-z)};
            double high=-DBL_MAX,u=0,v=0;
            for (size_t i=0;i<2;++i)
                for (size_t j=0;j<2;++j)
                {
                    const double h=h00+hx*us[i]+hz*vs[j]+mixed*us[i]*vs[j];
                    if (h>high) {high=h;u=us[i];v=vs[j];}
                }
            if (bottom<=high+1e-5)
            {
                const double normal[3]={(hx+mixed*v)/spacing,-1,(hz+mixed*u)/spacing};
                const double n=sqrt(physics_ccd_dot(normal,normal));
                henka_physics_contact next={body->id,field->id,{0,0,0},{0,0,0},0,
                    body->collider.is_trigger || field->collider.is_trigger};
                if (!(n>0) || !isfinite(n) ||
                    !henka_physics_try_vec3(normal[0]/n,normal[1]/n,normal[2]/n,&next.normal) ||
                    !henka_physics_try_vec3(origin.x+(x+u)*spacing,high,
                        origin.z+(z+v)*spacing,&next.point) ||
                    !henka_physics_try_float(fmax(0,high-bottom)/n,&next.penetration) ||
                    !henka_physics_contact_valid(&next)) return HENKA_ERROR_NUMERIC_RANGE;
                if (!*hit || next.penetration>contact->penetration)
                {*hit=true;*contact=next;}
            }
            if (x==x1) break;
        }
        if (z==z1) break;
    }
    return HENKA_SUCCESS;
}

static henka_result physics_angular_terrain(const henka_physics_body_state* field,
    const henka_physics_body_state* other,double padding,size_t* budget,
    bool* supported,bool* hit,henka_physics_contact* contact)
{
    *hit=false;*supported=true;
    if (padding==0)
    {
        double fraction;
        return physics_ccd_cast(other,field,0,PHYSICS_CCD_MESH_OBSERVE,
            budget,supported,hit,&fraction,contact);
    }
    const size_t count=other->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?
        other->collider.data.compound.count:1U;
    for (size_t i=0;i<count;++i)
    {
        henka_physics_body_state child;
        if (!physics_compound_child(other,i,&child)) return HENKA_ERROR_NUMERIC_RANGE;
        if (child.collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
        {
            const henka_vec3 center=henka_physics_collider_center(&child);
            const double p[3]={center.x,center.y,center.z};
            const henka_result r=physics_angular_terrain_probe(field,&child,p,
                henka_physics_sphere_radius(&child),padding,budget,hit,contact);
            if (r!=HENKA_SUCCESS) return r;
        }
        else if (child.collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX)
        {
            physics_obb box;
            if (!physics_obb_build(&child,&box)) return HENKA_ERROR_NUMERIC_RANGE;
            for (size_t k=0;k<8U;++k)
            {
                const double local[3]={k&1U?box.half[0]:-box.half[0],
                    k&2U?box.half[1]:-box.half[1],k&4U?box.half[2]:-box.half[2]};
                double p[3];physics_obb_world(&box,local,p);
                for (size_t axis=0;axis<3U;++axis) p[axis]+=box.center[axis];
                const henka_result r=physics_angular_terrain_probe(field,&child,p,0,
                    padding,budget,hit,contact);
                if (r!=HENKA_SUCCESS) return r;
            }
        }
        else {*supported=false;*hit=false;return HENKA_SUCCESS;}
    }
    return HENKA_SUCCESS;
}

static henka_result physics_angular_envelope(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double padding_a,double padding_b,size_t* budget,bool* supported,bool* hit,henka_physics_contact* contact)
{
    *supported=true;*hit=false;
    if (a->collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD || b->collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD)
    {
        const bool reverse=a->collider.shape==HENKA_PHYSICS_SHAPE_HEIGHTFIELD;
        if ((reverse?padding_a:padding_b)!=0)
        {*supported=false;return HENKA_SUCCESS;}
        const henka_result r=physics_angular_terrain(reverse?a:b,reverse?b:a,
            reverse?padding_b:padding_a,budget,supported,hit,contact);
        if (r==HENKA_SUCCESS && *supported && *hit && reverse)
        {
            contact->body_a=a->id;contact->body_b=b->id;
            contact->normal=henka_vec3_scale(contact->normal,-1);
        }
        return r;
    }
    const size_t na=a->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?a->collider.data.compound.count:1U;
    const size_t nb=b->collider.shape==HENKA_PHYSICS_SHAPE_COMPOUND?b->collider.data.compound.count:1U;
    for (size_t i=0;i<na;++i)
    {
        henka_physics_body_state x;
        if (!physics_compound_child(a,i,&x) || !physics_angular_inflate(&x,padding_a))
            return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t j=0;j<nb;++j)
        {
            if (!*budget) return HENKA_ERROR_LIMIT;
            --*budget;
            henka_physics_body_state y;
            if (!physics_compound_child(b,j,&y) || !physics_angular_inflate(&y,padding_b))
                return HENKA_ERROR_NUMERIC_RANGE;
            bool available,found;double fraction;henka_physics_contact next;
            const henka_result r=physics_ccd_cast_single(&x,&y,0,PHYSICS_CCD_MESH_OBSERVE,
                budget,&available,&found,&fraction,&next);
            if (r!=HENKA_SUCCESS) return r;
            if (!available) {*supported=false;*hit=false;return HENKA_SUCCESS;}
            if (found && (!*hit || next.penetration>contact->penetration))
            {*hit=true;*contact=next;}
        }
    }
    return HENKA_SUCCESS;
}

typedef struct physics_angular_interval
{
    double low,high;
    unsigned depth;
} physics_angular_interval;

/* Some angular pairs have invariant normal support over their entire
 * trajectory. Their gap can be solved exactly as a linear interval,
 * including an initially touching but non-inward blocking pair. */
static henka_result physics_angular_invariant_cast(const henka_physics_body_state* a,
    const henka_physics_body_state* b,double duration,bool blocking,size_t* budget,
    bool* handled,bool* supported,bool* hit,double* fraction,henka_physics_contact* contact)
{
    *handled=false;
    if (a->collider.shape==HENKA_PHYSICS_SHAPE_PLANE || b->collider.shape==HENKA_PHYSICS_SHAPE_PLANE)
    {
        const bool reverse=a->collider.shape==HENKA_PHYSICS_SHAPE_PLANE;
        const henka_physics_body_state* plane=reverse?a:b;
        const henka_physics_body_state* moving=reverse?b:a;
        const henka_vec3 n=henka_physics_plane_world_normal(plane),w=moving->angular_velocity;
        /* Exact parallelism only. A tolerance on the angular axis can
         * hide a real closing normal displacement on a long box. */
        if (plane->type!=HENKA_PHYSICS_BODY_STATIC ||
            (double)n.y*w.z-(double)n.z*w.y!=0 ||
            (double)n.z*w.x-(double)n.x*w.z!=0 ||
            (double)n.x*w.y-(double)n.y*w.x!=0) return HENKA_SUCCESS;
        *handled=true;
        const double inward=-physics_contact_dot(moving->linear_velocity,n);
        if (blocking && inward<=1e-6)
        {*supported=true;*hit=false;return HENKA_SUCCESS;}
        henka_result r=physics_ccd_cast(a,b,duration,PHYSICS_CCD_MESH_OBSERVE,
            budget,supported,hit,fraction,contact);
        if (r!=HENKA_SUCCESS || !*supported || !*hit || *fraction==0) return r;
        /* Reconstruct the actual rotating support witness at impact.
         * The translational cast is used only for the invariant gap. */
        henka_physics_body_state x,y;
        if (!physics_angular_pose(a,duration*(*fraction),&x) ||
            !physics_angular_pose(b,duration*(*fraction),&y)) return HENKA_ERROR_NUMERIC_RANGE;
        double f;
        r=physics_ccd_cast(&x,&y,0,PHYSICS_CCD_MESH_OBSERVE,budget,supported,hit,&f,contact);
        if (r==HENKA_SUCCESS && (!*supported || !*hit)) return HENKA_ERROR_LIMIT;
        return r;
    }
    const bool reverse=a->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    const henka_physics_body_state* box_body=reverse?a:b;
    const henka_physics_body_state* round=reverse?b:a;
    if (box_body->collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        box_body->type!=HENKA_PHYSICS_BODY_KINEMATIC ||
        box_body->angular_velocity.x!=0 || box_body->angular_velocity.z!=0 ||
        box_body->angular_velocity.y==0 ||
        (round->collider.shape!=HENKA_PHYSICS_SHAPE_CAPSULE &&
         round->collider.shape!=HENKA_PHYSICS_SHAPE_SPHERE)) return HENKA_SUCCESS;
    physics_obb box;
    physics_ccd_shape shape;
    if (!physics_obb_build(box_body,&box) || !physics_ccd_primitive(round,&shape))
        return HENKA_ERROR_NUMERIC_RANGE;
    if (box.axes[0][1]!=0 || box.axes[2][1]!=0 || fabs(box.axes[1][1])!=1)
        return HENKA_SUCCESS;
    /* The entire round core trajectory must stay inside the box's
     * rotation-invariant inscribed horizontal disk, including its radius.
     * The norm of a straight relative path reaches its maximum at an
     * endpoint. The margin also covers float pose publication error. */
    const double x=shape.center[0]-box.center[0],z=shape.center[2]-box.center[2];
    const double dx=(shape.velocity[0]-box.velocity[0])*duration;
    const double dz=(shape.velocity[2]-box.velocity[2])*duration;
    const double reach=fmax(hypot(x,z),hypot(x+dx,z+dz))+shape.radius;
    const double magnitude=fmax(1.0,fmax(physics_angular_length(round->transform.position),
        physics_angular_length(box_body->transform.position))+reach+hypot(dx,dz));
    const double margin=PHYSICS_PATCH_SKIN+16*FLT_EPSILON*magnitude;
    if (!isfinite(reach) || !isfinite(margin)) return HENKA_ERROR_NUMERIC_RANGE;
    if (reach+margin>=fmin(box.half[0],box.half[2])) return HENKA_SUCCESS;
    const double top=box.center[1]+box.half[1];
    const double gap=shape.center[1]-shape.extent[1]-shape.radius-top;
    const double speed=shape.velocity[1]-box.velocity[1];
    /* Do not reinterpret an interior or underside pair as top support. */
    if (gap< -0.001 || !isfinite(gap) || !isfinite(speed)) return HENKA_SUCCESS;
    *handled=true;*supported=true;*hit=false;
    if (blocking && speed>=-1e-6) return HENKA_SUCCESS;
    const double travel=speed*duration;
    if (gap>1e-5 && (travel>=0 || gap>-travel)) return HENKA_SUCCESS;
    *fraction=gap>1e-5?gap/-travel:0;
    const double t=duration*(*fraction);
    const double n[3]={0,reverse?1:-1,0};
    const double point[3]={shape.center[0]+shape.velocity[0]*t,
        top+box.velocity[1]*t,shape.center[2]+shape.velocity[2]*t};
    const henka_result r=physics_obb_contact(a,b,n,point,fmax(0,-gap),contact);
    if (r==HENKA_SUCCESS) *hit=true;
    return r;
}

static henka_result physics_angular_cast_path(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double duration,bool blocking,const physics_angular_orbit* orbit,size_t* surface_budget,
    size_t* interval_budget,bool* supported,bool* hit,double* fraction,henka_physics_contact* contact)
{
    *hit=false;*supported=true;*fraction=0;
    /* The invariant shortcuts assume straight center paths. Do not
     * apply them to a center orbit, even when its endpoints agree. */
    if (!orbit)
    {
        bool handled;
        const henka_result invariant=physics_angular_invariant_cast(a,b,duration,blocking,surface_budget,
            &handled,supported,hit,fraction,contact);
        if (invariant!=HENKA_SUCCESS || handled) return invariant;
    }
    if (duration==0)
        return physics_ccd_cast(a,b,0,PHYSICS_CCD_MESH_OBSERVE,surface_budget,supported,hit,fraction,contact);
    /* Initial contact is inclusive. Later motion cannot silently erase
     * a witness by rotating away before the end of the tick. */
    henka_result r=physics_angular_envelope(a,b,0,0,surface_budget,supported,hit,contact);
    if (r!=HENKA_SUCCESS || !*supported || *hit) return r;
    physics_angular_interval stack[HENKA_PHYSICS_ANGULAR_MAX_DEPTH+1U];
    size_t count=1;
    stack[0]=(physics_angular_interval){0,1,0};
    while (count)
    {
        if (!*interval_budget) return HENKA_ERROR_LIMIT;
        --*interval_budget;
        const physics_angular_interval interval=stack[--count];
        const double mid=(interval.low+interval.high)*0.5;
        const double half_time=duration*(interval.high-interval.low)*0.5;
        henka_physics_body_state x,y;
        double ax,by;
        if (!physics_angular_pose_path(a,mid*duration,orbit,&x) || !physics_angular_pose(b,mid*duration,&y) ||
            !physics_angular_bound_path(&x,half_time,orbit,&ax) || !physics_angular_bound(&y,half_time,&by))
            return HENKA_ERROR_NUMERIC_RANGE;
        bool found;
        henka_physics_contact envelope;
        r=physics_angular_envelope(&x,&y,ax,by,surface_budget,supported,&found,&envelope);
        if (r!=HENKA_SUCCESS || !*supported) return r;
        if (!found) continue;
        if (1.7320508075688773*(ax+by)<=HENKA_PHYSICS_ANGULAR_SKIN)
        {
            /* The unresolved interval encloses at most the declared
             * point displacement. The envelope is a conservative
             * near-contact witness, not penetration of the real shape. */
            bool actual;
            henka_physics_contact exact;
            r=physics_angular_envelope(&x,&y,0,0,surface_budget,supported,&actual,&exact);
            if (r!=HENKA_SUCCESS || !*supported) return r;
            *contact=actual?exact:envelope;
            if (!actual) contact->penetration=0;
            *hit=true;*fraction=mid;return HENKA_SUCCESS;
        }
        if (interval.depth>=HENKA_PHYSICS_ANGULAR_MAX_DEPTH) return HENKA_ERROR_LIMIT;
        /* Depth-first left-before-right traversal provides the earliest
         * unresolved interval, not whichever sample happened to hit. */
        stack[count++]=(physics_angular_interval){mid,interval.high,interval.depth+1U};
        stack[count++]=(physics_angular_interval){interval.low,mid,interval.depth+1U};
    }
    return HENKA_SUCCESS;
}

static henka_result physics_angular_cast(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double duration,bool blocking,size_t* surface_budget,size_t* interval_budget,bool* supported,bool* hit,
    double* fraction,henka_physics_contact* contact)
{
    return physics_angular_cast_path(a,b,duration,blocking,NULL,surface_budget,
        interval_budget,supported,hit,fraction,contact);
}

static bool physics_angular_inward(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double time,const henka_physics_contact* contact,double* out)
{
    henka_physics_body_state x,y;
    if (!physics_angular_pose(a,time,&x) || !physics_angular_pose(b,time,&y)) return false;
    const henka_vec3 ra=henka_vec3_subtract(contact->point,henka_physics_collider_center(&x));
    const henka_vec3 rb=henka_vec3_subtract(contact->point,henka_physics_collider_center(&y));
    *out=physics_contact_dot(henka_vec3_subtract(physics_contact_velocity(&x,ra),
        physics_contact_velocity(&y,rb)),contact->normal);
    return isfinite(*out);
}

henka_result henka_physics_body_sweep_motion_against(const henka_physics_world* w,
    henka_physics_body_id body,henka_physics_body_id obstacle,henka_vec3 displacement,
    henka_vec3 angular_displacement,bool include_triggers,henka_physics_sweep_hit* out)
{
    if (!w || !out || body==obstacle || !henka_physics_is_finite_vec3(displacement) ||
        !henka_physics_is_finite_vec3(angular_displacement)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_physics_body_record* source=henka_physics_find_body_const(w,body);
    const henka_physics_body_record* target=henka_physics_find_body_const(w,obstacle);
    if (!source || !target) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_physics_sweep_hit next={0};
    if (!(source->state.collider.mask&target->state.collider.layer) ||
        !(target->state.collider.mask&source->state.collider.layer) ||
        (!include_triggers && (source->state.collider.is_trigger || target->state.collider.is_trigger)))
    {*out=next;return HENKA_SUCCESS;}
    henka_physics_body_state a=source->state,b=target->state,end;
    a.type=HENKA_PHYSICS_BODY_KINEMATIC;a.linear_velocity=displacement;a.angular_velocity=angular_displacement;
    b.type=HENKA_PHYSICS_BODY_STATIC;b.linear_velocity=b.angular_velocity=(henka_vec3){0,0,0};
    double radius;
    if (!physics_angular_radius(&a,&radius)) return HENKA_ERROR_INVALID_STATE;
    if (!physics_angular_pose(&a,1,&end)) return HENKA_ERROR_INVALID_ARGUMENT;
    /* AABB and upright capsule geometry may not rotate outside their
     * original contracts, even if the final orientation happens to fit. */
    if ((a.collider.shape==HENKA_PHYSICS_SHAPE_BOX && physics_angular_length(angular_displacement)>0) ||
        (a.collider.shape==HENKA_PHYSICS_SHAPE_CAPSULE && (angular_displacement.x!=0 || angular_displacement.z!=0)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    bool supported,hit;double fraction;henka_physics_contact contact;
    size_t surface_budget=HENKA_PHYSICS_CCD_MAX_SURFACE_VISITS,interval_budget=HENKA_PHYSICS_ANGULAR_MAX_INTERVALS;
    const henka_result r=physics_angular_changes_geometry(&a)?
        physics_angular_cast(&a,&b,1,false,&surface_budget,&interval_budget,&supported,&hit,&fraction,&contact):
        physics_ccd_cast(&a,&b,1,PHYSICS_CCD_MESH_OBSERVE,&surface_budget,&supported,&hit,&fraction,&contact);
    if (r!=HENKA_SUCCESS) return r;
    if (!supported) return HENKA_ERROR_INVALID_STATE;
    if (hit)
    {
        next.hit=true;next.body=b.id;next.fraction=fraction;next.point=contact.point;
        next.normal=henka_vec3_scale(contact.normal,-1);next.penetration=contact.penetration;
    }
    *out=next;return HENKA_SUCCESS;
}

/* Whole-orbit separating world-axis certificate for a rigid OBB against
 * a frozen box. A corner's coordinate along an axis is exactly
 * constant + A*cos(theta) + B*sin(theta). Endpoints and stationary extrema
 * bound every pose, not merely the sampled endpoints. This is a broad
 * phase only: ambiguous/overlapping axis intervals keep the original
 * complete interval certifier and its budgets. */
static bool physics_angular_orbit_box_bounds(const henka_physics_body_state* a,
    const physics_angular_orbit* orbit,double low[3],double high[3])
{
    physics_obb box;
    if(!physics_obb_build(a,&box))return false;
    const double pivot[3]={orbit->pivot.x,orbit->pivot.y,orbit->pivot.z};
    const double tau=6.28318530717958647692;
    for(size_t k=0;k<3;++k){low[k]=DBL_MAX;high[k]=-DBL_MAX;}
    for(unsigned corner=0;corner<8;++corner)
    {
        double r[3];
        for(size_t k=0;k<3;++k)
        {
            r[k]=box.center[k]-pivot[k];
            for(size_t j=0;j<3;++j)r[k]+=box.axes[j][k]*box.half[j]*((corner&(1U<<j))?1:-1);
        }
        const double axis_dot=physics_ccd_dot(orbit->axis,r);
        const double cross[3]={orbit->axis[1]*r[2]-orbit->axis[2]*r[1],
            orbit->axis[2]*r[0]-orbit->axis[0]*r[2],orbit->axis[0]*r[1]-orbit->axis[1]*r[0]};
        for(size_t k=0;k<3;++k)
        {
            const double constant=pivot[k]+axis_dot*orbit->axis[k];
            const double co=r[k]-axis_dot*orbit->axis[k],si=cross[k];
            const double radius=hypot(co,si);
            double minimum=-radius,maximum=radius;
            if(orbit->speed<tau)
            {
                const double endpoint=co*cos(orbit->speed)+si*sin(orbit->speed);
                minimum=fmin(co,endpoint);maximum=fmax(co,endpoint);
                double phase=atan2(si,co);
                if(phase<0)phase+=tau;
                if(phase<=orbit->speed)maximum=radius;
                phase+=tau*.5;
                if(phase>=tau)phase-=tau;
                if(phase<=orbit->speed)minimum=-radius;
            }
            low[k]=fmin(low[k],constant+minimum);high[k]=fmax(high[k],constant+maximum);
        }
    }
    /* Widen, never shrink, for the published float position, normalized
     * rotation and OBB axis evaluations. This broadphase is not admitted
     * near the skin or when a meaningful finite bound cannot be formed. */
    const double magnitude=fmax(1,physics_angular_length(orbit->pivot)+
        physics_angular_length(a->transform.position)+orbit->radius+
        box.half[0]+box.half[1]+box.half[2]);
    const double pad=32.0*FLT_EPSILON*magnitude+HENKA_PHYSICS_ANGULAR_SKIN;
    for(size_t k=0;k<3;++k)
    {
        low[k]-=pad;high[k]+=pad;
        if(!isfinite(low[k])||!isfinite(high[k]))return false;
    }
    return true;
}

static bool physics_angular_orbit_box_separated(const henka_physics_body_state* target,
    const double low[3],const double high[3])
{
    if(target->collider.shape!=HENKA_PHYSICS_SHAPE_BOX &&
        target->collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX)return false;
    physics_obb box;
    if(!physics_obb_build(target,&box))return false;
    const double magnitude=fmax(1,physics_angular_length(target->transform.position)+
        physics_angular_length(target->collider.offset)+box.half[0]+box.half[1]+box.half[2]);
    const double pad=16.0*FLT_EPSILON*magnitude;
    for(size_t k=0;k<3;++k)
    {
        double extent=pad;
        for(size_t j=0;j<3;++j)extent+=fabs(box.axes[j][k])*box.half[j];
        if(isfinite(extent)&&(high[k]<box.center[k]-extent||low[k]>box.center[k]+extent))
            return true;
    }
    return false;
}

static henka_result physics_angular_prepare_orbit(const henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 world_pivot,henka_vec3 angular_displacement,
    henka_physics_sweep_hit* out_blocker,henka_transform* out_end)
{
    if (!world || !out_blocker || !henka_physics_is_finite_vec3(world_pivot) ||
        !henka_physics_is_finite_vec3(angular_displacement)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_physics_body_record* source=henka_physics_find_body_const(world,body);
    if (!source || source->state.type!=HENKA_PHYSICS_BODY_KINEMATIC ||
        source->state.collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX ||
        source->state.collider.is_trigger ||
        source->state.collider.offset.x!=0 || source->state.collider.offset.y!=0 ||
        source->state.collider.offset.z!=0) return HENKA_ERROR_INVALID_ARGUMENT;
    if (physics_angular_length(source->state.linear_velocity)!=0 ||
        physics_angular_length(source->state.angular_velocity)!=0) return HENKA_ERROR_INVALID_STATE;
    for(size_t i=0;i<world->joint_count;++i)
        if(world->joints[i].desc.body_a==body || world->joints[i].desc.body_b==body)
            return HENKA_ERROR_INVALID_STATE;

    henka_physics_sweep_hit next={0};
    physics_angular_orbit orbit={0};
    orbit.speed=physics_angular_length(angular_displacement);
    if (orbit.speed==0) {*out_blocker=next;*out_end=source->state.transform;return HENKA_SUCCESS;}
    orbit.pivot=world_pivot;
    orbit.radial[0]=(double)source->state.transform.position.x-world_pivot.x;
    orbit.radial[1]=(double)source->state.transform.position.y-world_pivot.y;
    orbit.radial[2]=(double)source->state.transform.position.z-world_pivot.z;
    orbit.radius=hypot(hypot(orbit.radial[0],orbit.radial[1]),orbit.radial[2]);
    orbit.axis[0]=angular_displacement.x/orbit.speed;
    orbit.axis[1]=angular_displacement.y/orbit.speed;
    orbit.axis[2]=angular_displacement.z/orbit.speed;
    henka_physics_body_state a=source->state,end;
    a.angular_velocity=angular_displacement;
    if (!physics_angular_pose_path(&a,1,&orbit,&end)) return HENKA_ERROR_NUMERIC_RANGE;
    double low[3],high[3];
    const bool has_bounds=physics_angular_orbit_box_bounds(&a,&orbit,low,high);

    /* Every candidate obstacle shares the existing budgets, and no
     * body, scene or contact state changes until the complete clearance
     * certificate is available. Freeze the targets as in read-only casts. */
    size_t surface_budget=HENKA_PHYSICS_CCD_MAX_SURFACE_VISITS;
    size_t interval_budget=HENKA_PHYSICS_ANGULAR_MAX_INTERVALS;
    for(size_t i=0;i<world->body_capacity;++i)
    {
        const henka_physics_body_record* target=&world->bodies[i];
        if (!target->active || target->state.id==body ||
            target->state.collider.is_trigger ||
            !(a.collider.mask&target->state.collider.layer) ||
            !(target->state.collider.mask&a.collider.layer)) continue;
        henka_physics_body_state b=target->state;
        b.type=HENKA_PHYSICS_BODY_STATIC;
        b.linear_velocity=b.angular_velocity=(henka_vec3){0,0,0};
        if(has_bounds&&physics_angular_orbit_box_separated(&b,low,high))continue;
        bool supported=false,hit=false;
        double fraction=0;
        henka_physics_contact contact={0};
        const henka_result r=physics_angular_cast_path(&a,&b,1,false,&orbit,
            &surface_budget,&interval_budget,&supported,&hit,&fraction,&contact);
        if(r!=HENKA_SUCCESS)return r;
        if(!supported)return HENKA_ERROR_INVALID_STATE;
        if(hit&&(!next.hit||fraction<next.fraction||
            (fraction==next.fraction&&b.id<next.body)))
        {
            next.hit=true;next.body=b.id;next.fraction=fraction;
            next.point=contact.point;next.normal=henka_vec3_scale(contact.normal,-1);
            next.penetration=contact.penetration;
        }
    }
    *out_blocker=next;
    *out_end=end.transform;
    return HENKA_SUCCESS;
}

henka_result henka_physics_body_sweep_rotate_about_point(const henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 world_pivot,henka_vec3 angular_displacement,
    henka_physics_sweep_hit* out_blocker)
{
    henka_transform end;
    return physics_angular_prepare_orbit(world,body,world_pivot,angular_displacement,out_blocker,&end);
}

henka_result henka_physics_body_try_rotate_about_point(henka_physics_world* world,
    henka_physics_body_id body,henka_vec3 world_pivot,henka_vec3 angular_displacement,
    henka_physics_sweep_hit* out_blocker)
{
    if (!out_blocker) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_physics_sweep_hit next;
    henka_transform end;
    henka_result r=physics_angular_prepare_orbit(world,body,world_pivot,angular_displacement,&next,&end);
    if (r!=HENKA_SUCCESS) return r;
    if(!next.hit && physics_angular_length(angular_displacement)!=0)
    {
        r=henka_physics_body_set_transform(world,body,end,true);
        if(r!=HENKA_SUCCESS)return r;
    }
    *out_blocker=next;
    return HENKA_SUCCESS;
}
