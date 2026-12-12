#include <henka/skeleton.h>

#include <float.h>
#include <math.h>
#include <string.h>

static bool skeleton_name_valid(const char name[HENKA_SKELETON_NAME_BYTES])
{
    for (size_t i=0U;i<HENKA_SKELETON_NAME_BYTES;++i)
    {
        const unsigned char c=(unsigned char)name[i];
        if (!c) return i>0U;
        if (!((c>='a' && c<='z') || (c>='A' && c<='Z') ||
            (c>='0' && c<='9') || c=='_' || c=='.')) return false;
    }
    return false;
}

bool henka_skeleton_transform_valid(henka_transform t)
{
    const double norm=(double)t.rotation.x*t.rotation.x+(double)t.rotation.y*t.rotation.y+
        (double)t.rotation.z*t.rotation.z+(double)t.rotation.w*t.rotation.w;
    return isfinite(t.position.x) && isfinite(t.position.y) && isfinite(t.position.z) &&
        t.scale.x==1.0f && t.scale.y==1.0f && t.scale.z==1.0f &&
        isfinite(norm) && fabs(norm-1.0)<=1e-5;
}

bool henka_skeleton_validate(const henka_skeleton* s)
{
    if (!s || s->count>HENKA_SKELETON_MAX_BONES) return false;
    for (size_t i=0U;i<s->count;++i)
    {
        const henka_skeleton_bone* b=&s->bones[i];
        if (!skeleton_name_valid(b->name) ||
            (b->parent!=HENKA_SKELETON_NO_PARENT && b->parent>=i) ||
            !henka_skeleton_transform_valid(b->rest) ||
            !isfinite(b->length) || !(b->length>0.0f)) return false;
        for (size_t j=0U;j<i;++j)
            if (strcmp(b->name,s->bones[j].name)==0) return false;
    }
    return true;
}

henka_result henka_skeleton_append(henka_skeleton* s,const henka_skeleton_bone* b,
    uint32_t* out_index)
{
    if (!henka_skeleton_validate(s) || !b || !out_index) return HENKA_ERROR_INVALID_ARGUMENT;
    if (s->count==HENKA_SKELETON_MAX_BONES) return HENKA_ERROR_LIMIT;
    henka_skeleton candidate=*s;
    candidate.bones[candidate.count++]=*b;
    if (!henka_skeleton_validate(&candidate)) return HENKA_ERROR_INVALID_ARGUMENT;
    *s=candidate;
    *out_index=(uint32_t)(s->count-1U);
    return HENKA_SUCCESS;
}

