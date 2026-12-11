#include "preview_catalog.h"
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)

static double image_flux(const float* pixels)
{
    double sum=0;
    for (size_t i=0;i<128U;i+=4U) sum+=(double)pixels[i]-STAR_PREVIEW_BACKGROUND;
    return sum;
}

int main(void)
{
    char* args[]={"preview",".","catalog.hstr","2451545","2451545","0","0"};
    star_preview_options o={0},next={0};
    CHECK(star_preview_parse(7,args,&o));
    henka_star_frame frame;
    CHECK(henka_star_frame_evaluate(o.ut1,0,0,&frame)==HENKA_SUCCESS);
    henka_star_catalog_entry entries[]={{1,frame.sidereal_degrees,0,0},
        {2,fmod(frame.sidereal_degrees+180.0,360.0),0,0}, {3,frame.sidereal_degrees,0,9}};
    star_preview_catalog catalog={entries,3};
    float pixels[128],prior[128];size_t visible=99U;
    CHECK(star_preview_render_pixels(&o,&catalog,8,4,pixels,128,&visible)==HENKA_SUCCESS && visible==1U);
    CHECK(fabs(image_flux(pixels)-12.0)<1e-5);
    o.twilight=true;
    CHECK(star_preview_render_pixels(&o,&catalog,8,4,pixels,128,&visible)==HENKA_SUCCESS && visible==1U);
    CHECK(image_flux(pixels)==0.0);
    CHECK(star_preview_shift(&o,12,&next));
    CHECK(star_preview_render_pixels(&next,&catalog,8,4,pixels,128,&visible)==HENKA_SUCCESS && visible==1U);
    CHECK(fabs(image_flux(pixels)-12.0)<1e-5);
    next.atmosphere=(henka_star_raster_atmosphere){0.2f,0.1f,0.5f};next.atmospheric=true;
    CHECK(star_preview_render_pixels(&next,&catalog,8,4,pixels,128,&visible)==HENKA_SUCCESS && visible==1U);
    CHECK(image_flux(pixels)>4.8 && image_flux(pixels)<5.0);
    next.magnitude=-1.0f;
    CHECK(star_preview_render_pixels(&next,&catalog,8,4,pixels,128,&visible)==HENKA_SUCCESS && visible==0U);
    CHECK(image_flux(pixels)==0.0);
    memcpy(prior,pixels,sizeof(pixels));visible=99U;
    next.magnitude=8.0f;
    CHECK(star_preview_render_pixels(&next,&catalog,8,4,pixels,127,&visible)==HENKA_ERROR_LIMIT);
    CHECK(visible==99U && memcmp(prior,pixels,sizeof(pixels))==0);
    entries[2].magnitude=NAN;
    CHECK(star_preview_render_pixels(&next,&catalog,8,4,pixels,128,&visible)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(visible==99U && memcmp(prior,pixels,sizeof(pixels))==0);
    puts("Cached catalog projection: daytime suppression, night stepping, optical depth, magnitude and failure preservation passed");return 0;
}
