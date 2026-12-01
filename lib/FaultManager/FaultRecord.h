#ifndef TANKVIEW_FAULT_RECORD_H
#define TANKVIEW_FAULT_RECORD_H

#include <stdint.h>

#include "FaultCode.h"
#include "FaultTypes.h"
#include "HalTypes.h"

namespace tankview {
namespace fault {

// Standardized bounded fault record containing all 18 Phase 5 Section 5 fields
// plus explicit physical vs. simulated provenance tagging.
struct FaultRecord {
    uint32_t            faultId;
    FaultCode           code;
    FaultCategory       category;
    FaultSeverity       severity;
    FaultConfidence     confidence;
    FaultSource         source;
    const char*         description;

    hal::TimeMs         firstOccurrenceMs;
    hal::TimeMs         lastOccurrenceMs;
    uint32_t            occurrenceCount;

    bool                active;
    bool                acknowledged;
    bool                latched;
    bool                recoveryEligible;

    float               evidenceValue;
    float               evidenceAux;
    const char*         evidenceText;
    const char*         recommendedAction;

    uint32_t            configRevision;
    uint32_t            relatedSessionId;
    bool                simulatedFault;  // Clearly separates simulated from physical faults
};

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_FAULT_RECORD_H
