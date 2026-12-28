#ifndef SANDBOX3D_UV_PAINT_H
#define SANDBOX3D_UV_PAINT_H
#include <henka/persistence.h>
#include <henka/memory.h>
#include <henka/authoring_mesh.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

/* A pixel art texture. Rows run top to bottom, as in the atlas viewport.
 * Palette index zero erases to transparent black. */
enum { SANDBOX3D_TILE=64 };
typedef struct sandbox3d_tile { unsigned char pixel[SANDBOX3D_TILE][SANDBOX3D_TILE]; } sandbox3d_tile;
typedef struct sandbox3d_layer
{
    sandbox3d_tile image;
    bool hidden;
} sandbox3d_layer;

typedef enum sandbox3d_paint_action
{
    SANDBOX3D_LAYER_PIXELS, SANDBOX3D_LAYER_ADD, SANDBOX3D_LAYER_DELETE,
    SANDBOX3D_LAYER_VISIBILITY, SANDBOX3D_LAYER_RAISE, SANDBOX3D_LAYER_LOWER,
    SANDBOX3D_LAYER_DUPLICATE, SANDBOX3D_LAYER_MERGE_DOWN
} sandbox3d_paint_action;

/* Each edit owns one reversible difference. Sparse records store a 12-bit
 * texel offset and four changed bits. Dense records pack two changes per byte.
 * Both stacks belong to one object. Never shallow-copy a live stack. */
typedef struct sandbox3d_paint_edit
{
    struct sandbox3d_paint_edit* next;
    sandbox3d_paint_action kind;
    sandbox3d_layer* detached;
    size_t index;
    size_t sparse_count; /* Zero denotes a dense record. */
} sandbox3d_paint_edit;

typedef struct sandbox3d_paint
{
    sandbox3d_tile image;
    sandbox3d_layer** layers;
    size_t active, extra, capacity;
    bool base_hidden;
    sandbox3d_paint_edit* undo;
    sandbox3d_paint_edit* redo;
    unsigned radius;
    uint64_t edit_revision; /* Transient gesture guard, independent of serialized pixels. */
    bool fill_mode; /* Per-object tool preference, outside the image history. */
} sandbox3d_paint;

static inline void sandbox3d_paint_clear_stack(sandbox3d_paint_edit** stack)
{
    while (*stack)
    {
        sandbox3d_paint_edit* edit = *stack;
        *stack = edit->next;
        henka_free(edit->detached);
        henka_free(edit);
    }
}

static inline void sandbox3d_paint_clear_history(sandbox3d_paint* paint)
{
    sandbox3d_paint_clear_stack(&paint->undo);
    sandbox3d_paint_clear_stack(&paint->redo);
}

static inline void sandbox3d_paint_destroy(sandbox3d_paint* paint)
{
    sandbox3d_paint_clear_history(paint);
    for (size_t i = 0; i < paint->extra; ++i) henka_free(paint->layers[i]);
    henka_free(paint->layers);
    *paint = (sandbox3d_paint){0};
}

static inline sandbox3d_tile* sandbox3d_active_tile(sandbox3d_paint* paint)
{
    return paint->active ? &paint->layers[paint->active-1]->image : &paint->image;
}

static inline bool sandbox3d_layer_hidden(const sandbox3d_paint* paint, size_t index)
{
    return index ? paint->layers[index-1]->hidden : paint->base_hidden;
}

/* Composite bottom to top. Indexed ink is either fully opaque or transparent.
 * A drag substitutes its candidate for the selected layer only. */
static inline void sandbox3d_paint_composite(const sandbox3d_paint* paint,
    const sandbox3d_tile* candidate, sandbox3d_tile* out)
{
    if (paint->base_hidden) memset(out,0,sizeof(*out));
    else *out = candidate && !paint->active ? *candidate : paint->image;
    for (size_t i = 0; i < paint->extra; ++i)
    {
        if (paint->layers[i]->hidden) continue;
        const sandbox3d_tile* layer = candidate && paint->active == i+1
            ? candidate : &paint->layers[i]->image;
        for (size_t y = 0; y < SANDBOX3D_TILE; ++y)
            for (size_t x = 0; x < SANDBOX3D_TILE; ++x)
                if (layer->pixel[y][x]) out->pixel[y][x] = layer->pixel[y][x];
    }
}

