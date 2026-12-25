/*
 * Copyright (c) 2025-2026, Barry Martin
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * See the LICENSE file in the repository root for full license text.
 *
 * Cruise performance models derived from Piper Report VB-1180:
 *   - Cruise RPM:         Figure 5-15 (issued 13 Aug 1982, rev 15 Oct 1982)
 *   - Best-Power TAS:     Figure 5-21 (issued 13 Aug 1982)
 *   - Best-Economy TAS:   Figure 5-23 (issued 13 Aug 1982, rev 15 Jul 1988)
 *   - Best-Power Range:   Figure 5-25 (issued 13 Aug 1982)
 *   - Best-Economy Range: Figure 5-27 (issued 13 Aug 1982)
 */

#include "pa28.h"

#include <math.h>
#include <stddef.h>

/* --------------------------------------------------------------------------
 * Cruise TAS & Vmax (VB-1180 Figures 5-21 & 5-23)
 * -------------------------------------------------------------------------- */
static double vmax_bestpower_knots(double s)
{
    return (((-3962.403455034 * s + 14157.409734493) * s
             - 19010.421969893) * s + 11364.123976182) * s
           - 2423.064244679;
}

static double cruise_tas_ms_best_power(double s, pa28_power_t pwr)
{
    switch (pwr) {
    case PA28_PWR_55:
        return (8.9634099 * s - 34.5502949) * s + 74.7168751;
    case PA28_PWR_65:
        return (9.4700374 * s - 36.5031376) * s + 81.0503434;
    case PA28_PWR_75:
        return (13.9257614 * s - 53.6781393) * s + 97.6539478;
    case PA28_PWR_100:
        return vmax_bestpower_knots(s) * PA28_KNOT_TO_MS;
    default:
        return 0.0;
    }
}

static double cruise_tas_ms_best_economy(double s, pa28_power_t pwr)
{
    switch (pwr) {
    case PA28_PWR_55:
        return (9.4992659 * s - 36.6158016) * s + 74.3945585;
    case PA28_PWR_65:
        return (11.5355188 * s - 44.4647273) * s + 85.3003552;
    case PA28_PWR_75:
        return (14.1773659 * s - 54.6479721) * s + 96.2886915;
    case PA28_PWR_100:
        return (-544.7925504 * s + 842.767907) * s - 262.4550337;
    default:
        return 0.0;
    }
}

pa28_err_t pa28_calc_cruise_tas(pa28_mixture_t mix, double alt_ft, double oat_k,
                                bool fairings, pa28_power_t pwr,
                                pa28_cruise_result_t *out)
{
    if (out == NULL) {
        return PA28_ERR_NULL_PTR;
    }
    if (!isfinite(alt_ft) || !isfinite(oat_k)) {
        return PA28_ERR_INVALID_ARG;
    }
    if (mix != PA28_MIX_BEST_POWER && mix != PA28_MIX_BEST_ECONOMY) {
        return PA28_ERR_INVALID_ARG;
    }
    if (pwr < PA28_PWR_55 || pwr > PA28_PWR_100) {
        return PA28_ERR_INVALID_ARG;
    }
    if (alt_ft < 0.0 || alt_ft > 10000.0 || oat_k < 220.0 || oat_k > 320.0) {
        return PA28_ERR_OUT_OF_RANGE;
    }

    pa28_atmos_t atmos;
    pa28_err_t err = pa28_atmos_from_oat_c(alt_ft, oat_k - 273.15, &atmos);
    if (err != PA28_OK) {
        return err;
    }

    double v_ms = (mix == PA28_MIX_BEST_POWER)
                  ? cruise_tas_ms_best_power(atmos.sigma, pwr)
                  : cruise_tas_ms_best_economy(atmos.sigma, pwr);

    /* Partial-power fits cannot exceed full-throttle Best-Power Vmax. */
    double vmax_ms = vmax_bestpower_knots(atmos.sigma) * PA28_KNOT_TO_MS;
    bool capped = false;
    if (v_ms > vmax_ms) {
        v_ms = vmax_ms;
        capped = true;
    }

    /* Wheel fairings removed penalty (7 kt) applied after Vmax cap. */
    if (!fairings) {
        v_ms -= 7.0 * PA28_KNOT_TO_MS;
        if (v_ms < 0.0) {
            v_ms = 0.0;
        }
    }

    out->atmos = atmos;
    out->mixture = mix;
    out->power = pwr;
    out->fairings = fairings;
    out->tas_ms = v_ms;
    out->tas_kt = v_ms / PA28_KNOT_TO_MS;
    out->capped_by_vmax = capped;
    out->econ_vmax_warn = (mix == PA28_MIX_BEST_ECONOMY &&
                           pwr == PA28_PWR_100 &&
                           (atmos.sigma < 0.693 || atmos.sigma > 0.749));

    return PA28_OK;
}

