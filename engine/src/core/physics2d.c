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
static henka_result move_box(const henka_physics2d_box* boxes,size_t count,
    henka_vec2 p,henka_vec2 half,henka_vec2 displacement,uint32_t mask,bool drop,
    bool slide,henka_physics2d_motion* out)
{
    henka_physics2d_motion m={0}; double dx=displacement.x,dy=displacement.y;
    if (out == NULL || !valid_boxes(boxes,count) || !valid_point(p) || !valid_half(half) || !valid_point(displacement))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<count;++i)
        if (selected(&boxes[i],mask) && !boxes[i].trigger && !boxes[i].one_way && penetrates(&boxes[i],p,half))
            return HENKA_ERROR_INVALID_STATE;
    m.path[m.path_count++]=p;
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
        if (!found) { m.path[m.path_count++]=p; dx=0.0; dy=0.0; break; }
        dx*=1.0-best; dy*=1.0-best;
        if (axis==0) { p.x=safe_boundary(boundary,normal); dx=0.0; m.blocked_x=true; }
        else { p.y=safe_boundary(boundary,normal); dy=0.0; m.blocked_y=true; m.ceiling=normal<0; }
        m.path[m.path_count++]=p;
        if (!slide) break;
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
henka_result henka_physics2d_move_box(const henka_physics2d_box* boxes,size_t count,
    henka_vec2 p,henka_vec2 half,henka_vec2 displacement,uint32_t mask,bool drop,
    henka_physics2d_motion* out)
{
    return move_box(boxes,count,p,half,displacement,mask,drop,true,out);
}
henka_result henka_physics2d_move_box_linear(const henka_physics2d_box* boxes,size_t count,
    henka_vec2 p,henka_vec2 half,henka_vec2 displacement,uint32_t mask,bool drop,
    henka_physics2d_motion* out)
{
    return move_box(boxes,count,p,half,displacement,mask,drop,false,out);
}

static bool shorten_motion(henka_physics2d_linear_motion* m,double fraction,int axis)
{
    const henka_vec2 previous=m->target;
    const double x=m->start.x+((double)m->target.x-m->start.x)*fraction;
    const double y=m->start.y+((double)m->target.y-m->start.y)*fraction;
    m->target=(henka_vec2){(float)x,(float)y};
    /* Ensure rounding never keeps a moving endpoint unchanged or rounds
     * an endpoint past the shortened segment. */
    if (previous.x!=m->start.x && m->target.x==previous.x)
        m->target.x=nextafterf(previous.x,m->start.x);
    if (previous.y!=m->start.y && m->target.y==previous.y)
        m->target.y=nextafterf(previous.y,m->start.y);
    if (m->target.x==previous.x && m->target.y==previous.y) return false;
    if (axis==0) m->blocked_x=true;else m->blocked_y=true;
    return true;
}

