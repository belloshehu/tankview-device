#include "NimBleTransport.h"

#include <string.h>

#include "BleProtocol.h"
#include "BleUuidRegistry.h"

#if defined(ARDUINO) && ENABLE_BLE
#include <NimBLEDevice.h>
#include <esp_bt.h>
#endif

namespace tankview {
namespace ble {

#if defined(ARDUINO) && ENABLE_BLE

namespace {

class TankViewServerCallbacks : public NimBLEServerCallbacks {
public:
    explicit TankViewServerCallbacks(IBleTransportCallbacks* cb) : cb_(cb) {}

    void onConnect(NimBLEServer* /*pServer*/, ble_gap_conn_desc* desc) override {
        if (cb_ && desc) {
            cb_->onTransportConnect(desc->conn_handle, desc->peer_ota_addr.val,
                                    desc->peer_ota_addr.type);
        }
    }

    void onDisconnect(NimBLEServer* /*pServer*/, ble_gap_conn_desc* desc) override {
        if (cb_ && desc) {
            cb_->onTransportDisconnect(desc->conn_handle, 0);
        }
    }

    void onMTUChange(uint16_t MTU, ble_gap_conn_desc* desc) override {
        if (cb_ && desc) {
            cb_->onTransportMtuChanged(desc->conn_handle, MTU);
        }
    }

    uint32_t onPassKeyRequest() override {
        return cb_ ? cb_->onTransportPasskeyRequest() : 0UL;
    }

    void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
        if (cb_ && desc) {
            const bool encrypted = (desc->sec_state.encrypted != 0U);
            const bool sc        = (desc->sec_state.authenticated != 0U) && encrypted;
            const bool bonded    = (desc->sec_state.bonded != 0U);
            cb_->onTransportAuthComplete(desc->conn_handle, desc->peer_ota_addr.val,
                                         desc->peer_ota_addr.type, encrypted, sc, bonded);
        }
    }

private:
    IBleTransportCallbacks* cb_;
};

class TankViewCharCallbacks : public NimBLECharacteristicCallbacks {
public:
    TankViewCharCallbacks(IBleTransportCallbacks* cb, BleChannel ch) : cb_(cb), ch_(ch) {}

    void onWrite(NimBLECharacteristic* pChar, ble_gap_conn_desc* desc) override {
        if (!cb_ || !pChar || !desc) {
            return;
        }
        const std::string val = pChar->getValue();
        if (!val.empty()) {
            cb_->onTransportWrite(desc->conn_handle, ch_,
                                  reinterpret_cast<const uint8_t*>(val.data()), val.size());
        }
    }

private:
    IBleTransportCallbacks* cb_;
    BleChannel              ch_;
};

static TankViewServerCallbacks* sServerCb = nullptr;
static TankViewCharCallbacks*   sSubCb    = nullptr;
static TankViewCharCallbacks*   sCtrlCb   = nullptr;
static TankViewCharCallbacks*   sHistCb   = nullptr;
static TankViewCharCallbacks*   sSecCb    = nullptr;

}  // namespace

#endif  // defined(ARDUINO) && ENABLE_BLE

NimBleTransport::NimBleTransport()
    : callbacks_(nullptr),
      initialized_(false)
#if defined(ARDUINO) && ENABLE_BLE
      ,
      serverPtr_(nullptr),
      chrTelemetryNotify_(nullptr),
      chrEventIndicate_(nullptr),
      chrControlResultInd_(nullptr),
      chrHistoryData_(nullptr),
      chrSecurityRspInd_(nullptr)
#endif
{}

NimBleTransport::~NimBleTransport() {
    shutdown();
}

bool NimBleTransport::init(const char* advertisingName, const BleDeviceInfoPayload& devInfo,
                           IBleTransportCallbacks* callbacks) {
    callbacks_ = callbacks;
#if defined(ARDUINO) && ENABLE_BLE
    if (initialized_) {
        return true;
    }
    // Free Bluetooth Classic controller memory permanently (never used by TankView 2.0)
    esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT);

    NimBLEDevice::init(advertisingName ? advertisingName : "TankView-000000");
    NimBLEDevice::setMTU(app_config::BLE_PREFERRED_ATT_MTU);

    // Enforce LE Secure Connections + MITM passkey display + bonding (no Just Works for control!)
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
    NimBLEDevice::setSecurityAuth(true, true, true);  // bonding=true, MITM=true, SC=true

    NimBLEServer* server = NimBLEDevice::createServer();
    if (!server) {
        return false;
    }
    server->advertiseOnDisconnect(false);  // BleManager owns advertising policy cleanly
    sServerCb = new TankViewServerCallbacks(callbacks_);
    server->setCallbacks(sServerCb, true);