/* --------------------------------------------------------------------------
 * Cruise RPM (VB-1180 Figure 5-15)
 * -------------------------------------------------------------------------- */
pa28_err_t pa28_calc_rpm(double alt_ft, double oat_k, pa28_power_t pwr,
                         pa28_rpm_result_t *out)
{
    if (out == NULL) {
        return PA28_ERR_NULL_PTR;
    }
    if (!isfinite(alt_ft) || !isfinite(oat_k)) {
        return PA28_ERR_INVALID_ARG;
    }
    if (pwr != PA28_PWR_55 && pwr != PA28_PWR_65 && pwr != PA28_PWR_75) {
        return PA28_ERR_INVALID_ARG;
    }
    if (alt_ft < 0.0 || alt_ft > 36000.0 || oat_k < 180.0 || oat_k > 330.0) {
        return PA28_ERR_OUT_OF_RANGE;
    }

    pa28_atmos_t atmos;
    pa28_err_t err = pa28_atmos_from_oat_c(alt_ft, oat_k - 273.15, &atmos);
    if (err != PA28_OK) {
        return err;
    }

    /* Lower sigma bounds match the full-throttle envelope in Figure 5-15. */
    static const double min_sigma[3] = { 0.6082, 0.6625, 0.7874 };
    double s = atmos.sigma;
    bool clamped = false;
    if (s < min_sigma[pwr]) {
        s = min_sigma[pwr];
        clamped = true;
    }

    double rpm;
    switch (pwr) {
    case PA28_PWR_55:
        rpm = (419.8618 * s - 1619.6978) * s + 3394.8412;
        break;
    case PA28_PWR_65:
        rpm = (407.5055 * s - 1572.0310) * s + 3504.5305;
        break;
    case PA28_PWR_75:
        rpm = (417.5923 * s - 1610.9426) * s + 3673.3556;
        break;
    default:
        return PA28_ERR_INVALID_ARG;
    }

    out->atmos = atmos;
    out->power = pwr;
    out->sigma_used = s;
    out->rpm = rpm;
    out->sigma_clamped = clamped;

    return PA28_OK;
}

/* --------------------------------------------------------------------------
 * Cruise Range (VB-1180 Figures 5-25 & 5-27)
 * -------------------------------------------------------------------------- */
typedef struct {
    double zmax_ft;
    double range_sl_nm;
    double range_max_nm;
} range_curve_t;

/* Indexed as [mixture][reserve_idx (0=45m, 1=none)][power_idx (55,65,75)] */
static const range_curve_t range_curves[2][2][3] = {
    /* PA28_MIX_BEST_POWER (Figure 5-25) */
    {
        /* 45-min reserve */
        {
            { 12000.0, 515.0, 561.0 },
            { 12000.0, 501.0, 549.5 },
            {  9000.0, 475.0, 525.0 }
        },
        /* zero reserve */
        {
            { 13000.0, 579.5, 629.5 },
            { 13000.0, 560.0, 615.0 },
            {  9000.0, 525.0, 588.0 }
        }
    },
    /* PA28_MIX_BEST_ECONOMY (Figure 5-27) */
    {
        /* 45-min reserve */
        {
            { 12000.0, 585.0, 636.0 },
            { 12000.0, 570.0, 628.0 },
            {  9000.0, 538.0, 589.5 }
        },
        /* zero reserve */
        {
            { 12000.0, 655.0, 714.0 },
            { 12000.0, 640.0, 705.0 },
            {  9000.0, 603.0, 661.0 }
        }
    }
};

