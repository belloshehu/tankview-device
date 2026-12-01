#ifndef TANKVIEW_PERSISTED_CONFIG_H
#define TANKVIEW_PERSISTED_CONFIG_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "PumpConfiguration.h"
#include "PumpTypes.h"
#include "SensorConfiguration.h"

namespace tankview {
namespace storage {

constexpr uint32_t kPersistedConfigMagic   = 0x54563230UL;  // "TV20"
constexpr uint16_t kPersistedSchemaVersion = 1U;

// Standard IEEE 802.3 CRC32 (pure C++11, zero lookup table flash bloat).
inline uint32_t computeCrc32(const uint8_t* data, size_t length) {
    uint32_t crc = 0xFFFFFFFFUL;
    for (size_t i = 0U; i < length; ++i) {
        crc ^= static_cast<uint32_t>(data[i]);
        for (uint8_t bit = 0U; bit < 8U; ++bit) {
            if ((crc & 1UL) != 0UL) {
                crc = (crc >> 1U) ^ 0xEDB88320UL;
            } else {
                crc >>= 1U;
            }
        }
    }
    return ~crc;
}

// Persistent system configuration blob stored in ESP32 NVS (Preferences) or MockStorage.
// Preserves individual sensor calibrations independently when switching primary/secondary sensors.
struct PersistedSystemConfig {
    uint32_t                           magic;
    uint16_t                           schemaVersion;
    uint16_t                           reserved;
    uint32_t                           configRevision;
    bool                               installationVerified;
    pump::PumpMode                     operatingModePreference;
    sensors::SensorSystemConfiguration sensorConfig;
    pump::PumpConfiguration            pumpConfig;
    uint32_t                           crc32;

    static PersistedSystemConfig createFactoryDefault() {
        PersistedSystemConfig cfg{};
        memset(&cfg, 0, sizeof(cfg));
        cfg.magic                   = kPersistedConfigMagic;
        cfg.schemaVersion           = kPersistedSchemaVersion;
        cfg.reserved                = 0U;
        cfg.configRevision          = 1U;
        cfg.installationVerified    = false;
        cfg.operatingModePreference = pump::PumpMode::OFF;
        cfg.sensorConfig            = sensors::SensorSystemConfiguration::createFactoryDefault();
        cfg.pumpConfig              = pump::PumpConfiguration::createSafeDefault();
        cfg.updateCrc();
        return cfg;
    }

    uint32_t calculateCrc() const {
        const size_t payloadBytes = offsetof(PersistedSystemConfig, crc32);
        return computeCrc32(reinterpret_cast<const uint8_t*>(this), payloadBytes);
    }

    void updateCrc() { crc32 = calculateCrc(); }

    bool hasValidHeaderAndCrc() const {
        return magic == kPersistedConfigMagic && schemaVersion == kPersistedSchemaVersion &&
               crc32 == calculateCrc();
    }
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_PERSISTED_CONFIG_H
