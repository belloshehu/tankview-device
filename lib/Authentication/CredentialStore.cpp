#include "CredentialStore.h"

#include <stdlib.h>
#include <string.h>

#include "BinaryCodec.h"
#include "CryptoRng.h"

namespace tankview {
namespace auth {

namespace {
constexpr size_t kCredentialIoBufCap = 1408U;

void writeStrField(storage::BinaryWriter& w, const char* s, size_t maxLen) {
    const size_t n = (s != nullptr) ? strnlen(s, maxLen) : 0U;
    w.putU8(static_cast<uint8_t>(n));
    if (n > 0U) {
        w.putBytes(reinterpret_cast<const uint8_t*>(s), n);
    }
}

bool readStrField(storage::BinaryReader& r, char* dst, size_t cap) {
    uint8_t n = 0U;
    if (!r.getU8(n) || n >= cap) {
        return false;
    }
    if (n > 0U && !r.getBytes(reinterpret_cast<uint8_t*>(dst), n)) {
        return false;
    }
    dst[n] = '\0';
    return true;
}

}  // namespace

CredentialStore::CredentialStore(storage::IKeyValueStore& kv)
    : kv_(kv), lastState_(CredentialStoreState::CSTORE_UNINITIALIZED), activeSlot_(1U) {}

bool CredentialStore::encode(const CredentialRegistry& reg, uint8_t* outBuf, size_t maxLen,
                             size_t& outLen) const {
    if (outBuf == nullptr || maxLen < 32U) {
        return false;
    }
    storage::BinaryWriter w(outBuf, maxLen - 4U);
    w.putU32(kMagic);
    w.putU16(kSchemaVer);
    w.putU32(reg.sequenceNumber);
    w.putU8(reg.initialSetupCompleted ? 1U : 0U);
    w.putU32(reg.nextUserId);

    uint8_t activeCount = 0U;
    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        if (reg.users[i].inUse) {
            ++activeCount;
        }
    }
    w.putU8(activeCount);

    for (size_t i = 0U; i < app_config::AUTH_MAX_USERS; ++i) {
        const UserRecord& u = reg.users[i];
        if (!u.inUse) {
            continue;
        }
        w.putU32(u.userId);
        writeStrField(w, u.username, sizeof(u.username) - 1U);
        writeStrField(w, u.displayName, sizeof(u.displayName) - 1U);
        w.putU8(static_cast<uint8_t>(u.role));
        w.putU8(static_cast<uint8_t>(u.status));
        w.putU8(static_cast<uint8_t>(u.passwordHash.algorithm));
        w.putU16(u.passwordHash.paramSchemaVersion);
        w.putU32(u.passwordHash.iterations);
        w.putBytes(u.passwordHash.salt, sizeof(u.passwordHash.salt));
        w.putBytes(u.passwordHash.hash, sizeof(u.passwordHash.hash));
        w.putU32(u.credentialRevision);
        w.putU64(u.createdEpochSec);
        w.putU32(u.createdBootId);
        w.putU64(u.expiresEpochSec);
        w.putU8(u.invalidateOnReboot ? 1U : 0U);
    }

