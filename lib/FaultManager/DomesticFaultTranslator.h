#ifndef TANKVIEW_DOMESTIC_FAULT_TRANSLATOR_H
#define TANKVIEW_DOMESTIC_FAULT_TRANSLATOR_H

#include <stddef.h>
#include <stdint.h>

#include "FaultCode.h"
#include "FaultManager.h"
#include "FaultRecord.h"

namespace tankview {
namespace fault {

// Phase 18.1 Section 9: Three simple domestic system health categories.
enum class DomesticHealthCategory : uint8_t {
    DOMESTIC_NORMAL = 0,
    DOMESTIC_ATTENTION_REQUIRED,
    DOMESTIC_PUMP_STOPPED_PROTECTION
};

inline const char* domesticHealthCategoryToCode(DomesticHealthCategory c) {
    switch (c) {
        case DomesticHealthCategory::DOMESTIC_ATTENTION_REQUIRED:
            return "ATTENTION_REQUIRED";
        case DomesticHealthCategory::DOMESTIC_PUMP_STOPPED_PROTECTION:
            return "PUMP_STOPPED_PROTECTION";
        case DomesticHealthCategory::DOMESTIC_NORMAL:
        default:
            return "NORMAL";
    }
}

inline const char* domesticHealthCategoryToLabel(DomesticHealthCategory c) {
    switch (c) {
        case DomesticHealthCategory::DOMESTIC_ATTENTION_REQUIRED:
            return "Attention required";
        case DomesticHealthCategory::DOMESTIC_PUMP_STOPPED_PROTECTION:
            return "Pump stopped for protection";
        case DomesticHealthCategory::DOMESTIC_NORMAL:
        default:
            return "System operating normally";
    }
}

struct DomesticFaultTranslation {
    bool        userFacing;        // False for benign internal states (e.g. prediction learning)
    bool        isProtectionStop;  // True when safety protection stopped/locked out the pump
    const char* title;             // Short headline (also fits GLCD <= 20 chars)
    const char* message;           // Plain-English explanation for domestic users
    const char* action;            // Concise recommended next step
};

struct DomesticWarningItem {
    FaultCode   code;
    bool        isProtectionStop;
    bool        resetRequired;
    const char* title;
    const char* message;
    const char* action;
};

struct DomesticHealthSummary {
    static constexpr size_t kMaxWarnings = 4U;

    DomesticHealthCategory category;
    const char*            categoryCode;
    const char*            categoryLabel;
    const char*            headline;
    const char*            recommendedAction;
    bool                   pumpStoppedForProtection;
    bool                   resetRequired;
    DomesticWarningItem    warnings[kMaxWarnings];
    size_t                 warningCount;
};

// Phase 18.1 user-facing fault translation layer.
// Preserves all internal SafetyManager / FaultManager codes and interlocks while presenting
// concise, understandable domestic messages without false-alarming on normal offline states.
class DomesticFaultTranslator {
public:
    static DomesticFaultTranslation translateFault(FaultCode code);

    static DomesticHealthSummary summarize(const FaultManager* faultManager, bool pumpLockedOut,
                                           bool safetyShutdownActive, bool installationVerified,
                                           bool primarySensorHealthy);
};

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_DOMESTIC_FAULT_TRANSLATOR_H
