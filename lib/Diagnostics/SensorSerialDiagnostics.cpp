#include "feature_config.h"
#if !TANKVIEW_PROD_BUILD

#include "SensorSerialDiagnostics.h"

#include <stdio.h>

namespace tankview {
namespace diagnostics {

namespace {
const char* calStatusToStr(sensors::CalibrationStatus st) {
    switch (st) {
        case sensors::CalibrationStatus::CALIBRATED:
            return "CAL_OK";
        case sensors::CalibrationStatus::UNCALIBRATED:
            return "UNCAL";
        case sensors::CalibrationStatus::INVALID_CALIBRATION:
            return "CAL_INV";
        case sensors::CalibrationStatus::UNCONFIGURED:
        default:
            return "UNCONF";
    }
}

const char* slotToStr(sensors::SensorSlot slot) {
    switch (slot) {
        case sensors::SensorSlot::PRIMARY:
            return "PRIMARY";
        case sensors::SensorSlot::SECONDARY:
            return "SECONDARY";
        case sensors::SensorSlot::THRESHOLD:
            return "THRESHOLD";
        case sensors::SensorSlot::NONE:
        default:
            return "NONE";
    }
}
}  // namespace

SensorSerialDiagnostics::SensorSerialDiagnostics(hal::TimeMs intervalMs)
    : intervalMs_(intervalMs < 250U ? 250U : intervalMs),
      lastEmitMs_(0U),
      hasEmitted_(false),
      emitCount_(0U) {}

void SensorSerialDiagnostics::setIntervalMs(hal::TimeMs intervalMs) {
    intervalMs_ = (intervalMs < 250U) ? 250U : intervalMs;
}

size_t SensorSerialDiagnostics::formatSensorLine(const sensors::SensorDiagnostics& diag,
                                                 const char* slotLabel, bool isActiveSource,
                                                 char* outBuf, size_t bufSize) {
    if (outBuf == nullptr || bufSize == 0U) {
        return 0U;
    }

    char rawStr[20];
    if (diag.lastRawAdc.hasValue()) {
        snprintf(rawStr, sizeof(rawStr), "%ld", static_cast<long>(diag.lastRawAdc.value));
    } else {
        snprintf(rawStr, sizeof(rawStr), "N/A");
    }

    char filtStr[20];
    if (diag.lastFilteredValue.hasValue()) {
        snprintf(filtStr, sizeof(filtStr), "%.1f", static_cast<double>(diag.lastFilteredValue.value));
    } else {
        snprintf(filtStr, sizeof(filtStr), "N/A");
    }

    char normStr[16];
    if (diag.lastNormalizedLevelPct.hasValue()) {
        snprintf(normStr, sizeof(normStr), "%.1f%%",
                 static_cast<double>(diag.lastNormalizedLevelPct.value));
    } else {
        snprintf(normStr, sizeof(normStr), "N/A");
    }

    const int n = snprintf(
        outBuf, bufSize,
        "[SENS:%s%s] type=%s cfg=%s src=%s raw=%s filt=%s cal=%s norm=%s age=%lums health=%s fault=%s",
        slotLabel != nullptr ? slotLabel : "?",
        isActiveSource ? "*" : "",
        sensors::sensorTypeToStr(diag.sensorType),
        diag.enabled ? "EN" : "DIS",
        sensors::measurementSourceToStr(diag.source),
        rawStr,
        filtStr,
        calStatusToStr(diag.calibrationStatus),
        normStr,
        static_cast<unsigned long>(diag.measurementAgeMs),
        sensors::sensorHealthToStr(diag.health),
        sensors::sensorFaultToStr(diag.activeFault));

    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

size_t SensorSerialDiagnostics::formatManagerSummary(const sensors::SensorManager& manager,
                                                     char* outBuf, size_t bufSize) {
    if (outBuf == nullptr || bufSize == 0U) {
        return 0U;
    }

    const sensors::SensorMeasurement& m = manager.getActiveMeasurement();
    const sensors::SensorlessStatus& sl = manager.getSensorlessStatus();
    const sensors::ConsistencyReport& cr = manager.getConsistencyReport();

    char levelStr[24];
    if (!m.measurementValid) {
        snprintf(levelStr, sizeof(levelStr), "UNKNOWN");
    } else if (m.category == sensors::MeasurementCategory::BINARY_THRESHOLD &&
               m.thresholdReached.hasValue() && m.thresholdLevelPct.hasValue()) {
        snprintf(levelStr, sizeof(levelStr), "%s%.0f%%",
                 m.thresholdReached.value ? ">=" : "<",
                 static_cast<double>(m.thresholdLevelPct.value));
    } else if (m.waterLevelPct.hasValue()) {
        snprintf(levelStr, sizeof(levelStr), "%.1f%%", static_cast<double>(m.waterLevelPct.value));
    } else {
        snprintf(levelStr, sizeof(levelStr), "N/A");
    }

    const int n = snprintf(
        outBuf, bufSize,
        "[SMGR] active=%s(%s) src=%s lvl=%s health=%s fault=%s sensorless=%s disc=%u pump=OFF",
        slotToStr(manager.getActiveSourceSlot()),
        sensors::sensorTypeToStr(m.sensorType),
        sensors::measurementSourceToStr(m.source),
        levelStr,
        sensors::sensorHealthToStr(m.health),
        sensors::sensorFaultToStr(m.faultCode),
        sl.active ? "YES" : "NO",
        static_cast<unsigned>(cr.status));

    return (n > 0) ? static_cast<size_t>(n) : 0U;
}

bool SensorSerialDiagnostics::emitIfDue(const sensors::SensorManager& manager,
                                        hal::TimeMs nowMs, SerialWriteFn writeFn) {
    if (writeFn == nullptr) {
        return false;
    }
    if (hasEmitted_ && (nowMs - lastEmitMs_) < intervalMs_) {
        return false;
    }
    hasEmitted_ = true;
    lastEmitMs_ = nowMs;
    ++emitCount_;

    char line[192];
    formatManagerSummary(manager, line, sizeof(line));
    writeFn(line);

    const sensors::SensorSlot slots[3] = {sensors::SensorSlot::PRIMARY,
                                          sensors::SensorSlot::SECONDARY,
                                          sensors::SensorSlot::THRESHOLD};
    const char* labels[3]              = {"PRI", "SEC", "THR"};

    for (size_t i = 0U; i < 3U; ++i) {
        const sensors::IWaterLevelSensor* drv = manager.getSlotSensor(slots[i]);
        if (drv != nullptr) {
            sensors::SensorDiagnostics diag{};
            drv->getDiagnostics(diag, nowMs);
            formatSensorLine(diag, labels[i], manager.getActiveSourceSlot() == slots[i],
                             line, sizeof(line));
            writeFn(line);
        }
    }

    return true;
}

}  // namespace diagnostics
}  // namespace tankview

#endif  // !TANKVIEW_PROD_BUILD
