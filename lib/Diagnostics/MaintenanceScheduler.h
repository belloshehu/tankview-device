#ifndef TANKVIEW_MAINTENANCE_SCHEDULER_H
#define TANKVIEW_MAINTENANCE_SCHEDULER_H

#include <stddef.h>
#include <stdint.h>

#include "DiagnosticTypes.h"

namespace tankview {
namespace storage {
class IKeyValueStore;
}
namespace maintenance {

// Section 34-36: Configurable preventive maintenance scheduling, bounded persisted records,
// and evidence-based post-maintenance verification (NEVER auto-clears SafetyManager lockouts!).
class MaintenanceScheduler {
public:
    MaintenanceScheduler();

    void init(storage::IKeyValueStore* kvStore = nullptr);
    void configureSchedule(MaintenanceCategory category, bool enabled,
                           uint32_t intervalRuntimeHours, uint32_t intervalStartCount,
                           uint16_t intervalCalendarDays);

    // Evaluates due/overdue schedules against accumulated hours, starts, calendar (if synced),
    // and persistent diagnostic findings. Returns number of newly due schedules.
    uint8_t evaluate(uint32_t totalRuntimeHours, uint32_t totalStartCount, bool wallClockSynced,
                     uint64_t nowEpochSec, uint8_t persistentPumpFindings,
                     uint8_t persistentSensorFindings);

    // Log maintenance completion (preserves prior history, starts post-maintenance verification!).
    bool recordMaintenance(MaintenanceCategory category, uint32_t operatingHours,
                           uint32_t startCount, uint32_t uptimeSec, bool wallClockSynced,
                           uint64_t epochSec, uint32_t relatedFindingId, uint32_t configRevision,
                           const char* technicianId, const char* notes, uint32_t& outRecordId);

    // Called after each eligible session post-maintenance to verify real improvement
    bool evaluatePostMaintenanceProgress(bool abnormalityStillPresent);

    bool persistSummary(storage::IKeyValueStore* kvStore) const;
    bool loadSummary(storage::IKeyValueStore* kvStore);

    const MaintenanceScheduleItem* getSchedule(MaintenanceCategory cat) const;
    size_t getRecordCount() const { return recordCount_; }
    const MaintenanceRecord* getRecordAt(size_t idx) const;
    uint8_t getDueCount() const;
    uint8_t getOverdueCount() const;
    bool isPostMaintenanceVerificationPending() const;

private:
    MaintenanceScheduleItem schedules_[static_cast<size_t>(MaintenanceCategory::MAINT_COUNT)];
    MaintenanceRecord       records_[app_config::DIAG_MAX_MAINT_RECORDS];
    size_t                  recordHead_;
    size_t                  recordCount_;
    uint32_t                nextRecordId_;
};

}  // namespace maintenance
}  // namespace tankview

#endif  // TANKVIEW_MAINTENANCE_SCHEDULER_H
