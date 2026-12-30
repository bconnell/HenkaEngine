#include "air_hockey_rules.h"
#include <henka/memory.h>
#include <math.h>
#include <string.h>

#define U SANDBOX3D_AIR_HOCKEY_UNITS_PER_METRE
#define AIR_PUCK_MASS .035f
#define AIR_PADDLE_SPEED 1.35f
#define AIR_OPPONENT_SPEED .9f
#define AIR_DRAG_PER_SECOND .12f
#define AIR_GEOMETRY_TOLERANCE .001f

static bool finite_vec(henka_vec2 v){return isfinite(v.x)&&isfinite(v.y);}
static float clamp(float value,float lo,float hi){return fmaxf(lo,fminf(value,hi));}
static bool near(float a,float b){return fabsf(a-b)<=AIR_GEOMETRY_TOLERANCE;}

static bool layout_valid(const sandbox3d_air_hockey_layout* l)
{
    if(!l||!finite_vec(l->half)||l->half.x<=0||l->half.y<=0)return false;
    for(size_t i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        if(!l->ids[i]||!finite_vec(l->center[i]))return false;
        for(size_t j=0;j<i;++j)if(l->ids[i]==l->ids[j])return false;
        if(i<3U)
        {
            const float r=l->radius[i];const henka_vec2 p=l->center[i];
            if(!isfinite(r)||r<=0||r>=l->half.x||r>=l->half.y||
                fabsf(p.x)+r>l->half.x||fabsf(p.y)+r>l->half.y)return false;
            if((i==1&&p.y<r)||(i==2&&p.y>-r))return false;
        }
        else
        {
            const henka_vec2 h=l->box_half[i-3U];
            if(!finite_vec(h)||h.x<=0||h.y<=0)return false;
        }
    }
    for(size_t i=0;i<3U;++i)for(size_t j=0;j<i;++j)
        if(hypotf(l->center[i].x-l->center[j].x,l->center[i].y-l->center[j].y)<l->radius[i]+l->radius[j])
            return false;
    /* The authored rails must enclose both sides and leave the actual
     * central opening at each end. Derive bounds from the authored geometry,
     * never infer a goal from an arbitrarily close decorative entity. */
    for(size_t k=0;k<2U;++k)
    {
        const henka_vec2 c=l->center[3U+k],h=l->box_half[k];
        if(!near(c.x,(k?1.f:-1.f)*(l->half.x+h.x)) ||
            c.y-h.y>-l->half.y+AIR_GEOMETRY_TOLERANCE ||
            c.y+h.y<l->half.y-AIR_GEOMETRY_TOLERANCE)return false;
        const size_t left=5U+2U*k,right=left+1U,goal=9U+k;
        const henka_vec2 a=l->center[left],b=l->center[right],
            ah=l->box_half[left-3U],bh=l->box_half[right-3U],
            g=l->center[goal],gh=l->box_half[goal-3U];
        const float side=k?1.f:-1.f,lo=a.x+ah.x,hi=b.x-bh.x;
        if(!near(a.y,side*(l->half.y+ah.y))||!near(b.y,side*(l->half.y+bh.y))||
            !near(a.x-ah.x,-l->half.x)||!near(b.x+bh.x,l->half.x)||
            lo>=hi||hi-lo<=2*l->radius[0]||
            !near(g.x-gh.x,lo)||!near(g.x+gh.x,hi)||
            !near(side*g.y-gh.y,l->half.y)||gh.y<l->radius[0])return false;
    }
    return true;
}

henka_world2d_body* sandbox3d_air_hockey_rules_body(henka_world2d* world,uint64_t id)
{
    if(!world)return NULL;
    for(size_t i=0;i<world->body_count;++i)if(world->bodies[i].id==id)return &world->bodies[i];
    return NULL;
}

static henka_result initialize_world(const sandbox3d_air_hockey_layout* l,
    henka_world2d* world,const henka_world2d_config* config,uint64_t tick)
{
    memset(world,0,sizeof(*world));world->tick=tick;
    for(size_t i=0;i<SANDBOX3D_AIR_HOCKEY_BODIES;++i)
    {
        henka_world2d_body b={0};b.id=l->ids[i];b.position=(henka_vec2){l->center[i].x*U,l->center[i].y*U};b.gravity_scale=0;
        b.restitution=.90f;b.friction=.06f;
        /* Only the puck participates with rails/goal triggers and either
         * paddle. Kinematic paddles are confined by their own input bounds
         * and have no competing solid wall or paddle solver authority. */
        if(i==0U)
        {
            b.layer=1U;b.mask=2U|4U|8U;
            b.shape.kind=HENKA_WORLD2D_CIRCLE;b.shape.radius=l->radius[i]*U;
            b.inverse_mass=1.f/AIR_PUCK_MASS;
            b.inverse_inertia=2.f/(AIR_PUCK_MASS*b.shape.radius*b.shape.radius);
        }
        else if(i<3U)
        {
            b.layer=2U;b.mask=1U;b.kinematic=true;b.shape.kind=HENKA_WORLD2D_CIRCLE;b.shape.radius=l->radius[i]*U;
        }
        else
        {
            b.trigger=i>=9U;b.layer=b.trigger?8U:4U;b.mask=1U;
            henka_result result=henka_world2d_box((henka_vec2){l->box_half[i-3U].x*U,l->box_half[i-3U].y*U},&b.shape);
            if(result!=HENKA_SUCCESS)return result;
        }
        size_t position=world->body_count;
        while(position&&world->bodies[position-1U].id>b.id)
        {world->bodies[position]=world->bodies[position-1U];--position;}
        world->bodies[position]=b;++world->body_count;
    }
    return henka_world2d_validate(world,config);
}

