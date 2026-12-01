# TankView 2.0 — Sensor-Specific Visualization Rules

**Implementation:** [SensorVisualizations.tsx](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/dashboard/src/components/tank/SensorVisualizations.tsx)

---

## 1. Truthful Representation by Sensor Technology

| Sensor | Displayed Authoritative Data | Strictly Prohibited Fabrications |
|---|---|---|
| **Float Switch (`FLOAT_SWITCH`, Factory Default)** | Switch state (`THRESHOLD_REACHED` / `BELOW_THRESHOLD` / `UNKNOWN`), fill/stop request state, `floatControlMode` (`CABLE_HYSTERESIS` / `FIXED_HIGH_LEVEL` / `FIXED_LOW_LEVEL` / `SUPPLEMENTARY`), `floatRole`, installation verification status, last transition, pump runtime, learned fill & refill cycle durations | Never invents exact `%`, water depth, water volume, continuous trend curves, or claims a fixed single switch has independent high & low thresholds |
| **Resistive Reed Ladder (`RESISTIVE_REED`)** | Calibrated step bar (`S1..SN`), `discreteStepId / reedStepCount`, explicit lower & upper percentage bounds (`minPossibleLevelPct`–`maxPossibleLevelPct`), calibration status, measurement age | Never presents interpolated inter-step levels as physical measurements |
| **Hydrostatic Pressure (`PRESSURE_HX710`)** | Backend-calibrated `waterDepthMeters`, `waterDepthPct`, `waterVolumeLiters`, `waterVolumePct`, `±uncertaintyPct`, calibration status, measurement age | Never performs raw ADC-to-volume conversion in the browser |
| **Sensorless / Fallback (`NONE` / Faulty Primary)** | Advisory `estimatedWaterLevelPct`, lower/upper bounds, confidence score, model state, last trusted reading — or explicit `UNKNOWN` when spread exceeds `45%` or model is unavailable | Never renders advisory estimates as solid measured water; physical predictive pumping remains disabled |