henka_result henka_physics2d_resolve_linear_motions(henka_physics2d_linear_motion* motions,size_t count)
{
    if (count>HENKA_PHYSICS2D_MAX_LINEAR_MOTIONS || (count && !motions))
        return HENKA_ERROR_INVALID_ARGUMENT;
    henka_physics2d_linear_motion work[HENKA_PHYSICS2D_MAX_LINEAR_MOTIONS];
    size_t order[HENKA_PHYSICS2D_MAX_LINEAR_MOTIONS];
    for (size_t i=0;i<count;++i)
    {
        const henka_physics2d_linear_motion* m=&motions[i];
        if (!m->id || !m->layer || !valid_point(m->start) || !valid_point(m->target) ||
            !valid_half(m->half)) return HENKA_ERROR_INVALID_ARGUMENT;
        work[i]=*m;
        size_t at=i;
        while (at && motions[order[at-1U]].id>m->id) {order[at]=order[at-1U];--at;}
        if (at && motions[order[at-1U]].id==m->id) return HENKA_ERROR_INVALID_ARGUMENT;
        order[at]=i;
    }
    /* Re-evaluate every path after shortening: a previously safe crossing
     * can become unsafe when one of its participants stops earlier. */
    for (size_t pass=0;pass<=count*count;++pass)
    {
        bool changed=false;
        for (size_t i=0;i<count;++i)
            for (size_t j=i+1U;j<count;++j)
            {
                henka_physics2d_linear_motion* a=&work[order[i]],*b=&work[order[j]];
                if (!(a->mask&b->layer) || !(b->mask&a->layer)) continue;
                henka_physics2d_box box={b->start,b->half,b->id,b->layer,false,false};
                if (penetrates(&box,a->start,a->half)) return HENKA_ERROR_INVALID_STATE;
                const double dx=((double)a->target.x-a->start.x)-((double)b->target.x-b->start.x);
                const double dy=((double)a->target.y-a->start.y)-((double)b->target.y-b->start.y);
                double time,boundary;int axis,normal;
                const bool hit=sweep(&box,a->start,a->half,dx,dy,false,&time,&axis,&normal,&boundary);
                box.center=b->target;
                if ((!hit || time>=1.0) && !penetrates(&box,a->target,a->half)) continue;
                /* If rounded endpoints overlap even with no reported slab
                 * crossing, refuse rather than publish ambiguous motion. */
                if (!hit) return HENKA_ERROR_NUMERIC_RANGE;
                const double distance=hypot(dx,dy);
                const double fraction=fmax(0.0,time-fmin(0.000001,0.00001/fmax(distance,0.00001)));
                const bool moved_a=shorten_motion(a,fraction,axis);
                const bool moved_b=shorten_motion(b,fraction,axis);
                if (!moved_a && !moved_b) return HENKA_ERROR_NUMERIC_RANGE;
                changed=true;
            }
        if (!changed)
        {
            for (size_t i=0;i<count;++i) motions[i]=work[i];
            return HENKA_SUCCESS;
        }
    }
    return HENKA_ERROR_LIMIT;
}

