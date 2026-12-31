#include "../examples/sandbox3d/moist_plume.h"
#include "../examples/sandbox3d/plume_stream.h"
#include "../examples/sandbox3d/route_clock.h"
#include "../examples/sandbox3d/route_track.h"
#include "../examples/sandbox3d/thermal_checkpoint.h"
#include <henka/memory.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"route exhaust line %d: %s\n",__LINE__,#x); return 1; } } while (0)
#define OK(x) CHECK((x)==HENKA_SUCCESS)

static const vehicle_exhaust_desc vehicle={
    1200.0,0.012,0.65,0.3,3.8,0.9,750,6500,0.002,0.8,30000,1000000,
    14.7,1.3,110,400,8000,40,0.5,0.002};
static const moist_plume_atmosphere air={10,101325,0.85};

static int test_clock_and_track(void)
{
    route_clock clock={0};
    CHECK(route_clock_create(1.03,0.1,&clock));
    CHECK(clock.total_ticks==11U && clock.step_seconds<=0.1);
    double prev=-1;
    for(uint64_t i=0;i<=clock.total_ticks;++i)
    {
        double at=-1;uint64_t n=UINT64_MAX;
        CHECK(route_clock_sample(&clock,i,&at) && at>prev);
        CHECK(i!=clock.total_ticks || at==1.03);
        CHECK(route_clock_target(&clock,at,&n) && n==i);
        if(i)
        {
            CHECK(route_clock_target(&clock,nextafter(at,-INFINITY),&n) && n==i-1U);
        }
        prev=at;
    }
    double unchanged=7;
    CHECK(!route_clock_sample(&clock,12U,&unchanged) && unchanged==7);
    const route_track_key grade[]={{1,0.0},{6,0.1},{11,0.0}};
    const route_track_key gear[]={{1,2.0},{6,1.0}};
    const route_track track={11,grade,3,gear,2};
    CHECK(route_track_validate(&track));
    for(uint64_t i=1;i<=11U;++i)
    {
        double g=-1,ratio=-1;
        CHECK(route_track_sample(&track,i,&g,&ratio));
        const double expected=(double)(i<=6U?i-1U:11U-i)*0.02;
        CHECK(fabs(g-expected)<1e-14 && ratio==(i<6U?2.0:1.0));
    }
    double g=9,ratio=9;
    CHECK(!route_track_sample(&track,12U,&g,&ratio) && g==9 && ratio==9);
    return 0;
}

static int test_thermal(void)
{
    henka_script_state_store* state=NULL;
    OK(henka_script_state_store_create(&state));
    const thermal_binding binding={{42,7},9,80.0};
    OK(thermal_validate_catalog(&binding,1,state));
    OK(thermal_prepare(&binding,state));
    thermal_lease first={0},stale={0};
    OK(thermal_checkout(&binding,state,&first));OK(thermal_checkout(&binding,state,&stale));
    const double expected=10.0+(80.0-10.0)*exp(-40.0*12.0/8000.0);
    OK(thermal_cool(&first,state,&vehicle,&air,12.0));
    CHECK(fabs(first.original.wall_c-expected)<1e-12);
    CHECK(thermal_commit(&stale,state,(vehicle_exhaust_state){125})==HENKA_ERROR_INVALID_STATE);
    CHECK(stale.original.wall_c==80.0);
    thermal_lease fresh={0};
    OK(thermal_checkout(&binding,state,&fresh));
    CHECK(fresh.original.wall_c==first.original.wall_c);
    CHECK(thermal_cool(&fresh,state,&vehicle,&air,-1.0)==HENKA_ERROR_INVALID_ARGUMENT);
    CHECK(fresh.original.wall_c==first.original.wall_c);
    const thermal_binding orphan={{43,7},9,80};
    OK(thermal_prepare(&orphan,state));
    CHECK(thermal_validate_catalog(&binding,1,state)==HENKA_ERROR_INVALID_STATE);
    henka_script_state_store_destroy(state);
    return 0;
}

static int test_plume(void)
{
    const plume_stream_desc desc={0.1,2,6,0.1,0.2,0.0};
    const moist_plume_source source={80,0.02,0.1,0.002};
    size_t capacity=0,bytes=0;
    CHECK(plume_stream_required_capacity(&desc,&capacity,&bytes));
    CHECK(capacity>0 && bytes==2U*capacity*sizeof(plume_particle));
    plume_particle* storage=henka_calloc(1U,bytes);
    CHECK(storage!=NULL);
    plume_stream stream={0};
    CHECK(plume_stream_initialize(&desc,storage,2U*capacity,&stream));
    const plume_vec3 position={0,0,0},direction={0,0,1},wind={0,0,0};
    for(unsigned i=1;i<=32U;++i)
    {
        CHECK(plume_stream_tick(&stream,&air,&source,position,direction,wind));
        double live_mass=0;
        for(size_t j=0;j<stream.count;++j)
        {
            const plume_particle* p=&stream.particles[j];
            CHECK(isfinite(p->liquid_mass_kg) && p->liquid_mass_kg>=0 && p->radius_m>0);
            live_mass+=p->initial_dry_mass_kg;
        }
        CHECK(fabs(live_mass+stream.expired_dry_kg-stream.emitted_dry_kg)<1e-12);
        CHECK(fabs(stream.emitted_dry_kg+stream.pending_dry_kg-(double)i*0.002)<1e-12);
    }
    CHECK(stream.expired_count>0 && stream.count<=capacity);
    const plume_stream saved=stream;
    CHECK(!plume_stream_tick(&stream,&air,&source,position,(plume_vec3){0,0,0},wind));
    CHECK(stream.particles==saved.particles && stream.count==saved.count &&
        stream.emitted_count==saved.emitted_count && stream.expired_count==saved.expired_count &&
        stream.pending_dry_kg==saved.pending_dry_kg);
    henka_free(storage);
    return 0;
}

int main(void)
{
    CHECK(test_clock_and_track()==0);
    CHECK(test_thermal()==0);
    CHECK(test_plume()==0);
    CHECK(henka_memory_get_allocation_count()==0U);
    puts("Route exhaust clock, operating track, thermal lease and plume conservation passed.");
    return 0;
}
