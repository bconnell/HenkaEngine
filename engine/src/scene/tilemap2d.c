#include <henka/tilemap2d.h>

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
    return r.width > 0U && r.height > 0U &&
        (uint64_t)r.width * r.height <= HENKA_TILEMAP2D_MAX_RECT_CELLS && valid_coord(r.x,r.y) &&
        (int64_t)r.x + r.width - 1 <= HENKA_TILEMAP2D_COORD_LIMIT &&
        (int64_t)r.y + r.height - 1 <= HENKA_TILEMAP2D_COORD_LIMIT;
}
static int32_t chunk_coord(int32_t value)
{
    int32_t q = value / HENKA_TILEMAP2D_CHUNK_SIDE;
    if (value % HENKA_TILEMAP2D_CHUNK_SIDE < 0) --q;
    return q;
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
    int32_t last_x, last_y;
    size_t needed = 0U;
    if (!valid_map(map) || !valid_rect(rect)) return HENKA_ERROR_INVALID_ARGUMENT;
    last_x = rect.x + (int32_t)rect.width - 1; last_y = rect.y + (int32_t)rect.height - 1;
    if (tile != 0U)
    {
        for (int32_t cy = chunk_coord(rect.y); cy <= chunk_coord(last_y); ++cy)
            for (int32_t cx = chunk_coord(rect.x); cx <= chunk_coord(last_x); ++cx)
            {
                bool found;
                (void)locate(map,cx,cy,&found);
                if (!found && ++needed > map->capacity - map->count) return HENKA_ERROR_LIMIT;
            }
    }
    /* All required chunks were preflighted. Erasure can only free capacity. */
    for (int32_t y = rect.y; y <= last_y; ++y)
        for (int32_t x = rect.x; x <= last_x; ++x)
            (void)write_cell(map,x,y,tile);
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

henka_result henka_tilemap2d_decode(henka_tilemap2d* map, const uint8_t* bytes, size_t size)
{
    size_t count, chunks = 0U, previous_slot = 0U;
    int32_t previous_cx = 0, previous_cy = 0;
    if (!valid_map(map) || bytes == NULL || size < TILEMAP_WIRE_HEADER)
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
    if (chunks > map->capacity) return HENKA_ERROR_LIMIT;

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
