#ifndef TANKVIEW_CREDENTIAL_STORE_H
#define TANKVIEW_CREDENTIAL_STORE_H

#include <stddef.h>
#include <stdint.h>

#include "IKeyValueStore.h"
#include "StorageResult.h"
#include "UserTypes.h"

namespace tankview {
namespace auth {

enum class CredentialStoreState : uint8_t {
    CSTORE_UNINITIALIZED = 0,  // Virgin device: genuinely no admin configured yet
    CSTORE_VALID,              // Valid CRC32-verified credential registry loaded
    CSTORE_CORRUPTED,          // Storage corrupted — MUST NOT reopen unrestricted setup!
    CSTORE_IO_ERROR            // NVS unavailable
};

struct CredentialLoadReport {
    CredentialStoreState state;
    bool                 recoveredFromBackupSlot;
    uint32_t             loadedSequence;
    uint8_t              loadedUsers;
};

// Dual-slot A/B portable binary + CRC32 credential store in NVS `tv_auth` (Phase 10 Sec 10).
// - Strictly separates virgin UNINITIALIZED state from CORRUPTED state so corruption NEVER
//   silently reopens unrestricted first-time administrator setup!
// - Honest security note: standard ESP32 NVS is NOT encrypted at rest until ESP-IDF NVS
//   Encryption + Flash Encryption eFuses are explicitly approved & provisioned (Phase 17/20).
class CredentialStore {
public:
    static constexpr const char* kKvNamespace = "tv_auth";
    static constexpr const char* kKeySlotA    = "auth_a";
    static constexpr const char* kKeySlotB    = "auth_b";
    static constexpr const char* kKeyInitFlag = "auth_init";
    static constexpr uint32_t    kMagic       = 0x54564155UL;  // "TVAU"
    static constexpr uint16_t    kSchemaVer   = 1U;

    explicit CredentialStore(storage::IKeyValueStore& kv);

    CredentialLoadReport load(CredentialRegistry& outReg);
    storage::StorageResult save(CredentialRegistry& reg);

    // Explicit authorized reset (ONLY after physical recovery/ownership transfer, never automatic!)
    storage::StorageResult eraseForAuthorizedRecovery();

    CredentialStoreState getLastState() const { return lastState_; }
    static bool isNvsEncryptionActive() { return false; }  // Honest until Phase 17/20 eFuses

private:
    bool encode(const CredentialRegistry& reg, uint8_t* outBuf, size_t maxLen, size_t& outLen) const;
    bool decode(const uint8_t* buf, size_t len, CredentialRegistry& outReg) const;

    storage::IKeyValueStore& kv_;
    CredentialStoreState     lastState_;
    uint8_t                  activeSlot_;  // 0 = A, 1 = B
};

}  // namespace auth
}  // namespace tankview

#endif  // TANKVIEW_CREDENTIAL_STORE_H
