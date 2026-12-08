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
