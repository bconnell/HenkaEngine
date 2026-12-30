/* Explicit OBB geometry. Translation casts freeze orientation for the
 * segment, matching the existing translational CCD contract. */
typedef struct physics_obb
{
    double center[3],axes[3][3],half[3],velocity[3];
} physics_obb;

static bool physics_obb_build(const henka_physics_body_state* body,physics_obb* out)
{
    const henka_vec3 center=henka_physics_collider_center(body);
    const henka_vec3 extent=henka_physics_box_extents(body);
    const henka_vec3 unit[3]={{1,0,0},{0,1,0},{0,0,1}};
    physics_obb box={{center.x,center.y,center.z},{{0}}, {extent.x,extent.y,extent.z},{0,0,0}};
    for (size_t i=0;i<3U;++i)
    {
        const henka_vec3 v=body->collider.shape==HENKA_PHYSICS_SHAPE_ORIENTED_BOX?
            henka_quat_rotate_vec3(body->transform.rotation,unit[i]):unit[i];
        const double length=hypot(hypot(v.x,v.y),v.z);
        if (!(length>0) || !isfinite(length) || !(box.half[i]>0) || !isfinite(box.center[i])) return false;
        box.axes[i][0]=v.x/length;box.axes[i][1]=v.y/length;box.axes[i][2]=v.z/length;
    }
    if (body->type!=HENKA_PHYSICS_BODY_STATIC)
    {
        box.velocity[0]=body->linear_velocity.x;box.velocity[1]=body->linear_velocity.y;
        box.velocity[2]=body->linear_velocity.z;
    }
    *out=box;return true;
}

static void physics_obb_local(const physics_obb* b,const double vector[3],double out[3])
{
    for (size_t i=0;i<3U;++i) out[i]=physics_ccd_dot(b->axes[i],vector);
}

static void physics_obb_world(const physics_obb* b,const double vector[3],double out[3])
{
    for (size_t i=0;i<3U;++i)
        out[i]=b->axes[0][i]*vector[0]+b->axes[1][i]*vector[1]+b->axes[2][i]*vector[2];
}

static double physics_obb_support(const physics_obb* b,const double axis[3])
{
    double r=0;
    for (size_t i=0;i<3U;++i) r+=b->half[i]*fabs(physics_ccd_dot(b->axes[i],axis));
    return r;
}

static void physics_obb_support_point(const physics_obb* b,const double n[3],const double toward[3],
    double time,double out[3])
{
    double relative[3],local[3];
    for (size_t i=0;i<3U;++i) relative[i]=toward[i]-b->center[i]-b->velocity[i]*time;
    physics_obb_local(b,relative,local);
    for (size_t i=0;i<3U;++i)
    {
        const double dot=physics_ccd_dot(b->axes[i],n);
        local[i]=fabs(dot)>1e-7?(dot>0?b->half[i]:-b->half[i]):fmax(-b->half[i],fmin(b->half[i],local[i]));
    }
    physics_obb_world(b,local,out);
    for (size_t i=0;i<3U;++i) out[i]+=b->center[i]+b->velocity[i]*time;
}

static henka_result physics_obb_contact(const henka_physics_body_state* a,const henka_physics_body_state* b,
    const double n[3],const double point[3],double penetration,henka_physics_contact* out)
{
    henka_physics_contact c={a->id,b->id,{0,0,0},{0,0,0},0,a->collider.is_trigger || b->collider.is_trigger};
    if (!henka_physics_try_vec3(n[0],n[1],n[2],&c.normal) ||
        !henka_physics_try_vec3(point[0],point[1],point[2],&c.point) ||
        !henka_physics_try_float(fmax(0,penetration),&c.penetration) || !henka_physics_contact_valid(&c))
        return HENKA_ERROR_NUMERIC_RANGE;
    *out=c;return HENKA_SUCCESS;
}

