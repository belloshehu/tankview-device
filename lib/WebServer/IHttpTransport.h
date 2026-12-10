#ifndef TANKVIEW_IHTTP_TRANSPORT_H
#define TANKVIEW_IHTTP_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#include "WebSocketManager.h"

namespace tankview {
namespace api { class ApiRouter; }
namespace staticfiles { class StaticFileServer; }
namespace telemetry { class TelemetryService; }
namespace webserver {

struct HttpTransportHandlers {
    api::ApiRouter*                apiRouter;
    staticfiles::StaticFileServer* staticServer;
    ws::WebSocketManager*          wsManager;
    telemetry::TelemetryService*   telemetryService;
};

class IHttpTransport : public ws::IWsFrameSink {
public:
    virtual ~IHttpTransport() = default;

    virtual bool start(uint16_t port, const HttpTransportHandlers& handlers) = 0;
    virtual void stop()                                                      = 0;
    virtual bool isRunning() const                                           = 0;
    virtual bool isTlsActive() const                                         { return false; }
    virtual uint32_t getHttpRequestCount() const                             = 0;
};

}  // namespace webserver
}  // namespace tankview

#endif  // TANKVIEW_IHTTP_TRANSPORT_H
