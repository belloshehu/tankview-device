#ifndef TANKVIEW_WEB_SERVER_MANAGER_H
#define TANKVIEW_WEB_SERVER_MANAGER_H

#include <stdint.h>

#include "IHttpTransport.h"
#include "WebSocketManager.h"
#include "app_config.h"

namespace tankview {
namespace api { class ApiRouter; }
namespace staticfiles { class StaticFileServer; }
namespace telemetry { class TelemetryService; }
namespace commands { class CommandGateway; }
namespace network {
class WiFiManager;
class MdnsService;
}
namespace provisioning { class ProvisioningManager; }
namespace identity { class DeviceIdentityService; }
namespace tasks { struct MulticoreDiagnosticsSnapshot; }
namespace auth { class AuthenticationManager; }

namespace webserver {

struct WebServerDiagnostics {
    bool              running;
    bool              initFailed;
    bool              suspendedForProvisioning;
    uint16_t          port;
    uint32_t          startCount;
    uint32_t          stopCount;
    uint32_t          httpRequestCount;
    uint32_t          apiValidationErrors;
    ws::WsServerStats wsStats;
};

class WebServerManager {
public:
    WebServerManager(IHttpTransport& transport, api::ApiRouter& apiRouter,
                     staticfiles::StaticFileServer& staticServer, ws::WebSocketManager& wsManager,
                     telemetry::TelemetryService& telemetryService,
                     commands::CommandGateway& commandGateway,
                     const network::WiFiManager& wifiManager,
                     const provisioning::ProvisioningManager* provManager = nullptr,
                     network::MdnsService* mdnsService                    = nullptr,
                     const identity::DeviceIdentityService* identity      = nullptr);

    void setPort(uint16_t port) { port_ = port; }
    void attachAuthenticationManager(auth::AuthenticationManager* authManager) {
        authManager_ = authManager;
    }

    void tick(const tasks::MulticoreDiagnosticsSnapshot* mcDiag = nullptr);

    void forceStop();
    bool isRunning() const { return transport_.isRunning(); }
    WebServerDiagnostics getDiagnostics() const;

private:
    bool shouldServerRun() const;

    IHttpTransport&                          transport_;
    api::ApiRouter&                          apiRouter_;
    staticfiles::StaticFileServer&           staticServer_;
    ws::WebSocketManager&                    wsManager_;
    telemetry::TelemetryService&             telemetry_;
    commands::CommandGateway&                cmdGateway_;
    const network::WiFiManager&              wifi_;
    const provisioning::ProvisioningManager* prov_;
    network::MdnsService*                    mdns_;
    const identity::DeviceIdentityService*   identity_;
    auth::AuthenticationManager*             authManager_;

    uint16_t                                 port_;
    bool                                     initFailed_;
    bool                                     mdnsHttpAdvertised_;
    uint8_t                                  startRetryCooldownTicks_;
    uint32_t                                 startCount_;
    uint32_t                                 stopCount_;
};

}  // namespace webserver
}  // namespace tankview

#endif  // TANKVIEW_WEB_SERVER_MANAGER_H
