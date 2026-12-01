#ifndef TANKVIEW_DIAGNOSTIC_TYPES_H
#define TANKVIEW_DIAGNOSTIC_TYPES_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "SensorTypes.h"
#include "TankModel.h"
#include "app_config.h"

namespace tankview {
namespace maintenance {

// Section 4: Hardware-honest diagnostic capability classification
enum class CapabilitySupportState : uint8_t {
    CAP_SUPPORTED = 0,
    CAP_PARTIALLY_SUPPORTED,
    CAP_NOT_SUPPORTED,
    CAP_INSUFFICIENT_DATA,
    CAP_CALIBRATION_REQUIRED,
    CAP_DISABLED
};

inline const char* capabilityStateToStr(CapabilitySupportState s) {
    switch (s) {
        case CapabilitySupportState::CAP_SUPPORTED:           return "SUPPORTED";
        case CapabilitySupportState::CAP_PARTIALLY_SUPPORTED: return "PARTIALLY_SUPPORTED";
        case CapabilitySupportState::CAP_NOT_SUPPORTED:       return "NOT_SUPPORTED";
        case CapabilitySupportState::CAP_INSUFFICIENT_DATA:   return "INSUFFICIENT_DATA";
        case CapabilitySupportState::CAP_CALIBRATION_REQUIRED:return "CALIBRATION_REQUIRED";
        case CapabilitySupportState::CAP_DISABLED:            return "DISABLED";
        default:                                              return "UNKNOWN";
    }
}

// Section 5: Strict diagnostic terminology (never conflates statistical correlation with confirmed fault)
enum class DiagnosticClassification : uint8_t {
    CLASS_OBSERVED_ABNORMALITY = 0,
    CLASS_STATISTICAL_ANOMALY,
    CLASS_SUSPECTED_EQUIPMENT_PROBLEM,
    CLASS_PROBABLE_CAUSE,
    CLASS_MAINTENANCE_RECOMMENDATION
};

inline const char* diagClassificationToStr(DiagnosticClassification c) {
    switch (c) {
        case DiagnosticClassification::CLASS_OBSERVED_ABNORMALITY:        return "OBSERVED_ABNORMALITY";
        case DiagnosticClassification::CLASS_STATISTICAL_ANOMALY:         return "STATISTICAL_ANOMALY";
        case DiagnosticClassification::CLASS_SUSPECTED_EQUIPMENT_PROBLEM: return "SUSPECTED_EQUIPMENT_PROBLEM";
        case DiagnosticClassification::CLASS_PROBABLE_CAUSE:              return "PROBABLE_CAUSE";
        case DiagnosticClassification::CLASS_MAINTENANCE_RECOMMENDATION:  return "MAINTENANCE_RECOMMENDATION";
        default:                                                          return "UNKNOWN";
    }
}

// Section 10: Baseline readiness lifecycle
enum class BaselineReadinessState : uint8_t {
    BSTATE_UNTRAINED = 0,
    BSTATE_COLLECTING_DATA,
    BSTATE_LEARNING,
    BSTATE_READY,
    BSTATE_DEGRADED,
    BSTATE_STALE,
    BSTATE_INVALIDATED
};

inline const char* baselineReadinessToStr(BaselineReadinessState s) {
    switch (s) {
        case BaselineReadinessState::BSTATE_UNTRAINED:       return "UNTRAINED";
        case BaselineReadinessState::BSTATE_COLLECTING_DATA: return "COLLECTING_DATA";
        case BaselineReadinessState::BSTATE_LEARNING:        return "LEARNING";
        case BaselineReadinessState::BSTATE_READY:           return "READY";
        case BaselineReadinessState::BSTATE_DEGRADED:        return "DEGRADED";
        case BaselineReadinessState::BSTATE_STALE:           return "STALE";
        case BaselineReadinessState::BSTATE_INVALIDATED:     return "INVALIDATED";
        default:                                             return "UNKNOWN";
    }
}

// Section 12: Incremental trend direction
enum class TrendDirection : uint8_t {
    TREND_INSUFFICIENT = 0,
    TREND_IMPROVING,
    TREND_STABLE,
    TREND_DETERIORATING
};

inline const char* trendDirectionToStr(TrendDirection t) {
    switch (t) {
        case TrendDirection::TREND_IMPROVING:     return "IMPROVING";
        case TrendDirection::TREND_STABLE:        return "STABLE";
        case TrendDirection::TREND_DETERIORATING: return "DETERIORATING";
        default:                                  return "INSUFFICIENT";
    }
}

// Section 29: Evidence-based diagnostic confidence (NOT calibrated probabilities)
enum class DiagnosticConfidence : uint8_t {
    DCONF_UNAVAILABLE = 0,
    DCONF_VERY_LOW,
    DCONF_LOW,
    DCONF_MODERATE,
    DCONF_HIGH
};

inline const char* diagConfidenceToStr(DiagnosticConfidence c) {
    switch (c) {
        case DiagnosticConfidence::DCONF_UNAVAILABLE: return "UNAVAILABLE";
        case DiagnosticConfidence::DCONF_VERY_LOW:    return "VERY_LOW";
        case DiagnosticConfidence::DCONF_LOW:         return "LOW";
        case DiagnosticConfidence::DCONF_MODERATE:    return "MODERATE";
        case DiagnosticConfidence::DCONF_HIGH:        return "HIGH";
        default:                                      return "UNAVAILABLE";
    }
}

// Section 31: Diagnostic severity (strictly separate from SafetyManager fault severity!)
enum class DiagnosticSeverity : uint8_t {
    DSEV_INFORMATION = 0,
    DSEV_ADVISORY,
    DSEV_WARNING,
    DSEV_URGENT
};

inline const char* diagSeverityToStr(DiagnosticSeverity s) {
    switch (s) {
        case DiagnosticSeverity::DSEV_INFORMATION: return "INFORMATION";
        case DiagnosticSeverity::DSEV_ADVISORY:    return "ADVISORY";
        case DiagnosticSeverity::DSEV_WARNING:     return "WARNING";
        case DiagnosticSeverity::DSEV_URGENT:      return "URGENT";
        default:                                   return "INFORMATION";
    }
}

// Section 32: Finding lifecycle state machine
enum class FindingStatus : uint8_t {
    FSTAT_DETECTED = 0,
    FSTAT_MONITORING,
    FSTAT_ACTIVE,
    FSTAT_ACKNOWLEDGED,
    FSTAT_INVESTIGATION_REQUIRED,
    FSTAT_MAINTENANCE_SCHEDULED,
    FSTAT_RESOLVED,
    FSTAT_RECURRED,
    FSTAT_INVALIDATED
};

inline const char* findingStatusToStr(FindingStatus s) {
    switch (s) {
        case FindingStatus::FSTAT_DETECTED:               return "DETECTED";
        case FindingStatus::FSTAT_MONITORING:             return "MONITORING";
        case FindingStatus::FSTAT_ACTIVE:                 return "ACTIVE";
        case FindingStatus::FSTAT_ACKNOWLEDGED:           return "ACKNOWLEDGED";
        case FindingStatus::FSTAT_INVESTIGATION_REQUIRED: return "INVESTIGATION_REQUIRED";
        case FindingStatus::FSTAT_MAINTENANCE_SCHEDULED:  return "MAINTENANCE_SCHEDULED";
        case FindingStatus::FSTAT_RESOLVED:               return "RESOLVED";
        case FindingStatus::FSTAT_RECURRED:               return "RECURRED";
        case FindingStatus::FSTAT_INVALIDATED:            return "INVALIDATED";
        default:                                          return "UNKNOWN";
    }
}

// Section 37: Diagnostic health categories (no fabricated remaining useful life!)
enum class HealthIndicator : uint8_t {
    HIND_UNKNOWN = 0,
    HIND_HEALTHY,
    HIND_MONITORING,
    HIND_ATTENTION_REQUIRED,
    HIND_INVESTIGATION_REQUIRED
};

inline const char* healthIndicatorToStr(HealthIndicator h) {
    switch (h) {
        case HealthIndicator::HIND_HEALTHY:                return "HEALTHY";
        case HealthIndicator::HIND_MONITORING:             return "MONITORING";
        case HealthIndicator::HIND_ATTENTION_REQUIRED:     return "ATTENTION_REQUIRED";
        case HealthIndicator::HIND_INVESTIGATION_REQUIRED: return "INVESTIGATION_REQUIRED";
        default:                                           return "UNKNOWN";
    }
}

enum class DiagnosticCategory : uint8_t {
    DCAT_PUMP_PERFORMANCE = 0,
    DCAT_WATER_DEPLETION,
    DCAT_PUMP_CYCLING,
    DCAT_SENSOR_HEALTH,
    DCAT_PREDICTION_QUALITY,
    DCAT_CONTROLLER_RELIABILITY,
    DCAT_MAINTENANCE_DUE
};

inline const char* diagCategoryToStr(DiagnosticCategory c) {
    switch (c) {
        case DiagnosticCategory::DCAT_PUMP_PERFORMANCE:       return "PUMP_PERFORMANCE";
        case DiagnosticCategory::DCAT_WATER_DEPLETION:        return "WATER_DEPLETION";
        case DiagnosticCategory::DCAT_PUMP_CYCLING:           return "PUMP_CYCLING";
        case DiagnosticCategory::DCAT_SENSOR_HEALTH:          return "SENSOR_HEALTH";
        case DiagnosticCategory::DCAT_PREDICTION_QUALITY:     return "PREDICTION_QUALITY";
        case DiagnosticCategory::DCAT_CONTROLLER_RELIABILITY: return "CONTROLLER_RELIABILITY";
        case DiagnosticCategory::DCAT_MAINTENANCE_DUE:        return "MAINTENANCE_DUE";
        default:                                              return "UNKNOWN";
    }
}

// Compact Flash-indexed diagnostic codes (avoids duplicating long strings in RAM records!)
enum class DiagnosticCode : uint16_t {
    DCODE_NONE = 0,
    DCODE_PUMP_FILL_DURATION_INCREASING = 100,
    DCODE_PUMP_NET_FILL_RATE_DECLINING  = 101,
    DCODE_PUMP_ABNORMAL_FILL_PROGRESS   = 102,  // Suspected water delivery failure / possible dry-run
    DCODE_PUMP_POSSIBLE_RESTRICTION     = 103,  // Sustained reduced net fill rate / possible blockage
    DCODE_PUMP_REPEATED_RUNTIME_LIMITS  = 104,
    DCODE_DEPLETION_ABNORMAL_PERSISTENT = 200,  // Possible leakage or sustained high demand
    DCODE_DEPLETION_RAPID_UNEXPECTED    = 201,
    DCODE_CYCLING_EXCESSIVE_FREQUENCY   = 300,
    DCODE_CYCLING_REPEATED_SHORT_RUNS   = 301,
    DCODE_SENSOR_FLOAT_INSTABILITY      = 400,
    DCODE_SENSOR_REED_NOISE_OR_OSCILL   = 401,
    DCODE_SENSOR_PRESSURE_TIMEOUTS      = 402,
    DCODE_SENSOR_PRESSURE_DRIFT_OR_NOISE= 403,
    DCODE_SENSOR_SUSPECTED_STUCK        = 404,
    DCODE_SENSOR_SECONDARY_DISAGREEMENT = 405,
    DCODE_PREDICTION_ERROR_INCREASING   = 500,
    DCODE_CONTROLLER_INSTABILITY        = 600,
    DCODE_MAINTENANCE_INTERVAL_DUE      = 700
};

struct DiagnosticCodeDescriptor {
    DiagnosticCode           code;
    DiagnosticCategory       category;
    DiagnosticClassification classification;
    const char*              shortCode;
    const char*              suspectedCauses;
    const char*              recommendation;
    const char*              requiredVerification;
};

inline DiagnosticCodeDescriptor getDiagnosticDescriptor(DiagnosticCode code) {
    switch (code) {
        case DiagnosticCode::DCODE_PUMP_FILL_DURATION_INCREASING:
            return {code, DiagnosticCategory::DCAT_PUMP_PERFORMANCE,
                    DiagnosticClassification::CLASS_SUSPECTED_EQUIPMENT_PROBLEM,
                    "PUMP_FILL_SLOWING",
                    "Pump wear, inlet restriction, low supply voltage, or concurrent draw",
                    "Inspect water supply, pump inlet, and pipes; verify voltage with qualified technician",
                    "Compare next 3 normal filling sessions after inspection"};
        case DiagnosticCode::DCODE_PUMP_NET_FILL_RATE_DECLINING:
        case DiagnosticCode::DCODE_PUMP_POSSIBLE_RESTRICTION:
            return {code, DiagnosticCategory::DCAT_PUMP_PERFORMANCE,
                    DiagnosticClassification::CLASS_SUSPECTED_EQUIPMENT_PROBLEM,
                    "PUMP_POSSIBLE_RESTRICTION",
                    "Pipe blockage, valve restriction, pump deterioration, or supply limitation",
                    "Inspect pipes, valves, and strainer for restriction; schedule pump servicing",
                    "Confirm observed net fill rate returns near baseline"};
        case DiagnosticCode::DCODE_PUMP_ABNORMAL_FILL_PROGRESS:
            return {code, DiagnosticCategory::DCAT_PUMP_PERFORMANCE,
                    DiagnosticClassification::CLASS_OBSERVED_ABNORMALITY,
                    "ABNORMAL_FILL_PROGRESS",
                    "Suspected water delivery failure, empty source, airlock, or sensor issue",
                    "Inspect water supply and pump priming; note dry-run hardware sensor is not installed",
                    "Verify physical water delivery during supervised pump run"};
        case DiagnosticCode::DCODE_PUMP_REPEATED_RUNTIME_LIMITS:
            return {code, DiagnosticCategory::DCAT_PUMP_PERFORMANCE,
                    DiagnosticClassification::CLASS_SUSPECTED_EQUIPMENT_PROBLEM,
                    "REPEATED_RUNTIME_LIMITS",
                    "Insufficient delivery rate, leak during fill, or sensor failing to detect full",
                    "Inspect pump output and high-level sensor before resetting fault lockouts",
                    "Confirm normal stop before max runtime limit"};
        case DiagnosticCode::DCODE_DEPLETION_ABNORMAL_PERSISTENT:
        case DiagnosticCode::DCODE_DEPLETION_RAPID_UNEXPECTED:
            return {code, DiagnosticCategory::DCAT_WATER_DEPLETION,
                    DiagnosticClassification::CLASS_OBSERVED_ABNORMALITY,
                    "ABNORMAL_DEPLETION",
                    "Possible pipe/tank leakage, open taps, high household use, or sensor error",
                    "Check taps and plumbing for leakage or unusual water consumption",
                    "Observe pump-off water level over a quiet period"};
        case DiagnosticCode::DCODE_CYCLING_EXCESSIVE_FREQUENCY:
        case DiagnosticCode::DCODE_CYCLING_REPEATED_SHORT_RUNS:
            return {code, DiagnosticCategory::DCAT_PUMP_CYCLING,
                    DiagnosticClassification::CLASS_MAINTENANCE_RECOMMENDATION,
                    "EXCESSIVE_CYCLING",
                    "Narrow start/stop thresholds, float turbulence, small tank, or high depletion",
                    "Review pump start/stop thresholds and inspect float switch movement",
                    "Verify start frequency returns within typical operating band"};
        case DiagnosticCode::DCODE_SENSOR_FLOAT_INSTABILITY:
            return {code, DiagnosticCategory::DCAT_SENSOR_HEALTH,
                    DiagnosticClassification::CLASS_SUSPECTED_EQUIPMENT_PROBLEM,
                    "FLOAT_INSTABILITY",
                    "Water surface turbulence, tangled float cable, or mechanical contact wear",
                    "Inspect float switch cable movement and mounting bracket",
                    "Verify stable discrete transitions during fill/drain"};
        case DiagnosticCode::DCODE_SENSOR_REED_NOISE_OR_OSCILL:
            return {code, DiagnosticCategory::DCAT_SENSOR_HEALTH,
                    DiagnosticClassification::CLASS_STATISTICAL_ANOMALY,
                    "REED_STEP_INSTABILITY",
                    "Corroded reed contacts, electrical interference, or unstable float collar",
                    "Inspect reed probe wiring and run authorized calibration review",
                    "Verify steady resistance readings between discrete steps"};
        case DiagnosticCode::DCODE_SENSOR_PRESSURE_TIMEOUTS:
            return {code, DiagnosticCategory::DCAT_SENSOR_HEALTH,
                    DiagnosticClassification::CLASS_SUSPECTED_EQUIPMENT_PROBLEM,
                    "PRESSURE_TIMEOUTS",
                    "Loose HX710B DOUT/SCK wiring, moisture ingress, or failing sensor module",
                    "Inspect pressure sensor wiring and enclosure sealing",
                    "Confirm timeout rate drops to zero"};
        case DiagnosticCode::DCODE_SENSOR_PRESSURE_DRIFT_OR_NOISE:
            return {code, DiagnosticCategory::DCAT_SENSOR_HEALTH,
                    DiagnosticClassification::CLASS_STATISTICAL_ANOMALY,
                    "PRESSURE_DRIFT_NOISE",
                    "Pneumatic tube leak, blocked air tube, calibration drift, or EMI",
                    "Inspect pneumatic pressure tube and perform authorized calibration (no auto-recal)",
                    "Verify reference empty/full calibration residuals"};
        case DiagnosticCode::DCODE_SENSOR_SUSPECTED_STUCK:
            return {code, DiagnosticCategory::DCAT_SENSOR_HEALTH,
                    DiagnosticClassification::CLASS_OBSERVED_ABNORMALITY,
                    "SUSPECTED_STUCK_SENSOR",
                    "Jammed float/collar, blocked pressure tube, or pump not delivering water",
                    "Inspect primary sensor physically and compare with secondary sensor or tank level",
                    "Confirm measurement responds to actual water movement"};
        case DiagnosticCode::DCODE_SENSOR_SECONDARY_DISAGREEMENT:
            return {code, DiagnosticCategory::DCAT_SENSOR_HEALTH,
                    DiagnosticClassification::CLASS_OBSERVED_ABNORMALITY,
                    "SENSOR_DISAGREEMENT",
                    "Calibration mismatch, installation offset, or one sensor degrading",
                    "Verify physical tank level and review both sensor calibrations",
                    "Confirm primary and secondary sensors agree within uncertainty"};
        case DiagnosticCode::DCODE_PREDICTION_ERROR_INCREASING:
            return {code, DiagnosticCategory::DCAT_PREDICTION_QUALITY,
                    DiagnosticClassification::CLASS_STATISTICAL_ANOMALY,
                    "PREDICTION_DRIFT",
                    "Changed usage pattern, altered pump/supply conditions, or unrecorded maintenance",
                    "Review recent consumption and pump trends; re-evaluate model after stable runs",
                    "Confirm prediction MAE stabilizes within normal bounds"};
        case DiagnosticCode::DCODE_CONTROLLER_INSTABILITY:
            return {code, DiagnosticCategory::DCAT_CONTROLLER_RELIABILITY,
                    DiagnosticClassification::CLASS_OBSERVED_ABNORMALITY,
                    "CONTROLLER_INSTABILITY",
                    "Power brownouts, watchdog resets, memory pressure, or storage I/O errors",
                    "Inspect controller 5V power supply and review System Diagnostics page",
                    "Verify stable uptime without unexpected resets"};
        case DiagnosticCode::DCODE_MAINTENANCE_INTERVAL_DUE:
        default:
            return {code, DiagnosticCategory::DCAT_MAINTENANCE_DUE,
                    DiagnosticClassification::CLASS_MAINTENANCE_RECOMMENDATION,
                    "MAINTENANCE_DUE",
                    "Configured operating hours, start count, or calendar interval reached",
                    "Perform scheduled preventive inspection and log maintenance completion",
                    "Record completion and observe post-maintenance baseline verification"};
    }
}

// Section 34: Preventive maintenance schedule categories
enum class MaintenanceCategory : uint8_t {
    MAINT_PUMP_INSPECTION = 0,
    MAINT_PUMP_SERVICING,
    MAINT_PIPE_INSPECTION,
    MAINT_SENSOR_INSPECTION,
    MAINT_CALIBRATION_REVIEW,
    MAINT_TANK_CLEANING,
    MAINT_ELECTRICAL_INSPECTION,
    MAINT_CONTROLLER_INSPECTION,
    MAINT_COUNT
};

inline const char* maintenanceCategoryToStr(MaintenanceCategory c) {
    switch (c) {
        case MaintenanceCategory::MAINT_PUMP_INSPECTION:       return "PUMP_INSPECTION";
        case MaintenanceCategory::MAINT_PUMP_SERVICING:        return "PUMP_SERVICING";
        case MaintenanceCategory::MAINT_PIPE_INSPECTION:       return "PIPE_INSPECTION";
        case MaintenanceCategory::MAINT_SENSOR_INSPECTION:     return "SENSOR_INSPECTION";
        case MaintenanceCategory::MAINT_CALIBRATION_REVIEW:    return "CALIBRATION_REVIEW";
        case MaintenanceCategory::MAINT_TANK_CLEANING:         return "TANK_CLEANING";
        case MaintenanceCategory::MAINT_ELECTRICAL_INSPECTION: return "ELECTRICAL_INSPECTION";
        case MaintenanceCategory::MAINT_CONTROLLER_INSPECTION: return "CONTROLLER_INSPECTION";
        default:                                               return "UNKNOWN";
    }
}

// Section 4 & 26: Hardware-honest capability profile & extensible future electrical interfaces
struct DiagnosticCapabilityProfile {
    CapabilitySupportState pumpPerformanceMonitoring;
    CapabilitySupportState abnormalDepletionAnalysis;
    CapabilitySupportState excessiveCyclingDetection;
    CapabilitySupportState sensorDegradationDiagnostics;
    CapabilitySupportState secondarySensorCrossCheck;
    CapabilitySupportState timeOfDayPatternAnalysis;
    CapabilitySupportState predictionResidualAnalysis;
    // Explicitly NOT_SUPPORTED on current TankView V2 PCB (extensible future interfaces!)
    CapabilitySupportState motorCurrentMonitoring;
    CapabilitySupportState supplyVoltageMonitoring;
    CapabilitySupportState electricalPowerMonitoring;
    CapabilitySupportState flowMeterVerification;
    CapabilitySupportState motorTemperatureMonitoring;
    CapabilitySupportState vibrationMonitoring;
    CapabilitySupportState contactorAuxiliaryFeedback;
    CapabilitySupportState independentDryRunHardware;
    CapabilitySupportState sourceWaterSensing;
};

// Optional future hardware extension interface (zero fake drivers, zero GPIO changes!)
class IElectricalDiagnosticExtension {
public:
    virtual ~IElectricalDiagnosticExtension() = default;
    virtual bool isMotorCurrentAvailable() const { return false; }
    virtual bool isSupplyVoltageAvailable() const { return false; }
    virtual bool isFlowMeterAvailable() const { return false; }
    virtual bool isMotorTemperatureAvailable() const { return false; }
    virtual bool isVibrationAvailable() const { return false; }
    virtual bool isContactorFeedbackAvailable() const { return false; }
    virtual bool isSourceWaterSensorAvailable() const { return false; }
};

// Section 30: Compact versioned diagnostic finding record
struct DiagnosticFinding {
    bool                 inUse;
    uint32_t             findingId;
    DiagnosticCode       code;
    DiagnosticCategory   category;
    DiagnosticSeverity   severity;
    DiagnosticConfidence confidence;
    FindingStatus        status;
    uint32_t             firstObservedSec;
    uint32_t             lastObservedSec;
    uint16_t             observationCount;
    uint16_t             consecutiveHits;
    float                baselineValue;
    float                currentValue;
    float                deviationPct;
    uint32_t             configRevision;
    uint32_t             modelRevision;
    uint16_t             evidenceFlags;  // Bitmask of correlated supporting signals
    bool                 safetyEvaluationRequested;
};

// Section 34: Configurable preventive maintenance schedule
struct MaintenanceScheduleItem {
    MaintenanceCategory category;
    bool                enabled;
    uint32_t            intervalRuntimeHours;  // 0 = disabled
    uint32_t            intervalStartCount;    // 0 = disabled
    uint16_t            intervalCalendarDays;  // 0 = disabled (only active when wall-clock synced)
    uint32_t            lastCompletedHours;
    uint32_t            lastCompletedStarts;
    uint64_t            lastCompletedEpochSec;
    bool                due;
    bool                overdue;
    uint32_t            dueReasonFlags;
};

// Section 35: Compact persisted maintenance record
struct MaintenanceRecord {
    bool                inUse;
    uint32_t            recordId;
    MaintenanceCategory category;
    uint64_t            completedEpochSec;  // 0 if wall-clock unsynced
    uint32_t            completedUptimeSec;
    uint32_t            operatingHoursAtService;
    uint32_t            startCountAtService;
    uint32_t            relatedFindingId;
    uint32_t            configRevision;
    char                technicianId[20];
    char                notes[48];
    bool                verificationPending;
    uint8_t             postMaintEligibleSessions;
    bool                improvementVerified;
};

// Section 52: Transport-independent diagnostic notification event (Firebase/push ready)
enum class DiagnosticNotificationType : uint8_t {
    DNOTIF_NEW_ABNORMALITY = 0,
    DNOTIF_DETERIORATION,
    DNOTIF_MAINTENANCE_DUE,
    DNOTIF_MAINTENANCE_OVERDUE,
    DNOTIF_RECURRENCE,
    DNOTIF_IMPROVEMENT
};

struct DiagnosticNotificationEvent {
    bool                       inUse;
    uint32_t                   eventId;
    DiagnosticNotificationType type;
    DiagnosticSeverity         severity;
    DiagnosticCode             code;
    uint32_t                   findingId;
    uint32_t                   timestampSec;
};

// Section 7 & 8: Compact eligible observation inputs extracted from existing services
struct PumpSessionFeatureInput {
    bool                  simulated;
    bool                  interrupted;
    bool                  incomplete;
    bool                  calibrationInProgress;
    bool                  sensorSwitching;
    bool                  manualAbnormal;
    bool                  measurementValid;
    bool                  calibrated;
    bool                  physicallyVerified;  // Commanded ON != verified physical motor run!
    bool                  hitRuntimeLimit;
    sensors::SensorType   sensorType;
    sensors::FloatControlMode floatMode;
    tank::TankGeometryType tankGeometry;
    uint8_t               operatingMode;
    uint32_t              configRevision;
    uint32_t              calibrationRevision;
    float                 startThresholdPct;
    float                 stopThresholdPct;
    bool                  hasLevels;
    float                 startLevelPct;
    float                 endLevelPct;
    bool                  hasVolume;
    float                 volumeAddedLiters;
    uint32_t              durationSec;
    float                 uncertaintyPct;
    uint32_t              uptimeSec;
};

struct DepletionFeatureInput {
    bool                  simulated;
    bool                  measurementValid;
    bool                  calibrated;
    bool                  pumpCommandedOn;
    sensors::SensorType   sensorType;
    uint32_t              configRevision;
    uint32_t              calibrationRevision;
    float                 netDepletionLph;    // Observed pump-off volume/level reduction rate
    float                 levelDropPctPerHr;
    uint32_t              observationSec;
    bool                  wallClockSynced;
    uint8_t               hourOfDay;          // 0..23 when synced
    uint8_t               dayOfWeek;          // 0..6 when synced
    uint32_t              uptimeSec;
};

struct SensorDiagnosticInput {
    bool                  simulated;
    sensors::SensorType   primarySensor;
    sensors::SensorType   secondarySensor;
    bool                  primaryValid;
    bool                  secondaryValid;
    bool                  calibrated;
    bool                  pumpCommandedOn;
    uint32_t              pumpRunSec;
    float                 primaryLevelPct;
    float                 secondaryLevelPct;
    float                 primaryUncertaintyPct;
    float                 secondaryUncertaintyPct;
    float                 noiseStdDev;
    float                 zeroOffsetDriftPct;
    uint32_t              timeoutCountDelta;
    uint32_t              floatTransitionsDelta;
    uint32_t              reedStepOscillationsDelta;
    bool                  measurementUnchangedDuringFill;
    uint32_t              uptimeSec;
};

struct ControllerReliabilityInput {
    uint32_t unexpectedResetCount;
    uint32_t watchdogResetCount;
    uint32_t allocationFailureCount;
    uint32_t resourceRestrictionCount;
    uint32_t storageErrorCount;
    uint32_t sensorInitFailureCount;
    uint32_t commErrorCount;
    uint32_t missedControlDeadlines;
    uint32_t uptimeSec;
};

// Section 37 & 40: Compact overall diagnostic & SabiDude summary snapshot
struct DiagnosticStatusSnapshot {
    HealthIndicator         overallHealth;
    HealthIndicator         pumpHealth;
    HealthIndicator         sensorHealth;
    HealthIndicator         waterSystemHealth;
    HealthIndicator         controllerHealth;
    HealthIndicator         maintenanceHealth;
    BaselineReadinessState  pumpBaselineReadiness;
    BaselineReadinessState  depletionBaselineReadiness;
    TrendDirection          fillDurationTrend;
    TrendDirection          fillRateTrend;
    TrendDirection          depletionTrend;
    TrendDirection          cyclingTrend;
    DiagnosticConfidence    overallConfidence;
    uint8_t                 activeFindingCount;
    uint8_t                 dueScheduleCount;
    uint8_t                 overdueScheduleCount;
    uint32_t                eligibleSessionsCount;
    uint32_t                excludedSessionsCount;
    float                   baselineFillDurationSec;
    float                   recentFillDurationSec;
    float                   fillDurationDeviationPct;
    float                   baselineNetFillRateLpm;
    float                   recentNetFillRateLpm;
    float                   netFillRateDeviationPct;
    float                   baselineDepletionLph;
    float                   recentDepletionLph;
    float                   predictionMaeSec;
    bool                    resourceDeferred;
    bool                    postMaintenanceVerifying;
    char                    glcdShortStatus[24];
};

}  // namespace maintenance
}  // namespace tankview

#endif  // TANKVIEW_DIAGNOSTIC_TYPES_H
