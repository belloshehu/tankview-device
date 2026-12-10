#include "BleManager.h"
#include "feature_config.h"
#if ENABLE_EXTENDED_DIAGNOSTICS
#include "PredictiveMaintenanceEngine.h"
#endif

#include <stdio.h>
#include <string.h>

#include "CryptoRng.h"
#include "feature_config.h"

namespace tankview {
namespace ble {

BleManager::BleManager(const BleServiceDependencies& deps, IBleTransport& transport,
                       auth::AuthenticationManager* authManager,
                       auth::PhysicalAuthorizationService* physicalAuth,
                       auth::SecurityAuditService* auditService)
    : deps_(deps),
      transport_(transport),
      security_(*deps.clock, authManager, physicalAuth, auditService),
      resourcePolicy_(deps.resourceManager),
      telemetryAdapter_(deps_),
      commandAdapter_(deps_),
      configAdapter_(deps_),
      historyManager_(deps_),
      provAdapter_(deps_),
      state_(BleLifecycleState::BLE_DISABLED),
      enabled_(false),
      initialized_(false),
      advertising_(false),
      connected_(false),
      connHandle_(0xFFFFU),
      negotiatedMtu_(app_config::BLE_DEFAULT_ATT_MTU),
      subMask_(BLE_SUB_NONE),
      nextMsgId_(1U),
      nextSeq_(1U),
      capabilityFlags_(BLE_CAP_NONE),
      supportedProfilesMask_(0x07U),  // STANDALONE(1) | LOCAL_WEB(2) | MOBILE(4)
      lastLiveTeleMs_(0U),
      lastPredTeleMs_(0U),
      lastDiagTeleMs_(0U),
      lastSnapRev_(0UL),
      lastConfigRev_(0UL),
      lastFaultCount_(0UL),
      rxFrames_(0UL),
      txFrames_(0UL),
      rxErrors_(0UL),
      txDropped_(0UL),
      rejectedConnections_(0UL),
      disconnectCount_(0UL) {
    memset(advName_, 0, sizeof(advName_));
    memset(inbound_, 0, sizeof(inbound_));
    memset(outbound_, 0, sizeof(outbound_));
    snprintf(advName_, sizeof(advName_), "TankView-000000");
}

void BleManager::updateCapabilityFlags() {
    capabilityFlags_ = BLE_CAP_FLOAT_SWITCH | BLE_CAP_RESISTIVE_REED | BLE_CAP_PRESSURE_HX710 |
                       BLE_CAP_WIFI_PROVISIONING | BLE_CAP_HISTORY_TRANSFER |
                       BLE_CAP_PREDICTIVE_ADVISORY | BLE_CAP_LE_SECURE_CONN |
                       BLE_CAP_PHYSICAL_PAIRING | BLE_CAP_CALIBRATION;
#if ENABLE_WEB_SERVER
    capabilityFlags_ |= BLE_CAP_LOCAL_WEB;
#endif
#if ENABLE_OTA
    capabilityFlags_ |= BLE_CAP_SIGNED_OTA | BLE_CAP_OTA_ROLLBACK;
#endif
}

bool BleManager::init(bool startAdv) {
#if !ENABLE_BLE
    (void)startAdv;
    state_ = BleLifecycleState::BLE_DISABLED;
    return false;
#else
    if (!resourcePolicy_.allowBleInit()) {
        state_ = BleLifecycleState::BLE_RESOURCE_RESTRICTED;
        return false;
    }

    state_ = BleLifecycleState::BLE_INITIALIZING;
    updateCapabilityFlags();

    BleDeviceInfoPayload devInfo{};
    snprintf(devInfo.manufacturer, sizeof(devInfo.manufacturer), "Sightek Nigeria Ltd");
    snprintf(devInfo.model, sizeof(devInfo.model), "TankView 2.0");
    if (deps_.identity) {
        const auto& id = deps_.identity->getInfo();
        snprintf(advName_, sizeof(advName_), "%s", id.apSsid);  // e.g. "TankView-8F32A1"
        snprintf(devInfo.deviceId, sizeof(devInfo.deviceId), "%s", id.deviceId);
        snprintf(devInfo.hardwareRev, sizeof(devInfo.hardwareRev), "%s", id.hardwareRevision);
        snprintf(devInfo.firmwareRev, sizeof(devInfo.firmwareRev), "%s", id.firmwareVersion);
    } else {
        snprintf(advName_, sizeof(advName_), "TankView-000000");
        snprintf(devInfo.deviceId, sizeof(devInfo.deviceId), "TV-000000");
        snprintf(devInfo.hardwareRev, sizeof(devInfo.hardwareRev), "V2");
        snprintf(devInfo.firmwareRev, sizeof(devInfo.firmwareRev), "2.0.0-p15");
    }
    devInfo.protocolVersion       = app_config::BLE_PROTOCOL_VERSION;
    devInfo.minProtocolVersion    = app_config::BLE_PROTOCOL_VERSION;
    devInfo.capabilitiesMask      = capabilityFlags_;
    devInfo.supportedProfilesMask = supportedProfilesMask_;

    if (!transport_.init(advName_, devInfo, this)) {
        state_       = BleLifecycleState::BLE_FAULT;
        initialized_ = false;
        return false;
    }

    initialized_ = true;
    enabled_     = true;
    state_       = BleLifecycleState::BLE_IDLE;
    if (startAdv) {
        startAdvertising();
    }
    return true;
#endif
}

void BleManager::shutdown() {
    if (connected_) {
        disconnectActiveClient();
    }
    stopAdvertising();
    historyManager_.cancelTransfer("ble_shutdown");
    configAdapter_.cancelCalibrationOnDisconnect();
    security_.closePairingWindow();
    reassembler_.reset();
    memset(inbound_, 0, sizeof(inbound_));
    memset(outbound_, 0, sizeof(outbound_));
    if (initialized_) {
        transport_.shutdown();
        initialized_ = false;
    }
    enabled_ = false;
    state_   = BleLifecycleState::BLE_DISABLED;
}

void BleManager::setEnabled(bool enabled) {
    if (enabled == enabled_) {
        return;
    }
    if (enabled) {
        if (!initialized_) {
            init(true);
        } else {
            enabled_ = true;
            startAdvertising();
        }
    } else {
        if (connected_) {
            disconnectActiveClient();
        }
        stopAdvertising();
        enabled_ = false;
        state_   = BleLifecycleState::BLE_IDLE;
    }
}

bool BleManager::startAdvertising() {
    if (!initialized_ || !enabled_) {
        return false;
    }
    if (!resourcePolicy_.allowAdvertising()) {
        state_ = BleLifecycleState::BLE_RESOURCE_RESTRICTED;
        return false;
    }
    if (connected_) {
        return false;
    }
    if (!transport_.startAdvertising(advName_, app_config::BLE_ADV_INTERVAL_MIN_UNITS,
                                     app_config::BLE_ADV_INTERVAL_MAX_UNITS, capabilityFlags_,
                                     security_.isPairingWindowOpen())) {
        state_ = BleLifecycleState::BLE_FAULT;
        return false;
    }
    advertising_ = true;
    state_       = BleLifecycleState::BLE_ADVERTISING;
    return true;
}

void BleManager::stopAdvertising() {
    if (advertising_) {
        transport_.stopAdvertising();
        advertising_ = false;
    }
    if (initialized_ && !connected_ && state_ == BleLifecycleState::BLE_ADVERTISING) {
        state_ = BleLifecycleState::BLE_IDLE;
    }
}

bool BleManager::openPhysicalPairingWindow(uint32_t ttlSec) {
    if (!initialized_ || !enabled_) {
        return false;
    }
    const bool ok = security_.openPairingWindow(ttlSec);
    if (ok && !connected_ && advertising_) {
        // Refresh advertising flags so mobile app sees pairingAvailable = true
        transport_.startAdvertising(advName_, app_config::BLE_ADV_INTERVAL_MIN_UNITS,
                                    app_config::BLE_ADV_INTERVAL_MAX_UNITS, capabilityFlags_, true);
    }
    return ok;
}

void BleManager::closePhysicalPairingWindow() {
    security_.closePairingWindow();
    if (initialized_ && !connected_ && advertising_) {
        transport_.startAdvertising(advName_, app_config::BLE_ADV_INTERVAL_MIN_UNITS,
                                    app_config::BLE_ADV_INTERVAL_MAX_UNITS, capabilityFlags_, false);
    }
}

void BleManager::disconnectActiveClient() {
    if (!connected_) {
        return;
    }
    state_ = BleLifecycleState::BLE_DISCONNECTING;
    transport_.disconnectClient(connHandle_);
}

BleErrorCode BleManager::revokeTrustedDevice(size_t index, bool authorized) {
    const BleBondRecord* rec = security_.getBondAt(index);
    if (!rec) {
        return BleErrorCode::ERR_BOND_NOT_FOUND;
    }
    uint8_t addr[6];
    memcpy(addr, rec->peerAddr, 6U);
    const uint8_t addrType = rec->addrType;
    const BleErrorCode err = security_.revokeBond(addr, authorized);
    if (err == BleErrorCode::ERR_OK) {
        transport_.removeBond(addr, addrType);
    }
    return err;
}

BleErrorCode BleManager::clearAllTrustedDevices(bool physicalAuthorized) {
    const BleErrorCode err = security_.clearAllBondsForOwnershipTransfer(physicalAuthorized);
    if (err == BleErrorCode::ERR_OK) {
        transport_.clearAllBonds();
        if (connected_) {
            disconnectActiveClient();
        }
    }
    return err;
}

void BleManager::notifyCommandResult(const commands::CommandResultRecord& rec) {
    if (!connected_ || !security_.isSessionAuthenticated(connHandle_)) {
        return;
    }
    BleLogicalMessage msg{};
    if (commandAdapter_.encodeCommandResult(rec, 0U, nextSeq_++, msg)) {
        enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY, BleChannel::CHAN_CONTROL_RESULT_IND,
                        true, msg);
    }
}

void BleManager::onTransportConnect(uint16_t connHandle, const uint8_t peerAddr[6],
                                    uint8_t /*addrType*/) {
    if (connected_ || !resourcePolicy_.allowNewConnection(connected_ ? 1U : 0U)) {
        ++rejectedConnections_;
        transport_.disconnectClient(connHandle);
        return;
    }
    connected_     = true;
    advertising_   = false;
    connHandle_    = connHandle;
    negotiatedMtu_ = app_config::BLE_DEFAULT_ATT_MTU;
    subMask_       = BLE_SUB_NONE;
    reassembler_.reset();
    security_.onClientConnected(connHandle, peerAddr);
    state_ = BleLifecycleState::BLE_CONNECTED;
}

void BleManager::onTransportDisconnect(uint16_t connHandle, int /*reason*/) {
    if (!connected_ || connHandle != connHandle_) {
        return;
    }
    // Release communication resources without EVER starting/stopping the physical pump!
    security_.onClientDisconnected(connHandle);
    historyManager_.cancelTransfer("client_disconnected");
    configAdapter_.cancelCalibrationOnDisconnect();
    reassembler_.reset();
    memset(inbound_, 0, sizeof(inbound_));
    memset(outbound_, 0, sizeof(outbound_));
    connected_     = false;
    connHandle_    = 0xFFFFU;
    negotiatedMtu_ = app_config::BLE_DEFAULT_ATT_MTU;
    subMask_       = BLE_SUB_NONE;
    ++disconnectCount_;

    if (enabled_ && resourcePolicy_.allowAdvertising()) {
        startAdvertising();
    } else if (resourcePolicy_.shouldSuspendBle()) {
        state_ = BleLifecycleState::BLE_RESOURCE_RESTRICTED;
    } else {
        state_ = BleLifecycleState::BLE_IDLE;
    }
}

void BleManager::onTransportMtuChanged(uint16_t connHandle, uint16_t newMtu) {
    if (connected_ && connHandle == connHandle_) {
        if (newMtu < app_config::BLE_DEFAULT_ATT_MTU) {
            newMtu = app_config::BLE_DEFAULT_ATT_MTU;
        }
        if (newMtu > app_config::BLE_PREFERRED_ATT_MTU) {
            newMtu = app_config::BLE_PREFERRED_ATT_MTU;
        }
        negotiatedMtu_ = newMtu;
    }
}

void BleManager::onTransportAuthComplete(uint16_t connHandle, const uint8_t peerAddr[6],
                                         uint8_t addrType, bool encrypted,
                                         bool leSecureConnections, bool bonded) {
    if (!connected_ || connHandle != connHandle_) {
        return;
    }
    if (!encrypted || !leSecureConnections) {
        sendError(BleChannel::CHAN_SECURITY_RSP_IND, 0U, BleErrorCode::ERR_LINK_NOT_ENCRYPTED,
                  "le_secure_connections_required");
        disconnectActiveClient();
        return;
    }
    const BleErrorCode err =
        security_.onLinkEncrypted(connHandle, peerAddr, addrType, leSecureConnections, bonded);
    if (err != BleErrorCode::ERR_OK) {
        sendError(BleChannel::CHAN_SECURITY_RSP_IND, 0U, err, bleErrorCodeToStr(err));
        disconnectActiveClient();
        return;
    }
    state_ = BleLifecycleState::BLE_AUTHENTICATING;
}

uint32_t BleManager::onTransportPasskeyRequest() {
    return security_.getCurrentPasskey();
}

void BleManager::onTransportWrite(uint16_t connHandle, BleChannel channel, const uint8_t* data,
                                  size_t len) {
    if (!connected_ || connHandle != connHandle_ || !data || len == 0U ||
        len > app_config::BLE_PREFERRED_ATT_MTU) {
        ++rxErrors_;
        return;
    }
    for (size_t i = 0U; i < app_config::BLE_INBOUND_QUEUE_CAPACITY; ++i) {
        if (!inbound_[i].inUse) {
            inbound_[i].inUse      = true;
            inbound_[i].connHandle = connHandle;
            inbound_[i].channel    = channel;
            inbound_[i].len        = static_cast<uint16_t>(len);
            memcpy(inbound_[i].data, data, len);
            ++rxFrames_;
            return;
        }
    }
    ++rxErrors_;
}

bool BleManager::enqueueOutbound(BleQueuePriority prio, BleChannel channel, bool indicate,
                                 const BleLogicalMessage& msg) {
    // 1. Free slot?
    for (size_t i = 0U; i < app_config::BLE_OUTBOUND_QUEUE_CAPACITY; ++i) {
        if (!outbound_[i].inUse) {
            outbound_[i].inUse    = true;
            outbound_[i].priority = prio;
            outbound_[i].channel  = channel;
            outbound_[i].indicate = indicate;
            outbound_[i].msg      = msg;
            return true;
        }
    }
    // 2. Evict lowest-priority (largest numeric priority) item if incoming is strictly higher priority
    int victim = -1;
    uint8_t worstPrio = static_cast<uint8_t>(prio);
    for (size_t i = 0U; i < app_config::BLE_OUTBOUND_QUEUE_CAPACITY; ++i) {
        if (static_cast<uint8_t>(outbound_[i].priority) > worstPrio) {
            worstPrio = static_cast<uint8_t>(outbound_[i].priority);
            victim    = static_cast<int>(i);
        }
    }
    if (victim >= 0) {
        ++txDropped_;
        outbound_[victim].priority = prio;
        outbound_[victim].channel  = channel;
        outbound_[victim].indicate = indicate;
        outbound_[victim].msg      = msg;
        return true;
    }
    ++txDropped_;
    return false;
}

void BleManager::flushOneOutbound() {
    if (!connected_) {
        return;
    }
    int best = -1;
    uint8_t bestPrio = 0xFFU;
    for (size_t i = 0U; i < app_config::BLE_OUTBOUND_QUEUE_CAPACITY; ++i) {
        if (outbound_[i].inUse && static_cast<uint8_t>(outbound_[i].priority) < bestPrio) {
            bestPrio = static_cast<uint8_t>(outbound_[i].priority);
            best     = static_cast<int>(i);
        }
    }
    if (best < 0) {
        return;
    }

    uint8_t logicalBuf[BLE_LOGICAL_HEADER_BYTES + app_config::BLE_MAX_MESSAGE_PAYLOAD_BYTES];
    size_t  logicalLen = 0U;
    if (!encodeLogicalMessage(outbound_[best].msg, logicalBuf, sizeof(logicalBuf), logicalLen)) {
        outbound_[best].inUse = false;
        ++txDropped_;
        return;
    }

    const uint8_t fragCount = computeFragmentCount(logicalLen, negotiatedMtu_);
    const uint16_t msgId    = nextMsgId_++;
    if (nextMsgId_ == 0U) {
        nextMsgId_ = 1U;
    }

    uint8_t frameBuf[app_config::BLE_PREFERRED_ATT_MTU];
    bool allOk = (fragCount > 0U);
    for (uint8_t f = 0U; f < fragCount && allOk; ++f) {
        size_t frameLen = 0U;
        if (!buildFragmentFrame(app_config::BLE_PROTOCOL_VERSION, msgId, outbound_[best].indicate,
                                negotiatedMtu_, logicalBuf, logicalLen, f, frameBuf,
                                sizeof(frameBuf), frameLen)) {
            allOk = false;
            break;
        }
        allOk = transport_.sendFrame(connHandle_, outbound_[best].channel,
                                     outbound_[best].indicate, frameBuf, frameLen);
        if (allOk) {
            ++txFrames_;
        }
    }
    if (!allOk) {
        ++txDropped_;
    }
    outbound_[best].inUse = false;
}

void BleManager::sendError(BleChannel channel, uint16_t reqId, BleErrorCode code,
                           const char* detail) {
    BleLogicalMessage errMsg{};
    buildErrorMessage(reqId, nextSeq_++, code, detail, errMsg);
    enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY, channel, true, errMsg);
}

