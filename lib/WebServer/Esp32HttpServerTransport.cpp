#include "Esp32HttpServerTransport.h"

#ifdef ARDUINO
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/inet.h>
#include <lwip/sockets.h>
#endif

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ApiRouter.h"
#include "CryptoRng.h"
#include "IKeyValueStore.h"
#include "StaticFileServer.h"
#include "TelemetryService.h"
#include "TransportSecurityManager.h"

namespace tankview {
namespace webserver {

namespace {
constexpr size_t kReqBodyBufCap  = app_config::HTTP_MAX_REQUEST_BODY_BYTES + 1U;
constexpr size_t kRespBodyBufCap = app_config::HTTP_MAX_RESPONSE_BYTES;
constexpr size_t kStaticChunkCap = 2048U;
constexpr size_t kTlsPemBufCap   = 2048U;
}  // namespace

Esp32HttpServerTransport::Esp32HttpServerTransport()
    : running_(false),
      tlsActive_(false),
      httpRequests_(0UL),
      nextReqSeq_(1UL),
      handlers_{},
      tlsKv_(nullptr),
      transportSec_(nullptr),
      fwUploadFn_(nullptr),
      fwUploadCtx_(nullptr)
#ifdef ARDUINO
      ,
      reqBodyBuf_(nullptr),
      respBodyBuf_(nullptr),
      staticChunkBuf_(nullptr),
      apiReqScratch_(nullptr),
      apiRespScratch_(nullptr),
      tlsCertPem_(nullptr),
      tlsKeyPem_(nullptr),
      tlsCertCap_(0U),
      tlsKeyCap_(0U),
      server_(nullptr),
      redirectServer_(nullptr)
#endif
{}

Esp32HttpServerTransport::~Esp32HttpServerTransport() { stop(); }

#ifdef ARDUINO

api::HttpMethod Esp32HttpServerTransport::mapMethod(int method) {
    switch (method) {
        case HTTP_GET:
            return api::HttpMethod::HTTP_M_GET;
        case HTTP_POST:
            return api::HttpMethod::HTTP_M_POST;
        case HTTP_PUT:
            return api::HttpMethod::HTTP_M_PUT;
        case HTTP_PATCH:
            return api::HttpMethod::HTTP_M_PATCH;
        case HTTP_DELETE:
            return api::HttpMethod::HTTP_M_DELETE;
        case HTTP_OPTIONS:
            return api::HttpMethod::HTTP_M_OPTIONS;
        default:
            return api::HttpMethod::HTTP_M_UNKNOWN;
    }
}

const char* Esp32HttpServerTransport::mapStatusLine(uint16_t code) {
    switch (code) {
        case 200U:
            return "200 OK";
        case 201U:
            return "201 Created";
        case 202U:
            return "202 Accepted";
        case 400U:
            return "400 Bad Request";
        case 401U:
            return "401 Unauthorized";
        case 403U:
            return "403 Forbidden";
        case 404U:
            return "404 Not Found";
        case 405U:
            return "405 Method Not Allowed";
        case 409U:
            return "409 Conflict";
        case 413U:
            return "413 Payload Too Large";
        case 422U:
            return "422 Unprocessable Content";
        case 429U:
            return "429 Too Many Requests";
        case 501U:
            return "501 Not Implemented";
        case 503U:
            return "503 Service Unavailable";
        case 500U:
        default:
            return "500 Internal Server Error";
    }
}

void Esp32HttpServerTransport::extractIdentity(httpd_req_t* req, uint32_t seq,
                                               security::RequestIdentity& outId) {
    memset(&outId, 0, sizeof(outId));
    snprintf(outId.requestId, sizeof(outId.requestId), "req-%lu", static_cast<unsigned long>(seq));
    const int sockFd = httpd_req_to_sockfd(req);
    bool gotPeerIp   = false;
    if (sockFd >= 0) {
        struct sockaddr_storage addr;
        socklen_t addrLen = sizeof(addr);
        if (lwip_getpeername(sockFd, reinterpret_cast<struct sockaddr*>(&addr), &addrLen) == 0) {
            if (addr.ss_family == AF_INET) {
                const auto* sin = reinterpret_cast<const struct sockaddr_in*>(&addr);
                if (inet_ntop(AF_INET, &sin->sin_addr, outId.clientIp, sizeof(outId.clientIp)) !=
                    nullptr) {
                    gotPeerIp = true;
                }
            } else if (addr.ss_family == AF_INET6) {
                const auto* sin6 = reinterpret_cast<const struct sockaddr_in6*>(&addr);
                const uint32_t* w = sin6->sin6_addr.un.u32_addr;
                if (w[0] == 0U && w[1] == 0U && ntohl(w[2]) == 0x0000FFFFUL) {
                    struct in_addr v4;
                    v4.s_addr = w[3];
                    if (inet_ntop(AF_INET, &v4, outId.clientIp, sizeof(outId.clientIp)) !=
                        nullptr) {
                        gotPeerIp = true;
                    }
                } else if (inet_ntop(AF_INET6, &sin6->sin6_addr, outId.clientIp,
                                     sizeof(outId.clientIp)) != nullptr) {
                    gotPeerIp = true;
                }
            }
        }
    }
    if (!gotPeerIp) {
        snprintf(outId.clientIp, sizeof(outId.clientIp), "fd-%d", sockFd);
    }

    if (httpd_req_get_hdr_value_len(req, "Origin") > 0U) {
        httpd_req_get_hdr_value_str(req, "Origin", outId.origin, sizeof(outId.origin));
    }
    if (httpd_req_get_hdr_value_len(req, "Authorization") > 0U) {
        httpd_req_get_hdr_value_str(req, "Authorization", outId.authHeader,
                                    sizeof(outId.authHeader));
    }
    if (httpd_req_get_hdr_value_len(req, "Cookie") > 0U) {
        httpd_req_get_hdr_value_str(req, "Cookie", outId.cookieHeader, sizeof(outId.cookieHeader));
    }
    if (httpd_req_get_hdr_value_len(req, "X-WS-Ticket") > 0U) {
        httpd_req_get_hdr_value_str(req, "X-WS-Ticket", outId.wsTicket, sizeof(outId.wsTicket));
    }
    if (httpd_req_get_hdr_value_len(req, "X-CSRF-Token") > 0U) {
        httpd_req_get_hdr_value_str(req, "X-CSRF-Token", outId.csrfToken, sizeof(outId.csrfToken));
    }
}

esp_err_t Esp32HttpServerTransport::handleHttpRedirectRequest(httpd_req_t* req) {
    char host[64] = {0};
    if (httpd_req_get_hdr_value_len(req, "Host") > 0U) {
        httpd_req_get_hdr_value_str(req, "Host", host, sizeof(host));
    }
    // Strip any explicit :80 port and reject control/whitespace characters to prevent header injection
    char safeHost[64] = {0};
    size_t outIdx = 0U;
    for (size_t i = 0U; host[i] != '\0' && outIdx + 1U < sizeof(safeHost); ++i) {
        const unsigned char c = static_cast<unsigned char>(host[i]);
        if (c == ':') {
            break;
        }
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '.' || c == '-') {
            safeHost[outIdx++] = static_cast<char>(c);
        }
    }
    safeHost[outIdx] = '\0';
    if (safeHost[0] == '\0') {
        strncpy(safeHost, app_config::WIFI_AP_DEFAULT_IP, sizeof(safeHost) - 1U);
    }

