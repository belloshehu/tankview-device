#ifndef TANKVIEW_NETWORK_CONFIG_STORE_H
#define TANKVIEW_NETWORK_CONFIG_STORE_H

#include <stddef.h>
#include <stdint.h>

#include "IKeyValueStore.h"
#include "NetworkConfiguration.h"
#include "StorageResult.h"

namespace tankview {
namespace network {

struct NetworkConfigLoadReport {
    storage::StorageResult status;
    bool                   loaded;
    bool                   recoveredFromBackupSlot;
    bool                   corrupted;
    bool                   schemaMismatch;
    uint32_t               slotSequence;
};

// Dual-slot A/B portable little-endian binary + CRC32 network credential & config store.
// Security notes (Phase 8 Section 12 & 25):
//   - Generates a unique per-device 10-char CSPRNG WPA2 AP secret persisted in NVS (tv_net/ap_sec).
//   - NEVER logs passwords, NEVER includes passwords in telemetry, NEVER writes to history logs.
//   - Standard NVS without ESP32 Flash/NVS Encryption eFuses is NOT hardware-encrypted at rest;
//     documented explicitly in docs/network-security.md.
class NetworkConfigStore {
public:
    static constexpr uint32_t    kMagic         = 0x54564E54UL;  // "TVNT"
    static constexpr uint16_t    kSchemaVersion = 1U;
    static constexpr const char* kKvNamespace   = "tv_net";
    static constexpr const char* kSlotAKey      = "net_a";
    static constexpr const char* kSlotBKey      = "net_b";
    static constexpr const char* kApSecretKey   = "ap_sec";
    static constexpr size_t      kMaxBlobBytes  = 384U;

    explicit NetworkConfigStore(storage::IKeyValueStore& kv);

    static bool validateStaCredentials(const char* ssid, const char* password);
    static bool validateConfiguration(const NetworkConfiguration& cfg);

    NetworkConfigLoadReport load(NetworkConfiguration& outCfg,
                                 const char* defaultHostname = "tankview-device");
    storage::StorageResult save(const NetworkConfiguration& cfg);

    // Network-only reset: erases tv_net/net_a and tv_net/net_b ONLY.
    // Preserves sensors, calibrations, pump settings, history, learned models & safety lockouts!
    storage::StorageResult resetNetworkConfig();

    // Loads or generates a unique per-device 10-char WPA2-PSK provisioning password.
    // Never returns a universal hardcoded password!
    storage::StorageResult getOrCreateDeviceApPassword(char* outPassword, size_t maxLen);

    // Rotates the per-device AP secret during ownership transfer or full factory decommission.
    storage::StorageResult rotateDeviceApPassword(char* outNewPassword = nullptr,
                                                  size_t maxLen = 0U);

    bool isHardwareNvsEncryptionEnabled() const { return false; }  // Honest without eFuses burned
    uint32_t getLastSequence() const { return lastSequence_; }

private:
    static storage::StorageResult encode(const NetworkConfiguration& cfg, uint32_t seq,
                                         uint8_t* buf, size_t maxLen, size_t& outLen);
    static storage::StorageResult decode(const uint8_t* buf, size_t len,
                                         NetworkConfiguration& outCfg, uint32_t& outSeq);
    static void generatePerDevicePassword(char* outBuf, size_t len);

    storage::IKeyValueStore& kv_;
    uint32_t                 lastSequence_;
};

}  // namespace network
}  // namespace tankview

#endif  // TANKVIEW_NETWORK_CONFIG_STORE_H
