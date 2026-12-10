#include "NetworkConfigStore.h"

#include <string.h>

#ifdef ARDUINO
#include <esp_system.h>
#endif

#include "BinaryCodec.h"
#include "DeviceIdentity.h"

namespace tankview {
namespace network {

namespace {

void writeStr(storage::BinaryWriter& w, const char* s, size_t maxFieldLen) {
    const size_t len = (s != nullptr) ? strnlen(s, maxFieldLen) : 0U;
    w.putU8(static_cast<uint8_t>(len));
    if (len > 0U) {
        w.putBytes(reinterpret_cast<const uint8_t*>(s), len);
    }
}

bool readStr(storage::BinaryReader& r, char* dst, size_t dstCap) {
    uint8_t len = 0U;
    if (!r.getU8(len) || len >= dstCap) {
        return false;
    }
    if (len > 0U) {
        if (!r.getBytes(reinterpret_cast<uint8_t*>(dst), len)) {
            return false;
        }
    }
    dst[len] = '\0';
    return true;
}

}  // namespace

NetworkConfigStore::NetworkConfigStore(storage::IKeyValueStore& kv)
    : kv_(kv), lastSequence_(0U) {}

bool NetworkConfigStore::validateStaCredentials(const char* ssid, const char* password) {
    if (ssid == nullptr || password == nullptr) {
        return false;
    }
    const size_t ssidLen = strlen(ssid);
    const size_t passLen = strlen(password);
    if (ssidLen < 1U || ssidLen > 32U) {
        return false;
    }
    // Reject control characters in SSID/password
    for (size_t i = 0U; i < ssidLen; ++i) {
        if (static_cast<unsigned char>(ssid[i]) < 0x20U ||
            static_cast<unsigned char>(ssid[i]) == 0x7FU) {
            return false;
        }
    }
    // WPA2-PSK requires 8..63 ASCII characters (0 allowed ONLY if open network explicitly disallowed:
    // here we require >= 8 chars for normal WPA2/WPA3 networks, or 0 for open lab test?
    // Section 8 & 25 require secure credentials; allow 0 ONLY? No — require 8..63 for WPA2!)
    if (passLen < 8U || passLen > 63U) {
        return false;
    }
    for (size_t i = 0U; i < passLen; ++i) {
        if (static_cast<unsigned char>(password[i]) < 0x20U ||
            static_cast<unsigned char>(password[i]) == 0x7FU) {
            return false;
        }
    }
    return true;
}

bool NetworkConfigStore::validateConfiguration(const NetworkConfiguration& cfg) {
    if (cfg.hasStaCredentials && !validateStaCredentials(cfg.staSsid, cfg.staPassword)) {
        return false;
    }
    if (cfg.hostname[0] != '\0' && !identity::DeviceIdentityService::isValidHostname(cfg.hostname)) {
        return false;
    }
    if (cfg.apChannel < 1U || cfg.apChannel > 13U) {
        return false;
    }
    if (cfg.apMaxClients < 1U || cfg.apMaxClients > 4U) {
        return false;
    }
    if (cfg.provisioningTimeoutSec < 60UL || cfg.provisioningTimeoutSec > 3600UL) {
        return false;
    }
    if (cfg.timezoneOffsetMinutes < -720 || cfg.timezoneOffsetMinutes > 840) {
        return false;
    }
    return true;
}

storage::StorageResult NetworkConfigStore::encode(const NetworkConfiguration& cfg, uint32_t seq,
                                                  uint8_t* buf, size_t maxLen, size_t& outLen) {
    if (buf == nullptr || maxLen < 64U) {
        return storage::StorageResult::INVALID_DATA;
    }
    storage::BinaryWriter w(buf, maxLen - 4U);
    w.putU32(kMagic);
    w.putU16(kSchemaVersion);
    w.putU32(seq);
    w.putU32(cfg.networkConfigRevision);
    w.putU8(static_cast<uint8_t>(cfg.operatingMode));
    w.putU8(static_cast<uint8_t>(cfg.apPolicy));
    w.putBool(cfg.hasStaCredentials);
    writeStr(w, cfg.staSsid, 32U);
    writeStr(w, cfg.staPassword, 64U);

    w.putBool(cfg.staticIp.enabled);
    w.putBytes(cfg.staticIp.ip, 4U);
    w.putBytes(cfg.staticIp.gateway, 4U);
    w.putBytes(cfg.staticIp.subnet, 4U);
    w.putBytes(cfg.staticIp.dnsPrimary, 4U);

    writeStr(w, cfg.deviceName, 31U);
    writeStr(w, cfg.hostname, 31U);
    w.putBytes(cfg.apIp, 4U);
    w.putBytes(cfg.apSubnet, 4U);
    w.putU8(cfg.apChannel);
    w.putU8(cfg.apMaxClients);
    w.putU32(cfg.provisioningTimeoutSec);
    w.putU32(cfg.provisioningIdleTimeoutSec);
    w.putBool(cfg.autoReconnectEnabled);
    w.putBool(cfg.firstBootProvisioningEnabled);
    w.putBool(cfg.ntpEnabled);
    writeStr(w, cfg.ntpServerPrimary, 47U);
    writeStr(w, cfg.ntpServerSecondary, 47U);
    w.putI32(static_cast<int32_t>(cfg.timezoneOffsetMinutes));
    w.putU8(cfg.lastSuccessfulChannel);
    writeStr(w, cfg.lastConnectedSsid, 32U);

    if (!w.ok()) {
        return storage::StorageResult::INVALID_DATA;
    }
    const size_t bodyLen = w.size();
    const uint32_t crc   = storage::crc32Bytes(buf, bodyLen);
    storage::BinaryWriter cw(buf + bodyLen, 4U);
    cw.putU32(crc);
    outLen = bodyLen + 4U;
    return storage::StorageResult::SUCCESS;
}

storage::StorageResult NetworkConfigStore::decode(const uint8_t* buf, size_t len,
                                                  NetworkConfiguration& outCfg, uint32_t& outSeq) {
    if (buf == nullptr || len < 32U) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    const size_t bodyLen   = len - 4U;
    const uint32_t calcCrc = storage::crc32Bytes(buf, bodyLen);
    storage::BinaryReader cr(buf + bodyLen, 4U);
    uint32_t storedCrc = 0U;
    if (!cr.getU32(storedCrc) || storedCrc != calcCrc) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    storage::BinaryReader r(buf, bodyLen);
    uint32_t magic  = 0U;
    uint16_t schema = 0U;
    if (!r.getU32(magic) || magic != kMagic) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (!r.getU16(schema)) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }
    if (schema != kSchemaVersion) {
        return storage::StorageResult::UNSUPPORTED_SCHEMA;
    }