    // 1. Device Information Service (0x180A) + TankView Public Discovery Characteristic
    NimBLEService* svcInfo = server->createService(uuids::SVC_DEVICE_INFO);
    svcInfo->createCharacteristic(uuids::CHR_MANUFACTURER_NAME, NIMBLE_PROPERTY::READ)
        ->setValue(devInfo.manufacturer);
    svcInfo->createCharacteristic(uuids::CHR_MODEL_NUMBER, NIMBLE_PROPERTY::READ)
        ->setValue(devInfo.model);
    svcInfo->createCharacteristic(uuids::CHR_SERIAL_NUMBER, NIMBLE_PROPERTY::READ)
        ->setValue(devInfo.deviceId);
    svcInfo->createCharacteristic(uuids::CHR_HARDWARE_REV, NIMBLE_PROPERTY::READ)
        ->setValue(devInfo.hardwareRev);
    svcInfo->createCharacteristic(uuids::CHR_FIRMWARE_REV, NIMBLE_PROPERTY::READ)
        ->setValue(devInfo.firmwareRev);

    uint8_t discBuf[16];
    ByteWriter dw(discBuf, sizeof(discBuf));
    dw.writeU8(devInfo.protocolVersion);
    dw.writeU8(devInfo.minProtocolVersion);
    dw.writeU32(devInfo.capabilitiesMask);
    dw.writeU8(devInfo.supportedProfilesMask);
    svcInfo->createCharacteristic(uuids::CHR_TANKVIEW_DISCOVERY, NIMBLE_PROPERTY::READ)
        ->setValue(discBuf, dw.length());
    svcInfo->start();