void BleManager::processInboundQueue() {
    const hal::TimeMs nowMs = deps_.clock ? deps_.clock->millis() : 0U;
    for (size_t i = 0U; i < app_config::BLE_INBOUND_QUEUE_CAPACITY; ++i) {
        if (!inbound_[i].inUse) {
            continue;
        }
        const uint16_t   chConn  = inbound_[i].connHandle;
        const BleChannel channel = inbound_[i].channel;
        bool             complete = false;
        BleLogicalMessage msg{};
        const BleErrorCode err =
            reassembler_.pushFragment(inbound_[i].data, inbound_[i].len, nowMs, complete, msg);
        inbound_[i].inUse = false;

        if (err != BleErrorCode::ERR_OK) {
            ++rxErrors_;
            const BleChannel rspCh = (channel == BleChannel::CHAN_SECURITY_RX)
                                         ? BleChannel::CHAN_SECURITY_RSP_IND
                                         : BleChannel::CHAN_CONTROL_RESULT_IND;
            sendError(rspCh, 0U, err, bleErrorCodeToStr(err));
            continue;
        }
        if (complete) {
            handleLogicalMessage(chConn, channel, msg);
        }
    }
}

void BleManager::handleLogicalMessage(uint16_t connHandle, BleChannel channel,
                                      const BleLogicalMessage& msg) {
    const BleChannel rspCh = (channel == BleChannel::CHAN_SECURITY_RX)
                                 ? BleChannel::CHAN_SECURITY_RSP_IND
                                 : BleChannel::CHAN_CONTROL_RESULT_IND;

    // 1. Public non-sensitive device discovery request allowed pre-auth
    if (msg.msgType == BleMsgType::MSG_DEVICE_INFO_RSP) {
        BleLogicalMessage rsp{};
        if (telemetryAdapter_.encodeDeviceInfo(msg.reqId, nextSeq_++, capabilityFlags_,
                                               supportedProfilesMask_, rsp)) {
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
        }
        return;
    }

    // 2. Security & Session handshake (requires encrypted LE Secure Connections link!)
    if (msg.msgType == BleMsgType::MSG_AUTH_CHALLENGE_REQ) {
        uint8_t nonce[16];
        BleErrorCode err = BleErrorCode::ERR_OK;
        if (!security_.generateChallenge(connHandle, nonce, err)) {
            sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId, err);
            return;
        }
        BleLogicalMessage rsp{};
        rsp.version = app_config::BLE_PROTOCOL_VERSION;
        rsp.msgType = BleMsgType::MSG_AUTH_CHALLENGE_RSP;
        rsp.reqId   = msg.reqId;
        rsp.seq     = nextSeq_++;
        ByteWriter w(rsp.body, sizeof(rsp.body));
        w.writeBytes(nonce, sizeof(nonce));
        rsp.bodyLen = static_cast<uint16_t>(w.length());
        enqueueOutbound(BleQueuePriority::PRIO_CONFIG, BleChannel::CHAN_SECURITY_RSP_IND, true, rsp);
        return;
    }

    if (msg.msgType == BleMsgType::MSG_AUTH_LOGIN_REQ) {
        ByteReader r(msg.body, msg.bodyLen);
        char username[24];
        char password[app_config::AUTH_MAX_PASSWORD_LEN + 1U];
        username[0] = '\0';
        password[0] = '\0';
        if (!r.readString(username, sizeof(username)) || !r.readString(password, sizeof(password))) {
            auth::CryptoRng::secureZero(password, sizeof(password));
            sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId, BleErrorCode::ERR_MALFORMED_FRAME);
            return;
        }
        BleSessionState sess{};
        const BleErrorCode err = security_.authenticateUser(connHandle, username, password, sess);
        auth::CryptoRng::secureZero(password, sizeof(password));
        if (err != BleErrorCode::ERR_OK) {
            sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId, err);
            return;
        }
        state_ = BleLifecycleState::BLE_AUTHORIZED;
        BleLogicalMessage rsp{};
        rsp.version = app_config::BLE_PROTOCOL_VERSION;
        rsp.msgType = BleMsgType::MSG_AUTH_LOGIN_RSP;
        rsp.reqId   = msg.reqId;
        rsp.seq     = nextSeq_++;
        ByteWriter w(rsp.body, sizeof(rsp.body));
        w.writeU8(static_cast<uint8_t>(sess.role));
        w.writeU32(auth::AuthorizationManager::getPermissionMask(sess.role));
        w.writeU32(app_config::BLE_SESSION_TTL_MS / 1000UL);
        w.writeString(sess.username, 23U);
        rsp.bodyLen = static_cast<uint16_t>(w.length());
        enqueueOutbound(BleQueuePriority::PRIO_CONFIG, BleChannel::CHAN_SECURITY_RSP_IND, true, rsp);
        return;
    }

    if (msg.msgType == BleMsgType::MSG_AUTH_LOGOUT_REQ) {
        security_.logoutCurrentSession("ble_client_logout");
        historyManager_.cancelTransfer("logout");
        configAdapter_.cancelCalibrationOnDisconnect();
        state_ = BleLifecycleState::BLE_AUTHENTICATING;
        BleLogicalMessage rsp{};
        rsp.version = app_config::BLE_PROTOCOL_VERSION;
        rsp.msgType = BleMsgType::MSG_AUTH_SESSION_STATUS;
        rsp.reqId   = msg.reqId;
        rsp.seq     = nextSeq_++;
        rsp.body[0] = 0U;
        rsp.bodyLen = 1U;
        enqueueOutbound(BleQueuePriority::PRIO_CONFIG, BleChannel::CHAN_SECURITY_RSP_IND, true, rsp);
        return;
    }

    // 3. All remaining messages require an encrypted link + active monotonic RBAC session!
    const BleErrorCode baseAuth = security_.checkAccess(connHandle, auth::Permission::PERM_NONE);
    if (baseAuth != BleErrorCode::ERR_OK) {
        sendError(rspCh, msg.reqId, baseAuth);
        return;
    }

    switch (msg.msgType) {
        case BleMsgType::MSG_BOND_LIST_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_SECURITY_AUDIT_READ);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            rsp.version = app_config::BLE_PROTOCOL_VERSION;
            rsp.msgType = BleMsgType::MSG_BOND_LIST_RSP;
            rsp.reqId   = msg.reqId;
            rsp.seq     = nextSeq_++;
            ByteWriter w(rsp.body, sizeof(rsp.body));
            w.writeU8(security_.getBondCount());
            for (size_t i = 0U; i < app_config::BLE_MAX_BONDS; ++i) {
                const BleBondRecord* b = security_.getBondAt(i);
                if (b) {
                    w.writeU8(static_cast<uint8_t>(i));
                    w.writeBytes(b->peerAddr, 6U);
                    w.writeString(b->label, 19U);
                }
            }
            rsp.bodyLen = static_cast<uint16_t>(w.length());
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, BleChannel::CHAN_SECURITY_RSP_IND, true,
                            rsp);
            return;
        }
        case BleMsgType::MSG_BOND_REVOKE_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_SECURITY_CONFIGURE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId, perm);
                return;
            }
            ByteReader r(msg.body, msg.bodyLen);
            uint8_t idx = 0U;
            if (!r.readU8(idx)) {
                sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId,
                          BleErrorCode::ERR_MALFORMED_FRAME);
                return;
            }
            const BleErrorCode rc = revokeTrustedDevice(idx, true);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(BleChannel::CHAN_SECURITY_RSP_IND, msg.reqId, rc);
                return;
            }
            BleLogicalMessage rsp{};
            rsp.version = app_config::BLE_PROTOCOL_VERSION;
            rsp.msgType = BleMsgType::MSG_BOND_REVOKE_RSP;
            rsp.reqId   = msg.reqId;
            rsp.seq     = nextSeq_++;
            rsp.body[0] = idx;
            rsp.bodyLen = 1U;
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, BleChannel::CHAN_SECURITY_RSP_IND, true,
                            rsp);
            return;
        }
        case BleMsgType::MSG_SUB_UPDATE_REQ: {
            ByteReader r(msg.body, msg.bodyLen);
            uint16_t mask = 0U;
            if (!r.readU16(mask)) {
                sendError(rspCh, msg.reqId, BleErrorCode::ERR_MALFORMED_FRAME);
                return;
            }
            subMask_ = static_cast<uint16_t>(mask & BLE_SUB_ALL);
            BleLogicalMessage rsp{};
            rsp.version = app_config::BLE_PROTOCOL_VERSION;
            rsp.msgType = BleMsgType::MSG_SUB_UPDATE_RSP;
            rsp.reqId   = msg.reqId;
            rsp.seq     = nextSeq_++;
            ByteWriter w(rsp.body, sizeof(rsp.body));
            w.writeU16(subMask_);
            rsp.bodyLen = static_cast<uint16_t>(w.length());
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            // Send authoritative snapshot immediately after subscribing (Section 13)
            BleLogicalMessage snap{};
            if ((subMask_ & BLE_SUB_LIVE_SENSOR) != 0U &&
                telemetryAdapter_.encodeLiveTelemetry(nextSeq_++, snap)) {
                enqueueOutbound(BleQueuePriority::PRIO_TELEMETRY, BleChannel::CHAN_TELEMETRY_NOTIFY,
                                false, snap);
            }
            return;
        }
        case BleMsgType::MSG_SNAPSHOT_SYNC_REQ: {
            BleLogicalMessage snap{};
            if (telemetryAdapter_.encodeLiveTelemetry(nextSeq_++, snap)) {
                enqueueOutbound(BleQueuePriority::PRIO_TELEMETRY, BleChannel::CHAN_TELEMETRY_NOTIFY,
                                false, snap);
            }
            if (telemetryAdapter_.encodeSafetyTelemetry(nextSeq_++, snap)) {
                enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY,
                                BleChannel::CHAN_EVENT_INDICATE, true, snap);
            }
            return;
        }
        case BleMsgType::MSG_COMMAND_REQ: {
            BleLogicalMessage rsp{};
            const BleErrorCode rc =
                commandAdapter_.handleCommandRequest(msg, security_.getSession(), nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(BleChannel::CHAN_CONTROL_RESULT_IND, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY,
                            BleChannel::CHAN_CONTROL_RESULT_IND, true, rsp);
            return;
        }
        case BleMsgType::MSG_CONFIG_GET_REQ: {
            BleLogicalMessage rsp{};
            const BleErrorCode rc = configAdapter_.handleConfigGet(msg, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_CONFIG_PATCH_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_PUMP_CONFIGURE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            const BleErrorCode rc = configAdapter_.handleConfigPatch(msg, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            // Publish config-change indication to subscribers (Section 30)
            BleLogicalMessage ev{};
            if (telemetryAdapter_.encodeConfigEvent(nextSeq_++, ev)) {
                enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY,
                                BleChannel::CHAN_EVENT_INDICATE, true, ev);
            }
            return;
        }
        case BleMsgType::MSG_CALIB_START_REQ:
        case BleMsgType::MSG_CALIB_SAMPLE_REQ:
        case BleMsgType::MSG_CALIB_PREVIEW_REQ:
        case BleMsgType::MSG_CALIB_COMMIT_REQ:
        case BleMsgType::MSG_CALIB_CANCEL_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_SENSOR_CALIBRATE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            const BleErrorCode rc = configAdapter_.handleCalibrationMessage(msg, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_HISTORY_START_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_HISTORY_READ);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            if (!resourcePolicy_.allowHistoryTransfer()) {
                sendError(rspCh, msg.reqId, BleErrorCode::ERR_RESOURCE_RESTRICTED,
                          "history_transfer_paused_pressure");
                return;
            }
            BleLogicalMessage first{};
            const BleErrorCode rc = historyManager_.startTransfer(msg, nextSeq_++, first);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_HISTORY, BleChannel::CHAN_HISTORY_DATA_NOTIFY,
                            false, first);
            return;
        }
        case BleMsgType::MSG_HISTORY_CANCEL_REQ: {
            historyManager_.cancelTransfer("client_cancelled");
            return;
        }
        case BleMsgType::MSG_WIFI_STATUS_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_NETWORK_READ);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            provAdapter_.handleWifiStatus(msg, nextSeq_++, rsp);
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_WIFI_SCAN_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_NETWORK_CONFIGURE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            const BleErrorCode rc = provAdapter_.handleWifiScan(msg, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_WIFI_PROV_SET_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_NETWORK_CONFIGURE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            const BleErrorCode rc = provAdapter_.handleWifiProvisionSet(msg, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_WIFI_PROV_CANCEL: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_NETWORK_CONFIGURE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            provAdapter_.handleWifiProvisionCancel(msg, nextSeq_++, rsp);
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_OTA_STATUS_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_DEVICE_READ);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            const BleErrorCode rc =
                telemetryAdapter_.encodeFirmwareStatus(msg.reqId, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_DIAG_SUMMARY_REQ: {
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_PREDICTION_READ);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            BleLogicalMessage rsp{};
            const BleErrorCode rc = telemetryAdapter_.encodeMaintenanceSummary(msg.reqId, nextSeq_++, rsp);
            if (rc != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, rc);
                return;
            }
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
        }
        case BleMsgType::MSG_DIAG_ACK_REQ: {
#if !ENABLE_EXTENDED_DIAGNOSTICS
            sendError(rspCh, msg.reqId, BleErrorCode::ERR_NOT_FOUND);
            return;
#else
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_FAULT_ACKNOWLEDGE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            ByteReader r(msg.body, msg.bodyLen);
            uint32_t findingId = 0UL;
            if (!r.readU32(findingId) || !deps_.maintenanceEngine ||
                !deps_.maintenanceEngine->acknowledgeFinding(findingId)) {
                sendError(rspCh, msg.reqId, BleErrorCode::ERR_NOT_FOUND);
                return;
            }
            BleLogicalMessage rsp{};
            rsp.version = app_config::BLE_PROTOCOL_VERSION;
            rsp.msgType = BleMsgType::MSG_DIAG_ACK_RSP;
            rsp.reqId   = msg.reqId;
            rsp.seq     = nextSeq_++;
            ByteWriter w(rsp.body, sizeof(rsp.body));
            w.writeU32(findingId);
            w.writeU8(0U);  // clearsUnderlyingCondition ALWAYS 0
            rsp.bodyLen = static_cast<uint16_t>(w.length());
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
#endif
        }
        case BleMsgType::MSG_MAINT_RECORD_REQ: {
#if !ENABLE_EXTENDED_DIAGNOSTICS
            sendError(rspCh, msg.reqId, BleErrorCode::ERR_NOT_FOUND);
            return;
#else
            const BleErrorCode perm =
                security_.checkAccess(connHandle, auth::Permission::PERM_FAULT_ACKNOWLEDGE);
            if (perm != BleErrorCode::ERR_OK) {
                sendError(rspCh, msg.reqId, perm);
                return;
            }
            ByteReader r(msg.body, msg.bodyLen);
            uint8_t  catRaw = 0U;
            uint32_t relId  = 0UL;
            char     notes[48];
            notes[0] = '\0';
            if (!r.readU8(catRaw) || !r.readU32(relId) || !r.readString(notes, sizeof(notes)) ||
                !deps_.maintenanceEngine ||
                catRaw >= static_cast<uint8_t>(maintenance::MaintenanceCategory::MAINT_COUNT)) {
                sendError(rspCh, msg.reqId, BleErrorCode::ERR_INVALID_PARAM);
                return;
            }
            uint32_t recId = 0UL;
            const uint32_t cfgRev = deps_.configService ? deps_.configService->getConfigRevision() : 1UL;
            deps_.maintenanceEngine->recordMaintenance(
                static_cast<maintenance::MaintenanceCategory>(catRaw), 0UL, 0UL, false, 0ULL, relId,
                cfgRev, security_.getSession().username, notes, recId);
            BleLogicalMessage rsp{};
            rsp.version = app_config::BLE_PROTOCOL_VERSION;
            rsp.msgType = BleMsgType::MSG_MAINT_RECORD_RSP;
            rsp.reqId   = msg.reqId;
            rsp.seq     = nextSeq_++;
            ByteWriter w(rsp.body, sizeof(rsp.body));
            w.writeU32(recId);
            w.writeU8(1U);  // verificationPending = true
            rsp.bodyLen = static_cast<uint16_t>(w.length());
            enqueueOutbound(BleQueuePriority::PRIO_CONFIG, rspCh, true, rsp);
            return;
#endif
        }
        default:
            sendError(rspCh, msg.reqId, BleErrorCode::ERR_INVALID_PARAM, "unknown_msg_type");
            return;
    }
}

