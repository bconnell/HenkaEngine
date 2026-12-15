#include "rectangle_selection.h"
#include <stdio.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)

int main(void)
{
    tile_selection_rect r={0};
    CHECK(tile_selection_rectangle(-1,-1,-16,-16,-1000000,999999,256,&r));
    CHECK(r.x==-16 && r.y==-16 && r.width==16U && r.height==16U);
    CHECK(tile_selection_rectangle(-1000000,999999,-1000000,999999,-1000000,999999,256,&r));
    CHECK(r.x==-1000000 && r.y==999999 && r.width==1U && r.height==1U);
    CHECK(!tile_selection_rectangle(0,0,16,16,-1000000,999999,256,&r));
    CHECK(!tile_selection_rectangle(0,0,1000000,0,-1000000,999999,256,&r));
    CHECK(!tile_selection_rectangle(0,0,0,0,1,0,256,&r));
    CHECK(!tile_selection_rectangle(0,0,0,0,-1,1,0,&r));
    CHECK(!tile_selection_rectangle(INT32_MIN,0,INT32_MAX,0,INT32_MIN,INT32_MAX,UINT32_MAX,&r));
    CHECK(!tile_selection_rectangle(0,0,0,0,-1,1,256,NULL));
    CHECK(r.x==-1000000 && r.y==999999 && r.width==1U && r.height==1U);
    for (int32_t ax=-20;ax<=20;++ax)
        for (int32_t ay=-20;ay<=20;++ay)
            for (int32_t bx=-20;bx<=20;++bx)
                for (int32_t by=-20;by<=20;++by)
                {
                    const uint32_t w=(uint32_t)(ax>bx?ax-bx:bx-ax)+1U;
                    const uint32_t h=(uint32_t)(ay>by?ay-by:by-ay)+1U;
                    const tile_selection_rect before=r;
                    const bool valid=tile_selection_rectangle(ax,ay,bx,by,-1000000,999999,256,&r);
                    CHECK(valid==(w*h<=256U));
                    if (valid)
                    {
                        CHECK(r.x==(ax<bx?ax:bx) && r.y==(ay<by?ay:by));
                        CHECK(r.width==w && r.height==h);
                    }
                    else CHECK(r.x==before.x && r.y==before.y && r.width==before.width && r.height==before.height);
                }
    puts("Tile rectangle selection: 2825761 endpoint pairs, bounds and rollback passed");
    return 0;
}
