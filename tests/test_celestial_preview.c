#include "celestial_preview.h"
#include <henka/celestial_geometry.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"celestial preview line %d: %s\n",__LINE__,#x); return 1; } } while (0)

int main(void)
{
    celestial_preview_row row={0};
    unsigned int cases=0;
    for (int phase=0;phase<=20;++phase)
        for (int y=0;y<128;++y)
        {
            const double fraction=(double)phase/20.0;
            const double py=((double)y+0.5)/64.0-1.0;
            CHECK(celestial_preview_lunar_row(py,fraction,&row));
            CHECK(row.left<=row.lit_left && row.lit_left<=row.right);
            CHECK(fabs((row.right-row.lit_left)/(row.right-row.left)-fraction)<1e-14);
            for (int x=0;x<128;++x)
            {
                const double px=((double)x+0.5)/64.0-1.0;
                if (fabs(px-row.lit_left)<1e-12 || fabs(fabs(px)-row.right)<1e-12) continue;
                float mask;
                CHECK(henka_lunar_disc_mask(px,py,fraction,&mask)==HENKA_SUCCESS);
                CHECK((mask>0.0f)==(px>row.lit_left && px<row.right));
                ++cases;
            }
        }
    const celestial_preview_row prior=row;
    CHECK(!celestial_preview_lunar_row(NAN,0.5,&row));
    CHECK(!celestial_preview_lunar_row(0,-1,&row));
    CHECK(!celestial_preview_lunar_row(0,2,&row));
    CHECK(!celestial_preview_lunar_row(0,0.5,NULL));
    CHECK(row.left==prior.left && row.right==prior.right && row.lit_left==prior.lit_left);
    printf("celestial preview: %u mask comparisons passed\n",cases);
    return 0;
}
