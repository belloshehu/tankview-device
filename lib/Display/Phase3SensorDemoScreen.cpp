#include "feature_config.h"
#if ENABLE_DEV_SIMULATION

#include "Phase3SensorDemoScreen.h"

#include <stdio.h>

#include "app_config.h"
#include "version.h"

namespace tankview {
namespace display {

Phase3SensorDemoScreen::Phase3SensorDemoScreen(const sensors::SensorManager& sensorManager)
    : sensorManager_(sensorManager),
      dirty_(true),
      wavePhase_(0U),
      lastRefreshMs_(0U),
      buttonEventsSeen_(0U) {}

void Phase3SensorDemoScreen::onEnter() {
    dirty_ = true;
}

bool Phase3SensorDemoScreen::needsRedraw(hal::TimeMs nowMs) const {
    if (dirty_) {
        return true;
    }
    return (nowMs - lastRefreshMs_) >= app_config::DEMO_WAVE_STEP_MS;
}

const char* Phase3SensorDemoScreen::shortSensorName(sensors::SensorType type) {
    switch (type) {
        case sensors::SensorType::PRESSURE_HX710:
            return "HX710B";
        case sensors::SensorType::RESISTIVE_REED:
            return "REED";
        case sensors::SensorType::FLOAT_SWITCH:
            return "FLOAT";
        case sensors::SensorType::NONE:
        default:
            return "NONE";
    }
}

const char* Phase3SensorDemoScreen::shortHealthName(sensors::SensorHealthState health) {
    switch (health) {
        case sensors::SensorHealthState::HEALTHY:
            return "OK";
        case sensors::SensorHealthState::DEGRADED:
            return "DEGRAD";
        case sensors::SensorHealthState::SUSPECT:
            return "SUSPCT";
        case sensors::SensorHealthState::CALIBRATION_REQUIRED:
            return "CALREQ";
        case sensors::SensorHealthState::STALE:
            return "STALE";
        case sensors::SensorHealthState::FAULTY:
            return "FAULT";
        case sensors::SensorHealthState::UNAVAILABLE:
            return "UNAVAL";
        case sensors::SensorHealthState::INITIALIZING:
            return "INIT";
        case sensors::SensorHealthState::UNCONFIGURED:
        default:
            return "UNCONF";
    }
}

const char* Phase3SensorDemoScreen::shortSourceBadge(sensors::MeasurementSource source) {
    switch (source) {
        case sensors::MeasurementSource::MEASURED:
            return "MEAS";
        case sensors::MeasurementSource::SIMULATED:
            return "SIM";
        case sensors::MeasurementSource::ESTIMATED:
            return "EST";
        case sensors::MeasurementSource::UNKNOWN:
        default:
            return "UNK";
    }
}

void Phase3SensorDemoScreen::render(IGraphicalDisplay& display, hal::TimeMs nowMs) {
    if ((nowMs - lastRefreshMs_) >= app_config::DEMO_WAVE_STEP_MS) {
        wavePhase_     = static_cast<uint8_t>((wavePhase_ + 1U) & 0x07U);
        lastRefreshMs_ = nowMs;
    }

    const sensors::SensorMeasurement& m = sensorManager_.getActiveMeasurement();
    const bool isSimulated              = (m.source == sensors::MeasurementSource::SIMULATED);

    // Header: Branding + source badge (MEAS / SIM / UNK)
    display.setDrawColor(DisplayColor::ON);
    display.setFont(DisplayFont::MEDIUM);
    display.drawText(2, 9, FW_PRODUCT_NAME);
    display.setFont(DisplayFont::SMALL);
    display.drawRect(98, 1, 29, 9, false);
    display.drawText(101, 8, shortSourceBadge(m.source));
    display.drawLine(0, 11, 127, 11);

    // Left panel: Graphical tank representation
    if (m.measurementValid && m.waterLevelPct.hasValue()) {
        const uint8_t pct = (m.waterLevelPct.value < 0.0f)
                                ? 0U
                                : (m.waterLevelPct.value > 100.0f
                                       ? 100U
                                       : static_cast<uint8_t>(m.waterLevelPct.value + 0.5f));
        display.drawWaterLevelIndicator(4, 15, 36, 46, pct, isSimulated, wavePhase_);
    } else if (m.measurementValid &&
               m.category == sensors::MeasurementCategory::BINARY_THRESHOLD &&
               m.thresholdReached.hasValue() && m.thresholdLevelPct.hasValue()) {
        // Draw tank outline with threshold marker line only — never fabricate a continuous fill %.
        display.drawRect(16, 15, 12, 3, false);
        display.drawRect(4, 17, 36, 44, false);
        const uint8_t thrPct = static_cast<uint8_t>(m.thresholdLevelPct.value);
        const int16_t thrY   = static_cast<int16_t>(59 - ((40 * thrPct) / 100));
        display.drawLine(6, thrY, 38, thrY);
        display.setFont(DisplayFont::SMALL);
        display.drawText(8, 39, m.thresholdReached.value ? "HI" : "LO");
    } else {
        // Unknown / unavailable / calibration-required tank outline with '?'
        display.drawRect(16, 15, 12, 3, false);
        display.drawRect(4, 17, 36, 44, false);
        display.setFont(DisplayFont::LARGE);
        display.drawText(18, 45, "?");
    }

    // Right panel: Structured sensor status
    char line[28];
    display.setFont(DisplayFont::SMALL);

    snprintf(line, sizeof(line), "S:%s %s", shortSensorName(m.sensorType),
             shortHealthName(m.health));
    display.drawText(45, 21, line);

    if (m.health == sensors::SensorHealthState::CALIBRATION_REQUIRED) {
        display.drawText(45, 31, "CAL REQUIRED");
        if (m.sensorType == sensors::SensorType::PRESSURE_HX710 && m.rawAdc.hasValue()) {
            snprintf(line, sizeof(line), "ADC:%ld", static_cast<long>(m.rawAdc.value));
            display.drawText(45, 42, line);
        } else if (m.sensorType == sensors::SensorType::RESISTIVE_REED) {
            if (m.resistanceOhms.hasValue()) {
                snprintf(line, sizeof(line), "R:%.0f Ohm",
                         static_cast<double>(m.resistanceOhms.value));
            } else if (m.rawVoltageMv.hasValue()) {
                snprintf(line, sizeof(line), "V:%.0fmV",
                         static_cast<double>(m.rawVoltageMv.value));
            } else {
                snprintf(line, sizeof(line), "RAW: N/A");
            }
            display.drawText(45, 42, line);
        } else {
            display.drawText(45, 42, "NO CAL DATA");
        }
        display.drawText(45, 52, "LVL: UNKNOWN");
    } else if (!m.measurementValid) {
        display.drawText(45, 31, "LVL: UNKNOWN");
        snprintf(line, sizeof(line), "ERR:%s", sensors::sensorFaultToStr(m.faultCode));
        display.drawText(45, 42, line);
        display.drawText(45, 52, "UNAVAILABLE");
    } else if (m.category == sensors::MeasurementCategory::BINARY_THRESHOLD &&
               m.thresholdReached.hasValue() && m.thresholdLevelPct.hasValue()) {
        snprintf(line, sizeof(line), "THR:%s%.0f%%",
                 m.thresholdReached.value ? ">=" : "<",
                 static_cast<double>(m.thresholdLevelPct.value));
        display.drawText(45, 32, line);
        display.drawText(45, 43, "BINARY FLOAT");
        display.drawText(45, 53, isSimulated ? "SIMULATED" : "MEASURED");
    } else {
        snprintf(line, sizeof(line), "LVL:%.1f%%",
                 static_cast<double>(m.waterLevelPct.valueOr(0.0f)));
        display.drawText(45, 32, line);

        if (m.waterVolumeLiters.hasValue()) {
            snprintf(line, sizeof(line), "VOL:%.0fL",
                     static_cast<double>(m.waterVolumeLiters.value));
            display.drawText(45, 42, line);
        } else {
            display.drawText(45, 42, "VOL: N/A");
        }

        if (m.faultCode != sensors::SensorFaultCode::NONE) {
            snprintf(line, sizeof(line), "W:%s", sensors::sensorFaultToStr(m.faultCode));
            display.drawText(45, 52, line);
        } else {
            display.drawText(45, 52, isSimulated ? "SIMULATED" : "MEASURED");
        }
    }

    // Bottom safe state invariant
    display.drawText(45, 63, "PUMP: OFF");

    dirty_ = false;
}

DisplayNavAction Phase3SensorDemoScreen::onButtonEvent(const hal::ButtonEvent& event) {
    // Phase 3 policy: observe structured events without permanently assigning SW1/SW2.
    (void)event;
    ++buttonEventsSeen_;
    return DisplayNavAction::NONE;
}

}  // namespace display
}  // namespace tankview

#endif  // ENABLE_DEV_SIMULATION
