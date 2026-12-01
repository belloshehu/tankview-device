#ifndef TANKVIEW_HISTORICAL_AGGREGATOR_H
#define TANKVIEW_HISTORICAL_AGGREGATOR_H

#include <stdint.h>

#include "HistoricalLogFile.h"
#include "StorageResult.h"
#include "TimeService.h"
#include "optional_value.h"

namespace tankview {
namespace stats {

enum class AggregationWindowMode : uint8_t {
    BOOT_RELATIVE = 0,
    SESSION_BASED,
    CALENDAR_DAILY,    // REQUIRES valid wall-clock timestamps!
    CALENDAR_WEEKLY,   // REQUIRES valid wall-clock timestamps!
    CALENDAR_MONTHLY   // REQUIRES valid wall-clock timestamps!
};

struct HistoricalAggregateSummary {
    AggregationWindowMode windowMode;
    bool                  calendarWindowValid;
    uint32_t              sessionCount;
    uint32_t              normalSessionCount;
    uint32_t              abnormalSessionCount;
    uint64_t              totalPumpingDurationSec;
    uint32_t              averagePumpingDurationSec;
    uint32_t              minDurationSec;
    uint32_t              maxDurationSec;

    OptionalFloat         minWaterLevelPct;
    OptionalFloat         maxWaterLevelPct;
    uint32_t              validMeasurementCount;
    uint32_t              faultOccurrenceCount;
    OptionalFloat         observedNetVolumeDeltaLiters;
};

// Bounded streaming historical aggregator (Phase 6 Section 19).
// Rejects calendar-based aggregation when wall-clock time is unavailable — never invents dates!
class HistoricalAggregator {
public:
    static storage::StorageResult compute(AggregationWindowMode mode,
                                          const timesvc::TimeService& timeSvc,
                                          const storage::HistoricalLogFile& sessionLog,
                                          const storage::HistoricalLogFile& levelLog,
                                          const storage::HistoricalLogFile& faultLog,
                                          HistoricalAggregateSummary& outSummary,
                                          uint32_t targetBootId = 0U);
};

}  // namespace stats
}  // namespace tankview

#endif  // TANKVIEW_HISTORICAL_AGGREGATOR_H
