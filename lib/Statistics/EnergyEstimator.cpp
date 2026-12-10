#include "feature_config.h"
#if ENABLE_HISTORICAL_ANALYTICS

#include "EnergyEstimator.h"

#include <ctype.h>
#include <math.h>
#include <string.h>

namespace tankview {
namespace stats {

namespace {
constexpr float kKwPerMechanicalHp = 0.746f;
constexpr float kMaxRatedPowerKw   = 50.0f;
constexpr float kMaxRatedHp        = 65.0f;
constexpr float kMinEfficiency     = 0.15f;
constexpr float kMaxEfficiency     = 1.00f;
constexpr float kMaxTariffPerKwh   = 100000.0f;
}  // namespace

EnergyEstimationConfig EnergyEstimationConfig::createDefault() {
    EnergyEstimationConfig c{};
    c.ratedInputPowerKw = 0.0f;
    c.ratedHorsepower   = 0.0f;
    c.motorEfficiency   = 0.0f;  // Never silently assume fixed pump efficiency
    c.electricityTariff = 0.0f;  // Never hardcode a Nigerian electricity tariff
    strncpy(c.currencyCode, "NGN", sizeof(c.currencyCode) - 1U);
    return c;
}

bool EnergyEstimator::validateConfig(const EnergyEstimationConfig& cfg, const char*& outReason) {
    outReason = nullptr;
    if (!isfinite(cfg.ratedInputPowerKw) || cfg.ratedInputPowerKw < 0.0f ||
        cfg.ratedInputPowerKw > kMaxRatedPowerKw) {
        outReason = "ratedInputPowerKw out of valid range (0..50 kW)";
        return false;
    }
    if (!isfinite(cfg.ratedHorsepower) || cfg.ratedHorsepower < 0.0f ||
        cfg.ratedHorsepower > kMaxRatedHp) {
        outReason = "ratedHorsepower out of valid range (0..65 HP)";
        return false;
    }
    if (!isfinite(cfg.motorEfficiency) ||
        (cfg.motorEfficiency != 0.0f &&
         (cfg.motorEfficiency < kMinEfficiency || cfg.motorEfficiency > kMaxEfficiency))) {
        outReason = "motorEfficiency must be 0 (unset) or within 0.15..1.00";
        return false;
    }
    if (!isfinite(cfg.electricityTariff) || cfg.electricityTariff < 0.0f ||
        cfg.electricityTariff > kMaxTariffPerKwh) {
        outReason = "electricityTariff must be non-negative and finite";
        return false;
    }
    const size_t curLen = strnlen(cfg.currencyCode, sizeof(cfg.currencyCode));
    if (curLen < 3U || curLen > 6U) {
        outReason = "currencyCode must be 3..6 uppercase ASCII characters";
        return false;
    }
    for (size_t i = 0U; i < curLen; ++i) {
        if (!isalpha(static_cast<unsigned char>(cfg.currencyCode[i]))) {
            outReason = "currencyCode must contain alphabetic characters only";
            return false;
        }
    }
    return true;
}

EnergyEstimateResult EnergyEstimator::estimate(const EnergyEstimationConfig& cfg,
                                               uint64_t runtimeSec,
                                               bool runtimeVerified) {
    EnergyEstimateResult r{};
    r.energyValid       = false;
    r.costValid         = false;
    r.runtimeVerified   = runtimeVerified;
    r.method            = EnergyEstimationMethod::UNCONFIGURED;
    r.effectivePowerKw  = 0.0f;
    r.estimatedKwh      = 0.0f;
    r.estimatedCost     = 0.0f;
    r.unavailableReason = nullptr;

    const char* err = nullptr;
    if (!validateConfig(cfg, err)) {
        r.unavailableReason = err;
        return r;
    }

    if (cfg.ratedInputPowerKw > 0.0f) {
        // Preferred method: rated electrical input power directly
        r.method           = EnergyEstimationMethod::RATED_INPUT_POWER_KW;
        r.effectivePowerKw = cfg.ratedInputPowerKw;
    } else if (cfg.ratedHorsepower > 0.0f) {
        if (cfg.motorEfficiency < kMinEfficiency) {
            r.unavailableReason = "motorEfficiency required for mechanical HP estimation";
            return r;
        }
        r.method           = EnergyEstimationMethod::MECHANICAL_HP_WITH_EFFICIENCY;
        r.effectivePowerKw = (cfg.ratedHorsepower * kKwPerMechanicalHp) / cfg.motorEfficiency;
    } else {
        r.unavailableReason = "ratedInputPowerKw or ratedHorsepower must be configured";
        return r;
    }

    const float hours = static_cast<float>(runtimeSec) / 3600.0f;
    r.estimatedKwh    = r.effectivePowerKw * hours;
    r.energyValid     = true;

    if (cfg.electricityTariff > 0.0f) {
        r.estimatedCost = r.estimatedKwh * cfg.electricityTariff;
        r.costValid     = true;
    }
    return r;
}

size_t EnergyEstimator::sanitizeCsvCell(const char* input, char* outBuf, size_t outCap) {
    if (outBuf == nullptr || outCap == 0U) {
        return 0U;
    }
    if (input == nullptr || input[0] == '\0') {
        outBuf[0] = '\0';
        return 0U;
    }

    const char first         = input[0];
    const bool formulaHazard = (first == '=' || first == '+' || first == '-' || first == '@' ||
                                first == '\t' || first == '\r');
    bool needsQuotes         = formulaHazard;
    for (const char* p = input; *p != '\0'; ++p) {
        if (*p == ',' || *p == '"' || *p == '\n' || *p == '\r') {
            needsQuotes = true;
            break;
        }
    }

    size_t pos = 0U;
    if (needsQuotes && pos + 1U < outCap) {
        outBuf[pos++] = '"';
    }
    if (formulaHazard && pos + 1U < outCap) {
        outBuf[pos++] = '\'';
    }
    for (const char* p = input; *p != '\0' && pos + 2U < outCap; ++p) {
        if (*p == '\r' || *p == '\n') {
            outBuf[pos++] = ' ';
        } else if (*p == '"') {
            if (pos + 3U < outCap) {
                outBuf[pos++] = '"';
                outBuf[pos++] = '"';
            }
        } else {
            outBuf[pos++] = *p;
        }
    }
    if (needsQuotes && pos + 1U < outCap) {
        outBuf[pos++] = '"';
    }
    outBuf[pos] = '\0';
    return pos;
}

}  // namespace stats
}  // namespace tankview

#endif  // ENABLE_HISTORICAL_ANALYTICS