static henka_result physics_obb_box_cast(const henka_physics_body_state* a,const henka_physics_body_state* b,
    const physics_obb* x,const physics_obb* y,double duration,bool* hit,double* fraction,henka_physics_contact* out)
{
    double axes[15][3],p[3],v[3],entry_normal[3]={0},initial_normal[3]={0};
    for (size_t i=0;i<3U;++i)
    {
        memcpy(axes[i],x->axes[i],sizeof(axes[i]));
        memcpy(axes[i+3U],y->axes[i],sizeof(axes[i]));
        for (size_t j=0;j<3U;++j) physics_ccd_cross(x->axes[i],y->axes[j],axes[6U+3U*i+j]);
        p[i]=y->center[i]-x->center[i];v[i]=(y->velocity[i]-x->velocity[i])*duration;
    }
    double enter=0,leave=1,depth=DBL_MAX;
    const double skin=duration==0?1e-5:0;
    *hit=false;
    for (size_t i=0;i<15U;++i)
    {
        double* n=axes[i];
        const double len=sqrt(physics_ccd_dot(n,n));
        if (len<=1e-10) continue;
        for (size_t j=0;j<3U;++j) n[j]/=len;
        const double r=physics_obb_support(x,n)+physics_obb_support(y,n);
        const double pos=physics_ccd_dot(p,n),speed=physics_ccd_dot(v,n);
        const double overlap=r-fabs(pos);
        if (overlap<depth)
        {
            depth=overlap;
            for (size_t j=0;j<3U;++j) initial_normal[j]=n[j]*(pos<0?-1:1);
        }
        if (speed==0)
        {
            if (fabs(pos)>r+skin) return HENKA_SUCCESS;
            continue;
        }
        const double lo=(-r-skin-pos)/speed,hi=(r+skin-pos)/speed;
        const double first=fmin(lo,hi);
        if (first>enter)
        {
            enter=first;
            for (size_t j=0;j<3U;++j) entry_normal[j]=n[j]*(speed<0?1:-1);
        }
        leave=fmin(leave,fmax(lo,hi));
        if (enter>leave) return HENKA_SUCCESS;
    }
    const double* n=enter==0?initial_normal:entry_normal;
    double a_center[3],b_center[3],a_point[3],b_point[3],opposite[3],point[3];
    const double time=enter*duration;
    for (size_t i=0;i<3U;++i)
    {
        a_center[i]=x->center[i]+x->velocity[i]*time;
        b_center[i]=y->center[i]+y->velocity[i]*time;opposite[i]=-n[i];
    }
    physics_obb_support_point(x,n,b_center,time,a_point);
    physics_obb_support_point(y,opposite,a_center,time,b_point);
    for (size_t i=0;i<3U;++i) point[i]=(a_point[i]+b_point[i])*0.5;
    const henka_result r=physics_obb_contact(a,b,n,point,enter==0?depth:0,out);
    if (r==HENKA_SUCCESS) {*hit=true;*fraction=enter;}
    return r;
}

/* Closest point on a translated segment to a box in its local frame.
 * Squared distance to the box is convex along the segment. */
static double physics_obb_segment_sample(const double center[3],const double half_segment[3],
    const double half[3],double u,double point[3],double delta[3],double* derivative)
{
    double squared=0,slope=0;
    for (size_t i=0;i<3U;++i)
    {
        const double q=center[i]+half_segment[i]*u;
        point[i]=fmax(-half[i],fmin(half[i],q));
        delta[i]=point[i]-q;
        squared+=delta[i]*delta[i];slope-=delta[i]*half_segment[i];
    }
    *derivative=slope;return squared;
}

static double physics_obb_round_sample(const double center[3],const double move[3],const double segment[3],
    const double half[3],double f,double point[3],double delta[3],double* derivative)
{
    double p[3],slope;
    for (size_t i=0;i<3U;++i) p[i]=center[i]+move[i]*f;
    double u=0;
    if (physics_ccd_dot(segment,segment)>0)
    {
        double lo=-1,hi=1;
        (void)physics_obb_segment_sample(p,segment,half,lo,point,delta,&slope);
        if (slope>=0) u=lo;
        else
        {
            (void)physics_obb_segment_sample(p,segment,half,hi,point,delta,&slope);
            if (slope<=0) u=hi;
            else
            {
                for (unsigned i=0;i<48U;++i)
                {
                    u=(lo+hi)*0.5;
                    (void)physics_obb_segment_sample(p,segment,half,u,point,delta,&slope);
                    if (slope<0) lo=u;else hi=u;
                }
                u=(lo+hi)*0.5;
            }
        }
    }
    const double distance=physics_obb_segment_sample(p,segment,half,u,point,delta,&slope);
    *derivative=-physics_ccd_dot(delta,move);
    return distance;
}

