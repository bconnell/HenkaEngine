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
