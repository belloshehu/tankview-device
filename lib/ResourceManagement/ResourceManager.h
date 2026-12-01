#ifndef TANKVIEW_RESOURCE_MANAGER_H
#define TANKVIEW_RESOURCE_MANAGER_H

#include <stdint.h>

#include "HalInterfaces.h"
#include "ISystemHealthProvider.h"
#include "ResourceTypes.h"

namespace tankview {
namespace resources {

// Lightweight zero-heap ResourceManager for 4 MiB Flash / 0 B PSRAM ESP32 (Phase 14 Sec 10-12).
// - Runs inside existing Core 0 periodic loop (zero extra FreeRTOS task stack!).
// - Evaluates internal 8-bit heap, min heap, largest contiguous block, fragmentation,
//   task stack headroom, queue saturation, and missed deadlines with hysteresis.
// - Progressively restricts noncritical workloads (WS admission, export, background training,
//   history page limit, telemetry interval) while preserving critical control and safety.
// - NEVER directly controls the pump relay; critical exhaustion notifies SafetyManager.
class ResourceManager {
public:
    ResourceManager(const syshealth::ISystemHealthProvider& provider, const hal::IClock& clock);

    void init(const ResourcePressureThresholds& thresholds =
                  ResourcePressureThresholds::createDefault());

    // Bounded periodic evaluation (respects sampleIntervalMs unless force == true)
    void tick(uint32_t minTaskStackFreeBytes, uint32_t missedControlDeadlines, bool force = false);

    // Event hooks from subsystems
    void recordAllocationFailure();
    void recordQueueSaturation();
    void recordRestrictionApplied();

    void setActiveProfile(OperatingProfile profile);
    void setSystemReadiness(SystemReadinessState readiness);

    // Admission control for noncritical workloads (never blocks critical control!)
    bool allowNewWebSocketClient() const;
    bool allowHistoricalExport() const;
    bool allowBackgroundTraining() const;
    uint8_t getEffectiveHistoryPageLimit(uint8_t requestedLimit) const;
    uint8_t getTelemetryIntervalMultiplier() const;

    ResourcePressureState getPressureState() const { return pressure_; }
    bool requiresCriticalSafetyAction() const {
        return pressure_ == ResourcePressureState::PRESSURE_CRITICAL;
    }
    ResourceTelemetrySnapshot getSnapshot() const;

private:
    ResourcePressureState evaluateRawPressure(uint32_t freeHeap, uint32_t largestBlock,
                                              uint32_t missedDeadlines) const;

    const syshealth::ISystemHealthProvider& provider_;
    const hal::IClock&                      clock_;
    ResourcePressureThresholds              thresholds_;

    ResourcePressureState pressure_;
    OperatingProfile      profile_;
    SystemReadinessState  readiness_;

    hal::TimeMs lastSampleMs_;
    uint8_t     healthyRecoveryStreak_;

    uint32_t lastFreeHeap_;
    uint32_t lastMinHeap_;
    uint32_t lastLargestBlock_;
    uint8_t  lastFragPct_;
    uint32_t lastMinStackFree_;
    uint32_t lastMissedDeadlines_;
    uint32_t allocFailures_;
    uint32_t queueSaturations_;
    uint32_t restrictionEvents_;
};

}  // namespace resources
}  // namespace tankview

#endif  // TANKVIEW_RESOURCE_MANAGER_H