henka_result sandbox3d_air_hockey_rules_create(const sandbox3d_air_hockey_layout* l,
    sandbox3d_air_hockey_rules* r)
{
    if(!r||r->world||r->candidate||r->scratch||!layout_valid(l))return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_air_hockey_rules next={0};next.layout=*l;
    next.config=(henka_world2d_config){.gravity={0,0},.dt=1.f/60.f,
        .bounce_threshold=.025f*U,.sleep_linear=.002f*U,.sleep_angular=.02f,
        .substeps=2U,.iterations=16U,.sleep_ticks=0U};
    next.world=henka_malloc(sizeof(*next.world));next.candidate=henka_malloc(sizeof(*next.candidate));
    next.scratch=henka_malloc(sizeof(*next.scratch));
    if(!next.world||!next.candidate||!next.scratch)
    {sandbox3d_air_hockey_rules_destroy(&next);return HENKA_ERROR_OUT_OF_MEMORY;}
    const henka_result result=initialize_world(l,next.world,&next.config,0);
    if(result!=HENKA_SUCCESS){sandbox3d_air_hockey_rules_destroy(&next);return result;}
    *r=next;return HENKA_SUCCESS;
}

void sandbox3d_air_hockey_rules_destroy(sandbox3d_air_hockey_rules* r)
{
    if(!r)return;
    henka_free(r->world);henka_free(r->candidate);henka_free(r->scratch);
    *r=(sandbox3d_air_hockey_rules){0};
}

static henka_vec2 bounded_motion(const sandbox3d_air_hockey_rules* r,size_t slot,henka_vec2 desired)
{
    const henka_world2d_body* body=sandbox3d_air_hockey_rules_body(r->candidate,r->layout.ids[slot]);
    const float radius=r->layout.radius[slot]*U,dt=r->config.dt;
    const float xmax=r->layout.half.x*U-radius,ymax=r->layout.half.y*U-radius;
    const float ymin=slot==1U?radius:-ymax, yhigh=slot==1U?ymax:-radius;
    const henka_vec2 target={clamp(body->position.x+desired.x*dt,-xmax,xmax),
        clamp(body->position.y+desired.y*dt,ymin,yhigh)};
    return (henka_vec2){(target.x-body->position.x)/dt,(target.y-body->position.y)/dt};
}

static henka_vec2 limited_velocity(henka_vec2 velocity,float speed)
{
    const float length=hypotf(velocity.x,velocity.y);
    if(length>speed&&length>0){velocity.x*=speed/length;velocity.y*=speed/length;}
    return velocity;
}

static bool goal_contact(const henka_world2d* w,uint64_t puck,uint64_t goal)
{
    for(size_t i=0;i<w->contact_count;++i)
    {
        const henka_world2d_contact c=w->contacts[i];
        if(c.trigger&&((c.first_id==puck&&c.second_id==goal)||(c.first_id==goal&&c.second_id==puck)))return true;
    }
    return false;
}

