#include <henka/star_catalog.h>
#include <math.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"line %d: %s\n",__LINE__,#x); return 1; } } while (0)
int main(void)
{
    const double jd = 2451545.0;
    henka_star_frame f;
    CHECK(henka_star_frame_evaluate(jd,0,0,&f)==HENKA_SUCCESS);
    henka_star_catalog_entry e[3] = {{1,f.sidereal_degrees,0,0}, {2,100,0,-5}, {3,f.sidereal_degrees,0,5}};
    henka_star_catalog_sample s[3] = {0};
    size_t n = 99U;
    CHECK(henka_star_catalog_project(jd,jd,0,0,e,3,0,4,NULL,0,&n)==HENKA_SUCCESS && n==1);
    CHECK(henka_star_catalog_project(jd,jd,0,0,e,3,0,4,s,0,&n)==HENKA_ERROR_LIMIT && n==1 && s[0].id==0);
    CHECK(henka_star_catalog_project(jd,jd,0,0,e,3,-1,30,s,3,&n)==HENKA_SUCCESS && n==3);
    CHECK(s[0].id==1 && fabsf(s[0].direction.y-1)<1e-6f && s[0].relative_flux==1);
    CHECK(s[1].id==2 && fabsf(s[1].relative_flux-100)<1e-5f && s[2].id==3 && fabsf(s[2].relative_flux-0.01f)<1e-7f);
    for (unsigned int i=0;i<1000U;++i)
    {
        const double date = jd-36525.0+73050.0*i/999.0;
        CHECK(henka_star_catalog_project(date,date,45,120,e,3,-1,30,s,3,&n)==HENKA_SUCCESS && n==3);
        for (size_t j=0;j<n;++j)
        {
            const henka_vec3 v=s[j].direction;
            CHECK(fabs((double)v.x*v.x+(double)v.y*v.y+(double)v.z*v.z-1)<2e-7);
        }
    }
    const uint64_t prior=s[0].id;
    n=99U; e[2].magnitude=NAN;
    CHECK(henka_star_catalog_project(jd,jd,0,0,e,3,0,-30,s,3,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99 && s[0].id==prior);
    e[2].magnitude=5; e[2].id=2;
    CHECK(henka_star_catalog_project(jd,jd,0,0,e,3,-1,30,s,3,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    e[2].id=3;
    CHECK(henka_star_catalog_project(jd,jd,0,0,e,3,-1,30,(henka_star_catalog_sample*)e,3,&n)==HENKA_ERROR_INVALID_ARGUMENT && n==99);
    CHECK(henka_star_catalog_project(jd,jd,0,0,NULL,0,-1,30,NULL,0,&n)==HENKA_SUCCESS && n==0);
    puts("star catalog: 1000 date projections, flux, filtering, capacity, invalid and alias checks passed");
    return 0;
}
