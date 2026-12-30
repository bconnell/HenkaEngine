#include "foosball_rules.h"
#include <math.h>
#include <string.h>
#include <limits.h>

static const unsigned row_counts[SANDBOX3D_FOOS_ROWS]={1U,2U,3U,5U,5U,3U,2U,1U};
enum { FOOS_FIELD_LAYER=4, FOOS_GOAL_LAYER=8, FOOS_BALL_LAYER=1, FOOS_FIGURE_LAYER=2, FOOS_DECOR_LAYER=16 };
static const float clearance=.002f;
static bool finite_vec(henka_vec3 a){return isfinite(a.x)&&isfinite(a.y)&&isfinite(a.z);}
static bool positive_vec(henka_vec3 a){return finite_vec(a)&&a.x>0.f&&a.y>0.f&&a.z>0.f;}
static bool near(float a,float b){return fabsf(a-b)<=.001f;}
static float clamp(float a,float lo,float hi){return fmaxf(lo,fminf(a,hi));}
unsigned sandbox3d_foos_row_first(unsigned row)
{
    unsigned n=0U;
    for(unsigned i=0;i<row&&i<SANDBOX3D_FOOS_ROWS;++i)n+=row_counts[i]+2U;
    return n;
}
unsigned sandbox3d_foos_row_parts(unsigned row){return row<SANDBOX3D_FOOS_ROWS?row_counts[row]+2U:0U;}
static bool valid_actor(const sandbox3d_foos_layout* l,const sandbox3d_foos_actor* a)
{
    henka_transform actual;
    if(!a->entity||!positive_vec(a->half)||!finite_vec(a->initial.position)||
        !near(a->initial.scale.x,1.f)||!near(a->initial.scale.y,1.f)||!near(a->initial.scale.z,1.f)||
        henka_scene_get_entity_transform(l->scene,a->entity,&actual)!=HENKA_SUCCESS)return false;
    /* The layout cannot substitute an invented spawn pose for the authored
       actor. Compare every component; linked bodies normalize the quat. */
    const henka_quat q=a->initial.rotation,p=actual.rotation;
    const float dot=q.x*p.x+q.y*p.y+q.z*p.z+q.w*p.w;
    const float norm=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
    return near(actual.position.x,a->initial.position.x)&&near(actual.position.y,a->initial.position.y)&&
        near(actual.position.z,a->initial.position.z)&&near(actual.scale.x,a->initial.scale.x)&&
        near(actual.scale.y,a->initial.scale.y)&&near(actual.scale.z,a->initial.scale.z)&&
        isfinite(dot)&&near(norm,1.f)&&near(fabsf(dot),1.f);
}
static bool layout_valid(const sandbox3d_foos_layout* l,sandbox3d_foos_rules* r)
{
    if(!l||!l->scene||!finite_vec(l->surface)||!isfinite(l->half.x)||!isfinite(l->half.y)||
        l->half.x<=0.f||l->half.y<=0.f||!isfinite(l->radius)||l->radius<=0.f||
        !isfinite(l->mass)||l->mass<=0.f||!isfinite(1.f/l->mass)||
        !valid_actor(l,&l->ball)||!near(l->ball.half.x,l->radius)||!near(l->ball.half.y,l->radius)||
        !near(l->ball.half.z,l->radius)||!near(l->ball.initial.position.x,l->surface.x)||
        !near(l->ball.initial.position.z,l->surface.z)||!near(l->ball.initial.position.y,l->surface.y+l->radius))
        return false;
    for(unsigned i=0;i<SANDBOX3D_FOOS_BOXES;++i)
        if(!finite_vec(l->boxes[i].center)||!positive_vec(l->boxes[i].extents))return false;
    /* Every actual rail must cover the ball's resting vertical envelope.
       A shallow or floating collision strip is not an enclosed table. */
    for(unsigned i=1U;i<=6U;++i)
        if(l->boxes[i].center.y-l->boxes[i].extents.y>l->surface.y+.001f||
           l->boxes[i].center.y+l->boxes[i].extents.y<l->surface.y+2.f*l->radius-.001f)
            return false;
    const henka_bounds field=l->boxes[0],left=l->boxes[1],right=l->boxes[2];
    const float xlo=left.center.x+left.extents.x,xhi=right.center.x-right.extents.x;
    const float outerlo=left.center.x-left.extents.x,outerhi=right.center.x+right.extents.x;
    const float zlo=l->surface.z-l->half.y,zhi=l->surface.z+l->half.y;
    if(!near(field.center.x,l->surface.x)||!near(field.center.z,l->surface.z)||
        !near(field.center.y+field.extents.y,l->surface.y)||!near(field.extents.x,l->half.x)||
        !near(field.extents.z,l->half.y)||xlo>=l->surface.x-l->radius||xhi<=l->surface.x+l->radius||
        xlo<l->surface.x-l->half.x-.001f||xhi>l->surface.x+l->half.x+.001f||
        left.center.z-left.extents.z>zlo+.001f||right.center.z-right.extents.z>zlo+.001f||
        left.center.z+left.extents.z<zhi-.001f||right.center.z+right.extents.z<zhi-.001f)
        return false;
    for(unsigned side=0;side<2U;++side)
    {
        const henka_bounds a=l->boxes[3U+side*2U],b=l->boxes[4U+side*2U],g=l->boxes[7U+side];
        const float end=side?zhi:zlo,sign=side?1.f:-1.f;
        const float opening_lo=a.center.x+a.extents.x,opening_hi=b.center.x-b.extents.x;
        if(!near(a.center.z-sign*a.extents.z,end)||!near(b.center.z-sign*b.extents.z,end)||
            a.center.x-a.extents.x>xlo+.001f||b.center.x+b.extents.x<xhi-.001f||
            opening_hi-opening_lo<=2.f*l->radius||!near(g.center.x-g.extents.x,opening_lo)||
            !near(g.center.x+g.extents.x,opening_hi)||!near(g.center.z-sign*g.extents.z,end)||
            g.extents.z<l->radius||g.center.y-g.extents.y>l->surface.y||
            g.center.y+g.extents.y<l->surface.y+2.f*l->radius)return false;
    }
    float prior_z=-INFINITY;
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS;++row)
    {
        const unsigned first=sandbox3d_foos_row_first(row),parts=sandbox3d_foos_row_parts(row);
        const sandbox3d_foos_actor* shaft=&l->actors[first],*grip=&l->actors[first+1U];
        const henka_vec3 p=shaft->initial.position;
        if(p.z<=prior_z||p.z<=zlo||p.z>=zhi||!near(p.x,l->surface.x)||
            !near(grip->initial.position.y,p.y)||!near(grip->initial.position.z,p.z))return false;
        prior_z=p.z;
        /* Shaft/grip half.x is the world-axis extent of the authored
           horizontal components. Physical bearings and grip stop bound travel. */
        float low=outerhi+clearance-p.x-shaft->half.x;
        float high=outerlo-clearance-p.x+shaft->half.x;
        if(grip->initial.position.x<p.x)
            high=fminf(high,outerlo-clearance-grip->initial.position.x-grip->half.x);
        else low=fmaxf(low,outerhi+clearance-grip->initial.position.x+grip->half.x);
        for(unsigned i=first;i<first+parts;++i)
        {
            const sandbox3d_foos_actor* a=&l->actors[i];
            if(!valid_actor(l,a)||a->entity==l->ball.entity)return false;
            for(unsigned j=0;j<i;++j)if(l->actors[j].entity==a->entity)return false;
            if(i>=first+2U)
            {
                if(!near(a->initial.position.z,p.z)||!near(a->initial.position.y,p.y)||
                    p.y-a->half.y<l->surface.y||p.y-a->half.y>l->surface.y+2.f*l->radius)return false;
                low=fmaxf(low,xlo+clearance-a->initial.position.x+a->half.x);
                high=fminf(high,xhi-clearance-a->initial.position.x-a->half.x);
            }
        }
        if(!isfinite(low)||!isfinite(high)||low>=0.f||high<=0.f)return false;
        r->minimum[row]=low;r->maximum[row]=high;
    }
    return true;
}
static henka_result box(sandbox3d_foos_rules* r,unsigned i)
{
    henka_physics_body_desc d={0};d.type=HENKA_PHYSICS_BODY_STATIC;
    d.transform=henka_transform_identity();d.transform.position=r->layout.boxes[i].center;
    d.material=henka_physics_material_default();d.material.restitution=.45f;
    d.collider=henka_physics_collider_box(r->layout.boxes[i].extents);
    d.collider.layer=i>=7U?FOOS_GOAL_LAYER:FOOS_FIELD_LAYER;
    d.collider.mask=FOOS_BALL_LAYER;d.collider.is_trigger=i>=7U;
    henka_physics_body_id ignored=0;
    return henka_physics_body_create(r->world,&d,i>=7U?&r->goals[i-7U]:&ignored);
}
static henka_result actor(sandbox3d_foos_rules* r,unsigned i,bool figure)
{
    const sandbox3d_foos_actor* a=&r->layout.actors[i];
    henka_physics_body_desc d={0};d.type=HENKA_PHYSICS_BODY_KINEMATIC;
    d.transform=a->initial;d.linked_scene=r->layout.scene;d.linked_entity=a->entity;
    d.material=henka_physics_material_default();d.material.restitution=.4f;
    d.collider=figure?henka_physics_collider_oriented_box(a->half):henka_physics_collider_sphere(.005f);
    d.collider.layer=figure?FOOS_FIGURE_LAYER:FOOS_DECOR_LAYER;
    d.collider.mask=figure?FOOS_BALL_LAYER:0U;
    return henka_physics_body_create(r->world,&d,&r->actors[i]);
}
henka_result sandbox3d_foos_rules_create(const sandbox3d_foos_layout* l,sandbox3d_foos_rules* r)
{
    if(!r||r->world)return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_foos_rules next={0};
    if(!layout_valid(l,&next))return HENKA_ERROR_INVALID_ARGUMENT;
    next.layout=*l;
    henka_result result=henka_physics_world_create(&next.world);
    if(result==HENKA_SUCCESS)result=henka_physics_world_set_fixed_timestep(next.world,1.f/60.f);
    if(result==HENKA_SUCCESS)result=henka_physics_world_set_continuous_collision(next.world,true);
    if(result==HENKA_SUCCESS)result=henka_physics_world_set_angular_collision(next.world,true);
    for(unsigned i=0;i<SANDBOX3D_FOOS_BOXES&&result==HENKA_SUCCESS;++i)result=box(&next,i);
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS&&result==HENKA_SUCCESS;++row)
    {
        const unsigned first=sandbox3d_foos_row_first(row),parts=sandbox3d_foos_row_parts(row);
        for(unsigned i=0;i<parts&&result==HENKA_SUCCESS;++i)result=actor(&next,first+i,i>=2U);
    }
    if(result==HENKA_SUCCESS)
    {
        henka_physics_body_desc d={0};d.type=HENKA_PHYSICS_BODY_DYNAMIC;d.transform=l->ball.initial;
        d.mass=l->mass;d.linked_scene=l->scene;d.linked_entity=l->ball.entity;
        d.material=henka_physics_material_default();d.material.restitution=.35f;
        d.collider=henka_physics_collider_sphere(l->radius);d.collider.layer=FOOS_BALL_LAYER;
        d.collider.mask=FOOS_FIELD_LAYER|FOOS_GOAL_LAYER|FOOS_FIGURE_LAYER;
        result=henka_physics_body_create(next.world,&d,&next.ball);
    }
    if(result!=HENKA_SUCCESS){sandbox3d_foos_rules_destroy(&next);return result;}
    next.awaiting_serve=true;*r=next;return HENKA_SUCCESS;
}
void sandbox3d_foos_rules_destroy(sandbox3d_foos_rules* r)
{
    if(!r)return;
    henka_physics_world_destroy(r->world);*r=(sandbox3d_foos_rules){0};
}
static bool goal_contact(const sandbox3d_foos_rules* r,unsigned side)
{
    size_t n=0;const henka_physics_event* e=henka_physics_world_get_events(r->world,&n);
    for(size_t i=0;i<n;++i)
    {
        const henka_physics_contact c=e[i].contact;
        if((e[i].type==HENKA_PHYSICS_EVENT_TRIGGER_ENTER||e[i].type==HENKA_PHYSICS_EVENT_TRIGGER_STAY)&&
            ((c.body_a==r->ball&&c.body_b==r->goals[side])||(c.body_b==r->ball&&c.body_a==r->goals[side])))return true;
    }
    return false;
}
henka_result sandbox3d_foos_rules_tick(sandbox3d_foos_rules* r,unsigned row,henka_vec2 input)
{
    if(!r||!r->world||row>=SANDBOX3D_FOOS_ROWS||!isfinite(input.x)||!isfinite(input.y)||
        fabsf(input.x)>1.f||fabsf(input.y)>1.f)return HENKA_ERROR_INVALID_ARGUMENT;
    if(r->scores[0]==INT32_MAX||r->scores[1]==INT32_MAX)return HENKA_ERROR_LIMIT;
    const unsigned first=sandbox3d_foos_row_first(row),parts=sandbox3d_foos_row_parts(row);
    henka_physics_body_state s;
    henka_result result=henka_physics_body_get_state(r->world,r->actors[first],&s);
    if(result!=HENKA_SUCCESS)return result;
    const float dt=henka_physics_world_get_fixed_timestep(r->world);
    const float shift=s.transform.position.x-r->layout.actors[first].initial.position.x;
    const float vx=(clamp(shift+input.x*.75f*dt,r->minimum[row],r->maximum[row])-shift)/dt;
    const float omega=input.y*8.f;
    /* During the scored/out-of-play pause only an explicit serve may
       resume simulation. Retain the exact captured ball pose for saving. */
    if(r->awaiting_serve)return HENKA_SUCCESS;
    result=henka_physics_body_get_state(r->world,r->ball,&s);
    if(result!=HENKA_SUCCESS)return result;
    const henka_vec3 before=s.transform.position;
    henka_physics_kinematic_drive commands[SANDBOX3D_FOOS_ACTORS];
    for(unsigned i=0;i<SANDBOX3D_FOOS_ACTORS;++i)
    {
        const bool selected=i>=first&&i<first+parts;
        commands[i]=(henka_physics_kinematic_drive){r->actors[i],{selected?vx:0.f,0,0},{selected?omega:0.f,0,0}};
    }
    result=henka_physics_world_step_fixed_kinematic_drives(r->world,commands,SANDBOX3D_FOOS_ACTORS);
    bool yielded=false;
    /* A human drive yields to a tight contact. The original tick is
       atomic; retry only that measured failed request with all motors
       stopped, preserving actual ball velocity and collision authority. */
    if(result==HENKA_ERROR_LIMIT&&(vx!=0.f||omega!=0.f))
    {
        for(unsigned i=0;i<SANDBOX3D_FOOS_ACTORS;++i)
            commands[i]=(henka_physics_kinematic_drive){r->actors[i],{0,0,0},{0,0,0}};
        result=henka_physics_world_step_fixed_kinematic_drives(r->world,commands,SANDBOX3D_FOOS_ACTORS);
        yielded=result==HENKA_SUCCESS;
    }
    if(result!=HENKA_SUCCESS)return result;
    r->yielded=yielded;
    result=henka_physics_body_get_state(r->world,r->ball,&s);
    if(result!=HENKA_SUCCESS)return result;
    const henka_vec3 p=s.transform.position,o=r->layout.surface;
    for(unsigned side=0;side<2U;++side)
    {
        const henka_bounds g=r->layout.boxes[side+7U];
        const float sign=side?1.f:-1.f,radius=r->layout.radius;
        /* Count the outward crossing exactly once, with the whole sphere
           fitting through the measured mouth. A ball first crossing high
           and dropping into the sensor from outside earns no late goal. */
        const float plane=r->layout.half.y+radius;
        const float z0=sign*(before.z-o.z),z1=sign*(p.z-o.z);
        if(z0<plane&&z1>=plane&&z1>z0&&goal_contact(r,side))
        {
            const float fraction=(plane-z0)/(z1-z0);
            const float x=before.x+(p.x-before.x)*fraction;
            const float y=before.y+(p.y-before.y)*fraction;
            if(fabsf(x-g.center.x)+radius<=g.extents.x&&
                y-radius>=g.center.y-g.extents.y&&y+radius<=g.center.y+g.extents.y)
            {
                ++r->scores[side];r->awaiting_serve=true;return HENKA_SUCCESS;
            }
        }
    }
    /* A ball that escapes the physical enclosure is dead, not a goal.
       Do not teleport it in the running tick; explicit serve resets it. */
    if(fabsf(p.x-o.x)>r->layout.half.x+r->layout.radius||
        fabsf(p.z-o.z)>r->layout.half.y+4.f*r->layout.radius||p.y<o.y-r->layout.radius)
        r->awaiting_serve=true;
    return HENKA_SUCCESS;
}
henka_result sandbox3d_foos_rules_serve(sandbox3d_foos_rules* r)
{
    if(!r||!r->world||!r->awaiting_serve)return HENKA_ERROR_INVALID_STATE;
    /* Restore the table to its authored legal serve pose, not an arbitrary
       player position inside the last movement envelope. Scores survive. */
    henka_result result=henka_physics_world_reset(r->world);
    if(result==HENKA_SUCCESS)result=henka_physics_body_apply_impulse(r->world,r->ball,
        (henka_vec3){0,0,-r->layout.mass*.35f});
    if(result==HENKA_SUCCESS){r->awaiting_serve=false;r->yielded=false;}
    return result;
}
henka_result sandbox3d_foos_rules_reset(sandbox3d_foos_rules* r)
{
    if(!r||!r->world)return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_physics_world_reset(r->world);
    if(result==HENKA_SUCCESS){r->scores[0]=r->scores[1]=0U;r->awaiting_serve=true;r->yielded=false;}
    return result;
}
henka_result sandbox3d_foos_rules_get_state(const sandbox3d_foos_rules* r,sandbox3d_foos_state* out)
{
    if(!r||!r->world||!out)return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_foos_state s={0};henka_physics_body_state b;
    henka_result result=henka_physics_body_get_state(r->world,r->ball,&b);
    if(result!=HENKA_SUCCESS)return result;
    s.ball=b.transform;s.ball_velocity=b.linear_velocity;s.ball_angular=b.angular_velocity;
    s.scores[0]=r->scores[0];s.scores[1]=r->scores[1];s.awaiting_serve=r->awaiting_serve;s.yielded=r->yielded;
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS;++row)
    {
        const unsigned i=sandbox3d_foos_row_first(row);
        result=henka_physics_body_get_state(r->world,r->actors[i],&b);if(result!=HENKA_SUCCESS)return result;
        const henka_transform a=r->layout.actors[i].initial;
        const henka_quat inv={-a.rotation.x,-a.rotation.y,-a.rotation.z,a.rotation.w};
        const henka_quat q=henka_quat_multiply(b.transform.rotation,inv);
        s.shifts[row]=b.transform.position.x-a.position.x;
        s.angles[row]=2.f*atan2f(q.x,q.w);
    }
    *out=s;return HENKA_SUCCESS;
}

