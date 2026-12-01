#ifndef TANKVIEW_DEVICE_CONFIG_STORE_H
#define TANKVIEW_DEVICE_CONFIG_STORE_H

#include <stdint.h>

#include "IKeyValueStore.h"
#include "PersistedConfig.h"
#include "PumpConfiguration.h"
#include "PumpTypes.h"
#include "SafetyPolicy.h"
#include "SensorConfiguration.h"
#include "StorageResult.h"
#include "TankModel.h"
#include "board_config.h"

namespace tankview {
namespace storage {

// Extended Phase 6 device configuration (Section 6).
// Serialized exclusively via portable fixed little-endian BinaryCodec + CRC32 (never raw struct).
struct DeviceConfigurationRecord {
    uint16_t                    schemaVersion;
    uint32_t                    configRevision;

    sensors::SensorType         primarySensor;
    sensors::SensorType         secondarySensor;
    bool                        floatEnabled;
    bool                        reedEnabled;
    bool                        pressureEnabled;
    sensors::FloatSwitchConfig  floatConfig;
    tank::TankConfiguration     tankConfig;

    pump::PumpMode              operatingModePreference;
    pump::PumpConfiguration     pumpConfig;
    safety::SafetyPolicyConfig  safetyPolicy;
    bool                        installationVerified;

    // Display & Indicator preferences
    uint8_t                     displayContrast;
    uint16_t                    displaySleepTimeoutSec;  // 0 = always on
    bool                        buzzerEnabled;

    static DeviceConfigurationRecord createFactoryDefault();
    bool validate() const;
};

struct ConfigLoadReport {
    StorageResult status;
    bool          usedFactoryDefaults;
    bool          recoveredFromBackupSlot;
    bool          migratedFromV1;
    bool          corruptionDetected;
    uint32_t      activeCommitSeq;
};

// Transactional dual-slot (A/B) NVS configuration store with v1->v2 migration.
// Guarantees partial/interrupted writes never destroy the previous valid configuration.
class DeviceConfigStore {
public:
    static constexpr const char* kKvNamespace   = "tv_cfg";
    static constexpr const char* kKeySlotA      = "cfg_a_v2";
    static constexpr const char* kKeySlotB      = "cfg_b_v2";
    static constexpr const char* kLegacyNs      = "tankview_cfg";
    static constexpr const char* kLegacyKeyV1   = "sys_cfg_v1";

    explicit DeviceConfigStore(IKeyValueStore& kv);

    ConfigLoadReport load(DeviceConfigurationRecord& outCfg);
    StorageResult save(const DeviceConfigurationRecord& cfg);
    StorageResult eraseAll();

    // Explicit v1 -> v2 migration helper (preserves user-selected sensors & settings)
    static bool migrateFromLegacyV1(const PersistedSystemConfig& v1,
                                    DeviceConfigurationRecord& outV2);

    uint32_t getLastCommitSeq() const { return lastCommitSeq_; }
    uint8_t getActiveSlotIndex() const { return activeSlot_; }

private:
    StorageResult decodeSlot(const char* key, DeviceConfigurationRecord& outCfg,
                             uint32_t& outSeq);
    StorageResult encodeSlot(const DeviceConfigurationRecord& cfg, uint32_t seq, uint8_t* outBuf,
                             size_t maxLen, size_t& outLen) const;

    IKeyValueStore& kv_;
    uint32_t        lastCommitSeq_;
    uint8_t         activeSlot_;  // 0 = A, 1 = B
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_DEVICE_CONFIG_STORE_H
