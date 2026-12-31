#ifndef HENKA_VEHICLE_EXHAUST_RESEARCH_H
#define HENKA_VEHICLE_EXHAUST_RESEARCH_H
#include "moist_plume.h"
/* SI, externally supplied gear selection and longitudinal motion. Parameters
 * are authored vehicle calibration evidence, not specific manufacturer data. */
typedef struct vehicle_exhaust_desc {
 double mass_kg, rolling_resistance, drag_area_m2, tire_radius_m;
 double final_drive, drivetrain_efficiency, idle_rpm, max_rpm;
 double displacement_m3, volumetric_efficiency, idle_manifold_pa;
 double max_brake_mean_effective_pressure_pa, air_fuel_ratio, fuel_water_yield;
 double gas_idle_c, gas_full_load_c, wall_heat_capacity_j_k;
 double wall_ambient_conductance_w_k, gas_wall_effectiveness, outlet_area_m2;
} vehicle_exhaust_desc;
typedef struct vehicle_exhaust_state {double wall_c;} vehicle_exhaust_state;
typedef struct vehicle_exhaust_input {
 bool running; double speed_m_s, longitudinal_accel_m_s2, slope_radians;
 double gear_ratio, signed_headwind_m_s, seconds;
} vehicle_exhaust_input;
typedef struct vehicle_exhaust_output {
 double rpm, required_wheel_force_n, available_wheel_force_n, unmet_wheel_force_n;
 double load_fraction, manifold_pa, inlet_gas_c, wall_c;
 moist_plume_source source;
} vehicle_exhaust_output;
/* One constant-input interval, exact first-order wall energy transition.
 * No inferred gear, unknown ambient, or state reset at route boundaries.
 * Failure is transactional for both output and state. */
bool vehicle_exhaust_step(const vehicle_exhaust_desc*,const moist_plume_atmosphere*,
 const vehicle_exhaust_input*,vehicle_exhaust_state*,vehicle_exhaust_output*);
#endif