    char location[192] = {0};
    const char* uri = (req->uri != nullptr && req->uri[0] == '/') ? req->uri : "/";
    snprintf(location, sizeof(location), "https://%s%.96s", safeHost, uri);

    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", location);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "Connection", "close");
    httpd_resp_set_type(req, "text/html; charset=utf-8");

    char body[256] = {0};
    snprintf(body, sizeof(body),
             "<!doctype html><meta http-equiv=\"refresh\" content=\"0;url=%s\">"
             "<p>Redirecting to <a href=\"%s\">TankView HTTPS</a>...</p>",
             location, location);
    httpd_resp_sendstr(req, body);
    vTaskDelay(1);
    return ESP_OK;
}

esp_err_t Esp32HttpServerTransport::handleApiRequest(httpd_req_t* req) {
    auto* self = static_cast<Esp32HttpServerTransport*>(req->user_ctx);
    if (self == nullptr || self->handlers_.apiRouter == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "API router unavailable");
        return ESP_OK;
    }

    // Phase 18 HW-DEF-05: Transient per-request allocation avoids overlapping ~9.5 KiB of
    // HTTP scratch buffers with mbedTLS's transient ECDHE handshake memory on 0 B PSRAM.
    auto* apiReqPtr  = static_cast<api::ApiRequest*>(calloc(1U, sizeof(api::ApiRequest)));
    auto* apiRespPtr = static_cast<api::ApiResponse*>(calloc(1U, sizeof(api::ApiResponse)));
    char* respBuf    = static_cast<char*>(calloc(1U, kRespBodyBufCap));
    const bool needReqBuf =
        (req->content_len > 0U && req->content_len <= app_config::HTTP_MAX_REQUEST_BODY_BYTES);
    char* reqBuf = needReqBuf ? static_cast<char*>(calloc(1U, req->content_len + 1U)) : nullptr;
    if (apiReqPtr == nullptr || apiRespPtr == nullptr || respBuf == nullptr ||
        (needReqBuf && reqBuf == nullptr)) {
        if (reqBuf != nullptr) free(reqBuf);
        if (respBuf != nullptr) free(respBuf);
        if (apiRespPtr != nullptr) free(apiRespPtr);
        if (apiReqPtr != nullptr) free(apiReqPtr);
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "application/json; charset=utf-8");
        httpd_resp_sendstr(req, "{\"success\":false,\"error\":{\"code\":\"MEMORY_PRESSURE\"}}");
        return ESP_OK;
    }

    ++self->httpRequests_;
    api::ApiRequest& apiReq = *apiReqPtr;
    apiReq.method = mapMethod(req->method);
    strncpy(apiReq.uri, req->uri, sizeof(apiReq.uri) - 1U);

    // Split path & query string
    const char* q = strchr(req->uri, '?');
    if (q != nullptr) {
        const size_t pLen = static_cast<size_t>(q - req->uri);
        const size_t cp   = (pLen < sizeof(apiReq.path) - 1U) ? pLen : (sizeof(apiReq.path) - 1U);
        memcpy(apiReq.path, req->uri, cp);
        apiReq.path[cp] = '\0';
        strncpy(apiReq.query, q + 1U, sizeof(apiReq.query) - 1U);
    } else {
        strncpy(apiReq.path, req->uri, sizeof(apiReq.path) - 1U);
    }

    if (httpd_req_get_hdr_value_len(req, "Content-Type") > 0U) {
        httpd_req_get_hdr_value_str(req, "Content-Type", apiReq.contentType,
                                    sizeof(apiReq.contentType));
    }
    extractIdentity(req, self->nextReqSeq_++, apiReq.identity);

    if (req->content_len > app_config::HTTP_MAX_REQUEST_BODY_BYTES) {
        apiReq.payloadTooLarge = true;
        apiReq.body            = nullptr;
        apiReq.bodyLen         = req->content_len;
    } else if (needReqBuf && reqBuf != nullptr) {
        size_t total = 0U;
        while (total < req->content_len) {
            const int r = httpd_req_recv(req, reqBuf + total, req->content_len - total);
            if (r <= 0) {
                break;
            }
            total += static_cast<size_t>(r);
        }
        reqBuf[total]  = '\0';
        apiReq.body    = reqBuf;
        apiReq.bodyLen = total;
    }

    api::ApiResponse& apiResp = *apiRespPtr;
    apiResp.httpStatus  = 500U;
    apiResp.contentType = "application/json; charset=utf-8";
    apiResp.bodyBuf     = respBuf;
    apiResp.bodyCap     = kRespBodyBufCap;
    apiResp.bodyLen     = 0U;

    self->handlers_.apiRouter->handleRequest(apiReq, apiResp);
    if (apiResp.httpStatus == 503U) {
        printf("[HTTP] 503 path=%s tls=%s\n", apiReq.path,
               self->tlsActive_ ? "HTTPS" : "HTTP_ONLY");
    }

    httpd_resp_set_status(req, mapStatusLine(apiResp.httpStatus));
    httpd_resp_set_type(req, apiResp.contentType);
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    if (self->tlsActive_) {
        httpd_resp_set_hdr(req, "Strict-Transport-Security", "max-age=31536000");
    }
    if (apiReq.payloadTooLarge) {
        httpd_resp_set_hdr(req, "Connection", "close");
    }
    if (apiResp.corsEchoOrigin && apiResp.allowedOrigin[0] != '\0') {
        httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", apiResp.allowedOrigin);
        httpd_resp_set_hdr(req, "Access-Control-Allow-Credentials", "true");
        httpd_resp_set_hdr(req, "Vary", "Origin");
    }
    if (apiResp.setCookieHeader[0] != '\0') {
        httpd_resp_set_hdr(req, "Set-Cookie", apiResp.setCookieHeader);
    }
    if (apiResp.retryAfterSec > 0UL) {
        char ra[16];
        snprintf(ra, sizeof(ra), "%lu", static_cast<unsigned long>(apiResp.retryAfterSec));
        httpd_resp_set_hdr(req, "Retry-After", ra);
    }
    httpd_resp_send(req, apiResp.bodyBuf, static_cast<ssize_t>(apiResp.bodyLen));
    auth::CryptoRng::secureZero(apiReqPtr, sizeof(api::ApiRequest));
    auth::CryptoRng::secureZero(apiRespPtr, sizeof(api::ApiResponse));
    if (reqBuf != nullptr) {
        auth::CryptoRng::secureZero(reqBuf, req->content_len + 1U);
        free(reqBuf);
    }
    auth::CryptoRng::secureZero(respBuf, kRespBodyBufCap);
    free(respBuf);
    free(apiRespPtr);
    free(apiReqPtr);
    vTaskDelay(1);  // Guarantee Core 0 IDLE0 resets TWDT between back-to-back requests
    return ESP_OK;
}

