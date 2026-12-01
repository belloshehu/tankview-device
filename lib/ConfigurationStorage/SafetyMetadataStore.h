#ifndef TANKVIEW_SAFETY_METADATA_STORE_H
#define TANKVIEW_SAFETY_METADATA_STORE_H

#include <stdint.h>

#include "FaultCode.h"
#include "FaultTypes.h"
#include "IKeyValueStore.h"
#include "PumpTypes.h"
#include "SensorTypes.h"
#include "StorageResult.h"
#include "TimeTypes.h"

namespace tankview {
namespace storage {

constexpr size_t kMaxPersistedLockoutFaults = 4U;

// Durable active-session start marker written to NVS BEFORE authorized physical activation
// and cleared ONLY AFTER idempotent session finalization (Phase 6 Section 11).
struct ActiveSessionMarker {
    bool                 active;
    uint32_t             sessionId;
    uint32_t             bootId;
    hal::TimeMs          startMonotonicMs;
    uint64_t             startWallEpochSec;
    timesvc::TimeValidity timeValidity;
    uint32_t             configRevision;
    uint32_t             calibrationRevision;
    sensors::SensorType  primarySensor;
    pump::PumpMode       operatingMode;
    bool                 hasStartLevelPct;
    float                startLevelPct;
    bool                 hasStartFloatActive;
    bool                 startFloatActive;
    bool                 simulated;
};

// Persistent safety-critical metadata surviving restarts (Phase 6 Section 16).
// A restart or factory reset MUST NOT clear an unresolved persistent critical lockout.
struct PersistentSafetyMetadata {
    bool                       lockoutActive;
    uint8_t                    latchedFaultCount;
    fault::FaultCode           latchedFaultCodes[kMaxPersistedLockoutFaults];
    fault::FaultRecoveryAction requiredRecovery;
    uint32_t                   unexpectedResetCount;
    pump::PumpStopReason       lastShutdownReason;
    uint32_t                   configRevision;
    uint32_t                   lastFinalizedSessionId;  // Idempotent session deduplication
    ActiveSessionMarker        activeSession;

    static PersistentSafetyMetadata createClean() {
        PersistentSafetyMetadata m{};
        m.requiredRecovery   = fault::FaultRecoveryAction::NONE;
        m.lastShutdownReason = pump::PumpStopReason::NONE;
        m.configRevision     = 1U;
        return m;
    }
};

class SafetyMetadataStore {
public:
    static constexpr const char* kKvNamespace = "tv_saf";
    static constexpr const char* kKeyMeta     = "saf_meta_v1";

    explicit SafetyMetadataStore(IKeyValueStore& kv);

    StorageResult load(PersistentSafetyMetadata& outMeta);
    StorageResult save(const PersistentSafetyMetadata& meta);

    // Durable session-marker helpers
    StorageResult writeSessionStartMarker(const ActiveSessionMarker& marker);
    StorageResult clearSessionMarkerAfterFinalize(uint32_t finalizedSessionId);

private:
    IKeyValueStore& kv_;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_SAFETY_METADATA_STORE_H