    // 2. Telemetry & Events Service (Encrypted + Authenticated)
    NimBLEService* svcTele = server->createService(uuids::SVC_TELEMETRY);
    NimBLECharacteristic* chrTele = svcTele->createCharacteristic(
        uuids::CHR_TELEMETRY_NOTIFY, NIMBLE_PROPERTY::NOTIFY);
    NimBLECharacteristic* chrEvt = svcTele->createCharacteristic(
        uuids::CHR_EVENT_INDICATE, NIMBLE_PROPERTY::INDICATE);
    NimBLECharacteristic* chrSub = svcTele->createCharacteristic(
        uuids::CHR_SUB_CONTROL,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
    sSubCb = new TankViewCharCallbacks(callbacks_, BleChannel::CHAN_CONTROL_RX);
    chrSub->setCallbacks(sSubCb);
    svcTele->start();

    // 3. Control & Configuration Service (Encrypted + Authenticated Write-with-Rsp + Indicate)
    NimBLEService* svcCtrl = server->createService(uuids::SVC_CONTROL);
    NimBLECharacteristic* chrCtrlRx = svcCtrl->createCharacteristic(
        uuids::CHR_CONTROL_RX,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
    sCtrlCb = new TankViewCharCallbacks(callbacks_, BleChannel::CHAN_CONTROL_RX);
    chrCtrlRx->setCallbacks(sCtrlCb);
    NimBLECharacteristic* chrCtrlInd = svcCtrl->createCharacteristic(
        uuids::CHR_CONTROL_RESULT_IND, NIMBLE_PROPERTY::INDICATE);
    svcCtrl->start();

    // 4. Historical Data Transfer Service
    NimBLEService* svcHist = server->createService(uuids::SVC_HISTORY);
    NimBLECharacteristic* chrHistCtrl = svcHist->createCharacteristic(
        uuids::CHR_HISTORY_CTRL,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
    sHistCb = new TankViewCharCallbacks(callbacks_, BleChannel::CHAN_CONTROL_RX);
    chrHistCtrl->setCallbacks(sHistCb);
    NimBLECharacteristic* chrHistData = svcHist->createCharacteristic(
        uuids::CHR_HISTORY_DATA, NIMBLE_PROPERTY::NOTIFY);
    svcHist->start();

    // 5. Security & Session Service
    NimBLEService* svcSec = server->createService(uuids::SVC_SECURITY);
    NimBLECharacteristic* chrSecRx = svcSec->createCharacteristic(
        uuids::CHR_SECURITY_RX,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_ENC | NIMBLE_PROPERTY::WRITE_AUTHEN);
    sSecCb = new TankViewCharCallbacks(callbacks_, BleChannel::CHAN_SECURITY_RX);
    chrSecRx->setCallbacks(sSecCb);
    NimBLECharacteristic* chrSecInd = svcSec->createCharacteristic(
        uuids::CHR_SECURITY_RSP_IND, NIMBLE_PROPERTY::INDICATE);
    svcSec->start();

    serverPtr_           = server;
    chrTelemetryNotify_  = chrTele;
    chrEventIndicate_    = chrEvt;
    chrControlResultInd_ = chrCtrlInd;
    chrHistoryData_      = chrHistData;
    chrSecurityRspInd_   = chrSecInd;
    initialized_         = true;
    return true;
#else
    (void)advertisingName;
    (void)devInfo;
    return false;
#endif
}

void NimBleTransport::shutdown() {
#if defined(ARDUINO) && ENABLE_BLE
    if (initialized_) {
        NimBLEDevice::stopAdvertising();
        NimBLEDevice::deinit(true);
        delete sSubCb;
        delete sCtrlCb;
        delete sHistCb;
        delete sSecCb;
        sSubCb               = nullptr;
        sCtrlCb              = nullptr;
        sHistCb              = nullptr;
        sSecCb               = nullptr;
        serverPtr_           = nullptr;
        chrTelemetryNotify_  = nullptr;
        chrEventIndicate_    = nullptr;
        chrControlResultInd_ = nullptr;
        chrHistoryData_      = nullptr;
        chrSecurityRspInd_   = nullptr;
        initialized_         = false;
    }
#else
    initialized_ = false;
#endif
}

bool NimBleTransport::startAdvertising(const char* advertisingName, uint16_t minIntervalUnits,
                                       uint16_t maxIntervalUnits, uint32_t capabilityFlags,
                                       bool pairingAvailable) {
#if defined(ARDUINO) && ENABLE_BLE
    if (!initialized_) {
        return false;
    }
    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    if (!adv) {
        return false;
    }
    adv->stop();
    adv->setMinInterval(minIntervalUnits);
    adv->setMaxInterval(maxIntervalUnits);
    adv->addServiceUUID(uuids::SVC_TELEMETRY);
    adv->setScanResponse(true);

    // Compact non-sensitive manufacturer payload: [0x54,0x56,'T','V', protoVer, pairingFlag, capLo, capHi]
    uint8_t mfg[8];
    mfg[0] = 0x54U;  // 'T'
    mfg[1] = 0x56U;  // 'V'
    mfg[2] = app_config::BLE_PROTOCOL_VERSION;
    mfg[3] = pairingAvailable ? 0x01U : 0x00U;
    mfg[4] = static_cast<uint8_t>(capabilityFlags & 0xFFUL);
    mfg[5] = static_cast<uint8_t>((capabilityFlags >> 8U) & 0xFFUL);
    mfg[6] = static_cast<uint8_t>((capabilityFlags >> 16U) & 0xFFUL);
    mfg[7] = static_cast<uint8_t>((capabilityFlags >> 24U) & 0xFFUL);

    NimBLEAdvertisementData scanResp;
    if (advertisingName) {
        scanResp.setName(advertisingName);
    }
    scanResp.setManufacturerData(std::string(reinterpret_cast<const char*>(mfg), sizeof(mfg)));
    adv->setScanResponseData(scanResp);
    return adv->start();
#else
    (void)advertisingName;
    (void)minIntervalUnits;
    (void)maxIntervalUnits;
    (void)capabilityFlags;
    (void)pairingAvailable;
    return false;
#endif
}

void NimBleTransport::stopAdvertising() {
#if defined(ARDUINO) && ENABLE_BLE
    if (initialized_) {
        NimBLEDevice::stopAdvertising();
    }
#endif
}

void NimBleTransport::disconnectClient(uint16_t connHandle) {
#if defined(ARDUINO) && ENABLE_BLE
    if (initialized_ && serverPtr_) {
        static_cast<NimBLEServer*>(serverPtr_)->disconnect(connHandle);
    }
#else
    (void)connHandle;
#endif
}

bool NimBleTransport::sendFrame(uint16_t /*connHandle*/, BleChannel channel, bool indicate,
                                const uint8_t* data, size_t len) {
#if defined(ARDUINO) && ENABLE_BLE
    if (!initialized_ || !data || len == 0U) {
        return false;
    }
    NimBLECharacteristic* target = nullptr;
    switch (channel) {
        case BleChannel::CHAN_TELEMETRY_NOTIFY:
            target = static_cast<NimBLECharacteristic*>(chrTelemetryNotify_);
            break;
        case BleChannel::CHAN_EVENT_INDICATE:
            target = static_cast<NimBLECharacteristic*>(chrEventIndicate_);
            break;
        case BleChannel::CHAN_CONTROL_RESULT_IND:
            target = static_cast<NimBLECharacteristic*>(chrControlResultInd_);
            break;
        case BleChannel::CHAN_HISTORY_DATA_NOTIFY:
            target = static_cast<NimBLECharacteristic*>(chrHistoryData_);
            break;
        case BleChannel::CHAN_SECURITY_RSP_IND:
            target = static_cast<NimBLECharacteristic*>(chrSecurityRspInd_);
            break;
        default:
            return false;
    }
    if (!target || target->getSubscribedCount() == 0U) {
        return false;
    }
    if (indicate) {
        target->indicate(data, len);
    } else {
        target->notify(data, len, true);
    }
    return true;
#else
    (void)channel;
    (void)indicate;
    (void)data;
    (void)len;
    return false;
#endif
}

bool NimBleTransport::removeBond(const uint8_t peerAddr[6], uint8_t addrType) {
#if defined(ARDUINO) && ENABLE_BLE
    if (!initialized_ || !peerAddr) {
        return false;
    }
    uint8_t rawAddr[6];
    memcpy(rawAddr, peerAddr, 6U);
    NimBLEAddress addr(rawAddr, addrType);
    return NimBLEDevice::deleteBond(addr);
#else
    (void)peerAddr;
    (void)addrType;
    return false;
#endif
}

void NimBleTransport::clearAllBonds() {
#if defined(ARDUINO) && ENABLE_BLE
    if (initialized_) {
        NimBLEDevice::deleteAllBonds();
    }
#endif
}

}  // namespace ble
}  // namespace tankview