esp_err_t Esp32HttpServerTransport::handleFirmwareUploadRequest(httpd_req_t* req) {
    auto* self = static_cast<Esp32HttpServerTransport*>(req->user_ctx);
    if (self == nullptr || self->fwUploadFn_ == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "application/json; charset=utf-8");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":{\"code\":\"OTA_UNAVAILABLE\",\"message\":\"Firmware upload handler unavailable\"}}");
        return ESP_OK;
    }

    auto* chunkBuf = static_cast<uint8_t*>(malloc(kStaticChunkCap));
    char  respBuf[512];
    memset(respBuf, 0, sizeof(respBuf));
    if (chunkBuf == nullptr) {
        httpd_resp_set_status(req, "503 Service Unavailable");
        httpd_resp_set_type(req, "application/json; charset=utf-8");
        httpd_resp_sendstr(req, "{\"ok\":false,\"error\":{\"code\":\"OTA_OOM\"}}");
        return ESP_OK;
    }

    ++self->httpRequests_;
    security::RequestIdentity id{};
    extractIdentity(req, self->nextReqSeq_++, id);

    uint16_t statusCode = 500U;
    const size_t totalLen = req->content_len;
    if (totalLen == 0U || totalLen > app_config::OTA_APP_SLOT_CAPACITY_BYTES) {
        (void)self->fwUploadFn_(self->fwUploadCtx_, id, totalLen, nullptr, 0U, true, true,
                                statusCode, respBuf, sizeof(respBuf));
        httpd_resp_set_status(req, mapStatusLine(statusCode != 0U ? statusCode : 413U));
        httpd_resp_set_type(req, "application/json; charset=utf-8");
        httpd_resp_set_hdr(req, "Connection", "close");
        httpd_resp_sendstr(req, respBuf[0] != '\0'
                                    ? respBuf
                                    : "{\"ok\":false,\"error\":{\"code\":\"OTA_SIZE_INVALID\"}}");
        auth::CryptoRng::secureZero(&id, sizeof(id));
        free(chunkBuf);
        return ESP_OK;
    }

    size_t   received = 0U;
    bool     ok       = true;
    uint32_t chunks   = 0UL;
    while (received < totalLen) {
        const size_t remaining = totalLen - received;
        const size_t toRead    = (remaining < kStaticChunkCap) ? remaining : kStaticChunkCap;
        const int r = httpd_req_recv(
            req, reinterpret_cast<char*>(chunkBuf), toRead);
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) {
                continue;
            }
            ok         = false;
            statusCode = 408U;
            snprintf(respBuf, sizeof(respBuf),
                     "{\"ok\":false,\"error\":{\"code\":\"OTA_STREAM_INTERRUPTED\",\"message\":\"Firmware transfer interrupted\"}}");
            (void)self->fwUploadFn_(self->fwUploadCtx_, id, totalLen, nullptr, 0U, false, true,
                                    statusCode, respBuf, sizeof(respBuf));
            break;
        }
        const bool isFirst = (received == 0U);
        received += static_cast<size_t>(r);
        const bool isLast = (received >= totalLen);
        ok = self->fwUploadFn_(self->fwUploadCtx_, id, totalLen, chunkBuf,
                               static_cast<size_t>(r), isFirst, isLast, statusCode,
                               respBuf, sizeof(respBuf));
        if (!ok) {
            break;
        }
        if ((++chunks & 3UL) == 0UL) {
            vTaskDelay(1);  // Cooperative Core 0 yield during flash writes
        }
    }

    httpd_resp_set_status(req, mapStatusLine(statusCode));
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    if (self->tlsActive_) {
        httpd_resp_set_hdr(req, "Strict-Transport-Security", "max-age=31536000");
    }
    if (!ok) {
        httpd_resp_set_hdr(req, "Connection", "close");
    }
    httpd_resp_sendstr(req, respBuf[0] != '\0'
                                ? respBuf
                                : (ok ? "{\"ok\":true}" : "{\"ok\":false}"));
    auth::CryptoRng::secureZero(&id, sizeof(id));
    free(chunkBuf);
    return ESP_OK;
}