static inline henka_result sandbox3d_layer_reserve(sandbox3d_paint* paint, size_t count)
{
    if (count <= paint->capacity) return HENKA_SUCCESS;
    if (count > SIZE_MAX / sizeof(*paint->layers)) return HENKA_ERROR_LIMIT;
    sandbox3d_layer** layers = henka_realloc(paint->layers, count * sizeof(*layers));
    if (!layers) return HENKA_ERROR_OUT_OF_MEMORY;
    paint->layers = layers;
    paint->capacity = count;
    return HENKA_SUCCESS;
}

/* Exactly one owner for a removed layer. Capacity never shrinks while an
 * edit can return it to the stack, so undo and redo need no allocation. */
static inline void sandbox3d_layer_replay(sandbox3d_paint* paint, sandbox3d_paint_edit* edit, bool undo)
{
    const size_t index = edit->index;
    if (edit->kind == SANDBOX3D_LAYER_MERGE_DOWN)
    {
        /* Swap opaque texels with the lower image. The detached layer
         * holds displaced values, including zero. A bit per texel records
         * coverage so the same swap restores both images on undo. */
        const unsigned char* mask = (const unsigned char*)(edit+1);
        sandbox3d_layer* upper = undo ? edit->detached : paint->layers[index-1];
        unsigned char* src = (unsigned char*)&upper->image.pixel;
        sandbox3d_tile* lower = index==1 ? &paint->image : &paint->layers[index-2]->image;
        unsigned char* dst = (unsigned char*)&lower->pixel;
        for (size_t i=0;i<sizeof(upper->image.pixel);++i)
            if (mask[i/8] & (1U << (i%8)))
            {
                const unsigned char value=src[i];
                src[i]=dst[i];
                dst[i]=value;
            }
    }
    if (edit->kind == SANDBOX3D_LAYER_VISIBILITY)
    {
        bool* hidden = index ? &paint->layers[index-1]->hidden : &paint->base_hidden;
        *hidden = !*hidden;
        paint->active = index;
    }
    else if (edit->kind == SANDBOX3D_LAYER_RAISE || edit->kind == SANDBOX3D_LAYER_LOWER)
    {
        const size_t other = edit->kind == SANDBOX3D_LAYER_RAISE ? index+1 : index-1;
        sandbox3d_layer* temp = paint->layers[index-1];
        paint->layers[index-1] = paint->layers[other-1];
        paint->layers[other-1] = temp;
        paint->active = undo ? index : other;
    }
    else if (edit->detached)
    {
        const size_t at = index-1;
        memmove(paint->layers+at+1,paint->layers+at,(paint->extra-at)*sizeof(*paint->layers));
        paint->layers[at] = edit->detached;
        edit->detached = NULL;
        ++paint->extra;
        paint->active = index;
    }
    else
    {
        const size_t at = index-1;
        edit->detached = paint->layers[at];
        --paint->extra;
        memmove(paint->layers+at,paint->layers+at+1,(paint->extra-at)*sizeof(*paint->layers));
        paint->active = at;
    }
}

