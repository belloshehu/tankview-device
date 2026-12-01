#ifndef TANKVIEW_MODEL_PERSISTENCE_SERVICE_H
#define TANKVIEW_MODEL_PERSISTENCE_SERVICE_H

#include <stdint.h>

#include "ConsumptionModel.h"
#include "FillingDurationModel.h"
#include "FillingRateModel.h"
#include "FloatCycleModel.h"
#include "IFileSystem.h"
#include "IKeyValueStore.h"
#include "PredictionEvaluator.h"
#include "StorageResult.h"

namespace tankview {
namespace prediction {

struct ModelBundleState {
    uint32_t             bundleSequence;
    uint32_t             savedBootId;
    uint32_t             configRevision;
    uint32_t             calibrationRevision;
    sensors::SensorType  sensorType;
    sensors::FloatControlMode floatMode;
    bool                 hasFloatSpanVol;
    float                floatSpanLiters;

    ModelMetadata        durationMeta;
    OnlineStatistics     durationGlobal;
    OnlineStatistics     durationGroups[FillingDurationModel::kMaxGroups];

    ModelMetadata        rateMeta;
    OnlineStatistics     rateNom;
    OnlineStatistics     rateLow;
    OnlineStatistics     rateHigh;

    ModelMetadata        floatMeta;
    OnlineStatistics     floatFill;
    OnlineStatistics     floatDepl;

    ModelMetadata        consMeta;
    OnlineStatistics     consLph;
    OnlineStatistics     consPct;
    TimeBucketSummary    consBuckets[ConsumptionModel::kDayTypes][ConsumptionModel::kHoursPerDay];

    ErrorAccumulator     durErr;
    ErrorAccumulator     lvlErr;
    ErrorAccumulator     volErr;
};

struct ModelLoadReport {
    storage::StorageResult status;
    bool                   loaded;
    bool                   recoveredFromBackupSlot;
    bool                   corrupted;
    bool                   schemaMismatch;
    bool                   incompatibleConfig;
    uint32_t               loadedSequence;
};

// Dual-slot A/B portable little-endian binary + CRC32 persistence for Phase 7 models.
// - Writes checkpoints to LittleFS datafs (/models/pred_a.bin, /models/pred_b.bin) and compact
//   revision metadata to NVS (tv_pred) so the 32 KiB NVS partition stays lean for Wi-Fi/Auth.
// - Never overwrites the valid active slot in-place; if power fails mid-write, the backup slot
//   remains 100% intact and recoverable on boot.
class ModelPersistenceService {
public:
    static constexpr uint32_t    kMagic         = 0x54564D44UL;  // "TVMD"
    static constexpr uint16_t    kSchemaVersion = 1U;
    static constexpr const char* kSlotAPath     = "/models/pred_a.bin";
    static constexpr const char* kSlotBPath     = "/models/pred_b.bin";
    static constexpr const char* kKvNamespace   = "tv_pred";
    static constexpr const char* kKvMetaKey     = "mdl_meta";
    static constexpr size_t      kMaxBundleBytes = 3072U;

    ModelPersistenceService(storage::IFileSystem& fs, storage::IKeyValueStore* kv = nullptr);

    storage::StorageResult saveBundle(const ModelBundleState& state);
    ModelLoadReport loadBundle(ModelBundleState& outState, uint32_t expectedConfigRev,
                               uint32_t expectedCalRev, sensors::SensorType expectedSensor) const;
    storage::StorageResult eraseAll();

    uint32_t getSaveCount() const { return saveCount_; }
    uint32_t getLastSequence() const { return lastSequence_; }

private:
    static storage::StorageResult encodeBundle(const ModelBundleState& st, uint32_t bundleSeq,
                                               uint8_t* buf, size_t maxLen, size_t& outLen);
    static storage::StorageResult decodeBundle(const uint8_t* buf, size_t len,
                                               ModelBundleState& out);
    static storage::StorageResult validateHeaderAndCrc(const uint8_t* buf, size_t len,
                                                       uint32_t& outSeq);

    storage::IFileSystem&    fs_;
    storage::IKeyValueStore* kv_;
    uint32_t                 lastSequence_;
    uint32_t                 saveCount_;
    // Phase 14 DRAM optimization: eliminated permanent scratchA_/scratchB_ (~5 KiB saved);
    // loadBundle validates A/B headers + CRC32 in ioBuf_ and decodes only the winning slot.
    mutable uint8_t          ioBuf_[kMaxBundleBytes];
};

}  // namespace prediction
}  // namespace tankview

#endif  // TANKVIEW_MODEL_PERSISTENCE_SERVICE_H