    if (!w.ok()) {
        return false;
    }
    const size_t bodyLen = w.size();
    const uint32_t crc   = storage::crc32Bytes(outBuf, bodyLen);
    outBuf[bodyLen]      = static_cast<uint8_t>(crc & 0xFFU);
    outBuf[bodyLen + 1U] = static_cast<uint8_t>((crc >> 8) & 0xFFU);
    outBuf[bodyLen + 2U] = static_cast<uint8_t>((crc >> 16) & 0xFFU);
    outBuf[bodyLen + 3U] = static_cast<uint8_t>((crc >> 24) & 0xFFU);
    outLen               = bodyLen + 4U;
    return true;
}

bool CredentialStore::decode(const uint8_t* buf, size_t len, CredentialRegistry& outReg) const {
    if (buf == nullptr || len < 20U) {
        return false;
    }
    const size_t bodyLen = len - 4U;
    const uint32_t expectedCrc =
        static_cast<uint32_t>(buf[bodyLen]) | (static_cast<uint32_t>(buf[bodyLen + 1U]) << 8) |
        (static_cast<uint32_t>(buf[bodyLen + 2U]) << 16) |
        (static_cast<uint32_t>(buf[bodyLen + 3U]) << 24);
    if (storage::crc32Bytes(buf, bodyLen) != expectedCrc) {
        return false;
    }

    memset(&outReg, 0, sizeof(outReg));
    storage::BinaryReader r(buf, bodyLen);
    uint32_t magic = 0UL;
    uint16_t ver   = 0U;
    uint8_t setupF = 0U;
    uint8_t count  = 0U;
    if (!r.getU32(magic) || magic != kMagic || !r.getU16(ver) || ver != kSchemaVer ||
        !r.getU32(outReg.sequenceNumber) || !r.getU8(setupF) || !r.getU32(outReg.nextUserId) ||
        !r.getU8(count) || count > app_config::AUTH_MAX_USERS) {
        return false;
    }
    outReg.schemaVersion         = ver;
    outReg.initialSetupCompleted = (setupF != 0U);
    outReg.userCount             = count;

    for (uint8_t i = 0U; i < count; ++i) {
        UserRecord& u = outReg.users[i];
        u.inUse       = true;
        uint8_t roleB = 0U, stB = 0U, algB = 0U, invB = 0U;
        if (!r.getU32(u.userId) || !readStrField(r, u.username, sizeof(u.username)) ||
            !readStrField(r, u.displayName, sizeof(u.displayName)) || !r.getU8(roleB) ||
            !r.getU8(stB) || !r.getU8(algB) || !r.getU16(u.passwordHash.paramSchemaVersion) ||
            !r.getU32(u.passwordHash.iterations) ||
            !r.getBytes(u.passwordHash.salt, sizeof(u.passwordHash.salt)) ||
            !r.getBytes(u.passwordHash.hash, sizeof(u.passwordHash.hash)) ||
            !r.getU32(u.credentialRevision) || !r.getU64(u.createdEpochSec) ||
            !r.getU32(u.createdBootId) || !r.getU64(u.expiresEpochSec) || !r.getU8(invB)) {
            return false;
        }
        u.role                   = static_cast<UserRole>(roleB);
        u.status                 = static_cast<AccountStatus>(stB);
        u.passwordHash.algorithm = static_cast<PasswordHashAlgorithm>(algB);
        u.invalidateOnReboot     = (invB != 0U);
        // Temporary within-boot SERVICE_TECHNICIAN grants expire automatically on device reboot!
        if (u.invalidateOnReboot) {
            u.status = AccountStatus::ACCT_EXPIRED;
        }
    }
    return true;
}

CredentialLoadReport CredentialStore::load(CredentialRegistry& outReg) {
    CredentialLoadReport rep{};
    memset(&outReg, 0, sizeof(outReg));
    outReg.schemaVersion = kSchemaVer;
    outReg.nextUserId    = 1UL;

    if (!kv_.isInitialized()) {
        lastState_ = CredentialStoreState::CSTORE_IO_ERROR;
        rep.state  = lastState_;
        return rep;
    }

    uint8_t initByte = 0U;
    size_t initLen   = 0U;
    const bool hasInitFlag =
        (kv_.getBytes(kKvNamespace, kKeyInitFlag, &initByte, 1U, initLen) ==
             storage::StorageResult::SUCCESS &&
         initLen == 1U && initByte == 1U);

    uint8_t* ioBuf = static_cast<uint8_t*>(calloc(1U, kCredentialIoBufCap));
    if (ioBuf == nullptr) {
        lastState_ = CredentialStoreState::CSTORE_IO_ERROR;
        rep.state  = lastState_;
        return rep;
    }

    size_t lenA = 0U, lenB = 0U;
    const bool existsA =
        (kv_.getBytes(kKvNamespace, kKeySlotA, ioBuf, kCredentialIoBufCap, lenA) ==
         storage::StorageResult::SUCCESS);
    CredentialRegistry regA{};
    const bool validA = existsA && decode(ioBuf, lenA, regA);

    const bool existsB =
        (kv_.getBytes(kKvNamespace, kKeySlotB, ioBuf, kCredentialIoBufCap, lenB) ==
         storage::StorageResult::SUCCESS);
    CredentialRegistry regB{};
    const bool validB = existsB && decode(ioBuf, lenB, regB);

    CryptoRng::secureZero(ioBuf, kCredentialIoBufCap);
    free(ioBuf);

    if (validA && validB) {
        if (regB.sequenceNumber >= regA.sequenceNumber) {
            outReg      = regB;
            activeSlot_ = 1U;
        } else {
            outReg      = regA;
            activeSlot_ = 0U;
        }
        lastState_         = CredentialStoreState::CSTORE_VALID;
        rep.state          = lastState_;
        rep.loadedSequence = outReg.sequenceNumber;
        rep.loadedUsers    = outReg.userCount;
        return rep;
    }

    if (validA) {
        outReg                      = regA;
        activeSlot_                 = 0U;
        lastState_                  = CredentialStoreState::CSTORE_VALID;
        rep.state                   = lastState_;
        rep.recoveredFromBackupSlot = existsB;
        rep.loadedSequence          = outReg.sequenceNumber;
        rep.loadedUsers             = outReg.userCount;
        return rep;
    }

    if (validB) {
        outReg                      = regB;
        activeSlot_                 = 1U;
        lastState_                  = CredentialStoreState::CSTORE_VALID;
        rep.state                   = lastState_;
        rep.recoveredFromBackupSlot = existsA;
        rep.loadedSequence          = outReg.sequenceNumber;
        rep.loadedUsers             = outReg.userCount;
        return rep;
    }

    // Neither slot valid: distinguish genuinely uninitialized vs. CORRUPTED!
    if (hasInitFlag || existsA || existsB) {
        lastState_ = CredentialStoreState::CSTORE_CORRUPTED;
        rep.state  = lastState_;
        return rep;
    }

    lastState_ = CredentialStoreState::CSTORE_UNINITIALIZED;
    rep.state  = lastState_;
    return rep;
}

storage::StorageResult CredentialStore::save(CredentialRegistry& reg) {
    if (!kv_.isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    uint8_t* ioBuf = static_cast<uint8_t*>(calloc(1U, kCredentialIoBufCap));
    if (ioBuf == nullptr) {
        return storage::StorageResult::WRITE_FAILED;
    }
    ++reg.sequenceNumber;
    size_t encodedLen = 0U;
    if (!encode(reg, ioBuf, kCredentialIoBufCap, encodedLen)) {
        CryptoRng::secureZero(ioBuf, kCredentialIoBufCap);
        free(ioBuf);
        return storage::StorageResult::INVALID_DATA;
    }

    const uint8_t targetSlot = (activeSlot_ == 0U) ? 1U : 0U;
    const char* key          = (targetSlot == 0U) ? kKeySlotA : kKeySlotB;
    const storage::StorageResult res = kv_.putBytes(kKvNamespace, key, ioBuf, encodedLen);
    CryptoRng::secureZero(ioBuf, kCredentialIoBufCap);
    free(ioBuf);

    if (res == storage::StorageResult::SUCCESS) {
        activeSlot_            = targetSlot;
        const uint8_t initByte = 1U;
        kv_.putBytes(kKvNamespace, kKeyInitFlag, &initByte, 1U);
        lastState_ = CredentialStoreState::CSTORE_VALID;
    }
    return res;
}

storage::StorageResult CredentialStore::eraseForAuthorizedRecovery() {
    if (!kv_.isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    kv_.removeKey(kKvNamespace, kKeySlotA);
    kv_.removeKey(kKvNamespace, kKeySlotB);
    kv_.removeKey(kKvNamespace, kKeyInitFlag);
    lastState_ = CredentialStoreState::CSTORE_UNINITIALIZED;
    return storage::StorageResult::SUCCESS;
}

}  // namespace auth
}  // namespace tankview
