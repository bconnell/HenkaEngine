#include <henka/star_catalog_raster.h>
#include "star_catalog_internal.h"

static unsigned int wrap_x(int x,unsigned int width)
{
    if (x<0) return width-1U;
    if ((unsigned int)x>=width) return 0U;
    return (unsigned int)x;
}
static unsigned int clamp_y(int y,unsigned int height)
{
    if (y<0) return 0U;
    if ((unsigned int)y>=height) return height-1U;
    return (unsigned int)y;
}
static void deposit(float* pixels,unsigned int width,unsigned int x,unsigned int y,double value)
{
    const size_t offset=4U*((size_t)y*width+x);
    const float next=(float)fmin(65504.0,(double)pixels[offset]+value);
    pixels[offset]=next;pixels[offset+1U]=next;pixels[offset+2U]=next;
}
static double star_transmission(double y,const henka_star_raster_atmosphere* a)
{
    if (!a) return 1.0;
    if (y<=0.0 || a->visibility==0.0f) return 0.0;
    y=fmin(1.0,y);
    double fade=1.0;
    if (a->horizon_fade_sine>0.0f && y<a->horizon_fade_sine)
    {
        const double t=y/a->horizon_fade_sine;
        fade=t*t*(3.0-2.0*t);
    }
    return a->visibility*fade*exp(-(double)a->zenith_optical_depth/fmax(y,0.05));
}
static henka_result rasterize(const henka_star_catalog_sample* samples,
    size_t count,uint32_t width,uint32_t height,float background,float flux_scale,
    const henka_star_raster_atmosphere* atmosphere,float* pixels,size_t capacity)
{
    if (count>HENKA_STAR_CATALOG_MAX_ENTRIES || (!samples && count) || !pixels ||
        width<4U || width>HENKA_STAR_RASTER_MAX_WIDTH || height<2U || height!=width/2U || width%2U ||
        !catalog_range(background,0,65504) || !catalog_range(flux_scale,0,65504) ||
        (atmosphere && (!catalog_range(atmosphere->zenith_optical_depth,0,8) ||
            !catalog_range(atmosphere->horizon_fade_sine,0,1) || !catalog_range(atmosphere->visibility,0,1))))
        return HENKA_ERROR_INVALID_ARGUMENT;
    const size_t needed=(size_t)width*height*4U;
    if (capacity<needed) return HENKA_ERROR_LIMIT;
    if (catalog_overlap(samples,count*sizeof(*samples),pixels,needed*sizeof(*pixels)))
        return HENKA_ERROR_INVALID_ARGUMENT;
    for (size_t i=0U;i<count;++i)
    {
        const henka_star_catalog_sample* s=&samples[i];
        const double x=s->direction.x,y=s->direction.y,z=s->direction.z;
        const double length=x*x+y*y+z*z;
        if (!s->id || (i && samples[i-1U].id>=s->id) || !isfinite(length) || fabs(length-1.0)>1e-5 ||
            !isfinite(s->relative_flux) || s->relative_flux<0.0f) return HENKA_ERROR_INVALID_ARGUMENT;
    }
    for (size_t i=0U;i<needed;i+=4U)
    {
        pixels[i]=background;pixels[i+1U]=background;pixels[i+2U]=background;pixels[i+3U]=1.0f;
    }
    const double pi=3.14159265358979323846;
    for (size_t i=0U;i<count;++i)
    {
        const henka_star_catalog_sample* s=&samples[i];
        if (s->relative_flux==0.0f || flux_scale==0.0f) continue;
        const double x=s->direction.x,y=s->direction.y,z=s->direction.z;
        const double transmission=star_transmission(y,atmosphere);
        if (transmission==0.0) continue;
        double u=(x==0.0 && z==0.0)?0.5:atan2(z,x)/(2.0*pi)+0.5;
        u-=floor(u);
        const double v=acos(fmax(-1.0,fmin(1.0,y)))/pi;
        const double px=u*width-0.5,py=v*height-0.5;
        const int x0=(int)floor(px),y0=(int)floor(py);
        const double fx=px-x0,fy=py-y0;
        const double flux=(double)s->relative_flux*flux_scale*transmission;
        const unsigned int a=wrap_x(x0,width),b=wrap_x(x0+1,width);
        const unsigned int c=clamp_y(y0,height),d=clamp_y(y0+1,height);
        deposit(pixels,width,a,c,flux*(1.0-fx)*(1.0-fy));
        deposit(pixels,width,b,c,flux*fx*(1.0-fy));
        deposit(pixels,width,a,d,flux*(1.0-fx)*fy);
        deposit(pixels,width,b,d,flux*fx*fy);
    }
    return HENKA_SUCCESS;
}

henka_result henka_star_catalog_rasterize(const henka_star_catalog_sample* samples,
    size_t count,uint32_t width,uint32_t height,float background,float flux_scale,
    float* pixels,size_t capacity)
{
    return rasterize(samples,count,width,height,background,flux_scale,NULL,pixels,capacity);
}

henka_result henka_star_catalog_rasterize_atmospheric(const henka_star_catalog_sample* samples,
    size_t count,uint32_t width,uint32_t height,float background,float flux_scale,
    henka_star_raster_atmosphere atmosphere,float* pixels,size_t capacity)
{
    return rasterize(samples,count,width,height,background,flux_scale,&atmosphere,pixels,capacity);
}
