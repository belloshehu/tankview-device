#include "DomesticFaultTranslator.h"

#include <string.h>

namespace tankview {
namespace fault {

DomesticFaultTranslation DomesticFaultTranslator::translateFault(FaultCode code) {
    switch (code) {
        // Benign / non-user-facing operational states (never treated as domestic faults)
        case FaultCode::NONE:
        case FaultCode::PREDICTIVE_MODE_DISABLED:
        case FaultCode::PREDICTIVE_PROPOSAL_REJECTED:
        case FaultCode::DRY_RUN_PROTECTION_UNAVAILABLE:
        case FaultCode::DISPLAY_COMM_ERROR:
            return {false, false, "Normal", "System is operating normally.", "No action needed."};

        // Sensor connection / reading faults
        case FaultCode::SENSOR_UNAVAILABLE:
        case FaultCode::SENSOR_COMM_FAILURE:
        case FaultCode::SENSOR_INIT_FAILED:
        case FaultCode::ALL_SENSORS_UNAVAILABLE:
            return {true, true, "Sensor disconnected",
                    "Water level sensor could not be read.",
                    "Check the sensor cable and connector."};

        case FaultCode::SENSOR_CALIBRATION_INVALID:
        case FaultCode::SENSOR_CONFIG_FAILED:
            return {true, false, "Calibration needed",
                    "The water sensor needs calibration before automatic pumping.",
                    "Open Settings > Advanced > Calibration."};

        case FaultCode::SENSOR_STALE:
        case FaultCode::SENSOR_ADC_SATURATION:
        case FaultCode::SENSOR_NOISE_EXCESSIVE:
        case FaultCode::SENSOR_DISAGREEMENT:
        case FaultCode::SENSOR_UNEXPECTED_TRANSITION:
        case FaultCode::REED_INVALID_RESISTANCE:
        case FaultCode::REED_STEP_OSCILLATION:
        case FaultCode::REED_UNRECOGNIZED_RANGE:
            return {true, false, "Unsteady sensor",
                    "Water level reading is unstable.",
                    "Check sensor wiring and float/reed alignment."};

        case FaultCode::FLOAT_INSTABILITY:
        case FaultCode::FLOAT_EXCESSIVE_SWITCHING:
            return {true, true, "Float switch error",
                    "The float switch is switching too rapidly.",
                    "Inspect the float switch for tangling or loose wiring."};

        case FaultCode::PRESSURE_OUT_OF_RANGE:
        case FaultCode::PRESSURE_IMPLAUSIBLE_CHANGE:
        case FaultCode::PRESSURE_PNEUMATIC_LEAK_SUSPECTED:
        case FaultCode::PRESSURE_DRIFT_SUSPECTED:
            return {true, false, "Pressure sensor issue",
                    "Pressure sensor reading is outside expected range.",
                    "Check the air tube for leaks or recalibrate."};

        // Hydraulic / filling / overflow / dry-run protections
        case FaultCode::FILLING_PROGRESS_INSUFFICIENT:
        case FaultCode::WATER_LEVEL_NOT_INCREASING:
        case FaultCode::UNEXPECTED_LEVEL_DECREASE:
            return {true, true, "Tank not filling",
                    "Pump ran but the water level did not rise.",
                    "Check water supply, valves, and pump intake, then reset protection."};

        case FaultCode::MAX_RUNTIME_EXCEEDED:
        case FaultCode::FILLING_DURATION_EXCEEDED:
        case FaultCode::FLOAT_RUNTIME_EXCEEDED:
            return {true, true, "Pump ran too long",
                    "Pump stopped automatically after reaching its maximum run time.",
                    "Check water supply and tank float, then reset protection."};

        case FaultCode::OVERFLOW_RISK_HIGH_LEVEL:
            return {true, true, "Overflow protection",
                    "Tank reached a very high level and pumping was stopped.",
                    "Wait for water level to drop and inspect the sensor."};

        case FaultCode::DRY_RUN_ALARM:
            return {true, true, "No water supply",
                    "Pump stopped to prevent running dry.",
                    "Confirm source water is available before resetting protection."};

        case FaultCode::RAPID_CYCLING_LIMIT:
            return {true, true, "Too many starts",
                    "Pump paused to protect the motor from rapid restarting.",
                    "Wait for cooldown and check for plumbing leaks."};

        // Pump / electrical feedback faults
        case FaultCode::PUMP_FEEDBACK_NOT_OPERATING:
        case FaultCode::PUMP_FEEDBACK_STILL_OPERATING:
        case FaultCode::RELAY_CONTACT_FAILURE:
            return {true, true, "Pump relay fault",
                    "Pump state did not match the relay command.",
                    "Turn off breaker and have a technician inspect the relay."};

        case FaultCode::ELECTRICAL_OVERLOAD:
        case FaultCode::ELECTRICAL_UNDERLOAD:
        case FaultCode::SUPPLY_VOLTAGE_ABNORMAL:
            return {true, true, "Power issue",
                    "Abnormal electrical load or voltage detected.",
                    "Check power supply and pump motor before restarting."};

        // Configuration / setup / storage
        case FaultCode::INSTALLATION_UNVERIFIED:
            return {true, false, "Setup incomplete",
                    "Confirm sensor setup before enabling automatic pumping.",
                    "Run Setup Wizard or verify installation in Settings."};

        case FaultCode::CONFIG_INVALID:
        case FaultCode::CONFIG_CORRUPTED:
        case FaultCode::STORAGE_FAILURE:
            return {true, true, "Settings issue",
                    "Saved controller settings could not be verified.",
                    "Review Settings and save your tank configuration."};

        // System / safety / emergency stop
        case FaultCode::EMERGENCY_STOP_ACTIVE:
            return {true, true, "Emergency stop",
                    "Pump was stopped by emergency safety control.",
                    "Confirm tank and pump are safe, then reset protection."};

        case FaultCode::SAFETY_PRODUCTION_PROHIBITED:
            return {true, true, "Safety interlock",
                    "Pump activation is currently blocked by a safety check.",
                    "Check active warnings and verify sensor installation."};

        case FaultCode::UNEXPECTED_RESET:
        case FaultCode::WATCHDOG_RESET:
            return {true, false, "Controller restarted",
                    "TankView restarted after a power or system interruption.",
                    "Pump stayed safely off. Normal operation resumes automatically."};

        case FaultCode::LOW_HEAP_WARNING:
        case FaultCode::LOW_HEAP_CRITICAL:
        case FaultCode::LOOP_DEADLINE_EXCEEDED:
        case FaultCode::EVENT_QUEUE_OVERFLOW:
            return {true, false, "System busy",
                    "Controller experienced high internal load.",
                    "Automatic protection remains active. Restart if this persists."};

        default:
            return {true, false, "Check system",
                    "Controller reported an attention condition.",
                    "Open Settings > Advanced > Diagnostics for details."};
    }
}

DomesticHealthSummary DomesticFaultTranslator::summarize(const FaultManager* faultManager,
                                                         bool pumpLockedOut,
                                                         bool safetyShutdownActive,
                                                         bool installationVerified,
                                                         bool primarySensorHealthy) {
    DomesticHealthSummary out{};
    out.category                 = DomesticHealthCategory::DOMESTIC_NORMAL;
    out.categoryCode             = domesticHealthCategoryToCode(out.category);
    out.categoryLabel            = domesticHealthCategoryToLabel(out.category);
    out.headline                 = "System normal";
    out.recommendedAction        = "Everything is working normally.";
    out.pumpStoppedForProtection = pumpLockedOut || safetyShutdownActive;
    out.resetRequired            = pumpLockedOut;

    bool hasAttention        = false;
    const size_t activeCount = (faultManager != nullptr) ? faultManager->getActiveCount() : 0U;

    // Pass 1: Protection-stopping / lockout faults first (highest priority)
    // Pass 2: Non-stopping attention warnings
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t i = 0U; i < activeCount; ++i) {
            const FaultRecord* f = faultManager->getActiveFault(i);
            if (f == nullptr || !f->active) {
                continue;
            }
            const DomesticFaultTranslation tr = translateFault(f->code);
            if (!tr.userFacing) {
                continue;
            }
            const bool isStop =
                tr.isProtectionStop || f->latched || (f->severity == FaultSeverity::CRITICAL);
            if ((pass == 0 && !isStop) || (pass == 1 && isStop)) {
                continue;
            }
            if (isStop) {
                out.pumpStoppedForProtection = true;
                if (f->latched) {
                    out.resetRequired = true;
                }
            } else {
                hasAttention = true;
            }

            // Deduplicate identical titles in the concise domestic list
            bool dup = false;
            for (size_t k = 0U; k < out.warningCount; ++k) {
                if (out.warnings[k].code == f->code ||
                    strcmp(out.warnings[k].title, tr.title) == 0) {
                    dup = true;
                    break;
                }
            }
            if (!dup && out.warningCount < DomesticHealthSummary::kMaxWarnings) {
                DomesticWarningItem& item = out.warnings[out.warningCount++];
                item.code                 = f->code;
                item.isProtectionStop     = isStop;
                item.resetRequired        = f->latched;
                item.title                = tr.title;
                item.message              = tr.message;
                item.action               = tr.action;
            }
        }
    }

