#include "moist_plume.h"
#include <float.h>
#include <math.h>
#include <stddef.h>
static const double cp_d=1005.0, cp_v=1850.0, cp_l=4186.0, latent=2501000.0;
static const double dry_gas_r=287.05, vapor_r=461.5, ratio=.62198;
static bool within(double x,double a,double b){return isfinite(x)&&x>=a&&x<=b;}
static bool atmosphere_valid(const moist_plume_atmosphere* a){
 return a&&within(a->temperature_c,-50,60)&&within(a->pressure_pa,50000,120000)&&within(a->relative_humidity,0,1);
}
static double saturation_pressure(double t){
 /* Buck-type over-water equilibrium correlation in the ambient range.
    Liquid optical condensation, not ice microphysics. Above 120C,
    saturation pressure is necessarily above this admitted atmospheric range. */
 if(t>=120)return DBL_MAX;
 return 611.21*exp((18.678-t/234.5)*(t/(257.14+t)));
}
static double saturation_ratio(double t,double p){
 double e=saturation_pressure(t);
 return e>=p?DBL_MAX:ratio*e/(p-e);
}
static double humidity_ratio(const moist_plume_atmosphere*a){
 double e=saturation_pressure(a->temperature_c)*a->relative_humidity;
 return ratio*e/(a->pressure_pa-e);
}
static double enthalpy(double t,double vapor,double liquid){
 return cp_d*t+vapor*(latent+cp_v*t)+liquid*cp_l*t;
}
static double equilibrium_enthalpy(double t,double p,double w){
 double vapor=fmin(w,saturation_ratio(t,p));
 return enthalpy(t,vapor,w-vapor);
}
static bool source_valid(const moist_plume_source*s){
 return s&&within(s->temperature_c,-50,700)&&isfinite(s->dry_mass_kg_s)&&s->dry_mass_kg_s>=0&&
  within(s->water_per_dry_kg,0,.5)&&isfinite(s->outlet_area_m2)&&s->outlet_area_m2>0;
}
bool moist_plume_source_from_four_stroke(const moist_plume_atmosphere*a,const four_stroke_source*e,moist_plume_source*out){
 if(!out||!atmosphere_valid(a)||!e||!isfinite(e->displacement_m3)||e->displacement_m3<=0||
    !isfinite(e->rpm)||e->rpm<0||!within(e->volumetric_efficiency,0,2)||
    !isfinite(e->manifold_pressure_pa)||e->manifold_pressure_pa<=0||
    !isfinite(e->air_fuel_mass_ratio)||e->air_fuel_mass_ratio<=0||
    !within(e->fuel_water_yield_kg_per_kg,0,2)||!within(e->tailpipe_temperature_c,-50,700)||
    !isfinite(e->outlet_area_m2)||e->outlet_area_m2<=0)return false;
 double w=humidity_ratio(a),pv=a->pressure_pa*w/(ratio+w),pd=a->pressure_pa-pv;
 double rho=pd/(dry_gas_r*(a->temperature_c+273.15));
 double air_mass=e->running?rho*e->displacement_m3*(e->rpm/120.0)*e->volumetric_efficiency*(e->manifold_pressure_pa/a->pressure_pa):0;
 double fuel=air_mass/e->air_fuel_mass_ratio;
 double water=air_mass*w+fuel*e->fuel_water_yield_kg_per_kg;
 double dry=air_mass+fuel*(1-e->fuel_water_yield_kg_per_kg);
 moist_plume_source s={e->tailpipe_temperature_c,dry,dry>0?water/dry:0,e->outlet_area_m2};
 if(!source_valid(&s)||!isfinite(air_mass)||!isfinite(water)||dry<0)return false;
 *out=s;return true;
}
bool moist_plume_mix(const moist_plume_atmosphere*a,const moist_plume_source*s,double fraction,moist_plume_sample*out){
 if(!out||!atmosphere_valid(a)||!source_valid(s)||!within(fraction,0,1)||fraction==0)return false;
 const double wa=humidity_ratio(a);
 const double w=fraction*s->water_per_dry_kg+(1-fraction)*wa;
 const double h=fraction*enthalpy(s->temperature_c,s->water_per_dry_kg,0)+(1-fraction)*enthalpy(a->temperature_c,wa,0);
 /* Unsaturated enthalpy inversion is exact for the stated constant cp.
    Condensation returns latent heat, so solve the temperature rise that
    conserves moist-gas enthalpy instead of treating liquid as free. */
 const double dry_temp=(h-w*latent)/(cp_d+w*cp_v);
 double t=dry_temp;
 if(w>saturation_ratio(t,a->pressure_pa)){
  double low=t,high=fmax(t,h/(cp_d+w*cp_l));
  if(equilibrium_enthalpy(high,a->pressure_pa,w)<h)return false;
  for(unsigned n=0;n<64&&high-low>1.e-7;++n){double mid=low+(high-low)/2;
   if(equilibrium_enthalpy(mid,a->pressure_pa,w)<h)low=mid;else high=mid;}
  t=(low+high)/2;
 }
 const double vapor=fmin(w,saturation_ratio(t,a->pressure_pa)),liquid=fmax(0,w-vapor);
 moist_plume_sample sample={t,w,vapor,liquid,liquid/fraction,enthalpy(t,vapor,liquid)};
 if(!isfinite(sample.liquid_kg_per_initial_source_dry_kg)||fabs(sample.enthalpy_j_per_dry_kg-h)>1.e-2)return false;
 *out=sample;return true;
}
bool moist_plume_outlet_velocity(const moist_plume_atmosphere*a,const moist_plume_source*s,double*out){
 if(!out||!atmosphere_valid(a)||!source_valid(s))return false;
 const double density_dry=a->pressure_pa/((dry_gas_r+s->water_per_dry_kg*vapor_r)*(s->temperature_c+273.15));
 const double velocity=s->dry_mass_kg_s/(density_dry*s->outlet_area_m2);
 if(!isfinite(velocity))return false;
 *out=velocity;
 return true;
}
