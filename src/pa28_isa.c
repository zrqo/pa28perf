/*
 * Copyright (c) 2025-2026, Barry Martin
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * See the LICENSE file in the repository root for full license text.
 *
 * ICAO troposphere atmosphere model and common unit/enum helpers.
 */

#include "pa28.h"

#include <math.h>
#include <stddef.h>

const char *pa28_strerror(pa28_err_t err)
{
    switch (err) {
    case PA28_OK:                return "ok";
    case PA28_ERR_NULL_PTR:      return "null pointer argument";
    case PA28_ERR_INVALID_ARG:   return "invalid argument";
    case PA28_ERR_OUT_OF_RANGE:  return "input outside valid model domain";
    case PA28_ERR_ISA_BREAKDOWN: return "ISA troposphere model breakdown";
    default:                     return "unknown error";
    }
}

int pa28_power_percent(pa28_power_t pwr)
{
    switch (pwr) {
    case PA28_PWR_55:  return 55;
    case PA28_PWR_65:  return 65;
    case PA28_PWR_75:  return 75;
    case PA28_PWR_100: return 100;
    default:           return 0;
    }
}

const char *pa28_mixture_name(pa28_mixture_t mix)
{
    switch (mix) {
    case PA28_MIX_BEST_POWER:   return "Best Power";
    case PA28_MIX_BEST_ECONOMY: return "Best Economy";
    default:                    return "Unknown";
    }
}

static pa28_err_t compute_atmos(double alt_ft, double oat_k,
                                bool use_isa_dev, double isa_dev_c,
                                pa28_atmos_t *out)
{
    if (out == NULL) {
        return PA28_ERR_NULL_PTR;
    }
    if (!isfinite(alt_ft)) {
        return PA28_ERR_INVALID_ARG;
    }

    /* Troposphere temperature ratio T_isa(z) / T0 = 1 - L*z/T0. */
    double z_m = alt_ft * PA28_FT_TO_M;
    double term = 1.0 - (PA28_ISA_LAPSE_KM * z_m / PA28_ISA_T0_K);
    if (term <= 0.0) {
        return PA28_ERR_ISA_BREAKDOWN;
    }

    double temp_isa_k = PA28_ISA_T0_K * term;
    double actual_oat_k = use_isa_dev ? (temp_isa_k + isa_dev_c) : oat_k;
    if (!isfinite(actual_oat_k) || actual_oat_k <= 0.0) {
        return PA28_ERR_OUT_OF_RANGE;
    }

    /*
     * Ideal gas law cancels R and p0 in sigma:
     *   sigma = rho / rho0 = (p / p0) * (T0 / T_oat)
     */
    const double b_exp = PA28_ISA_G0_MS2 / (PA28_ISA_LAPSE_KM * PA28_ISA_R_AIR);
    double p_ratio = pow(term, b_exp);
    double pressure_pa = PA28_ISA_P0_PA * p_ratio;
    double sigma = p_ratio * (PA28_ISA_T0_K / actual_oat_k);

    out->z_m = z_m;
    out->temp_isa_k = temp_isa_k;
    out->oat_k = actual_oat_k;
    out->isa_dev_c = actual_oat_k - temp_isa_k;
    out->pressure_pa = pressure_pa;
    out->sigma = sigma;
    double da_m = (PA28_ISA_T0_K / PA28_ISA_LAPSE_KM) * (1.0 - pow(sigma, 1.0 / (b_exp - 1.0)));
    out->density_alt_ft = da_m / PA28_FT_TO_M;

    return PA28_OK;
}

pa28_err_t pa28_atmos_from_isa_dev(double alt_ft, double isa_dev_c,
                                   pa28_atmos_t *out)
{
    if (!isfinite(isa_dev_c)) {
        return PA28_ERR_INVALID_ARG;
    }
    return compute_atmos(alt_ft, 0.0, true, isa_dev_c, out);
}

pa28_err_t pa28_atmos_from_oat_c(double alt_ft, double oat_c,
                                 pa28_atmos_t *out)
{
    if (!isfinite(oat_c)) {
        return PA28_ERR_INVALID_ARG;
    }
    return compute_atmos(alt_ft, oat_c + 273.15, false, 0.0, out);
}