    if (!primarySensorHealthy && out.warningCount < DomesticHealthSummary::kMaxWarnings) {
        hasAttention = true;
        bool hasSens = false;
        for (size_t k = 0U; k < out.warningCount; ++k) {
            if (out.warnings[k].code == FaultCode::SENSOR_UNAVAILABLE ||
                out.warnings[k].code == FaultCode::ALL_SENSORS_UNAVAILABLE) {
                hasSens = true;
                break;
            }
        }
        if (!hasSens) {
            DomesticWarningItem& item = out.warnings[out.warningCount++];
            item.code                 = FaultCode::SENSOR_UNAVAILABLE;
            item.isProtectionStop     = false;
            item.resetRequired        = false;
            item.title                = "Check water sensor";
            item.message              = "Water level reading is currently unavailable.";
            item.action               = "Check the sensor cable or select your sensor in Settings.";
        }
    }

    if (!installationVerified && !out.pumpStoppedForProtection &&
        out.warningCount < DomesticHealthSummary::kMaxWarnings) {
        hasAttention = true;
        bool hasInstall = false;
        for (size_t k = 0U; k < out.warningCount; ++k) {
            if (out.warnings[k].code == FaultCode::INSTALLATION_UNVERIFIED) {
                hasInstall = true;
                break;
            }
        }
        if (!hasInstall) {
            DomesticWarningItem& item = out.warnings[out.warningCount++];
            item.code                 = FaultCode::INSTALLATION_UNVERIFIED;
            item.isProtectionStop     = false;
            item.resetRequired        = false;
            item.title                = "Finish initial setup";
            item.message              = "Confirm sensor setup to enable automatic pumping.";
            item.action               = "Open Setup Wizard or Settings to complete setup.";
        }
    }

    if (out.pumpStoppedForProtection) {
        out.category      = DomesticHealthCategory::DOMESTIC_PUMP_STOPPED_PROTECTION;
        out.categoryCode  = domesticHealthCategoryToCode(out.category);
        out.categoryLabel = domesticHealthCategoryToLabel(out.category);
        out.headline      = (out.warningCount > 0U) ? out.warnings[0].title
                                                    : "Pump stopped for protection";
        out.recommendedAction =
            (out.warningCount > 0U)
                ? out.warnings[0].action
                : "Inspect tank and pump, then reset protection in Control.";
    } else if (hasAttention || out.warningCount > 0U) {
        out.category      = DomesticHealthCategory::DOMESTIC_ATTENTION_REQUIRED;
        out.categoryCode  = domesticHealthCategoryToCode(out.category);
        out.categoryLabel = domesticHealthCategoryToLabel(out.category);
        out.headline      = (out.warningCount > 0U) ? out.warnings[0].title : "Attention required";
        out.recommendedAction =
            (out.warningCount > 0U) ? out.warnings[0].action : "Review warnings in Settings.";
    }

    return out;
}

}  // namespace fault
}  // namespace tankview
