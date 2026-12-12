/* Traverse the exact bilinear sample surface, rather than replacing a
 * heightfield with a triangle mesh. A sphere/capsule uses the center
 * probe, and an AABB uses its four existing bottom footprint probes.
 * Each cell's support thickness uses the legacy sampled-normal rule;
 * its response direction is the analytic bilinear surface gradient. */
static double physics_height_gap(double a,double b,double c,double t)
{
    return (a*t+b)*t+c;
}

static bool physics_height_entry(double a,double b,double c,double length,
    bool observe,double skin,double* result)
{
    /* The gap is quadratic within one cell. Split at its extremum so
     * descending intervals are monotone. Find the first downward crossing,
     * even if both cell endpoints are above a high bilinear interior. */
    double points[3]={0,length,length};
    size_t count=2;
    if (a!=0)
    {
        const double extremum=-b/(2*a);
        if (extremum>0 && extremum<length)
        {points[1]=extremum;points[2]=length;count=3;}
    }
    if (observe && c<=skin) {*result=0;return true;}
    for (size_t i=1;i<count;++i)
    {
        double lo=points[i-1U],hi=points[i];
        const double g0=physics_height_gap(a,b,c,lo),g1=physics_height_gap(a,b,c,hi);
        if (g1>skin || g1>=g0) continue;
        if (g0<=skin) {*result=lo;return true;}
        for (unsigned iteration=0;iteration<56U;++iteration)
        {
            const double mid=(lo+hi)*0.5;
            if (physics_height_gap(a,b,c,mid)<=skin) hi=mid;else lo=mid;
        }
        *result=hi;return true;
    }
    return false;
}

static uint32_t physics_height_cell(double coordinate,double direction,uint32_t samples)
{
    const double q=fmax(0,fmin((double)samples-1,coordinate));
    double index=floor(q);
    if (direction<0 && q==index && index>0) index-=1;
    return (uint32_t)fmin(index,(double)samples-2);
}

static double physics_height_next(double p,double v,uint32_t cell,double t)
{
    if (v==0) return DBL_MAX;
    const double boundary=v>0?(double)cell+1:(double)cell;
    const double next=(boundary-p)/v;
    /* A rounded boundary may equal the current fraction. Advancing by
     * one representable fraction avoids stalling at a shared edge. */
    return next>t?next:nextafter(t,1.0);
}

