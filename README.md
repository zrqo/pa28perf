# Piper PA-28-161 Warrior II Performance Calculator

> **Disclaimer:** This software is an experimental computational tool for
> educational, analytical, and software-engineering purposes only. It is
> **not approved** for flight planning, operational decision-making, or
> performance guarantees, and must **not** be used as a substitute for the
> official Piper PA-28-161 Pilot's Operating Handbook (POH) / Airplane Flight
> Manual (AFM). Always rely solely on the approved POH / AFM.

---

## Overview

This project consolidates a suite of C11 performance calculators for the
**Piper PA-28-161 Warrior II** into a single modular library and CLI tool
(`pa28perf`). All subcommands accept conventional aviation units (`ft`, `°C`,
`%` power) and can generate either human-readable reports or JSON (`--json`).

---

## Web Version

An interactive web version of these calculators (backed by `pa28perf` via CGI)
is available at:

**<https://wax.cafe/pa28perf>**

---

## Data Sources, Provenance & Modelling Assumptions

All performance curves are reverse-engineered polynomial or piecewise-linear
approximations derived from:

**PA-28-161 Warrior II POH (Report VB-1180 by Piper Aircraft Corporation)**

### 1. Atmospheric Model (`pa28_isa.c`)

Computations involving air density use the ICAO International Standard
Atmosphere (ISA) troposphere model:

- Sea-level pressure: $p_0 = 101325\text{ Pa}$
- Sea-level temperature: $T_0 = 288.15\text{ K}$ ($15.0\ ^\circ\text{C}$)
- Tropospheric lapse rate: $L = 0.0065\text{ K/m}$
- Standard gravity: $g_0 = 9.80665\text{ m/s}^2$
- Specific gas constant for dry air: $R = 287.05287\text{ J/(kg}\cdot\text{K)}$

At pressure altitude $z$ (in metres, $z = 0.3048 \times z_{\text{ft}}$) and
outside air temperature $T_{\text{OAT}}$ (in Kelvin):

$$p(z) = p_0 \left(1 - \frac{L z}{T_0}\right)^{\frac{g_0}{L R}}, \qquad
  \sigma = \frac{\rho}{\rho_0} = \frac{p(z)}{p_0} \cdot \frac{T_0}{T_{\text{OAT}}}$$

### 2. Rate of Climb — `pa28perf roc` (`pa28_climb.c`)

- **Source:** Report VB-1180, **Figure 5-17** (Issued 13 Aug 1982)
- **POH Conditions:**
  - Gross weight: **2440 lb**
  - **Full throttle**
  - Mixture leaned in accordance with Lycoming operating instructions (POH Section 4)
  - Constant climb speed: **79 KIAS**
- **Model:** Reverse-engineered quadratic polynomial in the dimensionless
  density ratio $\sigma$, yielding rate of climb in **ft/min** (floored at
  `0 ft/min` if the polynomial evaluates below zero).
- **Wheel Fairings:** If wheel fairings are **not** installed, a **40 ft/min**
  penalty is subtracted (floored at `0 ft/min`).
- **Valid Domain:** $-1000\text{ ft} \le z \le 20000\text{ ft}$,
  $180\text{ K} \le T_{\text{OAT}} \le 330\text{ K}$.

### 3. Climb Leg Model (Distance, Time & Fuel) — `pa28perf climb` (`pa28_climb.c`)

- **Source:** Report VB-1180, **Figure 5-19** (Issued 13 Aug 1982)
- **Model:** Tabulated temperature-dependent quadratics $y(T)$ at 1,000 ft
  intervals from **0 ft to 12,000 ft** pressure altitude, feeding polynomial
  integrals $x(y)$ (distance in m), $t(y)$ (time in s), and $Q(y)$ (fuel in L),
  linearly interpolated in pressure altitude between 1,000 ft grid points.
- **Temperature Clamping:** $T_{\min} = 233.15\text{ K}$ at all altitudes;
  altitude-dependent $T_{\max}$:
  - $\le 8000\text{ ft}$: $313.15\text{ K}$
  - $\le 9000\text{ ft}$: $295.75\text{ K}$
  - $\le 10000\text{ ft}$: $283.95\text{ K}$
  - $\le 11000\text{ ft}$: $274.75\text{ K}$
  - $> 11000\text{ ft}$: $264.15\text{ K}$
- **Varying $\Delta T$ Handling:** Climb legs are stepped across 1,000 ft
  boundaries using linearly interpolated midpoint $\Delta T$ so that differing
  start/end $\Delta T$ values do not distort the skipped lower-altitude column.
- **Valid Domain:** $0\text{ ft} \le z_{\text{start}} \le z_{\text{end}} \le 12000\text{ ft}$.
  (Model is tuned for climbs only.)

### 4. Cruise TAS & $V_{\max}$ — `pa28perf cruise` (`pa28_cruise.c`)

- **Sources:** Report VB-1180:
  - **Figure 5-21:** Best Power Cruise Performance (Issued 13 Aug 1982)
  - **Figure 5-23:** Best Economy Cruise Performance (Issued 13 Aug 1982, Revised 15 Jul 1988)
- **POH Conditions:**
  - Mixture leaned per Section 4 instructions
  - Mid-cruise weight: **2300 lb**
