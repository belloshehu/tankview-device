#ifndef TANKVIEW_CAPTIVE_PORTAL_H
#define TANKVIEW_CAPTIVE_PORTAL_H

#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <DNSServer.h>
#include <esp_http_server.h>
#endif

#include "DeviceIdentity.h"
#include "ProvisioningManager.h"
#include "WiFiManager.h"

namespace tankview {
namespace provisioning {

// Lightweight, zero-framework Captive Portal & Provisioning HTTP Server (Phase 8 Section 10).
// - Uses ESP-IDF native esp_http_server (reusable architecture for Phase 9!) + UDP:53 DNSServer.
// - Exposes ONLY provisioning endpoints (ZERO pump activation or control endpoints!).
// - Transport limitation documented in docs/network-security.md: local AP HTTP is confined
//   strictly to the WPA2-protected, time-limited provisioning AP (192.168.4.1).
class CaptivePortal {
public:
    CaptivePortal(ProvisioningManager& provMgr, network::WiFiManager& wifiMgr,
                  const identity::DeviceIdentityService& identity);
    ~CaptivePortal();

    bool start();
    void stop();
    void tick();
    bool isRunning() const { return running_; }

    // Host-testable static response builders & form parser (zero heap allocation!)
    size_t renderPortalHtml(char* outBuf, size_t maxLen) const;
    size_t renderStatusJson(char* outBuf, size_t maxLen) const;
    size_t renderScanJson(char* outBuf, size_t maxLen) const;

    // Validates and handles a URL-encoded POST payload (token=...&ssid=...&pass=...)
    ProvisioningRequestStatus handleConnectFormPayload(const char* body, size_t bodyLen);
    static bool isAllowedEndpointPath(const char* path);
    static bool extractFormField(const char* body, const char* key, char* outVal, size_t maxLen);

private:
    ProvisioningManager&                   prov_;
    network::WiFiManager&                  wifi_;
    const identity::DeviceIdentityService& identity_;
    bool                                   running_;

#ifdef ARDUINO
    httpd_handle_t server_;
    DNSServer      dnsServer_;
    char*          respScratchBuf_;
    static esp_err_t handleRoot(httpd_req_t* req);
    static esp_err_t handleStatus(httpd_req_t* req);
    static esp_err_t handleScan(httpd_req_t* req);
    static esp_err_t handleConnect(httpd_req_t* req);
    static esp_err_t handleCancel(httpd_req_t* req);
    static esp_err_t handleLocalAp(httpd_req_t* req);
    static esp_err_t handleResetNet(httpd_req_t* req);
    static esp_err_t handleCaptiveRedirect(httpd_req_t* req);
    static esp_err_t handleNotFound(httpd_req_t* req, httpd_err_code_t err);
#endif
};

}  // namespace provisioning
}  // namespace tankview

#endif  // TANKVIEW_CAPTIVE_PORTAL_H
