#include "CaptivePortal.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <WiFi.h>
#endif

namespace tankview {
namespace provisioning {

namespace {

int hexVal(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

void urlDecode(const char* src, size_t srcLen, char* dst, size_t dstCap) {
    size_t di = 0U;
    for (size_t i = 0U; i < srcLen && (di + 1U) < dstCap; ++i) {
        if (src[i] == '+') {
            dst[di++] = ' ';
        } else if (src[i] == '%' && (i + 2U) < srcLen) {
            const int hi = hexVal(src[i + 1U]);
            const int lo = hexVal(src[i + 2U]);
            if (hi >= 0 && lo >= 0) {
                dst[di++] = static_cast<char>((hi << 4) | lo);
                i += 2U;
            }
        } else {
            dst[di++] = src[i];
        }
    }
    dst[di] = '\0';
}

}  // namespace

CaptivePortal::CaptivePortal(ProvisioningManager& provMgr, network::WiFiManager& wifiMgr,
                             const identity::DeviceIdentityService& identity)
    : prov_(provMgr),
      wifi_(wifiMgr),
      identity_(identity),
      running_(false)
#ifdef ARDUINO
      ,
      server_(nullptr),
      dnsServer_(),
      respScratchBuf_(nullptr)
#endif
{
}

CaptivePortal::~CaptivePortal() { stop(); }

bool CaptivePortal::isAllowedEndpointPath(const char* path) {
    if (path == nullptr) {
        return false;
    }
    // Strictly allow ONLY provisioning endpoints — NEVER any pump or relay control path!
    return strcmp(path, "/") == 0 || strcmp(path, "/api/prov/status") == 0 ||
           strcmp(path, "/api/prov/scan") == 0 || strcmp(path, "/api/prov/connect") == 0 ||
           strcmp(path, "/api/prov/cancel") == 0 || strcmp(path, "/api/prov/local-ap") == 0 ||
           strcmp(path, "/api/prov/reset-net") == 0 ||
           strcmp(path, "/generate_204") == 0 || strcmp(path, "/hotspot-detect.html") == 0 ||
           strcmp(path, "/connecttest.txt") == 0;
}

bool CaptivePortal::extractFormField(const char* body, const char* key, char* outVal,
                                     size_t maxLen) {
    if (body == nullptr || key == nullptr || outVal == nullptr || maxLen == 0U) {
        return false;
    }
    outVal[0]            = '\0';
    const size_t keyLen  = strlen(key);
    const char* cur      = body;

    while (*cur != '\0') {
        const char* amp = strchr(cur, '&');
        const size_t segLen = (amp != nullptr) ? static_cast<size_t>(amp - cur) : strlen(cur);
        if (segLen > keyLen && strncmp(cur, key, keyLen) == 0 && cur[keyLen] == '=') {
            const char* valStart = cur + keyLen + 1U;
            const size_t valLen  = segLen - keyLen - 1U;
            urlDecode(valStart, valLen, outVal, maxLen);
            return true;
        }
        if (amp == nullptr) {
            break;
        }
        cur = amp + 1;
    }
    return false;
}

ProvisioningRequestStatus CaptivePortal::handleConnectFormPayload(const char* body,
                                                                  size_t bodyLen) {
    if (body == nullptr || bodyLen == 0U || bodyLen > 256U) {
        return ProvisioningRequestStatus::REQ_INVALID_INPUT;
    }
    char safeBuf[260];
    memcpy(safeBuf, body, bodyLen);
    safeBuf[bodyLen] = '\0';

    char token[24], ssid[40], pass[72];
    if (!extractFormField(safeBuf, "token", token, sizeof(token)) ||
        !extractFormField(safeBuf, "ssid", ssid, sizeof(ssid)) ||
        !extractFormField(safeBuf, "pass", pass, sizeof(pass))) {
        return ProvisioningRequestStatus::REQ_INVALID_INPUT;
    }

    const ProvisioningRequestStatus st = prov_.submitCredentials(token, ssid, pass);
    memset(pass, 0, sizeof(pass));
    return st;
}

size_t CaptivePortal::renderPortalHtml(char* outBuf, size_t maxLen) const {
    if (outBuf == nullptr || maxLen < 128U) {
        return 0U;
    }
    const identity::DeviceIdentityInfo& id = identity_.getInfo();
    const int n = snprintf(
        outBuf, maxLen,
        "<!doctype html><html><head><meta charset=utf-8><meta name=viewport "
        "content='width=device-width,initial-scale=1'><title>TankView Setup</title>"
        "<style>body{font-family:sans-serif;max-width:420px;margin:16px auto;padding:12px;"
        "background:#f4f8fb;color:#12263a}h2{margin:0 0 8px}input,select,button{width:100%%;"
        "padding:10px;margin:6px 0;box-sizing:border-box}button{background:#0b6bcb;color:#fff;"
        "border:0;border-radius:4px}.sec{background:#fff;padding:12px;border-radius:6px;"
        "margin-bottom:10px}</style></head><body><h2>TankView 2.0 Setup</h2>"
        "<div class=sec><b>Device:</b> %s (%s)<br><b>Host:</b> %s.local<br>"
        "<b>Direct IP:</b> 192.168.4.1</div>"
        "<div class=sec><button onclick='scan()'>Scan Networks</button>"
        "<select id=nets onchange='document.getElementById(\"ssid\").value=this.value'></select>"
        "<input id=ssid placeholder='Wi-Fi SSID (manual or list)' maxlength=32>"
        "<input id=pass type=password placeholder='WPA2 Password (8-63 chars)' maxlength=63>"
        "<button onclick='conn()'>Connect &amp; Save Wi-Fi</button>"
        "<button style='background:#0f766e' onclick='localAp()'>Open Local AP Dashboard (Offline)</button>"
        "<button style='background:#64748b' onclick='cancelP()'>Cancel</button>"
        "<div id=st>Ready</div></div>"
        "<script>const T='%s';"
        "async function scan(){document.getElementById('st').innerText='Scanning...';"
        "const r=await fetch('/api/prov/scan?token='+T);const d=await r.json();"
        "const s=document.getElementById('nets');s.innerHTML='<option value=\"\">Select...</option>';"
        "(d.nets||[]).forEach(n=>{const o=document.createElement('option');o.value=n.ssid;"
        "o.text=n.ssid+' ('+n.rssi+'dBm)';s.add(o)});document.getElementById('st').innerText='Ready';}"
        "async function conn(){const b='token='+T+'&ssid='+encodeURIComponent(ssid.value)"
        "+'&pass='+encodeURIComponent(pass.value);document.getElementById('st').innerText='Verifying...';"
        "await fetch('/api/prov/connect',{method:'POST',body:b});poll();}"
        "async function poll(){const r=await fetch('/api/prov/status');const d=await r.json();"
        "document.getElementById('st').innerText=d.stage+(d.ip&&d.ip!='0.0.0.0'?' IP:'+d.ip:'')+"
        "(d.err?' ('+d.err+')':'');if(d.stage=='VERIFYING')setTimeout(poll,1500);}"
        "async function localAp(){document.getElementById('st').innerText='Starting Dashboard...';"
        "const r=await fetch('/api/prov/local-ap?token='+T,{method:'POST'});"
        "if(r.ok){document.getElementById('st').innerHTML='Dashboard starting — open <a href=\"https://192.168.4.1/\">https://192.168.4.1</a>';"
        "setTimeout(()=>{location.href='https://192.168.4.1/';},2500);}}"
        "async function cancelP(){await fetch('/api/prov/cancel?token='+T,{method:'POST'});"
        "document.getElementById('st').innerText='Cancelled';}"
        "</script></body></html>",
        id.deviceName, id.deviceId, id.hostname, prov_.getSessionToken());
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

size_t CaptivePortal::renderStatusJson(char* outBuf, size_t maxLen) const {
    if (outBuf == nullptr || maxLen < 64U) {
        return 0U;
    }
    const network::NetworkTelemetrySnapshot tel = wifi_.getTelemetrySnapshot();
    const int n = snprintf(
        outBuf, maxLen,
        "{\"deviceId\":\"%s\",\"stage\":\"%s\",\"ip\":\"%s\",\"host\":\"%s.local\","
        "\"remSec\":%lu,\"err\":\"%s\"}",
        identity_.getDeviceId(), provisioningStageToStr(prov_.getStage()), tel.localIp,
        tel.hostname, static_cast<unsigned long>(prov_.getRemainingSec()),
        prov_.getLastFailureReason());
    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

size_t CaptivePortal::renderScanJson(char* outBuf, size_t maxLen) const {
    if (outBuf == nullptr || maxLen < 32U) {
        return 0U;
    }
    network::ScannedNetworkInfo list[app_config::WIFI_MAX_SCAN_RESULTS];
    const size_t count = wifi_.getCachedScanResults(list, app_config::WIFI_MAX_SCAN_RESULTS);

    size_t pos = static_cast<size_t>(snprintf(outBuf, maxLen, "{\"nets\":["));
    for (size_t i = 0U; i < count && pos + 64U < maxLen; ++i) {
        const int w = snprintf(outBuf + pos, maxLen - pos,
                               "%s{\"ssid\":\"%s\",\"rssi\":%d,\"ch\":%u,\"sec\":%u}",
                               (i > 0U) ? "," : "", list[i].ssid, static_cast<int>(list[i].rssiDbm),
                               static_cast<unsigned>(list[i].channel),
                               static_cast<unsigned>(list[i].security));
        if (w > 0) {
            pos += static_cast<size_t>(w);
        }
    }
    const int tail = snprintf(outBuf + pos, maxLen - pos, "]}");
    if (tail > 0) {
        pos += static_cast<size_t>(tail);
    }
    return pos;
}

bool CaptivePortal::start() {
    if (running_) {
        return true;
    }
#ifdef ARDUINO
    if (respScratchBuf_ == nullptr) {
        respScratchBuf_ = static_cast<char*>(calloc(1U, 2400U));
        if (respScratchBuf_ == nullptr) {
            Serial.println("[PORTAL] start failed: scratch_oom");
            return false;
        }
    }

    const network::NetworkConfiguration& cfg = wifi_.getConfig();
    IPAddress apIp(cfg.apIp[0], cfg.apIp[1], cfg.apIp[2], cfg.apIp[3]);
    dnsServer_.start(53U, "*", apIp);

    httpd_config_t hcfg    = HTTPD_DEFAULT_CONFIG();
    hcfg.server_port       = 80U;
    hcfg.max_open_sockets  = 3U;   // Bounded sockets on 320 KB DRAM
    hcfg.max_uri_handlers  = 12U;  // All 9 provisioning & captive-portal routes fit cleanly
    hcfg.lru_purge_enable  = true;
    hcfg.stack_size        = 6144U;  // Safe margin for httpd + lwIP + provisioning handlers
    hcfg.core_id           = 0;      // Pin HTTP server strictly to Core 0!

    const esp_err_t startErr = httpd_start(&server_, &hcfg);
    if (startErr != ESP_OK) {
        Serial.printf("[PORTAL] httpd_start failed err=%d\n", static_cast<int>(startErr));
        dnsServer_.stop();
        server_ = nullptr;
        free(respScratchBuf_);
        respScratchBuf_ = nullptr;
        return false;
    }

    auto reg = [&](const char* uri, httpd_method_t method,
                   esp_err_t (*handler)(httpd_req_t*)) {
        httpd_uri_t u{};
        u.uri      = uri;
        u.method   = method;
        u.handler  = handler;
        u.user_ctx = this;
        const esp_err_t rc = httpd_register_uri_handler(server_, &u);
        if (rc != ESP_OK) {
            Serial.printf("[PORTAL] uri register failed path=%s err=%d\n", uri,
                          static_cast<int>(rc));
        }
    };

    reg("/", HTTP_GET, handleRoot);
    reg("/api/prov/status", HTTP_GET, handleStatus);
    reg("/api/prov/scan", HTTP_GET, handleScan);
    reg("/api/prov/connect", HTTP_POST, handleConnect);
    reg("/api/prov/cancel", HTTP_POST, handleCancel);
    reg("/api/prov/local-ap", HTTP_POST, handleLocalAp);
    reg("/api/prov/reset-net", HTTP_POST, handleResetNet);
    reg("/generate_204", HTTP_GET, handleCaptiveRedirect);
    reg("/hotspot-detect.html", HTTP_GET, handleCaptiveRedirect);
    reg("/connecttest.txt", HTTP_GET, handleCaptiveRedirect);
    httpd_register_err_handler(server_, HTTPD_404_NOT_FOUND, handleNotFound);
    Serial.printf("[PORTAL] started port=80 apIp=%u.%u.%u.%u\n", cfg.apIp[0], cfg.apIp[1],
                  cfg.apIp[2], cfg.apIp[3]);
#endif
    running_ = true;
    return true;
}

void CaptivePortal::stop() {
    if (!running_) {
        return;
    }
#ifdef ARDUINO
    dnsServer_.stop();
    if (server_ != nullptr) {
        httpd_stop(server_);
        server_ = nullptr;
    }
    if (respScratchBuf_ != nullptr) {
        memset(respScratchBuf_, 0, 2400U);
        free(respScratchBuf_);
        respScratchBuf_ = nullptr;
    }
    Serial.println("[PORTAL] stopped");
#endif
    running_ = false;
}

void CaptivePortal::tick() {
    if (!running_) {
        return;
    }
#ifdef ARDUINO
    dnsServer_.processNextRequest();
#endif
}

#ifdef ARDUINO
esp_err_t CaptivePortal::handleRoot(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    if (self == nullptr || self->respScratchBuf_ == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Portal unavailable");
        return ESP_OK;
    }
    const size_t n = self->renderPortalHtml(self->respScratchBuf_, 2400U);
    httpd_resp_set_type(req, "text/html");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, self->respScratchBuf_, static_cast<ssize_t>(n));
}

esp_err_t CaptivePortal::handleStatus(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    char json[256];
    const size_t n = self->renderStatusJson(json, sizeof(json));
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, json, static_cast<ssize_t>(n));
}

esp_err_t CaptivePortal::handleScan(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    if (self == nullptr || self->respScratchBuf_ == nullptr) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Portal unavailable");
        return ESP_OK;
    }
    char q[64] = {0};
    char tok[24] = {0};
    if (httpd_req_get_hdr_value_len(req, "X-Portal-Token") > 0U) {
        httpd_req_get_hdr_value_str(req, "X-Portal-Token", tok, sizeof(tok));
    } else if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        extractFormField(q, "token", tok, sizeof(tok));
    }
    self->prov_.triggerScan(tok);
    const size_t n = self->renderScanJson(self->respScratchBuf_, 1280U);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, self->respScratchBuf_, static_cast<ssize_t>(n));
}