static henka_result physics_obb_round_cast(const henka_physics_body_state* round,
    const henka_physics_body_state* box_body,const physics_ccd_shape* s,const physics_obb* box,
    double duration,bool* hit,double* fraction,henka_physics_contact* out)
{
    double relative[3],movement[3],center[3],move[3],segment[3];
    const double world_segment[3]={0,s->extent[1],0};
    for (size_t i=0;i<3U;++i)
    {
        relative[i]=s->center[i]-box->center[i];
        movement[i]=(s->velocity[i]-box->velocity[i])*duration;
    }
    physics_obb_local(box,relative,center);physics_obb_local(box,movement,move);
    physics_obb_local(box,world_segment,segment);
    const double radius=s->radius+(duration==0?1e-5:0),r2=radius*radius;
    double broad[3],enter,leave;
    for (size_t i=0;i<3U;++i) broad[i]=box->half[i]+fabs(segment[i]);
    *hit=false;
    if (!physics_ccd_slab(center,move,broad,radius,&enter,&leave)) return HENKA_SUCCESS;
    double f=0,point[3],delta[3],derivative;
    double squared=physics_obb_round_sample(center,move,segment,box->half,0,point,delta,&derivative);
    if (squared>r2)
    {
        if (derivative>=0) return HENKA_SUCCESS;
        double low=enter,high=leave;
        (void)physics_obb_round_sample(center,move,segment,box->half,high,point,delta,&derivative);
        if (derivative>0)
        {
            for (unsigned i=0;i<48U;++i)
            {
                const double mid=(low+high)*0.5;
                (void)physics_obb_round_sample(center,move,segment,box->half,mid,point,delta,&derivative);
                if (derivative<0) low=mid;else high=mid;
            }
            high=(low+high)*0.5;
        }
        if (physics_obb_round_sample(center,move,segment,box->half,high,point,delta,&derivative)>r2)
            return HENKA_SUCCESS;
        low=enter;
        for (unsigned i=0;i<48U;++i)
        {
            const double mid=(low+high)*0.5;
            if (physics_obb_round_sample(center,move,segment,box->half,mid,point,delta,&derivative)<=r2)
                high=mid;
            else low=mid;
        }
        f=high;squared=physics_obb_round_sample(center,move,segment,box->half,f,point,delta,&derivative);
    }
    const double distance=sqrt(squared);
    double penetration=f==0?fmax(0,s->radius-distance):0;
    if (distance>1e-10)
        for (size_t i=0;i<3U;++i) delta[i]/=distance;
    else
    {
        /* Segment core intersects the box. The Minkowski core is the
         * box extruded by the segment; its face normals are box normals
         * and segment/box-edge cross products. Pick the nearest face. */
        double axes[6][3]={{1,0,0},{0,1,0},{0,0,1},{0},{0},{0}};
        for (size_t i=0;i<3U;++i) physics_ccd_cross(segment,axes[i],axes[3U+i]);
        double best=DBL_MAX;
        for (size_t i=0;i<6U;++i)
        {
            const double len=sqrt(physics_ccd_dot(axes[i],axes[i]));
            if (len<1e-10) continue;
            for (size_t k=0;k<3U;++k) axes[i][k]/=len;
            double extent=fabs(physics_ccd_dot(segment,axes[i]));
            for (size_t k=0;k<3U;++k) extent+=fabs(axes[i][k])*box->half[k];
            const double pos=physics_ccd_dot(center,axes[i])+f*physics_ccd_dot(move,axes[i]);
            const double depth=extent-fabs(pos);
            if (depth<best)
            {
                best=depth;
                for (size_t k=0;k<3U;++k) delta[k]=axes[i][k]*(pos>0?-1:1);
            }
        }
        penetration=s->radius+fmax(0,best);
        for (size_t i=0;i<3U;++i)
            if (fabs(delta[i])>1e-7) point[i]=delta[i]>0?-box->half[i]:box->half[i];
    }
    double n[3],world[3];
    physics_obb_world(box,delta,n);physics_obb_world(box,point,world);
    for (size_t i=0;i<3U;++i) world[i]+=box->center[i]+box->velocity[i]*duration*f;
    const henka_result r=physics_obb_contact(round,box_body,n,world,penetration,out);
    if (r==HENKA_SUCCESS) {*hit=true;*fraction=f;}
    return r;
}