henka_result sandbox3d_air_hockey_rules_prepare_tick(sandbox3d_air_hockey_rules* r,henka_vec2 direction)
{
    if(!r||!r->world||!r->candidate||!r->scratch||r->prepared||!finite_vec(direction))
        return HENKA_ERROR_INVALID_ARGUMENT;
    *r->candidate=*r->world;
    r->pending_player_score=r->player_score;r->pending_opponent_score=r->opponent_score;
    const sandbox3d_air_hockey_layout* l=&r->layout;
    const henka_world2d_body* puck=sandbox3d_air_hockey_rules_body(r->candidate,l->ids[0]);
    const henka_world2d_body* other=sandbox3d_air_hockey_rules_body(r->candidate,l->ids[2]);
    if(!puck||!other)return HENKA_ERROR_INVALID_STATE;
    direction=limited_velocity(direction,1.f);
    direction=(henka_vec2){direction.x*AIR_PADDLE_SPEED*U,direction.y*AIR_PADDLE_SPEED*U};
    /* Opponent targets the approaching puck on its own half. Otherwise
     * hold a guard line, tracking X. Speed is visibly limited and it
     * cannot cross the center line or teleport. */
    henka_vec2 target={puck->position.x,l->center[2].y*U};
    if(puck->position.y<0.f)
    {
        /* A rigid opponent must not close an impossible gap against
         * a human paddle held at the centre line. Keep one puck
         * diameter of free space between their legal envelopes; the
         * added contact clearance is the existing geometry tolerance. */
        const float guard=-(l->radius[2]+2.f*l->radius[0]+AIR_GEOMETRY_TOLERANCE)*U;
        target.y=fmaxf((-l->half.y+l->radius[2])*U,fminf(guard,puck->position.y-l->radius[2]*U));
    }
    henka_vec2 velocity=limited_velocity((henka_vec2){
        (target.x-other->position.x)/r->config.dt,(target.y-other->position.y)/r->config.dt},AIR_OPPONENT_SPEED*U);
    const henka_vec2 human=bounded_motion(r,1U,direction),cpu=bounded_motion(r,2U,velocity);
    const henka_vec2 drag={-AIR_PUCK_MASS*AIR_DRAG_PER_SECOND*puck->velocity.x,
        -AIR_PUCK_MASS*AIR_DRAG_PER_SECOND*puck->velocity.y};
    /* A real mallet yields to opposing contact force. Kinematic
     * controls are requests, not infinite force commands: if the exact
     * solver cannot advance a rigid drive, retry from the unchanged
     * committed state with the opponent yielding, then both yielding.
     * No collision, score or elapsed fixed tick is discarded. A passive
     * solver failure still propagates; never invent a successful state. */
    henka_result result=HENKA_ERROR_LIMIT;
    for(unsigned drive=0;drive<3U&&result==HENKA_ERROR_LIMIT;++drive)
    {
        *r->candidate=*r->world;
        const henka_vec2 h=drive<2U?human:(henka_vec2){0,0};
        const henka_vec2 o=drive==0U?cpu:(henka_vec2){0,0};
        result=henka_world2d_set_kinematic_velocity(r->candidate,l->ids[1],h,0);
        if(result==HENKA_SUCCESS)result=henka_world2d_set_kinematic_velocity(r->candidate,l->ids[2],o,0);
        if(result==HENKA_SUCCESS)result=henka_world2d_add_force(r->candidate,l->ids[0],drag,(henka_vec2){0,0});
        if(result==HENKA_SUCCESS)result=henka_world2d_step(r->candidate,r->scratch,&r->config);
    }
    if(result!=HENKA_SUCCESS)return result;
    puck=sandbox3d_air_hockey_rules_body(r->candidate,l->ids[0]);
    if(!puck)return HENKA_ERROR_INVALID_STATE;
    const bool near_goal=puck->position.y<=-l->half.y*U&&goal_contact(r->candidate,l->ids[0],l->ids[9]);
    const bool far_goal=puck->position.y>=l->half.y*U&&goal_contact(r->candidate,l->ids[0],l->ids[10]);
    if(near_goal||far_goal)
    {
        uint32_t* score=near_goal?&r->pending_player_score:&r->pending_opponent_score;
        if(*score>=INT32_MAX)return HENKA_ERROR_LIMIT;
        ++*score;
        result=initialize_world(l,r->candidate,&r->config,r->candidate->tick);
        if(result!=HENKA_SUCCESS)return result;
    }
    /* Physical rails and triggers are the only scoring authority. A
     * numerical escape outside their authored envelope cannot grant points. */
    else if(fabsf(puck->position.x)>(l->half.x+l->radius[0])*U ||
        fabsf(puck->position.y)>(l->half.y+2.f*l->radius[0])*U)
        return HENKA_ERROR_INVALID_STATE;
    r->prepared=true;return HENKA_SUCCESS;
}

henka_result sandbox3d_air_hockey_rules_prepare_reset(sandbox3d_air_hockey_rules* r)
{
    if(!r||!r->world||!r->candidate||r->prepared)return HENKA_ERROR_INVALID_STATE;
    const henka_result result=initialize_world(&r->layout,r->candidate,&r->config,r->world->tick);
    if(result==HENKA_SUCCESS){r->pending_player_score=0;r->pending_opponent_score=0;r->prepared=true;}
    return result;
}

void sandbox3d_air_hockey_rules_commit(sandbox3d_air_hockey_rules* r)
{
    if(!r||!r->prepared)return;
    henka_world2d* prior=r->world;r->world=r->candidate;r->candidate=prior;
    r->player_score=r->pending_player_score;r->opponent_score=r->pending_opponent_score;r->prepared=false;
}

void sandbox3d_air_hockey_rules_discard(sandbox3d_air_hockey_rules* r){if(r)r->prepared=false;}
