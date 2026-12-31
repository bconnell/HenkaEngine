#ifndef HENKA_MOIST_PLUME_RESEARCH_H
#define HENKA_MOIST_PLUME_RESEARCH_H
#include <stdbool.h>
/* SI units. Water-vapor equilibrium in an ideal dry-gas/water mixture.
 * This is a bounded single-parcel model, not computational fluid dynamics
 * and not a combustion, toxic-gas, or emissions-compliance model. */
typedef struct moist_plume_atmosphere {
    double temperature_c;
    double pressure_pa;
    double relative_humidity; /* [0,1] */
} moist_plume_atmosphere;
typedef struct moist_plume_source {
    double temperature_c;
    double dry_mass_kg_s;
    double water_per_dry_kg;
    double outlet_area_m2;
} moist_plume_source;
typedef struct moist_plume_sample {
    double temperature_c;
    double mixture_total_water_per_dry_kg;
    double vapor_per_dry_kg;
    double liquid_per_dry_kg;
    double liquid_kg_per_initial_source_dry_kg;
    double enthalpy_j_per_dry_kg;
} moist_plume_sample;
typedef struct four_stroke_source {
    bool running;
    double displacement_m3;
    double rpm;
    double volumetric_efficiency;
    double manifold_pressure_pa;
    double air_fuel_mass_ratio; /* dry intake air / fuel approximation */
    double fuel_water_yield_kg_per_kg;
    double tailpipe_temperature_c;
    double outlet_area_m2;
} four_stroke_source;
bool moist_plume_source_from_four_stroke(const moist_plume_atmosphere* air,
    const four_stroke_source* engine, moist_plume_source* source);
bool moist_plume_mix(const moist_plume_atmosphere* air,
    const moist_plume_source* source, double dry_source_fraction,
    moist_plume_sample* sample);
bool moist_plume_outlet_velocity(const moist_plume_atmosphere* air,
    const moist_plume_source* source, double* velocity_m_s);
#endif