static henka_result physics_obb_mesh_cast(const henka_physics_body_state* body,const henka_physics_body_state* mesh,
    const physics_obb* box,double duration,physics_ccd_mesh_policy policy,size_t* budget,
    bool* hit,double* fraction,henka_physics_contact* out)
{
    physics_ccd_shape local={{0,0,0},{box->half[0],box->half[1],box->half[2]},0,{0,0,0}};
    physics_obb_local(box,box->velocity,local.velocity);
    double delta[3];
    for (size_t i=0;i<3U;++i) delta[i]=local.velocity[i]*duration;
    *hit=false;*fraction=1;
    for (uint32_t i=0;i<mesh->collider.data.triangle_mesh.index_count;i+=3U)
    {
        if (!*budget) return HENKA_ERROR_LIMIT;
        --*budget;
        double triangle[3][3];
        if (!henka_physics_triangle_mesh_world_triangle(mesh,i,triangle)) return HENKA_ERROR_NUMERIC_RANGE;
        for (size_t j=0;j<3U;++j)
        {
            double p[3];
            for (size_t k=0;k<3U;++k) p[k]=triangle[j][k]-box->center[k];
            physics_obb_local(box,p,triangle[j]);
        }
        bool found;double f,n[3],p[3],penetration;
        const henka_result r=physics_ccd_box_triangle(&local,(const double (*)[3])triangle,delta,duration==0?1e-5:0,
            &found,&f,n,p,&penetration);
        if (r!=HENKA_SUCCESS) return r;
        if (!found) continue;
        const double inward=physics_ccd_dot(n,local.velocity);
        if (policy==PHYSICS_CCD_MESH_BLOCK && inward<=1e-6) continue;
        if (policy==PHYSICS_CCD_MESH_QUERY && f==0 && penetration==0 && inward<=0 &&
            !body->collider.is_trigger && !mesh->collider.is_trigger) continue;
        if (*hit && (f>*fraction || (f==*fraction && penetration<=out->penetration))) continue;
        double world_n[3],world_p[3];physics_obb_world(box,n,world_n);physics_obb_world(box,p,world_p);
        for (size_t j=0;j<3U;++j) world_p[j]+=box->center[j];
        const henka_result result=physics_obb_contact(body,mesh,world_n,world_p,penetration,out);
        if (result!=HENKA_SUCCESS) return result;
        *hit=true;*fraction=f;
    }
    return HENKA_SUCCESS;
}

