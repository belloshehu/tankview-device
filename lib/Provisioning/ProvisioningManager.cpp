#include "ProvisioningManager.h"

#include <stdio.h>
#include <string.h>

namespace tankview {
namespace provisioning {

ProvisioningManager::ProvisioningManager(network::WiFiManager& wifiManager,
                                         network::NetworkConfigStore& configStore,
                                         const identity::DeviceIdentityService& identity,
                                         const hal::IClock& clock)
    : wifi_(wifiManager),
      store_(configStore),
      identity_(identity),
      clock_(clock),
      session_(),
      stage_(ProvisioningStage::PROV_INACTIVE),
      graceExitAtMs_(0UL) {
    memset(activeApPassword_, 0, sizeof(activeApPassword_));
    memset(pendingSsid_, 0, sizeof(pendingSsid_));
    memset(pendingPassword_, 0, sizeof(pendingPassword_));
    memset(failureReason_, 0, sizeof(failureReason_));
}

bool ProvisioningManager::startProvisioning() {
    const hal::TimeMs nowMs = clock_.millis();
    store_.getOrCreateDeviceApPassword(activeApPassword_, sizeof(activeApPassword_));

    if (!wifi_.enterProvisioningAp(activeApPassword_)) {
        memset(activeApPassword_, 0, sizeof(activeApPassword_));
        return false;
    }

    const network::NetworkConfiguration& cfg = wifi_.getConfig();
    session_.begin(nowMs, cfg.provisioningTimeoutSec, cfg.provisioningIdleTimeoutSec);
    stage_            = ProvisioningStage::PROV_AWAITING_USER;
    graceExitAtMs_    = 0UL;
    failureReason_[0] = '\0';
    wifi_.setProvisioningRemainingSec(session_.getRemainingSec(nowMs));
    wifi_.requestAsyncScan();
    return true;
}

void ProvisioningManager::stopProvisioning(bool preserveConnectedSta) {
    session_.end();
    stage_         = ProvisioningStage::PROV_INACTIVE;
    graceExitAtMs_ = 0UL;
    memset(activeApPassword_, 0, sizeof(activeApPassword_));
    memset(pendingSsid_, 0, sizeof(pendingSsid_));
    memset(pendingPassword_, 0, sizeof(pendingPassword_));
    wifi_.exitProvisioningAp(preserveConnectedSta);
}

void ProvisioningManager::tick() {
    if (!session_.isActive()) {
        return;
    }
    const hal::TimeMs nowMs = clock_.millis();

    if (stage_ == ProvisioningStage::PROV_VERIFYING_STA) {
        if (wifi_.didCandidateTestSucceed()) {
            // Verify-before-commit: ONLY persist credentials after confirmed STA IP!
            if (wifi_.commitCandidateCredentials(pendingSsid_, pendingPassword_)) {
                stage_            = ProvisioningStage::PROV_SUCCEEDED;
                failureReason_[0] = '\0';
                // Keep portal alive 15 s so browser receives connection confirmation & IP
                graceExitAtMs_ = nowMs + 15000UL;
            } else {
                stage_ = ProvisioningStage::PROV_FAILED;
                strncpy(failureReason_, "nvs_save_failed", sizeof(failureReason_) - 1U);
            }
            memset(pendingPassword_, 0, sizeof(pendingPassword_));
        } else if (wifi_.didCandidateTestFail()) {
            // Preserve previous working credentials untouched!
            stage_ = ProvisioningStage::PROV_FAILED;
            snprintf(failureReason_, sizeof(failureReason_), "%s",
                     network::disconnectReasonToStr(wifi_.getLastDisconnectReason()));
            memset(pendingPassword_, 0, sizeof(pendingPassword_));
        }
    } else if (stage_ == ProvisioningStage::PROV_SUCCEEDED && graceExitAtMs_ != 0UL &&
               static_cast<int32_t>(nowMs - graceExitAtMs_) >= 0) {
        stopProvisioning(true /* preserveConnectedSta */);
        return;
    }

    if (session_.isExpired(nowMs)) {
        const bool preserveSta =
            (stage_ == ProvisioningStage::PROV_SUCCEEDED) ||
            (wifi_.getStaState() == network::StaLinkState::STA_CONNECTED &&
             wifi_.getConfig().hasStaCredentials && !wifi_.isCandidateTestInProgress());
        stopProvisioning(preserveSta);
        return;
    }

    wifi_.setProvisioningRemainingSec(session_.getRemainingSec(nowMs));
}

ProvisioningRequestStatus ProvisioningManager::submitCredentials(const char* token,
                                                                 const char* ssid,
                                                                 const char* password) {
    if (!session_.isActive()) {
        return ProvisioningRequestStatus::REQ_NOT_ACTIVE;
    }
    bool rateLimited = false;
    if (!session_.validateAuthorizedRequest(token, clock_.millis(), rateLimited)) {
        return rateLimited ? ProvisioningRequestStatus::REQ_RATE_LIMITED
                           : ProvisioningRequestStatus::REQ_UNAUTHORIZED;
    }
    if (stage_ == ProvisioningStage::PROV_VERIFYING_STA) {
        return ProvisioningRequestStatus::REQ_BUSY;
    }
    if (!network::NetworkConfigStore::validateStaCredentials(ssid, password)) {
        strncpy(failureReason_, "invalid_ssid_or_pass", sizeof(failureReason_) - 1U);
        return ProvisioningRequestStatus::REQ_INVALID_INPUT;
    }

    strncpy(pendingSsid_, ssid, sizeof(pendingSsid_) - 1U);
    pendingSsid_[sizeof(pendingSsid_) - 1U] = '\0';
    strncpy(pendingPassword_, password, sizeof(pendingPassword_) - 1U);
    pendingPassword_[sizeof(pendingPassword_) - 1U] = '\0';

    if (!wifi_.beginCandidateStaTest(pendingSsid_, pendingPassword_)) {
        memset(pendingPassword_, 0, sizeof(pendingPassword_));
        strncpy(failureReason_, "sta_start_failed", sizeof(failureReason_) - 1U);
        return ProvisioningRequestStatus::REQ_FAILED;
    }

    stage_            = ProvisioningStage::PROV_VERIFYING_STA;
    failureReason_[0] = '\0';
    return ProvisioningRequestStatus::REQ_OK;
}

ProvisioningRequestStatus ProvisioningManager::triggerScan(const char* token) {
    if (!session_.isActive()) {
        return ProvisioningRequestStatus::REQ_NOT_ACTIVE;
    }
    bool rateLimited = false;
    if (!session_.validateAuthorizedRequest(token, clock_.millis(), rateLimited)) {
        return rateLimited ? ProvisioningRequestStatus::REQ_RATE_LIMITED
                           : ProvisioningRequestStatus::REQ_UNAUTHORIZED;
    }
    const network::NetworkCommandResult res = wifi_.requestAsyncScan();
    if (res.code == network::NetworkCommandResultCode::RES_REJECTED_RATE_LIMITED) {
        return ProvisioningRequestStatus::REQ_RATE_LIMITED;
    }
    return (res.code == network::NetworkCommandResultCode::RES_ACCEPTED)
               ? ProvisioningRequestStatus::REQ_OK
               : ProvisioningRequestStatus::REQ_FAILED;
}

ProvisioningRequestStatus ProvisioningManager::cancelProvisioning(const char* token) {
    if (!session_.isActive()) {
        return ProvisioningRequestStatus::REQ_NOT_ACTIVE;
    }
    bool rateLimited = false;
    if (!session_.validateAuthorizedRequest(token, clock_.millis(), rateLimited)) {
        return rateLimited ? ProvisioningRequestStatus::REQ_RATE_LIMITED
                           : ProvisioningRequestStatus::REQ_UNAUTHORIZED;
    }
    const bool preserveSta =
        (stage_ == ProvisioningStage::PROV_SUCCEEDED) ||
        (wifi_.getStaState() == network::StaLinkState::STA_CONNECTED &&
         wifi_.getConfig().hasStaCredentials && !wifi_.isCandidateTestInProgress());
    stopProvisioning(preserveSta);
    return ProvisioningRequestStatus::REQ_OK;
}

ProvisioningRequestStatus ProvisioningManager::switchToLocalApDashboard(const char* token) {
    if (!session_.isActive()) {
        return ProvisioningRequestStatus::REQ_NOT_ACTIVE;
    }
    bool rateLimited = false;
    if (!session_.validateAuthorizedRequest(token, clock_.millis(), rateLimited)) {
        return rateLimited ? ProvisioningRequestStatus::REQ_RATE_LIMITED
                           : ProvisioningRequestStatus::REQ_UNAUTHORIZED;
    }
    if (!wifi_.enableLocalAccessPointMode()) {
        return ProvisioningRequestStatus::REQ_FAILED;
    }
    // End provisioning session while keeping SoftAP alive so WebServerManager takes over 192.168.4.1
    session_.end();
    stage_         = ProvisioningStage::PROV_INACTIVE;
    graceExitAtMs_ = 0UL;
    memset(activeApPassword_, 0, sizeof(activeApPassword_));
    memset(pendingSsid_, 0, sizeof(pendingSsid_));
    memset(pendingPassword_, 0, sizeof(pendingPassword_));
    return ProvisioningRequestStatus::REQ_OK;
}

ProvisioningRequestStatus ProvisioningManager::requestNetworkReset(const char* token,
                                                                   bool confirmed) {
    if (!session_.isActive()) {
        return ProvisioningRequestStatus::REQ_NOT_ACTIVE;
    }
    bool rateLimited = false;
    if (!session_.validateAuthorizedRequest(token, clock_.millis(), rateLimited)) {
        return rateLimited ? ProvisioningRequestStatus::REQ_RATE_LIMITED
                           : ProvisioningRequestStatus::REQ_UNAUTHORIZED;
    }
    if (!confirmed) {
        return ProvisioningRequestStatus::REQ_INVALID_INPUT;
    }
    wifi_.resetNetworkConfiguration();
    return ProvisioningRequestStatus::REQ_OK;
}

bool ProvisioningManager::getActiveApPasswordForGlcd(char* outBuf, size_t maxLen) const {
    if (!session_.isActive() || outBuf == nullptr || maxLen < 11U ||
        activeApPassword_[0] == '\0') {
        return false;
    }
    strncpy(outBuf, activeApPassword_, maxLen - 1U);
    outBuf[maxLen - 1U] = '\0';
    return true;
}

}  // namespace provisioning
}  // namespace tankview