static double eval_range_curve(pa28_mixture_t mix, bool reserve_45m,
                               pa28_power_t pwr, double alt_ft,
                               double isa_dev_c, bool fairings,
                               double *temp_corr_out, double *before_fairings_out)
{
    int res_idx = reserve_45m ? 0 : 1;
    const range_curve_t *c = &range_curves[mix][res_idx][pwr];

    if (alt_ft < 0.0 || alt_ft > c->zmax_ft) {
        return -1.0;
    }

    double base = c->range_sl_nm +
                  (c->range_max_nm - c->range_sl_nm) * (alt_ft / c->zmax_ft);

    /* Asymmetric ISA deviation slopes per VB-1180 Figures 5-25 and 5-27. */
    double temp_corr;
    if (mix == PA28_MIX_BEST_POWER) {
        temp_corr = (isa_dev_c > 0.0 ? 0.6 : 1.0) * isa_dev_c;
    } else {
        temp_corr = (isa_dev_c > 0.0 ? 0.7 : 1.1) * isa_dev_c;
    }

    /* Full 7% penalty applied after temperature correction when fairings absent. */
    double before_fairings = base + temp_corr;
    double final_nm = fairings ? before_fairings : (before_fairings * 0.93);

    if (temp_corr_out != NULL) {
        *temp_corr_out = temp_corr;
    }
    if (before_fairings_out != NULL) {
        *before_fairings_out = before_fairings;
    }

    return final_nm;
}

pa28_err_t pa28_calc_range(pa28_mixture_t mix, bool reserve_45m,
                           pa28_power_t pwr, double alt_ft,
                           double isa_dev_c, bool fairings,
                           pa28_range_result_t *out)
{
    if (out == NULL) {
        return PA28_ERR_NULL_PTR;
    }
    if (!isfinite(alt_ft) || !isfinite(isa_dev_c)) {
        return PA28_ERR_INVALID_ARG;
    }
    if (mix != PA28_MIX_BEST_POWER && mix != PA28_MIX_BEST_ECONOMY) {
        return PA28_ERR_INVALID_ARG;
    }
    if (pwr != PA28_PWR_55 && pwr != PA28_PWR_65 && pwr != PA28_PWR_75) {
        return PA28_ERR_INVALID_ARG;
    }

    double temp_corr = 0.0;
    double before_fairings = 0.0;
    double primary = eval_range_curve(mix, reserve_45m, pwr, alt_ft,
                                      isa_dev_c, fairings,
                                      &temp_corr, &before_fairings);
    if (primary < 0.0) {
        return PA28_ERR_OUT_OF_RANGE;
    }

    out->mixture = mix;
    out->reserve_45m = reserve_45m;
    out->power = pwr;
    out->alt_ft = alt_ft;
    out->isa_dev_c = isa_dev_c;
    out->fairings = fairings;
    out->range_before_fairings_nm = before_fairings;
    out->range_nm = primary;
    out->temp_correction_nm = temp_corr;
    out->fairings_penalty_nm = fairings ? 0.0 : (before_fairings * 0.07);

    for (int i = 0; i < 3; i++) {
        out->alt_ranges_nm[i] = eval_range_curve(mix, reserve_45m,
                                                 (pa28_power_t)i, alt_ft,
                                                 isa_dev_c, fairings,
                                                 NULL, NULL);
    }

    return PA28_OK;
}
