#ifndef TANKVIEW_DRY_RUN_PROTECTION_INTERFACE_H
#define TANKVIEW_DRY_RUN_PROTECTION_INTERFACE_H

#include <stdint.h>

namespace tankview {
namespace diagnostics {

// Supported future dry-run hardware evidence sources (Phase 5 Section 14).
enum class DryRunEvidenceSource : uint8_t {
    NONE = 0,
    SOURCE_WATER_LEVEL_SENSOR,
    FLOW_SENSOR,
    PUMP_CURRENT_SENSOR,
    MOTOR_PROTECTION_RELAY,
    PRESSURE_FEEDBACK,
    DEDICATED_DRY_RUN_DEVICE
};

enum class DryRunStatus : uint8_t {
    UNAVAILABLE = 0,  // No dry-run verification hardware installed
    OK,               // Installed hardware confirms normal hydraulic/source condition
    SUSPECTED,        // Indirect evidence suggests possible dry run (not confirmed)
    CONFIRMED_ALARM   // Dedicated hardware reports active dry-run alarm
};

inline const char* dryRunStatusToStr(DryRunStatus s) {
    switch (s) {
        case DryRunStatus::UNAVAILABLE:
            return "UNAVAILABLE";
        case DryRunStatus::OK:
            return "OK";
        case DryRunStatus::SUSPECTED:
            return "SUSPECTED";
        case DryRunStatus::CONFIRMED_ALARM:
            return "ALARM";
        default:
            return "UNKNOWN";
    }
}

struct DryRunAssessment {
    bool                 hardwareAvailable;
    DryRunEvidenceSource primaryEvidence;
    DryRunStatus         status;
    bool                 simulated;
    const char*          detail;

    static DryRunAssessment makeUnavailable() {
        return {false, DryRunEvidenceSource::NONE, DryRunStatus::UNAVAILABLE, false,
                "no_dry_run_hw"};
    }
};

// Extensible dry-run protection interface.
// Never fabricates electrical or hydraulic measurements when hardware is absent.
class IDryRunEvidenceProvider {
public:
    virtual ~IDryRunEvidenceProvider() = default;
    virtual DryRunAssessment evaluate() const = 0;
    virtual bool isHardwareAvailable() const = 0;
};

// Production default for current TankView V2 hardware (no dry-run pins wired yet).
class UnavailableDryRunProvider : public IDryRunEvidenceProvider {
public:
    DryRunAssessment evaluate() const override { return DryRunAssessment::makeUnavailable(); }
    bool isHardwareAvailable() const override { return false; }
};

// Host/simulation provider for fault injection tests.
class MockDryRunProvider : public IDryRunEvidenceProvider {
public:
    MockDryRunProvider() : assessment_(DryRunAssessment::makeUnavailable()) {
        assessment_.simulated = true;
    }

    DryRunAssessment evaluate() const override { return assessment_; }
    bool isHardwareAvailable() const override { return assessment_.hardwareAvailable; }

    void setUnavailable() {
        assessment_           = DryRunAssessment::makeUnavailable();
        assessment_.simulated = true;
    }

    void setAssessment(bool hwAvailable, DryRunEvidenceSource src, DryRunStatus status,
                       const char* detail = "sim_dry_run") {
        assessment_.hardwareAvailable = hwAvailable;
        assessment_.primaryEvidence   = src;
        assessment_.status            = status;
        assessment_.simulated         = true;
        assessment_.detail            = detail;
    }

private:
    DryRunAssessment assessment_;
};

}  // namespace diagnostics
}  // namespace tankview

#endif  // TANKVIEW_DRY_RUN_PROTECTION_INTERFACE_H
