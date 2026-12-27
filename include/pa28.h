/*
 * Copyright (c) 2025-2026, Barry Martin
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * See the LICENSE file in the repository root for full license text.
 *
 * DISCLAIMER:
 * Experimental computational library for educational and analytical use only.
 * Not approved for flight planning, operational decision-making, or as a
 * substitute for the official Piper PA-28-161 Pilot's Operating Handbook (POH).
 */

#ifndef PA28_H
#define PA28_H

#include <stdbool.h>

/* --------------------------------------------------------------------------
 * Physical Constants (ICAO Standard Atmosphere) & Exact SI Conversions
 * -------------------------------------------------------------------------- */
#define PA28_ISA_P0_PA      101325.0
#define PA28_ISA_T0_K       288.15
#define PA28_ISA_LAPSE_KM   0.0065
#define PA28_ISA_G0_MS2     9.80665
#define PA28_ISA_R_AIR      287.05287

#define PA28_FT_TO_M        0.3048
#define PA28_NM_TO_M        1852.0
#define PA28_KNOT_TO_MS     (1852.0 / 3600.0)
#define PA28_FPM_TO_MS      (0.3048 / 60.0)
#define PA28_USG_TO_L       3.785411784

/* --------------------------------------------------------------------------
 * Enumerations & Status Codes
 * -------------------------------------------------------------------------- */
typedef enum {
    PA28_OK = 0,
    PA28_ERR_NULL_PTR,
    PA28_ERR_INVALID_ARG,
    PA28_ERR_OUT_OF_RANGE,
    PA28_ERR_ISA_BREAKDOWN
} pa28_err_t;

typedef enum {
    PA28_MIX_BEST_POWER   = 0,
    PA28_MIX_BEST_ECONOMY = 1
} pa28_mixture_t;

typedef enum {
    PA28_PWR_55  = 0,
    PA28_PWR_65  = 1,
    PA28_PWR_75  = 2,
    PA28_PWR_100 = 3
} pa28_power_t;

/* --------------------------------------------------------------------------
 * Result Structures
 * -------------------------------------------------------------------------- */

/* Atmospheric state at a given pressure altitude and temperature. */
typedef struct {
    double z_m;         /* Pressure altitude [m] */
    double temp_isa_k;  /* ISA standard temperature at altitude [K] */
    double oat_k;       /* Outside air temperature [K] */
    double isa_dev_c;   /* Temperature deviation from ISA [deg C / K] */
    double pressure_pa; /* ISA static pressure [Pa] */
    double sigma;       /* Relative air density rho / rho0 [-] */
    double density_alt_ft; /* ICAO Density Altitude [ft] */
} pa28_atmos_t;

typedef struct {
    pa28_atmos_t atmos;
    double roc_raw_fpm; /* Unclamped polynomial RoC [ft/min] */
    double roc_fpm;     /* Rate of climb [ft/min] */
    double roc_ms;      /* Rate of climb [m/s] */
    bool   fairings;    /* Wheel fairings installed */
} pa28_roc_result_t;

typedef struct {
    double start_alt_ft;    /* Start pressure altitude [ft] */
    double end_alt_ft;      /* End pressure altitude [ft] */
    double start_isa_dev_c; /* Start ISA deviation [deg C / K] */
    double end_isa_dev_c;   /* End ISA deviation [deg C / K] */
    double distance_m;      /* Climb ground distance [m] */
    double distance_nm;     /* Climb ground distance [NM] */
    double time_s;          /* Climb time [s] */
    double time_min;        /* Climb time [min] */
    double fuel_l;          /* Climb fuel burned [L] */
    double fuel_usg;        /* Climb fuel burned [US gal] */
} pa28_climb_result_t;

typedef struct {
    pa28_atmos_t   atmos;
    pa28_mixture_t mixture;
    pa28_power_t   power;
    bool           fairings;
    double         tas_ms;          /* True airspeed [m/s] */
    double         tas_kt;          /* True airspeed [kt] */
    bool           capped_by_vmax;  /* True if limited by Best-Power Vmax */
    bool           econ_vmax_warn;  /* True if Economy Vmax outside nominal sigma */
} pa28_cruise_result_t;

typedef struct {
    pa28_atmos_t atmos;
    pa28_power_t power;
    double       sigma_used;    /* Effective sigma after envelope clamping */
    double       rpm;           /* Estimated engine/propeller speed [RPM] */
    bool         sigma_clamped; /* True if density fell below full-throttle limit */
} pa28_rpm_result_t;