esp_err_t Esp32HttpServerTransport::handleStaticRequest(httpd_req_t* req) {
    auto* self = static_cast<Esp32HttpServerTransport*>(req->user_ctx);
    if (self == nullptr || self->handlers_.staticServer == nullptr) {
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
        return ESP_OK;
    }

    ++self->httpRequests_;
    char acceptEnc[64] = {0};
    if (httpd_req_get_hdr_value_len(req, "Accept-Encoding") > 0U) {
        httpd_req_get_hdr_value_str(req, "Accept-Encoding", acceptEnc, sizeof(acceptEnc));
    }
    const bool gzipOk = (strstr(acceptEnc, "gzip") != nullptr);

    const staticfiles::StaticFileDescriptor desc =
        self->handlers_.staticServer->resolve(req->uri, gzipOk);
    if (desc.status == staticfiles::StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL) {
        httpd_resp_set_status(req, "403 Forbidden");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"success\":false,\"error\":{\"code\":\"FORBIDDEN_PATH\"}}");
        return ESP_OK;
    }
    if (desc.status != staticfiles::StaticResolveStatus::STATIC_OK) {
        printf("[HTTP] static_miss uri=%s status=%u gzipOk=%s\n", req->uri,
               static_cast<unsigned>(desc.status), gzipOk ? "Y" : "N");
        httpd_resp_set_status(req, "404 Not Found");
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"success\":false,\"error\":{\"code\":\"NOT_FOUND\"}}");
        return ESP_OK;
    }

    httpd_resp_set_type(req, desc.mimeType);
    httpd_resp_set_hdr(req, "Cache-Control", desc.cacheControl);
    httpd_resp_set_hdr(req, "X-Content-Type-Options", "nosniff");
    if (desc.mimeType != nullptr && strncmp(desc.mimeType, "text/html", 9U) == 0) {
        httpd_resp_set_hdr(
            req, "Content-Security-Policy",
#if ENABLE_WEB_READONLY_MONITOR
            "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; "
            "img-src 'self' data:; connect-src 'self'; object-src 'none'; "
            "base-uri 'self'; frame-ancestors 'none'"
#else
            "default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; "
            "img-src 'self' data:; connect-src 'self' ws: wss:; object-src 'none'; "
            "base-uri 'self'; frame-ancestors 'none'"
#endif
        );
        httpd_resp_set_hdr(req, "X-Frame-Options", "DENY");
        httpd_resp_set_hdr(req, "Referrer-Policy", "no-referrer");
    }
    if (desc.isGzipped) {
        httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    }

    struct StaticStreamCtx {
        httpd_req_t* req;
        bool         sendFailed;
        uint32_t     chunksSent;
    };
    StaticStreamCtx streamCtx{req, false, 0UL};
    auto sendChunkCb = [](const uint8_t* data, size_t len, void* ctx) -> bool {
        auto* st = static_cast<StaticStreamCtx*>(ctx);
        if (httpd_resp_send_chunk(st->req, reinterpret_cast<const char*>(data),
                                  static_cast<ssize_t>(len)) != ESP_OK) {
            st->sendFailed = true;
            return false;
        }
        ++st->chunksSent;
        // Cooperatively yield on Core 0 so IDLE0 resets TWDT and Wi-Fi/lwIP stay responsive.
        if ((st->chunksSent & 3U) == 0U) {
            vTaskDelay(1);
        }
        return true;
    };

    auto* chunkBuf = static_cast<uint8_t*>(malloc(kStaticChunkCap));
    if (chunkBuf == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
        return ESP_FAIL;
    }
    const bool streamOk = self->handlers_.staticServer->streamFile(
        desc, chunkBuf, kStaticChunkCap, sendChunkCb, &streamCtx);
    free(chunkBuf);
    if (streamCtx.sendFailed || !streamOk) {
        return ESP_FAIL;
    }
    if (httpd_resp_send_chunk(req, nullptr, 0) != ESP_OK) {
        return ESP_FAIL;
    }
    vTaskDelay(1);  // Yield to Core 0 IDLE0 after streaming static file
    return ESP_OK;
}