static henka_result physics_obb_cast(const henka_physics_body_state* a,const henka_physics_body_state* b,
    double duration,physics_ccd_mesh_policy policy,size_t* budget,bool* supported,bool* hit,double* fraction,
    henka_physics_contact* out)
{
    const bool reverse=a->collider.shape!=HENKA_PHYSICS_SHAPE_ORIENTED_BOX;
    const henka_physics_body_state* ob=reverse?b:a;
    const henka_physics_body_state* other=reverse?a:b;
    physics_obb box;
    *hit=false;*supported=true;
    if (!physics_obb_build(ob,&box)) return HENKA_ERROR_NUMERIC_RANGE;
    henka_result r=HENKA_SUCCESS;
    switch (other->collider.shape)
    {
        case HENKA_PHYSICS_SHAPE_BOX:
        case HENKA_PHYSICS_SHAPE_ORIENTED_BOX:
        {
            physics_obb second;
            if (!physics_obb_build(other,&second)) return HENKA_ERROR_NUMERIC_RANGE;
            r=physics_obb_box_cast(ob,other,&box,&second,duration,hit,fraction,out);
            break;
        }
        case HENKA_PHYSICS_SHAPE_SPHERE:
        case HENKA_PHYSICS_SHAPE_CAPSULE:
        {
            physics_ccd_shape shape;
            if (!physics_ccd_primitive(other,&shape)) return HENKA_ERROR_INVALID_STATE;
            r=physics_obb_round_cast(other,ob,&shape,&box,duration,hit,fraction,out);
            if (r==HENKA_SUCCESS && *hit)
            {
                out->body_a=ob->id;out->body_b=other->id;
                out->normal=henka_vec3_scale(out->normal,-1);
            }
            break;
        }
        case HENKA_PHYSICS_SHAPE_PLANE:
        {
            const henka_vec3 v=henka_physics_plane_world_normal(other);
            const double n[3]={v.x,v.y,v.z};
            physics_ccd_shape proxy={{box.center[0],box.center[1],box.center[2]},
                {0,0,0},physics_obb_support(&box,n),{box.velocity[0],box.velocity[1],box.velocity[2]}};
            r=physics_ccd_plane(ob,other,&proxy,duration,hit,fraction,out);
            if (r==HENKA_SUCCESS && *hit)
            {
                const double inward[3]={-n[0],-n[1],-n[2]};
                double toward[3],point[3];
                for (size_t i=0;i<3U;++i) toward[i]=box.center[i]+box.velocity[i]*duration*(*fraction);
                physics_obb_support_point(&box,inward,toward,duration*(*fraction),point);
                if (!henka_physics_try_vec3(point[0],point[1],point[2],&out->point)) return HENKA_ERROR_NUMERIC_RANGE;
            }
            break;
        }
        case HENKA_PHYSICS_SHAPE_TRIANGLE_MESH:
            r=physics_obb_mesh_cast(ob,other,&box,duration,policy,budget,hit,fraction,out);break;
        case HENKA_PHYSICS_SHAPE_HEIGHTFIELD:
        {
            /* Heightfields are sampled surfaces, not arbitrary concave
             * solids. Probe each actual oriented vertex, never an AABB
             * proxy. Earliest vertex observation is conservative within
             * the declared probe contract, not whole-face terrain CCD. */
            *fraction=1;
            for (size_t i=0;i<8U;++i)
            {
                const double local[3]={i&1U?box.half[0]:-box.half[0],
                    i&2U?box.half[1]:-box.half[1],i&4U?box.half[2]:-box.half[2]};
                double p[3];physics_obb_world(&box,local,p);
                physics_ccd_shape probe={{box.center[0]+p[0],box.center[1]+p[1],box.center[2]+p[2]},
                    {0,0,0},0,{box.velocity[0],box.velocity[1],box.velocity[2]}};
                r=physics_ccd_height_probe(ob,other,&probe,0,0,duration,policy,budget,hit,fraction,out);
                if (r!=HENKA_SUCCESS) return r;
            }
            break;
        }
        default:*supported=false;return HENKA_SUCCESS;
    }
    if (r==HENKA_SUCCESS && *hit && reverse)
    {
        out->body_a=a->id;out->body_b=b->id;out->normal=henka_vec3_scale(out->normal,-1);
    }
    return r;
}