void BleManager::schedulePeriodicTelemetry(hal::TimeMs nowMs) {
    if (!connected_ || !security_.isSessionAuthenticated(connHandle_) || subMask_ == BLE_SUB_NONE) {
        return;
    }
    const uint8_t mult = resourcePolicy_.getTelemetryIntervalMultiplier();
    telemetry::AggregatedTelemetrySnapshot snap{};
    if (deps_.telemetry) {
        snap = deps_.telemetry->getSnapshot();
    }

    // Immediate indication on fault count change or config revision change
    if ((subMask_ & (BLE_SUB_SAFETY_EVENTS | BLE_SUB_FAULT_EVENTS)) != 0U &&
        snap.control.safetyTelemetry.activeFaultCount != lastFaultCount_) {
        lastFaultCount_ = static_cast<uint32_t>(snap.control.safetyTelemetry.activeFaultCount);
        BleLogicalMessage msg{};
        if (telemetryAdapter_.encodeFaultTelemetry(nextSeq_++, msg)) {
            enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY, BleChannel::CHAN_EVENT_INDICATE,
                            true, msg);
        }
    }

    if ((subMask_ & BLE_SUB_CONFIG_CHANGE) != 0U && deps_.configService &&
        deps_.configService->getConfigRevision() != lastConfigRev_) {
        lastConfigRev_ = deps_.configService->getConfigRevision();
        BleLogicalMessage msg{};
        if (telemetryAdapter_.encodeConfigEvent(nextSeq_++, msg)) {
            enqueueOutbound(BleQueuePriority::PRIO_COMMAND_SAFETY, BleChannel::CHAN_EVENT_INDICATE,
                            true, msg);
        }
    }

    // Periodic live telemetry (coalesced — skip unchanged snapshotRevision!)
    if ((subMask_ & (BLE_SUB_LIVE_SENSOR | BLE_SUB_PUMP_STATUS)) != 0U &&
        (nowMs - lastLiveTeleMs_) >= (app_config::BLE_TELEMETRY_LIVE_INTERVAL_MS * mult)) {
        if (snap.snapshotRevision != lastSnapRev_ || lastLiveTeleMs_ == 0U) {
            lastSnapRev_    = snap.snapshotRevision;
            lastLiveTeleMs_ = nowMs;
            BleLogicalMessage msg{};
            if (telemetryAdapter_.encodeLiveTelemetry(nextSeq_++, msg)) {
                enqueueOutbound(BleQueuePriority::PRIO_TELEMETRY,
                                BleChannel::CHAN_TELEMETRY_NOTIFY, false, msg);
            }
        }
    }

    // Periodic prediction updates (~5s * mult)
    if ((subMask_ & BLE_SUB_PREDICTIONS) != 0U &&
        (nowMs - lastPredTeleMs_) >= (app_config::BLE_TELEMETRY_PRED_INTERVAL_MS * mult)) {
        lastPredTeleMs_ = nowMs;
        BleLogicalMessage msg{};
        if (telemetryAdapter_.encodePredictionTelemetry(nextSeq_++, msg)) {
            enqueueOutbound(BleQueuePriority::PRIO_TELEMETRY, BleChannel::CHAN_TELEMETRY_NOTIFY,
                            false, msg);
        }
    }

    // Periodic diagnostics (~15s * mult, suppressed under HIGH/CRITICAL pressure)
    if ((subMask_ & BLE_SUB_DIAGNOSTICS) != 0U && resourcePolicy_.allowDiagnosticsTelemetry() &&
        (nowMs - lastDiagTeleMs_) >= (app_config::BLE_TELEMETRY_DIAG_INTERVAL_MS * mult)) {
        lastDiagTeleMs_ = nowMs;
        BleLogicalMessage msg{};
        if (telemetryAdapter_.encodeDiagnosticsTelemetry(nextSeq_++, getDiagnostics(), msg)) {
            enqueueOutbound(BleQueuePriority::PRIO_DIAGNOSTICS, BleChannel::CHAN_TELEMETRY_NOTIFY,
                            false, msg);
        }
    }
}

