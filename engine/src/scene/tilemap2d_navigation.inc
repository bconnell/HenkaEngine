/* Included by tilemap2d.c after its canonical map/definition helpers. */
#define NAV_UNSEEN UINT32_MAX
#define NAV_BLOCKED (UINT32_MAX-1U)

static bool nav_overlap(const void* a,size_t n,const void* b,size_t m)
{
    const uintptr_t x=(uintptr_t)a,y=(uintptr_t)b;
    return n && m && (x<=y ? y-x<n : x-y<m);
}

static bool nav_inside(henka_tilemap2d_rect r,henka_tilemap2d_point p)
{
    return p.x>=r.x && p.y>=r.y &&
        (int64_t)p.x-r.x<r.width && (int64_t)p.y-r.y<r.height;
}

static uint32_t nav_index(henka_tilemap2d_rect r,henka_tilemap2d_point p)
{
    return (uint32_t)(p.y-r.y)*r.width+(uint32_t)(p.x-r.x);
}

static henka_tilemap2d_point nav_point(henka_tilemap2d_rect r,uint32_t index)
{
    return (henka_tilemap2d_point){r.x+(int32_t)(index%r.width),r.y+(int32_t)(index/r.width)};
}

henka_result henka_tilemap2d_find_path(const henka_tilemap2d* map,
    henka_tilemap2d_rect bounds,const henka_tilemap2d_definition* defs,size_t definition_count,
    henka_tilemap2d_navigation_policy policy,henka_tilemap2d_point start,henka_tilemap2d_point goal,
    henka_tilemap2d_navigation_node* scratch,size_t scratch_capacity,
    henka_tilemap2d_point* path,size_t capacity,size_t* required_count)
{
    if (!valid_map(map) || !valid_rect(bounds) || !definitions_valid(defs,definition_count) ||
        !nav_inside(bounds,start) || !nav_inside(bounds,goal) || !scratch || !required_count ||
        (!path && capacity) || capacity>HENKA_TILEMAP2D_MAX_RECT_CELLS ||
        scratch_capacity>HENKA_TILEMAP2D_MAX_RECT_CELLS) return HENKA_ERROR_INVALID_ARGUMENT;
    const uint32_t cells=bounds.width*bounds.height;
    if (scratch_capacity<cells) return HENKA_ERROR_LIMIT;
    const size_t work_bytes=scratch_capacity*sizeof(*scratch),path_bytes=capacity*sizeof(*path);
    const size_t map_bytes=map->capacity*sizeof(*map->chunks),def_bytes=definition_count*sizeof(*defs);
    if (nav_overlap(scratch,work_bytes,map,sizeof(*map)) || nav_overlap(scratch,work_bytes,map->chunks,map_bytes) ||
        nav_overlap(scratch,work_bytes,defs,def_bytes) || nav_overlap(scratch,work_bytes,path,path_bytes) ||
        nav_overlap(scratch,work_bytes,required_count,sizeof(*required_count)) ||
        nav_overlap(path,path_bytes,map,sizeof(*map)) || nav_overlap(path,path_bytes,map->chunks,map_bytes) ||
        nav_overlap(path,path_bytes,defs,def_bytes) || nav_overlap(path,path_bytes,required_count,sizeof(*required_count)) ||
        nav_overlap(required_count,sizeof(*required_count),map,sizeof(*map)) ||
        nav_overlap(required_count,sizeof(*required_count),map->chunks,map_bytes) ||
        nav_overlap(required_count,sizeof(*required_count),defs,def_bytes)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (uint32_t i=0U;i<cells;++i)
    {
        const henka_tilemap2d_point p=nav_point(bounds,i);
        const henka_tile2d_id tile=read_cell(map,p.x,p.y);
        bool blocked=policy.block_empty;
        if (tile)
        {
            const henka_tilemap2d_definition* def=find_definition(defs,definition_count,tile);
            if (!def) return HENKA_ERROR_ASSET_SOURCE;
            blocked=policy.block_occupied || (!def->trigger && (def->collision_layer&policy.blocking_layers)!=0U);
        }
        scratch[i].predecessor=blocked?NAV_BLOCKED:NAV_UNSEEN;
    }
    const uint32_t first=nav_index(bounds,start),last=nav_index(bounds,goal);
    if (scratch[first].predecessor==NAV_BLOCKED || scratch[last].predecessor==NAV_BLOCKED)
    { *required_count=0U;return HENKA_SUCCESS; }
    uint32_t head=0U,tail=1U;
    scratch[first].predecessor=first;
    scratch[0].queued=first;
    static const int32_t dx[4]={0,1,0,-1},dy[4]={1,0,-1,0};
    while (head<tail && scratch[last].predecessor==NAV_UNSEEN)
    {
        const uint32_t current=scratch[head++].queued;
        const henka_tilemap2d_point p=nav_point(bounds,current);
        for (size_t direction=0U;direction<4U;++direction)
        {
            const henka_tilemap2d_point next={p.x+dx[direction],p.y+dy[direction]};
            if (!nav_inside(bounds,next)) continue;
            const uint32_t i=nav_index(bounds,next);
            if (scratch[i].predecessor!=NAV_UNSEEN) continue;
            scratch[i].predecessor=current;
            scratch[tail++].queued=i;
        }
    }
    if (scratch[last].predecessor==NAV_UNSEEN) { *required_count=0U;return HENKA_SUCCESS; }
    size_t count=1U;
    for (uint32_t i=last;i!=first;i=scratch[i].predecessor) ++count;
    *required_count=count;
    if (!path) return HENKA_SUCCESS;
    if (capacity<count) return HENKA_ERROR_LIMIT;
    uint32_t i=last;
    for (size_t n=count;n>0U;--n)
    {
        path[n-1U]=nav_point(bounds,i);
        i=scratch[i].predecessor;
    }
    return HENKA_SUCCESS;
}
#undef NAV_BLOCKED
#undef NAV_UNSEEN
