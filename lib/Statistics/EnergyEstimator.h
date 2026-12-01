#ifndef TANKVIEW_ENERGY_ESTIMATOR_H
#define TANKVIEW_ENERGY_ESTIMATOR_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace stats {

enum class EnergyEstimationMethod : uint8_t {
    UNCONFIGURED = 0,
    RATED_INPUT_POWER_KW,
    MECHANICAL_HP_WITH_EFFICIENCY
};

inline const char* energyMethodToStr(EnergyEstimationMethod m) {
    switch (m) {
        case EnergyEstimationMethod::RATED_INPUT_POWER_KW:
            return "RATED_INPUT_POWER_KW";
        case EnergyEstimationMethod::MECHANICAL_HP_WITH_EFFICIENCY:
            return "MECHANICAL_HP_WITH_EFFICIENCY";
        case EnergyEstimationMethod::UNCONFIGURED:
        default:
            return "UNCONFIGURED";
    }
}

struct EnergyEstimationConfig {
    float ratedInputPowerKw;    // Preferred: electrical input power (kW), 0 if unset
    float ratedHorsepower;      // Fallback: mechanical HP, 0 if unset
    float motorEfficiency;      // Required for HP path: (0.15..1.0], 0 if unset (never silently assumed)
    float electricityTariff;    // Cost per kWh in configured currency (0 = unset; never hardcoded)
    char  currencyCode[8];      // Default "NGN" (Nigerian naira)

    static EnergyEstimationConfig createDefault();
};

struct EnergyEstimateResult {
    bool                   energyValid;
    bool                   costValid;
    bool                   runtimeVerified;
    EnergyEstimationMethod method;
    float                  effectivePowerKw;
    float                  estimatedKwh;
    float                  estimatedCost;
    const char*            unavailableReason;
};

// Pure C++11 zero-heap energy & electricity cost estimator (Phase 13 Sections 11-13).
// Never invents current/voltage/power-factor measurements and never claims estimated kWh is metered.
class EnergyEstimator {
public:
    static bool validateConfig(const EnergyEstimationConfig& cfg, const char*& outReason);
    static EnergyEstimateResult estimate(const EnergyEstimationConfig& cfg,
                                         uint64_t runtimeSec,
                                         bool runtimeVerified);

    // Neutralizes CSV spreadsheet formula injection (=, +, -, @, \t, \r) and escapes quotes.
    static size_t sanitizeCsvCell(const char* input, char* outBuf, size_t outCap);
};

}  // namespace stats
}  // namespace tankview

#endif  // TANKVIEW_ENERGY_ESTIMATOR_H
