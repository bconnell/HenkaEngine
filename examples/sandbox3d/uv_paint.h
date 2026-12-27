#ifndef SANDBOX3D_UV_PAINT_H
#define SANDBOX3D_UV_PAINT_H
#include <henka/persistence.h>
#include <henka/memory.h>
#include <henka/authoring_mesh.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* A pixel art texture. Rows run top to bottom, as in the atlas viewport.
 * Palette index zero erases to transparent black. */
enum { SANDBOX3D_TILE=64 };
typedef struct sandbox3d_tile { unsigned char pixel[SANDBOX3D_TILE][SANDBOX3D_TILE]; } sandbox3d_tile;
/* Each edit owns one reversible difference. Sparse records store a 12-bit
 * texel offset and four changed bits. Dense records pack two changes per byte.
 * Both stacks belong to one object. Never shallow-copy a live stack. */
typedef struct sandbox3d_paint_edit
{
    struct sandbox3d_paint_edit* next;
    size_t sparse_count; /* Zero denotes a dense record. */
} sandbox3d_paint_edit;

typedef struct sandbox3d_paint
{
    sandbox3d_tile image;
    sandbox3d_paint_edit* undo;
    sandbox3d_paint_edit* redo;
    bool fill_mode; /* Per-object tool preference, outside the image history. */
} sandbox3d_paint;

static inline void sandbox3d_paint_clear_stack(sandbox3d_paint_edit** stack)
{
    while (*stack)
    {
        sandbox3d_paint_edit* edit = *stack;
        *stack = edit->next;
        henka_free(edit);
    }
}

static inline void sandbox3d_paint_clear_history(sandbox3d_paint* paint)
{
    sandbox3d_paint_clear_stack(&paint->undo);
    sandbox3d_paint_clear_stack(&paint->redo);
}

static inline bool sandbox3d_tile_valid(const sandbox3d_tile* image)
{
    if (!image) return false;
    for (size_t y = 0; y < SANDBOX3D_TILE; ++y)
        for (size_t x = 0; x < SANDBOX3D_TILE; ++x)
            if (image->pixel[y][x] >= 16U) return false;
    return true;
}

static inline henka_result sandbox3d_paint_commit(sandbox3d_paint* paint, const sandbox3d_tile* image)
{
    if (!paint || !sandbox3d_tile_valid(image) || !sandbox3d_tile_valid(&paint->image))
        return HENKA_ERROR_INVALID_ARGUMENT;
    enum { pixels = SANDBOX3D_TILE * SANDBOX3D_TILE };
    _Static_assert(pixels <= 4096 && pixels % 2 == 0, "Paint record format requires even 12-bit offsets");
    const unsigned char* before = (const unsigned char*)&paint->image.pixel;
    const unsigned char* after = (const unsigned char*)&image->pixel;
    size_t changed = 0;
    for (size_t i = 0; i < pixels; ++i)
        if (before[i] != after[i]) ++changed;
    if (!changed) return HENKA_SUCCESS;

    const bool sparse = changed * sizeof(uint16_t) < pixels / 2;
    const size_t bytes = sparse ? changed * sizeof(uint16_t) : pixels / 2;
    sandbox3d_paint_edit* edit = henka_malloc(sizeof(*edit) + bytes);
    if (!edit) return HENKA_ERROR_OUT_OF_MEMORY;
    edit->sparse_count = sparse ? changed : 0;
    if (sparse)
    {
        uint16_t* out = (uint16_t*)(edit + 1);
        for (size_t i = 0; i < pixels; ++i)
            if (before[i] != after[i])
                *out++ = (uint16_t)((i << 4) | (size_t)(before[i] ^ after[i]));
    }
    else
    {
        unsigned char* out = (unsigned char*)(edit + 1);
        for (size_t i = 0; i < pixels; i += 2)
            *out++ = (unsigned char)((before[i] ^ after[i]) | ((before[i+1] ^ after[i+1]) << 4));
    }
    sandbox3d_paint_clear_stack(&paint->redo);
    edit->next = paint->undo;
    paint->undo = edit;
    paint->image = *image;
    return HENKA_SUCCESS;
}

static inline bool sandbox3d_paint_move_history(sandbox3d_paint* paint, bool undo)
{
    sandbox3d_paint_edit** from = undo ? &paint->undo : &paint->redo;
    sandbox3d_paint_edit** to = undo ? &paint->redo : &paint->undo;
    sandbox3d_paint_edit* edit = *from;
    if (!edit) return false;
    unsigned char* image = (unsigned char*)&paint->image.pixel;
    if (edit->sparse_count)
    {
        const uint16_t* data = (const uint16_t*)(edit + 1);
        for (size_t i = 0; i < edit->sparse_count; ++i)
            image[data[i] >> 4] ^= (unsigned char)(data[i] & 15U);
    }
    else
    {
        const unsigned char* data = (const unsigned char*)(edit + 1);
        for (size_t i = 0; i < sizeof(paint->image.pixel); i += 2)
        {
            image[i] ^= (unsigned char)(data[i/2] & 15U);
            image[i+1] ^= (unsigned char)(data[i/2] >> 4);
        }
    }
    *from = edit->next;
    edit->next = *to;
    *to = edit;
    return true;
}

