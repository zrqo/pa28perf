/*
 * Copyright (c) 2025-2026, Barry Martin
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * See the LICENSE file in the repository root for full license text.
 *
 * Climb performance models derived from Piper Report VB-1180:
 *   - Rate of Climb: Figure 5-17 (issued 13 August 1982)
 *   - Climb Leg (Distance, Time, Fuel): VB-1180 climb performance charts
 */

#include "pa28.h"

#include <math.h>
#include <stddef.h>

/* --------------------------------------------------------------------------
 * Rate of Climb (VB-1180 Figure 5-17)
 * -------------------------------------------------------------------------- */
pa28_err_t pa28_calc_roc(double alt_ft, double oat_k, bool fairings,
                         pa28_roc_result_t *out)
{
    if (out == NULL) {
        return PA28_ERR_NULL_PTR;
    }
    if (!isfinite(alt_ft) || !isfinite(oat_k)) {
        return PA28_ERR_INVALID_ARG;
    }
    if (alt_ft < -1000.0 || alt_ft > 20000.0 || oat_k < 180.0 || oat_k > 330.0) {
        return PA28_ERR_OUT_OF_RANGE;
    }

    pa28_atmos_t atmos;
    pa28_err_t err = pa28_atmos_from_oat_c(alt_ft, oat_k - 273.15, &atmos);
    if (err != PA28_OK) {
        return err;
    }

    double s = atmos.sigma;
    double roc_fpm = (-843.1259761 * s + 3345.4822584) * s - 1861.906977;
    if (roc_fpm < 0.0) {
        roc_fpm = 0.0;
    }

    /* POH note: wheel fairings removed reduces RoC by 40 ft/min. */
    if (!fairings) {
        roc_fpm -= 40.0;
        if (roc_fpm < 0.0) {
            roc_fpm = 0.0;
        }
    }

    out->atmos = atmos;
    out->roc_fpm = roc_fpm;
    out->roc_ms = roc_fpm * PA28_FPM_TO_MS;
    out->fairings = fairings;

    return PA28_OK;
}

/* --------------------------------------------------------------------------
 * Climb Leg Model (Distance, Time, Fuel from 0 to 12,000 ft)
 * -------------------------------------------------------------------------- */
typedef struct {
    double k;
    double aT;
    double aT2;
} climb_yc_t;

/*
 * Quadratic temperature parameter y(T) = k + aT*T + aT2*T^2 fitted at
 * 1,000 ft pressure-altitude increments from 0 to 12,000 ft.
 */
static const climb_yc_t y_coeffs[13] = {
    {   0.0,        0.0,       0.0      }, /*  0000 ft */
    {  15.675653, -0.103320,   0.000232 }, /*  1000 ft */
    {  44.458679, -0.303193,   0.000643 }, /*  2000 ft */
    {  83.422862, -0.593343,   0.001246 }, /*  3000 ft */
    { 107.397290, -0.791697,   0.001717 }, /*  4000 ft */
    { 125.444753, -0.943569,   0.002099 }, /*  5000 ft */
    { 137.847333, -1.058181,   0.002422 }, /*  6000 ft */
    { 159.661654, -1.251419,   0.002911 }, /*  7000 ft */
    { 220.305776, -1.725719,   0.003911 }, /*  8000 ft */
    { 166.258251, -1.336709,   0.003298 }, /*  9000 ft */
    { 211.295733, -1.699956,   0.004106 }, /* 10000 ft */
    { 135.386401, -1.088391,   0.002960 }, /* 11000 ft */
    { 157.565224, -1.279802,   0.003446 }  /* 12000 ft */
};

/* Clamp OAT within the temperature envelope covered by the POH climb charts. */
static double clamp_climb_temp_k(double T_k, double pa_ft)
{
    const double T_min = 233.15;
    double T_max;

    if (pa_ft <= 8000.0) {
        T_max = 313.15;
    } else if (pa_ft <= 9000.0) {
        T_max = 295.75;
    } else if (pa_ft <= 10000.0) {
        T_max = 283.95;
    } else if (pa_ft <= 11000.0) {
        T_max = 274.75;
    } else {
        T_max = 264.15;
    }

    if (T_k < T_min) {
        return T_min;
    }
    if (T_k > T_max) {
        return T_max;
    }
    return T_k;
}

