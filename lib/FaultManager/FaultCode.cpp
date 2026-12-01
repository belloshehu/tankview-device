#include "FaultCode.h"

#include <stddef.h>

namespace tankview {
namespace fault {

namespace {

constexpr FaultResponseMask kCriticalLockoutResp =
    RESP_LOG_ONLY | RESP_DISPLAY_WARNING | RESP_WARNING_INDICATOR | RESP_INHIBIT_START |
    RESP_STOP_PUMP | RESP_ENTER_LOCKOUT | RESP_REQUIRE_ACK;

constexpr FaultResponseMask kStopAndInhibitResp =
    RESP_LOG_ONLY | RESP_DISPLAY_WARNING | RESP_WARNING_INDICATOR | RESP_INHIBIT_START |
    RESP_STOP_PUMP;

constexpr FaultResponseMask kWarnOnlyResp =
    RESP_LOG_ONLY | RESP_DISPLAY_WARNING | RESP_WARNING_INDICATOR;

const FaultCodeMetadata kFaultCatalog[] = {
    {FaultCode::NONE, FaultCategory::SYSTEM, FaultSeverity::INFO, RESP_NONE, false,
     FaultRecoveryAction::NONE, "NONE", "No fault", "No action required"},

    // General Sensor Faults
    {FaultCode::SENSOR_UNAVAILABLE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "SENS_UNAVAIL", "Active sensor unavailable", "Check sensor wiring & power"},
    {FaultCode::SENSOR_COMM_FAILURE, FaultCategory::COMMUNICATION, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "SENS_COMM", "Sensor communication failure", "Check HX710B DOUT/SCK wiring"},
    {FaultCode::SENSOR_CALIBRATION_INVALID, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::CALIBRATE_SENSOR,
     "CAL_INVALID", "Sensor calibration missing/invalid", "Calibrate active sensor"},
    {FaultCode::SENSOR_STALE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "SENS_STALE", "Sensor measurement stale", "Inspect sensor acquisition"},
    {FaultCode::SENSOR_ADC_SATURATION, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "ADC_SAT", "Sensor ADC saturated", "Check sensor range & wiring"},
    {FaultCode::SENSOR_NOISE_EXCESSIVE, FaultCategory::SENSOR, FaultSeverity::WARNING,
     kWarnOnlyResp, false, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "SENS_NOISE", "Excessive sensor noise", "Check shielding & mounting"},
    {FaultCode::SENSOR_DISAGREEMENT, FaultCategory::SENSOR, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "SENS_DISAGR", "Conflicting sensor measurements", "Compare & recalibrate sensors"},
    {FaultCode::SENSOR_UNEXPECTED_TRANSITION, FaultCategory::SENSOR, FaultSeverity::WARNING,
     kWarnOnlyResp | RESP_INHIBIT_START, false, FaultRecoveryAction::USER_ACK_REQUIRED,
     "SENS_JUMP", "Unexpected level transition", "Inspect sensor & tank turbulence"},
    {FaultCode::SENSOR_INIT_FAILED, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "SENS_INIT", "Sensor initialization failed", "Check hardware & restart"},
    {FaultCode::SENSOR_CONFIG_FAILED, FaultCategory::CONFIGURATION, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::RESTORE_VALID_CONFIG,
     "SENS_CFG", "Sensor configuration failed", "Review sensor selection"},
    {FaultCode::ALL_SENSORS_UNAVAILABLE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "ALL_SENS_OFF", "All configured sensors unavailable", "Restore a valid level sensor"},

    // Float Switch Faults
    {FaultCode::FLOAT_INSTABILITY, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp | RESP_REQUIRE_ACK, true, FaultRecoveryAction::USER_ACK_REQUIRED,
     "FLT_CHATTER", "Float switch chatter/instability", "Check float tether & pull resistor"},
    {FaultCode::FLOAT_EXCESSIVE_SWITCHING, FaultCategory::SENSOR, FaultSeverity::WARNING,
     kWarnOnlyResp | RESP_INHIBIT_START, false, FaultRecoveryAction::USER_ACK_REQUIRED,
     "FLT_FREQ", "Excessive float switch cycling", "Check tank turbulence & float"},
    {FaultCode::FLOAT_RUNTIME_EXCEEDED, FaultCategory::HYDRAULIC, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "FLT_MAXRUN", "Float fill request exceeded max runtime", "Inspect pump, source & float"},

    // Resistive Reed Faults
    {FaultCode::REED_INVALID_RESISTANCE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "REED_RES", "Reed ladder invalid resistance", "Check reed wiring & pull-up"},
    {FaultCode::REED_STEP_OSCILLATION, FaultCategory::SENSOR, FaultSeverity::WARNING,
     kWarnOnlyResp, false, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "REED_OSC", "Reed switch step oscillation", "Inspect float magnet & calm surface"},
    {FaultCode::REED_UNRECOGNIZED_RANGE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::CALIBRATE_SENSOR,
     "REED_RANGE", "Reed reading outside calibration table", "Recalibrate reed step table"},

    // Pressure HX710B Faults
    {FaultCode::PRESSURE_OUT_OF_RANGE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "PRES_RANGE", "Pressure outside configured range", "Check tubing & pressure transducer"},
    {FaultCode::PRESSURE_IMPLAUSIBLE_CHANGE, FaultCategory::SENSOR, FaultSeverity::ERROR,
     kStopAndInhibitResp, true, FaultRecoveryAction::USER_ACK_REQUIRED,
     "PRES_JUMP", "Implausible sudden pressure change", "Inspect air tube & HX710B"},
    {FaultCode::PRESSURE_PNEUMATIC_LEAK_SUSPECTED, FaultCategory::HYDRAULIC, FaultSeverity::WARNING,
     kWarnOnlyResp, false, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "PRES_LEAK", "Possible pneumatic tube leak", "Inspect trapped-air tube seals"},
    {FaultCode::PRESSURE_DRIFT_SUSPECTED, FaultCategory::SENSOR, FaultSeverity::WARNING,
     kWarnOnlyResp, false, FaultRecoveryAction::CALIBRATE_SENSOR,
     "PRES_DRIFT", "Possible pressure baseline drift", "Verify zero point & recalibrate"},

    // Hydraulic / Filling / Overflow / Dry-Run
    {FaultCode::FILLING_PROGRESS_INSUFFICIENT, FaultCategory::HYDRAULIC, FaultSeverity::ERROR,
     kStopAndInhibitResp | RESP_ENTER_LOCKOUT | RESP_REQUIRE_ACK, true,
     FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED, "FILL_SLOW",
     "Insufficient filling progress observed", "Inspect pump, source, pipes & sensor"},
    {FaultCode::WATER_LEVEL_NOT_INCREASING, FaultCategory::HYDRAULIC, FaultSeverity::ERROR,
     kStopAndInhibitResp | RESP_ENTER_LOCKOUT | RESP_REQUIRE_ACK, true,
     FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED, "NO_FILL_RISE",
     "Water level not increasing during fill", "Check pump, water source & valves"},
    {FaultCode::UNEXPECTED_LEVEL_DECREASE, FaultCategory::HYDRAULIC, FaultSeverity::ERROR,
     kStopAndInhibitResp | RESP_ENTER_LOCKOUT | RESP_REQUIRE_ACK, true,
     FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED, "LVL_DROP_RUN",
     "Unexpected level drop while pumping", "Check for leak, outflow or sensor fault"},
    {FaultCode::FILLING_DURATION_EXCEEDED, FaultCategory::HYDRAULIC, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "FILL_DUR_MAX", "Filling duration exceeded safe limit", "Inspect pump, source & tank"},
    {FaultCode::OVERFLOW_RISK_HIGH_LEVEL, FaultCategory::SAFETY, FaultSeverity::CRITICAL,
     kStopAndInhibitResp | RESP_REQUIRE_ACK, true, FaultRecoveryAction::USER_ACK_REQUIRED,
     "OVFLW_HIGH", "High-level overflow protection stop", "Verify tank level & float cutoff"},
    {FaultCode::DRY_RUN_PROTECTION_UNAVAILABLE, FaultCategory::HYDRAULIC, FaultSeverity::INFO,
     RESP_LOG_ONLY, false, FaultRecoveryAction::NONE,
     "DRYRUN_NA", "Dry-run hardware verification unavailable", "Install flow/current/source sense"},
    {FaultCode::DRY_RUN_ALARM, FaultCategory::HYDRAULIC, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "DRY_RUN", "Dry-run alarm from protection hardware", "Check water source & prime pump"},

    // Pump / Runtime / Feedback / Electrical
    {FaultCode::MAX_RUNTIME_EXCEEDED, FaultCategory::PUMP, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "MAX_RUNTIME", "Max continuous pump runtime exceeded", "Inspect pump, source & sensors"},
    {FaultCode::RAPID_CYCLING_LIMIT, FaultCategory::PUMP, FaultSeverity::WARNING,
     kWarnOnlyResp | RESP_INHIBIT_START, true, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "RAPID_CYCLE", "Hourly pump start limit reached", "Wait cooldown; check tank/hysteresis"},
    {FaultCode::PUMP_FEEDBACK_NOT_OPERATING, FaultCategory::PUMP, FaultSeverity::CRITICAL,
     kCriticalLockoutResp | RESP_REQUIRE_SERVICE, true,
     FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE, "PUMP_NO_RUN",
     "Pump commanded ON but feedback shows OFF", "Check breaker, contactor & motor"},
    {FaultCode::PUMP_FEEDBACK_STILL_OPERATING, FaultCategory::PUMP, FaultSeverity::CRITICAL,
     kCriticalLockoutResp | RESP_REQUIRE_SERVICE, true,
     FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE, "WELD_RELAY",
     "Pump commanded OFF but feedback shows ON", "CUT MAINS! Welded relay/contactor"},
    {FaultCode::RELAY_CONTACT_FAILURE, FaultCategory::ELECTRICAL, FaultSeverity::CRITICAL,
     kCriticalLockoutResp | RESP_REQUIRE_SERVICE, true,
     FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE, "RELAY_FAIL",
     "Relay or contactor contact failure", "Isolate mains & service relay"},
    {FaultCode::ELECTRICAL_OVERLOAD, FaultCategory::ELECTRICAL, FaultSeverity::CRITICAL,
     kCriticalLockoutResp | RESP_REQUIRE_SERVICE, true,
     FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE, "ELEC_OVLD",
     "Pump electrical overload detected", "Check locked rotor & thermal relay"},
    {FaultCode::ELECTRICAL_UNDERLOAD, FaultCategory::ELECTRICAL, FaultSeverity::ERROR,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "ELEC_UNDLD", "Pump electrical underload detected", "Check dry run / broken shaft"},
    {FaultCode::SUPPLY_VOLTAGE_ABNORMAL, FaultCategory::ELECTRICAL, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "VOLT_ABNORM", "Abnormal AC supply voltage", "Check mains voltage stability"},

    // Configuration & Storage
    {FaultCode::CONFIG_INVALID, FaultCategory::CONFIGURATION, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::RESTORE_VALID_CONFIG,
     "CFG_INVALID", "Configuration validation failed", "Fix or factory-reset settings"},
    {FaultCode::CONFIG_CORRUPTED, FaultCategory::STORAGE, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::RESTORE_VALID_CONFIG,
     "CFG_CORRUPT", "Stored configuration CRC corrupted", "Verify defaults & reconfigure"},
    {FaultCode::STORAGE_FAILURE, FaultCategory::STORAGE, FaultSeverity::ERROR,
     kWarnOnlyResp | RESP_INHIBIT_START, false, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "STOR_FAIL", "Non-volatile storage error", "Retry save or inspect flash/NVS"},
    {FaultCode::INSTALLATION_UNVERIFIED, FaultCategory::CONFIGURATION, FaultSeverity::WARNING,
     RESP_LOG_ONLY | RESP_DISPLAY_WARNING | RESP_INHIBIT_START | RESP_REQUIRE_INSTALL_VERIFY, true,
     FaultRecoveryAction::VERIFY_INSTALLATION, "INST_UNVER",
     "Installation safety verification pending", "Complete commissioning verification"},

    // System, Watchdog, Reset & Comms
    {FaultCode::UNEXPECTED_RESET, FaultCategory::SYSTEM, FaultSeverity::WARNING,
     kWarnOnlyResp | RESP_INHIBIT_START, false, FaultRecoveryAction::USER_ACK_REQUIRED,
     "UNEXP_RESET", "Unexpected restart or brownout", "Check power supply; wait cooldown"},
    {FaultCode::WATCHDOG_RESET, FaultCategory::SYSTEM, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "WDT_RESET", "Watchdog or panic reset detected", "Inspect diagnostics & reset fault"},
    {FaultCode::LOOP_DEADLINE_EXCEEDED, FaultCategory::SYSTEM, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "LOOP_OVRN", "Control loop missed execution deadline", "Inspect firmware load & restart"},
    {FaultCode::LOW_HEAP_WARNING, FaultCategory::SYSTEM, FaultSeverity::WARNING,
     kWarnOnlyResp, false, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "HEAP_WARN", "Low free heap memory warning", "Monitor system diagnostics"},
    {FaultCode::LOW_HEAP_CRITICAL, FaultCategory::SYSTEM, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::INSPECT_HARDWARE_AND_SERVICE,
     "HEAP_CRIT", "Critical heap memory exhaustion", "Restart controller & inspect logs"},
    {FaultCode::EVENT_QUEUE_OVERFLOW, FaultCategory::SYSTEM, FaultSeverity::WARNING,
     RESP_LOG_ONLY | RESP_DISPLAY_WARNING, false, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "QUEUE_OVFL", "Safety/sensor event queue overflow", "Inspect burst fault source"},
    {FaultCode::DISPLAY_COMM_ERROR, FaultCategory::COMMUNICATION, FaultSeverity::WARNING,
     RESP_LOG_ONLY, false, FaultRecoveryAction::AUTO_WHEN_CLEAR,
     "LCD_COMM", "GLCD I2C communication degraded", "Check ST7567 SDA/SCL wiring"},

    // Safety & Predictive Boundaries
    {FaultCode::EMERGENCY_STOP_ACTIVE, FaultCategory::SAFETY, FaultSeverity::CRITICAL,
     kCriticalLockoutResp, true, FaultRecoveryAction::AUTHORIZED_RESET_REQUIRED,
     "ESTOP", "Emergency shutdown latched", "Confirm safe state & reset fault"},
    {FaultCode::SAFETY_PRODUCTION_PROHIBITED, FaultCategory::SAFETY, FaultSeverity::WARNING,
     RESP_LOG_ONLY | RESP_DISPLAY_WARNING | RESP_INHIBIT_START | RESP_REQUIRE_INSTALL_VERIFY, true,
     FaultRecoveryAction::VERIFY_INSTALLATION, "PROD_LOCKED",
     "Physical relay prohibited pending HW verify", "Complete Phase 18 HW safety sign-off"},
    {FaultCode::PREDICTIVE_MODE_DISABLED, FaultCategory::PREDICTIVE, FaultSeverity::INFO,
     RESP_LOG_ONLY | RESP_INHIBIT_START, true, FaultRecoveryAction::NONE,
     "PRED_OFF", "Predictive activation disabled in Phase 5", "Await Phase 7 + safety approval"},
    {FaultCode::PREDICTIVE_PROPOSAL_REJECTED, FaultCategory::PREDICTIVE, FaultSeverity::WARNING,
     RESP_LOG_ONLY | RESP_INHIBIT_START, true, FaultRecoveryAction::NONE,
     "PRED_DENY", "Predictive proposal failed safety bounds", "Use verified sensor mode"}};

}  // namespace

const FaultCodeMetadata& getFaultMetadata(FaultCode code) {
    const size_t count = sizeof(kFaultCatalog) / sizeof(kFaultCatalog[0]);
    for (size_t i = 0U; i < count; ++i) {
        if (kFaultCatalog[i].code == code) {
            return kFaultCatalog[i];
        }
    }
    return kFaultCatalog[0];
}

}  // namespace fault
}  // namespace tankview