static bool physics_obb_raycast(const physics_obb* box,henka_ray ray,float max_distance,float* distance,henka_vec3* normal)
{
    const double relative[3]={ray.origin.x-box->center[0],ray.origin.y-box->center[1],ray.origin.z-box->center[2]};
    const double direction[3]={ray.direction.x,ray.direction.y,ray.direction.z};
    double p[3],v[3];physics_obb_local(box,relative,p);physics_obb_local(box,direction,v);
    double enter=0,leave=max_distance,near_n[3]={0},far_n[3]={0};
    bool inside=true,has_exit=false;
    for (size_t i=0;i<3U;++i)
    {
        if (fabs(p[i])>box->half[i]) inside=false;
        if (v[i]==0)
        {
            if (fabs(p[i])>box->half[i]) return false;
            continue;
        }
        const double a=(-box->half[i]-p[i])/v[i],b=(box->half[i]-p[i])/v[i];
        const double lo=fmin(a,b),hi=fmax(a,b);
        if (lo>enter || (lo==enter && !inside))
        {
            enter=lo;memset(near_n,0,sizeof(near_n));near_n[i]=v[i]>0?-1:1;
        }
        if (hi<=leave)
        {
            leave=hi;memset(far_n,0,sizeof(far_n));far_n[i]=v[i]>0?1:-1;has_exit=true;
        }
        if (enter>leave) return false;
    }
    if (inside && !has_exit) return false;
    const double time=inside?leave:enter;
    if (time<0 || time>max_distance) return false;
    double n[3];physics_obb_world(box,inside?far_n:near_n,n);
    return henka_physics_try_float(time,distance) && henka_physics_try_vec3(n[0],n[1],n[2],normal);
}

/* The shape inertia is defined about the collider center; the legacy
 * world-space offset is retained. Apply the diagonal local tensor in
 * world coordinates. */
static bool physics_obb_inverse_inertia(const henka_physics_body_state* body,henka_vec3 torque,henka_vec3* out)
{
    physics_obb box;
    if (!physics_obb_build(body,&box)) return false;
    const double inverse=henka_physics_inverse_mass(body);
    const double world[3]={torque.x,torque.y,torque.z};
    double local[3],result[3];physics_obb_local(&box,world,local);
    for (size_t i=0;i<3U;++i)
    {
        const double a=box.half[(i+1U)%3U],b=box.half[(i+2U)%3U];
        local[i]*=3*inverse/(a*a+b*b);
    }
    physics_obb_world(&box,local,result);
    return henka_physics_try_vec3(result[0],result[1],result[2],out);
}

static bool physics_joint_inverse_inertia(const henka_physics_body_state* b,henka_vec3 axis,henka_vec3* out);

static double physics_contact_dot(henka_vec3 a,henka_vec3 b)
{
    return (double)a.x*b.x+(double)a.y*b.y+(double)a.z*b.z;
}

/* Penetration witnesses can lie inside a sphere. The tangential velocity
 * must be sampled on the physical spherical surface, not at a shortened
 * (or extended) penetration arm. The normal is A-to-B. */
static henka_vec3 physics_contact_arm(const henka_physics_body_state* body,
    henka_vec3 point,henka_vec3 normal,bool first,bool spherical_pair)
{
    if (spherical_pair && body->collider.shape==HENKA_PHYSICS_SHAPE_SPHERE)
        return henka_vec3_scale(normal,(first?1.0f:-1.0f)*henka_physics_sphere_radius(body));
    return henka_vec3_subtract(point,henka_physics_collider_center(body));
}

static henka_vec3 physics_contact_velocity(const henka_physics_body_state* body,henka_vec3 arm)
{
    if (body->type==HENKA_PHYSICS_BODY_STATIC) return (henka_vec3){0,0,0};
    return henka_vec3_add(body->linear_velocity,henka_vec3_cross(body->angular_velocity,arm));
}

static bool physics_obb_impulse(henka_physics_body_state* a,henka_physics_body_state* b,
    henka_vec3 ra,henka_vec3 rb,henka_vec3 direction,double desired,double cap,double* applied)
{
    const double ma=henka_physics_inverse_mass(a),mb=henka_physics_inverse_mass(b);
    const henka_vec3 ja=henka_vec3_cross(ra,direction),jb=henka_vec3_cross(rb,direction);
    henka_vec3 ia,ib,va,vb,wa,wb;
    if (!physics_joint_inverse_inertia(a,ja,&ia) || !physics_joint_inverse_inertia(b,jb,&ib)) return false;
    const double k=ma+mb+physics_contact_dot(ja,ia)+physics_contact_dot(jb,ib);
    if (!isfinite(k) || k<=0 || !isfinite(desired)) return false;
    const double impulse=fmax(-cap,fmin(cap,desired/k));
    if (!henka_physics_try_add_scaled_vec3(a->linear_velocity,direction,-impulse*ma,&va) ||
        !henka_physics_try_add_scaled_vec3(b->linear_velocity,direction,impulse*mb,&vb) ||
        !henka_physics_try_add_scaled_vec3(a->angular_velocity,ia,-impulse,&wa) ||
        !henka_physics_try_add_scaled_vec3(b->angular_velocity,ib,impulse,&wb)) return false;
    a->linear_velocity=va;b->linear_velocity=vb;a->angular_velocity=wa;b->angular_velocity=wb;
    *applied=impulse;return true;
}

