#ifndef TANKVIEW_FAULT_RESPONSE_POLICY_H
#define TANKVIEW_FAULT_RESPONSE_POLICY_H

#include <stddef.h>
#include <stdint.h>

#include "FaultCode.h"
#include "FaultTypes.h"

namespace tankview {
namespace fault {

// Configurable fault response policy table.
// Non-negotiable invariant (Section 17): Critical / mandatory safety responses
// CANNOT be weakened or disabled by user or configuration overrides.
class FaultResponsePolicyTable {
public:
    static constexpr size_t kMaxOverrides = 16U;

    FaultResponsePolicyTable() : overrideCount_(0U) {}

    FaultResponseMask getResponse(FaultCode code) const {
        const FaultCodeMetadata& meta = getFaultMetadata(code);
        for (size_t i = 0U; i < overrideCount_; ++i) {
            if (overrides_[i].code == code) {
                return overrides_[i].mask;
            }
        }
        return meta.defaultResponse;
    }

    // Attempts to apply a custom response policy.
    // Returns false and rejects if the override would remove any mandatory protection bit.
    bool setOverride(FaultCode code, FaultResponseMask requestedMask) {
        const FaultCodeMetadata& meta = getFaultMetadata(code);
        if (meta.mandatoryNonDisableable) {
            // Mandatory protections may be strengthened (OR-ed), NEVER weakened.
            if ((requestedMask & meta.defaultResponse) != meta.defaultResponse) {
                return false;
            }
        }
        for (size_t i = 0U; i < overrideCount_; ++i) {
            if (overrides_[i].code == code) {
                overrides_[i].mask = requestedMask;
                return true;
            }
        }
        if (overrideCount_ >= kMaxOverrides) {
            return false;
        }
        overrides_[overrideCount_++] = {code, requestedMask};
        return true;
    }

    void resetDefaults() { overrideCount_ = 0U; }

private:
    struct PolicyOverride {
        FaultCode         code;
        FaultResponseMask mask;
    };

    PolicyOverride overrides_[kMaxOverrides];
    size_t         overrideCount_;
};

}  // namespace fault
}  // namespace tankview

#endif  // TANKVIEW_FAULT_RESPONSE_POLICY_H
