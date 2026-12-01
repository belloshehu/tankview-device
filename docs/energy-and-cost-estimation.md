# TankView 2.0 — Energy & Electricity Cost Estimation (Phase 13)

## 1. Engineering Honesty Contract

Current TankView 2.0 hardware does **not** include AC voltage, current, or power-factor metering sensors (`electricalSensingAvailable = false`). Therefore:
- Energy (`kWh`) and monetary electricity cost are strictly **estimated** values derived from pump runtime and user-entered pump power & tariff parameters.
- TankView **never** fabricates voltage/current telemetry, **never** silently assumes a fixed motor efficiency when using mechanical horsepower (`HP`), and **never** hardcodes a Nigerian utility tariff.
- Default currency is **`NGN`** (Nigerian naira, configurable 3–6 letter ISO code), with `electricityTariff = 0` (unset) until explicitly configured by an authorized user.
- Runtime basis is explicitly tagged as `verified_runtime` (when contactor feedback is installed and verified) or `commanded_runtime` (default bench/non-contactor hardware).

## 2. Estimation Formulas & Decision Tree

```mermaid
flowchart TD
    Start["EnergyEstimator::estimate(cfg, runtimeSec, verified)"] --> Val{"validateConfig(cfg)"}
    Val -- Invalid --> Unavail1["energyValid=false (unavailableReason)"]
    Val -- Valid --> CheckKW{"ratedInputPowerKw > 0?"}
    CheckKW -- Yes --> UseKW["effectivePowerKw = ratedInputPowerKw (Preferred)"]
    CheckKW -- No --> CheckHP{"ratedHorsepower > 0?"}
    CheckHP -- No --> Unavail2["energyValid=false (Unconfigured)"]
    CheckHP -- Yes --> CheckEff{"motorEfficiency in 0.15..1.00?"}
    CheckEff -- No --> Unavail3["energyValid=false (Efficiency Required)"]
    CheckEff -- Yes --> UseHP["effectivePowerKw = (HP * 0.746) / motorEfficiency"]
    UseKW --> CalcKwh["estimatedKwh = effectivePowerKw * (runtimeSec / 3600)"]
    UseHP --> CalcKwh
    CalcKwh --> CheckTariff{"electricityTariff > 0?"}
    CheckTariff -- Yes --> CalcCost["costValid=true; estimatedCost = estimatedKwh * tariff"]
    CheckTariff -- No --> NoCost["costValid=false (Tariff Not Set)"]
```

## 3. Firmware Implementation & Endpoints
- Implementation: [EnergyEstimator.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/Statistics/EnergyEstimator.h), [EnergyEstimator.cpp](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/Statistics/EnergyEstimator.cpp).
- `GET /api/v1/energy/config` (`PERM_STATISTICS_READ`): Returns current rated power, HP, efficiency, tariff, currency (`NGN` default), and `electricalSensingAvailable: false`.
- `PATCH /api/v1/energy/config` (`PERM_PUMP_CONFIGURE`, CSRF protected): Validates finite ranges (`0..50 kW`, `0..65 HP`, `0.15..1.00` efficiency, `0..100000` tariff, 3–6 letter alpha currency code) and optimistic `configurationRevision`.
- Integrated automatically into `GET /api/v1/analytics/summary`.