    NetworkConfiguration cfg = NetworkConfiguration::createDefault();
    uint8_t mode = 0U, apPol = 0U;
    int32_t tzMin = 0;

    if (!r.getU32(outSeq) || !r.getU32(cfg.networkConfigRevision) || !r.getU8(mode) ||
        !r.getU8(apPol) || !r.getBool(cfg.hasStaCredentials) ||
        !readStr(r, cfg.staSsid, sizeof(cfg.staSsid)) ||
        !readStr(r, cfg.staPassword, sizeof(cfg.staPassword)) ||
        !r.getBool(cfg.staticIp.enabled) || !r.getBytes(cfg.staticIp.ip, 4U) ||
        !r.getBytes(cfg.staticIp.gateway, 4U) || !r.getBytes(cfg.staticIp.subnet, 4U) ||
        !r.getBytes(cfg.staticIp.dnsPrimary, 4U) ||
        !readStr(r, cfg.deviceName, sizeof(cfg.deviceName)) ||
        !readStr(r, cfg.hostname, sizeof(cfg.hostname)) || !r.getBytes(cfg.apIp, 4U) ||
        !r.getBytes(cfg.apSubnet, 4U) || !r.getU8(cfg.apChannel) || !r.getU8(cfg.apMaxClients) ||
        !r.getU32(cfg.provisioningTimeoutSec) || !r.getU32(cfg.provisioningIdleTimeoutSec) ||
        !r.getBool(cfg.autoReconnectEnabled) || !r.getBool(cfg.firstBootProvisioningEnabled) ||
        !r.getBool(cfg.ntpEnabled) ||
        !readStr(r, cfg.ntpServerPrimary, sizeof(cfg.ntpServerPrimary)) ||
        !readStr(r, cfg.ntpServerSecondary, sizeof(cfg.ntpServerSecondary)) || !r.getI32(tzMin) ||
        !r.getU8(cfg.lastSuccessfulChannel) ||
        !readStr(r, cfg.lastConnectedSsid, sizeof(cfg.lastConnectedSsid))) {
        return storage::StorageResult::CORRUPTED_RECORD;
    }