static inline henka_result sandbox3d_layer_change(sandbox3d_paint* paint, sandbox3d_paint_action action)
{
    if (!paint || action < SANDBOX3D_LAYER_ADD || action > SANDBOX3D_LAYER_MERGE_DOWN)
        return HENKA_ERROR_INVALID_ARGUMENT;
    if ((action == SANDBOX3D_LAYER_DELETE && !paint->active) ||
        (action == SANDBOX3D_LAYER_LOWER && paint->active < 2) ||
        (action == SANDBOX3D_LAYER_RAISE && (!paint->active || paint->active == paint->extra)))
        return HENKA_ERROR_INVALID_STATE;
    const bool merge = action == SANDBOX3D_LAYER_MERGE_DOWN;
    if (merge && (!paint->active || sandbox3d_layer_hidden(paint,paint->active) ||
        sandbox3d_layer_hidden(paint,paint->active-1))) return HENKA_ERROR_INVALID_STATE;
    const size_t mask_bytes = merge ? (sizeof(paint->image.pixel)+7)/8 : 0;
    sandbox3d_paint_edit* edit = henka_calloc(1,sizeof(*edit)+mask_bytes);
    if (!edit) return HENKA_ERROR_OUT_OF_MEMORY;
    edit->kind = action;
    edit->index = paint->active;
    if (merge)
    {
        unsigned char* mask = (unsigned char*)(edit+1);
        const unsigned char* src = (const unsigned char*)&sandbox3d_active_tile(paint)->pixel;
        for (size_t i=0;i<sizeof(paint->image.pixel);++i)
            if (src[i]) mask[i/8] |= (unsigned char)(1U << (i%8));
    }
    if (action == SANDBOX3D_LAYER_ADD || action == SANDBOX3D_LAYER_DUPLICATE)
    {
        edit->detached = henka_calloc(1,sizeof(*edit->detached));
        const henka_result result = edit->detached
            ? sandbox3d_layer_reserve(paint,paint->extra+1) : HENKA_ERROR_OUT_OF_MEMORY;
        if (result != HENKA_SUCCESS)
        {
            henka_free(edit->detached);
            henka_free(edit);
            return result;
        }
        if (action == SANDBOX3D_LAYER_DUPLICATE)
        {
            edit->detached->image = *sandbox3d_active_tile(paint);
            edit->detached->hidden = sandbox3d_layer_hidden(paint,paint->active);
        }
        ++edit->index;
    }
    sandbox3d_layer_replay(paint,edit,false);
    sandbox3d_paint_clear_stack(&paint->redo);
    edit->next = paint->undo;
    paint->undo = edit;
    ++paint->edit_revision;
    return HENKA_SUCCESS;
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
    if (!paint || !sandbox3d_tile_valid(image) || !sandbox3d_tile_valid(sandbox3d_active_tile(paint)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    if (sandbox3d_layer_hidden(paint,paint->active)) return HENKA_ERROR_INVALID_STATE;
    enum { pixels = SANDBOX3D_TILE * SANDBOX3D_TILE };
    _Static_assert(pixels <= 4096 && pixels % 2 == 0, "Paint record format requires even 12-bit offsets");
    const unsigned char* before = (const unsigned char*)&sandbox3d_active_tile(paint)->pixel;
    const unsigned char* after = (const unsigned char*)&image->pixel;
    size_t changed = 0;
    for (size_t i = 0; i < pixels; ++i)
        if (before[i] != after[i]) ++changed;
    if (!changed) return HENKA_SUCCESS;

    const bool sparse = changed * sizeof(uint16_t) < pixels / 2;
    const size_t bytes = sparse ? changed * sizeof(uint16_t) : pixels / 2;
    sandbox3d_paint_edit* edit = henka_malloc(sizeof(*edit) + bytes);
    if (!edit) return HENKA_ERROR_OUT_OF_MEMORY;
    edit->kind = SANDBOX3D_LAYER_PIXELS;
    edit->index = paint->active;
    edit->detached = NULL;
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
    ++paint->edit_revision;
    *sandbox3d_active_tile(paint) = *image;
    return HENKA_SUCCESS;
}

typedef enum sandbox3d_tile_transform
{
    SANDBOX3D_FLIP_HORIZONTAL,
    SANDBOX3D_FLIP_VERTICAL,
    SANDBOX3D_ROTATE_CLOCKWISE,
    SANDBOX3D_ROTATE_COUNTERCLOCKWISE
} sandbox3d_tile_transform;

/* Atlas row zero is the top. Permute palette indices, including erased
 * texels, without resampling or changing the mesh's UV coordinates. */
static inline henka_result sandbox3d_transform_layer(sandbox3d_paint* paint,
    sandbox3d_tile_transform operation)
{
    if (!paint || paint->active>paint->extra) return HENKA_ERROR_INVALID_ARGUMENT;
    if (sandbox3d_layer_hidden(paint,paint->active)) return HENKA_ERROR_INVALID_STATE;
    const sandbox3d_tile* source=sandbox3d_active_tile(paint);
    sandbox3d_tile result;
    const size_t last=SANDBOX3D_TILE-1;
    for (size_t y=0;y<SANDBOX3D_TILE;++y)
        for (size_t x=0;x<SANDBOX3D_TILE;++x)
        {
            const unsigned char ink=source->pixel[y][x];
            switch (operation)
            {
                case SANDBOX3D_FLIP_HORIZONTAL: result.pixel[y][last-x]=ink; break;
                case SANDBOX3D_FLIP_VERTICAL: result.pixel[last-y][x]=ink; break;
                case SANDBOX3D_ROTATE_CLOCKWISE: result.pixel[x][last-y]=ink; break;
                case SANDBOX3D_ROTATE_COUNTERCLOCKWISE: result.pixel[last-x][y]=ink; break;
                default: return HENKA_ERROR_INVALID_ARGUMENT;
            }
        }
    return sandbox3d_paint_commit(paint,&result);
}

static inline bool sandbox3d_paint_move_history(sandbox3d_paint* paint, bool undo)
{
    sandbox3d_paint_edit** from = undo ? &paint->undo : &paint->redo;
    sandbox3d_paint_edit** to = undo ? &paint->redo : &paint->undo;
    sandbox3d_paint_edit* edit = *from;
    if (!edit) return false;
    if (edit->kind != SANDBOX3D_LAYER_PIXELS) sandbox3d_layer_replay(paint,edit,undo);
    else
    {
        paint->active = edit->index;
        unsigned char* image = (unsigned char*)&sandbox3d_active_tile(paint)->pixel;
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
    }
    *from = edit->next;
    edit->next = *to;
    *to = edit;
    ++paint->edit_revision;
    return true;
}

static inline uint32_t sandbox3d_ink(unsigned index)
{
    static const uint32_t colors[]={0,0x101522,0xffffff,0x657080,0xc42c42,0xff8433,
        0xffd650,0xa9da43,0x29945c,0x25dbd4,0x3789ed,0x30419b,0x8639bb,0xf761af,
        0xa35837,0xf6c392};
    return colors[index%16U];
}

/* A disk reaching the opposite corner already covers the entire tile. */
static inline unsigned sandbox3d_paint_full_radius(void)
{
    return (unsigned)ceil(hypot(SANDBOX3D_TILE-1,SANDBOX3D_TILE-1));
}

static inline bool sandbox3d_paint_brush(sandbox3d_tile* image,int x,int y,int u,int v,
    unsigned ink,unsigned radius)
{
    if (!image || ink>=16U || (unsigned)x>=SANDBOX3D_TILE || (unsigned)y>=SANDBOX3D_TILE ||
        (unsigned)u>=SANDBOX3D_TILE || (unsigned)v>=SANDBOX3D_TILE) return false;
    if (radius>=sandbox3d_paint_full_radius())
    {
        memset(image->pixel,(int)ink,sizeof(image->pixel));
        return true;
    }
    const int r=(int)radius;
    const int dx=abs(u-x),dy=-abs(v-y),sx=x<u?1:-1,sy=y<v?1:-1;
    int error=dx+dy;
    for (;;)
    {
        if (!r) image->pixel[y][x]=(unsigned char)ink;
        else for (int row=y>r ? y-r : 0;row<=y+r && row<SANDBOX3D_TILE;++row)
        {
            const int offset=row-y;
            const int span=(int)sqrt((double)(r*r-offset*offset));
            const int left=x>span ? x-span : 0;
            const int right=x+span<SANDBOX3D_TILE ? x+span : SANDBOX3D_TILE-1;
            memset(&image->pixel[row][left],(int)ink,(size_t)(right-left+1));
        }
        if (x==u && y==v) return true;
        const int twice=2*error;
        if (twice>=dy) {error+=dy;x+=sx;}
        if (twice<=dx) {error+=dx;y+=sy;}
    }
}

static inline bool sandbox3d_paint_line(sandbox3d_tile* image,int x,int y,int u,int v,unsigned ink)
{
    return sandbox3d_paint_brush(image,x,y,u,v,ink,0U);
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

static inline henka_result sandbox3d_tile_write_index(const sandbox3d_tile* image,henka_settings* settings,size_t layer)
{
    if (!settings || !sandbox3d_tile_valid(image)) return HENKA_ERROR_INVALID_ARGUMENT;
    for (unsigned y=0;y<SANDBOX3D_TILE;++y)
    {
        char key[64],row[SANDBOX3D_TILE+1];
        if (layer == SIZE_MAX) (void)snprintf(key,sizeof(key),"material.paint64.row%u",y);
        else if (layer) (void)snprintf(key,sizeof(key),"paint64.layer%zu.row%u",layer,y);
        else (void)snprintf(key,sizeof(key),"paint64.row%u",y);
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

static inline henka_result sandbox3d_tile_read_index(sandbox3d_tile* image,const henka_settings* settings,size_t layer)
{
    if (!image || !settings) return HENKA_ERROR_INVALID_ARGUMENT;
    sandbox3d_tile next;
    const char* digits="0123456789abcdef";
    for (unsigned y=0;y<SANDBOX3D_TILE;++y)
    {
        char key[64];
        if (layer == SIZE_MAX) (void)snprintf(key,sizeof(key),"material.paint64.row%u",y);
        else if (layer) (void)snprintf(key,sizeof(key),"paint64.layer%zu.row%u",layer,y);
        else (void)snprintf(key,sizeof(key),"paint64.row%u",y);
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

static inline henka_result sandbox3d_tile_read(sandbox3d_tile* image, const henka_settings* settings)
{
    return sandbox3d_tile_read_index(image,settings,0);
}

static inline henka_result sandbox3d_tile_write(const sandbox3d_tile* image, henka_settings* settings)
{
    return sandbox3d_tile_write_index(image,settings,0);
}

static inline henka_result sandbox3d_paint_write(const sandbox3d_paint* paint, henka_settings* settings)
{
    henka_result r = sandbox3d_tile_write(&paint->image, settings);
    if (r != HENKA_SUCCESS || (!paint->extra && !paint->base_hidden)) return r;
    char value[32], key[64];
    (void)snprintf(value,sizeof(value),"%zu",paint->extra);
    r = henka_settings_set_string(settings,"paint64.extra",value);
    (void)snprintf(value,sizeof(value),"%zu",paint->active);
    if (r == HENKA_SUCCESS) r = henka_settings_set_string(settings,"paint64.active",value);
    for (size_t i = 0; r == HENKA_SUCCESS && i <= paint->extra; ++i)
    {
        (void)snprintf(key,sizeof(key),"paint64.layer%zu.hidden",i);
        r = henka_settings_set_string(settings,key,sandbox3d_layer_hidden(paint,i) ? "1" : "0");
        if (r == HENKA_SUCCESS && i)
            r = sandbox3d_tile_write_index(&paint->layers[i-1]->image,settings,i);
    }
    return r;
}

static inline bool sandbox3d_paint_index(const char* str, size_t* index)
{
    if (!str || !*str || (str[0]=='0' && str[1])) return false;
    size_t n = 0;
    for (; *str; ++str)
    {
        if (*str < '0' || *str > '9') return false;
        const unsigned digit = (unsigned)(*str - '0');
        if (n > (SIZE_MAX-digit)/10U) return false;
        n = n*10U + digit;
    }
    *index = n;
    return true;
}

static inline henka_result sandbox3d_paint_read(sandbox3d_paint* paint, const henka_settings* settings)
{
    sandbox3d_paint next = {0};
    size_t extra = 0;
    if (!sandbox3d_paint_index(henka_settings_get_string(settings,"paint64.extra",NULL),&extra) ||
        !sandbox3d_paint_index(henka_settings_get_string(settings,"paint64.active",NULL),&next.active) ||
        next.active > extra || extra >= henka_settings_get_entry_count(settings)/SANDBOX3D_TILE)
        return HENKA_ERROR_ASSET_SOURCE;
    henka_result r = sandbox3d_tile_read(&next.image,settings);
    if (r == HENKA_SUCCESS) r = sandbox3d_layer_reserve(&next,extra);
    for (size_t i = 0; r == HENKA_SUCCESS && i <= extra; ++i)
    {
        char key[64];
        (void)snprintf(key,sizeof(key),"paint64.layer%zu.hidden",i);
        const char* hidden = henka_settings_get_string(settings,key,NULL);
        if (!hidden || (strcmp(hidden,"0") && strcmp(hidden,"1")))
        {
            r = HENKA_ERROR_ASSET_SOURCE;
            break;
        }
        if (!i) next.base_hidden = hidden[0]=='1';
        else
        {
            sandbox3d_layer* layer = henka_calloc(1,sizeof(*layer));
            if (!layer) { r = HENKA_ERROR_OUT_OF_MEMORY; break; }
            next.layers[next.extra++] = layer;
            layer->hidden = hidden[0]=='1';
            r = sandbox3d_tile_read_index(&layer->image,settings,i);
        }
    }
    if (r != HENKA_SUCCESS) sandbox3d_paint_destroy(&next);
    else
    {
        sandbox3d_paint_destroy(paint);
        *paint = next;
    }
    return r;
}

#define SANDBOX3D_PAINT_PREFIX "runtime/native-authoring/paint64-v1/"

static inline void sandbox3d_paint_identity(const sandbox3d_tile* tile, char* key, size_t size)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t y = 0; y < SANDBOX3D_TILE; ++y)
        for (size_t x = 0; x < SANDBOX3D_TILE; ++x)
            hash = (hash ^ tile->pixel[y][x]) * UINT64_C(1099511628211);
    (void)snprintf(key,size,SANDBOX3D_PAINT_PREFIX "%016llx",(unsigned long long)hash);
}

/* Atlas rows and TGA start at the top. The UV origin is bottom left. */
static inline void sandbox3d_tile_rgba(const sandbox3d_tile* image,bool bottom_first,unsigned char* rgba)
{
    size_t n=0;
    for (size_t y=0;y<SANDBOX3D_TILE;++y)
    for (size_t x=0;x<SANDBOX3D_TILE;++x)
    {
        const unsigned index=image->pixel[bottom_first ? SANDBOX3D_TILE-1-y : y][x];
        const uint32_t color=sandbox3d_ink(index);
        rgba[n++]=(unsigned char)(color>>16);
        rgba[n++]=(unsigned char)(color>>8);
        rgba[n++]=(unsigned char)color;
        rgba[n++]=(unsigned char)(index?255:0);
    }
}

static inline henka_result sandbox3d_tile_export(const sandbox3d_tile* image,const char* path)
{
    if (!sandbox3d_tile_valid(image)) return HENKA_ERROR_INVALID_ARGUMENT;
    unsigned char rgba[SANDBOX3D_TILE*SANDBOX3D_TILE*4];
    sandbox3d_tile_rgba(image,false,rgba);
    return henka_authoring_save_tga(path,rgba,sizeof(rgba),SANDBOX3D_TILE,SANDBOX3D_TILE);
}
#endif