void BleManager::tick() {
    if (!initialized_) {
        return;
    }
    const hal::TimeMs nowMs = deps_.clock ? deps_.clock->millis() : 0U;

    security_.tick();
    reassembler_.checkTimeout(nowMs);
    configAdapter_.tick();
    historyManager_.tick();

    // Enforce ResourceManager pressure policy (Section 38)
    if (resourcePolicy_.shouldSuspendBle()) {
        if (historyManager_.isActive()) {
            historyManager_.cancelTransfer("critical_pressure");
        }
        if (connected_) {
            disconnectActiveClient();
        }
        if (advertising_) {
            stopAdvertising();
        }
        state_ = BleLifecycleState::BLE_RESOURCE_RESTRICTED;
        return;
    } else if (state_ == BleLifecycleState::BLE_RESOURCE_RESTRICTED && enabled_ &&
               resourcePolicy_.allowAdvertising()) {
        startAdvertising();
    }

    if (historyManager_.isActive() && !resourcePolicy_.allowHistoryTransfer()) {
        historyManager_.cancelTransfer("pressure_shed");
    }

    // Enforce authentication timeout for connected unauthenticated clients (Section 9)
    if (connected_ && security_.hasAuthTimedOut(nowMs)) {
        sendError(BleChannel::CHAN_SECURITY_RSP_IND, 0U, BleErrorCode::ERR_SESSION_EXPIRED,
                  "auth_timeout");
        disconnectActiveClient();
    }

    processInboundQueue();

    // Advance active bounded historical transfer (1 chunk per tick so live telemetry/commands never starve!)
    if (connected_ && historyManager_.isActive() && resourcePolicy_.allowHistoryTransfer()) {
        BleLogicalMessage chunk{};
        if (historyManager_.produceNextChunk(nextSeq_++, chunk)) {
            enqueueOutbound(BleQueuePriority::PRIO_HISTORY, BleChannel::CHAN_HISTORY_DATA_NOTIFY,
                            false, chunk);
        }
    }

    schedulePeriodicTelemetry(nowMs);
    flushOneOutbound();
}

