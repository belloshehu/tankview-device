#include "WiFiManager.h"

#include <stdio.h>
#include <string.h>

namespace tankview {
namespace network {

WiFiManager::WiFiManager(IWiFiDriver& driver, const hal::IClock& clock,
                         identity::DeviceIdentityService& identity,
                         NetworkConfigStore& configStore)
    : driver_(driver),
      clock_(clock),
      identity_(identity),
      configStore_(configStore),
      cfg_(NetworkConfiguration::createDefault()),
      initialized_(false),
      state_(NetworkState::NET_INITIALIZING),
      staState_(StaLinkState::STA_OFF),
      apState_(ApLinkState::AP_OFF),
      availability_(NetworkAvailability::RADIO_DISABLED),
      internetKnown_(false),
      internetVerified_(false),
      mdnsActive_(false),
      provRemainingSec_(0UL),
      connectStartMs_(0UL),
      connectedSinceMs_(0UL),
      nextReconnectMs_(0UL),
      reconnectCount_(0UL),
      consecutiveFailures_(0U),
      authFailureHalted_(false),
      lastDisconnectReason_(WiFiDisconnectReason::REASON_NONE),
      candidateTestActive_(false),
      candidateTestSucceeded_(false),
      candidateTestFailed_(false),
      scanStatus_(ScanStatus::SCAN_IDLE),
      lastScanMs_(0UL),
      cachedScanCount_(0U),
      timeValidity_(timesvc::TimeValidity::UNSYNCHRONIZED),
      lastTimeSyncEpochSec_(0ULL),
      timeSyncAgeSec_(0UL),
      evtHead_(0U),
      evtCount_(0U),
      snapSeq_(0UL) {
    memset(candidateSsid_, 0, sizeof(candidateSsid_));
    memset(cachedScans_, 0, sizeof(cachedScans_));
    memset(events_, 0, sizeof(events_));
}

NetworkConfigLoadReport WiFiManager::init() {
    state_ = NetworkState::NET_INITIALIZING;
    driver_.init();

    const NetworkConfigLoadReport rep = configStore_.load(cfg_, identity_.getHostname());
    if (cfg_.hostname[0] != '\0') {
        identity_.setCustomHostname(cfg_.hostname);
    }
    if (cfg_.deviceName[0] != '\0') {
        identity_.setDeviceName(cfg_.deviceName);
    }
    driver_.setHostname(identity_.getHostname());
    initialized_ = true;

    const hal::TimeMs nowMs = clock_.millis();
    if (cfg_.operatingMode == WiFiOperatingMode::WIFI_DISABLED) {
        driver_.setMode(WiFiOperatingMode::WIFI_DISABLED);
        state_    = NetworkState::NET_DISABLED;
        staState_ = StaLinkState::STA_OFF;
        apState_  = ApLinkState::AP_OFF;
    } else if (cfg_.operatingMode == WiFiOperatingMode::ACCESS_POINT) {
        char apPass[16];
        configStore_.getOrCreateDeviceApPassword(apPass, sizeof(apPass));
        driver_.setMode(WiFiOperatingMode::ACCESS_POINT);
        driver_.startSoftAp(identity_.getApSsid(), apPass, cfg_.apIp, cfg_.apSubnet, cfg_.apChannel,
                            cfg_.apMaxClients);
        state_    = NetworkState::NET_ACCESS_POINT_ACTIVE;
        staState_ = StaLinkState::STA_OFF;
        apState_  = ApLinkState::AP_LOCAL_ACTIVE;
    } else if (!cfg_.hasStaCredentials) {
        driver_.setMode(WiFiOperatingMode::STATION);
        state_    = NetworkState::NET_UNPROVISIONED;
        staState_ = StaLinkState::STA_IDLE;
        apState_  = ApLinkState::AP_OFF;
    } else {
        const WiFiOperatingMode targetMode =
            (cfg_.operatingMode == WiFiOperatingMode::AP_STATION &&
             cfg_.apPolicy == ApAvailabilityPolicy::EXPLICIT_LOCAL_AP)
                ? WiFiOperatingMode::AP_STATION
                : WiFiOperatingMode::STATION;
        driver_.setMode(targetMode);
        if (targetMode == WiFiOperatingMode::AP_STATION) {
            char apPass[16];
            configStore_.getOrCreateDeviceApPassword(apPass, sizeof(apPass));
            driver_.startSoftAp(identity_.getApSsid(), apPass, cfg_.apIp, cfg_.apSubnet,
                                cfg_.apChannel, cfg_.apMaxClients);
            apState_ = ApLinkState::AP_LOCAL_ACTIVE;
        }
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = nowMs;
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    }

    refreshAvailability();
    return rep;
}

uint32_t WiFiManager::computeBackoffSec(uint8_t failureCount) const {
    uint32_t delaySec = app_config::WIFI_RECONNECT_BASE_SEC;
    const uint8_t shift = (failureCount > 6U) ? 6U : failureCount;
    for (uint8_t i = 0U; i < shift; ++i) {
        delaySec *= 2UL;
        if (delaySec >= app_config::WIFI_RECONNECT_MAX_SEC) {
            return app_config::WIFI_RECONNECT_MAX_SEC;
        }
    }
    return delaySec;
}

void WiFiManager::pushEvent(NetworkEventType type, hal::TimeMs nowMs,
                            WiFiDisconnectReason reason) {
    if (evtCount_ >= app_config::IPC_NET_EVT_QUEUE_DEPTH) {
        // Evict oldest event to preserve newest state transition
        evtHead_ = (evtHead_ + 1U) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
        --evtCount_;
    }
    const size_t tail = (evtHead_ + evtCount_) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
    events_[tail]     = {type, nowMs, reason, driver_.getSoftApClientCount()};
    ++evtCount_;
}

bool WiFiManager::popEvent(NetworkEvent& outEvt) {
    if (evtCount_ == 0U) {
        return false;
    }
    outEvt   = events_[evtHead_];
    evtHead_ = (evtHead_ + 1U) % app_config::IPC_NET_EVT_QUEUE_DEPTH;
    --evtCount_;
    return true;
}

void WiFiManager::scheduleReconnect(hal::TimeMs nowMs, WiFiDisconnectReason reason) {
    lastDisconnectReason_ = reason;
    if (consecutiveFailures_ < 255U) {
        ++consecutiveFailures_;
    }

    if (candidateTestActive_) {
        candidateTestActive_    = false;
        candidateTestSucceeded_ = false;
        candidateTestFailed_    = true;
        state_                  = NetworkState::NET_PROVISIONING;
        staState_               = StaLinkState::STA_FAILED;
        return;
    }

    // Section 14: Avoid continuously retrying confirmed invalid credentials!
    if (reason == WiFiDisconnectReason::REASON_AUTH_FAILED) {
        authFailureHalted_ = true;
        state_             = NetworkState::NET_CONNECTION_FAILED;
        staState_          = StaLinkState::STA_FAILED;
        return;
    }

    if (!cfg_.autoReconnectEnabled || !cfg_.hasStaCredentials ||
        consecutiveFailures_ > app_config::WIFI_MAX_CONSECUTIVE_FAILURES) {
        state_    = NetworkState::NET_CONNECTION_FAILED;
        staState_ = StaLinkState::STA_FAILED;
        return;
    }

    const uint32_t backoffSec = computeBackoffSec(consecutiveFailures_ - 1U);
    nextReconnectMs_          = nowMs + (backoffSec * 1000UL);
    state_                    = NetworkState::NET_RECONNECT_WAIT;
    staState_                 = StaLinkState::STA_DISCONNECTED;
}

void WiFiManager::processDriverEvents(hal::TimeMs nowMs) {
    WiFiDriverEvent de{};
    while (driver_.popDriverEvent(de)) {
        switch (de.type) {
            case NetworkEventType::EVT_STA_CONNECTED:
                staState_ = StaLinkState::STA_ASSOCIATED_NO_IP;
                pushEvent(de.type, nowMs);
                break;

            case NetworkEventType::EVT_STA_GOT_IP:
                staState_            = StaLinkState::STA_CONNECTED;
                connectedSinceMs_    = nowMs;
                consecutiveFailures_ = 0U;
                authFailureHalted_   = false;
                lastDisconnectReason_ = WiFiDisconnectReason::REASON_NONE;
                if (candidateTestActive_) {
                    candidateTestActive_    = false;
                    candidateTestSucceeded_ = true;
                    candidateTestFailed_    = false;
                } else {
                    state_ = NetworkState::NET_CONNECTED;
                }
                pushEvent(de.type, nowMs);
                break;

            case NetworkEventType::EVT_STA_AUTH_FAILED:
                internetKnown_    = false;
                internetVerified_ = false;
                pushEvent(de.type, nowMs, WiFiDisconnectReason::REASON_AUTH_FAILED);
                scheduleReconnect(nowMs, WiFiDisconnectReason::REASON_AUTH_FAILED);
                break;

            case NetworkEventType::EVT_STA_DISCONNECTED:
                internetKnown_    = false;
                internetVerified_ = false;
                pushEvent(de.type, nowMs, de.reason);
                if (state_ != NetworkState::NET_DISABLED &&
                    de.reason != WiFiDisconnectReason::REASON_USER_REQUESTED) {
                    scheduleReconnect(nowMs, de.reason);
                } else {
                    staState_ = StaLinkState::STA_DISCONNECTED;
                }
                break;

            case NetworkEventType::EVT_SCAN_COMPLETE:
                cachedScanCount_ =
                    driver_.collectScanResults(cachedScans_, app_config::WIFI_MAX_SCAN_RESULTS);
                scanStatus_ = ScanStatus::SCAN_COMPLETE;
                if (state_ == NetworkState::NET_SCANNING) {
                    state_ = (apState_ == ApLinkState::AP_PROVISIONING_ACTIVE)
                                 ? NetworkState::NET_PROVISIONING
                                 : (staState_ == StaLinkState::STA_CONNECTED
                                        ? NetworkState::NET_CONNECTED
                                        : NetworkState::NET_UNPROVISIONED);
                }
                pushEvent(de.type, nowMs);
                break;

            case NetworkEventType::EVT_AP_STARTED:
            case NetworkEventType::EVT_AP_STOPPED:
            case NetworkEventType::EVT_AP_CLIENT_CONNECTED:
            case NetworkEventType::EVT_AP_CLIENT_DISCONNECTED:
                pushEvent(de.type, nowMs);
                break;

            default:
                break;
        }
    }
}

void WiFiManager::tick() {
    if (!initialized_) {
        return;
    }
    const hal::TimeMs nowMs = clock_.millis();
    processDriverEvents(nowMs);

    // Check async scan completion if driver didn't emit an event
    if (scanStatus_ == ScanStatus::SCAN_IN_PROGRESS && driver_.isScanComplete()) {
        cachedScanCount_ =
            driver_.collectScanResults(cachedScans_, app_config::WIFI_MAX_SCAN_RESULTS);
        scanStatus_ = ScanStatus::SCAN_COMPLETE;
        if (state_ == NetworkState::NET_SCANNING) {
            state_ = (apState_ == ApLinkState::AP_PROVISIONING_ACTIVE)
                         ? NetworkState::NET_PROVISIONING
                         : NetworkState::NET_UNPROVISIONED;
        }
    }

    // Check STA connection or DHCP timeout
    if ((state_ == NetworkState::NET_CONNECTING || candidateTestActive_) &&
        (staState_ == StaLinkState::STA_CONNECTING ||
         staState_ == StaLinkState::STA_ASSOCIATED_NO_IP) &&
        (nowMs - connectStartMs_) >= app_config::WIFI_STA_CONNECT_TIMEOUT_MS) {
        const WiFiDisconnectReason reason =
            (staState_ == StaLinkState::STA_ASSOCIATED_NO_IP)
                ? WiFiDisconnectReason::REASON_DHCP_FAILED
                : WiFiDisconnectReason::REASON_CONNECT_TIMEOUT;
        driver_.disconnectSta();
        scheduleReconnect(nowMs, reason);
    }

    // Execute scheduled exponential-backoff reconnection (non-blocking)
    if (state_ == NetworkState::NET_RECONNECT_WAIT && !authFailureHalted_ &&
        static_cast<int32_t>(nowMs - nextReconnectMs_) >= 0) {
        ++reconnectCount_;
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = nowMs;
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    }

    refreshAvailability();
}

void WiFiManager::refreshAvailability() {
    if (state_ == NetworkState::NET_DISABLED) {
        availability_ = NetworkAvailability::RADIO_DISABLED;
        return;
    }
    if (staState_ == StaLinkState::STA_CONNECTED && driver_.hasStaIp()) {
        if (internetKnown_) {
            availability_ = internetVerified_ ? NetworkAvailability::INTERNET_VERIFIED
                                              : NetworkAvailability::INTERNET_UNAVAILABLE;
        } else {
            availability_ = NetworkAvailability::LOCAL_IP_ASSIGNED;
        }
        return;
    }
    if (staState_ == StaLinkState::STA_ASSOCIATED_NO_IP) {
        availability_ = NetworkAvailability::ASSOCIATED_NO_IP;
        return;
    }
    availability_ = NetworkAvailability::RADIO_ENABLED_UNASSOCIATED;
}

bool WiFiManager::enterProvisioningAp(const char* wpa2Password) {
    if (!initialized_ || wpa2Password == nullptr || strlen(wpa2Password) < 8U) {
        return false;
    }
    // Use AP_STATION so TankView can scan & asynchronously verify candidate STA credentials
    driver_.setMode(WiFiOperatingMode::AP_STATION);
    if (!driver_.startSoftAp(identity_.getApSsid(), wpa2Password, cfg_.apIp, cfg_.apSubnet,
                             cfg_.apChannel, cfg_.apMaxClients)) {
        return false;
    }
    apState_ = ApLinkState::AP_PROVISIONING_ACTIVE;
    state_   = NetworkState::NET_PROVISIONING;
    pushEvent(NetworkEventType::EVT_PROVISIONING_STARTED, clock_.millis());
    refreshAvailability();
    return true;
}

bool WiFiManager::exitProvisioningAp(bool preserveConnectedSta) {
    if (!initialized_) {
        return false;
    }
    candidateTestActive_ = false;
    driver_.stopSoftAp();
    apState_          = ApLinkState::AP_OFF;
    provRemainingSec_ = 0UL;

    if (preserveConnectedSta && staState_ == StaLinkState::STA_CONNECTED) {
        driver_.setMode(WiFiOperatingMode::STATION);
        state_ = NetworkState::NET_CONNECTED;
    } else if (cfg_.hasStaCredentials && cfg_.operatingMode != WiFiOperatingMode::WIFI_DISABLED) {
        driver_.setMode(WiFiOperatingMode::STATION);
        state_          = NetworkState::NET_CONNECTING;
        staState_       = StaLinkState::STA_CONNECTING;
        connectStartMs_ = clock_.millis();
        driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
    } else {
        driver_.setMode(WiFiOperatingMode::STATION);
        state_    = NetworkState::NET_UNPROVISIONED;
        staState_ = StaLinkState::STA_IDLE;
    }
    refreshAvailability();
    return true;
}

bool WiFiManager::beginCandidateStaTest(const char* ssid, const char* password) {
    if (!NetworkConfigStore::validateStaCredentials(ssid, password)) {
        return false;
    }
    // Drain any stale pre-candidate STA events so old GOT_IP/DISCONNECT cannot spoof candidate result!
    processDriverEvents(clock_.millis());

    candidateTestActive_    = true;
    candidateTestSucceeded_ = false;
    candidateTestFailed_    = false;
    strncpy(candidateSsid_, ssid, sizeof(candidateSsid_) - 1U);
    candidateSsid_[sizeof(candidateSsid_) - 1U] = '\0';

    connectStartMs_ = clock_.millis();
    staState_       = StaLinkState::STA_CONNECTING;
    driver_.setMode(WiFiOperatingMode::AP_STATION);
    return driver_.startStaConnect(ssid, password, nullptr);
}

bool WiFiManager::commitCandidateCredentials(const char* ssid, const char* password) {
    if (!candidateTestSucceeded_ || !NetworkConfigStore::validateStaCredentials(ssid, password)) {
        return false;
    }
    NetworkConfiguration updated = cfg_;
    updated.hasStaCredentials    = true;
    updated.operatingMode        = WiFiOperatingMode::STATION;
    strncpy(updated.staSsid, ssid, sizeof(updated.staSsid) - 1U);
    updated.staSsid[sizeof(updated.staSsid) - 1U] = '\0';
    strncpy(updated.staPassword, password, sizeof(updated.staPassword) - 1U);
    updated.staPassword[sizeof(updated.staPassword) - 1U] = '\0';
    strncpy(updated.lastConnectedSsid, ssid, sizeof(updated.lastConnectedSsid) - 1U);
    updated.lastSuccessfulChannel = driver_.getStaChannel();
    ++updated.networkConfigRevision;

    if (configStore_.save(updated) != storage::StorageResult::SUCCESS) {
        return false;
    }
    cfg_                 = updated;
    authFailureHalted_   = false;
    consecutiveFailures_ = 0U;
    pushEvent(NetworkEventType::EVT_PROVISIONING_COMPLETED, clock_.millis());
    return true;
}

void WiFiManager::abortCandidateStaTest() {
    candidateTestActive_    = false;
    candidateTestSucceeded_ = false;
    candidateTestFailed_    = false;
    driver_.disconnectSta();
    staState_ = StaLinkState::STA_IDLE;
}

NetworkCommandResult WiFiManager::requestAsyncScan() {
    const hal::TimeMs nowMs = clock_.millis();
    if (state_ == NetworkState::NET_DISABLED) {
        return {NetworkCommandResultCode::RES_REJECTED_STATE, "wifi_disabled"};
    }
    if (lastScanMs_ != 0UL && (nowMs - lastScanMs_) < app_config::WIFI_MIN_SCAN_INTERVAL_MS) {
        scanStatus_ = ScanStatus::SCAN_RATE_LIMITED;
        return {NetworkCommandResultCode::RES_REJECTED_RATE_LIMITED, "scan_rate_limit"};
    }
    lastScanMs_ = nowMs;
    scanStatus_ = ScanStatus::SCAN_IN_PROGRESS;
    if (!driver_.startAsyncScan()) {
        scanStatus_ = ScanStatus::SCAN_FAILED;
        return {NetworkCommandResultCode::RES_FAILED, "scan_start_err"};
    }
    if (apState_ == ApLinkState::AP_OFF) {
        state_ = NetworkState::NET_SCANNING;
    }
    return {NetworkCommandResultCode::RES_ACCEPTED, "scan_started"};
}

size_t WiFiManager::getCachedScanResults(ScannedNetworkInfo* outBuf, size_t maxResults) const {
    if (outBuf == nullptr || maxResults == 0U) {
        return 0U;
    }
    const size_t n = (cachedScanCount_ < maxResults) ? cachedScanCount_ : maxResults;
    for (size_t i = 0U; i < n; ++i) {
        outBuf[i] = cachedScans_[i];
    }
    return n;
}

storage::StorageResult WiFiManager::resetNetworkConfiguration() {
    driver_.disconnectSta();
    driver_.stopSoftAp();
    const storage::StorageResult st = configStore_.resetNetworkConfig();
    cfg_                            = NetworkConfiguration::createDefault(identity_.getHostname());
    staState_                       = StaLinkState::STA_IDLE;
    apState_                        = ApLinkState::AP_OFF;
    state_                          = NetworkState::NET_UNPROVISIONED;
    consecutiveFailures_            = 0U;
    authFailureHalted_              = false;
    internetKnown_                  = false;
    internetVerified_               = false;
    refreshAvailability();
    return st;
}

NetworkCommandResult WiFiManager::executeCommand(const NetworkCommand& cmd) {
    const hal::TimeMs nowMs = clock_.millis();
    if (!cmd.authorized) {
        return {NetworkCommandResultCode::RES_REJECTED_UNAUTHORIZED, "unauthorized"};
    }
    if (cmd.expiresAtMs != 0UL && static_cast<int32_t>(nowMs - cmd.expiresAtMs) > 0) {
        return {NetworkCommandResultCode::RES_REJECTED_EXPIRED, "cmd_expired"};
    }

    switch (cmd.type) {
        case NetworkCommandType::DISABLE_WIFI:
            cfg_.operatingMode = WiFiOperatingMode::WIFI_DISABLED;
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            driver_.disconnectSta();
            driver_.stopSoftAp();
            driver_.setMode(WiFiOperatingMode::WIFI_DISABLED);
            state_    = NetworkState::NET_DISABLED;
            staState_ = StaLinkState::STA_OFF;
            apState_  = ApLinkState::AP_OFF;
            refreshAvailability();
            return {NetworkCommandResultCode::RES_ACCEPTED, "wifi_disabled"};

        case NetworkCommandType::ENABLE_WIFI:
            cfg_.operatingMode = WiFiOperatingMode::STATION;
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            init();
            return {NetworkCommandResultCode::RES_ACCEPTED, "wifi_enabled"};

        case NetworkCommandType::SET_WIFI_MODE:
            cfg_.operatingMode = cmd.targetMode;
            if (cmd.targetMode == WiFiOperatingMode::ACCESS_POINT ||
                cmd.targetMode == WiFiOperatingMode::AP_STATION) {
                cfg_.apPolicy = ApAvailabilityPolicy::EXPLICIT_LOCAL_AP;
            }
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            init();
            return {NetworkCommandResultCode::RES_ACCEPTED, "mode_updated"};

        case NetworkCommandType::START_SCAN:
            return requestAsyncScan();

        case NetworkCommandType::CONNECT_NETWORK:
            if (!NetworkConfigStore::validateStaCredentials(cmd.ssid, cmd.password)) {
                return {NetworkCommandResultCode::RES_REJECTED_INVALID_ARG, "invalid_creds"};
            }
            strncpy(cfg_.staSsid, cmd.ssid, sizeof(cfg_.staSsid) - 1U);
            strncpy(cfg_.staPassword, cmd.password, sizeof(cfg_.staPassword) - 1U);
            cfg_.hasStaCredentials = true;
            cfg_.operatingMode     = WiFiOperatingMode::STATION;
            ++cfg_.networkConfigRevision;
            configStore_.save(cfg_);
            authFailureHalted_   = false;
            consecutiveFailures_ = 0U;
            state_               = NetworkState::NET_CONNECTING;
            staState_            = StaLinkState::STA_CONNECTING;
            connectStartMs_      = nowMs;
            driver_.setMode(WiFiOperatingMode::STATION);
            driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                    cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
            return {NetworkCommandResultCode::RES_ACCEPTED, "connecting"};

        case NetworkCommandType::DISCONNECT_NETWORK:
            driver_.disconnectSta();
            state_    = NetworkState::NET_DISCONNECTED;
            staState_ = StaLinkState::STA_DISCONNECTED;
            refreshAvailability();
            return {NetworkCommandResultCode::RES_ACCEPTED, "disconnected"};

        case NetworkCommandType::RECONNECT_NETWORK:
            if (!cfg_.hasStaCredentials) {
                return {NetworkCommandResultCode::RES_REJECTED_STATE, "no_creds"};
            }
            authFailureHalted_   = false;
            consecutiveFailures_ = 0U;
            state_               = NetworkState::NET_CONNECTING;
            staState_            = StaLinkState::STA_CONNECTING;
            connectStartMs_      = nowMs;
            driver_.setMode(WiFiOperatingMode::STATION);
            driver_.startStaConnect(cfg_.staSsid, cfg_.staPassword,
                                    cfg_.staticIp.enabled ? &cfg_.staticIp : nullptr);
            return {NetworkCommandResultCode::RES_ACCEPTED, "reconnecting"};

        case NetworkCommandType::RESET_NETWORK_CONFIGURATION:
            resetNetworkConfiguration();
            return {NetworkCommandResultCode::RES_ACCEPTED, "net_reset"};

        default:
            return {NetworkCommandResultCode::RES_REJECTED_INVALID_ARG, "unsupported_cmd"};
    }
}

void WiFiManager::setInternetStatus(bool verified, bool known) {
    internetKnown_    = known;
    internetVerified_ = verified;
    refreshAvailability();
}

void WiFiManager::setTimeSyncTelemetry(timesvc::TimeValidity validity, uint64_t lastEpochSec,
                                       uint32_t syncAgeSec) {
    timeValidity_         = validity;
    lastTimeSyncEpochSec_ = lastEpochSec;
    timeSyncAgeSec_       = syncAgeSec;
}

NetworkTelemetrySnapshot WiFiManager::getTelemetrySnapshot() const {
    NetworkTelemetrySnapshot t{};
    t.wifiEnabled             = (state_ != NetworkState::NET_DISABLED);
    t.configuredMode          = cfg_.operatingMode;
    t.networkState            = state_;
    t.staState                = staState_;
    t.apState                 = apState_;
    t.availability            = availability_;
    if (staState_ == StaLinkState::STA_CONNECTED || staState_ == StaLinkState::STA_CONNECTING) {
        strncpy(t.connectedSsid, candidateTestActive_ ? candidateSsid_ : cfg_.staSsid,
                sizeof(t.connectedSsid) - 1U);
    }
    t.rssiDbm = driver_.getRssiDbm();
    driver_.getLocalIpStr(t.localIp, sizeof(t.localIp));
    driver_.getGatewayIpStr(t.gatewayIp, sizeof(t.gatewayIp));
    snprintf(t.apIp, sizeof(t.apIp), "%u.%u.%u.%u", cfg_.apIp[0], cfg_.apIp[1], cfg_.apIp[2],
             cfg_.apIp[3]);
    strncpy(t.hostname, identity_.getHostname(), sizeof(t.hostname) - 1U);
    strncpy(t.apSsid, identity_.getApSsid(), sizeof(t.apSsid) - 1U);

    t.apClientCount           = driver_.getSoftApClientCount();
    t.connectionDurationSec   = (staState_ == StaLinkState::STA_CONNECTED)
                                    ? ((clock_.millis() - connectedSinceMs_) / 1000UL)
                                    : 0UL;
    t.reconnectCount          = reconnectCount_;
    t.consecutiveFailures     = consecutiveFailures_;
    t.lastDisconnectReason    = lastDisconnectReason_;
    t.provisioningActive      = (apState_ == ApLinkState::AP_PROVISIONING_ACTIVE);
    t.provisioningRemainingSec = provRemainingSec_;
    t.mdnsActive              = mdnsActive_;

    t.timeValidity            = timeValidity_;
    t.lastTimeSyncEpochSec    = lastTimeSyncEpochSec_;
    t.timeSyncAgeSec          = timeSyncAgeSec_;
    t.timezoneOffsetMinutes   = cfg_.timezoneOffsetMinutes;
    t.scanStatus              = scanStatus_;
    t.cachedScanCount         = static_cast<uint8_t>(cachedScanCount_);
    t.networkTaskHealthy      = initialized_;
    t.networkConfigRevision   = cfg_.networkConfigRevision;
    t.snapshotSequence        = ++snapSeq_;
    return t;
}

}  // namespace network
}  // namespace tankview
