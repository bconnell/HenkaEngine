#include "plume_stream.h"
#include <math.h>
#include <float.h>
static bool finite_vec(plume_vec3 a){return isfinite(a.x)&&isfinite(a.y)&&isfinite(a.z);}
static plume_vec3 add(plume_vec3 a,plume_vec3 b){return (plume_vec3){a.x+b.x,a.y+b.y,a.z+b.z};}
static plume_vec3 scale(plume_vec3 a,double x){return (plume_vec3){a.x*x,a.y*x,a.z*x};}
static double length(plume_vec3 a){return hypot(hypot(a.x,a.y),a.z);}
bool plume_stream_required_capacity(const plume_stream_desc*d,size_t*out,size_t*bytes){
 if(!d||!out||!bytes||!isfinite(d->fixed_tick_seconds)||d->fixed_tick_seconds<=0||
    !d->ticks_per_emission||!d->lifetime_ticks||!isfinite(d->drag_per_second)||d->drag_per_second<=0||
    !isfinite(d->entrainment_per_second)||d->entrainment_per_second<=0||
    !isfinite(d->turbulence_velocity_fraction)||d->turbulence_velocity_fraction<0||d->turbulence_velocity_fraction>1||
    !isfinite(d->fixed_tick_seconds*(double)d->lifetime_ticks))return false;
 uint64_t n=d->lifetime_ticks/d->ticks_per_emission+(d->lifetime_ticks%d->ticks_per_emission!=0);
 /* One extra immediately published parcel and one spare admission slot.
    Capacity derives from fixed emission cadence and authored lifetime. */
 if(n>SIZE_MAX-2)return false;
 size_t count=(size_t)n+2;if(count>SIZE_MAX/(2*sizeof(plume_particle)))return false;
 *out=count;*bytes=2*count*sizeof(plume_particle);return true;
}
bool plume_stream_initialize(const plume_stream_desc*d,plume_particle*supplied,size_t count,plume_stream*out){
 size_t needed=0,bytes=0;if(!out||!supplied||!plume_stream_required_capacity(d,&needed,&bytes)||count<2*needed)return false;
 (void)bytes;plume_stream candidate={0};candidate.desc=*d;candidate.particles=supplied;candidate.staging=supplied+needed;candidate.capacity=needed;*out=candidate;return true;
}
static bool optical_state(const moist_plume_atmosphere*a,const plume_stream_desc*d,plume_particle*p){
 const double age=d->fixed_tick_seconds*(double)p->age_ticks;
 const double mix=exp(-d->entrainment_per_second*age);
 /* If dilution underflows, physically the tagged exhaust parcel is below
    representable concentration and cannot be represented in this model.
    Keep lifetime/mass accounting, zero liquid; radius left unchanged. */
 if(mix<=DBL_MIN){p->liquid_mass_kg=0;return true;}
 moist_plume_source src={p->temperature_c,0,p->water_per_dry_kg,1};
 moist_plume_sample sample={0};if(!moist_plume_mix(a,&src,mix,&sample))return false;
 const double mass_dry_total=p->initial_dry_mass_kg/mix;
 const double gas_volume=mass_dry_total*(287.05+sample.vapor_per_dry_kg*461.5)*(sample.temperature_c+273.15)/a->pressure_pa;
 const double radius=cbrt(gas_volume*(3.0/(4.0*3.14159265358979323846)));
 if(!isfinite(radius)||!isfinite(sample.liquid_kg_per_initial_source_dry_kg*p->initial_dry_mass_kg))return false;
 p->radius_m=radius;p->liquid_mass_kg=sample.liquid_kg_per_initial_source_dry_kg*p->initial_dry_mass_kg;return true;
}
static bool advance(const plume_stream_desc*d,const moist_plume_atmosphere*a,plume_vec3 wind,plume_particle*p){
 const double dt=d->fixed_tick_seconds,drag=d->drag_per_second;
 const double mid_age=dt*((double)p->age_ticks+.5);
 double mix=exp(-d->entrainment_per_second*mid_age);
 double buoy=0;if(mix>DBL_MIN){moist_plume_source src={p->temperature_c,0,p->water_per_dry_kg,1};moist_plume_sample m={0};if(!moist_plume_mix(a,&src,mix,&m))return false;buoy=9.80665*(m.temperature_c-a->temperature_c)/(m.temperature_c+273.15);}
 plume_vec3 target=add(wind,(plume_vec3){0,buoy/drag,0});
 plume_vec3 relative=add(p->velocity,scale(target,-1));
 double decay=exp(-drag*dt),integral=-expm1(-drag*dt)/drag;
 p->position=add(p->position,add(scale(target,dt),scale(relative,integral)));
 p->velocity=add(target,scale(relative,decay));
 p->age_ticks++;
 return finite_vec(p->position)&&finite_vec(p->velocity)&&optical_state(a,d,p);
}
static bool tick(plume_stream*s,const moist_plume_atmosphere*a,const moist_plume_source*src,plume_vec3 pos,plume_vec3 axis,plume_vec3 emitter,plume_vec3 wind,bool moving){
 if(!s||!s->particles||!s->staging||s->count>s->capacity||!finite_vec(pos)||!finite_vec(axis)||!finite_vec(wind)||!finite_vec(emitter)||fabs(length(axis)-1)>1.e-8)return false;
 size_t needed=0,bytes=0;if(!plume_stream_required_capacity(&s->desc,&needed,&bytes)||s->capacity<needed)return false;
 (void)bytes;double flow=0;if(!moist_plume_outlet_velocity(a,src,&flow))return false;
 const double dt=s->desc.fixed_tick_seconds,step_mass=src->dry_mass_kg_s*dt;
 const double mass=s->pending_dry_kg+step_mass;
 const double water=s->pending_water_kg+step_mass*src->water_per_dry_kg;
 const double energy=s->pending_enthalpy_j+step_mass*(1005.0*src->temperature_c+src->water_per_dry_kg*(2501000.0+1850.0*src->temperature_c));
 const plume_vec3 relative_jet=scale(axis,step_mass*flow);
 const plume_vec3 momentum=add(s->pending_momentum,add(relative_jet,scale(emitter,step_mass)));
 const plume_vec3 position_moment=add(s->pending_position_moment,scale(pos,step_mass));
 const plume_vec3 jet_momentum=add(s->pending_relative_jet_momentum,relative_jet);
 if(!isfinite(mass)||!isfinite(water)||!isfinite(energy)||!finite_vec(momentum)||!finite_vec(position_moment)||!finite_vec(jet_momentum)||s->ticks_since_emit>=s->desc.ticks_per_emission)return false;
 const uint64_t ticks=s->ticks_since_emit+1;
 /* Fixed cadence even during shutdown. A partial prior interval may
    release its already accrued mass once, but zero source adds no gas. */
 const bool emit=mass>0&&ticks==s->desc.ticks_per_emission;
 plume_particle candidate={0};
 if(emit){
  candidate.position=moving?scale(position_moment,1.0/mass):pos;candidate.velocity=scale(momentum,1.0/mass);candidate.initial_dry_mass_kg=mass;
  /* Deterministic transverse velocity variation models turbulent jet spread.
     The authored fraction controls the fluctuation magnitude; zero preserves
     the straight deterministic reference stream. */
  if(s->desc.turbulence_velocity_fraction>0){
   const double phase=(double)(s->emitted_count%1024U)*2.399963229728653;
   plume_vec3 tangent=fabs(axis.y)<.9?(plume_vec3){axis.z,0,-axis.x}:(plume_vec3){0,axis.z,-axis.y};
   tangent=scale(tangent,1.0/length(tangent));
   plume_vec3 bitangent=(plume_vec3){axis.y*tangent.z-axis.z*tangent.y,axis.z*tangent.x-axis.x*tangent.z,axis.x*tangent.y-axis.y*tangent.x};
   double amp=(moving?length(scale(jet_momentum,1.0/mass)):length(candidate.velocity))*s->desc.turbulence_velocity_fraction;
   candidate.velocity=add(candidate.velocity,scale(add(scale(tangent,cos(phase)),scale(bitangent,sin(phase))),amp));
  }
  candidate.water_per_dry_kg=water/mass;
  candidate.temperature_c=(energy/mass-candidate.water_per_dry_kg*2501000.0)/(1005.0+1850.0*candidate.water_per_dry_kg);
  if(!finite_vec(candidate.position)||!finite_vec(candidate.velocity)||s->emitted_count==UINT64_MAX||!isfinite(s->emitted_dry_kg+mass)||!optical_state(a,&s->desc,&candidate))return false;
 }
 /* Stage every live candidate before committing. One pass, no allocation,
    and an invalid numeric result never alters the active buffer. */
 size_t live=0,expired=0;double expired_mass=0;
 for(size_t i=0;i<s->count;i++){
   plume_particle p=s->particles[i];
   if(p.age_ticks>=s->desc.lifetime_ticks)return false;
   if(p.age_ticks+1==s->desc.lifetime_ticks){expired++;expired_mass+=p.initial_dry_mass_kg;continue;}
   if(!advance(&s->desc,a,wind,&p))return false;
   s->staging[live++]=p;
 }
 if(live+(emit?1U:0U)>s->capacity||s->expired_count>UINT64_MAX-expired||!isfinite(s->expired_dry_kg+expired_mass))return false;
 size_t j=live;s->expired_count+=expired;s->expired_dry_kg+=expired_mass;
 if(emit){s->staging[j++]=candidate;s->emitted_count++;s->emitted_dry_kg+=mass;s->pending_dry_kg=0;s->pending_water_kg=0;s->pending_enthalpy_j=0;s->pending_momentum=(plume_vec3){0};s->pending_position_moment=(plume_vec3){0};s->pending_relative_jet_momentum=(plume_vec3){0};s->ticks_since_emit=0;}
 else{s->pending_dry_kg=mass;s->pending_water_kg=water;s->pending_enthalpy_j=energy;s->pending_momentum=momentum;s->pending_position_moment=position_moment;s->pending_relative_jet_momentum=jet_momentum;s->ticks_since_emit=ticks==s->desc.ticks_per_emission?0:ticks;}
 plume_particle* prior=s->particles;s->particles=s->staging;s->staging=prior;
 s->count=j;return true;
}
bool plume_stream_tick(plume_stream*s,const moist_plume_atmosphere*a,const moist_plume_source*src,plume_vec3 pos,plume_vec3 axis,plume_vec3 wind){return tick(s,a,src,pos,axis,(plume_vec3){0},wind,false);}
bool plume_stream_tick_moving(plume_stream*s,const moist_plume_atmosphere*a,const moist_plume_source*src,plume_vec3 pos,plume_vec3 axis,plume_vec3 emitter,plume_vec3 wind){return tick(s,a,src,pos,axis,emitter,wind,true);}
