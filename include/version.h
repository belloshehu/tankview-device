#ifndef TANKVIEW_VERSION_H
#define TANKVIEW_VERSION_H

#include <stdint.h>

namespace tankview {

constexpr uint8_t FW_VERSION_MAJOR = 2;
constexpr uint8_t FW_VERSION_MINOR = 0;
constexpr uint8_t FW_VERSION_PATCH = 0;

constexpr const char* FW_VERSION_STRING = "2.0.0-p16";
constexpr const char* FW_PRODUCT_NAME   = "TankView 2.0";
constexpr const char* FW_VENDOR_NAME    = "Sightek Nigeria Limited";
constexpr const char* FW_PHASE_LABEL    = "Phase 16 Predictive Maintenance & Preliminary HW Test";
constexpr const char* API_VERSION_STR   = "1";

}  // namespace tankview

#endif  // TANKVIEW_VERSION_H
