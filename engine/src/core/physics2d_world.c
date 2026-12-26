#include <henka/physics2d_tools.h>
#include <henka/scene2d.h>
#include <henka/memory.h>
#include "../scene/scene_internal.h"

#include <float.h>
#include <math.h>
#include <string.h>

#define W2_LIMIT 100000.0
#define W2_PI 3.14159265358979323846
#define W2_SKIN 0.0001
#define W2_PENETRATION 0.002
#define W2_CAST_ITERATIONS 64U
#define W2_MAX_IMPACTS 64U

typedef struct w2_vec { double x,y; } w2_vec;
typedef struct w2_shape {
    w2_vec center, vertices[HENKA_WORLD2D_MAX_VERTICES];
    size_t count;
    double radius;
} w2_shape;
typedef struct w2_contact {
    w2_vec normal,point,second;
    double gap;
    bool two;
} w2_contact;

static w2_vec w2_v(henka_vec2 v) { return (w2_vec){v.x,v.y}; }
static w2_vec w2_add(w2_vec a,w2_vec b) { return (w2_vec){a.x+b.x,a.y+b.y}; }
static w2_vec w2_sub(w2_vec a,w2_vec b) { return (w2_vec){a.x-b.x,a.y-b.y}; }
static w2_vec w2_mul(w2_vec a,double b) { return (w2_vec){a.x*b,a.y*b}; }
static double w2_dot(w2_vec a,w2_vec b) { return a.x*b.x+a.y*b.y; }
static double w2_cross(w2_vec a,w2_vec b) { return a.x*b.y-a.y*b.x; }
static w2_vec w2_perp(w2_vec a) { return (w2_vec){-a.y,a.x}; }
static double w2_length(w2_vec a) { return hypot(a.x,a.y); }
static w2_vec w2_unit(w2_vec a) {
    double n=w2_length(a); return n>1e-12 ? w2_mul(a,1.0/n) : (w2_vec){1,0};
}
static w2_vec w2_rotate(w2_vec a,double angle) {
    double c=cos(angle),s=sin(angle); return (w2_vec){c*a.x-s*a.y,s*a.x+c*a.y};
}
static bool w2_number(double x) { return isfinite(x) && fabs(x)<=W2_LIMIT; }
static bool w2_valid_vec(w2_vec a) { return w2_number(a.x)&&w2_number(a.y); }
static float w2_angle(double a) { return (float)remainder(a,2.0*W2_PI); }
static henka_vec2 w2_float(w2_vec a) { return (henka_vec2){(float)a.x,(float)a.y}; }