static henka_result physics_ccd_height_probe(const henka_physics_body_state* body,
    const henka_physics_body_state* field,const physics_ccd_shape* shape,
    double offset_x,double offset_z,double duration,physics_ccd_mesh_policy policy,
    size_t* budget,bool* hit,double* fraction,henka_physics_contact* contact)
{
    const uint32_t nx=field->collider.data.heightfield.samples_x,nz=field->collider.data.heightfield.samples_z;
    const double spacing=field->collider.data.heightfield.cell_spacing;
    const henka_vec3 origin=henka_vec3_add(henka_physics_collider_center(field),
        field->collider.data.heightfield.origin);
    const int32_t* heights=field->collider.data.heightfield.heights_millimeters;
    const double px=(shape->center[0]+offset_x-origin.x)/spacing;
    const double pz=(shape->center[2]+offset_z-origin.z)/spacing;
    const double vx=shape->velocity[0]*duration/spacing,vz=shape->velocity[2]*duration/spacing;
    const double dy=shape->velocity[1]*duration;
    const double p[3]={px-((double)nx-1)*0.5,0,pz-((double)nz-1)*0.5};
    const double v[3]={vx,0,vz},e[3]={((double)nx-1)*0.5,0,((double)nz-1)*0.5};
    double enter,leave;
    if (!physics_ccd_slab(p,v,e,0,&enter,&leave)) return HENKA_SUCCESS;
    if (DBL_EPSILON*fmax(fmax(fabs(px),fabs(pz)),fmax(fabs(vx),fabs(vz)))>1e-7)
        return HENKA_ERROR_NUMERIC_RANGE;
    leave=fmin(leave,*fraction);
    if (enter>leave) return HENKA_SUCCESS;
    double time=enter;
    uint32_t x=physics_height_cell(px+vx*time,vx,nx);
    uint32_t z=physics_height_cell(pz+vz*time,vz,nz);
    const double skin=duration==0?1e-5:0;
    const bool trigger=body->collider.is_trigger || field->collider.is_trigger;
    for (;;)
    {
        if (!*budget) return HENKA_ERROR_LIMIT;
        --*budget;
        const double gx=px+vx*time,gz=pz+vz*time;
        const double next_x=physics_height_next(px,vx,x,time);
        const double next_z=physics_height_next(pz,vz,z,time);
        const double end=fmin(leave,fmin(next_x,next_z));
        const double length=end-time;
        if (length<0) return HENKA_ERROR_NUMERIC_RANGE;
        const double tx=fmax(0,fmin(1,gx-x)),tz=fmax(0,fmin(1,gz-z));
        const double h00=(double)heights[(size_t)z*nx+x]/1000+origin.y;
        const double h10=(double)heights[(size_t)z*nx+x+1U]/1000+origin.y;
        const double h01=(double)heights[(size_t)(z+1U)*nx+x]/1000+origin.y;
        const double h11=(double)heights[(size_t)(z+1U)*nx+x+1U]/1000+origin.y;
        const double hx=h10-h00,hz=h01-h00,mixed=h00-h10-h01+h11;
        const double left=heights[(size_t)z*nx+(x?x-1U:x)]/1000.0;
        const double right=heights[(size_t)z*nx+x+1U]/1000.0;
        const double down=heights[(size_t)(z?z-1U:z)*nx+x]/1000.0;
        const double up=heights[(size_t)(z+1U)*nx+x]/1000.0;
        const double sampled[3]={left-right,2*spacing,down-up};
        const double sn=sqrt(physics_ccd_dot(sampled,sampled));
        if (!(sn>0) || !isfinite(sn)) return HENKA_ERROR_NUMERIC_RANGE;
        double support=shape->radius;
        for (size_t i=0;i<3U;++i) support+=fabs(sampled[i]/sn)*shape->extent[i];
        const double surface=h00+hx*tx+hz*tz+mixed*tx*tz;
        const double a=-mixed*vx*vz;
        const double b=dy-hx*vx-hz*vz-mixed*(tx*vz+tz*vx);
        const double c=shape->center[1]+dy*time-surface-support;
        if (!isfinite(a) || !isfinite(b) || !isfinite(c)) return HENKA_ERROR_NUMERIC_RANGE;
        double local;
        const bool observe=policy!=PHYSICS_CCD_MESH_BLOCK;
        bool found=physics_height_entry(a,b,c,length,observe,skin,&local);
        /* Entering a new finite cell below its surface is also a contact.
         * A discontinuous support boundary with no inward response cannot
         * safely advance in blocking mode; reject that candidate. */
        if (!found && c< -skin && time>0)
        {found=true;local=0;}
        if (found)
        {
            const double f=time+local;
            const double ux=fmax(0,fmin(1,tx+vx*local)),uz=fmax(0,fmin(1,tz+vz*local));
            double normal[3]={(hx+mixed*uz)/spacing,-1,(hz+mixed*ux)/spacing};
            const double n=sqrt(physics_ccd_dot(normal,normal));
            if (!(n>0) || !isfinite(n)) return HENKA_ERROR_NUMERIC_RANGE;
            for (size_t i=0;i<3U;++i) normal[i]/=n;
            const double penetration=fmax(0,-physics_height_gap(a,b,c,local))/n;
            const double inward=physics_ccd_dot(normal,shape->velocity);
            const bool blocking=policy==PHYSICS_CCD_MESH_BLOCK;
            if (blocking && inward<=1e-6)
            {
                if (f>0 && penetration>1e-5) return HENKA_ERROR_LIMIT;
                /* A tangent to a curved bilinear patch can immediately
                 * enter it without a resolving normal speed. Fail closed
                 * rather than tunnel under an arbitrarily steep ridge. */
                if (a<0 && physics_height_gap(a,b,c,length)<-1e-5 &&
                    physics_height_gap(a,b,c,length)<c-1e-5) return HENKA_ERROR_LIMIT;
            }
            else if (!(policy==PHYSICS_CCD_MESH_QUERY && !trigger && f==0 && penetration==0 && inward<=0))
            {
                if (!*hit || f<*fraction || (f==*fraction && penetration>contact->penetration))
                {
                    henka_physics_contact next={body->id,field->id,{0,0,0},{0,0,0},0,trigger};
                    const double height=h00+hx*ux+hz*uz+mixed*ux*uz;
                    if (!henka_physics_try_vec3(normal[0],normal[1],normal[2],&next.normal) ||
                        !henka_physics_try_vec3(origin.x+(x+ux)*spacing,height,
                            origin.z+(z+uz)*spacing,&next.point) ||
                        !henka_physics_try_float(penetration,&next.penetration) ||
                        !henka_physics_contact_valid(&next)) return HENKA_ERROR_NUMERIC_RANGE;
                    *hit=true;*fraction=f;*contact=next;
                }
                return HENKA_SUCCESS;
            }
        }
        if (end>=leave) return HENKA_SUCCESS;
        if (!(end>time)) return HENKA_ERROR_LIMIT;
        /* Advance grid indices explicitly. A floating-point evaluation
         * exactly at an edge must not repeatedly select the previous cell. */
        if (next_x==end)
        {
            if ((vx>0 && x+1U>=nx-1U) || (vx<0 && x==0)) return HENKA_SUCCESS;
            x=vx>0?x+1U:x-1U;
        }
        if (next_z==end)
        {
            if ((vz>0 && z+1U>=nz-1U) || (vz<0 && z==0)) return HENKA_SUCCESS;
            z=vz>0?z+1U:z-1U;
        }
        time=end;
    }
}

static henka_result physics_ccd_heightfield(const henka_physics_body_state* body,
    const henka_physics_body_state* field,const physics_ccd_shape* shape,
    double duration,physics_ccd_mesh_policy policy,size_t* budget,
    bool* hit,double* fraction,henka_physics_contact* contact)
{
    *hit=false;*fraction=1;
    const size_t count=body->collider.shape==HENKA_PHYSICS_SHAPE_BOX?4U:1U;
    for (size_t i=0;i<count;++i)
    {
        const double x=count==1U?0:(i&1U?shape->extent[0]:-shape->extent[0]);
        const double z=count==1U?0:(i&2U?shape->extent[2]:-shape->extent[2]);
        const henka_result r=physics_ccd_height_probe(body,field,shape,x,z,duration,
            policy,budget,hit,fraction,contact);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}
