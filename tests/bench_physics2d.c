#include <henka/physics2d_world.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

static henka_world2d world,scratch;
static henka_world2d_body body(uint64_t id,float x,float y)
{
    henka_world2d_body b={0};
    b.id=id; b.position=(henka_vec2){x,y}; b.shape.radius=0.5f;
    b.inverse_mass=b.inverse_inertia=1.0f; b.layer=b.mask=1; b.gravity_scale=1;
    return b;
}
static int run(const char* name,const henka_world2d_config* c,unsigned int ticks)
{
    clock_t start=clock(),end;
    for (unsigned int i=0U;i<ticks;++i)
    {
        henka_result r=henka_world2d_step(&world,&scratch,c);
        if (r!=HENKA_SUCCESS) { fprintf(stderr,"%s: failed tick %u result %d\n",name,i,(int)r); return 1; }
    }
    end=clock();
    if (start==(clock_t)-1 || end==(clock_t)-1 || end<start) return 1;
    printf("%s: bodies=%zu ticks=%u contacts=%zu warm=%zu cpu_ms_per_tick=%.6f\n",
        name,world.body_count,ticks,world.contact_count,world.warm_count,
        1000.0*(double)(end-start)/(double)CLOCKS_PER_SEC/(double)ticks);
    return 0;
}
int main(void)
{
    henka_world2d_config c={{0,0},0.01f,0.5f,0.01f,0.01f,1,4,0};
    memset(&world,0,sizeof(world)); world.body_count=HENKA_WORLD2D_MAX_BODIES;
    for (size_t i=0U;i<world.body_count;++i)
        world.bodies[i]=body((uint64_t)i+1U,(float)i*10,0);
    if (run("sparse", &c,1000U)) return 1;
    for (size_t i=0U;i<world.body_count;++i)
    {
        world.bodies[i]=body((uint64_t)i+1U,0,0);
        world.bodies[i].inverse_mass=world.bodies[i].inverse_inertia=0;
        world.bodies[i].trigger=true;
    }
    c.iterations=1;
    if (run("dense-triggers",&c,100U)) return 1;
    for (unsigned int warm=0U;warm<2U;++warm)
    {
        memset(&world,0,sizeof(world)); world.body_count=3;
        world.bodies[0]=body(1,0,-1);
        world.bodies[0].inverse_mass=world.bodies[0].inverse_inertia=0;
        if (henka_world2d_box((henka_vec2){10,1},&world.bodies[0].shape)!=HENKA_SUCCESS) return 1;
        world.bodies[1]=body(2,0,0.5f); world.bodies[2]=body(3,0,1.5f);
        c.gravity.y=-10; c.iterations=12;
        if (henka_world2d_set_warm_start(&world,warm!=0U)!=HENKA_SUCCESS ||
            run(warm ? "resting-warm" : "resting-cold",&c,1000U)) return 1;
    }
    return 0;
}
