#include "vehicle_exhaust.h"
#include <math.h>
static bool positive(double v){return isfinite(v)&&v>0;}
static bool range(double v,double lo,double hi){return isfinite(v)&&v>=lo&&v<=hi;}
static bool desc_valid(const vehicle_exhaust_desc*d,const moist_plume_atmosphere*a){
 return d&&a&&range(a->temperature_c,-50,60)&&range(a->pressure_pa,50000,120000)&&range(a->relative_humidity,0,1)&&
 positive(d->mass_kg)&&range(d->rolling_resistance,0,1)&&range(d->drag_area_m2,0,HUGE_VAL)&&positive(d->tire_radius_m)&&
 positive(d->final_drive)&&range(d->drivetrain_efficiency,0,1)&&d->drivetrain_efficiency>0&&positive(d->idle_rpm)&&
 positive(d->max_rpm)&&d->max_rpm>=d->idle_rpm&&positive(d->displacement_m3)&&range(d->volumetric_efficiency,0,2)&&
 positive(d->idle_manifold_pa)&&d->idle_manifold_pa<=a->pressure_pa&&positive(d->max_brake_mean_effective_pressure_pa)&&
 positive(d->air_fuel_ratio)&&range(d->fuel_water_yield,0,2)&&range(d->gas_idle_c,-50,700)&&
 range(d->gas_full_load_c,d->gas_idle_c,700)&&positive(d->wall_heat_capacity_j_k)&&
 range(d->wall_ambient_conductance_w_k,0,HUGE_VAL)&&range(d->gas_wall_effectiveness,0,1)&&positive(d->outlet_area_m2);
}
bool vehicle_exhaust_step(const vehicle_exhaust_desc*d,const moist_plume_atmosphere*a,
 const vehicle_exhaust_input*i,vehicle_exhaust_state*s,vehicle_exhaust_output*out){
 const double pi=3.14159265358979323846,g=9.80665;
 if(!s||!out||!i||!desc_valid(d,a)||!range(s->wall_c,-50,700)||!range(i->speed_m_s,0,HUGE_VAL)||
 !isfinite(i->longitudinal_accel_m_s2)||!range(i->slope_radians,-pi/2,pi/2)||!positive(i->gear_ratio)||
 !isfinite(i->signed_headwind_m_s)||!positive(i->seconds))return false;
 vehicle_exhaust_output v={0};
 const double gear=i->gear_ratio*d->final_drive;
 const double coupling=i->speed_m_s/d->tire_radius_m*gear*60/(2*pi);
 v.rpm=i->running?fmax(d->idle_rpm,coupling):0;
 if(!positive(gear)||!isfinite(coupling)||!isfinite(v.rpm)||v.rpm>d->max_rpm)return false;
 const double air_density=a->pressure_pa/(287.05*(a->temperature_c+273.15));
 const double wind=i->speed_m_s+i->signed_headwind_m_s;
 const double rolling=(i->speed_m_s>0||i->longitudinal_accel_m_s2>0)?d->mass_kg*g*cos(i->slope_radians)*d->rolling_resistance:0;
 /* A stationary held vehicle transfers grade and aerodynamic holding
  * forces through its brakes, not a fictional full-throttle wheel demand.
  * A positive launch acceleration still includes the actual uphill grade. */
 v.required_wheel_force_n=(i->speed_m_s==0.0&&i->longitudinal_accel_m_s2==0.0)?0.0:
     d->mass_kg*(i->longitudinal_accel_m_s2+g*sin(i->slope_radians))+rolling+.5*air_density*d->drag_area_m2*wind*fabs(wind);
 const double full_torque=d->max_brake_mean_effective_pressure_pa*d->displacement_m3/(4*pi);
 v.available_wheel_force_n=i->running?full_torque*gear*d->drivetrain_efficiency/d->tire_radius_m:0;
 if(!isfinite(v.required_wheel_force_n)||!positive(full_torque)||!isfinite(v.available_wheel_force_n)||(i->running&&!positive(v.available_wheel_force_n)))return false;
 v.unmet_wheel_force_n=fmax(0,v.required_wheel_force_n-v.available_wheel_force_n);
 v.load_fraction=i->running?fmin(1,fmax(0,v.required_wheel_force_n/v.available_wheel_force_n)):0;
 v.manifold_pa=d->idle_manifold_pa+(a->pressure_pa-d->idle_manifold_pa)*v.load_fraction;
 v.inlet_gas_c=i->running?d->gas_idle_c+(d->gas_full_load_c-d->gas_idle_c)*v.load_fraction:a->temperature_c;
 four_stroke_source engine={i->running,d->displacement_m3,v.rpm,d->volumetric_efficiency,v.manifold_pa,d->air_fuel_ratio,d->fuel_water_yield,v.inlet_gas_c,d->outlet_area_m2};
 if(!moist_plume_source_from_four_stroke(a,&engine,&v.source))return false;
 /* Sensible heat exchanged from the flowing gas with the wall, and
  * wall with ambient. Constant interval has an analytic solution. This
  * calibration omits wall condensation, catalyst reactions, and coolant. */
 const double gas_capacity=v.source.dry_mass_kg_s*(1005+1850*v.source.water_per_dry_kg);
 const double conductance=gas_capacity*d->gas_wall_effectiveness;
 const double total=conductance+d->wall_ambient_conductance_w_k;
 if(!isfinite(total)||!isfinite(v.unmet_wheel_force_n))return false;
 double wall=s->wall_c;
 if(total>0){
  double equilibrium=(conductance/total)*v.inlet_gas_c+(d->wall_ambient_conductance_w_k/total)*a->temperature_c;
  double exponent=total/d->wall_heat_capacity_j_k*i->seconds;
  if(isnan(exponent)||exponent<0)return false;
  wall+= (equilibrium-wall)*(-expm1(-exponent));
 }
 v.wall_c=wall;
 v.source.temperature_c=i->running?v.inlet_gas_c+d->gas_wall_effectiveness*(wall-v.inlet_gas_c):wall;
 if(!range(wall,-50,700)||!range(v.source.temperature_c,-50,700))return false;
 *s=(vehicle_exhaust_state){wall};*out=v;return true;
}