- **Model:**
  - 55%, 65%, 75% power: quadratic polynomials in the dimensionless density
    ratio $\sigma$, yielding cruise TAS in **m/s** (converted to knots for
    display).
  - 100% power ($V_{\max}$): quartic polynomial in $\sigma$ yielding **knots**
    for Best Power; quadratic polynomial in $\sigma$ yielding **m/s** for Best
    Economy (nominal $\sigma \in [0.693, 0.749]$; a warning flag is raised
    outside this range).
  - Computed speed is capped at Best-Power $V_{\max}$ for the given $\sigma$.
- **Wheel Fairings:** If wheel fairings are **not** installed, **7 knots**
  is subtracted after capping at $V_{\max}$.
- **Valid Domain:** $0\text{ ft} \le z \le 10000\text{ ft}$ ($0\text{–}3048\text{ m}$),
  $220\text{ K} \le T_{\text{OAT}} \le 320\text{ K}$.

### 5. Cruise Engine / Propeller RPM — `pa28perf rpm` (`pa28_cruise.c`)

- **Source:** Report VB-1180, **Figure 5-15** "Engine Performance"
  (Issued 13 Aug 1982, Revised 15 Oct 1982)
- **POH Conditions:**
  - Best-power mixture per POH Section 4 (Lycoming operating instructions)
  - Wheel fairings installed
  - Power setting expressed as a fraction of rated engine power
- **Model:** Reverse-engineered quadratic polynomials in the dimensionless
  density ratio $\sigma$ (yielding engine/propeller speed in **RPM**) for 55%,
  65%, and 75% power, with lower $\sigma$ bounds matching the full-throttle
  POH envelope:
  - 55% power: $\sigma \ge 0.6082$
  - 65% power: $\sigma \ge 0.6625$
  - 75% power: $\sigma \ge 0.7874$
  If density falls below the envelope threshold, $\sigma$ is clamped and the
  output explicitly notes that clamping occurred.

### 6. Cruise Range — `pa28perf range` (`pa28_cruise.c`)

- **Sources:** Report VB-1180:
  - **Figure 5-25:** Best-Power Mixture Range (Issued 13 Aug 1982)
  - **Figure 5-27:** Best-Economy Mixture Range (Issued 13 Aug 1982)
- **POH Conditions:**
  - Mixture leaned per Section 4 instructions
  - Still-air conditions
  - Mid-cruise weight: **2300 lb**
  - **48 US gallons** usable fuel
  - **Distance to climb and descend is INCLUDED** in all range values
- **Model:** Linear interpolation in pressure altitude from sea level to the
  chart ceiling for each curve:
  - Best Power, 45-min reserve: 55% (515–561 NM @ 12k ft), 65% (501–549.5 NM @ 12k ft), 75% (475–525 NM @ 9k ft)
  - Best Power, zero reserve: 55% (579.5–629.5 NM @ 13k ft), 65% (560–615 NM @ 13k ft), 75% (525–588 NM @ 9k ft)
  - Best Economy, 45-min reserve: 55% (585–636 NM @ 12k ft), 65% (570–628 NM @ 12k ft), 75% (538–589.5 NM @ 9k ft)
  - Best Economy, zero reserve: 55% (655–714 NM @ 12k ft), 65% (640–705 NM @ 12k ft), 75% (603–661 NM @ 9k ft)
- **Temperature Corrections:**
  - Best Power: $+0.6\text{ NM/K}$ for $\Delta T > 0$; $+1.0\text{ NM/K}$ for $\Delta T < 0$
  - Best Economy: $+0.7\text{ NM/K}$ for $\Delta T > 0$; $+1.1\text{ NM/K}$ for $\Delta T < 0$
- **Wheel Fairings:** Range may be reduced by **up to 7%** without fairings;
  this tool assumes the **full 7% penalty** (`* 0.93`) after temperature
  correction.

---

## Building

Requires a standard C11 compiler (`cc`, `clang`, or `gcc`) and `make` (compatible
with both BSD `make` and GNU `make`):

```sh
make
make test
```

---

## CLI Usage

```sh
pa28perf <command> [options]
```

All commands accept `--alt FT`, `--isa C` (ISA deviation) or `--oat C` (OAT in °C),
and `--json`. Power accepts either percentages (`55`, `65`, `75`, `100`) or
fractions (`0.55`, `0.65`, `0.75`, `1.0`).

```sh
# Rate of climb at 3000 ft, ISA +10 C, without wheel fairings
./pa28perf roc --alt 3000 --isa 10 --no-fairings

# Climb leg from sea level to 6000 ft at ISA +5 C
./pa28perf climb --start-alt 0 --end-alt 6000 --isa 5

# Cruise TAS at 6000 ft, 15 C OAT, 65% power, best economy
./pa28perf cruise --alt 6000 --oat 15 --power 65 --mix economy

# Max cruise speed (Vmax) at 2000 ft, standard day
./pa28perf cruise --alt 2000 --isa 0 --power 100 --mix power

# Cruise RPM at 6000 ft, standard day, 65% power
./pa28perf rpm --alt 6000 --isa 0 --power 65

# Cruise range at 6000 ft, standard day, 65% power, best economy, no reserve, JSON
./pa28perf range --alt 6000 --isa 0 --power 65 --mix economy --no-reserve --json
```

---

## License

Licensed under the **BSD 2-Clause License**. See [`LICENSE`](LICENSE) for details.
