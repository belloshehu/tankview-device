#include "ResourceManager.h"

#include "app_config.h"

namespace tankview {
namespace resources {

namespace {
constexpr uint32_t kSampleIntervalMs = 1000UL;
constexpr uint32_t kApp0CapacityBytes = 1703936UL;  // 1,664 KiB in partitions/tankview_4mb.csv (DEC-P15-01 Option A)
}  // namespace

ResourceManager::ResourceManager(const syshealth::ISystemHealthProvider& provider,
                                 const hal::IClock& clock)
    : provider_(provider),
      clock_(clock),
      thresholds_(ResourcePressureThresholds::createDefault()),
      pressure_(ResourcePressureState::PRESSURE_NORMAL),
      profile_(OperatingProfile::LOCAL_WEB),
      readiness_(SystemReadinessState::BOOTING),
      lastSampleMs_(0UL),
      healthyRecoveryStreak_(0U),
      lastFreeHeap_(0UL),
      lastMinHeap_(0UL),
      lastLargestBlock_(0UL),
      lastFragPct_(0U),
      lastMinStackFree_(0UL),
      lastMissedDeadlines_(0UL),
      allocFailures_(0UL),
      queueSaturations_(0UL),
      restrictionEvents_(0UL) {}

void ResourceManager::init(const ResourcePressureThresholds& thresholds) {
    thresholds_            = thresholds;
    pressure_              = ResourcePressureState::PRESSURE_NORMAL;
    healthyRecoveryStreak_ = 0U;
    allocFailures_         = 0UL;
    queueSaturations_      = 0UL;
    restrictionEvents_     = 0UL;
    tick(0UL, 0UL, true);
}

ResourcePressureState ResourceManager::evaluateRawPressure(uint32_t freeHeap,
                                                           uint32_t largestBlock,
                                                           uint32_t missedDeadlines) const {
    if (freeHeap <= thresholds_.criticalHeapBytes ||
        largestBlock <= thresholds_.criticalBlockBytes ||
        missedDeadlines >= app_config::SYSTEM_MAX_MISSED_DEADLINES) {
        return ResourcePressureState::PRESSURE_CRITICAL;
    }
    if (freeHeap <= thresholds_.highHeapBytes || largestBlock <= thresholds_.highBlockBytes ||
        allocFailures_ > 0UL) {
        return ResourcePressureState::PRESSURE_HIGH;
    }
    if (freeHeap <= thresholds_.elevatedHeapBytes ||
        largestBlock <= thresholds_.elevatedBlockBytes || queueSaturations_ > 0UL) {
        return ResourcePressureState::PRESSURE_ELEVATED;
    }
    return ResourcePressureState::PRESSURE_NORMAL;
}

void ResourceManager::tick(uint32_t minTaskStackFreeBytes, uint32_t missedControlDeadlines,
                           bool force) {
    const hal::TimeMs nowMs = clock_.millis();
    if (!force && (nowMs - lastSampleMs_) < kSampleIntervalMs) {
        return;
    }
    lastSampleMs_        = nowMs;
    lastFreeHeap_        = provider_.getInternalFreeHeapBytes();
    lastMinHeap_         = provider_.getMinFreeHeapBytes();
    lastLargestBlock_    = provider_.getLargestFreeBlockBytes();
    lastMinStackFree_    = minTaskStackFreeBytes;
    lastMissedDeadlines_ = missedControlDeadlines;

    if (lastFreeHeap_ > 0UL && lastLargestBlock_ <= lastFreeHeap_) {
        lastFragPct_ = static_cast<uint8_t>(
            100UL - ((static_cast<uint64_t>(lastLargestBlock_) * 100ULL) / lastFreeHeap_));
    } else {
        lastFragPct_ = 0U;
    }

    const ResourcePressureState raw =
        evaluateRawPressure(lastFreeHeap_, lastLargestBlock_, missedControlDeadlines);

    // Immediate escalation on worsening pressure (zero delay for safety!)
    if (static_cast<uint8_t>(raw) > static_cast<uint8_t>(pressure_)) {
        pressure_              = raw;
        healthyRecoveryStreak_ = 0U;
        ++restrictionEvents_;
        return;
    }

    // Hysteresis-protected relaxation (prevents rapid oscillation!)
    if (static_cast<uint8_t>(raw) < static_cast<uint8_t>(pressure_)) {
        bool hysteresisSatisfied = false;
        if (pressure_ == ResourcePressureState::PRESSURE_CRITICAL) {
            hysteresisSatisfied =
                (lastFreeHeap_ >= thresholds_.criticalHeapBytes + thresholds_.heapHysteresisBytes) &&
                (lastLargestBlock_ >= thresholds_.highBlockBytes);
        } else if (pressure_ == ResourcePressureState::PRESSURE_HIGH) {
            hysteresisSatisfied =
                (lastFreeHeap_ >= thresholds_.highHeapBytes + thresholds_.heapHysteresisBytes) &&
                (lastLargestBlock_ >= thresholds_.elevatedBlockBytes);
        } else if (pressure_ == ResourcePressureState::PRESSURE_ELEVATED) {
            hysteresisSatisfied =
                (lastFreeHeap_ >=
                 thresholds_.elevatedHeapBytes + thresholds_.heapHysteresisBytes) &&
                (lastLargestBlock_ >= thresholds_.elevatedBlockBytes);
        }

        if (hysteresisSatisfied) {
            ++healthyRecoveryStreak_;
            if (healthyRecoveryStreak_ >= thresholds_.recoveryConfirmSamples) {
                pressure_              = static_cast<ResourcePressureState>(
                    static_cast<uint8_t>(pressure_) - 1U);
                healthyRecoveryStreak_ = 0U;
            }
        } else {
            healthyRecoveryStreak_ = 0U;
        }
    } else {
        healthyRecoveryStreak_ = 0U;
    }
}

void ResourceManager::recordAllocationFailure() {
    ++allocFailures_;
    if (static_cast<uint8_t>(pressure_) <
        static_cast<uint8_t>(ResourcePressureState::PRESSURE_HIGH)) {
        pressure_ = ResourcePressureState::PRESSURE_HIGH;
        ++restrictionEvents_;
    }
}

void ResourceManager::recordQueueSaturation() {
    ++queueSaturations_;
    if (pressure_ == ResourcePressureState::PRESSURE_NORMAL) {
        pressure_ = ResourcePressureState::PRESSURE_ELEVATED;
        ++restrictionEvents_;
    }
}

void ResourceManager::recordRestrictionApplied() {
    ++restrictionEvents_;
}

void ResourceManager::setActiveProfile(OperatingProfile profile) {
    if (isOperatingProfileSupported(profile)) {
        profile_ = profile;
    }
}

void ResourceManager::setSystemReadiness(SystemReadinessState readiness) {
    readiness_ = readiness;
}

bool ResourceManager::allowNewWebSocketClient() const {
    if (profile_ == OperatingProfile::STANDALONE) {
        return false;
    }
    return (pressure_ == ResourcePressureState::PRESSURE_NORMAL ||
            pressure_ == ResourcePressureState::PRESSURE_ELEVATED);
}

bool ResourceManager::allowHistoricalExport() const {
    if (profile_ == OperatingProfile::STANDALONE) {
        return false;
    }
    return (pressure_ == ResourcePressureState::PRESSURE_NORMAL ||
            pressure_ == ResourcePressureState::PRESSURE_ELEVATED);
}

bool ResourceManager::allowBackgroundTraining() const {
    return (pressure_ == ResourcePressureState::PRESSURE_NORMAL ||
            pressure_ == ResourcePressureState::PRESSURE_ELEVATED);
}

uint8_t ResourceManager::getEffectiveHistoryPageLimit(uint8_t requestedLimit) const {
    uint8_t cap = static_cast<uint8_t>(app_config::HISTORY_MAX_PAGE_LIMIT);
    if (pressure_ == ResourcePressureState::PRESSURE_ELEVATED) {
        cap = 10U;
    } else if (pressure_ == ResourcePressureState::PRESSURE_HIGH) {
        cap = 5U;
    } else if (pressure_ == ResourcePressureState::PRESSURE_CRITICAL) {
        cap = 3U;
    }
    return (requestedLimit < cap) ? requestedLimit : cap;
}

uint8_t ResourceManager::getTelemetryIntervalMultiplier() const {
    switch (pressure_) {
        case ResourcePressureState::PRESSURE_ELEVATED:
            return 2U;
        case ResourcePressureState::PRESSURE_HIGH:
            return 4U;
        case ResourcePressureState::PRESSURE_CRITICAL:
            return 8U;
        case ResourcePressureState::PRESSURE_NORMAL:
        default:
            return 1U;
    }
}

ResourceTelemetrySnapshot ResourceManager::getSnapshot() const {
    ResourceTelemetrySnapshot s{};
    s.pressureState               = pressure_;
    s.activeProfile               = profile_;
    s.readinessState              = readiness_;
    s.chipModel                   = provider_.getChipModel();
    s.chipRevision                = provider_.getChipRevision();
    s.chipCores                   = provider_.getChipCores();
    s.cpuFreqMhz                  = provider_.getCpuFreqMhz();
    s.physicalFlashBytes          = provider_.getFlashChipSizeBytes();
    s.sketchSizeBytes             = provider_.getSketchSizeBytes();
    s.appPartitionBytes           = kApp0CapacityBytes;
    s.psramSizeBytes              = provider_.getPsramSizeBytes();
    s.freePsramBytes              = provider_.getFreePsramBytes();
    s.totalHeapBytes              = provider_.getTotalHeapBytes();
    s.freeInternalHeapBytes       = lastFreeHeap_;
    s.minFreeHeapBytes            = lastMinHeap_;
    s.largestFreeBlockBytes       = lastLargestBlock_;
    s.fragmentationPct            = lastFragPct_;
    s.minTaskStackFreeBytes       = lastMinStackFree_;
    s.allocationFailures          = allocFailures_;
    s.queueSaturationEvents       = queueSaturations_;
    s.restrictionEvents           = restrictionEvents_;
    s.missedControlDeadlines      = lastMissedDeadlines_;
    s.allowNewWsClients           = allowNewWebSocketClient();
    s.allowHistoricalExport       = allowHistoricalExport();
    s.allowBackgroundTraining     = allowBackgroundTraining();
    s.effectiveHistoryPageLimit   =
        getEffectiveHistoryPageLimit(static_cast<uint8_t>(app_config::HISTORY_MAX_PAGE_LIMIT));
    s.telemetryIntervalMultiplier = getTelemetryIntervalMultiplier();
    s.criticalControlProtected    = true;
    return s;
}

}  // namespace resources
}  // namespace tankview
