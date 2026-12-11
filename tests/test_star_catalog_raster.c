#include <henka/star_catalog_raster.h>
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
static float red(const float* pixels,size_t x,size_t y) {return pixels[4U*(8U*y+x)];}
int main(void)
{
    henka_star_catalog_sample stars[]={{1,{1,0,0},4},{2,{-1,0,0},4},{3,{0,1,0},2},{4,{0,-1,0},2}};
    float pixels[8U*4U*4U],prior[8U*4U*4U];
    CHECK(henka_star_catalog_rasterize(stars,4,8,4,0,1,pixels,sizeof(pixels)/sizeof(*pixels))==HENKA_SUCCESS);
    CHECK(red(pixels,3,1)==1 && red(pixels,4,2)==1 && red(pixels,7,1)==1 && red(pixels,0,2)==1);
    CHECK(red(pixels,3,0)==1 && red(pixels,4,0)==1 && red(pixels,3,3)==1 && red(pixels,4,3)==1);
    double total=0;
    for (size_t i=0;i<sizeof(pixels)/sizeof(*pixels);i+=4U)
    {
        CHECK(pixels[i]==pixels[i+1U] && pixels[i]==pixels[i+2U] && pixels[i+3U]==1);
        total+=pixels[i];
    }
    CHECK(total==12);
    memcpy(prior,pixels,sizeof(pixels));
    CHECK(henka_star_catalog_rasterize(stars,4,8,4,0,1,pixels,127)==HENKA_ERROR_LIMIT && memcmp(prior,pixels,sizeof(pixels))==0);
    stars[3].direction.y=NAN;
    CHECK(henka_star_catalog_rasterize(stars,4,8,4,0,1,pixels,128)==HENKA_ERROR_INVALID_ARGUMENT && memcmp(prior,pixels,sizeof(pixels))==0);
    stars[3].direction.y=-1;stars[3].id=3;
    CHECK(henka_star_catalog_rasterize(stars,4,8,4,0,1,pixels,128)==HENKA_ERROR_INVALID_ARGUMENT && memcmp(prior,pixels,sizeof(pixels))==0);
    stars[3].id=4;
    CHECK(henka_star_catalog_rasterize(stars,4,8,4,0,1,(float*)stars,128)==HENKA_ERROR_INVALID_ARGUMENT);
    stars[0].relative_flux=FLT_MAX;
    CHECK(henka_star_catalog_rasterize(stars,4,8,4,0,65504,pixels,128)==HENKA_SUCCESS && red(pixels,3,1)==65504);
    CHECK(henka_star_catalog_rasterize(NULL,0,8,4,0.125f,0,pixels,128)==HENKA_SUCCESS && red(pixels,0,0)==0.125f && red(pixels,7,3)==0.125f);
    henka_star_frame frame;
    CHECK(henka_star_frame_evaluate(2451545,0,0,&frame)==HENKA_SUCCESS);
    const henka_star_catalog_entry entry={1,frame.sidereal_degrees,0,0};
    henka_star_catalog_sample sample;size_t count=0;
    CHECK(henka_star_catalog_project(2451545,2451545,0,0,&entry,1,0,30,&sample,1,&count)==HENKA_SUCCESS && count==1);
    CHECK(henka_star_catalog_rasterize(&sample,1,8,4,0,1,pixels,128)==HENKA_SUCCESS);
    total=0;
    for (size_t i=0;i<128;i+=4U) {total+=pixels[i];if (i>=32U) CHECK(pixels[i]==0);}
    CHECK(fabs(total-1)<1e-6);
    puts("Star raster: seam, poles, flux, saturation, bounds, rejection and J2000 projection passed");return 0;
}
