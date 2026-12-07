#include <henka/physics2d.h>
#include <float.h>
#include <math.h>

#define LIMIT 100000.0
static bool valid_number(double x) { return isfinite(x) && fabs(x) <= LIMIT; }
static bool valid_point(henka_vec2 p) { return valid_number(p.x) && valid_number(p.y); }
static bool valid_half(henka_vec2 p) { return valid_point(p) && p.x >= 0.001f && p.y >= 0.001f; }
static bool valid_boxes(const henka_physics2d_box* b, size_t count)
{
    if (count > HENKA_PHYSICS2D_MAX_OBSTACLES || (count && b == NULL)) return false;
    for (size_t i = 0; i < count; ++i)
        if (!valid_point(b[i].center) || !valid_half(b[i].half) || b[i].id == 0 || b[i].layer == 0) return false;
    return true;
}
static bool selected(const henka_physics2d_box* b, uint32_t mask) { return (b->layer & mask) != 0; }
static bool penetrates(const henka_physics2d_box* b, henka_vec2 p, henka_vec2 h)
{
    return fabs((double)p.x-b->center.x) < (double)h.x+b->half.x &&
        fabs((double)p.y-b->center.y) < (double)h.y+b->half.y;
}
static bool slab(double p, double d, double lo, double hi, double* enter, double* leave)
{
    if (d == 0.0) { *enter = -DBL_MAX; *leave = DBL_MAX; return p > lo && p < hi; }
    *enter = (lo-p)/d; *leave = (hi-p)/d;
    if (*enter > *leave) { double t = *enter; *enter = *leave; *leave = t; }
    return true;
}
static bool sweep(const henka_physics2d_box* b, henka_vec2 p, henka_vec2 h, double dx, double dy,
    bool drop, double* time, int* axis, int* normal, double* boundary)
{
    double lo_x = (double)b->center.x-b->half.x-h.x, hi_x = (double)b->center.x+b->half.x+h.x;
    double lo_y = (double)b->center.y-b->half.y-h.y, hi_y = (double)b->center.y+b->half.y+h.y;
    double ex, ey, lx, ly, t;
    if (b->one_way)
    {
        if (drop || dy >= 0.0 || p.y < hi_y) return false;
        t = (hi_y-p.y)/dy;
        if (t < 0.0 || t > 1.0 || p.x+dx*t <= lo_x || p.x+dx*t >= hi_x) return false;
        *time=t; *axis=1; *normal=1; *boundary=hi_y; return true;
    }
    if (!slab(p.x,dx,lo_x,hi_x,&ex,&lx) || !slab(p.y,dy,lo_y,hi_y,&ey,&ly)) return false;
    t=fmax(ex,ey);
    if (t < 0.0 || t > 1.0 || t >= fmin(lx,ly)) return false;
    *time=t; *axis=ey >= ex ? 1 : 0;
    *normal=(*axis == 1 ? dy : dx) > 0.0 ? -1 : 1;
    *boundary=*axis == 1 ? (*normal > 0 ? hi_y : lo_y) : (*normal > 0 ? hi_x : lo_x);
    return true;
}
/* Round outward only when the float conversion would enter the obstacle. */
static float safe_boundary(double b, int normal)
{
    float p=(float)b;
    if ((normal > 0 && p < b) || (normal < 0 && p > b)) p=nextafterf(p,normal > 0 ? INFINITY : -INFINITY);
    return p;
}
henka_result henka_physics2d_move_box(const henka_physics2d_box* boxes, size_t count,
    henka_vec2 p, henka_vec2 half, henka_vec2 displacement, uint32_t mask, bool drop,
    henka_physics2d_motion* out)
{
    henka_physics2d_motion m={0}; double dx=displacement.x,dy=displacement.y;
    if (out == NULL || !valid_boxes(boxes,count) || !valid_point(p) || !valid_half(half) || !valid_point(displacement))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
        if (selected(&boxes[i],mask) && !boxes[i].trigger && !boxes[i].one_way && penetrates(&boxes[i],p,half))
            return HENKA_ERROR_INVALID_STATE;
    for (int pass=0;pass<3 && (dx!=0.0 || dy!=0.0);++pass)
    {
        bool found=false; double best=1.0,boundary=0.0; int axis=0,normal=0; uint64_t id=0;
        for (size_t i=0;i<count;++i)
        {
            double t,b; int a,n;
            if (!selected(&boxes[i],mask) || boxes[i].trigger || !sweep(&boxes[i],p,half,dx,dy,drop,&t,&a,&n,&b)) continue;
            if (!found || t<best || (t==best && (a>axis || (a==axis && boxes[i].id<id))))
            { found=true; best=t; axis=a; normal=n; boundary=b; id=boxes[i].id; }
        }
        if (!valid_number(p.x+dx*best) || !valid_number(p.y+dy*best)) return HENKA_ERROR_NUMERIC_RANGE;
        p.x=(float)(p.x+dx*best); p.y=(float)(p.y+dy*best);
        if (!found) { dx=0.0; dy=0.0; break; }
        dx*=1.0-best; dy*=1.0-best;
        if (axis==0) { p.x=safe_boundary(boundary,normal); dx=0.0; m.blocked_x=true; }
        else { p.y=safe_boundary(boundary,normal); dy=0.0; m.blocked_y=true; m.ceiling=normal<0; }
    }
    if (!valid_point(p)) return HENKA_ERROR_NUMERIC_RANGE;
    for (size_t i=0;i<count;++i)
    {
        const henka_physics2d_box* b=&boxes[i];
        double top=(double)b->center.y+b->half.y+half.y;
        if (!selected(b,mask) || b->trigger || (b->one_way && drop)) continue;
        if (!b->one_way && penetrates(b,p,half)) return HENKA_ERROR_NUMERIC_RANGE;
        if (p.y>=top && p.y<=safe_boundary(top,1) && fabs((double)p.x-b->center.x)<(double)b->half.x+half.x &&
            (!m.grounded || b->id<m.ground_id)) { m.grounded=true; m.ground_id=b->id; }
    }
    m.position=p; m.remaining=(henka_vec2){(float)dx,(float)dy}; *out=m; return HENKA_SUCCESS;
}
static bool overlap(const henka_physics2d_box* b, henka_vec2 p, henka_vec2 h, double radius)
{
    double x=fmax(0.0,fabs((double)p.x-b->center.x)-b->half.x);
    double y=fmax(0.0,fabs((double)p.y-b->center.y)-b->half.y);
    return radius>0.0 ? x*x+y*y<=radius*radius : x<=h.x && y<=h.y;
}
static henka_result query(const henka_physics2d_box* boxes,size_t count,henka_vec2 p,henka_vec2 h,double radius,
    uint32_t mask,uint64_t* ids,size_t cap,size_t* out)
{
    size_t n=0;
    if (!valid_boxes(boxes,count) || !valid_point(p) || out==NULL || (ids==NULL && cap!=0)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i) if (selected(&boxes[i],mask) && overlap(&boxes[i],p,h,radius)) ++n;
    *out=n;
    if (ids==NULL) return HENKA_SUCCESS;
    if (cap<n) return HENKA_ERROR_LIMIT;
    n=0; for (size_t i=0;i<count;++i) if (selected(&boxes[i],mask) && overlap(&boxes[i],p,h,radius)) ids[n++]=boxes[i].id;
    return HENKA_SUCCESS;
}
henka_result henka_physics2d_overlap_circle(const henka_physics2d_box* boxes,size_t count,henka_vec2 p,float radius,
    uint32_t mask,uint64_t* ids,size_t cap,size_t* out)
{
    if (!valid_number(radius) || radius<=0.0f) return HENKA_ERROR_INVALID_ARGUMENT;
    return query(boxes,count,p,(henka_vec2){0,0},radius,mask,ids,cap,out);
}
henka_result henka_physics2d_overlap_box(const henka_physics2d_box* boxes,size_t count,henka_vec2 p,henka_vec2 half,
    uint32_t mask,uint64_t* ids,size_t cap,size_t* out)
{
    if (!valid_half(half)) return HENKA_ERROR_INVALID_ARGUMENT;
    return query(boxes,count,p,half,0.0,mask,ids,cap,out);
}
static float approach(float x,double target,double amount)
{ return (float)(x+fmax(-amount,fmin(amount,target-x))); }
static bool config_valid(const henka_controller2d_config* c)
{
    return c!=NULL && (c->mode==HENKA_CONTROLLER2D_PLATFORMER || c->mode==HENKA_CONTROLLER2D_TOP_DOWN) && valid_half(c->half) &&
        valid_number(c->speed) && c->speed>=0 && valid_number(c->acceleration) && c->acceleration>0 &&
        valid_number(c->gravity) && c->gravity>=0 && valid_number(c->jump_speed) && c->jump_speed>=0 &&
        valid_number(c->terminal_speed) && c->terminal_speed>0 && c->coyote_ticks<=120 && c->buffer_ticks<=120;
}
henka_result henka_controller2d_step(const henka_controller2d_config* c,const henka_physics2d_box* boxes,size_t count,
    henka_controller2d_input input,float dt,henka_vec2* p,henka_controller2d_state* state,henka_physics2d_motion* out)
{
    henka_controller2d_state next; henka_physics2d_motion m; henka_result result; double x,y,len;
    if (!config_valid(c) || p==NULL || state==NULL || out==NULL || !valid_point(*p) || !valid_point(state->velocity) ||
        state->coyote_left>120 || state->buffer_left>120 || !valid_point(input.direction) ||
        fabsf(input.direction.x)>1 || fabsf(input.direction.y)>1 || !isfinite(dt) || dt<=0 || dt>0.1f)
        return HENKA_ERROR_INVALID_ARGUMENT;
    next=*state; x=input.direction.x; y=input.direction.y;
    if (x!=0) next.facing_left=x<0;
    if (c->mode==HENKA_CONTROLLER2D_TOP_DOWN)
    {
        len=hypot(x,y); if (len>1) { x/=len; y/=len; }
        next.velocity.x=approach(next.velocity.x,x*c->speed,(double)c->acceleration*dt);
        next.velocity.y=approach(next.velocity.y,y*c->speed,(double)c->acceleration*dt);
        next.coyote_left=next.buffer_left=0;
    }
    else
    {
        next.velocity.x=approach(next.velocity.x,x*c->speed,(double)c->acceleration*dt);
        if (next.grounded) next.coyote_left=c->coyote_ticks;
        if (input.jump_pressed) next.buffer_left=c->buffer_ticks;
        if (!input.drop_through && (input.jump_pressed || next.buffer_left>0) && (next.grounded || next.coyote_left>0))
        { next.velocity.y=c->jump_speed; next.grounded=false; next.coyote_left=next.buffer_left=0; }
        else
        {
            if (next.coyote_left>0) --next.coyote_left;
            if (next.buffer_left>0) --next.buffer_left;
        }
        next.velocity.y=(float)fmax(-c->terminal_speed,(double)next.velocity.y-c->gravity*dt);
    }
    result=henka_physics2d_move_box(boxes,count,*p,c->half,(henka_vec2){next.velocity.x*dt,next.velocity.y*dt},c->mask,input.drop_through,&m);
    if (result!=HENKA_SUCCESS) return result;
    if (m.blocked_x) next.velocity.x=0;
    if (m.blocked_y) next.velocity.y=0;
    next.grounded=c->mode==HENKA_CONTROLLER2D_PLATFORMER && m.grounded;
    *p=m.position; *state=next; *out=m; return HENKA_SUCCESS;
}
