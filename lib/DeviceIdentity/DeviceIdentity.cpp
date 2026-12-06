#include "DeviceIdentity.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef ARDUINO
#include <esp_system.h>
#endif

#include "IKeyValueStore.h"
#include "version.h"

namespace tankview {
namespace identity {

DeviceIdentityService::DeviceIdentityService() : info_{} {}

void DeviceIdentityService::init(const uint8_t* explicitMac, storage::IKeyValueStore* kv) {
    memset(&info_, 0, sizeof(info_));

    if (explicitMac != nullptr) {
        memcpy(info_.baseMac, explicitMac, 6U);
    } else {
#ifdef ARDUINO
        esp_efuse_mac_get_default(info_.baseMac);
#else
        // Deterministic host fallback MAC for unit tests
        const uint8_t kDefaultHostMac[6] = {0x24U, 0x6FU, 0x28U, 0x8FU, 0x32U, 0xA1U};
        memcpy(info_.baseMac, kDefaultHostMac, 6U);
#endif
    }

    snprintf(info_.deviceId, sizeof(info_.deviceId), "TV-%02X%02X%02X",
             static_cast<unsigned>(info_.baseMac[3]), static_cast<unsigned>(info_.baseMac[4]),
             static_cast<unsigned>(info_.baseMac[5]));

    strncpy(info_.productModel, FW_PRODUCT_NAME, sizeof(info_.productModel) - 1U);
    strncpy(info_.serialNumber, "UNPROVISIONED", sizeof(info_.serialNumber) - 1U);
    strncpy(info_.manufacturingBatch, "DEV", sizeof(info_.manufacturingBatch) - 1U);

    snprintf(info_.defaultHostname, sizeof(info_.defaultHostname), "tankview-%02x%02x%02x",
             static_cast<unsigned>(info_.baseMac[3]), static_cast<unsigned>(info_.baseMac[4]),
             static_cast<unsigned>(info_.baseMac[5]));

    strncpy(info_.hostname, info_.defaultHostname, sizeof(info_.hostname) - 1U);

    snprintf(info_.apSsid, sizeof(info_.apSsid), "TankView-%02X%02X%02X",
             static_cast<unsigned>(info_.baseMac[3]), static_cast<unsigned>(info_.baseMac[4]),
             static_cast<unsigned>(info_.baseMac[5]));

    strncpy(info_.deviceName, "TankView Home", sizeof(info_.deviceName) - 1U);
    strncpy(info_.firmwareVersion, FW_VERSION_STRING, sizeof(info_.firmwareVersion) - 1U);
    strncpy(info_.buildId, FW_BUILD_ID, sizeof(info_.buildId) - 1U);
    strncpy(info_.gitCommit, FW_GIT_COMMIT, sizeof(info_.gitCommit) - 1U);
    strncpy(info_.releaseChannel, FW_RELEASE_CHANNEL, sizeof(info_.releaseChannel) - 1U);
    strncpy(info_.hardwareRevision, FW_HW_REV_COMPAT, sizeof(info_.hardwareRevision) - 1U);
    info_.securityVersion      = FW_SECURITY_VERSION;
    info_.configSchemaVersion  = FW_CONFIG_SCHEMA_VERSION;
    info_.storageSchemaVersion = FW_STORAGE_SCHEMA_VERSION;
    info_.bleProtocolVersion   = FW_BLE_PROTOCOL_VERSION;

    // Cloud registration ID remains unclaimed (empty) until Phase 19 registration;
    // MAC address is strictly NOT used as an authentication credential.
    info_.cloud.claimed = false;
    info_.cloud.claimEpoch = 0UL;
    info_.cloud.cloudRegistrationId[0] = '\0';
    info_.cloud.attestationFingerprint[0] = '\0';
    info_.cloudRegistrationId[0] = '\0';

    if (kv != nullptr && kv->isInitialized()) {
        uint8_t buf[32];
        size_t outLen = 0U;
        if (kv->getBytes(kMfgNamespace, kKeySerial, buf, sizeof(buf) - 1U, outLen) ==
                storage::StorageResult::SUCCESS &&
            outLen > 0U) {
            buf[outLen] = '\0';
            const char* s = reinterpret_cast<const char*>(buf);
            if (isValidSerialNumber(s)) {
                strncpy(info_.serialNumber, s, sizeof(info_.serialNumber) - 1U);
                info_.serialNumber[sizeof(info_.serialNumber) - 1U] = '\0';
            }
        }
        outLen = 0U;
        if (kv->getBytes(kMfgNamespace, kKeyHwRev, buf, sizeof(buf) - 1U, outLen) ==
                storage::StorageResult::SUCCESS &&
            outLen > 0U) {
            buf[outLen] = '\0';
            strncpy(info_.hardwareRevision, reinterpret_cast<const char*>(buf),
                    sizeof(info_.hardwareRevision) - 1U);
            info_.hardwareRevision[sizeof(info_.hardwareRevision) - 1U] = '\0';
        }
        outLen = 0U;
        if (kv->getBytes(kMfgNamespace, kKeyBatch, buf, sizeof(buf) - 1U, outLen) ==
                storage::StorageResult::SUCCESS &&
            outLen > 0U) {
            buf[outLen] = '\0';
            strncpy(info_.manufacturingBatch, reinterpret_cast<const char*>(buf),
                    sizeof(info_.manufacturingBatch) - 1U);
            info_.manufacturingBatch[sizeof(info_.manufacturingBatch) - 1U] = '\0';
        }
        uint32_t claimEpoch = 0UL;
        if (kv->getUInt32(kMfgNamespace, kKeyClaimEpoch, claimEpoch)) {
            info_.cloud.claimEpoch = claimEpoch;
        }
    }
}

bool DeviceIdentityService::isValidSerialNumber(const char* serial) {
    if (serial == nullptr) {
        return false;
    }
    const size_t len = strlen(serial);
    if (len < 4U || len > 23U) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(serial[i]);
        if (!isalnum(c) && c != '-' && c != '_') {
            return false;
        }
    }
    return true;
}

bool DeviceIdentityService::provisionManufacturingData(storage::IKeyValueStore* kv,
                                                       const char* serialNumber,
                                                       const char* hardwareRevision,
                                                       const char* batchId,
                                                       bool allowOverwrite) {
    if (kv == nullptr || !isValidSerialNumber(serialNumber)) {
        return false;
    }
    if (!allowOverwrite && strcmp(info_.serialNumber, "UNPROVISIONED") != 0) {
        return false;
    }
    if (kv->putBytes(kMfgNamespace, kKeySerial,
                     reinterpret_cast<const uint8_t*>(serialNumber), strlen(serialNumber)) !=
        storage::StorageResult::SUCCESS) {
        return false;
    }
    strncpy(info_.serialNumber, serialNumber, sizeof(info_.serialNumber) - 1U);
    info_.serialNumber[sizeof(info_.serialNumber) - 1U] = '\0';

    if (hardwareRevision != nullptr && hardwareRevision[0] != '\0') {
        const size_t rLen = strlen(hardwareRevision);
        if (rLen < sizeof(info_.hardwareRevision)) {
            (void)kv->putBytes(kMfgNamespace, kKeyHwRev,
                               reinterpret_cast<const uint8_t*>(hardwareRevision), rLen);
            strncpy(info_.hardwareRevision, hardwareRevision, sizeof(info_.hardwareRevision) - 1U);
            info_.hardwareRevision[sizeof(info_.hardwareRevision) - 1U] = '\0';
        }
    }
    if (batchId != nullptr && batchId[0] != '\0') {
        const size_t bLen = strlen(batchId);
        if (bLen < sizeof(info_.manufacturingBatch)) {
            (void)kv->putBytes(kMfgNamespace, kKeyBatch,
                               reinterpret_cast<const uint8_t*>(batchId), bLen);
            strncpy(info_.manufacturingBatch, batchId, sizeof(info_.manufacturingBatch) - 1U);
            info_.manufacturingBatch[sizeof(info_.manufacturingBatch) - 1U] = '\0';
        }
    }
    return true;
}

bool DeviceIdentityService::setAttestationFingerprint(const char* sha256Hex) {
    if (sha256Hex == nullptr) {
        info_.cloud.attestationFingerprint[0] = '\0';
        return true;
    }
    const size_t len = strlen(sha256Hex);
    if (len != 64U) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        if (!isxdigit(static_cast<unsigned char>(sha256Hex[i]))) {
            return false;
        }
    }
    memcpy(info_.cloud.attestationFingerprint, sha256Hex, 65U);
    return true;
}