static bool trigger_segment(const henka_physics2d_box* box,henka_vec2 start,henka_vec2 end,henka_vec2 half)
{
    double enter=0.0,leave=1.0;
    const double from[2]={start.x,start.y},to[2]={end.x,end.y};
    const double center[2]={box->center.x,box->center.y};
    const double extent[2]={(double)box->half.x+half.x,(double)box->half.y+half.y};
    for (size_t i=0;i<2U;++i)
    {
        const double delta=to[i]-from[i],low=center[i]-extent[i],high=center[i]+extent[i];
        if (delta==0.0)
        {
            if (from[i]<low || from[i]>high) return false;
        }
        else
        {
            const double a=(low-from[i])/delta,b=(high-from[i])/delta;
            enter=fmax(enter,fmin(a,b));leave=fmin(leave,fmax(a,b));
            if (enter>leave) return false;
        }
    }
    return true;
}
static bool trigger_path(const henka_physics2d_box* box,const henka_physics2d_motion* motion,henka_vec2 half)
{
    if (motion->path_count==1U) return trigger_segment(box,motion->path[0],motion->path[0],half);
    for (size_t i=1U;i<motion->path_count;++i)
        if (trigger_segment(box,motion->path[i-1U],motion->path[i],half)) return true;
    return false;
}
henka_result henka_physics2d_sweep_triggers(const henka_physics2d_box* boxes,size_t count,
    const henka_physics2d_motion* motion,henka_vec2 half,uint32_t mask,
    uint64_t* ids,size_t capacity,size_t* out_count)
{
    if (!motion || !out_count || (!ids && capacity) || !valid_boxes(boxes,count) || !valid_half(half) ||
        !motion->path_count || motion->path_count>HENKA_PHYSICS2D_MAX_PATH_POINTS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0;i<motion->path_count;++i)
        if (!valid_point(motion->path[i])) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_vec2 end=motion->path[motion->path_count-1U];
    if (end.x!=motion->position.x || end.y!=motion->position.y) return HENKA_ERROR_INVALID_ARGUMENT;
    size_t required=0;
    for (size_t i=0;i<count;++i)
        if (boxes[i].trigger && selected(&boxes[i],mask) && trigger_path(&boxes[i],motion,half)) ++required;
    *out_count=required;
    if (!ids) return HENKA_SUCCESS;
    if (capacity<required) return HENKA_ERROR_LIMIT;
    size_t at=0;
    for (size_t i=0;i<count;++i)
        if (boxes[i].trigger && selected(&boxes[i],mask) && trigger_path(&boxes[i],motion,half)) ids[at++]=boxes[i].id;
    return HENKA_SUCCESS;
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
henka_result henka_controller2d_validate_config(const henka_controller2d_config* c)
{
    return config_valid(c)?HENKA_SUCCESS:HENKA_ERROR_INVALID_ARGUMENT;
}
static henka_result controller_step(const henka_controller2d_config* c,const henka_physics2d_box* boxes,size_t count,
    henka_controller2d_input input,float dt,henka_vec2* p,henka_controller2d_state* state,
    bool slide,henka_physics2d_motion* out)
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
            /* Grant a full configured window after leaving support or
             * pressing jump. Only previously granted windows age here. */
            if (!next.grounded && next.coyote_left>0) --next.coyote_left;
            if (!input.jump_pressed && next.buffer_left>0) --next.buffer_left;
        }
        next.velocity.y=(float)fmax(-c->terminal_speed,(double)next.velocity.y-c->gravity*dt);
    }
    result=move_box(boxes,count,*p,c->half,(henka_vec2){next.velocity.x*dt,next.velocity.y*dt},c->mask,input.drop_through,true,&m);
    if (result!=HENKA_SUCCESS) return result;
    if (!slide)
    {
        /* A support contact at t=0 must not consume the whole horizontal
         * step. First find the ordinary slid endpoint; certify that its
         * straight chord is clear, or stop the chord at its first hit. */
        const henka_vec2 displacement={m.position.x-p->x,m.position.y-p->y};
        henka_physics2d_motion linear;
        result=move_box(boxes,count,*p,c->half,displacement,c->mask,input.drop_through,false,&linear);
        if (result!=HENKA_SUCCESS) return result;
        linear.blocked_x=linear.blocked_x || m.blocked_x;
        linear.blocked_y=linear.blocked_y || m.blocked_y;
        linear.ceiling=linear.ceiling || m.ceiling;
        m=linear;
    }
    if (m.blocked_x) next.velocity.x=0;
    if (m.blocked_y) next.velocity.y=0;
    next.grounded=c->mode==HENKA_CONTROLLER2D_PLATFORMER && m.grounded;
    *p=m.position; *state=next; *out=m; return HENKA_SUCCESS;
}


henka_result henka_controller2d_step(const henka_controller2d_config* c,const henka_physics2d_box* boxes,size_t count,
    henka_controller2d_input input,float dt,henka_vec2* p,henka_controller2d_state* state,henka_physics2d_motion* out)
{
    return controller_step(c,boxes,count,input,dt,p,state,true,out);
}
henka_result henka_controller2d_step_linear(const henka_controller2d_config* c,const henka_physics2d_box* boxes,size_t count,
    henka_controller2d_input input,float dt,henka_vec2* p,henka_controller2d_state* state,henka_physics2d_motion* out)
{
    return controller_step(c,boxes,count,input,dt,p,state,false,out);
}

/* Dynamic body solver deliberately uses the same planar bounds as the
 * kinematic collision API, but owns no scene or renderer resources. */
