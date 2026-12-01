# TankView 2.0 — Tank Configuration & Geometry Specification

**Organization**: Sightek Nigeria Limited  
**Document Status**: Phase 3 Implemented (`lib/TankModel/`)

---

## 1. Overview

[TankModel.h](../lib/TankModel/TankModel.h) / [TankModel.cpp](../lib/TankModel/TankModel.cpp) normalizes water depth (metres) into:
1. **Water-depth percentage**: $100 \times \frac{h}{H}$
2. **Water volume (litres)**: $V(h)$ according to tank geometry
3. **Water-volume percentage**: $100 \times \frac{V(h)}{C}$

Depth percentage and volume percentage are **explicitly distinguished** because horizontal cylinders and irregular tanks are nonlinear. If tank geometry or capacity is unconfigured or fails validation, `computeVolumeLiters()` and `computeVolumePercent()` return `OptionalFloat::none()`—never an invented volume.

---

## 2. Supported Geometry Models

| Geometry | Enum | Volume Formula |
|---|---|---|
| Vertical Cylinder | `VERTICAL_CYLINDER` | $V(h) = C \cdot \frac{h}{H}$ |
| Rectangular / Prism | `RECTANGULAR` | $V(h) = C \cdot \frac{h}{H}$ |
| Horizontal Cylinder | `HORIZONTAL_CYLINDER` | $R = H/2$, $V(h) = \frac{C}{\pi R^2}\!\left[R^2 \arccos\!\left(\frac{R-h}{R}\right) - (R-h)\sqrt{2Rh - h^2}\right]$ |
| Custom Lookup Table | `CUSTOM_LOOKUP_TABLE` | Piecewise linear interpolation over up to `16` strictly monotonic `(depthMeters, volumeLiters)` points |
| Unconfigured | `UNCONFIGURED` | Returns `OptionalFloat::none()` |

Example verification for a horizontal cylinder ($H = 2.0\text{ m}$, $C = 4,000\text{ L}$):
- At $h = 1.0\text{ m}$ (`50.0%` depth): $V = 2,000\text{ L}$ (`50.0%` volume).
- At $h = 0.5\text{ m}$ (`25.0%` depth): $V \approx 782\text{ L}$ (`19.55%` volume — distinct from depth percentage!).

---

## 3. Validation Rules

`TankModel::validate()` enforces:
- `heightMeters > 0` and `capacityLiters > 0` (finite)
- `0 <= minMeasurableDepthMeters < maxMeasurableDepthMeters <= heightMeters`
- `|sensorOffsetMeters| <= heightMeters`
- Ordered thresholds: `0 <= lowLevelPct < highLevelPct <= criticalHighPct <= 100`
- For `CUSTOM_LOOKUP_TABLE`: `2..16` points with strictly increasing `depthMeters`, non-decreasing `volumeLiters`, and all values within `[0, heightMeters]` and `[0, capacityLiters]`.