void DeviceIdentityService::clearCloudClaim(storage::IKeyValueStore* kv) {
    info_.cloud.claimed = false;
    info_.cloud.claimEpoch += 1UL;
    info_.cloud.cloudRegistrationId[0] = '\0';
    info_.cloudRegistrationId[0] = '\0';
    if (kv != nullptr) {
        kv->putUInt32(kMfgNamespace, kKeyClaimEpoch, info_.cloud.claimEpoch);
    }
}

bool DeviceIdentityService::isValidHostname(const char* hostname) {
    if (hostname == nullptr) {
        return false;
    }
    const size_t len = strlen(hostname);
    if (len < 3U || len > 31U) {
        return false;
    }
    if (!isalnum(static_cast<unsigned char>(hostname[0])) ||
        !isalnum(static_cast<unsigned char>(hostname[len - 1U]))) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(hostname[i]);
        if (!isalnum(c) && c != '-') {
            return false;
        }
    }
    return true;
}

bool DeviceIdentityService::setDeviceName(const char* name) {
    if (name == nullptr) {
        return false;
    }
    const size_t len = strlen(name);
    if (len == 0U || len >= sizeof(info_.deviceName)) {
        return false;
    }
    strncpy(info_.deviceName, name, sizeof(info_.deviceName) - 1U);
    info_.deviceName[sizeof(info_.deviceName) - 1U] = '\0';
    return true;
}

bool DeviceIdentityService::setCustomHostname(const char* hostname) {
    if (!isValidHostname(hostname)) {
        return false;
    }
    const size_t len = strlen(hostname);
    for (size_t i = 0U; i < len && i < sizeof(info_.hostname) - 1U; ++i) {
        info_.hostname[i] = static_cast<char>(tolower(static_cast<unsigned char>(hostname[i])));
    }
    info_.hostname[len < sizeof(info_.hostname) ? len : (sizeof(info_.hostname) - 1U)] = '\0';
    return true;
}

void DeviceIdentityService::resetHostnameToDefault() {
    strncpy(info_.hostname, info_.defaultHostname, sizeof(info_.hostname) - 1U);
    info_.hostname[sizeof(info_.hostname) - 1U] = '\0';
}

}  // namespace identity
}  // namespace tankview
