#ifndef SANDBOX3D_UV_PAINT_H
#define SANDBOX3D_UV_PAINT_H
#include <henka/persistence.h>
#include <henka/authoring_mesh.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/* A pixel art texture. Rows run top to bottom, as in the atlas viewport.
 * Palette index zero erases to transparent black. */
enum { SANDBOX3D_TILE=64 };
typedef struct sandbox3d_tile { unsigned char pixel[SANDBOX3D_TILE][SANDBOX3D_TILE]; } sandbox3d_tile;
typedef struct sandbox3d_paint
{
    sandbox3d_tile image,previous;
    bool history;
} sandbox3d_paint;

static inline uint32_t sandbox3d_ink(unsigned index)
{
    static const uint32_t colors[]={0,0x101522,0xffffff,0x657080,0xc42c42,0xff8433,
        0xffd650,0xa9da43,0x29945c,0x25dbd4,0x3789ed,0x30419b,0x8639bb,0xf761af,
        0xa35837,0xf6c392};
    return colors[index%16U];
}

static inline void sandbox3d_paint_swap(sandbox3d_paint* paint)
{
    if (!paint->history) return;
    const sandbox3d_tile temp=paint->image;
    paint->image=paint->previous;
    paint->previous=temp;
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

static inline henka_result sandbox3d_tile_write(const sandbox3d_tile* image,henka_settings* settings)
{
    for (unsigned y=0;y<SANDBOX3D_TILE;++y)
    {
        char key[32],row[SANDBOX3D_TILE+1];
        (void)snprintf(key,sizeof(key),"paint64.row%u",y);
        for (unsigned x=0;x<SANDBOX3D_TILE;++x)
        {
            if (image->pixel[y][x]>=16U) return HENKA_ERROR_INVALID_ARGUMENT;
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