static bool body_valid(const henka_physics2d_body* body)
{
    return body->id != 0U && body->layer != 0U &&
        valid_point(body->position) && valid_half(body->half) &&
        valid_point(body->velocity) && isfinite(body->inverse_mass) &&
        body->inverse_mass >= 0.0f && body->inverse_mass <= 10000.0f &&
        (body->inverse_mass == 0.0f ?
            body->velocity.x == 0.0f && body->velocity.y == 0.0f :
            body->inverse_mass >= 0.0001f) &&
        body->restitution >= 0.0f && body->restitution <= 1.0f &&
        body->friction >= 0.0f && body->friction <= 1.0f &&
        body->gravity_scale >= 0.0f && body->gravity_scale <= 10.0f;
}

static bool body_pair_selected(const henka_physics2d_body* a,const henka_physics2d_body* b)
{
    return (a->inverse_mass > 0.0f || b->inverse_mass > 0.0f) &&
        (a->layer & b->mask) != 0U && (b->layer & a->mask) != 0U;
}


/* One bit per potential pair. Sweep order is spatial, but emission/solver
 * order is canonical ID order. Fixed storage scales with the body limit. */
#define BODY_PAIR_WORDS ((HENKA_PHYSICS2D_MAX_BODIES+63U)/64U)
typedef struct body_pair_set {
    uint64_t rows[HENKA_PHYSICS2D_MAX_BODIES][BODY_PAIR_WORDS];
} body_pair_set;
typedef struct body_sweep_bounds {
    double min_x,max_x,min_y,max_y;
    size_t index;
} body_sweep_bounds;

static void body_build_pairs(const henka_physics2d_body* bodies,size_t count,
    double seconds,body_pair_set* set)
{
    body_sweep_bounds sorted[HENKA_PHYSICS2D_MAX_BODIES];
    *set=(body_pair_set){0};
    for (size_t i=0U;i<count;++i)
    {
        const henka_physics2d_body* body=&bodies[i];
        const double x=body->position.x,y=body->position.y;
        const double end_x=x+body->velocity.x*seconds,end_y=y+body->velocity.y*seconds;
        body_sweep_bounds entry={fmin(x,end_x)-body->half.x,fmax(x,end_x)+body->half.x,
            fmin(y,end_y)-body->half.y,fmax(y,end_y)+body->half.y,i};
        size_t at=i;
        while (at>0U && sorted[at-1U].min_x>entry.min_x)
        {
            sorted[at]=sorted[at-1U];
            --at;
        }
        sorted[at]=entry;
    }
    for (size_t i=0U;i<count;++i)
    {
        const body_sweep_bounds* a=&sorted[i];
        for (size_t j=i+1U;j<count;++j)
        {
            const body_sweep_bounds* b=&sorted[j];
            size_t first,second;
            if (b->min_x>a->max_x) break;
            if (a->min_y>b->max_y || b->min_y>a->max_y ||
                !body_pair_selected(&bodies[a->index],&bodies[b->index])) continue;
            first=a->index<b->index ? a->index : b->index;
            second=a->index<b->index ? b->index : a->index;
            set->rows[first][second/64U] |= UINT64_C(1)<<(second%64U);
        }
    }
}

static bool body_pair_present(const body_pair_set* set,size_t first,size_t second)
{
    return (set->rows[first][second/64U] & (UINT64_C(1)<<(second%64U)))!=0U;
}