BleDiagnosticsSnapshot BleManager::getDiagnostics() const {
    BleDiagnosticsSnapshot d{};
    d.compiledEnabled      = (ENABLE_BLE != 0);
    d.initialized          = initialized_;
    d.advertising          = advertising_;
    d.connected            = connected_;
    d.linkEncrypted        = connected_ && security_.isLinkEncrypted(connHandle_);
    d.sessionAuthenticated = connected_ && security_.isSessionAuthenticated(connHandle_);
    d.pairingWindowOpen    = security_.isPairingWindowOpen();
    d.resourceRestricted   = (state_ == BleLifecycleState::BLE_RESOURCE_RESTRICTED) ||
                             !resourcePolicy_.allowHistoryTransfer();
    d.state                = state_;
    d.connectedCount       = connected_ ? 1U : 0U;
    d.bondCount            = security_.getBondCount();
    d.maxBonds             = app_config::BLE_MAX_BONDS;
    d.negotiatedMtu        = negotiatedMtu_;
    d.activeSubscriptions  = subMask_;
    d.pairingRemainingSec  = security_.getPairingRemainingSec();
    d.rxFrames             = rxFrames_;
    d.txFrames             = txFrames_;
    d.rxErrors             = rxErrors_;
    d.txDropped            = txDropped_;
    d.authFailures         = security_.getAuthFailureCount();
    d.rejectedConnections  = rejectedConnections_;
    d.disconnectCount      = disconnectCount_;
    snprintf(d.advertisingName, sizeof(d.advertisingName), "%s", advName_);
    if (d.sessionAuthenticated) {
        snprintf(d.authenticatedUser, sizeof(d.authenticatedUser), "%s",
                 security_.getSession().username);
        d.authenticatedRole = security_.getSession().role;
    } else {
        d.authenticatedUser[0] = '\0';
        d.authenticatedRole    = auth::UserRole::UROLE_VIEWER;
    }
    return d;
}

}  // namespace ble
}  // namespace tankview
