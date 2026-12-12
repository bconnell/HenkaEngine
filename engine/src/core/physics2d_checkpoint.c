#include <henka/physics2d_world.h>
#include <float.h>
#include <limits.h>
#include <math.h>
#include <string.h>

_Static_assert(CHAR_BIT==8 && sizeof(float)==4 && FLT_RADIX==2 &&
    FLT_MANT_DIG==24 && FLT_MAX_EXP==128,"H2PW requires IEEE binary32");

#define H2PW_MAGIC UINT32_C(0x57503248)
#define H2PW_HEADER_BYTES 68U
#define H2PW_BODY_BYTES 156U
#define H2PW_JOINT_BYTES 84U
#define H2PW_CONTACT_BYTES 20U
#define H2PW_EVENT_BYTES 24U
#define H2PW_WARM_BYTES 100U
#define H2PW_V2_EXTRA_BYTES 12U

typedef struct checkpoint_stream {
    const unsigned char* input;
    unsigned char* output;
    size_t size,position;
} checkpoint_stream;

static bool transfer_u32(checkpoint_stream* stream,uint32_t* value)
{
    unsigned char* dst;
    const unsigned char* src;
    if (stream->position>stream->size || stream->size-stream->position<4U) return false;
    if (stream->input)
    {
        src=stream->input+stream->position;
        *value=(uint32_t)src[0]|((uint32_t)src[1]<<8U)|((uint32_t)src[2]<<16U)|((uint32_t)src[3]<<24U);
    }
    else if (stream->output)
    {
        dst=stream->output+stream->position;
        for (unsigned int i=0U;i<4U;++i) dst[i]=(unsigned char)(*value>>(8U*i));
    }
    stream->position+=4U;
    return true;
}
static bool transfer_u64(checkpoint_stream* stream,uint64_t* value)
{
    uint32_t low=0U,high=0U;
    if (!stream->input) { low=(uint32_t)*value; high=(uint32_t)(*value>>32U); }
    if (!transfer_u32(stream,&low) || !transfer_u32(stream,&high)) return false;
    if (stream->input) *value=(uint64_t)low|((uint64_t)high<<32U);
    return true;
}
static bool transfer_f32(checkpoint_stream* stream,float* value,bool active)
{
    uint32_t bits=0U;
    if (!stream->input && active)
    {
        if (!isfinite(*value)) return false;
        memcpy(&bits,value,sizeof(bits));
    }
    if (!transfer_u32(stream,&bits)) return false;
    if (stream->input)
    {
        if (!active && bits!=0U) return false;
        memcpy(value,&bits,sizeof(bits));
        if (!isfinite(*value)) return false;
    }
    return true;
}
static bool transfer_vec(checkpoint_stream* stream,henka_vec2* value,bool active)
{
    return transfer_f32(stream,&value->x,active) && transfer_f32(stream,&value->y,active);
}
static bool transfer_bool(checkpoint_stream* stream,bool* value,bool active)
{
    uint32_t bits=0U;
    if (!stream->input && active) bits=*value ? 1U : 0U;
    if (!transfer_u32(stream,&bits) || bits>1U || (!active && bits)) return false;
    if (stream->input) *value=bits!=0U;
    return true;
}
static bool transfer_config(checkpoint_stream* stream,henka_world2d_config* c)
{
    return transfer_vec(stream,&c->gravity,true) &&
        transfer_f32(stream,&c->dt,true) && transfer_f32(stream,&c->bounce_threshold,true) &&
        transfer_f32(stream,&c->sleep_linear,true) && transfer_f32(stream,&c->sleep_angular,true) &&
        transfer_u32(stream,&c->substeps) && transfer_u32(stream,&c->iterations) &&
        transfer_u32(stream,&c->sleep_ticks);
}
static bool transfer_body(checkpoint_stream* stream,henka_world2d_body* b,uint32_t version)
{
    uint32_t kind=0U,count=0U,flags=0U;
    bool polygon;
    if (!stream->input)
    {
        kind=(uint32_t)b->shape.kind;
        count=b->shape.vertex_count;
        flags=(b->trigger ? 1U : 0U)|(b->asleep ? 2U : 0U)|(b->kinematic ? 4U : 0U)|(b->one_way ? 8U : 0U);
    }
    if (!transfer_u64(stream,&b->id) || !transfer_vec(stream,&b->position,true) ||
        !transfer_vec(stream,&b->velocity,true) || !transfer_f32(stream,&b->angle,true) ||
        !transfer_f32(stream,&b->angular_velocity,true) || !transfer_u32(stream,&kind) ||
        kind>(uint32_t)HENKA_WORLD2D_POLYGON) return false;
    polygon=kind==(uint32_t)HENKA_WORLD2D_POLYGON;
    if (!transfer_f32(stream,&b->shape.radius,!polygon) || !transfer_u32(stream,&count) ||
        count>HENKA_WORLD2D_MAX_VERTICES || (polygon ? count<3U : count!=0U)) return false;
    if (stream->input) { b->shape.kind=(henka_world2d_shape_kind)kind; b->shape.vertex_count=count; }
    for (size_t i=0U;i<HENKA_WORLD2D_MAX_VERTICES;++i)
        if (!transfer_vec(stream,&b->shape.vertices[i],polygon && i<count)) return false;
    if (!transfer_f32(stream,&b->inverse_mass,true) || !transfer_f32(stream,&b->inverse_inertia,true) ||
        !transfer_f32(stream,&b->restitution,true) || !transfer_f32(stream,&b->friction,true) ||
        !transfer_f32(stream,&b->gravity_scale,true) || !transfer_u32(stream,&b->layer) ||
        !transfer_u32(stream,&b->mask) || !transfer_u32(stream,&b->quiet_ticks) ||
        !transfer_u32(stream,&flags) || flags>(version>=4U?15U:version>=3U?7U:3U) ||
        !transfer_vec(stream,&b->force,true) || !transfer_f32(stream,&b->torque,true)) return false;
    if (stream->input) { b->trigger=(flags&1U)!=0U; b->asleep=(flags&2U)!=0U; b->kinematic=(flags&4U)!=0U; b->one_way=(flags&8U)!=0U; }
    return true;
}
static bool transfer_joint(checkpoint_stream* stream,henka_world2d_joint* j)
{
    uint32_t kind=0U;
    bool revolute,prismatic,distance;
    /* Kind precedes its optional fields in the wire layout. */
    if (!stream->input) kind=(uint32_t)j->kind;
    if (!transfer_u64(stream,&j->id) || !transfer_u64(stream,&j->first_id) ||
        !transfer_u64(stream,&j->second_id) || !transfer_vec(stream,&j->first_anchor,true) ||
        !transfer_vec(stream,&j->second_anchor,true) || !transfer_u32(stream,&kind) ||
        kind>(uint32_t)HENKA_WORLD2D_PRISMATIC) return false;
    revolute=kind==(uint32_t)HENKA_WORLD2D_REVOLUTE;
    prismatic=kind==(uint32_t)HENKA_WORLD2D_PRISMATIC;
    distance=kind==(uint32_t)HENKA_WORLD2D_DISTANCE;
    if (stream->input) j->kind=(henka_world2d_joint_kind)kind;
    return transfer_f32(stream,&j->min_distance,distance||prismatic) &&
        transfer_f32(stream,&j->max_distance,distance||prismatic) &&
        transfer_vec(stream,&j->local_axis,prismatic) &&
        transfer_f32(stream,&j->reference_angle,!distance) &&
        transfer_bool(stream,&j->angle_limit,revolute) &&
        transfer_f32(stream,&j->min_angle,revolute && j->angle_limit) &&
        transfer_f32(stream,&j->max_angle,revolute && j->angle_limit) &&
        transfer_f32(stream,&j->motor_speed,revolute) &&
        transfer_f32(stream,&j->max_motor_torque,revolute);
}
static bool transfer_contact(checkpoint_stream* stream,henka_world2d_contact* c)
{
    return transfer_u64(stream,&c->first_id) && transfer_u64(stream,&c->second_id) &&
        transfer_bool(stream,&c->trigger,true);
}
static bool transfer_event(checkpoint_stream* stream,henka_world2d_event* e)
{
    uint32_t kind=0U;
    if (!stream->input) kind=(uint32_t)e->kind;
    if (!transfer_contact(stream,&e->contact) || !transfer_u32(stream,&kind) ||
        kind>(uint32_t)HENKA_WORLD2D_END) return false;
    if (stream->input) e->kind=(henka_world2d_event_kind)kind;
    return true;
}
static bool transfer_warm(checkpoint_stream* stream,henka_world2d_warm_contact* p)
{
    if (!transfer_u64(stream,&p->first_id) || !transfer_u64(stream,&p->second_id) ||
        !transfer_vec(stream,&p->normal,true) || !transfer_u32(stream,&p->point_count) ||
        p->point_count<1U || p->point_count>2U) return false;
    for (size_t i=0U;i<2U;++i)
        if (!transfer_vec(stream,&p->first_local[i],i<p->point_count) ||
            !transfer_vec(stream,&p->second_local[i],i<p->point_count) ||
            !transfer_f32(stream,&p->normal_impulse[i],i<p->point_count) ||
            !transfer_f32(stream,&p->tangent_impulse[i],i<p->point_count)) return false;
    return transfer_f32(stream,&p->first_inverse_mass,true) &&
        transfer_f32(stream,&p->second_inverse_mass,true) &&
        transfer_f32(stream,&p->first_inverse_inertia,true) &&
        transfer_f32(stream,&p->second_inverse_inertia,true) &&
        transfer_f32(stream,&p->first_friction,true) &&
        transfer_f32(stream,&p->second_friction,true);
}
static size_t checkpoint_size(uint32_t version,size_t bodies,size_t joints,size_t contacts,size_t events,size_t warm)
{
    return H2PW_HEADER_BYTES+H2PW_BODY_BYTES*bodies+H2PW_JOINT_BYTES*joints+
        H2PW_CONTACT_BYTES*contacts+H2PW_EVENT_BYTES*events+4U+
        (version>=2U ? H2PW_V2_EXTRA_BYTES+H2PW_WARM_BYTES*warm : 0U);
}
static bool transfer_header(checkpoint_stream* stream,uint32_t* version,uint32_t counts[4],uint64_t* tick,
    henka_world2d_config* config)
{
    uint32_t magic=H2PW_MAGIC;
    if (!transfer_u32(stream,&magic) || !transfer_u32(stream,version) ||
        magic!=H2PW_MAGIC || (*version<1U || *version>HENKA_WORLD2D_CHECKPOINT_VERSION)) return false;
    for (size_t i=0U;i<4U;++i)
        if (!transfer_u32(stream,&counts[i])) return false;
    return transfer_u64(stream,tick) && transfer_config(stream,config) &&
        stream->position==H2PW_HEADER_BYTES;
}
static uint32_t checkpoint_crc(const unsigned char* bytes,size_t size)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0U;i<size;++i)
    {
        crc^=(uint32_t)bytes[i];
        for (unsigned int bit=0U;bit<8U;++bit)
            crc=(crc>>1U)^((crc&1U) ? UINT32_C(0xedb88320) : 0U);
    }
    return ~crc;
}
static bool encode_records(checkpoint_stream* stream,const henka_world2d* w,const henka_world2d_config* c)
{
    uint32_t counts[4]={(uint32_t)w->body_count,(uint32_t)w->joint_count,
        (uint32_t)w->contact_count,(uint32_t)w->event_count};
    uint64_t tick=w->tick;
    henka_world2d_config config=*c;
    uint32_t version=HENKA_WORLD2D_CHECKPOINT_VERSION,warm=(uint32_t)w->warm_count;
    bool enabled=w->warm_enabled;
    float warm_dt=w->warm_dt;
    if (!transfer_header(stream,&version,counts,&tick,&config) ||
        !transfer_bool(stream,&enabled,true) || !transfer_u32(stream,&warm) ||
        !transfer_f32(stream,&warm_dt,true)) return false;
    for (size_t i=0U;i<w->body_count;++i)
    { henka_world2d_body body=w->bodies[i]; if (!transfer_body(stream,&body,version)) return false; }
    for (size_t i=0U;i<w->joint_count;++i)
    { henka_world2d_joint joint=w->joints[i]; if (!transfer_joint(stream,&joint)) return false; }
    for (size_t i=0U;i<w->contact_count;++i)
    { henka_world2d_contact contact=w->contacts[i]; if (!transfer_contact(stream,&contact)) return false; }
    for (size_t i=0U;i<w->event_count;++i)
    { henka_world2d_event event=w->events[i]; if (!transfer_event(stream,&event)) return false; }
    for (size_t i=0U;i<w->warm_count;++i)
    { henka_world2d_warm_contact entry=w->warm_contacts[i]; if (!transfer_warm(stream,&entry)) return false; }
    return true;
}
henka_result henka_world2d_checkpoint_encode(const henka_world2d* w,
    const henka_world2d_config* config,void* bytes,size_t capacity,size_t* required)
{
    checkpoint_stream stream={0};
    size_t size;
    uint32_t crc;
    if (!required || (!bytes && capacity) || henka_world2d_validate(w,config)!=HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    size=checkpoint_size(HENKA_WORLD2D_CHECKPOINT_VERSION,w->body_count,w->joint_count,w->contact_count,w->event_count,w->warm_count);
    stream.size=size-4U;
    /* Dry-run all records before exposing any output byte. */
    if (!encode_records(&stream,w,config) || stream.position!=stream.size)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *required=size;
    if (!bytes) return HENKA_SUCCESS;
    if (capacity<size) return HENKA_ERROR_LIMIT;
    stream.position=0U; stream.output=bytes;
    if (!encode_records(&stream,w,config)) return HENKA_ERROR_INVALID_ARGUMENT;
    crc=checkpoint_crc(stream.output,stream.position);
    stream.size=size;
    if (!transfer_u32(&stream,&crc)) return HENKA_ERROR_LIMIT;
    return HENKA_SUCCESS;
}
henka_result henka_world2d_checkpoint_decode(const void* bytes,size_t size,
    henka_world2d* world,henka_world2d* scratch,henka_world2d_config* config)
{
    checkpoint_stream stream={0};
    uint32_t counts[4]={0},crc=0,version=0,warm=0;
    bool enabled=false;
    float warm_dt=0.0f;
    uint64_t tick=0U;
    henka_world2d_config candidate={0};
    if (!bytes || !world || !scratch || world==scratch || !config)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (size<H2PW_HEADER_BYTES+4U || size>HENKA_WORLD2D_CHECKPOINT_MAX_BYTES)
        return HENKA_ERROR_ASSET_SOURCE;
    stream.input=bytes; stream.size=size; stream.position=size-4U;
    if (!transfer_u32(&stream,&crc) || crc!=checkpoint_crc(stream.input,size-4U))
        return HENKA_ERROR_ASSET_SOURCE;
    stream.position=0U; stream.size=size-4U;
    if (!transfer_header(&stream,&version,counts,&tick,&candidate) ||
        counts[0]>HENKA_WORLD2D_MAX_BODIES || counts[1]>HENKA_WORLD2D_MAX_JOINTS ||
        counts[2]>HENKA_WORLD2D_MAX_CONTACTS || counts[3]>HENKA_WORLD2D_MAX_EVENTS)
        return HENKA_ERROR_ASSET_SOURCE;
    if (version>=2U && (!transfer_bool(&stream,&enabled,true) || !transfer_u32(&stream,&warm) ||
        !transfer_f32(&stream,&warm_dt,true) || warm>HENKA_WORLD2D_MAX_WARM_CONTACTS))
        return HENKA_ERROR_ASSET_SOURCE;
    if (checkpoint_size(version,counts[0],counts[1],counts[2],counts[3],warm)!=size)
        return HENKA_ERROR_ASSET_SOURCE;
    memset(scratch,0,sizeof(*scratch));
    scratch->body_count=counts[0]; scratch->joint_count=counts[1];
    scratch->contact_count=counts[2]; scratch->event_count=counts[3]; scratch->tick=tick;
    scratch->warm_enabled=enabled; scratch->warm_count=warm; scratch->warm_dt=warm_dt;
    for (size_t i=0U;i<scratch->body_count;++i)
        if (!transfer_body(&stream,&scratch->bodies[i],version)) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<scratch->joint_count;++i)
        if (!transfer_joint(&stream,&scratch->joints[i])) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<scratch->contact_count;++i)
        if (!transfer_contact(&stream,&scratch->contacts[i])) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<scratch->event_count;++i)
        if (!transfer_event(&stream,&scratch->events[i])) return HENKA_ERROR_ASSET_SOURCE;
    for (size_t i=0U;i<scratch->warm_count;++i)
        if (!transfer_warm(&stream,&scratch->warm_contacts[i])) return HENKA_ERROR_ASSET_SOURCE;
    if (stream.position!=stream.size || henka_world2d_validate(scratch,&candidate)!=HENKA_SUCCESS)
        return HENKA_ERROR_ASSET_SOURCE;
    *world=*scratch; *config=candidate;
    return HENKA_SUCCESS;
}
