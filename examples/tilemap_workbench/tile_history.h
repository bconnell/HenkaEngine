#ifndef HENKA_TILE_WORKBENCH_HISTORY_H
#define HENKA_TILE_WORKBENCH_HISTORY_H
#include <henka/tilemap2d.h>
#include <string.h>
#define TILE_HISTORY_CAPACITY 32U
#define TILE_BRUSH_MAX_CELLS 256U

typedef struct tile_history_record {
    henka_tilemap2d_edit edits[TILE_BRUSH_MAX_CELLS];
    size_t count;
    uint64_t before_revision,after_revision;
} tile_history_record;
typedef struct tile_history {
    tile_history_record records[TILE_HISTORY_CAPACITY];
    size_t count,cursor;
    uint64_t revision,saved_revision,last_revision;
} tile_history;

static inline bool tile_history_dirty(const tile_history* h) {return h->revision!=h->saved_revision;}
static inline void tile_history_saved(tile_history* h) {h->saved_revision=h->revision;}
static inline int32_t tile_history_chunk(int32_t v)
{
    return v>=0?v/HENKA_TILEMAP2D_CHUNK_SIDE:-1-(-(v+1)/HENKA_TILEMAP2D_CHUNK_SIDE);
}
/* Single authoritative map; caller must not edit it outside this history
 * between commands. Records are ordered exactly as apply_edits requires.
 * Capacity, conflict or invalid geometry leave map and history unchanged. */
static inline henka_result tile_history_paint(tile_history* h,henka_tilemap2d* map,
    henka_tilemap2d_rect rect,henka_tile2d_id tile)
{
    if (!h || !map || !rect.width || !rect.height || rect.width>TILE_BRUSH_MAX_CELLS/rect.height ||
        rect.x < -HENKA_TILEMAP2D_COORD_LIMIT || rect.y < -HENKA_TILEMAP2D_COORD_LIMIT ||
        rect.x > HENKA_TILEMAP2D_COORD_LIMIT || rect.y > HENKA_TILEMAP2D_COORD_LIMIT ||
        (int32_t)(rect.width-1U)>HENKA_TILEMAP2D_COORD_LIMIT-rect.x ||
        (int32_t)(rect.height-1U)>HENKA_TILEMAP2D_COORD_LIMIT-rect.y) return HENKA_ERROR_INVALID_ARGUMENT;
    tile_history_record record={0};
    const int32_t end_x=rect.x+(int32_t)rect.width-1,end_y=rect.y+(int32_t)rect.height-1;
    const int32_t first_cx=tile_history_chunk(rect.x),last_cx=tile_history_chunk(end_x);
    const int32_t first_cy=tile_history_chunk(rect.y),last_cy=tile_history_chunk(end_y);
    for (int32_t cy=first_cy;cy<=last_cy;++cy)
        for (int32_t cx=first_cx;cx<=last_cx;++cx)
        {
            const int32_t bx=cx*HENKA_TILEMAP2D_CHUNK_SIDE,by=cy*HENKA_TILEMAP2D_CHUNK_SIDE;
            const int32_t x0=bx>rect.x?bx:rect.x,y0=by>rect.y?by:rect.y;
            const int32_t x1=bx+HENKA_TILEMAP2D_CHUNK_SIDE-1<end_x?bx+HENKA_TILEMAP2D_CHUNK_SIDE-1:end_x;
            const int32_t y1=by+HENKA_TILEMAP2D_CHUNK_SIDE-1<end_y?by+HENKA_TILEMAP2D_CHUNK_SIDE-1:end_y;
            for (int32_t y=y0;y<=y1;++y)
                for (int32_t x=x0;x<=x1;++x)
                {
                    henka_tile2d_id old;
                    const henka_result r=henka_tilemap2d_get(map,x,y,&old);
                    if (r!=HENKA_SUCCESS) return r;
                    if (old!=tile) record.edits[record.count++]=(henka_tilemap2d_edit){x,y,old,tile};
                }
        }
    if (!record.count) return HENKA_SUCCESS;
    if (h->last_revision==UINT64_MAX) return HENKA_ERROR_LIMIT;
    record.before_revision=h->revision; record.after_revision=h->last_revision+1U;
    const henka_result r=henka_tilemap2d_apply_edits(map,record.edits,record.count,false);
    if (r!=HENKA_SUCCESS) return r;
    h->count=h->cursor;
    if (h->count==TILE_HISTORY_CAPACITY)
    {
        memmove(h->records,h->records+1U,(TILE_HISTORY_CAPACITY-1U)*sizeof(h->records[0]));
        --h->count;
    }
    h->records[h->count++]=record; h->cursor=h->count;
    h->revision=h->last_revision=record.after_revision;
    return HENKA_SUCCESS;
}
static inline henka_result tile_history_step(tile_history* h,henka_tilemap2d* map,bool redo)
{
    if (!h || !map) return HENKA_ERROR_INVALID_ARGUMENT;
    if (redo?h->cursor==h->count:h->cursor==0U) return HENKA_ERROR_INVALID_STATE;
    const tile_history_record* r=&h->records[redo?h->cursor:h->cursor-1U];
    const henka_result result=henka_tilemap2d_apply_edits(map,r->edits,r->count,!redo);
    if (result!=HENKA_SUCCESS) return result;
    if (redo) ++h->cursor; else --h->cursor;
    h->revision=redo?r->after_revision:r->before_revision;
    return HENKA_SUCCESS;
}
#endif
