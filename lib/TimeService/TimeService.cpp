#include "TimeService.h"

#include "BinaryCodec.h"

namespace tankview {
namespace timesvc {

namespace {
constexpr uint64_t kMinPlausibleEpochSec = 1704067200ULL;  // 2024-01-01T00:00:00Z
}  // namespace

TimeService::TimeService(const hal::IClock& clock, storage::IKeyValueStore* kv)
    : clock_(clock),
      kv_(kv),
      bootId_(1U),
      bootMonotonicMs_(0U),
      wallClockSynced_(false),
      syncBaseEpochSec_(0ULL),
      syncBaseMonoMs_(0U),
      source_(TimeSource::MONOTONIC_ONLY),
      uncertaintySec_(0U),
      timezoneOffsetMinutes_(0) {}

void TimeService::init() {
    bootMonotonicMs_ = clock_.millis();
    wallClockSynced_ = false;
    syncBaseEpochSec_ = 0ULL;
    source_          = TimeSource::MONOTONIC_ONLY;
    uncertaintySec_  = 0U;

    uint32_t prevBoot = 0U;
    if (kv_ != nullptr && kv_->isInitialized()) {
        uint8_t buf[8];
        size_t outLen = 0U;
        if (kv_->getBytes(kKvNamespace, kKeyBootId, buf, sizeof(buf), outLen) ==
                storage::StorageResult::SUCCESS &&
            outLen == 8U) {
            storage::BinaryReader r(buf, outLen);
            uint32_t storedBoot = 0U;
            uint32_t storedCrc  = 0U;
            if (r.getU32(storedBoot) && r.getU32(storedCrc) &&
                storedCrc == storage::crc32Bytes(buf, 4U)) {
                prevBoot = storedBoot;
            }
        }
        bootId_ = prevBoot + 1U;
        if (bootId_ == 0U) {
            bootId_ = 1U;
        }

        uint8_t out[8];
        storage::BinaryWriter w(out, sizeof(out));
        w.putU32(bootId_);
        w.putU32(storage::crc32Bytes(out, 4U));
        kv_->putBytes(kKvNamespace, kKeyBootId, out, sizeof(out));
    } else {
        bootId_ = 1U;
    }
}

bool TimeService::setWallClockEpoch(uint64_t epochSec, TimeSource source, uint32_t uncertaintySec) {
    if (epochSec < kMinPlausibleEpochSec || source == TimeSource::NONE ||
        source == TimeSource::MONOTONIC_ONLY) {
        return false;
    }
    syncBaseEpochSec_ = epochSec;
    syncBaseMonoMs_   = clock_.millis();
    wallClockSynced_  = true;
    source_           = source;
    uncertaintySec_   = uncertaintySec;
    return true;
}

void TimeService::invalidateWallClock() {
    wallClockSynced_  = false;
    syncBaseEpochSec_ = 0ULL;
    source_           = TimeSource::MONOTONIC_ONLY;
}

TimeStampRecord TimeService::now() const {
    const hal::TimeMs mono = clock_.millis();
    TimeStampRecord ts{};
    ts.bootId         = bootId_;
    ts.monotonicMs    = mono;
    ts.validity       = getValidity();
    ts.source         = source_;
    ts.uncertaintySec = uncertaintySec_;
    if (wallClockSynced_) {
        const hal::TimeMs elapsedMs = mono - syncBaseMonoMs_;
        ts.wallClockEpochSec        = syncBaseEpochSec_ + static_cast<uint64_t>(elapsedMs / 1000UL);
    } else {
        ts.wallClockEpochSec = 0ULL;
    }
    return ts;
}

bool TimeService::setTimezoneOffsetMinutes(int16_t offsetMinutes) {
    if (offsetMinutes < -720 || offsetMinutes > 840) {
        return false;
    }
    timezoneOffsetMinutes_ = offsetMinutes;
    return true;
}

bool TimeService::reconstructSameBootEpoch(uint32_t recordBootId, hal::TimeMs recordMonoMs,
                                           uint64_t& outEpochSec,
                                           uint32_t& outUncertaintySec) const {
    outEpochSec       = 0ULL;
    outUncertaintySec = 0UL;
    if (!wallClockSynced_ || recordBootId == 0U || recordBootId != bootId_) {
        // NEVER reconstruct timestamps across different boots (unknown power-outage duration!)
        return false;
    }
    const int64_t deltaMs =
        static_cast<int64_t>(static_cast<int32_t>(recordMonoMs - syncBaseMonoMs_));
    const int64_t recon = static_cast<int64_t>(syncBaseEpochSec_) + (deltaMs / 1000LL);
    if (recon < static_cast<int64_t>(kMinPlausibleEpochSec)) {
        return false;
    }
    outEpochSec = static_cast<uint64_t>(recon);
    // Add 2s uncertainty margin for ESP32 RC/XTAL monotonic drift during the current boot
    outUncertaintySec = uncertaintySec_ + 2UL;
    return true;
}

bool TimeService::computeDurationMs(const TimeStampRecord& start, const TimeStampRecord& end,
                                    uint64_t& outDurationMs) {
    outDurationMs = 0ULL;
    if (start.bootId != 0U && start.bootId == end.bootId) {
        // Rollover-safe within-boot monotonic difference
        const hal::TimeMs diff = end.monotonicMs - start.monotonicMs;
        outDurationMs          = static_cast<uint64_t>(diff);
        return true;
    }
    if (start.hasValidWallClock() && end.hasValidWallClock() &&
        end.wallClockEpochSec >= start.wallClockEpochSec) {
        outDurationMs = (end.wallClockEpochSec - start.wallClockEpochSec) * 1000ULL;
        return true;
    }
    // Never combine monotonic timestamps from different boots when wall-clock is unavailable!
    return false;
}

}  // namespace timesvc
}  // namespace tankview