esp_err_t Esp32HttpServerTransport::handleWsRequest(httpd_req_t* req) {
#ifdef CONFIG_HTTPD_WS_SUPPORT
    auto* self = static_cast<Esp32HttpServerTransport*>(req->user_ctx);
    if (self == nullptr || self->handlers_.wsManager == nullptr ||
        self->handlers_.telemetryService == nullptr) {
        return ESP_FAIL;
    }

    const int fd = httpd_req_to_sockfd(req);
    if (req->method == HTTP_GET) {
        security::RequestIdentity id{};
        extractIdentity(req, self->nextReqSeq_++, id);
        const uint16_t status = self->handlers_.wsManager->handleConnect(fd, id);
        if (status != 101U) {
            httpd_sess_trigger_close(req->handle, fd);
            return ESP_FAIL;
        }
        return ESP_OK;
    }

    httpd_ws_frame_t pkt{};
    pkt.type = HTTPD_WS_TYPE_TEXT;
    if (httpd_ws_recv_frame(req, &pkt, 0U) != ESP_OK) {
        self->handlers_.wsManager->handleDisconnect(fd);
        return ESP_FAIL;
    }
    if (pkt.type == HTTPD_WS_TYPE_CLOSE) {
        self->handlers_.wsManager->handleDisconnect(fd);
        return ESP_OK;
    }
    if (pkt.len > app_config::WS_MAX_MESSAGE_BYTES) {
        self->handlers_.wsManager->handleIncomingText(
            fd, nullptr, pkt.len, self->handlers_.telemetryService->getSnapshot());
        return ESP_OK;
    }

    // Phase 18 HW-DEF-09: Transient RX buffer for incoming WS frames (reqBodyBuf_ is no longer pre-allocated).
    if (pkt.len > 0U) {
        auto* msgBuf = static_cast<uint8_t*>(malloc(pkt.len + 1U));
        if (msgBuf == nullptr) {
            return ESP_OK;
        }
        pkt.payload = msgBuf;
        if (httpd_ws_recv_frame(req, &pkt, pkt.len) == ESP_OK) {
            msgBuf[pkt.len] = '\0';
            if (pkt.type == HTTPD_WS_TYPE_TEXT) {
                self->handlers_.wsManager->handleIncomingText(
                    fd, reinterpret_cast<const char*>(msgBuf), pkt.len,
                    self->handlers_.telemetryService->getSnapshot());
            }
        }
        free(msgBuf);
    }
    return ESP_OK;
#else
    (void)req;
    return ESP_FAIL;
#endif
}