henka_result sandbox3d_foos_rules_restore(sandbox3d_foos_rules* r,const sandbox3d_foos_state* s)
{
    if(!r||!r->world||!s||!r->awaiting_serve||r->scores[0]||r->scores[1])
        return HENKA_ERROR_INVALID_STATE;
    const henka_vec3 o=r->layout.surface,p=s->ball.position;
    const float radius=r->layout.radius;
    const henka_quat q=s->ball.rotation;
    const float norm=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
    const float extent=hypotf(r->layout.half.x,r->layout.half.y);
    const float dt=henka_physics_world_get_fixed_timestep(r->world);
    const float speed=hypotf(hypotf(s->ball_velocity.x,s->ball_velocity.y),s->ball_velocity.z);
    const float spin=hypotf(hypotf(s->ball_angular.x,s->ball_angular.y),s->ball_angular.z);
    /* Admit finite saved states that fit their measured table and fixed-tick
       scale. A corrupt save cannot drive a body across an entire table or
       through an unrepresentable angular arc in one tick. */
    if(!finite_vec(p)||!finite_vec(s->ball_velocity)||!finite_vec(s->ball_angular)||
        !isfinite(norm)||!near(norm,1.f)||!near(s->ball.scale.x,1.f)||!near(s->ball.scale.y,1.f)||!near(s->ball.scale.z,1.f)||
        fabsf(p.x-o.x)>r->layout.half.x+2.f*radius||fabsf(p.z-o.z)>r->layout.half.y+6.f*radius||
        p.y<o.y-2.f*radius||p.y>o.y+2.f*extent||
        !isfinite(speed)||speed*dt>2.f*extent||!isfinite(spin)||spin*radius*dt>2.f*extent||
        s->scores[0]>INT32_MAX||s->scores[1]>INT32_MAX)return HENKA_ERROR_INVALID_ARGUMENT;
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS;++row)
        if(!isfinite(s->shifts[row])||!isfinite(s->angles[row])||
            s->shifts[row]<r->minimum[row]-.00001f||s->shifts[row]>r->maximum[row]+.00001f||
            fabsf(s->angles[row])>6.283186f)return HENKA_ERROR_INVALID_ARGUMENT;
    henka_result result=HENKA_SUCCESS;
    for(unsigned row=0;row<SANDBOX3D_FOOS_ROWS&&result==HENKA_SUCCESS;++row)
    {
        const unsigned first=sandbox3d_foos_row_first(row),parts=sandbox3d_foos_row_parts(row);
        const henka_quat delta=henka_quat_from_axis_angle((henka_vec3){1,0,0},s->angles[row]);
        for(unsigned j=first;j<first+parts&&result==HENKA_SUCCESS;++j)
        {
            henka_transform t=r->layout.actors[j].initial;t.position.x+=s->shifts[row];
            t.rotation=henka_quat_multiply(delta,t.rotation);
            result=henka_physics_body_set_transform(r->world,r->actors[j],t,true);
        }
    }
    if(result==HENKA_SUCCESS)result=henka_physics_body_set_transform(r->world,r->ball,s->ball,true);
    if(result==HENKA_SUCCESS)result=henka_physics_body_set_linear_velocity(r->world,r->ball,s->ball_velocity);
    if(result==HENKA_SUCCESS)result=henka_physics_body_set_angular_velocity(r->world,r->ball,s->ball_angular);
    if(result==HENKA_SUCCESS)
    {
        r->scores[0]=s->scores[0];r->scores[1]=s->scores[1];r->awaiting_serve=s->awaiting_serve;r->yielded=false;
    }
    return result;
}