henka_result henka_world2d_box(henka_vec2 half,henka_world2d_shape* out)
{
    henka_world2d_shape shape={0};
    if (out==NULL || !w2_valid_vec(w2_v(half)) || half.x<0.001f || half.y<0.001f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    shape.kind=HENKA_WORLD2D_POLYGON; shape.vertex_count=4U;
    shape.vertices[0]=(henka_vec2){-half.x,-half.y};
    shape.vertices[1]=(henka_vec2){half.x,-half.y};
    shape.vertices[2]=(henka_vec2){half.x,half.y};
    shape.vertices[3]=(henka_vec2){-half.x,half.y};
    *out=shape; return HENKA_SUCCESS;
}

static bool w2_shape_valid(const henka_world2d_shape* s)
{
    if (s->kind==HENKA_WORLD2D_CIRCLE)
        return s->vertex_count==0U && w2_number(s->radius) && s->radius>=0.001f;
    if (s->kind!=HENKA_WORLD2D_POLYGON || s->vertex_count<3U ||
        s->vertex_count>HENKA_WORLD2D_MAX_VERTICES) return false;
    for (size_t i=0U;i<s->vertex_count;++i)
        if (!w2_valid_vec(w2_v(s->vertices[i]))) return false;
    for (size_t i=0U;i<s->vertex_count;++i)
    {
        size_t j=(i+1U)%s->vertex_count;
        w2_vec a=w2_v(s->vertices[i]),edge=w2_sub(w2_v(s->vertices[j]),a);
        double len=w2_length(edge);
        if (len<0.002 || w2_cross(edge,w2_mul(a,-1.0))/len<0.001) return false;
        for (size_t k=0U;k<s->vertex_count;++k)
            if (k!=i && k!=j && w2_cross(edge,w2_sub(w2_v(s->vertices[k]),a))/len<=1e-7)
                return false;
    }
    return true;
}
henka_result henka_world2d_shape_mass(const henka_world2d_shape* shape,double density,
    henka_world2d_mass_properties* out)
{
    henka_world2d_mass_properties result={0};
    if (shape==NULL || out==NULL || !w2_shape_valid(shape) ||
        !isfinite(density) || density<=0.0 || density>W2_LIMIT)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (shape->kind==HENKA_WORLD2D_CIRCLE)
    {
        double r=shape->radius;
        result.area=W2_PI*r*r;
        result.mass=density*result.area;
        result.inertia_centroid=0.5*result.mass*r*r;
        result.inertia_origin=result.inertia_centroid;
    }
    else
    {
        double twice_area=0.0,origin_sum=0.0,center_sum=0.0;
        w2_vec centroid={0,0};
        for (size_t i=0U;i<shape->vertex_count;++i)
        {
            w2_vec a=w2_v(shape->vertices[i]);
            w2_vec b=w2_v(shape->vertices[(i+1U)%shape->vertex_count]);
            double cross=w2_cross(a,b);
            twice_area+=cross;
            centroid=w2_add(centroid,w2_mul(w2_add(a,b),cross));
            origin_sum+=cross*(w2_dot(a,a)+w2_dot(a,b)+w2_dot(b,b));
        }
        if (!(twice_area>0.0)) return HENKA_ERROR_NUMERIC_RANGE;
        centroid=w2_mul(centroid,1.0/(3.0*twice_area));
        result.area=0.5*twice_area;
        result.mass=density*result.area;
        result.centroid=w2_float(centroid);
        result.inertia_origin=density*origin_sum/12.0;
        /* Integrate around the centroid directly to avoid cancellation in
         * the parallel-axis subtraction for off-center authored geometry. */
        for (size_t i=0U;i<shape->vertex_count;++i)
        {
            w2_vec a=w2_sub(w2_v(shape->vertices[i]),centroid);
            w2_vec b=w2_sub(w2_v(shape->vertices[(i+1U)%shape->vertex_count]),centroid);
            center_sum+=w2_cross(a,b)*(w2_dot(a,a)+w2_dot(a,b)+w2_dot(b,b));
        }
        result.inertia_centroid=density*center_sum/12.0;
    }
    if (!isfinite(result.area) || !isfinite(result.mass) ||
        !isfinite(result.inertia_origin) || !isfinite(result.inertia_centroid) ||
        !(result.area>0.0 && result.mass>0.0 && result.inertia_centroid>0.0 && result.inertia_origin>0.0))
        return HENKA_ERROR_NUMERIC_RANGE;
    *out=result;
    return HENKA_SUCCESS;
}

static double w2_radius(const henka_world2d_shape* s)
{
    double radius=0.0;
    if (s->kind==HENKA_WORLD2D_CIRCLE) return s->radius;
    for (size_t i=0U;i<s->vertex_count;++i)
        radius=fmax(radius,w2_length(w2_v(s->vertices[i])));
    return radius;
}
static double w2_inner_radius(const henka_world2d_shape* s)
{
    double result=DBL_MAX;
    if (s->kind==HENKA_WORLD2D_CIRCLE) return s->radius;
    for (size_t i=0U;i<s->vertex_count;++i)
    {
        w2_vec p=w2_v(s->vertices[i]);
        w2_vec edge=w2_sub(w2_v(s->vertices[(i+1U)%s->vertex_count]),p);
        result=fmin(result,w2_cross(edge,w2_mul(p,-1.0))/w2_length(edge));
    }
    return result;
}
static bool w2_oneway_valid(const henka_world2d_body* b)
{
    if (!b->one_way) return true;
    if (b->trigger || b->kinematic || b->inverse_mass!=0.0f || b->angle!=0.0f ||
        b->shape.kind!=HENKA_WORLD2D_POLYGON || b->shape.vertex_count!=4U) return false;
    const henka_vec2* v=b->shape.vertices;
    return v[0].x<v[1].x && v[0].y<v[3].y &&
        v[0].y==v[1].y && v[1].x==v[2].x &&
        v[2].y==v[3].y && v[3].x==v[0].x;
}
static bool w2_body_valid(const henka_world2d_body* b)
{
    return b->id && b->layer && w2_shape_valid(&b->shape) && w2_oneway_valid(b) &&
        w2_valid_vec(w2_v(b->position)) && w2_valid_vec(w2_v(b->velocity)) &&
        isfinite(b->angle) && fabs((double)b->angle)<=W2_PI+1e-6 &&
        w2_number(b->angular_velocity) && w2_valid_vec(w2_v(b->force)) && w2_number(b->torque) &&
        b->inverse_mass>=0.0f && b->inverse_mass<=10000.0f &&
        b->inverse_inertia>=0.0f && b->inverse_inertia<=10000.0f &&
        b->restitution>=0.0f && b->restitution<=1.0f &&
        b->friction>=0.0f && b->friction<=1.0f &&
        b->gravity_scale>=0.0f && b->gravity_scale<=10.0f &&
        (b->inverse_mass==0.0f ? b->inverse_inertia==0.0f && !b->asleep &&
            b->force.x==0.0f && b->force.y==0.0f && b->torque==0.0f :
            b->inverse_mass>=0.0001f) &&
        (!b->kinematic || (b->inverse_mass==0.0f && b->inverse_inertia==0.0f && !b->quiet_ticks)) &&
        (b->kinematic || b->inverse_inertia!=0.0f || b->angular_velocity==0.0f) &&
        (b->kinematic || (b->inverse_mass!=0.0f && !b->asleep) ||
            (b->velocity.x==0.0f && b->velocity.y==0.0f && b->angular_velocity==0.0f));
}
static size_t w2_find(const henka_world2d* w,uint64_t id)
{
    size_t lo=0U,hi=w->body_count;
    while (lo<hi) { size_t m=lo+(hi-lo)/2U; if (w->bodies[m].id<id) lo=m+1U; else hi=m; }
    return lo<w->body_count && w->bodies[lo].id==id ? lo : SIZE_MAX;
}
henka_result henka_world2d_set_kinematic_velocity(henka_world2d* w,uint64_t id,
    henka_vec2 velocity,float angular_velocity)
{
    if (!w || w->body_count>HENKA_WORLD2D_MAX_BODIES || !id ||
        !w2_valid_vec(w2_v(velocity)) || !w2_number(angular_velocity))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t i=w2_find(w,id);
    if (i==SIZE_MAX || !w->bodies[i].kinematic || !w2_body_valid(&w->bodies[i]))
        return HENKA_ERROR_INVALID_ARGUMENT;
    w->bodies[i].velocity=velocity;w->bodies[i].angular_velocity=angular_velocity;
    return HENKA_SUCCESS;
}
static bool w2_kinematic_moving(const henka_world2d_body* b)
{
    return b->kinematic && (b->velocity.x!=0.0f || b->velocity.y!=0.0f || b->angular_velocity!=0.0f);
}
static bool w2_oneway_pair(const henka_world2d_body* a,const henka_world2d_body* b)
{
    return (a->one_way || b->one_way) && !a->trigger && !b->trigger;
}
static bool w2_selected(const henka_world2d_body* a,const henka_world2d_body* b)
{
    if (w2_oneway_pair(a,b) && a->inverse_mass+b->inverse_mass==0.0f) return false;
    return (a->inverse_mass>0.0f || b->inverse_mass>0.0f || a->kinematic || b->kinematic || a->trigger || b->trigger) &&
        (a->layer&b->mask)!=0U && (b->layer&a->mask)!=0U;
}
static int w2_compare(henka_world2d_contact a,henka_world2d_contact b)
{
    if (a.first_id!=b.first_id) return a.first_id<b.first_id ? -1 : 1;
    if (a.second_id!=b.second_id) return a.second_id<b.second_id ? -1 : 1;
    return 0;
}
static int w2_warm_compare(const henka_world2d_warm_contact* a,const henka_world2d_warm_contact* b)
{
    if (a->first_id!=b->first_id) return a->first_id<b->first_id ? -1 : 1;
    if (a->second_id!=b->second_id) return a->second_id<b->second_id ? -1 : 1;
    return 0;
}
static bool w2_warm_valid(const henka_world2d* w)
{
    if (!w->warm_enabled) return w->warm_count==0U && w->warm_dt==0.0f;
    if (w->warm_count>HENKA_WORLD2D_MAX_WARM_CONTACTS ||
        !isfinite(w->warm_dt) || w->warm_dt<0.0f || w->warm_dt>0.1f ||
        (w->warm_count && w->warm_dt==0.0f)) return false;
    for (size_t i=0U;i<w->warm_count;++i)
    {
        const henka_world2d_warm_contact* p=&w->warm_contacts[i];
        double mu;
        if (!p->first_id || p->first_id>=p->second_id ||
            (i && w2_warm_compare(&w->warm_contacts[i-1U],p)>=0) ||
            p->point_count<1U || p->point_count>2U ||
            !w2_valid_vec(w2_v(p->normal)) || fabs(w2_length(w2_v(p->normal))-1.0)>1e-4 ||
            !(p->first_inverse_mass>=0.0f && p->first_inverse_mass<=10000.0f) ||
            !(p->second_inverse_mass>=0.0f && p->second_inverse_mass<=10000.0f) ||
            !(p->first_inverse_inertia>=0.0f && p->first_inverse_inertia<=10000.0f) ||
            !(p->second_inverse_inertia>=0.0f && p->second_inverse_inertia<=10000.0f) ||
            !(p->first_friction>=0.0f && p->first_friction<=1.0f) ||
            !(p->second_friction>=0.0f && p->second_friction<=1.0f)) return false;
        mu=sqrt((double)p->first_friction*p->second_friction);
        for (size_t k=0U;k<p->point_count;++k)
            if (!w2_valid_vec(w2_v(p->first_local[k])) || !w2_valid_vec(w2_v(p->second_local[k])) ||
                !(p->normal_impulse[k]>=0.0f && p->normal_impulse[k]<=100000000.0f) ||
                !isfinite(p->tangent_impulse[k]) ||
                fabs(p->tangent_impulse[k])>mu*p->normal_impulse[k]+0.001) return false;
    }
    return true;
}
henka_result henka_world2d_set_warm_start(henka_world2d* w,bool enabled)
{
    if (!w || w->body_count>HENKA_WORLD2D_MAX_BODIES) return HENKA_ERROR_INVALID_ARGUMENT;
    if (w->warm_enabled!=enabled || !w2_warm_valid(w))
    {
        w->warm_enabled=enabled;
        w->warm_count=0U; w->warm_dt=0.0f;
        memset(w->warm_contacts,0,sizeof(w->warm_contacts));
    }
    return HENKA_SUCCESS;
}

static bool w2_valid(const henka_world2d* w,const henka_world2d_config* c)
{
    if (w==NULL || c==NULL || w->body_count>HENKA_WORLD2D_MAX_BODIES ||
        w->joint_count>HENKA_WORLD2D_MAX_JOINTS || w->contact_count>HENKA_WORLD2D_MAX_CONTACTS ||
        w->event_count>HENKA_WORLD2D_MAX_EVENTS ||
        !w2_valid_vec(w2_v(c->gravity)) || !(c->dt>0.0f && c->dt<=0.1f) ||
        !w2_number(c->bounce_threshold) || c->bounce_threshold<0 ||
        !w2_number(c->sleep_linear) || c->sleep_linear<0 ||
        !w2_number(c->sleep_angular) || c->sleep_angular<0 ||
        !c->substeps || c->substeps>32U || !c->iterations || c->iterations>32U ||
        c->sleep_ticks>36000U || !w2_warm_valid(w)) return false;
    for (size_t i=0U;i<w->body_count;++i)
        if (!w2_body_valid(&w->bodies[i]) || (i && w->bodies[i-1U].id>=w->bodies[i].id)) return false;
    for (size_t i=0U;i<w->joint_count;++i)
    {
        const henka_world2d_joint* j=&w->joints[i];
        size_t a=w2_find(w,j->first_id),b=w2_find(w,j->second_id);
        if (!j->id || (i && w->joints[i-1U].id>=j->id) || a==SIZE_MAX || b==SIZE_MAX || a==b ||
            w->bodies[a].trigger || w->bodies[b].trigger ||
            (w->bodies[a].inverse_mass==0.0f && w->bodies[b].inverse_mass==0.0f) ||
            !w2_valid_vec(w2_v(j->first_anchor)) || !w2_valid_vec(w2_v(j->second_anchor)) ||
            j->kind<HENKA_WORLD2D_DISTANCE || j->kind>HENKA_WORLD2D_PRISMATIC) return false;
        if (j->kind==HENKA_WORLD2D_DISTANCE || j->kind==HENKA_WORLD2D_PRISMATIC)
        {
            if (!w2_number(j->min_distance) || !w2_number(j->max_distance) ||
                (j->kind==HENKA_WORLD2D_DISTANCE && j->min_distance<0.0f) ||
                j->max_distance<j->min_distance) return false;
        }
        if (j->kind==HENKA_WORLD2D_PRISMATIC &&
            (!w2_valid_vec(w2_v(j->local_axis)) || fabs(w2_length(w2_v(j->local_axis))-1.0)>1e-5))
            return false;
        if (j->kind!=HENKA_WORLD2D_DISTANCE &&
            (!isfinite(j->reference_angle) || fabs(j->reference_angle)>W2_PI+1e-6)) return false;
        if (j->kind==HENKA_WORLD2D_REVOLUTE &&
            (!w2_number(j->motor_speed) || !w2_number(j->max_motor_torque) ||
                j->max_motor_torque<0.0f ||
                (j->angle_limit && (!isfinite(j->min_angle) || !isfinite(j->max_angle) ||
                    j->min_angle < -W2_PI-1e-6 || j->max_angle > W2_PI+1e-6 ||
                    j->min_angle>j->max_angle)))) return false;
    }
    for (size_t i=0U;i<w->contact_count;++i)
        if (!w->contacts[i].first_id || w->contacts[i].first_id>=w->contacts[i].second_id ||
            (i && w2_compare(w->contacts[i-1U],w->contacts[i])>=0)) return false;
    return true;
}

henka_result henka_world2d_validate(const henka_world2d* w,const henka_world2d_config* c)
{
    if (!w2_valid(w,c)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<w->event_count;++i)
    {
        const henka_world2d_event* event=&w->events[i];
        if (!event->contact.first_id || event->contact.first_id>=event->contact.second_id ||
            event->kind<HENKA_WORLD2D_BEGIN || event->kind>HENKA_WORLD2D_END)
            return HENKA_ERROR_INVALID_ARGUMENT;
        if (i)
        {
            const henka_world2d_event* previous=&w->events[i-1U];
            int order=w2_compare(previous->contact,event->contact);
            if (order>0 || (order==0 && (previous->kind!=HENKA_WORLD2D_END ||
                event->kind!=HENKA_WORLD2D_BEGIN || previous->contact.trigger==event->contact.trigger)))
                return HENKA_ERROR_INVALID_ARGUMENT;
        }
    }
    return HENKA_SUCCESS;
}

static w2_shape w2_at(const henka_world2d_body* b,double t)
{
    w2_shape s={0}; double angle=b->angle;
    s.center=w2_v(b->position);
    if (t!=0.0)
    {
        angle+=b->angular_velocity*t;
        s.center=w2_add(s.center,w2_mul(w2_v(b->velocity),t));
    }
    s.count=b->shape.kind==HENKA_WORLD2D_POLYGON ? b->shape.vertex_count : 0U;
    s.radius=b->shape.radius;
    for (size_t i=0U;i<s.count;++i)
        s.vertices[i]=w2_add(s.center,w2_rotate(w2_v(b->shape.vertices[i]),angle));
    return s;
}
static void w2_project(const w2_shape* s,w2_vec n,double* lo,double* hi)
{
    *lo=*hi=w2_dot(s->center,n);
    if (!s->count) { *lo-=s->radius; *hi+=s->radius; return; }
    *lo=*hi=w2_dot(s->vertices[0],n);
    for (size_t i=1U;i<s->count;++i)
    { double p=w2_dot(s->vertices[i],n); *lo=fmin(*lo,p); *hi=fmax(*hi,p); }
}
static void w2_axis(const w2_shape* a,const w2_shape* b,w2_vec n,w2_contact* best)
{
    double al,ah,bl,bh,gap;
    n=w2_unit(n);
    w2_project(a,n,&al,&ah); w2_project(b,n,&bl,&bh);
    gap=bl-ah;
    if (al-bh>gap) { gap=al-bh; n=w2_mul(n,-1.0); }
    if (gap>best->gap) { best->gap=gap; best->normal=n; }
}
static void w2_faces(const w2_shape* a,const w2_shape* b,const w2_shape* s,w2_contact* best)
{
    for (size_t i=0U;i<s->count;++i)
        w2_axis(a,b,w2_perp(w2_sub(s->vertices[(i+1U)%s->count],s->vertices[i])),best);
}
static w2_vec w2_nearest_vertex(const w2_shape* poly,w2_vec center)
{
    w2_vec nearest=poly->vertices[0]; double d=w2_length(w2_sub(nearest,center));
    for (size_t i=1U;i<poly->count;++i)
    { double x=w2_length(w2_sub(poly->vertices[i],center)); if (x<d) { d=x; nearest=poly->vertices[i]; } }
    return nearest;
}
static void w2_support(const w2_shape* s,w2_vec n,w2_vec tangent,double* edge,double* lo,double* hi)
{
    double minp;
    if (!s->count)
    {
        w2_vec p=w2_add(s->center,w2_mul(n,s->radius));
        *edge=w2_dot(p,n); *lo=*hi=w2_dot(p,tangent); return;
    }
    w2_project(s,n,&minp,edge);
    *lo=DBL_MAX; *hi=-DBL_MAX;
    for (size_t i=0U;i<s->count;++i)
        if (*edge-w2_dot(s->vertices[i],n)<=1e-6)
        { double t=w2_dot(s->vertices[i],tangent); *lo=fmin(*lo,t); *hi=fmax(*hi,t); }
}
/* A one-way surface is an explicit finite top face, not a solid SAT
 * rectangle with a velocity heuristic. Bottom support features determine
 * its manifold, including two-point contact for a flat polygon edge. */
static bool w2_oneway_measure(const henka_world2d_body* a,const henka_world2d_body* b,
    double t,w2_contact* out)
{
    const henka_world2d_body* platform=a->one_way?a:b;
    const henka_world2d_body* mover=a->one_way?b:a;
    const w2_shape shape=w2_at(mover,t);
    const double top=(double)platform->position.y+platform->shape.vertices[2].y;
    const double left=(double)platform->position.x+platform->shape.vertices[0].x;
    const double right=(double)platform->position.x+platform->shape.vertices[1].x;
    double bottom,lo,hi;
    w2_support(&shape,(w2_vec){0,-1},(w2_vec){1,0},&bottom,&lo,&hi);
    const double l=fmax(lo,left),r=fmin(hi,right);
    w2_contact hit={0};
    hit.normal=(w2_vec){0,a->one_way?1.0:-1.0};
    hit.gap=-bottom-top;
    hit.point=(w2_vec){(l+r)*0.5,top+hit.gap*0.5};
    if (r-l>1e-6)
    {
        hit.point.x=l;hit.second=(w2_vec){r,hit.point.y};hit.two=true;
    }
    *out=hit;
    return l<=r;
}

/* Find the first downward support-plane crossing, conservatively bounding
 * angular support speed. A crossing outside the finite face is reported
 * separately so it cannot turn into a side collision later in this tick. */
static henka_result w2_oneway_cast(const henka_world2d_body* a,const henka_world2d_body* b,
    double duration,bool* crossed,bool* hit,double* time)
{
    const henka_world2d_body* mover=a->one_way?b:a;
    const double rate=fmax(0.0,-(double)mover->velocity.y)+
        fabs(mover->angular_velocity)*w2_radius(&mover->shape);
    double t=0.0;
    *crossed=false;*hit=false;
    for (uint32_t i=0U;i<W2_CAST_ITERATIONS;++i)
    {
        w2_contact contact;
        const bool inside=w2_oneway_measure(a,b,t,&contact);
        if (contact.gap<=W2_SKIN)
        {
            *crossed=true;*hit=inside;*time=t;return HENKA_SUCCESS;
        }
        if (rate<=1e-12 || contact.gap-W2_SKIN>rate*(duration-t)) return HENKA_SUCCESS;
        const double advance=(contact.gap-W2_SKIN*0.5)/rate;
        if (advance<=1e-12 || t+advance<=t) return HENKA_ERROR_LIMIT;
        t=fmin(duration,t+advance);
    }
    return HENKA_ERROR_LIMIT;
}
typedef struct w2_edge {
    w2_vec start,end,normal;
    double alignment;
} w2_edge;
static w2_edge w2_best_edge(const w2_shape* shape,w2_vec direction)
{
    w2_edge result={{0,0},{0,0},{1,0},-DBL_MAX};
    for (size_t i=0U;i<shape->count;++i)
    {
        w2_vec p=shape->vertices[i],q=shape->vertices[(i+1U)%shape->count];
        w2_vec n=w2_unit(w2_mul(w2_perp(w2_sub(q,p)),-1.0));
        double alignment=w2_dot(n,direction);
        if (alignment>result.alignment) result=(w2_edge){p,q,n,alignment};
    }
    return result;
}
/* Reference/incident edge clipping for arbitrary convex polygon angles.
 * The SAT axis remains the solver normal. Clip along both reference side
 * planes, then retain incident points within contact skin of the face. */
static void w2_clip_manifold(const w2_shape* a,const w2_shape* b,w2_contact* c)
{
    w2_edge ea=w2_best_edge(a,c->normal),eb=w2_best_edge(b,w2_mul(c->normal,-1.0));
    bool reference_a=ea.alignment>=eb.alignment-1e-9;
    w2_edge reference=reference_a ? ea : eb;
    const w2_shape* other=reference_a ? b : a;
    w2_edge incident;
    w2_vec tangent,p,q,edge;
    double lo,hi,start,end,delta,t0=0.0,t1=1.0;
    w2_vec points[2]; size_t count=0U;
    /* In a deep containment case an axis can point toward a vertex rather
     * than an actual reference edge. Retain the support fallback then. */
    if (reference.alignment<0.99999) return;
    incident=w2_best_edge(other,w2_mul(reference.normal,-1.0));
    tangent=w2_unit(w2_sub(reference.end,reference.start));
    p=incident.start; q=incident.end; edge=w2_sub(q,p);
    lo=w2_dot(reference.start,tangent); hi=w2_dot(reference.end,tangent);
    start=w2_dot(p,tangent); end=w2_dot(q,tangent); delta=end-start;
    if (fabs(delta)<1e-12)
    {
        if (start<lo-1e-7 || start>hi+1e-7) return;
    }
    else
    {
        double x=(lo-start)/delta,y=(hi-start)/delta;
        t0=fmax(0.0,fmin(x,y)); t1=fmin(1.0,fmax(x,y));
        if (t0>t1) return;
    }
    for (size_t i=0U;i<2U;++i)
    {
        double t=i ? t1 : t0;
        w2_vec point=w2_add(p,w2_mul(edge,t));
        double separation=w2_dot(w2_sub(point,reference.start),reference.normal);
        if (separation>W2_SKIN+1e-7) continue;
        point=w2_sub(point,w2_mul(reference.normal,separation*0.5));
        if (count && w2_length(w2_sub(point,points[0]))<=1e-6) continue;
        points[count++]=point;
    }
    if (count)
    {
        w2_vec order=w2_perp(c->normal);
        if (count==2U && w2_dot(points[0],order)>w2_dot(points[1],order))
        { w2_vec temp=points[0]; points[0]=points[1]; points[1]=temp; }
        c->point=points[0]; c->two=count==2U;
        if (c->two) c->second=points[1];
    }
}
/* SAT with the circle/closest-vertex axis. Contact point is the midpoint
 * of opposing support features projected onto their shared tangent. */
static w2_contact w2_measure(const henka_world2d_body* a,const henka_world2d_body* b,double t)
{
    w2_shape x=w2_at(a,t),y=w2_at(b,t);
    w2_contact c={{1,0},{0,0},{0,0},-DBL_MAX,false};
    w2_vec tangent; double ae,be,al,ah,bl,bh,p;
    w2_faces(&x,&y,&x,&c); w2_faces(&x,&y,&y,&c);
    if (!x.count && !y.count) w2_axis(&x,&y,w2_sub(y.center,x.center),&c);
    else if (!x.count) w2_axis(&x,&y,w2_sub(w2_nearest_vertex(&y,x.center),x.center),&c);
    else if (!y.count) w2_axis(&x,&y,w2_sub(y.center,w2_nearest_vertex(&x,y.center)),&c);
    if (c.gap>W2_SKIN*2.0) return c;
    tangent=w2_perp(c.normal);
    w2_support(&x,c.normal,tangent,&ae,&al,&ah);
    w2_support(&y,w2_mul(c.normal,-1.0),tangent,&be,&bl,&bh);
    if (ah<bl) p=(ah+bl)*0.5;
    else if (bh<al) p=(bh+al)*0.5;
    else p=(fmax(al,bl)+fmin(ah,bh))*0.5;
    c.point=w2_add(w2_mul(c.normal,(ae-be)*0.5),w2_mul(tangent,p));
    /* Aligned opposing face features use two endpoints, not an arbitrary
     * single midpoint. Vertex/face and curved contacts remain single-point. */
    if (x.count && y.count && fmin(ah,bh)-fmax(al,bl)>1e-5)
    {
        w2_vec origin=w2_mul(c.normal,(ae-be)*0.5);
        c.point=w2_add(origin,w2_mul(tangent,fmax(al,bl)));
        c.second=w2_add(origin,w2_mul(tangent,fmin(ah,bh)));
        c.two=true;
    }
    if (x.count && y.count) w2_clip_manifold(&x,&y,&c);
    return c;
}
static bool w2_pose_valid(const henka_world2d_body* body)
{
    return body!=NULL && w2_shape_valid(&body->shape) &&
        w2_valid_vec(w2_v(body->position)) && isfinite(body->angle) &&
        fabs(body->angle)<=W2_PI+1e-6;
}
static henka_world2d_manifold w2_public_manifold(w2_contact hit)
{
    henka_world2d_manifold result={0};
    result.separation=(float)hit.gap; result.normal=w2_float(hit.normal);
    if (hit.gap<=W2_SKIN)
    {
        result.point_count=hit.two ? 2U : 1U;
        result.points[0]=w2_float(hit.point);
        if (hit.two) result.points[1]=w2_float(hit.second);
    }
    return result;
}
henka_result henka_world2d_measure_contact(const henka_world2d_body* first,
    const henka_world2d_body* second,henka_world2d_manifold* out)
{
    if (out==NULL || !w2_pose_valid(first) || !w2_pose_valid(second))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *out=w2_public_manifold(w2_measure(first,second,0.0));
    return HENKA_SUCCESS;
}
/* Circumscribed swept bounds remain conservative under rotation. */
static bool w2_candidate(const henka_world2d_body* a,const henka_world2d_body* b,double dt)
{
    w2_vec p=w2_sub(w2_v(b->position),w2_v(a->position));
    w2_vec q=w2_add(p,w2_mul(w2_sub(w2_v(b->velocity),w2_v(a->velocity)),dt));
    double r=w2_radius(&a->shape)+w2_radius(&b->shape)+W2_SKIN;
    return fmin(p.x,q.x)<=r && fmax(p.x,q.x)>=-r &&
        fmin(p.y,q.y)<=r && fmax(p.y,q.y)>=-r;
}

typedef struct w2_bounds {
    double min_x,max_x,min_y,max_y;
    size_t index;
} w2_bounds;
/* A row holds all higher-index partners; body IDs are strictly sorted.
 * Circumscribed radii include arbitrary angular orientation throughout
 * the sweep. Skin padding is shared across both bodies. */
#if HENKA_WORLD2D_MAX_BODIES > 64U
#error Convex broadphase pair rows require at most 64 bodies
#endif
typedef struct w2_pair_set {
    uint64_t rows[HENKA_WORLD2D_MAX_BODIES];
} w2_pair_set;
static void w2_build_pairs(const henka_world2d* w,double seconds,w2_pair_set* set)
{
    w2_bounds sorted[HENKA_WORLD2D_MAX_BODIES];
    *set=(w2_pair_set){0};
    for (size_t i=0U;i<w->body_count;++i)
    {
        const henka_world2d_body* b=&w->bodies[i];
        double radius=w2_radius(&b->shape)+W2_SKIN;
        double x=b->position.x,y=b->position.y,ex=x+b->velocity.x*seconds,ey=y+b->velocity.y*seconds;
        w2_bounds next={fmin(x,ex)-radius,fmax(x,ex)+radius,fmin(y,ey)-radius,fmax(y,ey)+radius,i};
        size_t j=i;
        while (j>0U && sorted[j-1U].min_x>next.min_x)
        { sorted[j]=sorted[j-1U]; --j; }
        sorted[j]=next;
    }
    for (size_t i=0U;i<w->body_count;++i)
        for (size_t j=i+1U;j<w->body_count;++j)
        {
            const w2_bounds* a=&sorted[i],*b=&sorted[j];
            size_t lo,hi;
            if (b->min_x>a->max_x) break;
            if (a->min_y>b->max_y || b->min_y>a->max_y ||
                !w2_selected(&w->bodies[a->index],&w->bodies[b->index])) continue;
            lo=a->index<b->index ? a->index : b->index;
            hi=a->index<b->index ? b->index : a->index;
            set->rows[lo]|=UINT64_C(1)<<hi;
        }
}
static bool w2_pair_present(const w2_pair_set* set,size_t i,size_t j)
{
    return (set->rows[i]&(UINT64_C(1)<<j))!=0U;
}
henka_result henka_world2d_broadphase(const henka_world2d* w,float seconds,
    henka_physics2d_pair* pairs,size_t capacity,size_t* required_count)
{
    w2_pair_set set;
    size_t count=0U;
    if (!w || w->body_count>HENKA_WORLD2D_MAX_BODIES || !required_count ||
        !isfinite(seconds) || seconds<0.0f || seconds>0.1f ||
        (!pairs && capacity)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<w->body_count;++i)
        if (!w2_body_valid(&w->bodies[i]) || (i && w->bodies[i-1U].id>=w->bodies[i].id))
            return HENKA_ERROR_INVALID_ARGUMENT;
    w2_build_pairs(w,seconds,&set);
    for (size_t i=0U;i<w->body_count;++i)
        for (size_t j=i+1U;j<w->body_count;++j)
            if (w2_pair_present(&set,i,j)) ++count;
    *required_count=count;
    if (!pairs) return HENKA_SUCCESS;
    if (capacity<count) return HENKA_ERROR_LIMIT;
    count=0U;
    for (size_t i=0U;i<w->body_count;++i)
        for (size_t j=i+1U;j<w->body_count;++j)
            if (w2_pair_present(&set,i,j))
                pairs[count++]=(henka_physics2d_pair){w->bodies[i].id,w->bodies[j].id};
    return HENKA_SUCCESS;
}

static henka_result w2_cast(const henka_world2d_body* a,const henka_world2d_body* b,
    double duration,bool* hit,double* time)
{
    const w2_vec relative=w2_sub(w2_v(b->velocity),w2_v(a->velocity));
    const double rotation_speed=fabs(a->angular_velocity)*w2_radius(&a->shape)+
        fabs(b->angular_velocity)*w2_radius(&b->shape);
    double t=0.0;
    *hit=false;
    if (!w2_candidate(a,b,duration)) return HENKA_SUCCESS;
    for (uint32_t i=0U;i<W2_CAST_ITERATIONS;++i)
    {
        w2_contact c=w2_measure(a,b,t);
        /* The current separating axis is held fixed during this advance.
         * Translational projection plus maximum rotational support motion
         * bounds its closing speed, even if the next best axis changes. */
        double speed=fmax(0.0,-w2_dot(relative,c.normal))+rotation_speed;
        double advance;
        if (c.gap<=W2_SKIN) { *hit=true; *time=t; return HENKA_SUCCESS; }
        if (speed<=1e-12 || c.gap-W2_SKIN>speed*(duration-t)) return HENKA_SUCCESS;
        /* Advance by a conservative separation lower bound divided by
         * maximum relative point speed. Never advance past a possible hit. */
        advance=(c.gap-W2_SKIN*0.5)/speed;
        if (advance<=1e-12 || t+advance<=t) return HENKA_ERROR_LIMIT;
        t=fmin(duration,t+advance);
    }
    return HENKA_ERROR_LIMIT;
}
henka_result henka_world2d_cast_pair(const henka_world2d_body* first,
    const henka_world2d_body* second,float seconds,henka_world2d_cast_result* out)
{
    henka_world2d_cast_result candidate={0};
    henka_result result;
    if (out==NULL || !w2_pose_valid(first) || !w2_pose_valid(second) ||
        !w2_valid_vec(w2_v(first->velocity)) || !w2_valid_vec(w2_v(second->velocity)) ||
        !w2_number(first->angular_velocity) || !w2_number(second->angular_velocity) ||
        !isfinite(seconds) || seconds<0.0f || seconds>0.1f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    candidate.time=seconds;
    result=w2_cast(first,second,seconds,&candidate.hit,&candidate.time);
    if (result!=HENKA_SUCCESS) return result;
    if (candidate.hit)
        candidate.manifold=w2_public_manifold(w2_measure(first,second,candidate.time));
    *out=candidate;
    return HENKA_SUCCESS;
}

static void w2_awaken(henka_world2d_body* b)
{
    if (b->inverse_mass>0.0f && b->asleep) { b->asleep=false; b->quiet_ticks=0U; }
}
henka_result henka_world2d_wake(henka_world2d* w,uint64_t id)
{
    size_t i;
    if (w==NULL || w->body_count>HENKA_WORLD2D_MAX_BODIES || !id) return HENKA_ERROR_INVALID_ARGUMENT;
    i=w2_find(w,id);
    if (i==SIZE_MAX || w->bodies[i].inverse_mass==0.0f) return HENKA_ERROR_INVALID_ARGUMENT;
    w->bodies[i].asleep=false; w->bodies[i].quiet_ticks=0U; return HENKA_SUCCESS;
}

/* Validate the sorted identity map before finding a target, even if the
 * caller has directly authored an invalid world since its last tick. */
static henka_world2d_body* w2_load_target(henka_world2d* w,uint64_t id)
{
    size_t i;
    if (!w || !id || w->body_count>HENKA_WORLD2D_MAX_BODIES) return NULL;
    for (size_t k=0U;k<w->body_count;++k)
        if (!w->bodies[k].id || (k && w->bodies[k-1U].id>=w->bodies[k].id)) return NULL;
    i=w2_find(w,id);
    if (i==SIZE_MAX || !w2_body_valid(&w->bodies[i]) || !w->bodies[i].inverse_mass) return NULL;
    return &w->bodies[i];
}
henka_result henka_world2d_add_force(henka_world2d* w,uint64_t id,henka_vec2 force,henka_vec2 offset)
{
    henka_world2d_body* b=w2_load_target(w,id);
    w2_vec f;
    double torque;
    if (!b || !w2_valid_vec(w2_v(force)) || !w2_valid_vec(w2_v(offset)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    f=w2_add(w2_v(b->force),w2_v(force));
    torque=(double)b->torque+w2_cross(w2_v(offset),w2_v(force));
    if (!w2_valid_vec(f) || !w2_number(torque)) return HENKA_ERROR_NUMERIC_RANGE;
    b->force=w2_float(f); b->torque=(float)torque;
    if (force.x!=0.0f || force.y!=0.0f) w2_awaken(b);
    return HENKA_SUCCESS;
}
henka_result henka_world2d_add_torque(henka_world2d* w,uint64_t id,float torque)
{
    henka_world2d_body* b=w2_load_target(w,id);
    double next;
    if (!b || !w2_number(torque)) return HENKA_ERROR_INVALID_ARGUMENT;
    next=(double)b->torque+torque;
    if (!w2_number(next)) return HENKA_ERROR_NUMERIC_RANGE;
    b->torque=(float)next;
    if (torque!=0.0f) w2_awaken(b);
    return HENKA_SUCCESS;
}
henka_result henka_world2d_add_impulse(henka_world2d* w,uint64_t id,henka_vec2 impulse,henka_vec2 offset)
{
    henka_world2d_body* b=w2_load_target(w,id);
    w2_vec v;
    double omega;
    if (!b || !w2_valid_vec(w2_v(impulse)) || !w2_valid_vec(w2_v(offset)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    v=w2_add(w2_v(b->velocity),w2_mul(w2_v(impulse),b->inverse_mass));
    omega=b->angular_velocity+w2_cross(w2_v(offset),w2_v(impulse))*b->inverse_inertia;
    if (!w2_valid_vec(v) || !w2_number(omega)) return HENKA_ERROR_NUMERIC_RANGE;
    b->velocity=w2_float(v); b->angular_velocity=(float)omega;
    if (impulse.x!=0.0f || impulse.y!=0.0f) w2_awaken(b);
    return HENKA_SUCCESS;
}
henka_result henka_world2d_add_angular_impulse(henka_world2d* w,uint64_t id,float impulse)
{
    henka_world2d_body* b=w2_load_target(w,id);
    double omega;
    if (!b || !w2_number(impulse)) return HENKA_ERROR_INVALID_ARGUMENT;
    omega=b->angular_velocity+(double)impulse*b->inverse_inertia;
    if (!w2_number(omega)) return HENKA_ERROR_NUMERIC_RANGE;
    b->angular_velocity=(float)omega;
    if (impulse!=0.0f && b->inverse_inertia!=0.0f) w2_awaken(b);
    return HENKA_SUCCESS;
}

static w2_vec w2_point_velocity(const henka_world2d_body* b,w2_vec r)
{ return w2_add(w2_v(b->velocity),w2_mul(w2_perp(r),b->angular_velocity)); }
static double w2_effective(const henka_world2d_body* a,const henka_world2d_body* b,
    w2_vec ra,w2_vec rb,w2_vec n)
{
    double x=w2_cross(ra,n),y=w2_cross(rb,n);
    return a->inverse_mass+b->inverse_mass+x*x*a->inverse_inertia+y*y*b->inverse_inertia;
}
static bool w2_impulse(henka_world2d_body* b,w2_vec r,w2_vec impulse)
{
    w2_vec v; double omega;
    if (b->inverse_mass==0.0f) return true;
    v=w2_add(w2_v(b->velocity),w2_mul(impulse,b->inverse_mass));
    omega=b->angular_velocity+w2_cross(r,impulse)*b->inverse_inertia;
    if (!w2_valid_vec(v) || !w2_number(omega)) return false;
    if (w2_dot(impulse,impulse)>1e-18) w2_awaken(b);
    b->velocity=w2_float(v); b->angular_velocity=(float)omega; return true;
}
static bool w2_shift(henka_world2d_body* b,w2_vec delta,double angle)
{
    w2_vec p;
    if (b->inverse_mass==0.0f) return true;
    p=w2_add(w2_v(b->position),delta);
    if (!w2_valid_vec(p) || !w2_number(angle)) return false;
    if (w2_dot(delta,delta)>1e-16 || fabs(angle)>1e-8) w2_awaken(b);
    b->position=w2_float(p); b->angle=w2_angle(b->angle+angle); return true;
}
static bool w2_apply_pair_impulse(henka_world2d_body* a,henka_world2d_body* b,
    w2_vec ra,w2_vec rb,w2_vec direction,double magnitude)
{
    return w2_impulse(a,ra,w2_mul(direction,-magnitude)) &&
        w2_impulse(b,rb,w2_mul(direction,magnitude));
}
static bool w2_friction(henka_world2d_body* a,henka_world2d_body* b,
    w2_vec ra,w2_vec rb,w2_vec tangent,double normal_impulse)
{
    double bound=sqrt((double)a->friction*b->friction)*normal_impulse;
    double den=w2_effective(a,b,ra,rb,tangent),jt=0.0;
    if (den>0.0 && bound>0.0)
    {
        w2_vec v=w2_sub(w2_point_velocity(b,rb),w2_point_velocity(a,ra));
        jt=fmax(-bound,fmin(bound,-w2_dot(v,tangent)/den));
    }
    return w2_apply_pair_impulse(a,b,ra,rb,tangent,jt);
}
static double w2_normal_rhs(const henka_world2d_body* a,const henka_world2d_body* b,
    w2_vec ra,w2_vec rb,w2_vec normal,const henka_world2d_config* cfg)
{
    double vn=w2_dot(w2_sub(w2_point_velocity(b,rb),w2_point_velocity(a,ra)),normal);
    double e=-vn>cfg->bounce_threshold ? fmin(a->restitution,b->restitution) : 0.0;
    return -vn-e*fmin(vn,0.0);
}
static bool w2_solve_contact(henka_world2d_body* a,henka_world2d_body* b,w2_contact c,
    const henka_world2d_config* cfg)
{
    w2_vec ra=w2_sub(c.point,w2_v(a->position)),rb=w2_sub(c.point,w2_v(b->position));
    w2_vec tangent=w2_perp(c.normal);
    double inv=a->inverse_mass+b->inverse_mass;
    double den=w2_effective(a,b,ra,rb,c.normal),rhs,j=0.0;
    if (inv<=0.0 || a->trigger || b->trigger) return true;
    rhs=w2_normal_rhs(a,b,ra,rb,c.normal,cfg);
    if (c.two)
    {
        w2_vec qa=w2_sub(c.second,w2_v(a->position)),qb=w2_sub(c.second,w2_v(b->position));
        double k22=w2_effective(a,b,qa,qb,c.normal);
        double k12=inv+w2_cross(ra,c.normal)*w2_cross(qa,c.normal)*a->inverse_inertia+
            w2_cross(rb,c.normal)*w2_cross(qb,c.normal)*b->inverse_inertia;
        double rhs2=w2_normal_rhs(a,b,qa,qb,c.normal,cfg);
        double det=den*k22-k12*k12,j2=0.0;
        bool solved=false;
        /* Small two-variable complementarity solve. Test the both-active,
         * first-only, second-only, and neither-active constraint sets. */
        if (det>1e-10*den*k22)
        {
            j=(rhs*k22-rhs2*k12)/det; j2=(rhs2*den-rhs*k12)/det;
            solved=j>=0.0 && j2>=0.0;
            if (!solved)
            {
                j=fmax(0.0,rhs/den); j2=0.0;
                solved=k12*j>=rhs2-1e-9;
            }
            if (!solved)
            {
                j=0.0; j2=fmax(0.0,rhs2/k22);
                solved=k12*j2>=rhs-1e-9;
            }
            if (!solved && rhs<=0.0 && rhs2<=0.0) { j=j2=0.0; solved=true; }
        }
        if (solved)
        {
            if (!w2_apply_pair_impulse(a,b,ra,rb,c.normal,j) ||
                !w2_apply_pair_impulse(a,b,qa,qb,c.normal,j2) ||
                !w2_friction(a,b,ra,rb,tangent,j) ||
                !w2_friction(a,b,qa,qb,tangent,j2)) return false;
        }
        else
        {
            /* Redundant constraints (e.g. both rotations locked) collapse
             * to a single midpoint; no double-counted normal impulse. */
            ra=w2_mul(w2_add(ra,qa),0.5); rb=w2_mul(w2_add(rb,qb),0.5);
            den=w2_effective(a,b,ra,rb,c.normal);
            rhs=w2_normal_rhs(a,b,ra,rb,c.normal,cfg);
            j=fmax(0.0,rhs/den);
            if (!w2_apply_pair_impulse(a,b,ra,rb,c.normal,j) ||
                !w2_friction(a,b,ra,rb,tangent,j)) return false;
        }
    }
    else
    {
        j=fmax(0.0,rhs/den);
        if (!w2_apply_pair_impulse(a,b,ra,rb,c.normal,j) ||
            !w2_friction(a,b,ra,rb,tangent,j)) return false;
    }
    if (c.gap < -W2_SKIN)
    {
        double correction=(-c.gap-W2_SKIN)*0.8/inv;
        if (!w2_shift(a,w2_mul(c.normal,-correction*a->inverse_mass),0) ||
            !w2_shift(b,w2_mul(c.normal,correction*b->inverse_mass),0)) return false;
    }
    return true;
}
static w2_vec w2_anchor_delta(const henka_world2d_body* a,const henka_world2d_body* b,
    const henka_world2d_joint* j,w2_vec* ra,w2_vec* rb)
{
    *ra=w2_rotate(w2_v(j->first_anchor),a->angle);
    *rb=w2_rotate(w2_v(j->second_anchor),b->angle);
    return w2_sub(w2_add(w2_v(b->position),*rb),w2_add(w2_v(a->position),*ra));
}
/* Equality/limit constraint on an anchor separation projection. For an
 * axis attached to A, its rotating Jacobian adds the anchor delta to A's
 * effective lever arm. */
static bool w2_joint_linear(henka_world2d_body* a,henka_world2d_body* b,
    const henka_world2d_joint* j,w2_vec n,bool attached,double lower,double upper,bool radial)
{
    w2_vec ra,rb,delta=w2_anchor_delta(a,b,j,&ra,&rb);
    double value,error,den,v,lambda;
    if (radial) { value=w2_length(delta); n=w2_unit(delta); }
    else value=w2_dot(delta,n);
    if (attached) ra=w2_add(ra,delta);
    error=value-fmax(lower,fmin(upper,value));
    den=w2_effective(a,b,ra,rb,n);
    if (den<=0.0) return false;
    v=w2_dot(w2_sub(w2_point_velocity(b,rb),w2_point_velocity(a,ra)),n);
    if (lower==upper || (value<=lower+W2_SKIN && v<0) || (value>=upper-W2_SKIN && v>0))
    {
        lambda=-v/den;
        if (!w2_apply_pair_impulse(a,b,ra,rb,n,lambda)) return false;
    }
    if (fabs(error)>W2_SKIN)
    {
        lambda=-error*0.8/den;
        if (!w2_shift(a,w2_mul(n,-lambda*a->inverse_mass),-lambda*w2_cross(ra,n)*a->inverse_inertia) ||
            !w2_shift(b,w2_mul(n,lambda*b->inverse_mass),lambda*w2_cross(rb,n)*b->inverse_inertia))
            return false;
    }
    return true;
}
static bool w2_angular_impulse(henka_world2d_body* a,henka_world2d_body* b,double lambda)
{
    double va=a->angular_velocity-lambda*a->inverse_inertia;
    double vb=b->angular_velocity+lambda*b->inverse_inertia;
    if (!w2_number(va) || !w2_number(vb)) return false;
    if (fabs(lambda)>1e-12) { if (a->inverse_inertia) w2_awaken(a); if (b->inverse_inertia) w2_awaken(b); }
    a->angular_velocity=(float)va; b->angular_velocity=(float)vb;
    return true;
}
static double w2_joint_angle(const henka_world2d_body* a,const henka_world2d_body* b,
    const henka_world2d_joint* j)
{
    return remainder((double)b->angle-a->angle-j->reference_angle,2.0*W2_PI);
}
static bool w2_joint_angular(henka_world2d_body* a,henka_world2d_body* b,
    const henka_world2d_joint* j,double lower,double upper)
{
    double value=w2_joint_angle(a,b,j),error=value-fmax(lower,fmin(upper,value));
    double den=a->inverse_inertia+b->inverse_inertia;
    double v=(double)b->angular_velocity-a->angular_velocity;
    if (den<=0.0) return fabs(error)<=W2_SKIN;
    if (lower==upper || (value<=lower+W2_SKIN && v<0) || (value>=upper-W2_SKIN && v>0))
        if (!w2_angular_impulse(a,b,-v/den)) return false;
    if (fabs(error)>W2_SKIN)
    {
        double lambda=-error*0.8/den;
        if (!w2_shift(a,(w2_vec){0,0},-lambda*a->inverse_inertia) ||
            !w2_shift(b,(w2_vec){0,0},lambda*b->inverse_inertia)) return false;
    }
    return true;
}
static bool w2_solve_joint(henka_world2d* w,const henka_world2d_joint* j)
{
    henka_world2d_body* a=&w->bodies[w2_find(w,j->first_id)];
    henka_world2d_body* b=&w->bodies[w2_find(w,j->second_id)];
    if (j->kind==HENKA_WORLD2D_DISTANCE)
        return w2_joint_linear(a,b,j,(w2_vec){1,0},false,j->min_distance,j->max_distance,true);
    if (j->kind==HENKA_WORLD2D_PRISMATIC)
    {
        w2_vec n=w2_rotate(w2_v(j->local_axis),a->angle);
        if (!w2_joint_linear(a,b,j,w2_perp(n),true,0,0,false)) return false;
        n=w2_rotate(w2_v(j->local_axis),a->angle);
        return w2_joint_linear(a,b,j,n,true,j->min_distance,j->max_distance,false) &&
            w2_joint_angular(a,b,j,0,0);
    }
    if (!w2_joint_linear(a,b,j,(w2_vec){1,0},false,0,0,false) ||
        !w2_joint_linear(a,b,j,(w2_vec){0,1},false,0,0,false)) return false;
    if (j->kind==HENKA_WORLD2D_WELD) return w2_joint_angular(a,b,j,0,0);
    if (j->angle_limit) return w2_joint_angular(a,b,j,j->min_angle,j->max_angle);
    return true;
}
static bool w2_joint_motor(henka_world2d* w,const henka_world2d_joint* j,double dt)
{
    henka_world2d_body* a=&w->bodies[w2_find(w,j->first_id)];
    henka_world2d_body* b=&w->bodies[w2_find(w,j->second_id)];
    double den=a->inverse_inertia+b->inverse_inertia,limit,lambda;
    if (j->kind!=HENKA_WORLD2D_REVOLUTE || j->max_motor_torque==0.0f || den<=0.0) return true;
    limit=j->max_motor_torque*dt;
    lambda=((double)j->motor_speed-b->angular_velocity+a->angular_velocity)/den;
    return w2_angular_impulse(a,b,fmax(-limit,fmin(limit,lambda)));
}
static bool w2_joint_converged(const henka_world2d* w,const henka_world2d_joint* j)
{
    const henka_world2d_body* a=&w->bodies[w2_find(w,j->first_id)];
    const henka_world2d_body* b=&w->bodies[w2_find(w,j->second_id)];
    w2_vec ra,rb,delta=w2_anchor_delta(a,b,j,&ra,&rb);
    double value;
    if (j->kind==HENKA_WORLD2D_DISTANCE)
    {
        value=w2_length(delta); return value>=j->min_distance-0.005 && value<=j->max_distance+0.005;
    }
    if (j->kind==HENKA_WORLD2D_PRISMATIC)
    {
        w2_vec n=w2_rotate(w2_v(j->local_axis),a->angle);
        value=w2_dot(delta,n);
        if (fabs(w2_dot(delta,w2_perp(n)))>0.005 || value<j->min_distance-0.005 ||
            value>j->max_distance+0.005) return false;
    }
    else if (w2_length(delta)>0.005) return false;
    value=w2_joint_angle(a,b,j);
    if (j->kind==HENKA_WORLD2D_WELD || j->kind==HENKA_WORLD2D_PRISMATIC) return fabs(value)<=0.005;
    return !j->angle_limit || (value>=j->min_angle-0.005 && value<=j->max_angle+0.005);
}

typedef bool w2_seen[HENKA_WORLD2D_MAX_BODIES][HENKA_WORLD2D_MAX_BODIES];
/* Cache budget is independent of the full contact/event budget. The
 * workspace exists only for the first constraint invocation of a tick.
 * Each seeded impulse is applied once and subsequent iterations solve
 * accumulated deltas (including negative deltas when a contact separates). */
#if HENKA_WORLD2D_MAX_WARM_CONTACTS > 65535U
#error Warm workspace slot indices must fit uint16_t
#endif
typedef struct w2_warm_workspace {
    const henka_world2d* previous;
    uint16_t slots[HENKA_WORLD2D_MAX_BODIES][HENKA_WORLD2D_MAX_BODIES];
    uint32_t last_pass[HENKA_WORLD2D_MAX_WARM_CONTACTS];
} w2_warm_workspace;
static bool w2_warm_geometry(const henka_world2d_body* a,const henka_world2d_body* b,
    w2_contact hit,henka_world2d_warm_contact* record)
{
    henka_world2d_warm_contact r={0};
    if (a->trigger || b->trigger || a->asleep || b->asleep || a->kinematic || b->kinematic ||
        a->one_way || b->one_way ||
        a->restitution!=0.0f || b->restitution!=0.0f ||
        a->inverse_mass+b->inverse_mass<=0.0f) return false;
    r.first_id=a->id; r.second_id=b->id; r.normal=w2_float(hit.normal);
    r.first_inverse_mass=a->inverse_mass; r.second_inverse_mass=b->inverse_mass;
    r.first_inverse_inertia=a->inverse_inertia; r.second_inverse_inertia=b->inverse_inertia;
    r.first_friction=a->friction; r.second_friction=b->friction;
    r.point_count=hit.two ? 2U : 1U;
    for (size_t i=0U;i<r.point_count;++i)
    {
        w2_vec p=i ? hit.second : hit.point;
        w2_vec x=w2_rotate(w2_sub(p,w2_v(a->position)),-a->angle);
        w2_vec y=w2_rotate(w2_sub(p,w2_v(b->position)),-b->angle);
        if (!w2_valid_vec(x) || !w2_valid_vec(y)) return false;
        r.first_local[i]=w2_float(x); r.second_local[i]=w2_float(y);
    }
    *record=r; return true;
}
static bool w2_warm_match(const henka_world2d_warm_contact* a,const henka_world2d_warm_contact* b)
{
    if (w2_warm_compare(a,b)!=0 || a->point_count!=b->point_count ||
        a->first_inverse_mass!=b->first_inverse_mass || a->second_inverse_mass!=b->second_inverse_mass ||
        a->first_inverse_inertia!=b->first_inverse_inertia || a->second_inverse_inertia!=b->second_inverse_inertia ||
        a->first_friction!=b->first_friction || a->second_friction!=b->second_friction ||
        w2_dot(w2_v(a->normal),w2_v(b->normal))<0.999999) return false;
    for (size_t i=0U;i<a->point_count;++i)
        if (w2_length(w2_sub(w2_v(a->first_local[i]),w2_v(b->first_local[i])))>0.001 ||
            w2_length(w2_sub(w2_v(a->second_local[i]),w2_v(b->second_local[i])))>0.001) return false;
    return true;
}
static const henka_world2d_warm_contact* w2_warm_lookup(const henka_world2d* w,
    const henka_world2d_warm_contact* key)
{
    size_t lo=0U,hi=w->warm_count;
    while (lo<hi)
    {
        size_t mid=lo+(hi-lo)/2U;
        if (w2_warm_compare(&w->warm_contacts[mid],key)<0) lo=mid+1U;
        else hi=mid;
    }
    return lo<w->warm_count && w2_warm_match(&w->warm_contacts[lo],key) ? &w->warm_contacts[lo] : NULL;
}
static bool w2_warm_low_speed(const henka_world2d_body* a,const henka_world2d_body* b,w2_contact hit)
{
    for (size_t i=0U;i<(hit.two ? 2U : 1U);++i)
    {
        w2_vec p=i ? hit.second : hit.point;
        w2_vec ra=w2_sub(p,w2_v(a->position)),rb=w2_sub(p,w2_v(b->position));
        if (w2_length(w2_sub(w2_point_velocity(b,rb),w2_point_velocity(a,ra)))>2.0) return false;
    }
    return true;
}
static void w2_warm_seed(henka_world2d_body* a,henka_world2d_body* b,w2_contact hit,
    henka_world2d_warm_contact* record,const henka_world2d_warm_contact* old)
{
    henka_world2d_body x=*a,y=*b;
    float normal[2]={0},tangent_impulse[2]={0};
    w2_vec tangent=w2_perp(hit.normal);
    double mu=sqrt((double)a->friction*b->friction);
    for (size_t i=0U;i<record->point_count;++i)
    {
        w2_vec p=i ? hit.second : hit.point;
        w2_vec ra=w2_sub(p,w2_v(a->position)),rb=w2_sub(p,w2_v(b->position));
        double den=w2_effective(a,b,ra,rb,hit.normal),bound;
        if (den<=0.0) return;
        /* Limit stale warm kicks; the projected solve can remove any
         * excess. A failed preflight leaves both original bodies intact. */
        normal[i]=(float)fmin(old->normal_impulse[i],1.0/den);
        bound=mu*normal[i];
        tangent_impulse[i]=(float)fmax(-bound,fmin(bound,old->tangent_impulse[i]));
        if (!w2_apply_pair_impulse(&x,&y,ra,rb,hit.normal,normal[i]) ||
            !w2_apply_pair_impulse(&x,&y,ra,rb,tangent,tangent_impulse[i])) return;
    }
    *a=x; *b=y;
    for (size_t i=0U;i<record->point_count;++i)
    { record->normal_impulse[i]=normal[i]; record->tangent_impulse[i]=tangent_impulse[i]; }
}
static bool w2_warm_set_normal(henka_world2d_body* a,henka_world2d_body* b,
    w2_vec ra,w2_vec rb,w2_vec n,float* impulse,double next)
{
    float value;
    if (!isfinite(next) || next<0.0 || next>100000000.0) return false;
    value=(float)next;
    if (!w2_apply_pair_impulse(a,b,ra,rb,n,(double)value-*impulse)) return false;
    *impulse=value; return true;
}
static bool w2_solve_accumulated(henka_world2d_body* a,henka_world2d_body* b,w2_contact hit,
    henka_world2d_warm_contact* cache)
{
    w2_vec ra[2]={{0,0},{0,0}},rb[2]={{0,0},{0,0}},n=hit.normal,t=w2_perp(n);
    double den[2]={0,0},rhs[2]={0,0},inv=a->inverse_mass+b->inverse_mass;
    double mu=sqrt((double)a->friction*b->friction);
    bool block=false;
    for (size_t i=0U;i<cache->point_count;++i)
    {
        w2_vec p=i ? hit.second : hit.point;
        ra[i]=w2_sub(p,w2_v(a->position)); rb[i]=w2_sub(p,w2_v(b->position));
        den[i]=w2_effective(a,b,ra[i],rb[i],n);
        if (den[i]<=0.0) return false;
        rhs[i]=-w2_dot(w2_sub(w2_point_velocity(b,rb[i]),w2_point_velocity(a,ra[i])),n);
    }
    if (cache->point_count==2U)
    {
        double k12=inv+w2_cross(ra[0],n)*w2_cross(ra[1],n)*a->inverse_inertia+
            w2_cross(rb[0],n)*w2_cross(rb[1],n)*b->inverse_inertia;
        double det=den[0]*den[1]-k12*k12;
        if (det>1e-10*den[0]*den[1])
        {
            double x=rhs[0]+den[0]*cache->normal_impulse[0]+k12*cache->normal_impulse[1];
            double y=rhs[1]+k12*cache->normal_impulse[0]+den[1]*cache->normal_impulse[1];
            double p=(x*den[1]-y*k12)/det,q=(y*den[0]-x*k12)/det;
            block=p>=0.0 && q>=0.0;
            if (!block)
            {
                p=fmax(0.0,x/den[0]); q=0.0; block=k12*p>=y-1e-9;
            }
            if (!block)
            {
                p=0.0; q=fmax(0.0,y/den[1]); block=k12*q>=x-1e-9;
            }
            if (!block && x<=0.0 && y<=0.0) { p=q=0.0; block=true; }
            if (block && (!w2_warm_set_normal(a,b,ra[0],rb[0],n,&cache->normal_impulse[0],p) ||
                !w2_warm_set_normal(a,b,ra[1],rb[1],n,&cache->normal_impulse[1],q))) return false;
        }
    }
    if (!block)
        for (size_t i=0U;i<cache->point_count;++i)
        {
            double vn=w2_dot(w2_sub(w2_point_velocity(b,rb[i]),w2_point_velocity(a,ra[i])),n);
            double next=fmax(0.0,(double)cache->normal_impulse[i]-vn/den[i]);
            if (!w2_warm_set_normal(a,b,ra[i],rb[i],n,&cache->normal_impulse[i],next)) return false;
        }
    for (size_t i=0U;i<cache->point_count;++i)
    {
        double k=w2_effective(a,b,ra[i],rb[i],t);
        double bound=mu*cache->normal_impulse[i];
        double vt=w2_dot(w2_sub(w2_point_velocity(b,rb[i]),w2_point_velocity(a,ra[i])),t);
        float next=(float)fmax(-bound,fmin(bound,k>0.0 ? (double)cache->tangent_impulse[i]-vt/k : 0.0));
        if (!w2_apply_pair_impulse(a,b,ra[i],rb[i],t,(double)next-cache->tangent_impulse[i])) return false;
        cache->tangent_impulse[i]=next;
    }
    if (hit.gap < -W2_SKIN)
    {
        double correction=(-hit.gap-W2_SKIN)*0.8/inv;
        if (!w2_shift(a,w2_mul(n,-correction*a->inverse_mass),0) ||
            !w2_shift(b,w2_mul(n,correction*b->inverse_mass),0)) return false;
    }
    return true;
}
static bool w2_solve_cached_contact(henka_world2d* w,size_t i,size_t j,w2_contact hit,
    const henka_world2d_config* c,w2_warm_workspace* ws,uint32_t pass)
{
    henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
    henka_world2d_warm_contact geometry,*record;
    size_t index;
    bool same;
    if (!ws || !w2_warm_geometry(a,b,hit,&geometry))
        return w2_solve_contact(a,b,hit,c);
    if (!ws->slots[i][j])
    {
        const henka_world2d_warm_contact* old=NULL;
        if (!w2_warm_low_speed(a,b,hit) || w->warm_count>=HENKA_WORLD2D_MAX_WARM_CONTACTS)
            return w2_solve_contact(a,b,hit,c);
        index=w->warm_count++;
        ws->slots[i][j]=(uint16_t)(index+1U);
        record=&w->warm_contacts[index]; *record=geometry;
        if (pass==0U && ws->previous && ws->previous->warm_enabled && ws->previous->warm_dt==w->warm_dt)
            old=w2_warm_lookup(ws->previous,&geometry);
        if (old) w2_warm_seed(a,b,hit,record,old);
    }
    else
    {
        index=(size_t)ws->slots[i][j]-1U;
        record=&w->warm_contacts[index];
        same=ws->last_pass[index]==pass && w2_warm_match(record,&geometry);
        if (!same)
        {
            *record=geometry;
            if (!w2_warm_low_speed(a,b,hit))
            { ws->last_pass[index]=0U; return w2_solve_contact(a,b,hit,c); }
        }
    }
    ws->last_pass[index]=pass+1U;
    return w2_solve_accumulated(a,b,hit,record);
}
static void w2_warm_finalize(henka_world2d* w,const w2_warm_workspace* ws,uint32_t iterations)
{
    size_t count=0U;
    for (size_t i=0U;i<w->warm_count;++i)
    {
        henka_world2d_warm_contact r=w->warm_contacts[i],geometry;
        size_t a=w2_find(w,r.first_id),b=w2_find(w,r.second_id);
        w2_contact hit;
        if (ws->last_pass[i]!=iterations || a==SIZE_MAX || b==SIZE_MAX ||
            !w2_selected(&w->bodies[a],&w->bodies[b])) continue;
        hit=w2_measure(&w->bodies[a],&w->bodies[b],0.0);
        if (hit.gap>W2_SKIN || !w2_warm_geometry(&w->bodies[a],&w->bodies[b],hit,&geometry) ||
            !w2_warm_match(&r,&geometry)) continue;
        if (r.normal_impulse[0]==0.0f && r.normal_impulse[1]==0.0f) continue;
        /* Match against the final committed geometry, retain the impulses
         * from the first constraint phase, and restore sorted pair order. */
        for (size_t k=0U;k<r.point_count;++k)
        {
            geometry.normal_impulse[k]=r.normal_impulse[k];
            geometry.tangent_impulse[k]=r.tangent_impulse[k];
        }
        {
            size_t j=count++;
            while (j>0U && w2_warm_compare(&w->warm_contacts[j-1U],&geometry)>0)
            { w->warm_contacts[j]=w->warm_contacts[j-1U]; --j; }
            w->warm_contacts[j]=geometry;
        }
    }
    w->warm_count=count;
}

static bool w2_constraints(henka_world2d* w,const henka_world2d_config* c,w2_seen seen,
    w2_seen allowed,w2_warm_workspace* ws)
{
    for (uint32_t pass=0U;pass<c->iterations;++pass)
    {
        w2_pair_set pairs;
        for (size_t i=0U;i<w->joint_count;++i)
            if (!w2_solve_joint(w,&w->joints[i])) return false;
        /* Corrections can introduce contacts: rebuild each constraint pass. */
        w2_build_pairs(w,0,&pairs);
        for (size_t i=0U;i<w->body_count;++i)
            for (size_t k=i+1U;k<w->body_count;++k)
            {
                henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[k];
                w2_contact contact;
                if (!w2_pair_present(&pairs,i,k) || !w2_candidate(a,b,0)) continue;
                if (w2_oneway_pair(a,b))
                {
                    if (!allowed[i][k]) continue;
                    if (!w2_oneway_measure(a,b,0,&contact))
                    {
                        if (contact.gap < -W2_SKIN) allowed[i][k]=false;
                        continue;
                    }
                }
                else contact=w2_measure(a,b,0);
                if (contact.gap>W2_SKIN) continue;
                seen[i][k]=true;
                if (!w2_solve_cached_contact(w,i,k,contact,c,ws,pass)) return false;
            }
    }
    return true;
}
static bool w2_move(henka_world2d* w,double t)
{
    for (size_t i=0U;i<w->body_count;++i)
    {
        henka_world2d_body* b=&w->bodies[i];
        if (b->kinematic)
        {
            const w2_vec position=w2_add(w2_v(b->position),w2_mul(w2_v(b->velocity),t));
            const double rotation=b->angular_velocity*t;
            if (!w2_valid_vec(position) || !w2_number(rotation)) return false;
            b->position=w2_float(position);b->angle=w2_angle(b->angle+rotation);
            continue;
        }
        if (b->inverse_mass==0.0f || b->asleep) continue;
        if (!w2_shift(b,w2_mul(w2_v(b->velocity),t),b->angular_velocity*t)) return false;
    }
    return true;
}
static henka_result w2_substep(henka_world2d* w,const henka_world2d_config* c,double dt,w2_seen seen,
    w2_seen allowed,w2_warm_workspace* ws)
{
    double remaining=dt;
    /* Motor torque budget is spent once per substep, never per solver
     * iteration or CCD impact, so changing iteration count cannot amplify it. */
    for (size_t i=0U;i<w->joint_count;++i)
        if (!w2_joint_motor(w,&w->joints[i],dt)) return HENKA_ERROR_NUMERIC_RANGE;
    for (size_t i=0U;i<w->body_count;++i)
    {
        henka_world2d_body* b=&w->bodies[i];
        w2_vec v,acceleration;
        double omega;
        if (!b->inverse_mass || b->asleep) continue;
        acceleration=w2_add(w2_mul(w2_v(c->gravity),b->gravity_scale),w2_mul(w2_v(b->force),b->inverse_mass));
        v=w2_add(w2_v(b->velocity),w2_mul(acceleration,dt));
        omega=b->angular_velocity+(double)b->torque*b->inverse_inertia*dt;
        if (!w2_valid_vec(v) || !w2_number(omega)) return HENKA_ERROR_NUMERIC_RANGE;
        b->velocity=w2_float(v); b->angular_velocity=(float)omega;
    }
    if (!w2_constraints(w,c,seen,allowed,ws)) return HENKA_ERROR_NUMERIC_RANGE;
    for (uint32_t iteration=0U;remaining>1e-10;++iteration)
    {
        double travel=remaining;
        bool impact=false;
        w2_pair_set pairs;
        if (iteration==W2_MAX_IMPACTS) return HENKA_ERROR_LIMIT;
        /* Automatically subdivide large angular travel, within the same
         * bounded impact budget. The next iteration recomputes all casts. */
        for (size_t i=0U;i<w->body_count;++i)
        {
            double omega=fabs(w->bodies[i].angular_velocity);
            if (omega*travel>0.25) { travel=0.25/omega; impact=true; }
        }
        /* A longer sweep remains a conservative superset if subsequent
         * casts shorten travel. Rebuild after every movement/impulse. */
        w2_build_pairs(w,travel,&pairs);
        for (size_t i=0U;i<w->body_count;++i)
            for (size_t j=i+1U;j<w->body_count;++j)
            {
                const henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
                bool hit; double t=0.0; henka_result r;
                if (!w2_pair_present(&pairs,i,j) || a->trigger || b->trigger ||
                    a->inverse_mass+b->inverse_mass==0.0f || !w2_candidate(a,b,travel)) continue;
                {
                    w2_contact initial={0};
                    const bool one_way=w2_oneway_pair(a,b);
                    if (one_way && !allowed[i][j]) continue;
                    const bool inside=one_way?w2_oneway_measure(a,b,0,&initial):true;
                    if (!one_way) initial=w2_measure(a,b,0);
                    if (inside && initial.gap<=W2_SKIN)
                    {
                        /* Existing contacts are iteratively constrained.
                         * Bound inward/rotational support travel by a
                         * fraction of the thinner inscribed radius to
                         * avoid a full-body crossing between passes. */
                        double rate=fmax(0.0,-w2_dot(w2_sub(w2_v(b->velocity),
                            w2_v(a->velocity)),initial.normal))+
                            fabs(a->angular_velocity)*w2_radius(&a->shape)+
                            fabs(b->angular_velocity)*w2_radius(&b->shape);
                        double bound=0.25*fmin(w2_inner_radius(&a->shape),w2_inner_radius(&b->shape));
                        if (rate*travel>bound) { travel=bound/rate; impact=true; }
                        continue;
                    }
                }
                if (w2_oneway_pair(a,b))
                {
                    bool crossed;
                    r=w2_oneway_cast(a,b,travel,&crossed,&hit,&t);
                }
                else r=w2_cast(a,b,travel,&hit,&t);
                if (r!=HENKA_SUCCESS) return r;
                if (hit && t<=travel) { travel=t; impact=true; }
            }
        for (size_t i=0U;i<w->body_count;++i)
            for (size_t j=i+1U;j<w->body_count;++j)
            {
                const henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
                bool hit; double t=0.0; henka_result r;
                if (seen[i][j] || !w2_pair_present(&pairs,i,j) ||
                    (!a->trigger && !b->trigger && a->inverse_mass+b->inverse_mass>0.0f)) continue;
                r=w2_cast(a,b,travel,&hit,&t);
                if (r!=HENKA_SUCCESS) return r;
                if (hit) seen[i][j]=true;
            }
        if (travel<=1e-12 && impact) return HENKA_ERROR_LIMIT;
        /* Commit pass-through decisions only for the actual CCD segment,
         * after all other pairs have had a chance to shorten it. */
        for (size_t i=0U;i<w->body_count;++i)
            for (size_t j=i+1U;j<w->body_count;++j)
            {
                const henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
                if (!allowed[i][j] || !w2_oneway_pair(a,b)) continue;
                if (!w2_candidate(a,b,travel))
                {
                    /* A disjoint swept bound cannot contact this face, but a
                       descent below it must still invalidate later capture. */
                    w2_contact end;
                    (void)w2_oneway_measure(a,b,travel,&end);
                    if (end.gap<-W2_SKIN) allowed[i][j]=false;
                    continue;
                }
                bool crossed,hit;double time=0.0;
                henka_result r=w2_oneway_cast(a,b,travel,&crossed,&hit,&time);
                if (r!=HENKA_SUCCESS) return r;
                if (crossed && !hit) allowed[i][j]=false;
            }
        if (!w2_move(w,travel)) return HENKA_ERROR_NUMERIC_RANGE;
        remaining-=travel;
        if (!w2_constraints(w,c,seen,allowed,NULL)) return HENKA_ERROR_NUMERIC_RANGE;
        if (!impact) break;
    }
    /* The solver never publishes a badly unconverged state. */
    for (size_t i=0U;i<w->body_count;++i)
        for (size_t j=i+1U;j<w->body_count;++j)
        {
            const henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
            if (w2_selected(a,b) && !a->trigger && !b->trigger &&
                a->inverse_mass+b->inverse_mass>0.0f && w2_candidate(a,b,0))
            {
                w2_contact hit;
                if (w2_oneway_pair(a,b))
                {
                    if (!allowed[i][j] || !w2_oneway_measure(a,b,0,&hit)) continue;
                }
                else hit=w2_measure(a,b,0);
                if (hit.gap < -W2_PENETRATION) return HENKA_ERROR_LIMIT;
            }
        }
    for (size_t i=0U;i<w->joint_count;++i)
        if (!w2_joint_converged(w,&w->joints[i])) return HENKA_ERROR_LIMIT;
    return HENKA_SUCCESS;
}
typedef struct w2_islands {
    size_t parent[HENKA_WORLD2D_MAX_BODIES];
    bool supported[HENKA_WORLD2D_MAX_BODIES];
    bool awake[HENKA_WORLD2D_MAX_BODIES];
    bool quiet[HENKA_WORLD2D_MAX_BODIES];
} w2_islands;
static size_t w2_root(w2_islands* set,size_t i)
{
    while (set->parent[i]!=i) { set->parent[i]=set->parent[set->parent[i]]; i=set->parent[i]; }
    return i;
}
static void w2_union(w2_islands* set,size_t a,size_t b)
{
    a=w2_root(set,a); b=w2_root(set,b);
    if (a<b) set->parent[b]=a; else set->parent[a]=b;
}
static void w2_build_islands(const henka_world2d* w,const henka_world2d_config* c,w2_islands* set)
{
    bool anchor[HENKA_WORLD2D_MAX_BODIES]={false},driven[HENKA_WORLD2D_MAX_BODIES]={false};
    w2_pair_set pairs;
    w2_build_pairs(w,0,&pairs);
    *set=(w2_islands){0};
    for (size_t i=0U;i<w->body_count;++i) { set->parent[i]=i; set->quiet[i]=true; }
    for (size_t i=0U;i<w->body_count;++i)
        for (size_t j=i+1U;j<w->body_count;++j)
        {
            const henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
            w2_contact hit;
            if (a->trigger || b->trigger || !w2_pair_present(&pairs,i,j) || !w2_candidate(a,b,0)) continue;
            if (w2_oneway_pair(a,b))
            {
                if (!w2_oneway_measure(a,b,0,&hit) || hit.gap < -W2_PENETRATION) continue;
            }
            else hit=w2_measure(a,b,0);
            if (hit.gap>W2_SKIN*2.0) continue;
            if (a->inverse_mass>0.0f && w2_kinematic_moving(b)) driven[i]=true;
            if (b->inverse_mass>0.0f && w2_kinematic_moving(a)) driven[j]=true;
            if (a->inverse_mass>0.0f && b->inverse_mass>0.0f) w2_union(set,i,j);
            else if (a->inverse_mass>0.0f && w2_dot(hit.normal,w2_v(c->gravity))>1e-8) anchor[i]=true;
            else if (b->inverse_mass>0.0f && w2_dot(hit.normal,w2_v(c->gravity))<-1e-8) anchor[j]=true;
        }
    for (size_t j=0U;j<w->joint_count;++j)
    {
        const henka_world2d_joint* joint=&w->joints[j];
        size_t a=w2_find(w,joint->first_id),b=w2_find(w,joint->second_id);
        const henka_world2d_body* x=&w->bodies[a],*y=&w->bodies[b];
        if (x->inverse_mass>0.0f && w2_kinematic_moving(y)) driven[a]=true;
        if (y->inverse_mass>0.0f && w2_kinematic_moving(x)) driven[b]=true;
        if (x->inverse_mass>0.0f && y->inverse_mass>0.0f) w2_union(set,a,b);
        else
        {
            w2_vec p=w2_add(w2_v(x->position),w2_rotate(w2_v(joint->first_anchor),x->angle));
            w2_vec q=w2_add(w2_v(y->position),w2_rotate(w2_v(joint->second_anchor),y->angle));
            double d=w2_length(w2_sub(q,p)),along=w2_dot(w2_unit(w2_sub(q,p)),w2_v(c->gravity));
            if (joint->kind==HENKA_WORLD2D_REVOLUTE || joint->kind==HENKA_WORLD2D_WELD)
            {
                anchor[x->inverse_mass>0.0f ? a : b]=true;
                continue;
            }
            if (joint->kind==HENKA_WORLD2D_PRISMATIC)
            {
                w2_vec axis=w2_rotate(w2_v(joint->local_axis),x->angle);
                d=w2_dot(w2_sub(q,p),axis); along=w2_dot(axis,w2_v(c->gravity));
                if (fabs(along)<=1e-8) { anchor[x->inverse_mass>0.0f ? a : b]=true; continue; }
            }
            if (x->inverse_mass>0.0f)
            {
                if (joint->min_distance==joint->max_distance ||
                    (d>=joint->max_distance-W2_SKIN && along<0.0) ||
                    (d<=joint->min_distance+W2_SKIN && along>0.0)) anchor[a]=true;
            }
            else if (joint->min_distance==joint->max_distance ||
                (d>=joint->max_distance-W2_SKIN && along>0.0) ||
                (d<=joint->min_distance+W2_SKIN && along<0.0)) anchor[b]=true;
        }
    }
    for (size_t i=0U;i<w->body_count;++i)
    {
        const henka_world2d_body* b=&w->bodies[i];
        size_t root;
        if (!b->inverse_mass) continue;
        root=w2_root(set,i);
        if (anchor[i]) set->supported[root]=true;
        if (!b->asleep || driven[i]) set->awake[root]=true;
        if (driven[i]) set->quiet[root]=false;
        if (w2_length(w2_v(b->velocity))>c->sleep_linear ||
            fabs(b->angular_velocity)>c->sleep_angular) set->quiet[root]=false;
    }
    for (size_t j=0U;j<w->joint_count;++j)
    {
        const henka_world2d_joint* joint=&w->joints[j];
        if (joint->kind==HENKA_WORLD2D_REVOLUTE && joint->max_motor_torque>0.0f)
        {
            size_t a=w2_find(w,joint->first_id),b=w2_find(w,joint->second_id);
            if (w->bodies[a].inverse_mass>0.0f) { size_t root=w2_root(set,a); set->quiet[root]=false; set->awake[root]=true; }
            if (w->bodies[b].inverse_mass>0.0f) { size_t root=w2_root(set,b); set->quiet[root]=false; set->awake[root]=true; }
        }
    }
}
static void w2_wake_islands(henka_world2d* w,const henka_world2d_config* c)
{
    w2_islands set;
    bool needs_support[HENKA_WORLD2D_MAX_BODIES]={false};
    w2_build_islands(w,c,&set);
    for (size_t i=0U;i<w->body_count;++i)
        if (w->bodies[i].inverse_mass>0.0f && w->bodies[i].gravity_scale>0.0f &&
            (c->gravity.x!=0.0f || c->gravity.y!=0.0f)) needs_support[w2_root(&set,i)]=true;
    for (size_t i=0U;i<w->body_count;++i)
    {
        size_t root=w2_root(&set,i);
        if (!c->sleep_ticks || set.awake[root] || (needs_support[root] && !set.supported[root]))
            w2_awaken(&w->bodies[i]);
    }
}
static void w2_sleep_islands(henka_world2d* w,const henka_world2d_config* c)
{
    w2_islands set;
    bool needs_support[HENKA_WORLD2D_MAX_BODIES]={false};
    bool ready[HENKA_WORLD2D_MAX_BODIES];
    w2_build_islands(w,c,&set);
    for (size_t i=0U;i<w->body_count;++i)
    {
        ready[i]=true;
        if (w->bodies[i].inverse_mass>0.0f && w->bodies[i].gravity_scale>0.0f &&
            (c->gravity.x!=0.0f || c->gravity.y!=0.0f)) needs_support[w2_root(&set,i)]=true;
    }
    for (size_t i=0U;i<w->body_count;++i)
    {
        henka_world2d_body* b=&w->bodies[i];
        size_t root=w2_root(&set,i);
        if (!b->inverse_mass) continue;
        if (!c->sleep_ticks || !set.quiet[root] || (needs_support[root] && !set.supported[root]))
        { b->quiet_ticks=0U; b->asleep=false; ready[root]=false; continue; }
        if (b->quiet_ticks<c->sleep_ticks) ++b->quiet_ticks;
        if (b->quiet_ticks<c->sleep_ticks) ready[root]=false;
    }
    for (size_t i=0U;i<w->body_count;++i)
    {
        henka_world2d_body* b=&w->bodies[i];
        if (!b->inverse_mass) continue;
        b->asleep=ready[w2_root(&set,i)];
        if (b->asleep) { b->velocity=(henka_vec2){0,0}; b->angular_velocity=0; }
    }
}
static void w2_events(henka_world2d* next,const henka_world2d* previous,w2_seen seen)
{
    size_t old=0U,now=0U;
    next->contact_count=next->event_count=0U;
    for (size_t i=0U;i<next->body_count;++i)
        for (size_t j=i+1U;j<next->body_count;++j)
            if (seen[i][j]) next->contacts[next->contact_count++]=(henka_world2d_contact){
                next->bodies[i].id,next->bodies[j].id,next->bodies[i].trigger||next->bodies[j].trigger};
    while (old<previous->contact_count || now<next->contact_count)
    {
        int order=old==previous->contact_count ? 1 : now==next->contact_count ? -1 :
            w2_compare(previous->contacts[old],next->contacts[now]);
        if (order<0) next->events[next->event_count++]=(henka_world2d_event){previous->contacts[old++],HENKA_WORLD2D_END};
        else if (order>0) next->events[next->event_count++]=(henka_world2d_event){next->contacts[now++],HENKA_WORLD2D_BEGIN};
        else
        {
            if (previous->contacts[old].trigger!=next->contacts[now].trigger)
            {
                next->events[next->event_count++]=(henka_world2d_event){previous->contacts[old],HENKA_WORLD2D_END};
                next->events[next->event_count++]=(henka_world2d_event){next->contacts[now],HENKA_WORLD2D_BEGIN};
            }
            else next->events[next->event_count++]=(henka_world2d_event){next->contacts[now],HENKA_WORLD2D_STAY};
            ++old; ++now;
        }
    }
}
static henka_result w2_simulate(henka_world2d* next,const henka_world2d* previous,const henka_world2d_config* c,bool reuse_warm)
{
    w2_seen seen={{false}},allowed={{false}};
    w2_warm_workspace workspace={0};
    if (!w2_valid(next,c)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (next->tick==UINT64_MAX) return HENKA_ERROR_LIMIT;
    for (size_t i=0U;i<next->body_count;++i)
    {
        henka_world2d_body* b=&next->bodies[i];
        if (b->force.x!=0.0f || b->force.y!=0.0f || b->torque!=0.0f) w2_awaken(b);
    }
    /* Eligibility is captured once from the committed tick-start pose.
     * A body rising through a platform cannot be captured halfway up. */
    for (size_t i=0U;i<next->body_count;++i)
        for (size_t j=i+1U;j<next->body_count;++j)
        {
            const henka_world2d_body* a=&next->bodies[i],*b=&next->bodies[j];
            if (!w2_selected(a,b) || !w2_oneway_pair(a,b)) continue;
            w2_contact hit;
            (void)w2_oneway_measure(a,b,0,&hit);
            allowed[i][j]=hit.gap>=-W2_PENETRATION;
        }
    w2_wake_islands(next,c);
    workspace.previous=reuse_warm ? previous : NULL;
    next->warm_count=0U;
    next->warm_dt=next->warm_enabled ? (float)((double)c->dt/c->substeps) : 0.0f;
    for (uint32_t sub=0U;sub<c->substeps;++sub)
    {
        henka_result r=w2_substep(next,c,(double)c->dt/c->substeps,seen,allowed,
            next->warm_enabled && sub==0U ? &workspace : NULL);
        if (r!=HENKA_SUCCESS) return r;
    }
    w2_sleep_islands(next,c);
    if (next->warm_enabled) w2_warm_finalize(next,&workspace,c->iterations);
    if (!w2_warm_valid(next)) return HENKA_ERROR_NUMERIC_RANGE;
    for (size_t i=0U;i<next->body_count;++i)
    {
        if (!w2_body_valid(&next->bodies[i])) return HENKA_ERROR_NUMERIC_RANGE;
        next->bodies[i].force=(henka_vec2){0,0}; next->bodies[i].torque=0;
    }
    w2_events(next,previous,seen);
    ++next->tick;
    return HENKA_SUCCESS;
}
henka_result henka_world2d_step(henka_world2d* world,henka_world2d* scratch,const henka_world2d_config* c)
{
    henka_result r;
    if (world==NULL || scratch==NULL || world==scratch || henka_world2d_validate(world,c)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    *scratch=*world;
    r=w2_simulate(scratch,world,c,true);
    if (r==HENKA_SUCCESS) *world=*scratch;
    return r;
}
static henka_result w2_read_scene_pose(henka_scene* scene,henka_entity entity,
    henka_transform* transform,henka_scene2d_transform* pose)
{
    henka_entity parent;
    if (henka_scene_get_entity_parent(scene,entity,&parent)!=HENKA_SUCCESS ||
        henka_scene_get_entity_local_transform(scene,entity,transform)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (parent!=HENKA_INVALID_ENTITY || henka_scene_is_entity_transform_locked(scene,entity))
        return HENKA_ERROR_INVALID_STATE;
    if (henka_scene2d_transform_decode(transform,pose)!=HENKA_SUCCESS ||
        pose->scale.x!=1.0f || pose->scale.y!=1.0f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    return HENKA_SUCCESS;
}
static bool w2_sync_pose(henka_world2d_body* b,const henka_scene2d_transform* pose)
{
    bool changed=b->position.x!=pose->position.x || b->position.y!=pose->position.y ||
        fabs(remainder((double)b->angle-pose->rotation_radians,2.0*W2_PI))>1e-6;
    if (changed) { b->quiet_ticks=0U; b->asleep=false; }
    b->position=pose->position; b->angle=pose->rotation_radians;
    return changed;
}
static henka_result w2_step_scene_owned(henka_scene* scene,const void* owner,const henka_entity* entities,
    size_t count,henka_world2d* world,henka_world2d* scratch,const henka_world2d_config* c)
{
    henka_scene_entity_transform_update updates[HENKA_WORLD2D_MAX_BODIES];
    henka_scene2d_transform poses[HENKA_WORLD2D_MAX_BODIES];
    henka_result r;
    bool changed=false;
    if (scene==NULL || henka_scene_is_destroyed(scene) || world==NULL || scratch==NULL ||
        world==scratch || henka_world2d_validate(world,c)!=HENKA_SUCCESS || count!=world->body_count || (count && entities==NULL))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (scene->linked_physics_ref_count || scene->linked_physics2d_owner!=owner)
        return HENKA_ERROR_INVALID_STATE;
    *scratch=*world;
    for (size_t i=0U;i<count;++i)
    {
        henka_transform t;
        r=w2_read_scene_pose(scene,entities[i],&t,&poses[i]);
        if (r!=HENKA_SUCCESS) return r;
        for (size_t k=0U;k<i;++k) if (entities[k]==entities[i]) return HENKA_ERROR_INVALID_ARGUMENT;
        if (w2_sync_pose(&scratch->bodies[i],&poses[i])) changed=true;
        updates[i].scene=scene; updates[i].entity=entities[i]; updates[i].transform=t;
    }
    r=w2_simulate(scratch,world,c,!changed);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0U;i<count;++i)
    {
        if (scratch->bodies[i].inverse_mass==0.0f && !scratch->bodies[i].kinematic) continue;
        poses[i].position=scratch->bodies[i].position;
        poses[i].rotation_radians=scratch->bodies[i].angle;
        r=henka_scene2d_transform_encode(&poses[i],&updates[i].transform);
        if (r!=HENKA_SUCCESS) return r;
    }
    r=henka_scene_apply_entity_transform_updates(updates,count);
    if (r!=HENKA_SUCCESS) return r;
    *world=*scratch; return HENKA_SUCCESS;
}

henka_result henka_world2d_step_scene(henka_scene* scene,const henka_entity* entities,
    size_t count,henka_world2d* world,henka_world2d* scratch,const henka_world2d_config* c)
{
    return w2_step_scene_owned(scene,NULL,entities,count,world,scratch,c);
}
struct henka_world2d_scene_link {
    henka_scene* scene;
    size_t count;
    henka_entity entities[HENKA_WORLD2D_MAX_BODIES];
    uint64_t body_ids[HENKA_WORLD2D_MAX_BODIES];
};
henka_result henka_world2d_scene_link_create(henka_scene* scene,
    const henka_entity* entities,size_t count,const henka_world2d* world,
    henka_world2d_scene_link** out_link)
{
    henka_world2d_scene_link* link;
    henka_result result;
    if (out_link==NULL || *out_link!=NULL || scene==NULL || henka_scene_is_destroyed(scene) ||
        world==NULL || count!=world->body_count || count>HENKA_WORLD2D_MAX_BODIES ||
        (count && entities==NULL)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (scene->linked_physics_ref_count || scene->linked_physics2d_owner)
        return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<count;++i)
    {
        henka_transform transform;
        henka_scene2d_transform pose;
        henka_entity parent;
        if (!w2_body_valid(&world->bodies[i]) || (i && world->bodies[i-1U].id>=world->bodies[i].id) ||
            henka_scene_get_entity_parent(scene,entities[i],&parent)!=HENKA_SUCCESS ||
            henka_scene_get_entity_local_transform(scene,entities[i],&transform)!=HENKA_SUCCESS ||
            henka_scene2d_transform_decode(&transform,&pose)!=HENKA_SUCCESS ||
            pose.scale.x!=1.0f || pose.scale.y!=1.0f) return HENKA_ERROR_INVALID_ARGUMENT;
        if (parent!=HENKA_INVALID_ENTITY || henka_scene_is_entity_transform_locked(scene,entities[i]))
            return HENKA_ERROR_INVALID_STATE;
        for (size_t k=0U;k<i;++k) if (entities[k]==entities[i]) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    link=henka_malloc(sizeof(*link));
    if (link==NULL) return HENKA_ERROR_OUT_OF_MEMORY;
    link->scene=scene; link->count=count;
    for (size_t i=0U;i<count;++i)
    { link->entities[i]=entities[i]; link->body_ids[i]=world->bodies[i].id; }
    result=henka_scene_acquire_physics2d_link(scene,link);
    if (result!=HENKA_SUCCESS) { henka_free(link); return result; }
    *out_link=link; return HENKA_SUCCESS;
}
bool henka_world2d_scene_is_linked(const henka_scene* scene)
{
    return scene!=NULL && !henka_scene_is_destroyed(scene) &&
        scene->linked_physics2d_owner!=NULL;
}
void henka_world2d_scene_link_destroy(henka_world2d_scene_link* link)
{
    if (link==NULL) return;
    henka_scene_release_physics2d_link(link->scene,link);
    henka_free(link);
}
henka_result henka_world2d_scene_link_step(henka_world2d_scene_link* link,
    henka_world2d* world,henka_world2d* scratch,const henka_world2d_config* config)
{
    if (link==NULL || world==NULL || world->body_count!=link->count)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_scene_is_destroyed(link->scene)) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<link->count;++i)
        if (world->bodies[i].id!=link->body_ids[i]) return HENKA_ERROR_INVALID_STATE;
    return w2_step_scene_owned(link->scene,link,link->entities,link->count,world,scratch,config);
}


static henka_result w2_link_check(const henka_world2d_scene_link* link,const henka_world2d* w)
{
    if (!link || !w || w->body_count!=link->count) return HENKA_ERROR_INVALID_ARGUMENT;
    if (henka_scene_is_destroyed(link->scene) || link->scene->linked_physics2d_owner!=link ||
        link->scene->linked_physics_ref_count) return HENKA_ERROR_INVALID_STATE;
    for (size_t i=0U;i<link->count;++i)
        if (w->bodies[i].id!=link->body_ids[i]) return HENKA_ERROR_INVALID_STATE;
    return HENKA_SUCCESS;
}
henka_result henka_world2d_scene_link_snapshot(const henka_world2d_scene_link* link,
    const henka_world2d* world,const henka_world2d_config* config,henka_world2d* snapshot)
{
    henka_scene2d_transform poses[HENKA_WORLD2D_MAX_BODIES];
    bool changed=false;
    henka_result r;
    if (!snapshot || snapshot==world || henka_world2d_validate(world,config)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    r=w2_link_check(link,world);
    if (r!=HENKA_SUCCESS) return r;
    /* Validate every pose and the world-range constraints before writing. */
    for (size_t i=0U;i<link->count;++i)
    {
        henka_transform transform;
        henka_world2d_body body=world->bodies[i];
        r=w2_read_scene_pose(link->scene,link->entities[i],&transform,&poses[i]);
        if (r!=HENKA_SUCCESS) return r;
        if (w2_sync_pose(&body,&poses[i])) changed=true;
        if (!w2_body_valid(&body)) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    *snapshot=*world;
    for (size_t i=0U;i<link->count;++i) (void)w2_sync_pose(&snapshot->bodies[i],&poses[i]);
    if (changed)
    {
        snapshot->warm_count=0U; snapshot->warm_dt=0.0f;
        memset(snapshot->warm_contacts,0,sizeof(snapshot->warm_contacts));
    }
    return HENKA_SUCCESS;
}
henka_result henka_world2d_scene_link_restore(henka_world2d_scene_link* link,
    henka_world2d* world,henka_world2d_config* config,
    const henka_world2d* candidate,const henka_world2d_config* candidate_config)
{
    henka_scene_entity_transform_update updates[HENKA_WORLD2D_MAX_BODIES];
    henka_result r;
    if (!world || !config || world==candidate || config==candidate_config ||
        henka_world2d_validate(candidate,candidate_config)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    r=w2_link_check(link,world);
    if (r!=HENKA_SUCCESS) return r;
    r=w2_link_check(link,candidate);
    if (r!=HENKA_SUCCESS) return r;
    for (size_t i=0U;i<link->count;++i)
    {
        henka_transform transform;
        henka_scene2d_transform pose;
        r=w2_read_scene_pose(link->scene,link->entities[i],&transform,&pose);
        if (r!=HENKA_SUCCESS) return r;
        pose.position=candidate->bodies[i].position;
        pose.rotation_radians=candidate->bodies[i].angle;
        updates[i].scene=link->scene; updates[i].entity=link->entities[i];
        r=henka_scene2d_transform_encode(&pose,&updates[i].transform);
        if (r!=HENKA_SUCCESS) return r;
    }
    r=henka_scene_apply_entity_transform_updates(updates,link->count);
    if (r!=HENKA_SUCCESS) return r;
    *world=*candidate; *config=*candidate_config;
    return HENKA_SUCCESS;
}

/* Read-only geometric editor/gameplay queries use the same transformed
 * shape representation as collision solving, without contact filtering. */
static bool w2_query_world_valid(const henka_world2d* w)
{
    if (!w || w->body_count>HENKA_WORLD2D_MAX_BODIES) return false;
    for (size_t i=0U;i<w->body_count;++i)
        if (!w2_pose_valid(&w->bodies[i]) || !w->bodies[i].id || !w->bodies[i].layer ||
            (i && w->bodies[i-1U].id>=w->bodies[i].id)) return false;
    return true;
}
static bool w2_contains(const w2_shape* s,w2_vec p)
{
    if (!s->count)
    {
        w2_vec d=w2_sub(p,s->center);
        return w2_dot(d,d)<=s->radius*s->radius;
    }
    for (size_t i=0U;i<s->count;++i)
    {
        w2_vec a=s->vertices[i],b=s->vertices[(i+1U)%s->count];
        if (w2_cross(w2_sub(b,a),w2_sub(p,a))<0.0) return false;
    }
    return true;
}
henka_result henka_world2d_pick(const henka_world2d* w,henka_vec2 point,
    uint32_t mask,bool triggers,uint64_t* ids,size_t capacity,size_t* required)
{
    uint64_t found[HENKA_WORLD2D_MAX_BODIES];
    size_t n=0U;
    if (!required || (!ids && capacity) || !w2_query_world_valid(w) ||
        !w2_valid_vec(w2_v(point))) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<w->body_count;++i)
    {
        const henka_world2d_body* b=&w->bodies[i];
        w2_shape shape;
        if (!(b->layer&mask) || (!triggers && b->trigger)) continue;
        shape=w2_at(b,0);
        if (w2_contains(&shape,w2_v(point))) found[n++]=b->id;
    }
    *required=n;
    if (!ids) return HENKA_SUCCESS;
    if (capacity<n) return HENKA_ERROR_LIMIT;
    if (n) memcpy(ids,found,n*sizeof(found[0]));
    return HENKA_SUCCESS;
}
static bool w2_ray_shape(const w2_shape* s,w2_vec origin,w2_vec delta,double* fraction,
    w2_vec* normal,bool* inside)
{
    double enter=0.0,leave=1.0;
    *inside=w2_contains(s,origin);
    if (*inside) { *fraction=0.0; *normal=(w2_vec){0,0}; return true; }
    if (!s->count)
    {
        w2_vec d=w2_sub(origin,s->center);
        double a=w2_dot(delta,delta),b=w2_dot(d,delta),c=w2_dot(d,d)-s->radius*s->radius;
        double disc=b*b-a*c;
        if (b>=0.0 || disc<0.0) return false;
        enter=c/(-b+sqrt(disc));
        if (enter<0.0 || enter>1.0) return false;
        *fraction=enter; *normal=w2_unit(w2_add(d,w2_mul(delta,enter))); return true;
    }
    for (size_t i=0U;i<s->count;++i)
    {
        w2_vec a=s->vertices[i],b=s->vertices[(i+1U)%s->count];
        w2_vec n=w2_unit(w2_mul(w2_perp(w2_sub(b,a)),-1.0));
        double distance=w2_dot(w2_sub(origin,a),n),speed=w2_dot(delta,n),t;
        if (fabs(speed)<=1e-12)
        { if (distance>0.0) return false; continue; }
        t=-distance/speed;
        if (speed<0.0)
        {
            if (t>enter) { enter=t; *normal=n; }
        }
        else leave=fmin(leave,t);
        if (enter>leave) return false;
    }
    if (enter<0.0 || enter>1.0) return false;
    *fraction=enter; return true;
}
henka_result henka_world2d_raycast(const henka_world2d* w,henka_vec2 origin,
    henka_vec2 displacement,uint32_t mask,bool triggers,
    henka_world2d_ray_hit* hits,size_t capacity,size_t* required)
{
    henka_world2d_ray_hit found[HENKA_WORLD2D_MAX_BODIES];
    size_t count=0U;
    if (!required || (!hits && capacity) || !w2_query_world_valid(w) ||
        !w2_valid_vec(w2_v(origin)) || !w2_valid_vec(w2_v(displacement)) ||
        w2_length(w2_v(displacement))<=1e-12) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<w->body_count;++i)
    {
        const henka_world2d_body* b=&w->bodies[i];
        w2_shape shape; w2_vec normal={0,0};
        henka_world2d_ray_hit hit={0};
        size_t j;
        if (!(b->layer&mask) || (!triggers && b->trigger)) continue;
        shape=w2_at(b,0.0);
        if (!w2_ray_shape(&shape,w2_v(origin),w2_v(displacement),&hit.fraction,&normal,&hit.initial_overlap))
            continue;
        hit.id=b->id; hit.trigger=b->trigger; hit.normal=w2_float(normal);
        hit.point=w2_float(w2_add(w2_v(origin),w2_mul(w2_v(displacement),hit.fraction)));
        j=count++;
        while (j>0U && (found[j-1U].fraction>hit.fraction ||
            (found[j-1U].fraction==hit.fraction && found[j-1U].id>hit.id)))
        { found[j]=found[j-1U]; --j; }
        found[j]=hit;
    }
    *required=count;
    if (!hits) return HENKA_SUCCESS;
    if (capacity<count) return HENKA_ERROR_LIMIT;
    if (count) memcpy(hits,found,count*sizeof(found[0]));
    return HENKA_SUCCESS;
}

static void w2_debug_emit(henka_world2d_debug_line* lines,size_t* count,w2_vec a,w2_vec b,
    uint64_t first,uint64_t second,henka_world2d_debug_kind kind)
{
    if (w2_length(w2_sub(b,a))<=1e-7) return;
    if (lines) lines[*count]=(henka_world2d_debug_line){w2_float(a),w2_float(b),first,second,kind};
    ++*count;
}
static size_t w2_debug_pass(const henka_world2d* w,const henka_world2d_debug_config* d,
    henka_world2d_debug_line* lines)
{
    size_t count=0U;
    for (size_t i=0U;i<w->body_count;++i)
    {
        const henka_world2d_body* b=&w->bodies[i];
        if (d->flags&HENKA_WORLD2D_DEBUG_SHAPES)
        {
            w2_shape s=w2_at(b,0);
            henka_world2d_debug_kind kind=b->trigger ? HENKA_WORLD2D_DEBUG_TRIGGER :
                b->kinematic ? HENKA_WORLD2D_DEBUG_KINEMATIC :
                b->inverse_mass==0.0f ? HENKA_WORLD2D_DEBUG_STATIC :
                b->asleep ? HENKA_WORLD2D_DEBUG_SLEEPING : HENKA_WORLD2D_DEBUG_DYNAMIC;
            if (b->one_way)
                w2_debug_emit(lines,&count,s.vertices[2],s.vertices[3],b->id,0,HENKA_WORLD2D_DEBUG_ONE_WAY);
            else if (s.count)
                for (size_t k=0U;k<s.count;++k)
                    w2_debug_emit(lines,&count,s.vertices[k],s.vertices[(k+1U)%s.count],b->id,0,kind);
            else
                for (uint32_t k=0U;k<d->circle_segments;++k)
                {
                    double a=2.0*W2_PI*k/d->circle_segments;
                    double z=2.0*W2_PI*((k+1U)%d->circle_segments)/d->circle_segments;
                    w2_vec p=w2_add(s.center,(w2_vec){s.radius*cos(a),s.radius*sin(a)});
                    w2_vec q=w2_add(s.center,(w2_vec){s.radius*cos(z),s.radius*sin(z)});
                    w2_debug_emit(lines,&count,p,q,b->id,0,kind);
                }
        }
        if (d->flags&HENKA_WORLD2D_DEBUG_VELOCITIES)
            w2_debug_emit(lines,&count,w2_v(b->position),
                w2_add(w2_v(b->position),w2_mul(w2_v(b->velocity),d->velocity_seconds)),
                b->id,0,HENKA_WORLD2D_DEBUG_VELOCITY);
    }
    if (d->flags&HENKA_WORLD2D_DEBUG_JOINTS)
        for (size_t i=0U;i<w->joint_count;++i)
        {
            const henka_world2d_joint* j=&w->joints[i];
            const henka_world2d_body* a=&w->bodies[w2_find(w,j->first_id)],*b=&w->bodies[w2_find(w,j->second_id)];
            w2_vec p=w2_add(w2_v(a->position),w2_rotate(w2_v(j->first_anchor),a->angle));
            w2_vec q=w2_add(w2_v(b->position),w2_rotate(w2_v(j->second_anchor),b->angle));
            w2_debug_emit(lines,&count,p,q,a->id,b->id,HENKA_WORLD2D_DEBUG_JOINT);
        }
    if (d->flags&HENKA_WORLD2D_DEBUG_CONTACTS)
    {
        w2_pair_set pairs;
        w2_build_pairs(w,0,&pairs);
        for (size_t i=0U;i<w->body_count;++i)
            for (size_t j=i+1U;j<w->body_count;++j)
            {
                const henka_world2d_body* a=&w->bodies[i],*b=&w->bodies[j];
                w2_contact hit;
                if (!w2_pair_present(&pairs,i,j)) continue;
                if (w2_oneway_pair(a,b))
                {
                    if (!w2_oneway_measure(a,b,0,&hit) || hit.gap < -W2_PENETRATION) continue;
                }
                else hit=w2_measure(a,b,0);
                if (hit.gap>W2_SKIN) continue;
                w2_debug_emit(lines,&count,hit.point,w2_add(hit.point,w2_mul(hit.normal,d->normal_length)),
                    a->id,b->id,HENKA_WORLD2D_DEBUG_CONTACT);
                if (hit.two)
                    w2_debug_emit(lines,&count,hit.second,w2_add(hit.second,w2_mul(hit.normal,d->normal_length)),
                        a->id,b->id,HENKA_WORLD2D_DEBUG_CONTACT);
            }
    }
    return count;
}
henka_result henka_world2d_debug_collect(const henka_world2d* w,const henka_world2d_config* c,
    const henka_world2d_debug_config* d,henka_world2d_debug_line* lines,size_t capacity,size_t* required)
{
    size_t n;
    if (!required || (!lines && capacity) || !d || (d->flags&~HENKA_WORLD2D_DEBUG_ALL) ||
        d->circle_segments<8U || d->circle_segments>64U ||
        !isfinite(d->velocity_seconds) || d->velocity_seconds<0.0f || d->velocity_seconds>0.1f ||
        !isfinite(d->normal_length) || d->normal_length<=0.0f || d->normal_length>1000.0f ||
        henka_world2d_validate(w,c)!=HENKA_SUCCESS) return HENKA_ERROR_INVALID_ARGUMENT;
    n=w2_debug_pass(w,d,NULL);
    *required=n;
    if (!lines) return HENKA_SUCCESS;
    if (capacity<n) return HENKA_ERROR_LIMIT;
    (void)w2_debug_pass(w,d,lines);
    return HENKA_SUCCESS;
}
