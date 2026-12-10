#include <henka/celestial_geometry.h>

#include <math.h>
#include <stdint.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr,"celestial geometry line %d: %s\n",__LINE__,#x); return 1; } } while (0)

static double dot(henka_vec3 a, henka_vec3 b)
{
    return (double)a.x*b.x + (double)a.y*b.y + (double)a.z*b.z;
}

static double random_range(uint32_t* seed, double minimum, double maximum)
{
    *seed = *seed * UINT32_C(1664525) + UINT32_C(1013904223);
    return minimum + (maximum-minimum)*(double)*seed/(double)UINT32_MAX;
}

int main(void)
{
    henka_star_frame frame;
    henka_vec3 ray;
    CHECK(henka_star_frame_evaluate(2451545.0,0,0,&frame)==HENKA_SUCCESS);
    CHECK(fabs(frame.sidereal_degrees-280.460625)<1e-8);
    CHECK(henka_star_direction_evaluate(2451545.0,0,0,frame.sidereal_degrees,0,&ray)==HENKA_SUCCESS);
    CHECK(fabs(ray.y-1.0)<1e-6);
    CHECK(henka_star_direction_evaluate(2451545.0,45,0,0,90,&ray)==HENKA_SUCCESS);
    CHECK(fabs(ray.y-sqrt(0.5))<1e-6 && fabs(ray.z+sqrt(0.5))<1e-6);
    uint32_t seed=UINT32_C(20261208);
    const double rad=0.017453292519943295769;
    for (unsigned int i=0;i<20000U;++i)
    {
        const double jd=random_range(&seed,2415020,2488070);
        const double lat=random_range(&seed,-90,90), lon=random_range(&seed,-180,180);
        const double ra=random_range(&seed,0,360), dec=random_range(&seed,-90,90);
        CHECK(henka_star_frame_evaluate(jd,lat,lon,&frame)==HENKA_SUCCESS);
        CHECK(frame.sidereal_degrees>=0 && frame.sidereal_degrees<360);
        CHECK(fabs(dot(frame.equatorial_x,frame.equatorial_x)-1)<2e-7);
        CHECK(fabs(dot(frame.equatorial_y,frame.equatorial_y)-1)<2e-7);
        CHECK(fabs(dot(frame.equatorial_z,frame.equatorial_z)-1)<2e-7);
        CHECK(fabs(dot(frame.equatorial_x,frame.equatorial_y))<2e-7);
        CHECK(fabs(dot(frame.equatorial_x,frame.equatorial_z))<2e-7);
        CHECK(fabs(dot(frame.equatorial_y,frame.equatorial_z))<2e-7);
        CHECK(henka_star_direction_evaluate(jd,lat,lon,ra,dec,&ray)==HENKA_SUCCESS);
        const double h=(frame.sidereal_degrees-ra)*rad, p=lat*rad, d=dec*rad;
        CHECK(fabs(ray.x+cos(d)*sin(h))<2e-7);
        CHECK(fabs(ray.y-(sin(p)*sin(d)+cos(p)*cos(d)*cos(h)))<2e-7);
        CHECK(fabs(ray.z-(sin(p)*cos(d)*cos(h)-cos(p)*sin(d)))<2e-7);
    }
    const henka_vec3 prior=ray;
    CHECK(henka_star_direction_evaluate(NAN,0,0,0,0,&ray)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(henka_star_direction_evaluate(2451545,0,0,361,0,&ray)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(ray.x==prior.x && ray.y==prior.y && ray.z==prior.z);
    float mask=0.25f;
    CHECK(henka_lunar_disc_mask(0,0,NAN,&mask)==HENKA_ERROR_INVALID_ARGUMENT && mask==0.25f);
    CHECK(henka_lunar_disc_mask(1,1,1,&mask)==HENKA_SUCCESS && mask==0);
    CHECK(henka_lunar_disc_mask(0,0,0,&mask)==HENKA_SUCCESS && mask==0);
    CHECK(henka_lunar_disc_mask(0,0,1,&mask)==HENKA_SUCCESS && mask==1);
    CHECK(henka_lunar_disc_mask(0.5,0,0.5,&mask)==HENKA_SUCCESS && mask==1);
    CHECK(henka_lunar_disc_mask(-0.5,0,0.5,&mask)==HENKA_SUCCESS && mask==0);
    for (int phase=0;phase<=20;++phase)
    {
        unsigned int total=0, illuminated=0;
        const double fraction=(double)phase/20.0;
        for (int y=0;y<256;++y)
            for (int x=0;x<256;++x)
            {
                const double px=((double)x+0.5)/128.0-1.0, py=((double)y+0.5)/128.0-1.0;
                if (px*px+py*py>1.0) continue;
                CHECK(henka_lunar_disc_mask(px,py,fraction,&mask)==HENKA_SUCCESS);
                ++total;
                illuminated+=(unsigned int)mask;
            }
        CHECK(fabs((double)illuminated/total-fraction)<0.002);
    }
    puts("celestial geometry: 20000 star cases and 21 lunar area projections passed");
    return 0;
}
