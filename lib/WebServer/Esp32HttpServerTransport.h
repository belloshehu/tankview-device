#ifndef TANKVIEW_ESP32_HTTP_SERVER_TRANSPORT_H
#define TANKVIEW_ESP32_HTTP_SERVER_TRANSPORT_H

#include "ApiTypes.h"
#include "IHttpTransport.h"

#ifdef ARDUINO
#include <esp_http_server.h>
#ifdef CONFIG_ESP_HTTPS_SERVER_ENABLE
#include <esp_https_server.h>
#endif
#endif

namespace tankview {
namespace storage { class IKeyValueStore; }
namespace auth { class TransportSecurityManager; }
namespace webserver {

// ESP32 native ESP-IDF esp_http_server transport (Phase 9 Section 3 & 31).
// - Pinned explicitly to Core 0 (config.core_id = 0, stack 6144 B, priority 2).
// - Uses verified native CONFIG_HTTPD_WS_SUPPORT = 1 for /ws/v1 WebSocket frames.
// - Mutually exclusive on port 80 with Phase 8 CaptivePortal (zero duplicate servers!).
class Esp32HttpServerTransport : public IHttpTransport {
public:
    Esp32HttpServerTransport();
    ~Esp32HttpServerTransport() override;

    bool start(uint16_t port, const HttpTransportHandlers& handlers) override;
    void stop() override;
    bool isRunning() const override { return running_; }
    bool isTlsActive() const { return tlsActive_; }
    uint32_t getHttpRequestCount() const override { return httpRequests_; }

    // Phase 10: attach NVS & TransportSecurityManager for per-device cert+key HTTPS startup
    void configureTls(storage::IKeyValueStore* kv, auth::TransportSecurityManager* transportSec) {
        tlsKv_        = kv;
        transportSec_ = transportSec;
    }

    bool sendWsTextFrame(int clientFd, const char* payload, size_t len) override;
    void closeWsClient(int clientFd) override;

private:
    bool                            running_;
    bool                            tlsActive_;
    uint32_t                        httpRequests_;
    uint32_t                        nextReqSeq_;
    HttpTransportHandlers           handlers_;
    storage::IKeyValueStore*        tlsKv_;
    auth::TransportSecurityManager* transportSec_;

#ifdef ARDUINO
    // Lifecycle-owned buffers allocated once in start() and freed in stop() so they do not
    // consume ESP32's tighter static .dram0.bss segment (~10.7 KiB saved in .dram0.bss, zero
    // per-request heap churn!).
    char*                           reqBodyBuf_;
    char*                           respBodyBuf_;
    uint8_t*                        staticChunkBuf_;
    api::ApiRequest*                apiReqScratch_;
    api::ApiResponse*               apiRespScratch_;
    uint8_t*                        tlsCertPem_;
    uint8_t*                        tlsKeyPem_;

    httpd_handle_t        server_;
    static esp_err_t handleApiRequest(httpd_req_t* req);
    static esp_err_t handleStaticRequest(httpd_req_t* req);
    static esp_err_t handleWsRequest(httpd_req_t* req);
    static void extractIdentity(httpd_req_t* req, uint32_t seq, security::RequestIdentity& outId);
    static api::HttpMethod mapMethod(int method);
    static const char* mapStatusLine(uint16_t code);
#endif
};

}  // namespace webserver
}  // namespace tankview

#endif  // TANKVIEW_ESP32_HTTP_SERVER_TRANSPORT_H
