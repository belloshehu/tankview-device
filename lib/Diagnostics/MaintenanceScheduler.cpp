#include "feature_config.h"
#if ENABLE_EXTENDED_DIAGNOSTICS

#include "MaintenanceScheduler.h"

#include <stdio.h>
#include <string.h>

#include "IKeyValueStore.h"

namespace tankview {
namespace maintenance {

namespace {
static constexpr const char* kMaintNs  = "tv_maint";
static constexpr const char* kMaintKey = "sched_v1";

struct PersistedMaintHeader {
    uint32_t          magic;
    uint16_t          version;
    uint16_t          recordCount;
    uint32_t          nextRecordId;
    uint32_t          lastHours[static_cast<size_t>(MaintenanceCategory::MAINT_COUNT)];
    uint32_t          lastStarts[static_cast<size_t>(MaintenanceCategory::MAINT_COUNT)];
    bool              hasLatestRecord;
    MaintenanceRecord latestRecord;
};
static constexpr uint32_t kMaintMagic = 0x54564D31UL;  // "TVM1"
}  // namespace

MaintenanceScheduler::MaintenanceScheduler()
    : recordHead_(0U), recordCount_(0U), nextRecordId_(1UL) {
    memset(schedules_, 0, sizeof(schedules_));
    memset(records_, 0, sizeof(records_));

    // User-configurable baseline advisory schedules (zero universal manufacturer assumptions)
    configureSchedule(MaintenanceCategory::MAINT_PUMP_INSPECTION, true, 250UL, 500UL, 90U);
    configureSchedule(MaintenanceCategory::MAINT_PUMP_SERVICING, true, 1000UL, 2000UL, 365U);
    configureSchedule(MaintenanceCategory::MAINT_PIPE_INSPECTION, true, 0UL, 0UL, 180U);
    configureSchedule(MaintenanceCategory::MAINT_SENSOR_INSPECTION, true, 0UL, 400UL, 90U);
    configureSchedule(MaintenanceCategory::MAINT_CALIBRATION_REVIEW, true, 0UL, 0UL, 180U);
    configureSchedule(MaintenanceCategory::MAINT_TANK_CLEANING, true, 0UL, 0UL, 180U);
    configureSchedule(MaintenanceCategory::MAINT_ELECTRICAL_INSPECTION, true, 500UL, 0UL, 180U);
    configureSchedule(MaintenanceCategory::MAINT_CONTROLLER_INSPECTION, true, 0UL, 0UL, 365U);
}

void MaintenanceScheduler::init(storage::IKeyValueStore* kvStore) {
    if (kvStore) {
        loadSummary(kvStore);
    }
}

void MaintenanceScheduler::configureSchedule(MaintenanceCategory category, bool enabled,
                                             uint32_t intervalRuntimeHours,
                                             uint32_t intervalStartCount,
                                             uint16_t intervalCalendarDays) {
    const size_t idx = static_cast<size_t>(category);
    if (idx >= static_cast<size_t>(MaintenanceCategory::MAINT_COUNT)) {
        return;
    }
    schedules_[idx].category             = category;
    schedules_[idx].enabled              = enabled;
    schedules_[idx].intervalRuntimeHours = intervalRuntimeHours;
    schedules_[idx].intervalStartCount   = intervalStartCount;
    schedules_[idx].intervalCalendarDays = intervalCalendarDays;
}

uint8_t MaintenanceScheduler::evaluate(uint32_t totalRuntimeHours, uint32_t totalStartCount,
                                       bool wallClockSynced, uint64_t nowEpochSec,
                                       uint8_t persistentPumpFindings,
                                       uint8_t persistentSensorFindings) {
    uint8_t newlyDue = 0U;
    for (size_t i = 0U; i < static_cast<size_t>(MaintenanceCategory::MAINT_COUNT); ++i) {
        MaintenanceScheduleItem& s = schedules_[i];
        const bool wasDue          = s.due;
        s.due                      = false;
        s.overdue                  = false;
        s.dueReasonFlags           = 0UL;
        if (!s.enabled) {
            continue;
        }

        if (s.intervalRuntimeHours > 0UL &&
            totalRuntimeHours >= s.lastCompletedHours + s.intervalRuntimeHours) {
            s.due = true;
            s.dueReasonFlags |= 0x01UL;  // runtime hours reached
            if (totalRuntimeHours >= s.lastCompletedHours + (s.intervalRuntimeHours * 12UL / 10UL)) {
                s.overdue = true;
            }
        }
        if (s.intervalStartCount > 0UL &&
            totalStartCount >= s.lastCompletedStarts + s.intervalStartCount) {
            s.due = true;
            s.dueReasonFlags |= 0x02UL;  // start count reached
            if (totalStartCount >= s.lastCompletedStarts + (s.intervalStartCount * 12UL / 10UL)) {
                s.overdue = true;
            }
        }
        if (wallClockSynced && s.intervalCalendarDays > 0U && s.lastCompletedEpochSec > 0ULL &&
            nowEpochSec > s.lastCompletedEpochSec) {
            const uint64_t intervalSec = static_cast<uint64_t>(s.intervalCalendarDays) * 86400ULL;
            if ((nowEpochSec - s.lastCompletedEpochSec) >= intervalSec) {
                s.due = true;
                s.dueReasonFlags |= 0x04UL;  // calendar interval reached
                if ((nowEpochSec - s.lastCompletedEpochSec) >= (intervalSec + 14ULL * 86400ULL)) {
                    s.overdue = true;
                }
            }
        }
        if (s.category == MaintenanceCategory::MAINT_PUMP_INSPECTION &&
            persistentPumpFindings > 0U) {
            s.due = true;
            s.dueReasonFlags |= 0x08UL;  // diagnostic finding triggered
        }
        if (s.category == MaintenanceCategory::MAINT_SENSOR_INSPECTION &&
            persistentSensorFindings > 0U) {
            s.due = true;
            s.dueReasonFlags |= 0x08UL;
        }
        if (s.due && !wasDue) {
            ++newlyDue;
        }
    }
    return newlyDue;
}

bool MaintenanceScheduler::recordMaintenance(MaintenanceCategory category, uint32_t operatingHours,
                                             uint32_t startCount, uint32_t uptimeSec,
                                             bool wallClockSynced, uint64_t epochSec,
                                             uint32_t relatedFindingId, uint32_t configRevision,
                                             const char* technicianId, const char* notes,
                                             uint32_t& outRecordId) {
    const size_t idx = static_cast<size_t>(category);
    if (idx >= static_cast<size_t>(MaintenanceCategory::MAINT_COUNT)) {
        return false;
    }

    MaintenanceRecord& rec       = records_[recordHead_];
    memset(&rec, 0, sizeof(rec));
    rec.inUse                    = true;
    rec.recordId                 = nextRecordId_++;
    rec.category                 = category;
    rec.completedEpochSec        = wallClockSynced ? epochSec : 0ULL;
    rec.completedUptimeSec       = uptimeSec;
    rec.operatingHoursAtService  = operatingHours;
    rec.startCountAtService      = startCount;
    rec.relatedFindingId         = relatedFindingId;
    rec.configRevision           = configRevision;
    snprintf(rec.technicianId, sizeof(rec.technicianId), "%s",
             (technicianId && technicianId[0] != '\0') ? technicianId : "operator");
    snprintf(rec.notes, sizeof(rec.notes), "%s", (notes != nullptr) ? notes : "");
    // Post-maintenance verification MUST observe >= 3 subsequent compatible sessions!
    rec.verificationPending      = true;
    rec.postMaintEligibleSessions = 0U;
    rec.improvementVerified      = false;

    outRecordId = rec.recordId;
    recordHead_ = (recordHead_ + 1U) % app_config::DIAG_MAX_MAINT_RECORDS;
    if (recordCount_ < app_config::DIAG_MAX_MAINT_RECORDS) {
        ++recordCount_;
    }

    schedules_[idx].lastCompletedHours    = operatingHours;
    schedules_[idx].lastCompletedStarts   = startCount;
    schedules_[idx].lastCompletedEpochSec = wallClockSynced ? epochSec : 0ULL;
    schedules_[idx].due                   = false;
    schedules_[idx].overdue               = false;
    schedules_[idx].dueReasonFlags        = 0UL;
    return true;
}

bool MaintenanceScheduler::evaluatePostMaintenanceProgress(bool abnormalityStillPresent) {
    bool anyVerified = false;
    for (size_t i = 0U; i < app_config::DIAG_MAX_MAINT_RECORDS; ++i) {
        if (!records_[i].inUse || !records_[i].verificationPending) {
            continue;
        }
        ++records_[i].postMaintEligibleSessions;
        if (records_[i].postMaintEligibleSessions >= 3U) {
            records_[i].verificationPending = false;
            records_[i].improvementVerified = !abnormalityStillPresent;
            if (records_[i].improvementVerified) {
                anyVerified = true;
            }
        }
    }
    return anyVerified;
}

bool MaintenanceScheduler::persistSummary(storage::IKeyValueStore* kvStore) const {
    if (!kvStore || !kvStore->isInitialized()) {
        return false;
    }
    PersistedMaintHeader h{};
    h.magic        = kMaintMagic;
    h.version      = 1U;
    h.recordCount  = static_cast<uint16_t>(recordCount_);
    h.nextRecordId = nextRecordId_;
    for (size_t i = 0U; i < static_cast<size_t>(MaintenanceCategory::MAINT_COUNT); ++i) {
        h.lastHours[i]  = schedules_[i].lastCompletedHours;
        h.lastStarts[i] = schedules_[i].lastCompletedStarts;
    }
    const auto* latest = getRecordAt(0U);
    if (latest != nullptr) {
        h.hasLatestRecord = true;
        h.latestRecord    = *latest;
    }
    return kvStore->putBytes(kMaintNs, kMaintKey, reinterpret_cast<const uint8_t*>(&h),
                             sizeof(h)) == storage::StorageResult::SUCCESS;
}

bool MaintenanceScheduler::loadSummary(storage::IKeyValueStore* kvStore) {
    if (!kvStore || !kvStore->isInitialized()) {
        return false;
    }
    PersistedMaintHeader h{};
    size_t               outLen = 0U;
    if (kvStore->getBytes(kMaintNs, kMaintKey, reinterpret_cast<uint8_t*>(&h), sizeof(h),
                          outLen) != storage::StorageResult::SUCCESS ||
        outLen != sizeof(h) || h.magic != kMaintMagic || h.version != 1U) {
        return false;
    }
    if (h.nextRecordId > nextRecordId_) {
        nextRecordId_ = h.nextRecordId;
    }
    for (size_t i = 0U; i < static_cast<size_t>(MaintenanceCategory::MAINT_COUNT); ++i) {
        schedules_[i].lastCompletedHours  = h.lastHours[i];
        schedules_[i].lastCompletedStarts = h.lastStarts[i];
    }
    if (h.hasLatestRecord && recordCount_ == 0U) {
        records_[0] = h.latestRecord;
        recordHead_ = 1U % app_config::DIAG_MAX_MAINT_RECORDS;
        recordCount_ = 1U;
    }
    return true;
}

const MaintenanceScheduleItem* MaintenanceScheduler::getSchedule(MaintenanceCategory cat) const {
    const size_t idx = static_cast<size_t>(cat);
    if (idx >= static_cast<size_t>(MaintenanceCategory::MAINT_COUNT)) {
        return nullptr;
    }
    return &schedules_[idx];
}

const MaintenanceRecord* MaintenanceScheduler::getRecordAt(size_t idx) const {
    if (idx >= recordCount_) {
        return nullptr;
    }
    const size_t oldest = (recordCount_ < app_config::DIAG_MAX_MAINT_RECORDS) ? 0U : recordHead_;
    const size_t pos    = (oldest + idx) % app_config::DIAG_MAX_MAINT_RECORDS;
    return records_[pos].inUse ? &records_[pos] : nullptr;
}

uint8_t MaintenanceScheduler::getDueCount() const {
    uint8_t n = 0U;
    for (size_t i = 0U; i < static_cast<size_t>(MaintenanceCategory::MAINT_COUNT); ++i) {
        if (schedules_[i].due) {
            ++n;
        }
    }
    return n;
}

uint8_t MaintenanceScheduler::getOverdueCount() const {
    uint8_t n = 0U;
    for (size_t i = 0U; i < static_cast<size_t>(MaintenanceCategory::MAINT_COUNT); ++i) {
        if (schedules_[i].overdue) {
            ++n;
        }
    }
    return n;
}

bool MaintenanceScheduler::isPostMaintenanceVerificationPending() const {
    for (size_t i = 0U; i < app_config::DIAG_MAX_MAINT_RECORDS; ++i) {
        if (records_[i].inUse && records_[i].verificationPending) {
            return true;
        }
    }
    return false;
}

}  // namespace maintenance
}  // namespace tankview

#endif  // ENABLE_EXTENDED_DIAGNOSTICS