static inline uint32_t sandbox3d_ink(unsigned index)
{
    static const uint32_t colors[]={0,0x101522,0xffffff,0x657080,0xc42c42,0xff8433,
        0xffd650,0xa9da43,0x29945c,0x25dbd4,0x3789ed,0x30419b,0x8639bb,0xf761af,
        0xa35837,0xf6c392};
    return colors[index%16U];
}

static inline bool sandbox3d_paint_line(sandbox3d_tile* image,int x,int y,int u,int v,unsigned ink)
{
    if (!image || ink>=16U || (unsigned)x>=SANDBOX3D_TILE || (unsigned)y>=SANDBOX3D_TILE ||
        (unsigned)u>=SANDBOX3D_TILE || (unsigned)v>=SANDBOX3D_TILE) return false;
    const int dx=abs(u-x),dy=-abs(v-y),sx=x<u?1:-1,sy=y<v?1:-1;
    int error=dx+dy;
    for (;;)
    {
        image->pixel[y][x]=(unsigned char)ink;
        if (x==u && y==v) return true;
        const int twice=2*error;
        if (twice>=dy) {error+=dy;x+=sx;}
        if (twice<=dx) {error+=dx;y+=sy;}
    }
}

/* Four-connected bucket. Enqueue each texel once by marking it on entry.
 * Scratch is exactly one offset per texel, independent of region shape. */
static inline bool sandbox3d_paint_fill(sandbox3d_tile* image, int x, int y, unsigned ink)
{
    if (!image || ink >= 16U || (unsigned)x >= SANDBOX3D_TILE || (unsigned)y >= SANDBOX3D_TILE)
        return false;
    const unsigned char original = image->pixel[y][x];
    if (original == ink) return true;
    uint16_t queue[SANDBOX3D_TILE * SANDBOX3D_TILE];
    size_t count = 0;
    queue[count++] = (uint16_t)(y * SANDBOX3D_TILE + x);
    image->pixel[y][x] = (unsigned char)ink;
    for (size_t head = 0; head < count; ++head)
    {
        static const int dx[] = {1, -1, 0, 0};
        static const int dy[] = {0, 0, 1, -1};
        for (size_t k = 0; k < 4; ++k)
        {
            const int u = queue[head] % SANDBOX3D_TILE + dx[k];
            const int v = queue[head] / SANDBOX3D_TILE + dy[k];
            if ((unsigned)u >= SANDBOX3D_TILE || (unsigned)v >= SANDBOX3D_TILE ||
                image->pixel[v][u] != original) continue;
            image->pixel[v][u] = (unsigned char)ink;
            queue[count++] = (uint16_t)(v * SANDBOX3D_TILE + u);
        }
    }
    return true;
}

static inline henka_result sandbox3d_tile_write(const sandbox3d_tile* image,henka_settings* settings)
{
    if (!settings || !sandbox3d_tile_valid(image)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (unsigned y=0;y<SANDBOX3D_TILE;++y)
    {
        char key[32],row[SANDBOX3D_TILE+1];
        (void)snprintf(key,sizeof(key),"paint64.row%u",y);
        for (unsigned x=0;x<SANDBOX3D_TILE;++x)
        {
            row[x]="0123456789abcdef"[image->pixel[y][x]];
        }
        row[SANDBOX3D_TILE]=0;
        henka_result r=henka_settings_set_string(settings,key,row);
        if (r!=HENKA_SUCCESS) return r;
    }
    return HENKA_SUCCESS;
}

static inline henka_result sandbox3d_tile_read(sandbox3d_tile* image,const henka_settings* settings)
{
    if (!image || !settings) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_tile next;
    const char* digits="0123456789abcdef";
    for (unsigned y=0;y<SANDBOX3D_TILE;++y)
    {
        char key[32];
        (void)snprintf(key,sizeof(key),"paint64.row%u",y);
        const char* row=henka_settings_get_string(settings,key,NULL);
        if (!row || strlen(row)!=SANDBOX3D_TILE) return HENKA_ERROR_ASSET_SOURCE;
        for (unsigned x=0;x<SANDBOX3D_TILE;++x)
        {
            const char* p=strchr(digits,row[x]);
            if (!p) return HENKA_ERROR_ASSET_SOURCE;
            next.pixel[y][x]=(unsigned char)(p-digits);
        }
    }
    *image=next;
    return HENKA_SUCCESS;
}

static inline henka_result sandbox3d_tile_export(const sandbox3d_tile* image,const char* path)
{
    if (!sandbox3d_tile_valid(image)) return HENKA_ERROR_INVALID_ARGUMENT;
    unsigned char rgba[SANDBOX3D_TILE*SANDBOX3D_TILE*4];
    size_t n=0;
    for (size_t y=0;y<SANDBOX3D_TILE;++y)
    for (size_t x=0;x<SANDBOX3D_TILE;++x)
    {
        const unsigned index=image->pixel[y][x];
        const uint32_t color=sandbox3d_ink(index);
        rgba[n++]=(unsigned char)(color>>16);
        rgba[n++]=(unsigned char)(color>>8);
        rgba[n++]=(unsigned char)color;
        rgba[n++]=(unsigned char)(index?255:0);
    }
    return henka_authoring_save_tga(path,rgba,sizeof(rgba),SANDBOX3D_TILE,SANDBOX3D_TILE);
}
#endif