bool Esp32HttpServerTransport::start(uint16_t port, const HttpTransportHandlers& handlers) {
    if (running_) {
        return true;
    }
    handlers_  = handlers;
    tlsActive_ = false;

    bool started = false;

#if defined(CONFIG_ESP_HTTPS_SERVER_ENABLE) && !ENABLE_WEB_READONLY_MONITOR
    // Phase 10 DEC-SEC-01: load per-device cert + private key ONLY from NVS tv_tls (never universal!)
    if (tlsKv_ != nullptr && transportSec_ != nullptr &&
        tlsKv_->hasKey(auth::TransportSecurityManager::kKvNamespace,
                       auth::TransportSecurityManager::kKeyCertPem) &&
        tlsKv_->hasKey(auth::TransportSecurityManager::kKvNamespace,
                       auth::TransportSecurityManager::kKeyPrivPem)) {
        uint8_t* tmpCert = static_cast<uint8_t*>(calloc(1U, kTlsPemBufCap));
        uint8_t* tmpKey  = static_cast<uint8_t*>(calloc(1U, kTlsPemBufCap));
        size_t certLen = 0U;
        size_t keyLen  = 0U;
        const bool hasCert =
            tmpCert != nullptr &&
            tlsKv_->getBytes(auth::TransportSecurityManager::kKvNamespace,
                             auth::TransportSecurityManager::kKeyCertPem, tmpCert,
                             kTlsPemBufCap - 1U, certLen) == storage::StorageResult::SUCCESS &&
            certLen > 64U;
        const bool hasKey =
            tmpKey != nullptr &&
            tlsKv_->getBytes(auth::TransportSecurityManager::kKvNamespace,
                             auth::TransportSecurityManager::kKeyPrivPem, tmpKey,
                             kTlsPemBufCap - 1U, keyLen) == storage::StorageResult::SUCCESS &&
            keyLen > 64U;
        if (hasCert && hasKey) {
            // Allocate exact-sized PEM buffers (~3 KiB heap saved vs fixed 2x2048 B)
            tlsCertPem_ = static_cast<uint8_t*>(malloc(certLen + 1U));
            tlsKeyPem_  = static_cast<uint8_t*>(malloc(keyLen + 1U));
            if (tlsCertPem_ != nullptr && tlsKeyPem_ != nullptr) {
                memcpy(tlsCertPem_, tmpCert, certLen);
                tlsCertPem_[certLen] = '\0';
                tlsCertCap_          = certLen + 1U;
                memcpy(tlsKeyPem_, tmpKey, keyLen);
                tlsKeyPem_[keyLen]   = '\0';
                tlsKeyCap_           = keyLen + 1U;
            }
        }
        if (tmpCert != nullptr) {
            auth::CryptoRng::secureZero(tmpCert, kTlsPemBufCap);
            free(tmpCert);
        }
        if (tmpKey != nullptr) {
            auth::CryptoRng::secureZero(tmpKey, kTlsPemBufCap);
            free(tmpKey);
        }
        if (tlsCertPem_ != nullptr && tlsKeyPem_ != nullptr) {
            httpd_ssl_config_t sslCfg     = HTTPD_SSL_CONFIG_DEFAULT();
            sslCfg.httpd.core_id          = 0;
            sslCfg.httpd.task_priority    = app_config::HTTP_SERVER_TASK_PRIORITY;
            sslCfg.httpd.stack_size       = app_config::HTTP_SERVER_STACK_BYTES + 1024U;
            sslCfg.httpd.max_open_sockets = app_config::TLS_MAX_CONCURRENT_SOCKETS;
            sslCfg.httpd.max_uri_handlers = 12U;
            sslCfg.httpd.lru_purge_enable = true;
            sslCfg.httpd.recv_wait_timeout = 3U;
            sslCfg.httpd.send_wait_timeout = 3U;
            sslCfg.httpd.uri_match_fn     = httpd_uri_match_wildcard;
            sslCfg.port_secure            = (port == 80U) ? 443U : port;
            sslCfg.cacert_pem             = tlsCertPem_;
            sslCfg.cacert_len             = certLen + 1U;
            sslCfg.prvtkey_pem            = tlsKeyPem_;
            sslCfg.prvtkey_len            = keyLen + 1U;
            if (httpd_ssl_start(&server_, &sslCfg) == ESP_OK) {
                started    = true;
                tlsActive_ = true;
                transportSec_->reportTlsInitResult(true);
            } else {
                server_ = nullptr;
                transportSec_->reportTlsInitResult(false);
            }
        }
        if (!started) {
            if (tlsCertPem_ != nullptr) {
                auth::CryptoRng::secureZero(tlsCertPem_, tlsCertCap_);
                free(tlsCertPem_);
                tlsCertPem_ = nullptr;
                tlsCertCap_ = 0U;
            }
            if (tlsKeyPem_ != nullptr) {
                auth::CryptoRng::secureZero(tlsKeyPem_, tlsKeyCap_);
                free(tlsKeyPem_);
                tlsKeyPem_ = nullptr;
                tlsKeyCap_ = 0U;
            }
        }
    }
#endif

    if (!started) {
        // Non-TLS listener serves ONLY public discovery & static web assets; sensitive
        // authenticated endpoints remain strictly disabled (503) via TransportSecurityManager!
        httpd_config_t cfg   = HTTPD_DEFAULT_CONFIG();
        cfg.server_port      = port;
        cfg.core_id          = 0;  // Strictly Core 0 — Core 1 remains exclusive to ControlSafety!
        cfg.task_priority    = app_config::HTTP_SERVER_TASK_PRIORITY;
        cfg.stack_size       = app_config::HTTP_SERVER_STACK_BYTES;
        cfg.max_open_sockets = app_config::HTTP_MAX_OPEN_SOCKETS;
        cfg.max_uri_handlers = ENABLE_WEB_READONLY_MONITOR ? 4U : 12U;
        cfg.lru_purge_enable = true;
        cfg.recv_wait_timeout = 3U;
        cfg.send_wait_timeout = 3U;
        cfg.uri_match_fn     = httpd_uri_match_wildcard;

        const esp_err_t rc = httpd_start(&server_, &cfg);
        if (rc != ESP_OK) {
            printf("[HTTP] httpd_start failed port=%u err=%d\n",
                   static_cast<unsigned>(port), static_cast<int>(rc));
            server_  = nullptr;
            stop();
            return false;
        }
    }

#if ENABLE_WEB_READONLY_MONITOR
    // Strictly read-only production HTTP surface (Option 1A):
    // Register ONLY GET /api/v1* (serves exclusively /api/v1/public/status) and GET /* (static monitor).
    // No POST/PUT/PATCH/DELETE, no WebSocket /ws/v1, no firmware upload, no admin routes.
    httpd_uri_t apiGetUri{};
    apiGetUri.uri      = "/api/v1*";
    apiGetUri.method   = HTTP_GET;
    apiGetUri.handler  = handleApiRequest;
    apiGetUri.user_ctx = this;
    httpd_register_uri_handler(server_, &apiGetUri);

    httpd_uri_t staticUri{};
    staticUri.uri      = "/*";
    staticUri.method   = HTTP_GET;
    staticUri.handler  = handleStaticRequest;
    staticUri.user_ctx = this;
    httpd_register_uri_handler(server_, &staticUri);

    running_ = true;
    printf("[HTTP] started port=%u mode=READONLY_HTTP\n", static_cast<unsigned>(port));
    return true;
#else
    // 1. Register /ws/v1 first before wildcard routes
    httpd_uri_t wsUri{};
    wsUri.uri          = "/ws/v1";
    wsUri.method       = HTTP_GET;
    wsUri.handler      = handleWsRequest;
    wsUri.user_ctx     = this;
#ifdef CONFIG_HTTPD_WS_SUPPORT
    wsUri.is_websocket = true;
#endif
    httpd_register_uri_handler(server_, &wsUri);

    // 1b. Register dedicated streaming firmware upload route before wildcard /api/v1*
    httpd_uri_t fwUploadUri{};
    fwUploadUri.uri      = "/api/v1/firmware/upload";
    fwUploadUri.method   = HTTP_POST;
    fwUploadUri.handler  = handleFirmwareUploadRequest;
    fwUploadUri.user_ctx = this;
    httpd_register_uri_handler(server_, &fwUploadUri);

    // 2. Register /api/v1* across supported HTTP methods
    const httpd_method_t methods[] = {HTTP_GET, HTTP_POST, HTTP_PUT, HTTP_PATCH, HTTP_DELETE,
                                      HTTP_OPTIONS};
    for (size_t i = 0U; i < (sizeof(methods) / sizeof(methods[0])); ++i) {
        httpd_uri_t apiUri{};
        apiUri.uri      = "/api/v1*";
        apiUri.method   = methods[i];
        apiUri.handler  = handleApiRequest;
        apiUri.user_ctx = this;
        httpd_register_uri_handler(server_, &apiUri);
    }

    // 3. Register read-only static web asset fallback (webui /www/*)
    httpd_uri_t staticUri{};
    staticUri.uri      = "/*";
    staticUri.method   = HTTP_GET;
    staticUri.handler  = handleStaticRequest;
    staticUri.user_ctx = this;
    httpd_register_uri_handler(server_, &staticUri);

    // 4. When HTTPS (:443) is active, start a minimal zero-TLS Port 80 redirector so typing
    //    `192.168.4.1` or `http://192.168.4.1` in any smartphone browser automatically lands
    //    on `https://192.168.4.1/` (zero API endpoints exposed over plain HTTP!).
    if (tlsActive_ && port == 80U && redirectServer_ == nullptr) {
        httpd_config_t rcfg   = HTTPD_DEFAULT_CONFIG();
        rcfg.server_port      = 80U;
        rcfg.ctrl_port        = 32769U;
        rcfg.core_id          = 0;
        rcfg.task_priority    = 1U;
        rcfg.stack_size       = 3072U;
        rcfg.max_open_sockets = 2U;
        rcfg.max_uri_handlers = 2U;
        rcfg.lru_purge_enable = true;
        rcfg.recv_wait_timeout = 3U;
        rcfg.send_wait_timeout = 3U;
        rcfg.uri_match_fn     = httpd_uri_match_wildcard;
        if (httpd_start(&redirectServer_, &rcfg) == ESP_OK) {
            httpd_uri_t redirUri{};
            redirUri.uri      = "/*";
            redirUri.method   = HTTP_GET;
            redirUri.handler  = handleHttpRedirectRequest;
            redirUri.user_ctx = this;
            httpd_register_uri_handler(redirectServer_, &redirUri);
        } else {
            redirectServer_ = nullptr;
        }
    }

    running_ = true;
    printf("[HTTP] started port=%u tls=%s redir80=%s\n",
           static_cast<unsigned>(tlsActive_ && port == 80U ? 443U : port),
           tlsActive_ ? "HTTPS" : "HTTP_ONLY",
           redirectServer_ != nullptr ? "ON" : "OFF");
    return true;
#endif
}

