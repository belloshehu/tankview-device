# TankView 2.0 — Fault Code Reference

**Organization**: Sightek Nigeria Limited  
**Source of Truth**: [FaultCode.h](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/FaultManager/FaultCode.h), [FaultCode.cpp](file:///Users/belloshehu/Documents/PlatformIO/Projects/tankview%20device%20v2/lib/FaultManager/FaultCode.cpp)

---

## Complete Fault Code Catalog

| Code | Short Name | Category | Default Severity | Mandatory | Default Recovery | Description & Corrective Action |
|---|---|---|---|---|---|---|
| `100` | `SENS_UNAVAIL` | `SENSOR` | `ERROR` | Yes | Inspect & Svc | Active sensor unavailable — check wiring & power |
| `101` | `SENS_COMM` | `COMMUNICATION` | `ERROR` | Yes | Inspect & Svc | Sensor communication failure — check HX710B DOUT/SCK wiring |
| `102` | `CAL_INVALID` | `SENSOR` | `ERROR` | Yes | Calibrate sens | Sensor calibration missing/invalid — calibrate active sensor |
| `103` | `SENS_STALE` | `SENSOR` | `ERROR` | Yes | Auto when clear | Sensor measurement stale — inspect sensor acquisition |
| `104` | `ADC_SAT` | `SENSOR` | `ERROR` | Yes | Inspect & Svc | Sensor ADC saturated — check sensor range & wiring |
| `105` | `SENS_NOISE` | `SENSOR` | `WARNING` | No | Auto when clear | Excessive sensor noise — check shielding & mounting |
| `106` | `SENS_DISAGR` | `SENSOR` | `CRITICAL` | Yes | Clear & Reset | Conflicting sensor measurements — compare & recalibrate sensors |
| `107` | `SENS_JUMP` | `SENSOR` | `WARNING` | No | Acknowledge | Unexpected level transition — inspect sensor & tank turbulence |
| `108` | `SENS_INIT` | `SENSOR` | `ERROR` | Yes | Inspect & Svc | Sensor initialization failed — check hardware & restart |
| `109` | `SENS_CFG` | `CONFIGURATION` | `ERROR` | Yes | Fix/Reset cfg | Sensor configuration failed — review sensor selection |
| `110` | `ALL_SENS_OFF` | `SENSOR` | `ERROR` | Yes | Inspect & Svc | All configured sensors unavailable — restore a valid level sensor |
| `120` | `FLT_CHATTER` | `SENSOR` | `ERROR` | Yes | Acknowledge | Float switch chatter/instability — check tether & pull resistor |
| `121` | `FLT_FREQ` | `SENSOR` | `WARNING` | No | Acknowledge | Excessive float switch cycling — check turbulence & float |
| `122` | `FLT_MAXRUN` | `HYDRAULIC` | `CRITICAL` | Yes | Clear & Reset | Float fill request exceeded max runtime — inspect pump, source & float |
| `130` | `REED_RES` | `SENSOR` | `ERROR` | Yes | Inspect & Svc | Reed ladder invalid resistance — check wiring & pull-up |
| `131` | `REED_OSC` | `SENSOR` | `WARNING` | No | Auto when clear | Reed switch step oscillation — inspect float magnet |
| `132` | `REED_RANGE` | `SENSOR` | `ERROR` | Yes | Calibrate sens | Reed reading outside calibration table — recalibrate step table |
| `140` | `PRES_RANGE` | `SENSOR` | `ERROR` | Yes | Inspect & Svc | Pressure outside configured range — check tubing & transducer |
| `141` | `PRES_JUMP` | `SENSOR` | `ERROR` | Yes | Acknowledge | Implausible sudden pressure change — inspect air tube & HX710B |
| `142` | `PRES_LEAK` | `HYDRAULIC` | `WARNING` | No | Inspect & Svc | Possible pneumatic tube leak (`SUSPECTED`) — inspect tube seals |
| `143` | `PRES_DRIFT` | `SENSOR` | `WARNING` | No | Calibrate sens | Possible pressure baseline drift (`SUSPECTED`) — verify zero point |
| `200` | `FILL_SLOW` | `HYDRAULIC` | `ERROR` | Yes | Clear & Reset | Insufficient filling progress (`SUSPECTED`) — inspect pump/source/pipes |
| `201` | `NO_FILL_RISE` | `HYDRAULIC` | `ERROR` | Yes | Clear & Reset | Water level not increasing (`SUSPECTED`) — check pump/source/valves |
| `202` | `LVL_DROP_RUN` | `HYDRAULIC` | `ERROR` | Yes | Clear & Reset | Unexpected level drop while pumping (`PROBABLE`) — check leak/outflow |
| `203` | `FILL_DUR_MAX` | `HYDRAULIC` | `CRITICAL` | Yes | Clear & Reset | Filling duration exceeded safe limit — inspect pump, source & tank |
| `210` | `OVFLW_HIGH` | `SAFETY` | `CRITICAL` | Yes | Acknowledge | High-level overflow protection stop — verify tank level & float cutoff |
| `220` | `DRYRUN_NA` | `HYDRAULIC` | `INFO` | No | None | Dry-run hardware verification unavailable — install flow/current/source sense |
| `221` | `DRY_RUN` | `HYDRAULIC` | `CRITICAL` | Yes | Clear & Reset | Dry-run alarm from dedicated protection hardware (only if HW installed) |
| `300` | `MAX_RUNTIME` | `PUMP` | `CRITICAL` | Yes | Clear & Reset | Max continuous pump runtime exceeded — inspect pump, source & sensors |
| `301` | `RAPID_CYCLE` | `PUMP` | `WARNING` | Yes | Auto when clear | Hourly pump start limit reached — wait cooldown; check hysteresis |
| `310` | `PUMP_NO_RUN` | `PUMP` | `CRITICAL` | Yes | Inspect & Svc | Commanded ON but contactor feedback shows OFF (only if HW installed) |
| `311` | `WELD_RELAY` | `PUMP` | `CRITICAL` | Yes | Inspect & Svc | Commanded OFF but contactor feedback shows ON — **CUT MAINS** |
| `312` | `RELAY_FAIL` | `ELECTRICAL` | `CRITICAL` | Yes | Inspect & Svc | Relay/contactor contact failure (only if HW installed) |
| `320` | `ELEC_OVLD` | `ELECTRICAL` | `CRITICAL` | Yes | Inspect & Svc | Electrical overload (only if AC sensing installed) |
| `321` | `ELEC_UNDLD` | `ELECTRICAL` | `ERROR` | Yes | Clear & Reset | Electrical underload (only if AC sensing installed) |
| `322` | `VOLT_ABNORM` | `ELECTRICAL` | `CRITICAL` | Yes | Clear & Reset | Abnormal AC supply voltage (only if AC sensing installed) |
| `400` | `CFG_INVALID` | `CONFIGURATION` | `CRITICAL` | Yes | Fix/Reset cfg | Configuration validation failed — fix or factory-reset settings |
| `401` | `CFG_CORRUPT` | `STORAGE` | `CRITICAL` | Yes | Fix/Reset cfg | Stored NVS configuration CRC corrupted — verify restored defaults |
| `410` | `STOR_FAIL` | `STORAGE` | `ERROR` | No | Inspect & Svc | Non-volatile storage error — retry save or inspect NVS |
| `415` | `INST_UNVER` | `CONFIGURATION` | `WARNING` | Yes | Verify install | Installation safety verification pending — complete commissioning |
| `500` | `UNEXP_RESET` | `SYSTEM` | `WARNING` | No | Acknowledge | Unexpected restart or brownout — check power; wait cooldown |
| `501` | `WDT_RESET` | `SYSTEM` | `CRITICAL` | Yes | Clear & Reset | Watchdog or panic reset detected — inspect diagnostics & reset fault |
| `502` | `LOOP_OVRN` | `SYSTEM` | `CRITICAL` | Yes | Inspect & Svc | Control loop missed execution deadline — inspect load & restart |
| `503` | `HEAP_WARN` | `SYSTEM` | `WARNING` | No | Auto when clear | Free heap below `48 KiB` warning threshold |
| `504` | `HEAP_CRIT` | `SYSTEM` | `CRITICAL` | Yes | Inspect & Svc | Free heap below `24 KiB` critical threshold |
| `505` | `QUEUE_OVFL` | `SYSTEM` | `WARNING` | No | Auto when clear | Safety/sensor event queue overflow |
| `510` | `LCD_COMM` | `COMMUNICATION` | `WARNING` | No | Auto when clear | GLCD I2C communication degraded (never blocks safety/pump control) |
| `600` | `ESTOP` | `SAFETY` | `CRITICAL` | Yes | Clear & Reset | Emergency shutdown latched — confirm safe state & reset fault |
| `601` | `PROD_LOCKED` | `SAFETY` | `WARNING` | Yes | Verify install | Physical relay prohibited pending Phase 18 hardware verification |
| `610` | `PRED_OFF` | `PREDICTIVE` | `INFO` | Yes | None | Predictive activation disabled in Phase 5 |
| `611` | `PRED_DENY` | `PREDICTIVE` | `WARNING` | Yes | None | Predictive proposal failed safety bounds |
