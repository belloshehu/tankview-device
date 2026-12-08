#include "FirmwareManifestValidator.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "version.h"

namespace tankview {
namespace ota {

namespace {

bool extractJsonStr(const char* json, const char* key, char* out, size_t outCap) {
    if (json == nullptr || key == nullptr || out == nullptr || outCap == 0U) {
        return false;
    }
    char needle[40];
    const size_t kLen = strlen(key);
    if (kLen + 3U >= sizeof(needle)) {
        return false;
    }
    needle[0] = '"';
    memcpy(needle + 1U, key, kLen);
    needle[1U + kLen] = '"';
    needle[2U + kLen] = '\0';

    const char* p = strstr(json, needle);
    if (p == nullptr) {
        return false;
    }
    p += strlen(needle);
    while (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n') {
        ++p;
    }
    if (*p != '"') {
        return false;
    }
    ++p;
    size_t i = 0U;
    while (*p != '\0' && *p != '"' && i + 1U < outCap) {
        if (*p == '\\' && *(p + 1U) != '\0') {
            ++p;
        }
        out[i++] = *p++;
    }
    out[i] = '\0';
    return (*p == '"');
}

bool extractJsonU32(const char* json, const char* key, uint32_t& outVal) {
    if (json == nullptr || key == nullptr) {
        return false;
    }
    char needle[40];
    const size_t kLen = strlen(key);
    if (kLen + 3U >= sizeof(needle)) {
        return false;
    }
    needle[0] = '"';
    memcpy(needle + 1U, key, kLen);
    needle[1U + kLen] = '"';
    needle[2U + kLen] = '\0';

    const char* p = strstr(json, needle);
    if (p == nullptr) {
        return false;
    }
    p += strlen(needle);
    while (*p == ' ' || *p == '\t' || *p == ':' || *p == '\r' || *p == '\n') {
        ++p;
    }
    if (*p < '0' || *p > '9') {
        return false;
    }
    char* endPtr = nullptr;
    const unsigned long v = strtoul(p, &endPtr, 10);
    if (endPtr == p) {
        return false;
    }
    outVal = static_cast<uint32_t>(v);
    return true;
}

}  // namespace

FirmwareManifestValidator::FirmwareManifestValidator(storage::IKeyValueStore* kv)
    : kv_(kv), minSecFloor_(FW_SECURITY_VERSION) {}

void FirmwareManifestValidator::loadSecurityFloor() {
    minSecFloor_ = FW_SECURITY_VERSION;
    if (kv_ != nullptr && kv_->isInitialized()) {
        uint32_t stored = 0UL;
        if (kv_->getUInt32(kOtaNamespace, kKeyMinSecVersion, stored) && stored > minSecFloor_) {
            minSecFloor_ = stored;
        }
    }
}

bool FirmwareManifestValidator::updateSecurityFloor(uint32_t newFloor) {
    if (newFloor < minSecFloor_) {
        return false;
    }
    minSecFloor_ = newFloor;
    if (kv_ != nullptr && kv_->isInitialized()) {
        return kv_->putUInt32(kOtaNamespace, kKeyMinSecVersion, minSecFloor_) ==
               storage::StorageResult::SUCCESS;
    }
    return true;
}

bool FirmwareManifestValidator::isValidSha256Hex(const char* hex) {
    if (hex == nullptr || strlen(hex) != 64U) {
        return false;
    }
    for (size_t i = 0U; i < 64U; ++i) {
        if (!isxdigit(static_cast<unsigned char>(hex[i]))) {
            return false;
        }
    }
    return true;
}

bool FirmwareManifestValidator::parseManifestJson(const char* json, size_t len,
                                                  FirmwareReleaseManifest& out) {
    memset(&out, 0, sizeof(out));
    if (json == nullptr || len < 32U) {
        return false;
    }
    uint32_t mv = 0UL, minBl = 0UL, cfgSch = 0UL, stgSch = 0UL;
    if (!extractJsonU32(json, "manifestVersion", mv) ||
        !extractJsonStr(json, "productId", out.productId, sizeof(out.productId)) ||
        !extractJsonStr(json, "hardwareCompat", out.hardwareCompat, sizeof(out.hardwareCompat)) ||
        !extractJsonStr(json, "firmwareVersion", out.firmwareVersion, sizeof(out.firmwareVersion)) ||
        !extractJsonStr(json, "buildId", out.buildId, sizeof(out.buildId)) ||
        !extractJsonU32(json, "imageSizeBytes", out.imageSizeBytes) ||
        !extractJsonStr(json, "imageSha256", out.imageSha256, sizeof(out.imageSha256)) ||
        !extractJsonStr(json, "signatureBase64", out.signatureBase64, sizeof(out.signatureBase64)) ||
        !extractJsonU32(json, "minSecurityVersion", out.minSecurityVersion)) {
        return false;
    }
    out.manifestVersion = static_cast<uint8_t>(mv);
    (void)extractJsonStr(json, "signatureAlgorithm", out.signatureAlgorithm,
                         sizeof(out.signatureAlgorithm));
    (void)extractJsonStr(json, "signingKeyId", out.signingKeyId, sizeof(out.signingKeyId));
    (void)extractJsonStr(json, "releaseChannel", out.releaseChannel, sizeof(out.releaseChannel));
    (void)extractJsonStr(json, "releaseNotesId", out.releaseNotesId, sizeof(out.releaseNotesId));
    out.minBootloaderVersion = extractJsonU32(json, "minBootloaderVersion", minBl)
                                   ? static_cast<uint16_t>(minBl)
                                   : 1U;
    out.configSchemaVersion  = extractJsonU32(json, "configSchemaVersion", cfgSch)
                                   ? static_cast<uint16_t>(cfgSch)
                                   : FW_CONFIG_SCHEMA_VERSION;
    out.storageSchemaVersion = extractJsonU32(json, "storageSchemaVersion", stgSch)
                                   ? static_cast<uint16_t>(stgSch)
                                   : FW_STORAGE_SCHEMA_VERSION;
    return true;
}

ManifestValidationResult FirmwareManifestValidator::validate(
    const FirmwareReleaseManifest& m, uint32_t targetSlotCapacityBytes, bool productionBuild,
    bool allowAuthorizedRecoveryDowngrade) const {
    if (m.manifestVersion != 1U) {
        return {false, FirmwareUpdateError::ERR_MANIFEST_INVALID, "unsupported_manifest_version"};
    }
    if (strcmp(m.productId, FW_PRODUCT_ID) != 0) {
        return {false, FirmwareUpdateError::ERR_INCOMPATIBLE_PRODUCT, "product_id_mismatch"};
    }
    if (strcmp(m.hardwareCompat, FW_HW_REV_COMPAT) != 0) {
        return {false, FirmwareUpdateError::ERR_INCOMPATIBLE_HARDWARE, "hardware_rev_mismatch"};
    }
    if (m.firmwareVersion[0] == '\0' || m.buildId[0] == '\0' || m.signatureBase64[0] == '\0') {
        return {false, FirmwareUpdateError::ERR_MANIFEST_INVALID, "missing_required_fields"};
    }
    if (!isValidSha256Hex(m.imageSha256)) {
        return {false, FirmwareUpdateError::ERR_MANIFEST_INVALID, "invalid_sha256_hex"};
    }
    if (m.imageSizeBytes < 4096UL || m.imageSizeBytes > targetSlotCapacityBytes) {
        return {false, FirmwareUpdateError::ERR_IMAGE_TOO_LARGE, "image_size_out_of_bounds"};
    }
    if (m.minBootloaderVersion > FW_MIN_BOOTLOADER_VERSION) {
        return {false, FirmwareUpdateError::ERR_SCHEMA_INCOMPATIBLE, "bootloader_too_old"};
    }
    if (m.configSchemaVersion == 0U || m.storageSchemaVersion == 0U) {
        return {false, FirmwareUpdateError::ERR_SCHEMA_INCOMPATIBLE, "invalid_schema_version"};
    }
    // Production builds MUST reject dev/hwtest/staging release channels
    if (productionBuild &&
        strcmp(m.releaseChannel, "prod") != 0 &&
        strcmp(m.releaseChannel, "prod-wifi") != 0 &&
        strcmp(m.releaseChannel, "prod-connected") != 0) {
        return {false, FirmwareUpdateError::ERR_CHANNEL_REJECTED, "non_prod_channel_rejected"};
    }
    // Software anti-downgrade check: security version must never drop below floor
    if (m.minSecurityVersion < minSecFloor_) {
        return {false, FirmwareUpdateError::ERR_DOWNGRADE_BLOCKED, "security_version_downgrade"};
    }
    (void)allowAuthorizedRecoveryDowngrade;
    return {true, FirmwareUpdateError::ERR_NONE, "manifest_valid"};
}

}  // namespace ota
}  // namespace tankview
