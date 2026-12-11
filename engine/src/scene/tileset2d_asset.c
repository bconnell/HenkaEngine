#include <henka/tileset2d_asset.h>
#include <string.h>

#define HEADER 40U
#define COLLISION 12U
#define RULE 20U
static uint64_t get(const unsigned char* p,unsigned int n)
{
    uint64_t v=0U;
    for (unsigned int i=0U;i<n;++i) v|=(uint64_t)p[i]<<(8U*i);
    return v;
}
static void put(unsigned char* p,uint64_t v,unsigned int n)
{
    for (unsigned int i=0U;i<n;++i) p[i]=(unsigned char)(v>>(8U*i));
}
static uint32_t checksum(const unsigned char* p,size_t n)
{
    uint32_t crc=UINT32_MAX;
    for (size_t i=0U;i<n;++i)
    {
        crc^=p[i];
        for (unsigned int j=0U;j<8U;++j)
            crc=(crc>>1U)^((crc&1U)?UINT32_C(0xedb88320):0U);
    }
    return ~crc;
}
static bool disjoint(const void* const* addresses,const size_t* sizes,size_t count)
{
    for (size_t i=0U;i<count;++i)
        for (size_t j=i+1U;j<count;++j)
        {
            const uintptr_t x=(uintptr_t)addresses[i],y=(uintptr_t)addresses[j];
            if (sizes[i] && sizes[j] && (x<=y?y-x<sizes[i]:x-y<sizes[j])) return false;
        }
    return true;
}
static size_t wire_size(henka_tileset2d_header h)
{
    return HEADER+h.collision_count*COLLISION+h.rule_count*RULE+4U;
}
static bool header_valid(henka_tileset2d_header h,size_t* tile_count)
{
    if (!h.tile_width || !h.tile_height || !h.texture_width || !h.texture_height ||
        h.texture_width%h.tile_width || h.texture_height%h.tile_height ||
        h.collision_count>HENKA_TILESET2D_MAX_COLLISIONS || h.rule_count>HENKA_TILEMAP2D_MAX_RULES)
        return false;
    const henka_tilemap2d_atlas_grid grid={h.texture_width,h.texture_height,0,0,h.tile_width,h.tile_height,
        h.texture_width/h.tile_width,h.texture_height/h.tile_height,0,0,16.0f,false};
    return henka_tilemap2d_grid_definitions(&grid,1U,NULL,0U,tile_count)==HENKA_SUCCESS &&
        h.collision_count<=*tile_count;
}
static bool collision_valid(henka_tileset2d_collision c,size_t tiles,uint64_t previous)
{
    return c.tile>previous && c.tile<=tiles && c.layer && !(c.trigger && c.one_way);
}
static bool rule_valid(henka_tilemap2d_rule r,size_t tiles,uint64_t* previous,size_t* group)
{
    if (!r.terrain || r.terrain>tiles || r.terrain<*previous || !r.variant || r.variant>tiles ||
        !r.weight || (r.required&r.forbidden)) return false;
    if (r.terrain!=*previous) *group=0U;
    *previous=r.terrain;
    return ++*group<=HENKA_TILEMAP2D_MAX_TERRAIN_RULES;
}
static bool asset_valid(const henka_tileset2d_asset* a)
{
    size_t tiles,group=0U;
    uint64_t previous=0U;
    if (!a || !header_valid(a->header,&tiles) ||
        (a->header.collision_count && !a->collisions) || (a->header.rule_count && !a->rules)) return false;
    for (size_t i=0U;i<a->header.collision_count;++i)
    {
        if (!collision_valid(a->collisions[i],tiles,previous)) return false;
        previous=a->collisions[i].tile;
    }
    previous=0U;
    for (size_t i=0U;i<a->header.rule_count;++i)
        if (!rule_valid(a->rules[i],tiles,&previous,&group)) return false;
    return true;
}
static henka_tileset2d_collision read_collision(const unsigned char* p)
{
    const uint64_t flags=get(p+8U,4U);
    return (henka_tileset2d_collision){get(p,4U),(uint32_t)get(p+4U,4U),(flags&1U)!=0U,(flags&2U)!=0U};
}
static henka_tilemap2d_rule read_rule(const unsigned char* p)
{
    const uint32_t flags=(uint32_t)get(p+8U,4U);
    const int32_t priority=(int32_t)((int64_t)get(p+12U,4U)-INT64_C(2147483648));
    return (henka_tilemap2d_rule){get(p,4U),get(p+4U,4U),(uint8_t)flags,(uint8_t)(flags>>8U),priority,(uint32_t)get(p+16U,4U)};
}
henka_result henka_tileset2d_asset_inspect(const void* bytes,size_t size,henka_tileset2d_header* out)
{
    const unsigned char* p=bytes;
    const void* addresses[]={bytes,out};
    const size_t sizes[]={size,sizeof(*out)};
    if (!p || !out || !disjoint(addresses,sizes,2U)) return HENKA_ERROR_INVALID_ARGUMENT;
    if (size<HEADER+4U || size>HENKA_TILESET2D_ASSET_MAX_BYTES || memcmp(p,"H2TS",4U) ||
        get(p+4U,4U)!=HENKA_TILESET2D_ASSET_VERSION) return HENKA_ERROR_ASSET_SOURCE;
    const henka_tileset2d_header h={(uint32_t)get(p+8U,4U),(uint32_t)get(p+12U,4U),
        (uint32_t)get(p+16U,4U),(uint32_t)get(p+20U,4U),get(p+24U,8U),
        (size_t)get(p+32U,4U),(size_t)get(p+36U,4U)};
    size_t tiles,group=0U;
    uint64_t previous=0U;
    if (!header_valid(h,&tiles) || size!=wire_size(h) || get(p+size-4U,4U)!=checksum(p,size-4U))
        return HENKA_ERROR_ASSET_SOURCE;
    p+=HEADER;
    for (size_t i=0U;i<h.collision_count;++i,p+=COLLISION)
    {
        const henka_tileset2d_collision c=read_collision(p);
        if (get(p+8U,4U)>3U || !collision_valid(c,tiles,previous)) return HENKA_ERROR_ASSET_SOURCE;
        previous=c.tile;
    }
    previous=0U;
    for (size_t i=0U;i<h.rule_count;++i,p+=RULE)
        if (get(p+8U,4U)>UINT16_MAX || !rule_valid(read_rule(p),tiles,&previous,&group))
            return HENKA_ERROR_ASSET_SOURCE;
    *out=h;return HENKA_SUCCESS;
}
henka_result henka_tileset2d_asset_decode(const void* bytes,size_t size,
    const henka_tileset2d_storage* storage,henka_tileset2d_asset* out)
{
    if (!storage || !out) return HENKA_ERROR_INVALID_ARGUMENT;
    henka_tileset2d_header h;
    const henka_result r=henka_tileset2d_asset_inspect(bytes,size,&h);
    if (r!=HENKA_SUCCESS) return r;
    if (storage->collision_capacity<h.collision_count || storage->rule_capacity<h.rule_count)
        return HENKA_ERROR_LIMIT;
    if ((h.collision_count && !storage->collisions) || (h.rule_count && !storage->rules))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const void* addresses[]={bytes,storage,out,storage->collisions,storage->rules};
    const size_t sizes[]={size,sizeof(*storage),sizeof(*out),
        h.collision_count*sizeof(*storage->collisions),h.rule_count*sizeof(*storage->rules)};
    if (!disjoint(addresses,sizes,5U)) return HENKA_ERROR_INVALID_ARGUMENT;
    const unsigned char* p=(const unsigned char*)bytes+HEADER;
    for (size_t i=0U;i<h.collision_count;++i,p+=COLLISION) storage->collisions[i]=read_collision(p);
    for (size_t i=0U;i<h.rule_count;++i,p+=RULE) storage->rules[i]=read_rule(p);
    *out=(henka_tileset2d_asset){h,storage->collisions,storage->rules};
    return HENKA_SUCCESS;
}
henka_result henka_tileset2d_asset_encode(const henka_tileset2d_asset* a,void* bytes,size_t capacity,size_t* required)
{
    if (!required || (!bytes && capacity) || !asset_valid(a)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_tileset2d_header h=a->header;
    const void* addresses[]={a,a->collisions,a->rules,bytes,required};
    const size_t sizes[]={sizeof(*a),h.collision_count*sizeof(*a->collisions),
        h.rule_count*sizeof(*a->rules),capacity,sizeof(*required)};
    if (!disjoint(addresses,sizes,5U)) return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t size=wire_size(h);
    *required=size;
    if (!bytes) return HENKA_SUCCESS;
    if (capacity<size) return HENKA_ERROR_LIMIT;
    unsigned char* p=bytes;
    memcpy(p,"H2TS",4U);put(p+4U,HENKA_TILESET2D_ASSET_VERSION,4U);
    put(p+8U,h.texture_width,4U);put(p+12U,h.texture_height,4U);
    put(p+16U,h.tile_width,4U);put(p+20U,h.tile_height,4U);put(p+24U,h.seed,8U);
    put(p+32U,h.collision_count,4U);put(p+36U,h.rule_count,4U);p+=HEADER;
    for (size_t i=0U;i<h.collision_count;++i,p+=COLLISION)
    {
        const henka_tileset2d_collision c=a->collisions[i];
        put(p,c.tile,4U);put(p+4U,c.layer,4U);put(p+8U,(c.trigger?1U:0U)|(c.one_way?2U:0U),4U);
    }
    for (size_t i=0U;i<h.rule_count;++i,p+=RULE)
    {
        const henka_tilemap2d_rule r=a->rules[i];
        put(p,r.terrain,4U);put(p+4U,r.variant,4U);put(p+8U,(uint32_t)r.required|((uint32_t)r.forbidden<<8U),4U);
        put(p+12U,(uint32_t)((int64_t)r.priority+INT64_C(2147483648)),4U);put(p+16U,r.weight,4U);
    }
    put(p,checksum(bytes,size-4U),4U);
    return HENKA_SUCCESS;
}
henka_result henka_tileset2d_asset_definitions(const henka_tileset2d_asset* a,
    const henka_tilemap2d_atlas_grid* g,uint64_t key,
    henka_tilemap2d_definition* defs,size_t capacity,size_t* required)
{
    if (!g || !required || (!defs && capacity) || capacity>HENKA_TILEMAP2D_MAX_RECT_CELLS ||
        !asset_valid(a)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_tileset2d_header h=a->header;
    if (g->texture_width!=h.texture_width || g->texture_height!=h.texture_height ||
        g->tile_width!=h.tile_width || g->tile_height!=h.tile_height || g->x || g->y ||
        g->spacing_x || g->spacing_y || g->columns!=h.texture_width/h.tile_width ||
        g->rows!=h.texture_height/h.tile_height) return HENKA_ERROR_ASSET_SOURCE;
    const void* addresses[]={a,a->collisions,a->rules,g,defs,required};
    const size_t sizes[]={sizeof(*a),h.collision_count*sizeof(*a->collisions),h.rule_count*sizeof(*a->rules),
        sizeof(*g),capacity*sizeof(*defs),sizeof(*required)};
    if (!disjoint(addresses,sizes,6U)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result r=henka_tilemap2d_grid_definitions(g,key,defs,capacity,required);
    if (r!=HENKA_SUCCESS || !defs) return r;
    for (size_t i=0U;i<h.collision_count;++i)
    {
        const henka_tileset2d_collision c=a->collisions[i];
        henka_tilemap2d_definition* d=&defs[(size_t)c.tile-1U];
        d->collision_layer=c.layer;d->trigger=c.trigger;d->one_way=c.one_way;
    }
    return HENKA_SUCCESS;
}
