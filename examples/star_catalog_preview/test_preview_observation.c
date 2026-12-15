#include "preview_observation.h"
#include <locale.h>
#define CHECK(x) do {if (!(x)) {fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}} while (0)
int main(void)
{
    CHECK(setlocale(LC_NUMERIC,"C")!=NULL);
    char* args[]={"preview",".","catalog.hstr","2451545.001","2451545","0","0",
        "--flux","12","--twilight","--atmosphere","0.2","0.1","0.75","--frames","100000","--magnitude","6"};
    star_preview_options o={0},next={0};
    CHECK(star_preview_parse(7,args,&o) && !o.atmospheric && !o.twilight && o.magnitude==8.0f && o.flux_scale==12.0f);
    CHECK(star_preview_parse(18,args,&o) && o.twilight && o.atmospheric && o.frames==100000U && o.magnitude==6.0f);
    CHECK(o.atmosphere.visibility==0.75f && o.atmosphere.zenith_optical_depth==0.2f);
    const star_preview_options original=o;
    args[13]="1.01";CHECK(!star_preview_parse(18,args,&o) && o.atmosphere.visibility==0.75f);
    args[13]="0.75";args[17]="NaN";CHECK(!star_preview_parse(18,args,&o) && o.magnitude==6.0f);
    args[17]="6";CHECK(!star_preview_parse(17,args,&o));
    args[10]="--twilight";CHECK(!star_preview_parse(18,args,&o));args[10]="--atmosphere";
    CHECK(star_preview_shift(&o,24,&next) && next.tt==o.tt+1.0 && next.ut1==o.ut1+1.0);
    CHECK(star_preview_shift(&next,-24,&next) && next.tt==o.tt && next.ut1==o.ut1);
    CHECK(!star_preview_shift(&o,25,&next) && next.tt==o.tt);
    o.tt=2488070.0;o.ut1=2488070.0;CHECK(!star_preview_shift(&o,1,&next) && next.tt==original.tt);
    o=original;
    henka_star_raster_atmosphere a={0};
    CHECK(star_preview_atmosphere(&o,&a)==HENKA_SUCCESS && a.visibility==0.0f);
    CHECK(star_preview_shift(&o,12,&next));
    CHECK(star_preview_atmosphere(&next,&a)==HENKA_SUCCESS && a.visibility==0.75f);
    CHECK(a.zenith_optical_depth==o.atmosphere.zenith_optical_depth && a.horizon_fade_sine==o.atmosphere.horizon_fade_sine);
    for (unsigned i=0;i<10000U;++i)
    {
        o=original;o.tt=2415021.0+(double)i*7.2+0.001;o.ut1=o.tt-0.001;
        o.latitude=(double)(i%181U)-90.0;o.longitude=(double)(i%361U)-180.0;
        CHECK(star_preview_shift(&o,(int)(i%49U)-24,&next));
        CHECK(fabs((next.tt-next.ut1)-(o.tt-o.ut1))<1e-9);
        CHECK(star_preview_atmosphere(&next,&a)==HENKA_SUCCESS && a.visibility>=0.0f && a.visibility<=0.75f);
        henka_solar_position sun;CHECK(henka_solar_position_evaluate(next.ut1,next.latitude,next.longitude,&sun)==HENKA_SUCCESS);
        if (sun.direction.y<=0.0f) CHECK(a.visibility==0.0f);
        if (sun.direction.y>=0.3090171f) CHECK(a.visibility==0.75f);
    }
    a.visibility=0.25f;o.ut1=NAN;CHECK(star_preview_atmosphere(&o,&a)==HENKA_ERROR_INVALID_ARGUMENT && a.visibility==0.25f);
    puts("Observation controls: 10000 epoch/location steps, twilight endpoints, options and rollback passed");return 0;
}