static void integrals_at_grid(int idx, double delta_T,
                              double *x_m, double *t_s, double *Q_L)
{
    double pa_ft = (double)idx * 1000.0;
    double z_m = pa_ft * PA28_FT_TO_M;
    double T = delta_T + PA28_ISA_T0_K - PA28_ISA_LAPSE_KM * z_m;
    T = clamp_climb_temp_k(T, pa_ft);

    const climb_yc_t *c = &y_coeffs[idx];
    double y = (c->aT2 * T + c->aT) * T + c->k;

    *x_m = (((0.025928 * y - 2.0338664) * y + 61.5689992) * y + 358.6566532) * y;
    *t_s = (((0.000372 * y - 0.022434) * y + 0.504588) * y + 20.185308) * y;
    *Q_L = ((0.000096149414 * y - 0.000914176515) * y + 0.215177088958) * y;
}

static void integrals_at_alt(double pa_ft, double delta_T,
                             double *x_m, double *t_s, double *Q_L)
{
    int idx_low = (int)floor(pa_ft / 1000.0);
    if (idx_low < 0) {
        idx_low = 0;
    }
    if (idx_low >= 12) {
        integrals_at_grid(12, delta_T, x_m, t_s, Q_L);
        return;
    }

    double pa_low = (double)idx_low * 1000.0;
    double f = (pa_ft - pa_low) / 1000.0;

    if (f <= 0.0) {
        integrals_at_grid(idx_low, delta_T, x_m, t_s, Q_L);
        return;
    }

    double x_low, t_low, Q_low;
    double x_high, t_high, Q_high;
    integrals_at_grid(idx_low,     delta_T, &x_low,  &t_low,  &Q_low);
    integrals_at_grid(idx_low + 1, delta_T, &x_high, &t_high, &Q_high);

    *x_m = x_low + f * (x_high - x_low);
    *t_s = t_low + f * (t_high - t_low);
    *Q_L = Q_low + f * (Q_high - Q_low);
}

pa28_err_t pa28_calc_climb_leg(double start_alt_ft, double start_isa_dev_c,
                               double end_alt_ft, double end_isa_dev_c,
                               pa28_climb_result_t *out)
{
    if (out == NULL) {
        return PA28_ERR_NULL_PTR;
    }
    if (!isfinite(start_alt_ft) || !isfinite(start_isa_dev_c) ||
        !isfinite(end_alt_ft)   || !isfinite(end_isa_dev_c)) {
        return PA28_ERR_INVALID_ARG;
    }
    if (start_alt_ft < 0.0 || end_alt_ft > 12000.0 || end_alt_ft < start_alt_ft) {
        return PA28_ERR_OUT_OF_RANGE;
    }

    double total_x_m = 0.0;
    double total_t_s = 0.0;
    double total_Q_L = 0.0;

    /*
     * Step across 1,000 ft grid boundaries using each slice's midpoint dT.
     * When start_dT == end_dT this telescopes identically to I(end) - I(start);
     * when they differ it avoids distorting the skipped [0, start] column.
     */
    double span = end_alt_ft - start_alt_ft;
    if (span > 0.0) {
        double a = start_alt_ft;
        while (a < end_alt_ft) {
            double next_grid = (floor(a / 1000.0) + 1.0) * 1000.0;
            double b = (next_grid < end_alt_ft) ? next_grid : end_alt_ft;

            double z_mid = 0.5 * (a + b);
            double frac = (z_mid - start_alt_ft) / span;
            double dT_mid = start_isa_dev_c + frac * (end_isa_dev_c - start_isa_dev_c);

            double x1, t1, Q1;
            double x2, t2, Q2;
            integrals_at_alt(a, dT_mid, &x1, &t1, &Q1);
            integrals_at_alt(b, dT_mid, &x2, &t2, &Q2);

            total_x_m += (x2 - x1);
            total_t_s += (t2 - t1);
            total_Q_L += (Q2 - Q1);

            a = b;
        }
    }

    out->start_alt_ft = start_alt_ft;
    out->end_alt_ft = end_alt_ft;
    out->start_isa_dev_c = start_isa_dev_c;
    out->end_isa_dev_c = end_isa_dev_c;
    out->distance_m = total_x_m;
    out->distance_nm = total_x_m / PA28_NM_TO_M;
    out->time_s = total_t_s;
    out->time_min = total_t_s / 60.0;
    out->fuel_l = total_Q_L;
    out->fuel_usg = total_Q_L / PA28_USG_TO_L;

    return PA28_OK;
}
