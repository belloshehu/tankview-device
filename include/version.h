#ifndef TANKVIEW_VERSION_H
#define TANKVIEW_VERSION_H

#include <stdint.h>

#ifndef TANKVIEW_GIT_COMMIT_STR
#define TANKVIEW_GIT_COMMIT_STR "unknown"
#endif

#ifndef TANKVIEW_BUILD_ID_STR
#define TANKVIEW_BUILD_ID_STR "local"
#endif

#ifndef TANKVIEW_RELEASE_CHANNEL
#define TANKVIEW_RELEASE_CHANNEL "dev"
#endif

namespace tankview {

constexpr uint8_t FW_VERSION_MAJOR            = 2U;
constexpr uint8_t FW_VERSION_MINOR            = 0U;
constexpr uint8_t FW_VERSION_PATCH            = 0U;

// Monotonic software security version for OTA downgrade protection (distinct from eFuse anti-rollback).
constexpr uint32_t FW_SECURITY_VERSION        = 1UL;
constexpr uint16_t FW_MIN_BOOTLOADER_VERSION  = 1U;
constexpr uint16_t FW_CONFIG_SCHEMA_VERSION   = 2U;
constexpr uint16_t FW_STORAGE_SCHEMA_VERSION  = 1U;
constexpr uint8_t  FW_BLE_PROTOCOL_VERSION    = 1U;

constexpr const char* FW_VERSION_STRING       = "2.0.0-p17";
constexpr const char* FW_PRODUCT_ID           = "tankview-2.0";
constexpr const char* FW_PRODUCT_NAME         = "TankView 2.0";
constexpr const char* FW_VENDOR_NAME          = "Sightek Nigeria Limited";
constexpr const char* FW_HW_REV_COMPAT        = "V2";
constexpr const char* FW_PHASE_LABEL          = "Phase 17 Security Hardening & OTA Preparation";
constexpr const char* API_VERSION_STR         = "1";
constexpr const char* FW_RELEASE_CHANNEL      = TANKVIEW_RELEASE_CHANNEL;
constexpr const char* FW_GIT_COMMIT           = TANKVIEW_GIT_COMMIT_STR;
constexpr const char* FW_BUILD_ID             = TANKVIEW_BUILD_ID_STR;

}  // namespace tankview

#endif  // TANKVIEW_VERSION_H
