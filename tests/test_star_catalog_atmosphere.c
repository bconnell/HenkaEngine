#include <henka/star_catalog_raster.h>
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)

static double total_flux(const float* pixels,float background)
{
    double sum=0.0;
    for (size_t i=0;i<128U;i+=4U) sum+=(double)pixels[i]-background;
    return sum;
}

int main(void)
{
    float pixels[128],prior[128],legacy[128];
    const henka_star_catalog_sample stars[]={{1,{0,1,0},4},{2,{1,0,0},8},{3,{0,-1,0},16}};
    const henka_star_raster_atmosphere clear={0,0,1};
    CHECK(henka_star_catalog_rasterize(stars,3,8,4,0,1,legacy,128)==HENKA_SUCCESS);
    CHECK(total_flux(legacy,0)==28.0);
    CHECK(henka_star_catalog_rasterize_atmospheric(stars,3,8,4,0,1,clear,pixels,128)==HENKA_SUCCESS);
    CHECK(total_flux(pixels,0)==4.0);
    CHECK(henka_star_catalog_rasterize(stars,1,8,4,0,1,legacy,128)==HENKA_SUCCESS);
    CHECK(memcmp(pixels,legacy,sizeof(pixels))==0);
    const henka_star_raster_atmosphere dark={0,0,0};
    CHECK(henka_star_catalog_rasterize_atmospheric(stars,3,8,4,0.125f,1,dark,pixels,128)==HENKA_SUCCESS);
    CHECK(total_flux(pixels,0.125f)==0.0);
    memcpy(prior,pixels,sizeof(pixels));
    henka_star_raster_atmosphere invalid={NAN,0,1};
    CHECK(henka_star_catalog_rasterize_atmospheric(NULL,0,8,4,0,1,invalid,pixels,128)==HENKA_ERROR_INVALID_ARGUMENT);
    invalid=(henka_star_raster_atmosphere){0,1.01f,1};
    CHECK(henka_star_catalog_rasterize_atmospheric(stars,3,8,4,0,1,invalid,pixels,128)==HENKA_ERROR_INVALID_ARGUMENT);
    invalid=(henka_star_raster_atmosphere){0,0,-1};
    CHECK(henka_star_catalog_rasterize_atmospheric(stars,3,8,4,0,1,invalid,pixels,128)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_star_catalog_rasterize_atmospheric(stars,3,8,4,0,1,clear,pixels,127)==HENKA_ERROR_LIMIT);
    CHECK(memcmp(pixels,prior,sizeof(pixels))==0);
    henka_star_catalog_sample bad[3];memcpy(bad,stars,sizeof(bad));bad[2].relative_flux=NAN;
    CHECK(henka_star_catalog_rasterize_atmospheric(bad,3,8,4,0,1,dark,pixels,128)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(memcmp(pixels,prior,sizeof(pixels))==0);
    for (unsigned i=0;i<=10000U;++i)
    {
        const float y=(float)i/10000.0f;
        const henka_star_catalog_sample s={1,{sqrtf(fmaxf(0.0f,1.0f-y*y)),y,0},1};
        const henka_star_raster_atmosphere a={0.2f,0.3f,0.75f};
        CHECK(henka_star_catalog_rasterize_atmospheric(&s,1,8,4,0,1,a,pixels,128)==HENKA_SUCCESS);
        const double t=fmin(1.0,(double)y/a.horizon_fade_sine);
        const double expected=y>0?a.visibility*(3.0*t*t-2.0*t*t*t)*exp(-(double)a.zenith_optical_depth/fmax(y,0.05)):0;
        CHECK(fabs(total_flux(pixels,0)-expected)<1e-7);
        for (size_t j=0;j<128U;j+=4U)
            CHECK(pixels[j]>=0 && pixels[j]==pixels[j+1U] && pixels[j]==pixels[j+2U] && pixels[j+3U]==1);
    }
    const henka_star_catalog_sample bright={1,{0,1,0},FLT_MAX};
    CHECK(henka_star_catalog_rasterize_atmospheric(&bright,1,8,4,0,65504,clear,pixels,128)==HENKA_SUCCESS);
    CHECK(total_flux(pixels,0)==131008.0);
    puts("Atmospheric star raster: 10001 elevation samples, legacy identity, visibility, validation and saturation passed");
    return 0;
}
