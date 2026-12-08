#include <henka/physics2d_world.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"checkpoint line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)
static henka_world2d world,decoded,scratch,saved;
static unsigned char bytes[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES],again[HENKA_WORLD2D_CHECKPOINT_MAX_BYTES];
static henka_world2d_body circle(uint64_t id,float x)
{
    henka_world2d_body b={0};
    b.id=id; b.position.x=x; b.shape.kind=HENKA_WORLD2D_CIRCLE; b.shape.radius=0.5f;
    b.inverse_mass=b.inverse_inertia=1.0f; b.layer=b.mask=1U; b.gravity_scale=1.0f;
    return b;
}
/* Independently regenerate the CRC after semantic mutations. */
static void repair_crc(unsigned char* data,size_t n)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0U;i<n-4U;++i)
    {
        crc^=data[i];
        for (unsigned int b=0U;b<8U;++b)
            crc=(crc>>1U)^((crc&1U) ? UINT32_C(0xedb88320) : 0U);
    }
    crc=~crc;
    for (unsigned int i=0U;i<4U;++i) data[n-4U+i]=(unsigned char)(crc>>(8U*i));
}
int main(void)
{
    henka_world2d_config c={{0,0},0.01f,0.5f,0.01f,0.01f,2,8,0},restored={0},old;
    size_t n,m;
    /* Empty fixture has a fixed versioned layout. */
    OK(henka_world2d_checkpoint_encode(&world,&c,NULL,0,&n));
    CHECK(n==84U);
    OK(henka_world2d_checkpoint_encode(&world,&c,bytes,sizeof(bytes),&n));
    CHECK(memcmp(bytes,"H2PW",4)==0 && bytes[4]==2U);
    OK(henka_world2d_checkpoint_decode(bytes,n,&decoded,&scratch,&restored));
    CHECK(decoded.tick==0U && decoded.body_count==0U && restored.dt==c.dt);
    /* Version 1 empty snapshot, constructed independently from the v2
     * fixed header (remove the warm-start extension and recompute CRC). */
    memcpy(again,bytes,68U); again[4]=1U;
    repair_crc(again,72U);
    OK(henka_world2d_checkpoint_decode(again,72U,&decoded,&scratch,&restored));
    CHECK(!decoded.warm_enabled && decoded.warm_count==0U);
    world.body_count=3; world.joint_count=1;
    world.bodies[0]=circle(1,0); world.bodies[0].trigger=true;
    world.bodies[1]=circle(2,0.6f); world.bodies[2]=circle(3,3);
    OK(henka_world2d_box((henka_vec2){0.5f,0.6f},&world.bodies[2].shape));
    world.joints[0]=(henka_world2d_joint){.id=10,.first_id=2,.second_id=3,.min_distance=2.4f,.max_distance=2.4f};
    /* Ignored fields are deliberately dirty; no stale bytes on disk. */
    world.bodies[0].shape.vertices[7].x=NAN;
    world.bodies[2].shape.radius=NAN;
    world.joints[0].motor_speed=NAN;
    OK(henka_world2d_step(&world,&scratch,&c));
    CHECK(world.tick==1U && world.contact_count==1U && world.event_count==1U);
    OK(henka_world2d_add_force(&world,2,(henka_vec2){1,0},(henka_vec2){0,0}));
    OK(henka_world2d_checkpoint_encode(&world,&c,NULL,0,&n));
    memset(bytes,0xa5,sizeof(bytes));
    CHECK(henka_world2d_checkpoint_encode(&world,&c,bytes,n-1U,&m)==HENKA_ERROR_LIMIT && m==n);
    for (size_t i=0U;i<n;++i) CHECK(bytes[i]==0xa5U);
    OK(henka_world2d_checkpoint_encode(&world,&c,bytes,sizeof(bytes),&n));
    OK(henka_world2d_checkpoint_decode(bytes,n,&decoded,&scratch,&restored));
    CHECK(decoded.body_count==3U && decoded.tick==1U && decoded.bodies[1].force.x==1.0f);
    CHECK(decoded.bodies[0].shape.vertices[7].x==0.0f &&
        decoded.bodies[2].shape.radius==0.0f && decoded.joints[0].motor_speed==0.0f);
    OK(henka_world2d_checkpoint_encode(&decoded,&restored,again,sizeof(again),&m));
    CHECK(m==n && memcmp(bytes,again,n)==0);
    saved=decoded; old=restored;
    for (size_t i=0U;i<n;++i)
        CHECK(henka_world2d_checkpoint_decode(bytes,i,&decoded,&scratch,&restored)==HENKA_ERROR_ASSET_SOURCE);
    CHECK(memcmp(&saved,&decoded,sizeof(saved))==0 && memcmp(&old,&restored,sizeof(old))==0);
    /* Every one-bit mutation is detected, including the CRC itself. */
    for (size_t i=0U;i<n;++i)
    {
        bytes[i]^=1U;
        CHECK(henka_world2d_checkpoint_decode(bytes,n,&decoded,&scratch,&restored)==HENKA_ERROR_ASSET_SOURCE);
        bytes[i]^=1U;
    }
    CHECK(memcmp(&saved,&decoded,sizeof(saved))==0 && memcmp(&old,&restored,sizeof(old))==0);
    /* Valid CRC is not authorization: malformed version/count/shape or
     * duplicate stable ID must still fail the semantic preflight. */
    const size_t offsets[]={4U,8U,80U+32U,80U+156U};
    for (size_t i=0U;i<sizeof(offsets)/sizeof(offsets[0]);++i)
    {
        memcpy(again,bytes,n);
        again[offsets[i]]=0xffU;
        if (i==3U) memcpy(again+80U+156U,again+80U,8U);
        repair_crc(again,n);
        CHECK(henka_world2d_checkpoint_decode(again,n,&decoded,&scratch,&restored)==HENKA_ERROR_ASSET_SOURCE);
        CHECK(memcmp(&saved,&decoded,sizeof(saved))==0 && memcmp(&old,&restored,sizeof(old))==0);
    }
    /* Replay from decoded state must produce identical canonical bytes. */
    for (unsigned int i=0U;i<20U;++i)
    {
        OK(henka_world2d_step(&world,&scratch,&c));
        OK(henka_world2d_step(&decoded,&scratch,&restored));
        OK(henka_world2d_checkpoint_encode(&world,&c,bytes,sizeof(bytes),&n));
        OK(henka_world2d_checkpoint_encode(&decoded,&restored,again,sizeof(again),&m));
        CHECK(n==m && memcmp(bytes,again,n)==0);
    }
    /* Fill every event record with a valid two-phase ID replacement
     * history. Maximum body/joint capacities are tested together with
     * maximal contact and event tables. */
    memset(&world,0,sizeof(world)); world.body_count=HENKA_WORLD2D_MAX_BODIES;
    for (size_t i=0U;i<world.body_count;++i) world.bodies[i]=circle((uint64_t)i+65U,0);
    world.joint_count=HENKA_WORLD2D_MAX_JOINTS;
    for (size_t i=0U;i<world.joint_count;++i)
        world.joints[i]=(henka_world2d_joint){.id=(uint64_t)i+1U,.first_id=65U,.second_id=66U};
    for (size_t i=0U;i<world.body_count;++i)
        for (size_t j=i+1U;j<world.body_count;++j)
        {
            henka_world2d_contact past={(uint64_t)i+1U,(uint64_t)j+1U,true};
            world.events[world.event_count++]=(henka_world2d_event){past,HENKA_WORLD2D_END};
        }
    for (size_t i=0U;i<world.body_count;++i)
        for (size_t j=i+1U;j<world.body_count;++j)
        {
            henka_world2d_contact contact={world.bodies[i].id,world.bodies[j].id,false};
            world.contacts[world.contact_count++]=contact;
            world.events[world.event_count++]=(henka_world2d_event){contact,HENKA_WORLD2D_BEGIN};
        }
    OK(henka_world2d_set_warm_start(&world,true));
    world.warm_dt=c.dt/(float)c.substeps;
    /* Canonical synthetic cache fills the independent record budget. */
    for (size_t i=0U;i<HENKA_WORLD2D_MAX_WARM_CONTACTS;++i)
    {
        henka_world2d_contact contact=world.contacts[i];
        henka_world2d_warm_contact p={0};
        p.first_id=contact.first_id; p.second_id=contact.second_id;
        p.normal=(henka_vec2){1,0}; p.point_count=1;
        p.first_inverse_mass=p.second_inverse_mass=1.0f;
        p.first_inverse_inertia=p.second_inverse_inertia=1.0f;
        p.normal_impulse[0]=0.01f;
        world.warm_contacts[world.warm_count++]=p;
    }
    OK(henka_world2d_checkpoint_encode(&world,&c,bytes,sizeof(bytes),&n));
    CHECK(n==HENKA_WORLD2D_CHECKPOINT_MAX_BYTES);
    OK(henka_world2d_checkpoint_decode(bytes,n,&decoded,&scratch,&restored));
    CHECK(decoded.event_count==HENKA_WORLD2D_MAX_EVENTS && decoded.warm_count==HENKA_WORLD2D_MAX_WARM_CONTACTS);
    OK(henka_world2d_checkpoint_encode(&decoded,&restored,again,sizeof(again),&m));
    CHECK(n==m && memcmp(bytes,again,n)==0);
    puts("H2PW checkpoint capacity, corruption, semantic validation and deterministic replay passed");
    return 0;
}