esp_err_t CaptivePortal::handleConnect(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    if (req->content_len <= 0 || req->content_len > 256) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"err\":\"bad_len\"}");
    }
    char body[260];
    const int r = httpd_req_recv(req, body, req->content_len);
    if (r <= 0) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"err\":\"recv_err\"}");
    }
    const ProvisioningRequestStatus st =
        self->handleConnectFormPayload(body, static_cast<size_t>(r));
    volatile char* pBody = body;
    for (size_t i = 0U; i < sizeof(body); ++i) {
        pBody[i] = 0;
    }
    Serial.printf("[PORTAL] connect_req status=%u\n", static_cast<unsigned>(st));
    if (st == ProvisioningRequestStatus::REQ_UNAUTHORIZED) {
        httpd_resp_set_status(req, "403 Forbidden");
        return httpd_resp_sendstr(req, "{\"err\":\"unauthorized\"}");
    }
    if (st == ProvisioningRequestStatus::REQ_RATE_LIMITED) {
        httpd_resp_set_status(req, "429 Too Many Requests");
        return httpd_resp_sendstr(req, "{\"err\":\"rate_limited\"}");
    }
    if (st != ProvisioningRequestStatus::REQ_OK) {
        httpd_resp_set_status(req, "400 Bad Request");
        return httpd_resp_sendstr(req, "{\"err\":\"invalid\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

esp_err_t CaptivePortal::handleCancel(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    char q[64] = {0}, tok[24] = {0};
    if (httpd_req_get_hdr_value_len(req, "X-Portal-Token") > 0U) {
        httpd_req_get_hdr_value_str(req, "X-Portal-Token", tok, sizeof(tok));
    } else if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        extractFormField(q, "token", tok, sizeof(tok));
    }
    const ProvisioningRequestStatus st = self->prov_.cancelProvisioning(tok);
    if (st != ProvisioningRequestStatus::REQ_OK) {
        httpd_resp_set_status(req, "403 Forbidden");
        return httpd_resp_sendstr(req, "{\"err\":\"denied\"}");
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

esp_err_t CaptivePortal::handleLocalAp(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    char q[64] = {0}, tok[24] = {0};
    if (httpd_req_get_hdr_value_len(req, "X-Portal-Token") > 0U) {
        httpd_req_get_hdr_value_str(req, "X-Portal-Token", tok, sizeof(tok));
    } else if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        extractFormField(q, "token", tok, sizeof(tok));
    }
    const ProvisioningRequestStatus st = self->prov_.switchToLocalApDashboard(tok);
    if (st != ProvisioningRequestStatus::REQ_OK) {
        httpd_resp_set_status(req, "403 Forbidden");
        return httpd_resp_sendstr(req, "{\"err\":\"denied\"}");
    }
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_sendstr(req, "{\"ok\":true,\"mode\":\"ACCESS_POINT\",\"url\":\"https://192.168.4.1/\"}");
}

esp_err_t CaptivePortal::handleResetNet(httpd_req_t* req) {
    CaptivePortal* self = static_cast<CaptivePortal*>(req->user_ctx);
    char q[80] = {0}, tok[24] = {0}, conf[8] = {0};
    if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK) {
        extractFormField(q, "token", tok, sizeof(tok));
        extractFormField(q, "confirm", conf, sizeof(conf));
    }
    const ProvisioningRequestStatus st =
        self->prov_.requestNetworkReset(tok, strcmp(conf, "yes") == 0);
    if (st != ProvisioningRequestStatus::REQ_OK) {
        httpd_resp_set_status(req, "403 Forbidden");
        return httpd_resp_sendstr(req, "{\"err\":\"denied\"}");
    }
    return httpd_resp_sendstr(req, "{\"ok\":true}");
}

esp_err_t CaptivePortal::handleCaptiveRedirect(httpd_req_t* req) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, nullptr, 0);
}

esp_err_t CaptivePortal::handleNotFound(httpd_req_t* req, httpd_err_code_t /*err*/) {
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_send(req, nullptr, 0);
}
#endif

}  // namespace provisioning
}  // namespace tankview
