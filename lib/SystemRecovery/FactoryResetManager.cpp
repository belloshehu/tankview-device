#include "FactoryResetManager.h"

#include <string.h>

namespace tankview {
namespace storage {

FactoryResetManager::FactoryResetManager(const FactoryResetDependencies& deps) : deps_(deps) {}

bool FactoryResetManager::ensurePumpSafeOff() {
    if (deps_.pumpController == nullptr) {
        return true;
    }
    if (deps_.pumpController->isRelayCommandedOn()) {
        (void)deps_.pumpController->enterMaintenanceInhibit("factory_reset");
    }
    return !deps_.pumpController->isRelayCommandedOn();
}

void FactoryResetManager::clearAuxNamespacesForFullReset() {
    if (deps_.kv == nullptr || !deps_.kv->isInitialized()) {
        return;
    }
    // Clear prediction/maintenance/migration metadata while strictly preserving tv_mfg & tv_saf!
    deps_.kv->removeKey("tv_pred", "mdl_meta");
    deps_.kv->removeKey("tv_maint", "sched_v1");
    deps_.kv->removeKey("tv_mig", "cfg_bak");
    deps_.kv->removeKey("tv_meta", "sync_seq");
}

FactoryResetResult FactoryResetManager::executeReset(FactoryResetScope scope,
                                                     const char* physicalChallenge,
                                                     bool physicalConfirmedViaGlcd,
                                                     uint32_t actorUserId,
                                                     const char* sourceIf) {
    FactoryResetResult res{};
    res.ok                             = false;
    res.status                         = FactoryResetStatus::FR_INVALID_SCOPE;
    res.scope                          = scope;
    res.safetyLockoutPreserved         = true;
    res.manufacturingIdentityPreserved = true;
    res.floatSwitchRestored            = false;
    res.rebootRecommended              = false;
    res.detail                         = "invalid_scope";

    const char* src = (sourceIf != nullptr) ? sourceIf : "system";
    const bool  hasActiveLockout =
        (deps_.safetyManager != nullptr) &&
        (deps_.safetyManager->isLockoutActive() || deps_.safetyManager->isEmergencyStopped());
    res.safetyLockoutPreserved = hasActiveLockout;

    // 1. Deliberate physical confirmation required for sensitive scopes
    const bool needsPhysical =
        (scope == FactoryResetScope::RESET_AUTH_RECOVERY ||
         scope == FactoryResetScope::RESET_OWNERSHIP ||
         scope == FactoryResetScope::RESET_FULL_FACTORY);

    if (needsPhysical && !physicalConfirmedViaGlcd) {
        if (deps_.physicalAuth == nullptr || physicalChallenge == nullptr ||
            physicalChallenge[0] == '\0') {
            if (deps_.auditService != nullptr) {
                deps_.auditService->recordEvent(auth::SecurityAuditEventType::AUDIT_FACTORY_RESET,
                                                actorUserId, src, false, "physical_auth_missing");
            }
            res.status = FactoryResetStatus::FR_PHYSICAL_AUTH_REQUIRED;
            res.detail = "physical_confirmation_required";
            return res;
        }
        const auth::PhysicalAuthOperation expectedOp =
            (scope == FactoryResetScope::RESET_AUTH_RECOVERY)
                ? auth::PhysicalAuthOperation::PHYS_OP_PASSWORD_RECOVERY
                : (scope == FactoryResetScope::RESET_OWNERSHIP)
                      ? auth::PhysicalAuthOperation::PHYS_OP_OWNERSHIP_TRANSFER
                      : auth::PhysicalAuthOperation::PHYS_OP_FACTORY_RESET;

        if (deps_.physicalAuth->consumeAuthorization(expectedOp, physicalChallenge) !=
            auth::PhysicalAuthVerifyStatus::PVERIFY_OK) {
            if (deps_.auditService != nullptr) {
                deps_.auditService->recordEvent(auth::SecurityAuditEventType::AUDIT_FACTORY_RESET,
                                                actorUserId, src, false, "physical_auth_invalid");
            }
            res.status = FactoryResetStatus::FR_PHYSICAL_AUTH_REQUIRED;
            res.detail = "physical_challenge_invalid";
            return res;
        }
    }

    // 2. Ensure pump is safely OFF before config/full/ownership reset
    if (scope == FactoryResetScope::RESET_CONFIG ||
        scope == FactoryResetScope::RESET_OWNERSHIP ||
        scope == FactoryResetScope::RESET_FULL_FACTORY) {
        if (!ensurePumpSafeOff()) {
            res.status = FactoryResetStatus::FR_PUMP_NOT_SAFE_OFF;
            res.detail = "pump_not_safe_off";
            return res;
        }
    }

    // 3. Execute strictly scoped reset (NEVER wipes tv_mfg immutable identity or active lockouts!)
    switch (scope) {
        case FactoryResetScope::RESET_NETWORK:
            if (deps_.networkStore != nullptr) {
                (void)deps_.networkStore->resetNetworkConfig();
            }
            if (deps_.identity != nullptr) {
                deps_.identity->resetHostnameToDefault();
            }
            res.ok                = true;
            res.status            = FactoryResetStatus::FR_OK;
            res.rebootRecommended = false;
            res.detail            = "network_reset_complete";
            break;

        case FactoryResetScope::RESET_AUTH_RECOVERY:
            if (deps_.authManager != nullptr) {
                (void)deps_.authManager->revokeAllSessions(actorUserId, src);
                (void)deps_.authManager->getUserManager().loadFromStorage();
            }
            if (deps_.kv != nullptr && deps_.kv->isInitialized()) {
                deps_.kv->removeKey("tv_auth", "auth_a");
                deps_.kv->removeKey("tv_auth", "auth_b");
                deps_.kv->removeKey("tv_auth", "auth_init");
            }
            res.ok                = true;
            res.status            = FactoryResetStatus::FR_OK;
            res.rebootRecommended = true;
            res.detail            = "auth_credentials_cleared";
            break;

        case FactoryResetScope::RESET_CONFIG:
            if (deps_.storageManager != nullptr) {
                (void)deps_.storageManager->resetSensorConfiguration();
                (void)deps_.storageManager->resetUserPreferences();
            }
            if (deps_.sensorConfig != nullptr) {
                (void)deps_.sensorConfig->factoryReset();
            }
            res.ok                  = true;
            res.status              = FactoryResetStatus::FR_OK;
            res.floatSwitchRestored = true;
            res.rebootRecommended   = false;
            res.detail              = "config_reset_float_default";
            break;

        case FactoryResetScope::RESET_HISTORICAL_DATA:
            if (deps_.storageManager != nullptr) {
                (void)deps_.storageManager->clearHistoricalRecords();
                (void)deps_.storageManager->resetOperationalStatistics();
            }
            if (deps_.resetLearnedModelsFn != nullptr) {
                deps_.resetLearnedModelsFn(deps_.resetLearnedModelsCtx);
            }
            res.ok                = true;
            res.status            = FactoryResetStatus::FR_OK;
            res.rebootRecommended = false;
            res.detail            = "historical_data_cleared";
            break;

        case FactoryResetScope::RESET_OWNERSHIP:
            if (deps_.authManager != nullptr) {
                (void)deps_.authManager->revokeAllSessions(actorUserId, src);
            }
            if (deps_.clearBleBondsFn != nullptr) {
                deps_.clearBleBondsFn(deps_.clearBleBondsCtx);
            }
            if (deps_.networkStore != nullptr) {
                (void)deps_.networkStore->resetNetworkConfig();
                (void)deps_.networkStore->rotateDeviceApPassword();
            }
            if (deps_.transportSecurity != nullptr) {
                (void)deps_.transportSecurity->clearTlsCredentials();
            }
            if (deps_.identity != nullptr) {
                deps_.identity->clearCloudClaim(deps_.kv);
                deps_.identity->resetHostnameToDefault();
            }
            if (deps_.kv != nullptr && deps_.kv->isInitialized()) {
                deps_.kv->removeKey("tv_meta", "sync_seq");
            }
            res.ok                = true;
            res.status            = FactoryResetStatus::FR_OK;
            res.rebootRecommended = true;
            res.detail            = "ownership_credentials_wiped";
            break;

        case FactoryResetScope::RESET_FULL_FACTORY:
            if (deps_.authManager != nullptr) {
                (void)deps_.authManager->revokeAllSessions(actorUserId, src);
            }
            if (deps_.clearBleBondsFn != nullptr) {
                deps_.clearBleBondsFn(deps_.clearBleBondsCtx);
            }
            if (deps_.networkStore != nullptr) {
                (void)deps_.networkStore->resetNetworkConfig();
                (void)deps_.networkStore->rotateDeviceApPassword();
            }
            if (deps_.transportSecurity != nullptr) {
                (void)deps_.transportSecurity->clearTlsCredentials();
            }
            if (deps_.kv != nullptr && deps_.kv->isInitialized()) {
                deps_.kv->removeKey("tv_auth", "auth_a");
                deps_.kv->removeKey("tv_auth", "auth_b");
                deps_.kv->removeKey("tv_auth", "auth_init");
            }
            if (deps_.storageManager != nullptr) {
                (void)deps_.storageManager->fullFactoryReset(hasActiveLockout);
            }
            if (deps_.sensorConfig != nullptr) {
                (void)deps_.sensorConfig->factoryReset();
            }
            if (deps_.resetLearnedModelsFn != nullptr) {
                deps_.resetLearnedModelsFn(deps_.resetLearnedModelsCtx);
            }
            clearAuxNamespacesForFullReset();
            if (deps_.identity != nullptr) {
                deps_.identity->clearCloudClaim(deps_.kv);
                deps_.identity->resetHostnameToDefault();
            }
            res.ok                  = true;
            res.status              = FactoryResetStatus::FR_OK;
            res.floatSwitchRestored = true;
            res.rebootRecommended   = true;
            res.detail              = hasActiveLockout ? "full_reset_lockout_preserved"
                                                       : "full_factory_reset_complete";
            break;

        default:
            return res;
    }

    if (deps_.auditService != nullptr) {
        deps_.auditService->recordEvent(auth::SecurityAuditEventType::AUDIT_FACTORY_RESET,
                                        actorUserId, src, res.ok, factoryResetScopeToStr(scope),
                                        true);
    }
    return res;
}

}  // namespace storage
}  // namespace tankview
