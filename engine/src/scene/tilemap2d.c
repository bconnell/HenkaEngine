#include <henka/tilemap2d_navigation.h>

#include <math.h>
#include <string.h>

static bool valid_map(const henka_tilemap2d* map)
{
    return map != NULL && map->chunks != NULL && map->capacity > 0U &&
        map->capacity <= HENKA_TILEMAP2D_MAX_CHUNKS && map->count <= map->capacity;
}
static bool valid_coord(int32_t x, int32_t y)
{
    return x >= -HENKA_TILEMAP2D_COORD_LIMIT && x <= HENKA_TILEMAP2D_COORD_LIMIT &&
        y >= -HENKA_TILEMAP2D_COORD_LIMIT && y <= HENKA_TILEMAP2D_COORD_LIMIT;
}
static bool valid_rect(henka_tilemap2d_rect r)
{
    /* Check dimensions before converting to signed arithmetic. The area
     * bound also limits each nonzero dimension to MAX_RECT_CELLS. */
    if (r.width == 0U || r.height == 0U ||
        r.width > HENKA_TILEMAP2D_MAX_RECT_CELLS / r.height ||
        !valid_coord(r.x,r.y)) return false;
    return (int32_t)(r.width-1U) <= HENKA_TILEMAP2D_COORD_LIMIT-r.x &&
        (int32_t)(r.height-1U) <= HENKA_TILEMAP2D_COORD_LIMIT-r.y;
}
static int32_t chunk_coord(int32_t value)
{
    /* Floor division without a signed remainder correction or negating
     * INT32_MIN. All public coordinate inputs are more tightly bounded. */
    return value >= 0 ? value / HENKA_TILEMAP2D_CHUNK_SIDE :
        -1 - (-(value+1) / HENKA_TILEMAP2D_CHUNK_SIDE);
}
static size_t cell_index(int32_t x, int32_t y, int32_t cx, int32_t cy)
{
    return (size_t)(y - cy * HENKA_TILEMAP2D_CHUNK_SIDE) * HENKA_TILEMAP2D_CHUNK_SIDE +
        (size_t)(x - cx * HENKA_TILEMAP2D_CHUNK_SIDE);
}
/* Binary lower bound in row-major chunk order. */
static size_t locate(const henka_tilemap2d* map, int32_t cx, int32_t cy, bool* found)
{
    size_t lo = 0U, hi = map->count;
    while (lo < hi)
    {
        size_t mid = lo + (hi - lo) / 2U;
        const henka_tilemap2d_chunk* c = &map->chunks[mid];
        if (c->y < cy || (c->y == cy && c->x < cx)) lo = mid + 1U;
        else hi = mid;
    }
    *found = lo < map->count && map->chunks[lo].x == cx && map->chunks[lo].y == cy;
    return lo;
}
static henka_tile2d_id read_cell(const henka_tilemap2d* map, int32_t x, int32_t y)
{
    int32_t cx = chunk_coord(x), cy = chunk_coord(y);
    bool found;
    size_t i = locate(map,cx,cy,&found);
    return found ? map->chunks[i].tiles[cell_index(x,y,cx,cy)] : 0U;
}
static henka_result write_cell(henka_tilemap2d* map, int32_t x, int32_t y, henka_tile2d_id tile)
{
    int32_t cx = chunk_coord(x), cy = chunk_coord(y);
    bool found;
    size_t i = locate(map,cx,cy,&found), index;
    henka_tilemap2d_chunk* c;
    if (!found)
    {
        if (tile == 0U) return HENKA_SUCCESS;
        if (map->count == map->capacity) return HENKA_ERROR_LIMIT;
        memmove(&map->chunks[i+1U], &map->chunks[i], (map->count-i)*sizeof(*map->chunks));
        c = &map->chunks[i];
        memset(c,0,sizeof(*c)); c->x = cx; c->y = cy;
        ++map->count;
    }
    c = &map->chunks[i]; index = cell_index(x,y,cx,cy);
    if (c->tiles[index] == tile) return HENKA_SUCCESS;
    if (c->tiles[index] == 0U) ++c->occupied;
    if (tile == 0U) --c->occupied;
    c->tiles[index] = tile;
    if (c->occupied == 0U)
    {
        memmove(c,c+1,(map->count-i-1U)*sizeof(*c));
        --map->count;
        memset(&map->chunks[map->count],0,sizeof(*c));
    }
    return HENKA_SUCCESS;
}
henka_result henka_tilemap2d_init(henka_tilemap2d* map, henka_tilemap2d_chunk* storage, size_t capacity)
{
    if (map == NULL || storage == NULL || capacity == 0U || capacity > HENKA_TILEMAP2D_MAX_CHUNKS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    *map = (henka_tilemap2d){storage,0U,capacity};
    return HENKA_SUCCESS;
}
size_t henka_tilemap2d_chunk_count(const henka_tilemap2d* map)
{
    return valid_map(map) ? map->count : 0U;
}
henka_result henka_tilemap2d_get(const henka_tilemap2d* map, int32_t x, int32_t y, henka_tile2d_id* out)
{
    if (!valid_map(map) || !valid_coord(x,y) || out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    *out = read_cell(map,x,y); return HENKA_SUCCESS;
}
henka_result henka_tilemap2d_set(henka_tilemap2d* map, int32_t x, int32_t y, henka_tile2d_id tile)
{
    if (!valid_map(map) || !valid_coord(x,y)) return HENKA_ERROR_INVALID_ARGUMENT;
    return write_cell(map,x,y,tile);
}
henka_result henka_tilemap2d_fill(henka_tilemap2d* map, henka_tilemap2d_rect rect, henka_tile2d_id tile)
{
    int32_t last_x, last_y, first_cx, first_cy, last_cx, last_cy;
    if (!valid_map(map) || !valid_rect(rect)) return HENKA_ERROR_INVALID_ARGUMENT;
    last_x = rect.x + (int32_t)(rect.width-1U);
    last_y = rect.y + (int32_t)(rect.height-1U);
    first_cx = chunk_coord(rect.x); first_cy = chunk_coord(rect.y);
    last_cx = chunk_coord(last_x); last_cy = chunk_coord(last_y);
    if (tile != 0U)
    {
        /* Every chunk touched by a nonzero fill is occupied afterwards.
         * Compute that exact rectangular footprint and subtract only
         * already occupied chunks within it. No mutation or lookup loop. */
        size_t needed = (size_t)(last_cx-first_cx+1) * (size_t)(last_cy-first_cy+1);
        for (size_t i = 0U; i < map->count; ++i)
        {
            const henka_tilemap2d_chunk* chunk = &map->chunks[i];
            if (chunk->x >= first_cx && chunk->x <= last_cx &&
                chunk->y >= first_cy && chunk->y <= last_cy) --needed;
        }
        if (needed > map->capacity-map->count) return HENKA_ERROR_LIMIT;
    }
    /* Process each intersecting chunk once. Preflight already established
     * that every new chunk fits. Erasure never creates a chunk. */
    for (int32_t cy = first_cy; cy <= last_cy; ++cy)
        for (int32_t cx = first_cx; cx <= last_cx; ++cx)
        {
            bool found;
            size_t index = locate(map,cx,cy,&found);
            int32_t base_x = cx * HENKA_TILEMAP2D_CHUNK_SIDE;
            int32_t base_y = cy * HENKA_TILEMAP2D_CHUNK_SIDE;
            int32_t x0 = rect.x > base_x ? rect.x : base_x;
            int32_t y0 = rect.y > base_y ? rect.y : base_y;
            int32_t x1 = last_x < base_x + HENKA_TILEMAP2D_CHUNK_SIDE - 1 ?
                last_x : base_x + HENKA_TILEMAP2D_CHUNK_SIDE - 1;
            int32_t y1 = last_y < base_y + HENKA_TILEMAP2D_CHUNK_SIDE - 1 ?
                last_y : base_y + HENKA_TILEMAP2D_CHUNK_SIDE - 1;
            henka_tilemap2d_chunk* chunk;
            if (!found)
            {
                if (tile == 0U) continue;
                if (index < map->count)
                    memmove(map->chunks + index + 1U,map->chunks + index,
                        (map->count-index)*sizeof(*map->chunks));
                chunk = map->chunks + index;
                memset(chunk,0,sizeof(*chunk));
                chunk->x = cx;
                chunk->y = cy;
                ++map->count;
            }
            chunk = map->chunks + index;
            for (int32_t y = y0; y <= y1; ++y)
                for (int32_t x = x0; x <= x1; ++x)
                {
                    size_t slot = cell_index(x,y,cx,cy);
                    henka_tile2d_id previous = chunk->tiles[slot];
                    if (previous == tile) continue;
                    if (previous == 0U) ++chunk->occupied;
                    if (tile == 0U) --chunk->occupied;
                    chunk->tiles[slot] = tile;
                }
            if (chunk->occupied == 0U)
            {
                if (index + 1U < map->count)
                    memmove(chunk,chunk+1U,(map->count-index-1U)*sizeof(*chunk));
                --map->count;
                memset(map->chunks + map->count,0,sizeof(*chunk));
            }
        }
    return HENKA_SUCCESS;
}
henka_result henka_tilemap2d_neighbor_mask(const henka_tilemap2d* map, int32_t x, int32_t y, uint8_t* out)
{
    static const int32_t dx[8] = {0,1,0,-1,1,1,-1,-1};
    static const int32_t dy[8] = {1,0,-1,0,1,-1,-1,1};
    henka_tile2d_id center;
    uint8_t mask = 0U;
    if (!valid_map(map) || !valid_coord(x,y) || out == NULL) return HENKA_ERROR_INVALID_ARGUMENT;
    center = read_cell(map,x,y);
    if (center != 0U)
    {
        for (unsigned int i = 0U; i < 8U; ++i)
        {
            unsigned int cardinal = i >= 4U ? i-4U : 0U;
            unsigned int adjacent = (1U<<cardinal) | (1U<<((cardinal+1U)%4U));
            if (i >= 4U && (mask & adjacent) != adjacent) continue;
            if (valid_coord(x+dx[i],y+dy[i]) && read_cell(map,x+dx[i],y+dy[i]) == center)
                mask = (uint8_t)(mask | (1U<<i));
        }
    }
    *out = mask; return HENKA_SUCCESS;
}
henka_result henka_tilemap2d_query(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    henka_tilemap2d_cell* cells, size_t capacity, size_t* out_count)
{
    size_t count = 0U;
    int32_t last_x, last_y;
    if (!valid_map(map) || !valid_rect(rect) || out_count == NULL || (cells == NULL && capacity != 0U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    last_x = rect.x + (int32_t)rect.width - 1; last_y = rect.y + (int32_t)rect.height - 1;
    for (int32_t y = rect.y; y <= last_y; ++y)
        for (int32_t x = rect.x; x <= last_x; ++x)
            if (read_cell(map,x,y) != 0U) ++count;
    *out_count = count;
    if (cells == NULL) return HENKA_SUCCESS;
    if (capacity < count) return HENKA_ERROR_LIMIT;
    count = 0U;
    for (int32_t y = rect.y; y <= last_y; ++y)
        for (int32_t x = rect.x; x <= last_x; ++x)
        {
            henka_tile2d_id tile = read_cell(map,x,y);
            if (tile != 0U) cells[count++] = (henka_tilemap2d_cell){x,y,tile};
        }
    return HENKA_SUCCESS;
}
henka_result henka_tilemap2d_world_to_cell(henka_vec2 world, henka_vec2 origin, henka_vec2 size,
    int32_t* out_x, int32_t* out_y)
{
    double x, y;
    if (out_x == NULL || out_y == NULL || out_x == out_y || !isfinite(world.x) || !isfinite(world.y) ||
        !isfinite(origin.x) || !isfinite(origin.y) || !isfinite(size.x) || !isfinite(size.y) ||
        size.x <= 0.0f || size.y <= 0.0f) return HENKA_ERROR_INVALID_ARGUMENT;
    x = floor(((double)world.x-origin.x)/size.x); y = floor(((double)world.y-origin.y)/size.y);
    if (x < -HENKA_TILEMAP2D_COORD_LIMIT || x > HENKA_TILEMAP2D_COORD_LIMIT ||
        y < -HENKA_TILEMAP2D_COORD_LIMIT || y > HENKA_TILEMAP2D_COORD_LIMIT) return HENKA_ERROR_NUMERIC_RANGE;
    *out_x = (int32_t)x; *out_y = (int32_t)y; return HENKA_SUCCESS;
}

/* H2TM: four magic bytes, u32 version, u32 record count, then records
 * (u32 biased X, u32 biased Y, u64 tile), in chunk/slot order. */
#define TILEMAP_WIRE_HEADER 12U
#define TILEMAP_WIRE_RECORD 16U

static void put_le(uint8_t* dst, uint64_t value, unsigned int count)
{
    for (unsigned int i = 0U; i < count; ++i)
    {
        dst[i] = (uint8_t)(value & 255U);
        value >>= 8U;
    }
}

static uint64_t get_le(const uint8_t* src, unsigned int count)
{
    uint64_t value = 0U;
    for (unsigned int i = 0U; i < count; ++i)
        value |= (uint64_t)src[i] << (8U * i);
    return value;
}

henka_result henka_tilemap2d_encode(const henka_tilemap2d* map, uint8_t* bytes,
    size_t capacity, size_t* out_size)
{
    size_t count = 0U, required, offset = TILEMAP_WIRE_HEADER;
    if (!valid_map(map) || out_size == NULL || (bytes == NULL && capacity != 0U))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0U; i < map->count; ++i)
        count += map->chunks[i].occupied;
    required = TILEMAP_WIRE_HEADER + count * TILEMAP_WIRE_RECORD;
    *out_size = required;
    if (bytes == NULL) return HENKA_SUCCESS;
    if (capacity < required) return HENKA_ERROR_LIMIT;

    memcpy(bytes, "H2TM", 4U);
    put_le(bytes + 4U, 1U, 4U);
    put_le(bytes + 8U, count, 4U);
    for (size_t i = 0U; i < map->count; ++i)
    {
        const henka_tilemap2d_chunk* chunk = &map->chunks[i];
        for (size_t slot = 0U; slot < HENKA_TILEMAP2D_CHUNK_CELLS; ++slot)
        {
            int32_t x, y;
            if (chunk->tiles[slot] == 0U) continue;
            x = chunk->x * HENKA_TILEMAP2D_CHUNK_SIDE +
                (int32_t)(slot % HENKA_TILEMAP2D_CHUNK_SIDE);
            y = chunk->y * HENKA_TILEMAP2D_CHUNK_SIDE +
                (int32_t)(slot / HENKA_TILEMAP2D_CHUNK_SIDE);
            put_le(bytes + offset, (uint32_t)(x + HENKA_TILEMAP2D_COORD_LIMIT), 4U);
            put_le(bytes + offset + 4U, (uint32_t)(y + HENKA_TILEMAP2D_COORD_LIMIT), 4U);
            put_le(bytes + offset + 8U, chunk->tiles[slot], 8U);
            offset += TILEMAP_WIRE_RECORD;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_tilemap2d_inspect(const uint8_t* bytes,size_t size,
    size_t* out_cells,size_t* out_chunks)
{
    size_t count, chunks = 0U, previous_slot = 0U;
    int32_t previous_cx = 0, previous_cy = 0;
    if (!bytes || size < TILEMAP_WIRE_HEADER || !out_cells || !out_chunks || out_cells==out_chunks)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (memcmp(bytes, "H2TM", 4U) != 0 || get_le(bytes + 4U, 4U) != 1U)
        return HENKA_ERROR_INVALID_ARGUMENT;
    count = (size_t)get_le(bytes + 8U, 4U);
    if (count > HENKA_TILEMAP2D_MAX_CHUNKS * HENKA_TILEMAP2D_CHUNK_CELLS ||
        size != TILEMAP_WIRE_HEADER + count * TILEMAP_WIRE_RECORD)
        return HENKA_ERROR_INVALID_ARGUMENT;

    /* Preflight all records before touching the destination. */
    for (size_t i = 0U; i < count; ++i)
    {
        const uint8_t* record = bytes + TILEMAP_WIRE_HEADER + i * TILEMAP_WIRE_RECORD;
        uint64_t bx = get_le(record, 4U), by = get_le(record + 4U, 4U);
        int32_t x, y, cx, cy;
        size_t slot;
        if (bx > 2U * HENKA_TILEMAP2D_COORD_LIMIT ||
            by > 2U * HENKA_TILEMAP2D_COORD_LIMIT || get_le(record + 8U, 8U) == 0U)
            return HENKA_ERROR_INVALID_ARGUMENT;
        x = (int32_t)bx - HENKA_TILEMAP2D_COORD_LIMIT;
        y = (int32_t)by - HENKA_TILEMAP2D_COORD_LIMIT;
        cx = chunk_coord(x);
        cy = chunk_coord(y);
        slot = cell_index(x, y, cx, cy);
        if (i == 0U || cx != previous_cx || cy != previous_cy)
        {
            if (i != 0U && (cy < previous_cy || (cy == previous_cy && cx <= previous_cx)))
                return HENKA_ERROR_INVALID_ARGUMENT;
            ++chunks;
        }
        else if (slot <= previous_slot)
            return HENKA_ERROR_INVALID_ARGUMENT;
        previous_cx = cx;
        previous_cy = cy;
        previous_slot = slot;
    }
    if (chunks>HENKA_TILEMAP2D_MAX_CHUNKS) return HENKA_ERROR_LIMIT;
    *out_cells=count;
    *out_chunks=chunks;
    return HENKA_SUCCESS;
}

henka_result henka_tilemap2d_decode(henka_tilemap2d* map,const uint8_t* bytes,size_t size)
{
    size_t count,chunks;
    if (!valid_map(map)) return HENKA_ERROR_INVALID_ARGUMENT;
    const henka_result result=henka_tilemap2d_inspect(bytes,size,&count,&chunks);
    if (result!=HENKA_SUCCESS) return result;
    if (chunks>map->capacity) return HENKA_ERROR_LIMIT;

    /* All coordinates, identities, ordering and required chunks are known.
     * Direct append avoids repeated chunk lookup and cannot exhaust capacity. */
    map->count = 0U;
    for (size_t i = 0U; i < count; ++i)
    {
        const uint8_t* record = bytes + TILEMAP_WIRE_HEADER + i * TILEMAP_WIRE_RECORD;
        int32_t x = (int32_t)get_le(record, 4U) - HENKA_TILEMAP2D_COORD_LIMIT;
        int32_t y = (int32_t)get_le(record + 4U, 4U) - HENKA_TILEMAP2D_COORD_LIMIT;
        int32_t cx = chunk_coord(x), cy = chunk_coord(y);
        henka_tilemap2d_chunk* chunk;
        if (map->count == 0U || map->chunks[map->count - 1U].x != cx ||
            map->chunks[map->count - 1U].y != cy)
        {
            chunk = &map->chunks[map->count++];
            memset(chunk, 0, sizeof(*chunk));
            chunk->x = cx;
            chunk->y = cy;
        }
        chunk = &map->chunks[map->count - 1U];
        chunk->tiles[cell_index(x, y, cx, cy)] = get_le(record + 8U, 8U);
        ++chunk->occupied;
    }
    return HENKA_SUCCESS;
}

#define TILEMAP_ID_SIDE (UINT64_C(2) * HENKA_TILEMAP2D_COORD_LIMIT + UINT64_C(1))
#define TILEMAP_ID_SPAN (TILEMAP_ID_SIDE * TILEMAP_ID_SIDE)

static bool layout_valid(henka_tilemap2d_layout layout)
{
    return isfinite(layout.origin.x) && isfinite(layout.origin.y) &&
        isfinite(layout.cell_size.x) && isfinite(layout.cell_size.y) &&
        layout.cell_size.x > 0.0f && layout.cell_size.y > 0.0f &&
        layout.id_base != 0U && layout.id_base <= UINT64_MAX - (TILEMAP_ID_SPAN - 1U);
}

static uint64_t tile_cell_id(henka_tilemap2d_layout layout, int32_t x, int32_t y)
{
    return layout.id_base + (uint64_t)(y + HENKA_TILEMAP2D_COORD_LIMIT) * TILEMAP_ID_SIDE +
        (uint64_t)(x + HENKA_TILEMAP2D_COORD_LIMIT);
}

static bool definitions_valid(const henka_tilemap2d_definition* defs, size_t count)
{
    if (count > HENKA_TILEMAP2D_MAX_RECT_CELLS || (count != 0U && defs == NULL)) return false;
    for (size_t i = 0U; i < count; ++i)
        if (defs[i].tile == 0U || (i != 0U && defs[i-1U].tile >= defs[i].tile) ||
            (defs[i].trigger && defs[i].one_way) ||
            (defs[i].collision_layer == 0U && (defs[i].trigger || defs[i].one_way))) return false;
    return true;
}

static const henka_tilemap2d_definition* find_definition(
    const henka_tilemap2d_definition* defs, size_t count, henka_tile2d_id tile)
{
    size_t lo = 0U, hi = count;
    while (lo < hi)
    {
        size_t mid = lo + (hi-lo)/2U;
        if (defs[mid].tile < tile) lo = mid + 1U;
        else hi = mid;
    }
    return lo < count && defs[lo].tile == tile ? &defs[lo] : NULL;
}

henka_result henka_tilemap2d_validate_definitions(const henka_tilemap2d* map,
    const henka_tilemap2d_definition* definitions,size_t definition_count)
{
    if (!valid_map(map) || !definitions_valid(definitions,definition_count))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<map->count;++i)
        for (size_t slot=0U;slot<HENKA_TILEMAP2D_CHUNK_CELLS;++slot)
        {
            const henka_tile2d_id tile=map->chunks[i].tiles[slot];
            if (tile && !find_definition(definitions,definition_count,tile))
                return HENKA_ERROR_ASSET_SOURCE;
        }
    return HENKA_SUCCESS;
}

static bool cell_center(henka_tilemap2d_layout layout, int32_t x, int32_t y,
    double limit, henka_vec2* out)
{
    double px = layout.origin.x + ((double)x + 0.5) * layout.cell_size.x;
    double py = layout.origin.y + ((double)y + 0.5) * layout.cell_size.y;
    double hx = layout.cell_size.x * 0.5, hy = layout.cell_size.y * 0.5;
    if (fabs(px) + hx > limit || fabs(py) + hy > limit) return false;
    /* Reject collapsed cells at the precision of the downstream float API. */
    if ((float)(px-hx) >= (float)(px+hx) || (float)(py-hy) >= (float)(py+hy)) return false;
    *out = (henka_vec2){(float)px,(float)py};
    return true;
}

static henka_result tile_sprite(const henka_tilemap2d_definition* def, henka_tilemap2d_layout layout,
    int32_t x, int32_t y, float depth, int32_t layer, int32_t order, henka_sprite2d_item* out)
{
    henka_sprite2d_quad quad;
    henka_scene2d_transform transform;
    henka_sprite2d_item item = {0};
    if (def->texture_key == 0U || def->region.pivot.x != 0.5f || def->region.pivot.y != 0.5f ||
        henka_sprite2d_build_quad(&def->region,&quad) != HENKA_SUCCESS)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (!cell_center(layout,x,y,1000000.0,&transform.position)) return HENKA_ERROR_NUMERIC_RANGE;
    transform.rotation_radians = 0.0f;
    transform.depth = depth;
    transform.scale = (henka_vec2){
        layout.cell_size.x / (quad.position[1].x - quad.position[0].x),
        layout.cell_size.y / (quad.position[3].y - quad.position[0].y)};
    if (henka_scene2d_transform_encode(&transform,&item.world) != HENKA_SUCCESS)
        return HENKA_ERROR_NUMERIC_RANGE;
    item.region = def->region;
    item.tint = (henka_vec4){1.0f,1.0f,1.0f,1.0f};
    item.entity_id = tile_cell_id(layout,x,y);
    item.texture_key = def->texture_key;
    item.material_key = def->material_key;
    item.layer = layer;
    item.order = order;
    item.visible = true;
    *out = item;
    return HENKA_SUCCESS;
}


static bool terrain_groups_valid(const henka_tilemap2d_rule* rules, size_t count)
{
    size_t group = 0U;
    if (count > HENKA_TILEMAP2D_MAX_RULES || (count != 0U && rules == NULL)) return false;
    for (size_t i = 0U; i < count; ++i)
    {
        if (rules[i].terrain == 0U || rules[i].variant == 0U || rules[i].weight == 0U ||
            (rules[i].required & rules[i].forbidden) != 0U ||
            (i != 0U && rules[i-1U].terrain > rules[i].terrain)) return false;
        if (i == 0U || rules[i-1U].terrain != rules[i].terrain) group = 0U;
        if (++group > HENKA_TILEMAP2D_MAX_TERRAIN_RULES) return false;
    }
    return true;
}

static henka_result visual_tile(const henka_tilemap2d* map, int32_t x, int32_t y,
    henka_tile2d_id tile, const henka_tilemap2d_rule* rules, size_t count,
    uint64_t seed, henka_tile2d_id* out)
{
    size_t lo = 0U, hi = count, end;
    while (lo < hi)
    {
        size_t mid = lo + (hi-lo)/2U;
        if (rules[mid].terrain < tile) lo = mid+1U; else hi = mid;
    }
    end = lo;
    while (end < count && rules[end].terrain == tile) ++end;
    if (end == lo) { *out = tile; return HENKA_SUCCESS; }
    return henka_tilemap2d_resolve_variant(map,x,y,rules+lo,end-lo,seed,out);
}

static henka_result build_sprites(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* defs, size_t definition_count,
    const henka_tilemap2d_rule* rules, size_t rule_count, uint64_t seed, henka_tilemap2d_layout layout,
    float depth, int32_t layer, int32_t order, henka_sprite2d_item* items, size_t capacity, size_t* out_count)
{
    size_t count = 0U;
    int32_t last_x, last_y;
    if (!valid_map(map) || !valid_rect(rect) || !layout_valid(layout) ||
        !definitions_valid(defs,definition_count) || !terrain_groups_valid(rules,rule_count) || !isfinite(depth) || fabsf(depth) > 1000000.0f ||
        out_count == NULL || (items == NULL && capacity != 0U)) return HENKA_ERROR_INVALID_ARGUMENT;
    last_x = rect.x + (int32_t)rect.width - 1;
    last_y = rect.y + (int32_t)rect.height - 1;
    for (unsigned int pass = 0U; pass < 2U; ++pass)
    {
        count = 0U;
        for (int32_t y = rect.y; y <= last_y; ++y)
            for (int32_t x = rect.x; x <= last_x; ++x)
            {
                henka_tile2d_id tile = read_cell(map,x,y);
                const henka_tilemap2d_definition* def;
                henka_sprite2d_item item;
                henka_result result;
                if (tile == 0U) continue;
                result = visual_tile(map,x,y,tile,rules,rule_count,seed,&tile);
                if (result != HENKA_SUCCESS) return result;
                def = find_definition(defs,definition_count,tile);
                if (def == NULL) return HENKA_ERROR_ASSET_SOURCE;
                result = tile_sprite(def,layout,x,y,depth,layer,order,&item);
                if (result != HENKA_SUCCESS) return result;
                if (pass == 1U) items[count] = item;
                ++count;
            }
        if (pass == 0U)
        {
            *out_count = count;
            if (items == NULL) return HENKA_SUCCESS;
            if (capacity < count) return HENKA_ERROR_LIMIT;
        }
    }
    return HENKA_SUCCESS;
}


henka_result henka_tilemap2d_build_sprites(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* defs, size_t definition_count, henka_tilemap2d_layout layout,
    float depth, int32_t layer, int32_t order, henka_sprite2d_item* items, size_t capacity, size_t* out_count)
{
    return build_sprites(map,rect,defs,definition_count,NULL,0U,0U,layout,depth,layer,order,items,capacity,out_count);
}

henka_result henka_tilemap2d_build_terrain_sprites(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* defs, size_t definition_count,
    const henka_tilemap2d_rule* rules, size_t rule_count, uint64_t seed,
    henka_tilemap2d_layout layout, float depth, int32_t layer, int32_t order,
    henka_sprite2d_item* items, size_t capacity, size_t* out_count)
{
    return build_sprites(map,rect,defs,definition_count,rules,rule_count,seed,layout,depth,layer,order,items,capacity,out_count);
}

/* Shared geometry contract for both region and sparse collision projection. */
static henka_result tile_collision_box(const henka_tilemap2d_definition* def,
    henka_tilemap2d_layout layout,int32_t x,int32_t y,henka_physics2d_box* out)
{
    henka_physics2d_box box={0};
    box.half=(henka_vec2){layout.cell_size.x*0.5f,layout.cell_size.y*0.5f};
    if (box.half.x<0.001f || box.half.y<0.001f ||
        !cell_center(layout,x,y,100000.0,&box.center)) return HENKA_ERROR_NUMERIC_RANGE;
    box.id=tile_cell_id(layout,x,y);
    box.layer=def->collision_layer;
    box.trigger=def->trigger;
    box.one_way=def->one_way;
    *out=box;
    return HENKA_SUCCESS;
}

#include "tilemap2d_sparse.inc"
#include "tilemap2d_navigation.inc"

henka_result henka_tilemap2d_build_collision(const henka_tilemap2d* map, henka_tilemap2d_rect rect,
    const henka_tilemap2d_definition* defs, size_t definition_count, henka_tilemap2d_layout layout,
    henka_physics2d_box* boxes, size_t capacity, size_t* out_count)
{
    size_t count = 0U;
    int32_t last_x, last_y;
    if (!valid_map(map) || !valid_rect(rect) || !layout_valid(layout) ||
        !definitions_valid(defs,definition_count) || out_count == NULL ||
        (boxes == NULL && capacity != 0U)) return HENKA_ERROR_INVALID_ARGUMENT;
    last_x = rect.x + (int32_t)rect.width - 1;
    last_y = rect.y + (int32_t)rect.height - 1;
    for (unsigned int pass = 0U; pass < 2U; ++pass)
    {
        count = 0U;
        for (int32_t y = rect.y; y <= last_y; ++y)
            for (int32_t x = rect.x; x <= last_x; ++x)
            {
                henka_tile2d_id tile = read_cell(map,x,y);
                const henka_tilemap2d_definition* def;
                henka_physics2d_box box = {0};
                if (tile == 0U) continue;
                def = find_definition(defs,definition_count,tile);
                if (def == NULL) return HENKA_ERROR_ASSET_SOURCE;
                if (def->collision_layer == 0U) continue;
                const henka_result result=tile_collision_box(def,layout,x,y,&box);
                if (result!=HENKA_SUCCESS) return result;
                if (pass == 1U) boxes[count] = box;
                ++count;
            }
        if (pass == 0U)
        {
            *out_count = count;
            if (count > HENKA_PHYSICS2D_MAX_OBSTACLES) return HENKA_ERROR_LIMIT;
            if (boxes == NULL) return HENKA_SUCCESS;
            if (capacity < count) return HENKA_ERROR_LIMIT;
        }
    }
    return HENKA_SUCCESS;
}

henka_result henka_tilemap2d_apply_edits(henka_tilemap2d* map,
    const henka_tilemap2d_edit* edits, size_t count, bool reverse)
{
    size_t final_chunks, previous_slot = 0U;
    int32_t previous_cx = 0, previous_cy = 0;
    int32_t occupancy = 0;
    bool existed = false;
    if (!valid_map(map) || count > HENKA_TILEMAP2D_MAX_RECT_CELLS ||
        (count != 0U && edits == NULL)) return HENKA_ERROR_INVALID_ARGUMENT;
    final_chunks = map->count;
    for (size_t i = 0U; i < count; ++i)
    {
        const henka_tilemap2d_edit* edit = &edits[i];
        henka_tile2d_id expected = reverse ? edit->after : edit->before;
        henka_tile2d_id replacement = reverse ? edit->before : edit->after;
        int32_t cx, cy;
        size_t slot;
        if (!valid_coord(edit->x,edit->y) || expected == replacement)
            return HENKA_ERROR_INVALID_ARGUMENT;
        cx = chunk_coord(edit->x);
        cy = chunk_coord(edit->y);
        slot = cell_index(edit->x,edit->y,cx,cy);
        if (i == 0U || cx != previous_cx || cy != previous_cy)
        {
            size_t index;
            if (i != 0U)
            {
                if (cy < previous_cy || (cy == previous_cy && cx <= previous_cx))
                    return HENKA_ERROR_INVALID_ARGUMENT;
                if (existed && occupancy == 0) --final_chunks;
                if (!existed && occupancy > 0) ++final_chunks;
            }
            index = locate(map,cx,cy,&existed);
            occupancy = existed ? (int32_t)map->chunks[index].occupied : 0;
        }
        else if (slot <= previous_slot) return HENKA_ERROR_INVALID_ARGUMENT;
        if (read_cell(map,edit->x,edit->y) != expected) return HENKA_ERROR_INVALID_STATE;
        if (expected == 0U) ++occupancy;
        if (replacement == 0U) --occupancy;
        previous_cx = cx;
        previous_cy = cy;
        previous_slot = slot;
    }
    if (count != 0U)
    {
        if (existed && occupancy == 0) --final_chunks;
        if (!existed && occupancy > 0) ++final_chunks;
    }
    if (final_chunks > map->capacity) return HENKA_ERROR_LIMIT;
    /* Erase first so a command may exchange a full chunk for a new one.
     * All later insertions fit: only chunks occupied in the final state
     * can be created after the erase pass. */
    for (unsigned int pass = 0U; pass < 2U; ++pass)
        for (size_t i = 0U; i < count; ++i)
        {
            henka_tile2d_id replacement = reverse ? edits[i].before : edits[i].after;
            if ((replacement == 0U) == (pass == 0U))
                (void)write_cell(map,edits[i].x,edits[i].y,replacement);
        }
    return HENKA_SUCCESS;
}

static uint64_t variant_hash(uint64_t value)
{
    /* Unsigned arithmetic is intentionally modulo 2^64. */
    value ^= value >> 30U;
    value *= UINT64_C(0xbf58476d1ce4e5b9);
    value ^= value >> 27U;
    value *= UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31U);
}

henka_result henka_tilemap2d_resolve_variant(const henka_tilemap2d* map, int32_t x, int32_t y,
    const henka_tilemap2d_rule* rules, size_t count, uint64_t seed, henka_tile2d_id* out_variant)
{
    henka_tile2d_id tile;
    uint8_t mask;
    int32_t best = INT32_MIN;
    uint64_t total = 0U, pick;
    if (!valid_map(map) || !valid_coord(x,y) || out_variant == NULL ||
        count > HENKA_TILEMAP2D_MAX_RULES || (count != 0U && rules == NULL))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i = 0U; i < count; ++i)
        if (rules[i].terrain == 0U || rules[i].variant == 0U || rules[i].weight == 0U ||
            (rules[i].required & rules[i].forbidden) != 0U)
            return HENKA_ERROR_INVALID_ARGUMENT;
    tile = read_cell(map,x,y);
    if (tile == 0U) { *out_variant = 0U; return HENKA_SUCCESS; }
    (void)henka_tilemap2d_neighbor_mask(map,x,y,&mask);
    for (size_t i = 0U; i < count; ++i)
    {
        const henka_tilemap2d_rule* rule = &rules[i];
        if (rule->terrain != tile || (mask & rule->required) != rule->required ||
            (mask & rule->forbidden) != 0U || rule->priority < best) continue;
        if (rule->priority > best) { best = rule->priority; total = 0U; }
        total += rule->weight;
    }
    if (total == 0U) { *out_variant = tile; return HENKA_SUCCESS; }
    pick = variant_hash(seed ^ variant_hash(tile) ^
        ((uint64_t)(uint32_t)x << 32U) ^ (uint32_t)y) % total;
    for (size_t i = 0U; i < count; ++i)
    {
        const henka_tilemap2d_rule* rule = &rules[i];
        if (rule->terrain != tile || rule->priority != best ||
            (mask & rule->required) != rule->required || (mask & rule->forbidden) != 0U) continue;
        if (pick < rule->weight) { *out_variant = rule->variant; return HENKA_SUCCESS; }
        pick -= rule->weight;
    }
    return HENKA_ERROR_INVALID_STATE;
}
