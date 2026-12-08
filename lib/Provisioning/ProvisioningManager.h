#ifndef TANKVIEW_PROVISIONING_MANAGER_H
#define TANKVIEW_PROVISIONING_MANAGER_H

#include <stddef.h>
#include <stdint.h>

#include "DeviceIdentity.h"
#include "HalInterfaces.h"
#include "NetworkConfigStore.h"
#include "ProvisioningSession.h"
#include "WiFiManager.h"

namespace tankview {
namespace provisioning {

enum class ProvisioningStage : uint8_t {
    PROV_INACTIVE = 0,
    PROV_AWAITING_USER,
    PROV_VERIFYING_STA,
    PROV_SUCCEEDED,
    PROV_FAILED
};

inline const char* provisioningStageToStr(ProvisioningStage s) {
    switch (s) {
        case ProvisioningStage::PROV_INACTIVE:
            return "INACTIVE";
        case ProvisioningStage::PROV_AWAITING_USER:
            return "READY";
        case ProvisioningStage::PROV_VERIFYING_STA:
            return "VERIFYING";
        case ProvisioningStage::PROV_SUCCEEDED:
            return "CONNECTED";
        case ProvisioningStage::PROV_FAILED:
            return "FAILED";
        default:
            return "UNKNOWN";
    }
}

enum class ProvisioningRequestStatus : uint8_t {
    REQ_OK = 0,
    REQ_UNAUTHORIZED,
    REQ_RATE_LIMITED,
    REQ_INVALID_INPUT,
    REQ_NOT_ACTIVE,
    REQ_BUSY,
    REQ_FAILED
};

// Orchestrates the 12-step secure device provisioning workflow (Phase 8 Sections 8, 9 & 25).
// - Verifies candidate STA credentials asynchronously BEFORE committing to dual-slot NVS!
// - Preserves previous valid credentials if connection verification fails.
// - Never exposes pump activation endpoints or prints passwords to Serial/logs.
class ProvisioningManager {
public:
    ProvisioningManager(network::WiFiManager& wifiManager, network::NetworkConfigStore& configStore,
                        const identity::DeviceIdentityService& identity, const hal::IClock& clock);

    bool startProvisioning();
    void stopProvisioning(bool preserveConnectedSta = false);
    void tick();

    // Portal request handlers (token-authorized & rate-limited)
    ProvisioningRequestStatus submitCredentials(const char* token, const char* ssid,
                                                const char* password);
    ProvisioningRequestStatus triggerScan(const char* token);
    ProvisioningRequestStatus cancelProvisioning(const char* token);
    ProvisioningRequestStatus switchToLocalApDashboard(const char* token);
    ProvisioningRequestStatus requestNetworkReset(const char* token, bool confirmed);

    bool isActive() const { return session_.isActive(); }
    ProvisioningStage getStage() const { return stage_; }
    uint32_t getRemainingSec() const { return session_.getRemainingSec(clock_.millis()); }
    const char* getSessionToken() const { return session_.getSessionToken(); }
    const char* getLastFailureReason() const { return failureReason_; }
    const char* getDeviceApSsid() const { return identity_.getApSsid(); }

    // ONLY for rendering on the dedicated GLCD Provisioning Active screen while active!
    bool getActiveApPasswordForGlcd(char* outBuf, size_t maxLen) const;

    const ProvisioningSession& getSession() const { return session_; }

private:
    network::WiFiManager&                  wifi_;
    network::NetworkConfigStore&           store_;
    const identity::DeviceIdentityService& identity_;
    const hal::IClock&                     clock_;

    ProvisioningSession                    session_;
    ProvisioningStage                      stage_;
    hal::TimeMs                            graceExitAtMs_;
    char                                   activeApPassword_[16];
    char                                   pendingSsid_[33];
    char                                   pendingPassword_[65];
    char                                   failureReason_[32];
};

}  // namespace provisioning
}  // namespace tankview

#endif  // TANKVIEW_PROVISIONING_MANAGER_H
