#ifndef TANKVIEW_LEARNING_DATA_REPOSITORY_H
#define TANKVIEW_LEARNING_DATA_REPOSITORY_H

#include <stddef.h>
#include <stdint.h>

#include "DataQuality.h"
#include "HistoricalLogFile.h"
#include "HistoricalPayloads.h"
#include "SensorTypes.h"
#include "StorageResult.h"

namespace tankview {
namespace learning {

struct LearningQueryFilter {
    sensors::SensorType sensorType;            // NONE = wildcard
    uint32_t            configRevision;        // 0 = wildcard
    uint32_t            calibrationRevision;   // 0 = wildcard
    bool                requireTimingEligible;
    bool                requireVolumetricEligible;
    bool                excludeSimulated;      // ALWAYS true for production prediction!
    size_t              offset;
    size_t              maxResults;

    static LearningQueryFilter createProductionDefault(size_t maxCount = 8U) {
        return {sensors::SensorType::NONE, 0U, 0U, true, false, true, 0U, maxCount};
    }
};

struct DataQualitySummary {
    uint32_t totalSessions;
    uint32_t validSessions;
    uint32_t degradedSessions;
    uint32_t incompleteSessions;
    uint32_t invalidSessions;
    uint32_t simulatedSessions;
    uint32_t timingEligibleSessions;
    uint32_t volumetricEligibleSessions;
    uint32_t validFloatTransitions;
    uint32_t validLevelObservations;
    uint32_t validPumpOffObservations;
};

// Read-only paginated/streaming historical data repository for Phase 7 PredictionEngine.
// Strictly excludes SIMULATED records from production learning queries and keeps incompatible
// configuration/calibration revisions separated. Implements ZERO prediction algorithms in Phase 6.
class LearningDataRepository {
public:
    LearningDataRepository(const storage::HistoricalLogFile& sessionLog,
                           const storage::HistoricalLogFile& levelLog,
                           const storage::HistoricalLogFile& floatLog,
                           const storage::HistoricalLogFile& obsLog);

    storage::StorageResult querySessions(const LearningQueryFilter& filter,
                                         storage::PersistedPumpSession* outBuf,
                                         size_t& outCount) const;

    storage::StorageResult queryAbnormalSessions(size_t offset, size_t maxResults,
                                                 bool excludeSimulated,
                                                 storage::PersistedPumpSession* outBuf,
                                                 size_t& outCount) const;

    storage::StorageResult queryValidFloatTransitions(uint32_t configRevision,
                                                      bool excludeSimulated, size_t offset,
                                                      size_t maxResults,
                                                      storage::PersistedFloatTransitionRecord* outBuf,
                                                      size_t& outCount) const;

    storage::StorageResult queryLevelObservations(sensors::SensorType sensorType,
                                                  uint32_t calibrationRevision,
                                                  bool excludeSimulated, size_t offset,
                                                  size_t maxResults,
                                                  storage::PersistedWaterLevelRecord* outBuf,
                                                  size_t& outCount) const;

    storage::StorageResult queryPumpOffObservations(sensors::SensorType sensorType,
                                                    uint32_t calibrationRevision,
                                                    bool excludeSimulated, size_t offset,
                                                    size_t maxResults,
                                                    storage::PersistedConsumptionObservation* outBuf,
                                                    size_t& outCount) const;

    storage::StorageResult getDataQualitySummary(DataQualitySummary& outSummary) const;

private:
    const storage::HistoricalLogFile& sessionLog_;
    const storage::HistoricalLogFile& levelLog_;
    const storage::HistoricalLogFile& floatLog_;
    const storage::HistoricalLogFile& obsLog_;
};

}  // namespace learning
}  // namespace tankview

#endif  // TANKVIEW_LEARNING_DATA_REPOSITORY_H
