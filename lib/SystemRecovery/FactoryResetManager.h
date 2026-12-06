#ifndef TANKVIEW_FACTORY_RESET_MANAGER_H
#define TANKVIEW_FACTORY_RESET_MANAGER_H

#include <stdint.h>

#include "AuthenticationManager.h"
#include "DeviceIdentity.h"
#include "NetworkConfigStore.h"
#include "PhysicalAuthorizationService.h"
#include "PumpController.h"
#include "SafetyManager.h"
#include "SecurityAuditService.h"
#include "SensorConfigurationService.h"
#include "StorageManager.h"
#include "TransportSecurityManager.h"

namespace tankview {
namespace storage {

// Granular reset scopes (Phase 17 Section 26).
// Immutable manufacturing identity (tv_mfg) and active critical safety lockouts are ALWAYS preserved.
enum class FactoryResetScope : uint8_t {
    RESET_NETWORK         = 0,  // Wi-Fi STA credentials/hostname only (preserves sensors, auth, history, lockouts)
    RESET_AUTH_RECOVERY   = 1,  // Local user credentials & sessions only (requires PHYS_OP_PASSWORD_RECOVERY)
    RESET_CONFIG          = 2,  // Sensor/tank/pump config -> restores FLOAT_SWITCH default & PumpMode::OFF
    RESET_HISTORICAL_DATA = 3,  // History segments, stats & learned models only
    RESET_OWNERSHIP       = 4,  // Ownership transfer wipe (auth, sessions, BLE bonds, Wi-Fi, AP secret, TLS, cloud claim)
    RESET_FULL_FACTORY    = 5   // Full operational/network/auth/BLE/history reset (preserves tv_mfg + active lockouts)
};

inline const char* factoryResetScopeToStr(FactoryResetScope s) {
    switch (s) {
        case FactoryResetScope::RESET_NETWORK:         return "NETWORK_ONLY";
        case FactoryResetScope::RESET_AUTH_RECOVERY:   return "AUTH_RECOVERY";
        case FactoryResetScope::RESET_CONFIG:          return "CONFIG_ONLY";
        case FactoryResetScope::RESET_HISTORICAL_DATA: return "HISTORICAL_DATA";
        case FactoryResetScope::RESET_OWNERSHIP:       return "OWNERSHIP_RESET";
        case FactoryResetScope::RESET_FULL_FACTORY:    return "FULL_FACTORY_RESET";
        default:                                       return "UNKNOWN";
    }
}

enum class FactoryResetStatus : uint8_t {
    FR_OK = 0,
    FR_PHYSICAL_AUTH_REQUIRED,
    FR_PUMP_NOT_SAFE_OFF,
    FR_STORAGE_ERROR,
    FR_INVALID_SCOPE
};

struct FactoryResetResult {
    bool               ok;
    FactoryResetStatus status;
    FactoryResetScope  scope;
    bool               safetyLockoutPreserved;
    bool               manufacturingIdentityPreserved;
    bool               floatSwitchRestored;
    bool               rebootRecommended;
    const char*        detail;
};

struct FactoryResetDependencies {
    IKeyValueStore*                        kv;
    StorageManager*                        storageManager;
    config::SensorConfigurationService*    sensorConfig;
    network::NetworkConfigStore*           networkStore;
    auth::AuthenticationManager*           authManager;
    auth::PhysicalAuthorizationService*    physicalAuth;
    auth::SecurityAuditService*            auditService;
    auth::TransportSecurityManager*        transportSecurity;
    identity::DeviceIdentityService*       identity;
    pump::PumpController*                  pumpController;
    safety::SafetyManager*                 safetyManager;
    void (*clearBleBondsFn)(void* ctx);
    void* clearBleBondsCtx;
    void (*resetLearnedModelsFn)(void* ctx);
    void* resetLearnedModelsCtx;
};

// Unified, safety-gated granular Factory Reset coordinator (Phase 17 Section 26).
class FactoryResetManager {
public:
    explicit FactoryResetManager(const FactoryResetDependencies& deps);

    // Executes a scoped reset. Sensitive scopes (AUTH_RECOVERY, OWNERSHIP, FULL_FACTORY)
    // require a valid single-use physical challenge unless physicalConfirmedViaGlcd == true.
    FactoryResetResult executeReset(FactoryResetScope scope,
                                    const char* physicalChallenge,
                                    bool physicalConfirmedViaGlcd,
                                    uint32_t actorUserId,
                                    const char* sourceIf);

private:
    bool ensurePumpSafeOff();
    void clearAuxNamespacesForFullReset();

    FactoryResetDependencies deps_;
};

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_FACTORY_RESET_MANAGER_H