void Esp32HttpServerTransport::stop() {
    const bool wasRunning = running_ || (server_ != nullptr) || (redirectServer_ != nullptr);
    if (redirectServer_ != nullptr) {
        httpd_stop(redirectServer_);
        redirectServer_ = nullptr;
    }
    if (server_ != nullptr) {
#if defined(CONFIG_ESP_HTTPS_SERVER_ENABLE) && !ENABLE_WEB_READONLY_MONITOR
        if (tlsActive_) {
            httpd_ssl_stop(server_);
        } else {
            httpd_stop(server_);
        }
#else
        httpd_stop(server_);
#endif
        server_ = nullptr;
    }
    if (reqBodyBuf_ != nullptr) {
        auth::CryptoRng::secureZero(reqBodyBuf_, kReqBodyBufCap);
        free(reqBodyBuf_);
        reqBodyBuf_ = nullptr;
    }
    if (respBodyBuf_ != nullptr) {
        auth::CryptoRng::secureZero(respBodyBuf_, kRespBodyBufCap);
        free(respBodyBuf_);
        respBodyBuf_ = nullptr;
    }
    if (staticChunkBuf_ != nullptr) {
        free(staticChunkBuf_);
        staticChunkBuf_ = nullptr;
    }
    if (apiReqScratch_ != nullptr) {
        auth::CryptoRng::secureZero(apiReqScratch_, sizeof(api::ApiRequest));
        free(apiReqScratch_);
        apiReqScratch_ = nullptr;
    }
    if (apiRespScratch_ != nullptr) {
        auth::CryptoRng::secureZero(apiRespScratch_, sizeof(api::ApiResponse));
        free(apiRespScratch_);
        apiRespScratch_ = nullptr;
    }
    if (tlsCertPem_ != nullptr) {
        auth::CryptoRng::secureZero(tlsCertPem_, tlsCertCap_);
        free(tlsCertPem_);
        tlsCertPem_ = nullptr;
        tlsCertCap_ = 0U;
    }
    if (tlsKeyPem_ != nullptr) {
        auth::CryptoRng::secureZero(tlsKeyPem_, tlsKeyCap_);
        free(tlsKeyPem_);
        tlsKeyPem_ = nullptr;
        tlsKeyCap_ = 0U;
    }
    tlsActive_ = false;
    running_   = false;
    if (wasRunning) {
        printf("[HTTP] stopped\n");
    }
}