    cfg.operatingMode         = static_cast<WiFiOperatingMode>(mode);
    cfg.apPolicy              = static_cast<ApAvailabilityPolicy>(apPol);
    cfg.timezoneOffsetMinutes = static_cast<int16_t>(tzMin);

    if (!validateConfiguration(cfg)) {
        return storage::StorageResult::INVALID_DATA;
    }
    outCfg = cfg;
    return storage::StorageResult::SUCCESS;
}

NetworkConfigLoadReport NetworkConfigStore::load(NetworkConfiguration& outCfg,
                                                 const char* defaultHostname) {
    NetworkConfigLoadReport rep{};
    outCfg     = NetworkConfiguration::createDefault(defaultHostname);
    rep.status = storage::StorageResult::NOT_FOUND;

    if (!kv_.isInitialized()) {
        rep.status = storage::StorageResult::NOT_INITIALIZED;
        return rep;
    }

    auto readSlot = [&](const char* key, NetworkConfiguration& dst,
                        uint32_t& seq) -> storage::StorageResult {
        uint8_t buf[kMaxBlobBytes];
        size_t outLen = 0U;
        const storage::StorageResult r = kv_.getBytes(kKvNamespace, key, buf, sizeof(buf), outLen);
        if (r != storage::StorageResult::SUCCESS) {
            return r;
        }
        return decode(buf, outLen, dst, seq);
    };

    NetworkConfiguration cfgA{}, cfgB{};
    uint32_t seqA = 0U, seqB = 0U;
    const storage::StorageResult stA = readSlot(kSlotAKey, cfgA, seqA);
    const storage::StorageResult stB = readSlot(kSlotBKey, cfgB, seqB);

    const bool okA = (stA == storage::StorageResult::SUCCESS);
    const bool okB = (stB == storage::StorageResult::SUCCESS);

    if (stA == storage::StorageResult::UNSUPPORTED_SCHEMA ||
        stB == storage::StorageResult::UNSUPPORTED_SCHEMA) {
        rep.schemaMismatch = true;
    }
    if (stA == storage::StorageResult::CORRUPTED_RECORD ||
        stB == storage::StorageResult::CORRUPTED_RECORD) {
        rep.corrupted = true;
    }

    if (!okA && !okB) {
        rep.status = rep.schemaMismatch
                         ? storage::StorageResult::UNSUPPORTED_SCHEMA
                         : (rep.corrupted ? storage::StorageResult::CORRUPTED_RECORD
                                          : storage::StorageResult::NOT_FOUND);
        return rep;
    }

    if (okA && okB) {
        if (seqA >= seqB) {
            outCfg       = cfgA;
            lastSequence_ = seqA;
        } else {
            outCfg       = cfgB;
            lastSequence_ = seqB;
        }
    } else if (okA) {
        outCfg        = cfgA;
        lastSequence_ = seqA;
        if (stB == storage::StorageResult::CORRUPTED_RECORD) {
            rep.recoveredFromBackupSlot = true;
        }
    } else {
        outCfg        = cfgB;
        lastSequence_ = seqB;
        if (stA == storage::StorageResult::CORRUPTED_RECORD) {
            rep.recoveredFromBackupSlot = true;
        }
    }

    rep.loaded       = true;
    rep.slotSequence = lastSequence_;
    rep.status       = storage::StorageResult::SUCCESS;
    return rep;
}

storage::StorageResult NetworkConfigStore::save(const NetworkConfiguration& cfg) {
    if (!kv_.isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    if (!validateConfiguration(cfg)) {
        return storage::StorageResult::INVALID_DATA;
    }

    const uint32_t nextSeq = lastSequence_ + 1U;
    uint8_t buf[kMaxBlobBytes];
    size_t encodedLen = 0U;
    const storage::StorageResult enc = encode(cfg, nextSeq, buf, sizeof(buf), encodedLen);
    if (enc != storage::StorageResult::SUCCESS) {
        return enc;
    }

    const char* key = ((nextSeq & 1U) == 1U) ? kSlotAKey : kSlotBKey;
    const storage::StorageResult wr = kv_.putBytes(kKvNamespace, key, buf, encodedLen);
    if (wr == storage::StorageResult::SUCCESS) {
        lastSequence_ = nextSeq;
    }
    return wr;
}

storage::StorageResult NetworkConfigStore::resetNetworkConfig() {
    if (!kv_.isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    kv_.removeKey(kKvNamespace, kSlotAKey);
    kv_.removeKey(kKvNamespace, kSlotBKey);
    lastSequence_ = 0U;
    return storage::StorageResult::SUCCESS;
}

void NetworkConfigStore::generatePerDevicePassword(char* outBuf, size_t len) {
    // Unambiguous alphanumeric charset (excludes 0/O, 1/I/l for human readability on 128x64 GLCD)
    static const char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
    constexpr size_t kAlphaLen    = sizeof(kAlphabet) - 1U;
    uint8_t rnd[16];
#ifdef ARDUINO
    esp_fill_random(rnd, sizeof(rnd));
#else
    static uint32_t sHostSeed = 0x545638A5UL;
    for (size_t i = 0U; i < sizeof(rnd); ++i) {
        sHostSeed ^= (sHostSeed << 13);
        sHostSeed ^= (sHostSeed >> 17);
        sHostSeed ^= (sHostSeed << 5);
        rnd[i] = static_cast<uint8_t>(sHostSeed & 0xFFU);
    }
#endif
    const size_t n = (len > 10U) ? 10U : len;
    for (size_t i = 0U; i < n; ++i) {
        outBuf[i] = kAlphabet[rnd[i] % kAlphaLen];
    }
    outBuf[n] = '\0';
}

storage::StorageResult NetworkConfigStore::getOrCreateDeviceApPassword(char* outPassword,
                                                                       size_t maxLen) {
    if (outPassword == nullptr || maxLen < 11U) {
        return storage::StorageResult::INVALID_DATA;
    }
    if (!kv_.isInitialized()) {
        generatePerDevicePassword(outPassword, 10U);
        return storage::StorageResult::NOT_INITIALIZED;
    }

    uint8_t buf[16];
    size_t outLen = 0U;
    if (kv_.getBytes(kKvNamespace, kApSecretKey, buf, sizeof(buf), outLen) ==
            storage::StorageResult::SUCCESS &&
        outLen == 14U) {
        const uint32_t calc = storage::crc32Bytes(buf, 10U);
        storage::BinaryReader cr(buf + 10U, 4U);
        uint32_t stored = 0U;
        if (cr.getU32(stored) && stored == calc) {
            memcpy(outPassword, buf, 10U);
            outPassword[10U] = '\0';
            return storage::StorageResult::SUCCESS;
        }
    }

    // Generate unique per-device WPA2-PSK secret via CSPRNG and store with CRC32
    generatePerDevicePassword(outPassword, 10U);
    memcpy(buf, outPassword, 10U);
    const uint32_t crc = storage::crc32Bytes(buf, 10U);
    storage::BinaryWriter cw(buf + 10U, 4U);
    cw.putU32(crc);
    return kv_.putBytes(kKvNamespace, kApSecretKey, buf, 14U);
}

storage::StorageResult NetworkConfigStore::rotateDeviceApPassword(char* outNewPassword,
                                                                  size_t maxLen) {
    if (!kv_.isInitialized()) {
        return storage::StorageResult::NOT_INITIALIZED;
    }
    kv_.removeKey(kKvNamespace, kApSecretKey);
    char fresh[16] = {0};
    const storage::StorageResult st = getOrCreateDeviceApPassword(fresh, sizeof(fresh));
    if (st == storage::StorageResult::SUCCESS && outNewPassword != nullptr && maxLen >= 11U) {
        memcpy(outNewPassword, fresh, 11U);
    }
    volatile char* p = fresh;
    for (size_t i = 0U; i < sizeof(fresh); ++i) {
        p[i] = 0;
    }
    return st;
}

}  // namespace network
}  // namespace tankview