henka_result henka_skeleton_replace(henka_skeleton* s,uint32_t index,
    const henka_skeleton_bone* b)
{
    if (!henka_skeleton_validate(s) || !b || index>=s->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton candidate=*s;
    candidate.bones[index]=*b;
    if (!henka_skeleton_validate(&candidate)) return HENKA_ERROR_INVALID_ARGUMENT;
    *s=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_skeleton_remove_last(henka_skeleton* s)
{
    if (!henka_skeleton_validate(s) || !s->count) return HENKA_ERROR_INVALID_ARGUMENT;
    --s->count;
    s->bones[s->count]=(henka_skeleton_bone){0};
    return HENKA_SUCCESS;
}

henka_result henka_skeleton_rest_pose(const henka_skeleton* s,henka_skeleton_pose* out)
{
    if (!henka_skeleton_validate(s) || !s->count || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_pose p={0};
    p.count=s->count;
    for (size_t i=0U;i<s->count;++i) p.local[i]=s->bones[i].rest;
    *out=p;
    return HENKA_SUCCESS;
}

bool henka_skeleton_pose_validate(const henka_skeleton* s,const henka_skeleton_pose* p)
{
    if (!henka_skeleton_validate(s) || !s->count || !p || p->count!=s->count) return false;
    for (size_t i=0U;i<p->count;++i)
        if (!henka_skeleton_transform_valid(p->local[i])) return false;
    return true;
}

/* Rigid transforms use a double precision rotation and translation
 * internally. This avoids accumulating float rounding through a long chain
 * and avoids cancellation when constructing inverse bind translations. */
typedef struct skeleton_rigid
{
    double r[3][3];
    double t[3];
} skeleton_rigid;

static skeleton_rigid skeleton_from_local(henka_transform t)
{
    const double n=sqrt((double)t.rotation.x*t.rotation.x+(double)t.rotation.y*t.rotation.y+
        (double)t.rotation.z*t.rotation.z+(double)t.rotation.w*t.rotation.w);
    const double x=t.rotation.x/n,y=t.rotation.y/n,z=t.rotation.z/n,w=t.rotation.w/n;
    const skeleton_rigid r={
        {{1.0-2.0*(y*y+z*z),2.0*(x*y-z*w),2.0*(x*z+y*w)},
         {2.0*(x*y+z*w),1.0-2.0*(x*x+z*z),2.0*(y*z-x*w)},
         {2.0*(x*z-y*w),2.0*(y*z+x*w),1.0-2.0*(x*x+y*y)}},
        {t.position.x,t.position.y,t.position.z}};
    return r;
}

static skeleton_rigid skeleton_compose(const skeleton_rigid* a,const skeleton_rigid* b)
{
    skeleton_rigid c={0};
    for (size_t i=0U;i<3U;++i)
    {
        c.t[i]=a->t[i];
        for (size_t k=0U;k<3U;++k)
        {
            c.t[i]+=a->r[i][k]*b->t[k];
            for (size_t j=0U;j<3U;++j) c.r[i][j]+=a->r[i][k]*b->r[k][j];
        }
    }
    return c;
}

static skeleton_rigid skeleton_inverse(const skeleton_rigid* a)
{
    skeleton_rigid b={0};
    for (size_t i=0U;i<3U;++i)
        for (size_t j=0U;j<3U;++j)
        {
            b.r[i][j]=a->r[j][i];
            b.t[i]-=a->r[j][i]*a->t[j];
        }
    return b;
}

static bool skeleton_float(double value,float* out)
{
    if (!isfinite(value) || fabs(value)>FLT_MAX) return false;
    *out=(float)value;
    return true;
}

static bool skeleton_to_matrix(const skeleton_rigid* a,henka_mat4* m)
{
    *m=henka_mat4_identity();
    for (size_t i=0U;i<3U;++i)
    {
        if (!skeleton_float(a->t[i],&m->m[12U+i])) return false;
        for (size_t j=0U;j<3U;++j)
            if (!skeleton_float(a->r[i][j],&m->m[4U*j+i])) return false;
    }
    return true;
}

henka_result henka_skeleton_evaluate(const henka_skeleton* s,
    const henka_skeleton_pose* p,henka_skeleton_palette* out)
{
    if (!henka_skeleton_validate(s) || !s->count || !out ||
        (p && !henka_skeleton_pose_validate(s,p))) return HENKA_ERROR_INVALID_ARGUMENT;
    skeleton_rigid rest[HENKA_SKELETON_MAX_BONES],posed[HENKA_SKELETON_MAX_BONES];
    henka_skeleton_palette candidate={0};
    candidate.count=s->count;
    for (size_t i=0U;i<s->count;++i)
    {
        const henka_skeleton_bone* b=&s->bones[i];
        rest[i]=skeleton_from_local(b->rest);
        posed[i]=p?skeleton_from_local(p->local[i]):rest[i];
        if (b->parent!=HENKA_SKELETON_NO_PARENT)
        {
            rest[i]=skeleton_compose(&rest[b->parent],&rest[i]);
            posed[i]=skeleton_compose(&posed[b->parent],&posed[i]);
        }
        if (!skeleton_to_matrix(&rest[i],&candidate.rest_global[i]) ||
            !skeleton_to_matrix(&posed[i],&candidate.pose_global[i]))
            return HENKA_ERROR_NUMERIC_RANGE;
        if (p)
        {
            const skeleton_rigid inv=skeleton_inverse(&rest[i]);
            const skeleton_rigid skin=skeleton_compose(&posed[i],&inv);
            if (!skeleton_to_matrix(&skin,&candidate.skin[i])) return HENKA_ERROR_NUMERIC_RANGE;
        }
        else candidate.skin[i]=henka_mat4_identity();
    }
    *out=candidate;
    return HENKA_SUCCESS;
}

henka_result henka_skeleton_evaluate_segments(const henka_skeleton* s,
    const henka_skeleton_pose* p,henka_skeleton_segments* out)
{
    if (!out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_skeleton_palette palette;
    const henka_result r=henka_skeleton_evaluate(s,p,&palette);
    if (r!=HENKA_SUCCESS) return r;
    henka_skeleton_segments candidate={0};
    candidate.count=palette.count;
    for (size_t i=0U;i<palette.count;++i)
    {
        const henka_mat4* m=&palette.pose_global[i];
        const double length=(double)s->bones[i].length;
        henka_skeleton_segment* b=&candidate.bones[i];
        b->origin=(henka_vec3){m->m[12],m->m[13],m->m[14]};
        if (!skeleton_float((double)m->m[12]+length*m->m[4],&b->tip.x) ||
            !skeleton_float((double)m->m[13]+length*m->m[5],&b->tip.y) ||
            !skeleton_float((double)m->m[14]+length*m->m[6],&b->tip.z))
            return HENKA_ERROR_NUMERIC_RANGE;
    }
    *out=candidate;
    return HENKA_SUCCESS;
}

#define SKELETON_IK_PI 3.14159265358979323846f

static henka_quat skeleton_ik_conjugate(henka_quat q)
{
    return (henka_quat){-q.x,-q.y,-q.z,q.w};
}

static henka_quat skeleton_ik_limit(henka_quat rotation,henka_quat rest,float maximum)
{
    rest=henka_quat_normalize(rest);
    if (maximum==0.0f) return rest;
    rotation=henka_quat_normalize(rotation);
    henka_quat relative=henka_quat_normalize(
        henka_quat_multiply(skeleton_ik_conjugate(rest),rotation));
    if (relative.w<0.0f)
        relative=(henka_quat){-relative.x,-relative.y,-relative.z,-relative.w};
    const double norm=sqrt((double)relative.x*relative.x+(double)relative.y*relative.y+
        (double)relative.z*relative.z);
    const double angle=2.0*atan2(norm,(double)relative.w);
    if (angle<=maximum || norm==0.0) return rotation;
    const double scale=sin((double)maximum*0.5)/norm;
    const henka_quat bounded={(float)(relative.x*scale),(float)(relative.y*scale),
        (float)(relative.z*scale),(float)cos((double)maximum*0.5)};
    return henka_quat_normalize(henka_quat_multiply(rest,bounded));
}

static void skeleton_ik_update_global(const henka_skeleton* s,const henka_skeleton_pose* pose,
    uint32_t index,skeleton_rigid* globals)
{
    globals[index]=skeleton_from_local(pose->local[index]);
    const uint32_t parent=s->bones[index].parent;
    if (parent!=HENKA_SKELETON_NO_PARENT)
        globals[index]=skeleton_compose(&globals[parent],&globals[index]);
}

static void skeleton_ik_tip(const henka_skeleton* s,const skeleton_rigid* globals,
    uint32_t effector,double tip[3])
{
    const skeleton_rigid* end=&globals[effector];
    for (size_t k=0U;k<3U;++k)
        tip[k]=end->t[k]+end->r[k][1]*(double)s->bones[effector].length;
}

static double skeleton_ik_residual(const henka_skeleton* s,const skeleton_rigid* globals,
    const henka_skeleton_ik_desc* d)
{
    double tip[3];
    skeleton_ik_tip(s,globals,d->effector,tip);
    const double x=tip[0]-d->target.x,y=tip[1]-d->target.y,z=tip[2]-d->target.z;
    return sqrt(x*x+y*y+z*z);
}

static bool skeleton_ik_direction(const double v[3],const skeleton_rigid* parent,henka_vec3* out)
{
    const double norm=sqrt(v[0]*v[0]+v[1]*v[1]+v[2]*v[2]);
    if (!(norm>1e-30) || !isfinite(norm)) return false;
    double local[3];
    for (size_t k=0U;k<3U;++k)
    {
        local[k]=0.0;
        if (parent)
            for (size_t j=0U;j<3U;++j) local[k]+=parent->r[j][k]*(v[j]/norm);
        else local[k]=v[k]/norm;
    }
    *out=(henka_vec3){(float)local[0],(float)local[1],(float)local[2]};
    return true;
}

/* Both directions are in the joint's parent frame. Antiparallel vectors
 * choose a deterministic perpendicular axis; no division by a vanishing
 * cross product and no world/local rotation confusion. */
static henka_quat skeleton_ik_delta(henka_vec3 a,henka_vec3 b)
{
    const float dot=fmaxf(-1.0f,fminf(1.0f,henka_vec3_dot(a,b)));
    if (dot>=1.0f-1e-7f) return henka_quat_identity();
    henka_vec3 cross=henka_vec3_cross(a,b);
    if (dot<=-1.0f+1e-7f)
    {
        const float x=fabsf(a.x),y=fabsf(a.y),z=fabsf(a.z);
        const henka_vec3 basis=x<=y && x<=z?(henka_vec3){1,0,0}:
            y<=z?(henka_vec3){0,1,0}:(henka_vec3){0,0,1};
        cross=henka_vec3_normalize(henka_vec3_cross(a,basis));
        return (henka_quat){cross.x,cross.y,cross.z,0.0f};
    }
    return henka_quat_normalize((henka_quat){cross.x,cross.y,cross.z,1.0f+dot});
}

henka_result henka_skeleton_solve_ik(const henka_skeleton* s,const henka_skeleton_pose* input,
    const henka_skeleton_ik_desc* d,henka_skeleton_pose* out,henka_skeleton_ik_report* report)
{
    if (!out || !report || !d || !henka_skeleton_validate(s) || !s->count ||
        (input && !henka_skeleton_pose_validate(s,input)) ||
        d->root>=s->count || d->effector>=s->count ||
        !isfinite(d->target.x) || !isfinite(d->target.y) || !isfinite(d->target.z) ||
        !isfinite(d->tolerance) || d->tolerance<=0.0f ||
        !d->iterations ||
        (d->max_rest_angle?d->limit_count!=s->count:d->limit_count!=0U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (d->max_rest_angle)
        for (size_t i=0U;i<s->count;++i)
            if (!isfinite(d->max_rest_angle[i]) || d->max_rest_angle[i]<0.0f ||
                d->max_rest_angle[i]>SKELETON_IK_PI) return HENKA_ERROR_INVALID_ARGUMENT;
    uint32_t chain[HENKA_SKELETON_MAX_BONES];
    size_t count=0U;
    uint32_t joint=d->effector;
    for (;;)
    {
        chain[count++]=joint;
        if (joint==d->root) break;
        joint=s->bones[joint].parent;
        if (joint==HENKA_SKELETON_NO_PARENT) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    henka_skeleton_pose candidate;
    if (input) candidate=*input;
    else
    {
        const henka_result r=henka_skeleton_rest_pose(s,&candidate);
        if (r!=HENKA_SUCCESS) return r;
    }
    if (d->max_rest_angle)
        for (size_t i=0U;i<count;++i)
        {
            const uint32_t j=chain[i];
            candidate.local[j].rotation=skeleton_ik_limit(candidate.local[j].rotation,
                s->bones[j].rest.rotation,d->max_rest_angle[j]);
        }
    skeleton_rigid globals[HENKA_SKELETON_MAX_BONES];
    for (size_t i=0U;i<s->count;++i) skeleton_ik_update_global(s,&candidate,(uint32_t)i,globals);
    double residual=skeleton_ik_residual(s,globals,d);
    if (!isfinite(residual)) return HENKA_ERROR_NUMERIC_RANGE;
    uint32_t passes=0U;
    bool stagnated=false;
    while (passes<d->iterations && residual>(double)d->tolerance)
    {
        const double before=residual;
        ++passes;
        for (size_t i=0U;i<count && residual>(double)d->tolerance;++i)
        {
            const uint32_t j=chain[i],parent=s->bones[j].parent;
            const skeleton_rigid* frame=parent==HENKA_SKELETON_NO_PARENT?NULL:&globals[parent];
            double tip[3],from[3],to[3];
            skeleton_ik_tip(s,globals,d->effector,tip);
            const double target[3]={d->target.x,d->target.y,d->target.z};
            for (size_t k=0U;k<3U;++k)
            {
                from[k]=tip[k]-globals[j].t[k];
                to[k]=target[k]-globals[j].t[k];
            }
            henka_vec3 a,b;
            if (!skeleton_ik_direction(from,frame,&a) || !skeleton_ik_direction(to,frame,&b)) continue;
            const henka_quat previous=candidate.local[j].rotation;
            henka_quat next=henka_quat_normalize(henka_quat_multiply(skeleton_ik_delta(a,b),previous));
            if (d->max_rest_angle) next=skeleton_ik_limit(next,s->bones[j].rest.rotation,d->max_rest_angle[j]);
            candidate.local[j].rotation=next;
            /* Only descendants on this chain affect the effector. The
             * ancestor frames are unchanged. Update rootward to tipward. */
            for (size_t k=i+1U;k>0U;--k)
                skeleton_ik_update_global(s,&candidate,chain[k-1U],globals);
            const double distance=skeleton_ik_residual(s,globals,d);
            if (!isfinite(distance)) return HENKA_ERROR_NUMERIC_RANGE;
            if (distance>residual)
            {
                candidate.local[j].rotation=previous;
                for (size_t k=i+1U;k>0U;--k)
                    skeleton_ik_update_global(s,&candidate,chain[k-1U],globals);
            }
            else residual=distance;
        }
        if (residual>=before)
        {
            stagnated=true;
            break;
        }
    }
    /* Validate the entire final pose, including off-chain descendants and
     * renderable float palette, through the existing hierarchy authority. */
    henka_skeleton_segments segments;
    const henka_result r=henka_skeleton_evaluate_segments(s,&candidate,&segments);
    if (r!=HENKA_SUCCESS) return r;
    const bool internal_reached=residual<=(double)d->tolerance;
    const henka_vec3 tip=segments.bones[d->effector].tip;
    const double dx=(double)tip.x-d->target.x,dy=(double)tip.y-d->target.y,dz=(double)tip.z-d->target.z;
    residual=sqrt(dx*dx+dy*dy+dz*dz);
    *out=candidate;
    const bool reached=residual<=(double)d->tolerance;
    const henka_skeleton_ik_stop_reason reason=reached?HENKA_SKELETON_IK_REACHED:
        internal_reached?HENKA_SKELETON_IK_OUTPUT_PRECISION:
        stagnated?HENKA_SKELETON_IK_STAGNATED:HENKA_SKELETON_IK_EFFORT_EXHAUSTED;
    *report=(henka_skeleton_ik_report){reached,passes,residual,reason};
    return HENKA_SUCCESS;
}

henka_result henka_skeleton_pose_transform_joint(const henka_skeleton* s,
    const henka_skeleton_pose* input,uint32_t bone,const henka_vec3* model_position,
    const henka_quat* model_rotation_delta,henka_skeleton_pose* out)
{
    if (!out || (!model_position && !model_rotation_delta) ||
        !henka_skeleton_pose_validate(s,input) || bone>=s->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (model_position && (!isfinite(model_position->x) || !isfinite(model_position->y) ||
        !isfinite(model_position->z))) return HENKA_ERROR_INVALID_ARGUMENT;
    if (model_rotation_delta)
    {
        henka_transform t=henka_transform_identity();
        t.rotation=*model_rotation_delta;
        if (!henka_skeleton_transform_valid(t)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    uint32_t chain[HENKA_SKELETON_MAX_BONES];
    size_t count=0U;
    for (uint32_t parent=s->bones[bone].parent;parent!=HENKA_SKELETON_NO_PARENT;
        parent=s->bones[parent].parent)
        chain[count++]=parent;
    skeleton_rigid frame=skeleton_from_local(henka_transform_identity());
    henka_quat rotation=henka_quat_identity();
    for (size_t i=count;i>0U;--i)
    {
        const henka_transform local=input->local[chain[i-1U]];
        const skeleton_rigid next=skeleton_from_local(local);
        frame=skeleton_compose(&frame,&next);
        rotation=henka_quat_normalize(henka_quat_multiply(rotation,local.rotation));
    }
    henka_skeleton_pose candidate=*input;
    if (model_position)
    {
        const double v[3]={(double)model_position->x-frame.t[0],
            (double)model_position->y-frame.t[1],(double)model_position->z-frame.t[2]};
        float values[3];
        for (size_t i=0U;i<3U;++i)
        {
            double component=0.0;
            for (size_t j=0U;j<3U;++j) component+=frame.r[j][i]*v[j];
            if (!skeleton_float(component,&values[i])) return HENKA_ERROR_NUMERIC_RANGE;
        }
        candidate.local[bone].position=(henka_vec3){values[0],values[1],values[2]};
    }
    if (model_rotation_delta)
    {
        const henka_quat delta=henka_quat_multiply(
            henka_quat_multiply(skeleton_ik_conjugate(rotation),*model_rotation_delta),rotation);
        candidate.local[bone].rotation=henka_quat_normalize(
            henka_quat_multiply(delta,candidate.local[bone].rotation));
    }
    henka_skeleton_palette palette;
    const henka_result r=henka_skeleton_evaluate(s,&candidate,&palette);
    if (r==HENKA_SUCCESS) *out=candidate;
    return r;
}