#include "physics_contact_patch.inc"

static bool physics_obb_resolve(const henka_physics_world* world,henka_physics_body_record* first,henka_physics_body_record* second,
    const henka_physics_contact* contact)
{
    henka_physics_body_state* a=&first->state,*b=&second->state;
    const double ma=henka_physics_inverse_mass(a),mb=henka_physics_inverse_mass(b);
    if (contact->is_trigger || ma+mb<=0) return true;
    physics_contact_patch patch;
    if (!physics_patch_build(a,b,contact,&patch)) return false;
    if (patch.count>=2U) return physics_patch_solve(a,b,&patch,contact,
        physics_contact_restitution(world,first,second,contact));
    const henka_vec3 n=contact->normal;
    const bool spherical_pair=physics_sphere_contact_pair(a,b);
    const henka_vec3 ra=physics_contact_arm(a,contact->point,n,true,spherical_pair);
    const henka_vec3 rb=physics_contact_arm(b,contact->point,n,false,spherical_pair);
    henka_vec3 relative=henka_vec3_subtract(physics_contact_velocity(b,rb),physics_contact_velocity(a,ra));
    const double speed=physics_contact_dot(relative,n);
    if (!isfinite(speed)) return false;
    const double correction=fmax(0,(double)contact->penetration-0.001)*0.75/(ma+mb);
    henka_vec3 pa,pb;
    if (!henka_physics_try_add_scaled_vec3(a->transform.position,n,-correction*ma,&pa) ||
        !henka_physics_try_add_scaled_vec3(b->transform.position,n,correction*mb,&pb)) return false;
    a->transform.position=pa;b->transform.position=pb;
    if (speed>=0) return true;
    const double restitution=physics_contact_restitution(world,first,second,contact);
    double impulse;
    if (!physics_obb_impulse(a,b,ra,rb,n,-(1+restitution)*speed,DBL_MAX,&impulse)) return false;
    relative=henka_vec3_subtract(physics_contact_velocity(b,rb),physics_contact_velocity(a,ra));
    const double normal_speed=physics_contact_dot(relative,n);
    henka_vec3 tangent;
    if (!henka_physics_try_add_scaled_vec3(relative,n,-normal_speed,&tangent)) return false;
    const double length=hypot(hypot(tangent.x,tangent.y),tangent.z);
    if (length<=1e-6) return true;
    if (!henka_physics_try_scale_vec3(tangent,1/length,&tangent)) return false;
    /* Compute static-friction demand before choosing the Coulomb bound. */
    const henka_vec3 ja=henka_vec3_cross(ra,tangent),jb=henka_vec3_cross(rb,tangent);
    henka_vec3 ia,ib;
    if (!physics_joint_inverse_inertia(a,ja,&ia) || !physics_joint_inverse_inertia(b,jb,&ib)) return false;
    const double k=ma+mb+physics_contact_dot(ja,ia)+physics_contact_dot(jb,ib);
    if (!isfinite(k) || k<=0) return false;
    const double limit_static=sqrt((double)a->material.static_friction*b->material.static_friction)*impulse;
    const double limit_dynamic=sqrt((double)a->material.dynamic_friction*b->material.dynamic_friction)*impulse;
    double friction;
    return physics_obb_impulse(a,b,ra,rb,tangent,-length,
        length/k<=limit_static?limit_static:limit_dynamic,&friction);
}