typedef struct {
    pa28_mixture_t mixture;
    bool           reserve_45m;
    pa28_power_t   power;
    double         alt_ft;
    double         isa_dev_c;
    bool           fairings;
    double         range_before_fairings_nm;
    double         range_nm;             /* Final range (climb+descent included) [NM] */
    double         temp_correction_nm;   /* Delta-T adjustment before fairings [NM] */
    double         fairings_penalty_nm;  /* 7% loss if fairings absent [NM] */
    double         alt_ranges_nm[3];     /* Comparison for 55/65/75%; <0 if out of domain */
} pa28_range_result_t;

/* --------------------------------------------------------------------------
 * Utilities & Atmosphere (src/pa28_isa.c)
 * -------------------------------------------------------------------------- */
const char *pa28_strerror(pa28_err_t err);
int         pa28_power_percent(pa28_power_t pwr);
const char *pa28_mixture_name(pa28_mixture_t mix);

/* Compute ISA troposphere state from pressure altitude [ft] and ISA dev [deg C] or OAT [deg C]. */
pa28_err_t pa28_atmos_from_isa_dev(double alt_ft, double isa_dev_c,
                                   pa28_atmos_t *out);
pa28_err_t pa28_atmos_from_oat_c(double alt_ft, double oat_c,
                                 pa28_atmos_t *out);

/* --------------------------------------------------------------------------
 * Climb Performance (src/pa28_climb.c)
 * -------------------------------------------------------------------------- */

/*
 * Rate of Climb — Piper VB-1180 Figure 5-17 (2440 lb, full throttle, 79 KIAS).
 * Domain: -1000 <= alt_ft <= 20000, 180 <= oat_k <= 330.
 * Subtracts 40 ft/min when fairings == false.
 */
pa28_err_t pa28_calc_roc(double alt_ft, double oat_k, bool fairings,
                         pa28_roc_result_t *out);

/*
 * Climb Leg (Distance, Time, Fuel) — Piper VB-1180 climb charts.
 * Domain: 0 <= start_alt_ft <= end_alt_ft <= 12000.
 */
pa28_err_t pa28_calc_climb_leg(double start_alt_ft, double start_isa_dev_c,
                               double end_alt_ft, double end_isa_dev_c,
                               pa28_climb_result_t *out);

/* --------------------------------------------------------------------------
 * Cruise Performance (src/pa28_cruise.c)
 * -------------------------------------------------------------------------- */

/*
 * Cruise TAS & Vmax — Piper VB-1180 Figures 5-21 (Best Power) & 5-23 (Best Economy).
 * Assumes 2300 lb mid-cruise weight. Domain: 0 <= alt_ft <= 10000, 220 <= oat_k <= 320.
 * Supports 55%, 65%, 75%, and 100% (Vmax). Subtracts 7 kt when fairings == false.
 */
pa28_err_t pa28_calc_cruise_tas(pa28_mixture_t mix, double alt_ft, double oat_k,
                                bool fairings, pa28_power_t pwr,
                                pa28_cruise_result_t *out);

/*
 * Cruise Engine RPM — Piper VB-1180 Figure 5-15 (Best Power, fairings installed).
 * Supports 55%, 65%, and 75%. Domain: 0 <= alt_ft <= 36000, 180 <= oat_k <= 330.
 * Clamps sigma at full-throttle POH envelope bounds and flags sigma_clamped.
 */
pa28_err_t pa28_calc_rpm(double alt_ft, double oat_k, pa28_power_t pwr,
                         pa28_rpm_result_t *out);

/*
 * Cruise Range — Piper VB-1180 Figures 5-25 (Best Power) & 5-27 (Best Economy).
 * Assumes 2300 lb mid-cruise weight, still air, 48 US gal usable fuel; includes
 * climb and descent distance. Supports 55%, 65%, and 75% power up to curve
 * ceiling (9000..13000 ft depending on setting). Applies 7% penalty if !fairings.
 */
pa28_err_t pa28_calc_range(pa28_mixture_t mix, bool reserve_45m,
                           pa28_power_t pwr, double alt_ft,
                           double isa_dev_c, bool fairings,
                           pa28_range_result_t *out);

#endif /* PA28_H */