bool Esp32HttpServerTransport::sendWsTextFrame(int clientFd, const char* payload, size_t len) {
#ifdef CONFIG_HTTPD_WS_SUPPORT
    if (!running_ || server_ == nullptr || payload == nullptr || len == 0U) {
        return false;
    }
    if (httpd_ws_get_fd_info(server_, clientFd) != HTTPD_WS_CLIENT_WEBSOCKET) {
        return false;
    }
    httpd_ws_frame_t frame{};
    frame.final   = true;
    frame.type    = HTTPD_WS_TYPE_TEXT;
    frame.payload = reinterpret_cast<uint8_t*>(const_cast<char*>(payload));
    frame.len     = len;
    return httpd_ws_send_frame_async(server_, clientFd, &frame) == ESP_OK;
#else
    (void)clientFd;
    (void)payload;
    (void)len;
    return false;
#endif
}

void Esp32HttpServerTransport::closeWsClient(int clientFd) {
    if (running_ && server_ != nullptr) {
        httpd_sess_trigger_close(server_, clientFd);
    }
}

#else

bool Esp32HttpServerTransport::start(uint16_t /*port*/, const HttpTransportHandlers& handlers) {
    handlers_ = handlers;
    running_  = true;
    return true;
}

void Esp32HttpServerTransport::stop() { running_ = false; }

bool Esp32HttpServerTransport::sendWsTextFrame(int /*clientFd*/, const char* /*payload*/,
                                               size_t /*len*/) {
    return running_;
}

void Esp32HttpServerTransport::closeWsClient(int /*clientFd*/) { (void)nextReqSeq_; }

#endif

}  // namespace webserver
}  // namespace tankview
