/*
 * Copyright (c) 2025-2026, Barry Martin
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * See the LICENSE file in the repository root for full license text.
 *
 * Unified CLI frontend for the PA-28-161 Warrior II performance library.
 */

#include "pa28.h"

#include <errno.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Safe CLI Parsing Helpers
 * -------------------------------------------------------------------------- */
static bool parse_double_strict(const char *s, double *out)
{
    if (s == NULL || *s == '\0') {
        return false;
    }
    errno = 0;
    char *end = NULL;
    double v = strtod(s, &end);
    if (errno != 0 || end == s || *end != '\0' || !isfinite(v)) {
        return false;
    }
    *out = v;
    return true;
}

static bool parse_power_arg(const char *s, bool allow_100, pa28_power_t *out)
{
    double v = 0.0;
    if (!parse_double_strict(s, &v)) {
        return false;
    }

    if (fabs(v - 55.0) < 1e-6 || fabs(v - 0.55) < 1e-6) {
        *out = PA28_PWR_55;
        return true;
    }
    if (fabs(v - 65.0) < 1e-6 || fabs(v - 0.65) < 1e-6) {
        *out = PA28_PWR_65;
        return true;
    }
    if (fabs(v - 75.0) < 1e-6 || fabs(v - 0.75) < 1e-6) {
        *out = PA28_PWR_75;
        return true;
    }
    if (allow_100 && (fabs(v - 100.0) < 1e-6 || fabs(v - 1.0) < 1e-6)) {
        *out = PA28_PWR_100;
        return true;
    }
    return false;
}

static bool parse_mixture_arg(const char *s, pa28_mixture_t *out)
{
    if (strcmp(s, "power") == 0 || strcmp(s, "best-power") == 0 ||
        strcmp(s, "0") == 0) {
        *out = PA28_MIX_BEST_POWER;
        return true;
    }
    if (strcmp(s, "economy") == 0 || strcmp(s, "best-economy") == 0 ||
        strcmp(s, "econ") == 0 || strcmp(s, "1") == 0) {
        *out = PA28_MIX_BEST_ECONOMY;
        return true;
    }
    return false;
}

static bool parse_bool_flag(const char *s, bool *out)
{
    if (strcmp(s, "1") == 0 || strcmp(s, "true") == 0 || strcmp(s, "yes") == 0) {
        *out = true;
        return true;
    }
    if (strcmp(s, "0") == 0 || strcmp(s, "false") == 0 || strcmp(s, "no") == 0) {
        *out = false;
        return true;
    }
    return false;
}

static const char *need_val(int *i, int argc, char **argv, const char *opt)
{
    if (*i + 1 >= argc) {
        fprintf(stderr, "Missing value for %s\n", opt);
        return NULL;
    }
    (*i)++;
    return argv[*i];
}

static pa28_err_t resolve_oat_k(double alt_ft, bool has_isa, double isa_dev_c,
                                bool has_oat, double oat_c, double *oat_k_out)
{
    if (has_isa && has_oat) {
        fprintf(stderr, "Specify either --isa or --oat, not both.\n");
        return PA28_ERR_INVALID_ARG;
    }
    pa28_atmos_t atmos;
    pa28_err_t err = has_oat
                     ? pa28_atmos_from_oat_c(alt_ft, oat_c, &atmos)
                     : pa28_atmos_from_isa_dev(alt_ft, isa_dev_c, &atmos);
    if (err == PA28_OK) {
        *oat_k_out = atmos.oat_k;
    }
    return err;
}

/* --------------------------------------------------------------------------
 * Help Text
 * -------------------------------------------------------------------------- */
static void print_top_usage(const char *prog)
{
    fprintf(stderr,
        "Piper PA-28-161 Warrior II Performance Calculator (Ref: Piper VB-1180)\n"
        "NOTE: Experimental/educational tool only. Not for operational flight planning.\n\n"
        "Usage: %s <command> [options]\n\n"
        "Commands:\n"
        "  roc      Rate of climb (full throttle, 79 KIAS)\n"
        "  climb    Climb leg distance, time, and fuel\n"
        "  cruise   Cruise TAS (55%%, 65%%, 75%%, or 100%% Vmax)\n"
        "  rpm      Cruise engine/propeller RPM\n"
        "  range    Cruise range (with/without 45-min reserve)\n\n"
        "Run '%s <command> --help' for command-specific options.\n",
        prog, prog);
}

