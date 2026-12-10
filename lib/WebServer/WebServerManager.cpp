#include "WebServerManager.h"

#include "ApiRouter.h"
#include "CommandGateway.h"
#include "DeviceIdentity.h"
#include "MdnsService.h"
#include "ProvisioningManager.h"
#include "StaticFileServer.h"
#include "TaskDiagnostics.h"
#include "TelemetryService.h"
#include "WiFiManager.h"
#include "version.h"

namespace tankview {
namespace webserver {

WebServerManager::WebServerManager(IHttpTransport& transport, api::ApiRouter& apiRouter,
                                   staticfiles::StaticFileServer& staticServer,
                                   ws::WebSocketManager& wsManager,
                                   telemetry::TelemetryService& telemetryService,
                                   commands::CommandGateway& commandGateway,
                                   const network::WiFiManager& wifiManager,
                                   const provisioning::ProvisioningManager* provManager,
                                   network::MdnsService* mdnsService,
                                   const identity::DeviceIdentityService* identity)
    : transport_(transport),
      apiRouter_(apiRouter),
      staticServer_(staticServer),
      wsManager_(wsManager),
      telemetry_(telemetryService),
      cmdGateway_(commandGateway),
      wifi_(wifiManager),
      prov_(provManager),
      mdns_(mdnsService),
      identity_(identity),
      authManager_(nullptr),
      port_(app_config::HTTP_SERVER_PORT),
      initFailed_(false),
      mdnsHttpAdvertised_(false),
      startRetryCooldownTicks_(0U),
      startCount_(0UL),
      stopCount_(0UL) {
    wsManager_.attachFrameSink(&transport_);
}

bool WebServerManager::shouldServerRun() const {
    // Mutually exclusive port-80 handoff: CaptivePortal owns port 80 during active provisioning!
    if (prov_ != nullptr && prov_->isActive()) {
        return false;
    }
    const network::NetworkState ns = wifi_.getState();
    if (ns == network::NetworkState::NET_DISABLED ||
        ns == network::NetworkState::NET_INITIALIZING) {
        return false;
    }
    const bool staReady = (wifi_.getStaState() == network::StaLinkState::STA_CONNECTED);
    const bool apReady  = (wifi_.getApState() == network::ApLinkState::AP_LOCAL_ACTIVE);
    return staReady || apReady;
}

void WebServerManager::tick(const tasks::MulticoreDiagnosticsSnapshot* mcDiag) {
    const bool wantRun = shouldServerRun();

    if (wantRun && !transport_.isRunning()) {
        if (startRetryCooldownTicks_ > 0U) {
            --startRetryCooldownTicks_;
        } else {
            HttpTransportHandlers h{&apiRouter_, &staticServer_, &wsManager_, &telemetry_};
            if (transport_.start(port_, h)) {
                initFailed_              = false;
                startRetryCooldownTicks_ = 0U;
                ++startCount_;
            } else {
                // Non-fatal: back off ~3 s (30 x 100 ms ticks) to avoid heap thrashing!
                initFailed_              = true;
                startRetryCooldownTicks_ = 30U;
            }
        }
    } else if (!wantRun) {
        startRetryCooldownTicks_ = 0U;
        if (transport_.isRunning()) {
            wsManager_.disconnectAll();
            transport_.stop();
            mdnsHttpAdvertised_ = false;
            ++stopCount_;
        }
    }

    // Advertise _https._tcp (port 443) when TLS is active, or _http._tcp otherwise
    if (transport_.isRunning() && mdns_ != nullptr && mdns_->isActive() && !mdnsHttpAdvertised_) {
        (void)identity_;
        const bool tlsOn = transport_.isTlsActive();
        const uint16_t advPort = (tlsOn && port_ == 80U) ? 443U : port_;
        mdns_->advertiseHttpService(advPort, tlsOn);
        mdnsHttpAdvertised_ = true;
    } else if (!transport_.isRunning()) {
        mdnsHttpAdvertised_ = false;
    }

    // Always expire stale queued commands & revalidate live sessions even while server is stopped
    cmdGateway_.expireStaleCommands();
    if (authManager_ != nullptr) {
        cmdGateway_.revalidatePendingAuthorizations(authManager_);
    }

    // Refresh thread-safe telemetry snapshots & publish coalesced WS frames if running
    const telemetry::TelemetryPublishMask mask = telemetry_.refresh(mcDiag);
#if ENABLE_WEBSOCKET
    const telemetry::AggregatedTelemetrySnapshot snap = telemetry_.getSnapshot();

    if (transport_.isRunning()) {
        wsManager_.publishTelemetryMask(snap, mask);

        commands::CommandResultRecord cmdRes{};
        while (cmdGateway_.popPendingResultBroadcast(cmdRes)) {
            wsManager_.publishCommandResult(cmdRes, snap);
        }

        wsManager_.tick(snap);
    }
#else
    (void)mask;
#endif
}

void WebServerManager::forceStop() {
    if (transport_.isRunning()) {
        wsManager_.disconnectAll();
        transport_.stop();
        mdnsHttpAdvertised_ = false;
        ++stopCount_;
    }
}

WebServerDiagnostics WebServerManager::getDiagnostics() const {
    WebServerDiagnostics d{};
    d.running                  = transport_.isRunning();
    d.initFailed               = initFailed_;
    d.suspendedForProvisioning = (prov_ != nullptr && prov_->isActive());
    d.port                     = port_;
    d.startCount               = startCount_;
    d.stopCount                = stopCount_;
    d.httpRequestCount         = transport_.getHttpRequestCount();
    d.apiValidationErrors      = apiRouter_.getValidationErrors();
    d.wsStats                  = wsManager_.getStats();
    return d;
}

}  // namespace webserver
}  // namespace tankview
