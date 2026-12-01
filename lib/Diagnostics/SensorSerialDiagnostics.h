#ifndef TANKVIEW_SENSOR_SERIAL_DIAGNOSTICS_H
#define TANKVIEW_SENSOR_SERIAL_DIAGNOSTICS_H

#include <stddef.h>
#include <stdint.h>

#include "HalTypes.h"
#include "SensorManager.h"
#include "app_config.h"

namespace tankview {
namespace diagnostics {

using SerialWriteFn = void (*)(const char* line);

// Rate-limited structured serial diagnostic reporter for TankView 2.0 sensors.
// Prevents serial flooding and explicitly distinguishes MEASURED vs. SIMULATED data.
class SensorSerialDiagnostics {
public:
    explicit SensorSerialDiagnostics(hal::TimeMs intervalMs = app_config::SENSOR_SERIAL_DIAG_INTERVAL_MS);

    void setIntervalMs(hal::TimeMs intervalMs);
    hal::TimeMs getIntervalMs() const { return intervalMs_; }

    // Formats a single sensor's structured diagnostic summary into outBuf.
    static size_t formatSensorLine(const sensors::SensorDiagnostics& diag,
                                   const char* slotLabel, bool isActiveSource,
                                   char* outBuf, size_t bufSize);

    // Formats the SensorManager summary line (active source, level/threshold, sensorless/discrepancy).
    static size_t formatManagerSummary(const sensors::SensorManager& manager,
                                       char* outBuf, size_t bufSize);

    // Emits diagnostics via writeFn only when intervalMs has elapsed since last emission.
    // Returns true if a diagnostic report was emitted on this call.
    bool emitIfDue(const sensors::SensorManager& manager, hal::TimeMs nowMs, SerialWriteFn writeFn);

    uint32_t getEmitCount() const { return emitCount_; }

private:
    hal::TimeMs intervalMs_;
    hal::TimeMs lastEmitMs_;
    bool        hasEmitted_;
    uint32_t    emitCount_;
};

}  // namespace diagnostics
}  // namespace tankview

#endif  // TANKVIEW_SENSOR_SERIAL_DIAGNOSTICS_H