henka_result henka_physics2d_broadphase(const henka_physics2d_body* bodies,size_t count,
    float seconds,henka_physics2d_pair* pairs,size_t capacity,size_t* required_count)
{
    body_pair_set set;
    size_t required=0U;
    if (required_count==NULL || !isfinite(seconds) || seconds<0.0f || seconds>0.1f ||
        count>HENKA_PHYSICS2D_MAX_BODIES || (count && bodies==NULL) ||
        (pairs==NULL && capacity!=0U)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
        if (!body_valid(&bodies[i]) || (i && bodies[i-1U].id>=bodies[i].id))
            return HENKA_ERROR_INVALID_ARGUMENT;
    body_build_pairs(bodies,count,seconds,&set);
    for (size_t i=0U;i<count;++i)
        for (size_t j=i+1U;j<count;++j)
            if (body_pair_present(&set,i,j)) ++required;
    *required_count=required;
    if (pairs==NULL) return HENKA_SUCCESS;
    if (capacity<required) return HENKA_ERROR_LIMIT;
    required=0U;
    for (size_t i=0U;i<count;++i)
        for (size_t j=i+1U;j<count;++j)
            if (body_pair_present(&set,i,j))
                pairs[required++]=(henka_physics2d_pair){bodies[i].id,bodies[j].id};
    return HENKA_SUCCESS;
}

static double body_overlap_axis(float ap,float ah,float bp,float bh)
{
    return (double)ah+bh-fabs((double)bp-ap);
}

/* The normal points from A toward B; stable input IDs break coincident
 * center ties. No tangential impulse exceeds the Coulomb friction bound. */
static bool body_solve_pair(henka_physics2d_body* a,henka_physics2d_body* b,float bounce_threshold)
{
    double ox,oy,nx=0.0,ny=0.0,depth,ia,ib,sum,vx,vy,vn,j=0.0,tangent,jt=0.0;
    double ax,ay,bx,by,avx,avy,bvx,bvy;
    if (!body_pair_selected(a,b)) return true;
    ox=body_overlap_axis(a->position.x,a->half.x,b->position.x,b->half.x);
    oy=body_overlap_axis(a->position.y,a->half.y,b->position.y,b->half.y);
    if (ox<0.0 || oy<0.0 || (ox==0.0 && oy==0.0)) return true;
    if (ox<oy) { nx=b->position.x>=a->position.x ? 1.0 : -1.0; depth=ox; }
    else { ny=b->position.y>=a->position.y ? 1.0 : -1.0; depth=oy; }
    ia=a->inverse_mass; ib=b->inverse_mass; sum=ia+ib;
    vx=(double)b->velocity.x-a->velocity.x; vy=(double)b->velocity.y-a->velocity.y;
    vn=vx*nx+vy*ny;
    if (vn<0.0)
    {
        double restitution=-vn>bounce_threshold ? fmin(a->restitution,b->restitution) : 0.0;
        double max_friction;
        j=-(1.0+restitution)*vn/sum;
        tangent=-vx*ny+vy*nx;
        max_friction=sqrt((double)a->friction*b->friction)*j;
        jt=fmax(-max_friction,fmin(max_friction,-tangent/sum));
    }
    ax=(double)a->position.x-nx*depth*ia/sum;
    ay=(double)a->position.y-ny*depth*ia/sum;
    bx=(double)b->position.x+nx*depth*ib/sum;
    by=(double)b->position.y+ny*depth*ib/sum;
    avx=(double)a->velocity.x-(nx*j-ny*jt)*ia;
    avy=(double)a->velocity.y-(ny*j+nx*jt)*ia;
    bvx=(double)b->velocity.x+(nx*j-ny*jt)*ib;
    bvy=(double)b->velocity.y+(ny*j+nx*jt)*ib;
    if (!valid_number(ax) || !valid_number(ay) || !valid_number(bx) || !valid_number(by) ||
        !valid_number(avx) || !valid_number(avy) || !valid_number(bvx) || !valid_number(bvy))
        return false;
    if (ia>0.0)
    {
        if (nx!=0.0) a->position.x=safe_boundary(ax,nx>0.0 ? -1 : 1);
        if (ny!=0.0) a->position.y=safe_boundary(ay,ny>0.0 ? -1 : 1);
        a->velocity=(henka_vec2){(float)avx,(float)avy};
    }
    if (ib>0.0)
    {
        if (nx!=0.0) b->position.x=safe_boundary(bx,nx>0.0 ? 1 : -1);
        if (ny!=0.0) b->position.y=safe_boundary(by,ny>0.0 ? 1 : -1);
        b->velocity=(henka_vec2){(float)bvx,(float)bvy};
    }
    return valid_point(a->position) && valid_point(b->position);
}

henka_result henka_physics2d_step_bodies(const henka_physics2d_step_config* c,
    const henka_physics2d_body* bodies,size_t count,henka_physics2d_body* out,size_t capacity)
{
    henka_physics2d_body work[HENKA_PHYSICS2D_MAX_BODIES];
    body_pair_set candidates;
    double min_half=LIMIT,dt;
    if (c==NULL || !valid_point(c->gravity) || !isfinite(c->dt) || c->dt<=0.0f || c->dt>0.1f ||
        !valid_number(c->bounce_threshold) || c->bounce_threshold<0.0f ||
        c->substeps==0U || c->substeps>HENKA_PHYSICS2D_MAX_SUBSTEPS ||
        c->solver_iterations==0U || c->solver_iterations>HENKA_PHYSICS2D_MAX_SOLVER_ITERATIONS ||
        count>HENKA_PHYSICS2D_MAX_BODIES || (count && (bodies==NULL || out==NULL)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (capacity<count) return HENKA_ERROR_LIMIT;
    for (size_t i=0U;i<count;++i)
    {
        if (!body_valid(&bodies[i]) || (i && bodies[i-1U].id>=bodies[i].id))
            return HENKA_ERROR_INVALID_ARGUMENT;
        work[i]=bodies[i];
        min_half=fmin(min_half,fmin(bodies[i].half.x,bodies[i].half.y));
    }
    dt=(double)c->dt/c->substeps;
    for (uint32_t substep=0U;substep<c->substeps;++substep)
    {
        for (size_t i=0U;i<count;++i)
        {
            henka_physics2d_body* body=&work[i];
            double vx,vy,dx,dy,x,y;
            if (body->inverse_mass==0.0f) continue;
            vx=(double)body->velocity.x+c->gravity.x*(double)body->gravity_scale*dt;
            vy=(double)body->velocity.y+c->gravity.y*(double)body->gravity_scale*dt;
            dx=vx*dt; dy=vy*dt;
            if (fabs(dx)>min_half*0.5 || fabs(dy)>min_half*0.5) return HENKA_ERROR_LIMIT;
            x=(double)body->position.x+dx; y=(double)body->position.y+dy;
            if (!valid_number(vx) || !valid_number(vy) || !valid_number(x) || !valid_number(y))
                return HENKA_ERROR_NUMERIC_RANGE;
            body->velocity=(henka_vec2){(float)vx,(float)vy};
            body->position=(henka_vec2){(float)x,(float)y};
        }
        /* Position correction can create a new pair. Rebuild each pass;
         * never rely on a stale candidate set for the whole substep. */
        for (uint32_t iteration=0U;iteration<c->solver_iterations;++iteration)
        {
            body_build_pairs(work,count,0.0,&candidates);
            for (size_t i=0U;i<count;++i)
                for (size_t k=i+1U;k<count;++k)
                    if (body_pair_present(&candidates,i,k) &&
                        !body_solve_pair(&work[i],&work[k],c->bounce_threshold))
                        return HENKA_ERROR_NUMERIC_RANGE;
        }
        /* Reject unconverged constraints, including initially overlapping
         * bodies squeezed between immovable obstacles. No partial publish. */
        for (size_t i=0U;i<count;++i)
            for (size_t k=i+1U;k<count;++k)
                if (body_pair_selected(&work[i],&work[k]) &&
                    body_overlap_axis(work[i].position.x,work[i].half.x,
                        work[k].position.x,work[k].half.x)>0.001 &&
                    body_overlap_axis(work[i].position.y,work[i].half.y,
                        work[k].position.y,work[k].half.y)>0.001)
                    return HENKA_ERROR_LIMIT;
    }
    for (size_t i=0U;i<count;++i) out[i]=work[i];
    return HENKA_SUCCESS;
}