/* --------------------------------------------------------------------------
 * Subcommand: roc
 * -------------------------------------------------------------------------- */
static int cmd_roc(int argc, char **argv)
{
    double alt_ft = 0.0;
    double isa_dev_c = 0.0;
    double oat_c = 0.0;
    bool has_isa = false;
    bool has_oat = false;
    bool fairings = true;
    bool json = false;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            printf("Usage: %s roc [options]\n"
                   "  --alt FT          Pressure altitude in ft (default: 0)\n"
                   "  --isa C           ISA temperature deviation in deg C (default: 0)\n"
                   "  --oat C           Outside air temperature in deg C\n"
                   "  --fairings 0|1    Wheel fairings installed (default: 1)\n"
                   "  --no-fairings     Shorthand for --fairings 0\n"
                   "  --json            JSON output\n", argv[0]);
            return 0;
        } else if (strcmp(a, "--alt") == 0 || strcmp(a, "-a") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &alt_ft)) {
                fprintf(stderr, "Invalid altitude.\n");
                return 1;
            }
        } else if (strcmp(a, "--isa") == 0 || strcmp(a, "-i") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &isa_dev_c)) {
                fprintf(stderr, "Invalid ISA deviation.\n");
                return 1;
            }
            has_isa = true;
        } else if (strcmp(a, "--oat") == 0 || strcmp(a, "-t") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &oat_c)) {
                fprintf(stderr, "Invalid OAT.\n");
                return 1;
            }
            has_oat = true;
        } else if (strcmp(a, "--fairings") == 0 || strcmp(a, "-f") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_bool_flag(v, &fairings)) {
                fprintf(stderr, "Invalid fairings flag (0 or 1).\n");
                return 1;
            }
        } else if (strcmp(a, "--no-fairings") == 0) {
            fairings = false;
        } else if (strcmp(a, "--json") == 0 || strcmp(a, "-j") == 0) {
            json = true;
        } else {
            fprintf(stderr, "Unknown option: %s\n", a);
            return 1;
        }
    }

    double oat_k = 0.0;
    pa28_err_t err = resolve_oat_k(alt_ft, has_isa, isa_dev_c, has_oat, oat_c, &oat_k);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s\n", pa28_strerror(err));
        return 1;
    }

    pa28_roc_result_t res;
    err = pa28_calc_roc(alt_ft, oat_k, fairings, &res);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s\n", pa28_strerror(err));
        return 1;
    }

    if (json) {
        printf("{\"alt_ft\":%.1f,\"isa_dev_c\":%.2f,\"oat_c\":%.2f,"
               "\"sigma\":%.6f,\"density_alt_ft\":%.1f,\"fairings\":%s,\"roc_fpm\":%.0f,\"roc_raw_fpm\":%.1f,\"roc_ms\":%.2f}\n",
               alt_ft, res.atmos.isa_dev_c, res.atmos.oat_k - 273.15,
               res.atmos.sigma, res.atmos.density_alt_ft, res.fairings ? "true" : "false",
               res.roc_fpm, res.roc_raw_fpm, res.roc_ms);
    } else {
        printf("Rate of climb (full throttle, 79 KIAS):\n");
        printf("  Pressure alt  : %.0f ft (ISA %+.1f C, OAT %.1f C, sigma %.3f)\n",
               alt_ft, res.atmos.isa_dev_c, res.atmos.oat_k - 273.15, res.atmos.sigma);
        printf("  Wheel fairings: %s\n", res.fairings ? "installed" : "not installed");
        printf("  Rate of climb : %.0f ft/min (%.2f m/s)\n", res.roc_fpm, res.roc_ms);
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Subcommand: climb
 * -------------------------------------------------------------------------- */
static int cmd_climb(int argc, char **argv)
{
    double start_alt_ft = 0.0;
    double end_alt_ft = 0.0;
    bool has_end_alt = false;
    double start_isa_dev_c = 0.0;
    double end_isa_dev_c = 0.0;
    bool json = false;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            printf("Usage: %s climb [options]\n"
                   "  --start-alt FT    Starting pressure altitude in ft (default: 0)\n"
                   "  --end-alt FT      Ending pressure altitude in ft (required, <= 12000)\n"
                   "  --isa C           ISA deviation for both start & end (default: 0)\n"
                   "  --start-isa C     Starting ISA deviation in deg C\n"
                   "  --end-isa C       Ending ISA deviation in deg C\n"
                   "  --json            JSON output\n", argv[0]);
            return 0;
        } else if (strcmp(a, "--start-alt") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &start_alt_ft)) {
                fprintf(stderr, "Invalid start altitude.\n");
                return 1;
            }
        } else if (strcmp(a, "--end-alt") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &end_alt_ft)) {
                fprintf(stderr, "Invalid end altitude.\n");
                return 1;
            }
            has_end_alt = true;
        } else if (strcmp(a, "--isa") == 0 || strcmp(a, "-i") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            double d = 0.0;
            if (!v || !parse_double_strict(v, &d)) {
                fprintf(stderr, "Invalid ISA deviation.\n");
                return 1;
            }
            start_isa_dev_c = d;
            end_isa_dev_c = d;
        } else if (strcmp(a, "--start-isa") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &start_isa_dev_c)) {
                fprintf(stderr, "Invalid start ISA deviation.\n");
                return 1;
            }
        } else if (strcmp(a, "--end-isa") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &end_isa_dev_c)) {
                fprintf(stderr, "Invalid end ISA deviation.\n");
                return 1;
            }
        } else if (strcmp(a, "--json") == 0 || strcmp(a, "-j") == 0) {
            json = true;
        } else {
            fprintf(stderr, "Unknown option: %s\n", a);
            return 1;
        }
    }

    if (!has_end_alt) {
        fprintf(stderr, "Error: --end-alt is required.\n");
        return 1;
    }

    pa28_climb_result_t res;
    pa28_err_t err = pa28_calc_climb_leg(start_alt_ft, start_isa_dev_c,
                                         end_alt_ft, end_isa_dev_c, &res);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s (expected 0 <= start <= end <= 12000 ft)\n",
                pa28_strerror(err));
        return 1;
    }

    if (json) {
        printf("{\"start_alt_ft\":%.1f,\"end_alt_ft\":%.1f,"
               "\"start_isa_dev_c\":%.2f,\"end_isa_dev_c\":%.2f,"
               "\"distance_m\":%.0f,\"distance_nm\":%.2f,"
               "\"time_s\":%.0f,\"time_min\":%.2f,"
               "\"fuel_l\":%.2f,\"fuel_usg\":%.2f}\n",
               res.start_alt_ft, res.end_alt_ft,
               res.start_isa_dev_c, res.end_isa_dev_c,
               res.distance_m, res.distance_nm,
               res.time_s, res.time_min,
               res.fuel_l, res.fuel_usg);
    } else {
        printf("Climb from %.0f ft (ISA %+.1f C) to %.0f ft (ISA %+.1f C):\n",
               res.start_alt_ft, res.start_isa_dev_c,
               res.end_alt_ft, res.end_isa_dev_c);
        printf("  Distance: %.1f NM (%.0f m)\n", res.distance_nm, res.distance_m);
        printf("  Time:     %.1f min (%.0f s)\n", res.time_min, res.time_s);
        printf("  Fuel:     %.1f US gal (%.1f L)\n", res.fuel_usg, res.fuel_l);
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Subcommand: cruise
 * -------------------------------------------------------------------------- */
static int cmd_cruise(int argc, char **argv)
{
    double alt_ft = 0.0;
    double isa_dev_c = 0.0;
    double oat_c = 0.0;
    bool has_isa = false;
    bool has_oat = false;
    pa28_mixture_t mix = PA28_MIX_BEST_POWER;
    pa28_power_t pwr = PA28_PWR_65;
    bool fairings = true;
    bool json = false;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            printf("Usage: %s cruise [options]\n"
                   "  --alt FT              Pressure altitude in ft (0..10000, default: 0)\n"
                   "  --isa C               ISA deviation in deg C (default: 0)\n"
                   "  --oat C               Outside air temperature in deg C\n"
                   "  --power 55|65|75|100  Power setting %% (100 = Vmax, default: 65)\n"
                   "  --mix power|economy   Mixture setting (default: power)\n"
                   "  --fairings 0|1        Wheel fairings installed (default: 1)\n"
                   "  --no-fairings         Shorthand for --fairings 0\n"
                   "  --json                JSON output\n", argv[0]);
            return 0;
        } else if (strcmp(a, "--alt") == 0 || strcmp(a, "-a") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &alt_ft)) {
                fprintf(stderr, "Invalid altitude.\n");
                return 1;
            }
        } else if (strcmp(a, "--isa") == 0 || strcmp(a, "-i") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &isa_dev_c)) {
                fprintf(stderr, "Invalid ISA deviation.\n");
                return 1;
            }
            has_isa = true;
        } else if (strcmp(a, "--oat") == 0 || strcmp(a, "-t") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &oat_c)) {
                fprintf(stderr, "Invalid OAT.\n");
                return 1;
            }
            has_oat = true;
        } else if (strcmp(a, "--power") == 0 || strcmp(a, "-p") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_power_arg(v, true, &pwr)) {
                fprintf(stderr, "Power must be 55, 65, 75, or 100.\n");
                return 1;
            }
        } else if (strcmp(a, "--mix") == 0 || strcmp(a, "-m") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_mixture_arg(v, &mix)) {
                fprintf(stderr, "Mixture must be 'power' or 'economy'.\n");
                return 1;
            }
        } else if (strcmp(a, "--fairings") == 0 || strcmp(a, "-f") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_bool_flag(v, &fairings)) {
                fprintf(stderr, "Invalid fairings flag (0 or 1).\n");
                return 1;
            }
        } else if (strcmp(a, "--no-fairings") == 0) {
            fairings = false;
        } else if (strcmp(a, "--json") == 0 || strcmp(a, "-j") == 0) {
            json = true;
        } else {
            fprintf(stderr, "Unknown option: %s\n", a);
            return 1;
        }
    }

    double oat_k = 0.0;
    pa28_err_t err = resolve_oat_k(alt_ft, has_isa, isa_dev_c, has_oat, oat_c, &oat_k);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s\n", pa28_strerror(err));
        return 1;
    }

    pa28_cruise_result_t res;
    err = pa28_calc_cruise_tas(mix, alt_ft, oat_k, fairings, pwr, &res);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s (expected 0..10000 ft, 220..320 K)\n",
                pa28_strerror(err));
        return 1;
    }

    if (json) {
        printf("{\"alt_ft\":%.1f,\"isa_dev_c\":%.2f,\"oat_c\":%.2f,"
               "\"sigma\":%.6f,\"density_alt_ft\":%.1f,\"mixture\":\"%s\",\"power_pct\":%d,"
               "\"fairings\":%s,\"tas_kt\":%.1f,\"tas_ms\":%.2f,"
               "\"capped_by_vmax\":%s,\"econ_vmax_warn\":%s}\n",
               alt_ft, res.atmos.isa_dev_c, res.atmos.oat_k - 273.15,
               res.atmos.sigma, res.atmos.density_alt_ft,
               res.mixture == PA28_MIX_BEST_POWER ? "best_power" : "best_economy",
               pa28_power_percent(res.power),
               res.fairings ? "true" : "false",
               res.tas_kt, res.tas_ms,
               res.capped_by_vmax ? "true" : "false",
               res.econ_vmax_warn ? "true" : "false");
    } else {
        printf("Cruise TAS (%s, %d%% power):\n",
               pa28_mixture_name(res.mixture), pa28_power_percent(res.power));
        printf("  Pressure alt  : %.0f ft (ISA %+.1f C, OAT %.1f C, sigma %.3f)\n",
               alt_ft, res.atmos.isa_dev_c, res.atmos.oat_k - 273.15, res.atmos.sigma);
        printf("  Wheel fairings: %s\n", res.fairings ? "installed" : "not installed (-7 kt)");
        printf("  TAS           : %.1f kt (%.1f m/s)\n", res.tas_kt, res.tas_ms);
        if (res.capped_by_vmax) {
            printf("  Note: Capped at Best-Power Vmax.\n");
        }
        if (res.econ_vmax_warn) {
            printf("  Warning: Economy Vmax used outside nominal sigma range [0.693, 0.749].\n");
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Subcommand: rpm
 * -------------------------------------------------------------------------- */
static int cmd_rpm(int argc, char **argv)
{
    double alt_ft = 0.0;
    double isa_dev_c = 0.0;
    double oat_c = 0.0;
    bool has_isa = false;
    bool has_oat = false;
    pa28_power_t pwr = PA28_PWR_65;
    bool json = false;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            printf("Usage: %s rpm [options]\n"
                   "  --alt FT          Pressure altitude in ft (default: 0)\n"
                   "  --isa C           ISA deviation in deg C (default: 0)\n"
                   "  --oat C           Outside air temperature in deg C\n"
                   "  --power 55|65|75  Power setting %% (default: 65)\n"
                   "  --json            JSON output\n", argv[0]);
            return 0;
        } else if (strcmp(a, "--alt") == 0 || strcmp(a, "-a") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &alt_ft)) {
                fprintf(stderr, "Invalid altitude.\n");
                return 1;
            }
        } else if (strcmp(a, "--isa") == 0 || strcmp(a, "-i") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &isa_dev_c)) {
                fprintf(stderr, "Invalid ISA deviation.\n");
                return 1;
            }
            has_isa = true;
        } else if (strcmp(a, "--oat") == 0 || strcmp(a, "-t") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &oat_c)) {
                fprintf(stderr, "Invalid OAT.\n");
                return 1;
            }
            has_oat = true;
        } else if (strcmp(a, "--power") == 0 || strcmp(a, "-p") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_power_arg(v, false, &pwr)) {
                fprintf(stderr, "Power must be 55, 65, or 75.\n");
                return 1;
            }
        } else if (strcmp(a, "--json") == 0 || strcmp(a, "-j") == 0) {
            json = true;
        } else {
            fprintf(stderr, "Unknown option: %s\n", a);
            return 1;
        }
    }

    double oat_k = 0.0;
    pa28_err_t err = resolve_oat_k(alt_ft, has_isa, isa_dev_c, has_oat, oat_c, &oat_k);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s\n", pa28_strerror(err));
        return 1;
    }

    pa28_rpm_result_t res;
    err = pa28_calc_rpm(alt_ft, oat_k, pwr, &res);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s\n", pa28_strerror(err));
        return 1;
    }

    if (json) {
        printf("{\"alt_ft\":%.1f,\"isa_dev_c\":%.2f,\"oat_c\":%.2f,"
               "\"sigma\":%.6f,\"density_alt_ft\":%.1f,\"sigma_used\":%.6f,\"sigma_clamped\":%s,"
               "\"power_pct\":%d,\"rpm\":%.0f}\n",
               alt_ft, res.atmos.isa_dev_c, res.atmos.oat_k - 273.15,
               res.atmos.sigma, res.atmos.density_alt_ft, res.sigma_used,
               res.sigma_clamped ? "true" : "false",
               pa28_power_percent(res.power), res.rpm);
    } else {
        printf("Cruise RPM (%d%% power):\n", pa28_power_percent(res.power));
        printf("  Pressure alt  : %.0f ft (ISA %+.1f C, OAT %.1f C, sigma %.3f)\n",
               alt_ft, res.atmos.isa_dev_c, res.atmos.oat_k - 273.15, res.atmos.sigma);
        printf("  Estimated RPM : %.0f RPM\n", res.rpm);
        if (res.sigma_clamped) {
            printf("  Note: Density below full-throttle %d%% envelope; clamped at sigma=%.4f.\n",
                   pa28_power_percent(res.power), res.sigma_used);
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Subcommand: range
 * -------------------------------------------------------------------------- */
static int cmd_range(int argc, char **argv)
{
    double alt_ft = 0.0;
    double isa_dev_c = 0.0;
    double oat_c = 0.0;
    bool has_isa = false;
    bool has_oat = false;
    pa28_mixture_t mix = PA28_MIX_BEST_POWER;
    pa28_power_t pwr = PA28_PWR_65;
    bool reserve_45m = true;
    bool fairings = true;
    bool json = false;

    for (int i = 2; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            printf("Usage: %s range [options]\n"
                   "  --alt FT              Pressure altitude in ft (default: 0)\n"
                   "  --isa C               ISA deviation in deg C (default: 0)\n"
                   "  --oat C               Outside air temperature in deg C\n"
                   "  --power 55|65|75      Power setting %% (default: 65)\n"
                   "  --mix power|economy   Mixture setting (default: power)\n"
                   "  --reserve 0|1         45-min reserve included (default: 1)\n"
                   "  --no-reserve          Shorthand for --reserve 0\n"
                   "  --fairings 0|1        Wheel fairings installed (default: 1)\n"
                   "  --no-fairings         Shorthand for --fairings 0\n"
                   "  --json                JSON output\n", argv[0]);
            return 0;
        } else if (strcmp(a, "--alt") == 0 || strcmp(a, "-a") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &alt_ft)) {
                fprintf(stderr, "Invalid altitude.\n");
                return 1;
            }
        } else if (strcmp(a, "--isa") == 0 || strcmp(a, "-i") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &isa_dev_c)) {
                fprintf(stderr, "Invalid ISA deviation.\n");
                return 1;
            }
            has_isa = true;
        } else if (strcmp(a, "--oat") == 0 || strcmp(a, "-t") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_double_strict(v, &oat_c)) {
                fprintf(stderr, "Invalid OAT.\n");
                return 1;
            }
            has_oat = true;
        } else if (strcmp(a, "--power") == 0 || strcmp(a, "-p") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_power_arg(v, false, &pwr)) {
                fprintf(stderr, "Power must be 55, 65, or 75.\n");
                return 1;
            }
        } else if (strcmp(a, "--mix") == 0 || strcmp(a, "-m") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_mixture_arg(v, &mix)) {
                fprintf(stderr, "Mixture must be 'power' or 'economy'.\n");
                return 1;
            }
        } else if (strcmp(a, "--reserve") == 0 || strcmp(a, "-r") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_bool_flag(v, &reserve_45m)) {
                fprintf(stderr, "Invalid reserve flag (0 or 1).\n");
                return 1;
            }
        } else if (strcmp(a, "--no-reserve") == 0) {
            reserve_45m = false;
        } else if (strcmp(a, "--fairings") == 0 || strcmp(a, "-f") == 0) {
            const char *v = need_val(&i, argc, argv, a);
            if (!v || !parse_bool_flag(v, &fairings)) {
                fprintf(stderr, "Invalid fairings flag (0 or 1).\n");
                return 1;
            }
        } else if (strcmp(a, "--no-fairings") == 0) {
            fairings = false;
        } else if (strcmp(a, "--json") == 0 || strcmp(a, "-j") == 0) {
            json = true;
        } else {
            fprintf(stderr, "Unknown option: %s\n", a);
            return 1;
        }
    }

    if (has_isa && has_oat) {
        fprintf(stderr, "Specify either --isa or --oat, not both.\n");
        return 1;
    }
    if (has_oat) {
        pa28_atmos_t atmos;
        pa28_err_t err = pa28_atmos_from_oat_c(alt_ft, oat_c, &atmos);
        if (err != PA28_OK) {
            fprintf(stderr, "Error: %s\n", pa28_strerror(err));
            return 1;
        }
        isa_dev_c = atmos.isa_dev_c;
    }

    pa28_range_result_t res;
    pa28_err_t err = pa28_calc_range(mix, reserve_45m, pwr, alt_ft,
                                     isa_dev_c, fairings, &res);
    if (err != PA28_OK) {
        fprintf(stderr, "Error: %s (altitude outside range envelope for %d%% power)\n",
                pa28_strerror(err), pa28_power_percent(pwr));
        return 1;
    }

    if (json) {
        printf("{\"alt_ft\":%.1f,\"isa_dev_c\":%.2f,\"mixture\":\"%s\","
               "\"reserve_45m\":%s,\"power_pct\":%d,\"fairings\":%s,"
               "\"range_nm\":%.0f,\"temp_correction_nm\":%.1f,"
               "\"fairings_penalty_nm\":%.1f,"
               "\"other_powers_nm\":{\"55\":%.0f,\"65\":%.0f,\"75\":%.0f}}\n",
               res.alt_ft, res.isa_dev_c,
               res.mixture == PA28_MIX_BEST_POWER ? "best_power" : "best_economy",
               res.reserve_45m ? "true" : "false",
               pa28_power_percent(res.power),
               res.fairings ? "true" : "false",
               res.range_nm, res.temp_correction_nm, res.fairings_penalty_nm,
               res.alt_ranges_nm[0], res.alt_ranges_nm[1], res.alt_ranges_nm[2]);
    } else {
        printf("Mixture: %s\n", pa28_mixture_name(res.mixture));
        printf("Reserve: %s\n", res.reserve_45m
               ? "Includes 45 minutes fuel reserve"
               : "Zero reserve fuel");
        printf("Power setting: %d%%\n", pa28_power_percent(res.power));
        printf("Altitude: %.0f ft\n", res.alt_ft);
        if (res.isa_dev_c > 0.0) {
            printf("Temperature deviation: +%.1f C (range increased by %.1f NM)\n",
                   res.isa_dev_c, res.temp_correction_nm);
        } else if (res.isa_dev_c < 0.0) {
            printf("Temperature deviation: %.1f C (range decreased by %.1f NM)\n",
                   res.isa_dev_c, fabs(res.temp_correction_nm));
        } else {
            printf("Temperature deviation: ISA (no correction applied)\n");
        }
        if (!res.fairings) {
            printf("Wheel fairings: NOT installed (%.1f NM penalty applied)\n",
                   res.fairings_penalty_nm);
        } else {
            printf("Wheel fairings: Installed (no penalty)\n");
        }
        printf("\nRange: %.0f NM\n\n", res.range_nm);
        printf("Note: Range includes the distance to climb and descend.\n");
        printf("Other power settings at this altitude:\n");
        printf("  Power   Range (NM)\n");
        for (int i = 0; i < 3; i++) {
            if ((pa28_power_t)i == res.power) {
                continue;
            }
            printf("  %-4d%%   ", pa28_power_percent((pa28_power_t)i));
            if (res.alt_ranges_nm[i] < 0.0) {
                printf("N/A (altitude outside domain)\n");
            } else {
                printf("%.0f\n", res.alt_ranges_nm[i]);
            }
        }
    }
    return 0;
}

/* --------------------------------------------------------------------------
 * Entry Point
 * -------------------------------------------------------------------------- */
int main(int argc, char **argv)
{
    if (argc < 2 ||
        strcmp(argv[1], "-h") == 0 ||
        strcmp(argv[1], "--help") == 0) {
        print_top_usage(argv[0]);
        return (argc < 2) ? 1 : 0;
    }

    const char *cmd = argv[1];
    if (strcmp(cmd, "roc") == 0) {
        return cmd_roc(argc, argv);
    }
    if (strcmp(cmd, "climb") == 0) {
        return cmd_climb(argc, argv);
    }
    if (strcmp(cmd, "cruise") == 0) {
        return cmd_cruise(argc, argv);
    }
    if (strcmp(cmd, "rpm") == 0) {
        return cmd_rpm(argc, argv);
    }
    if (strcmp(cmd, "range") == 0) {
        return cmd_range(argc, argv);
    }

    fprintf(stderr, "Unknown command: %s\n", cmd);
    print_top_usage(argv[0]);
    return 1;
}
