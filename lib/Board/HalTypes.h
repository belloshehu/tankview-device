#ifndef TANKVIEW_HAL_TYPES_H
#define TANKVIEW_HAL_TYPES_H

#include <stdint.h>

namespace tankview {
namespace hal {

using PinNumber = int8_t;
using TimeMs    = uint32_t;
using TimeUs    = uint32_t;

constexpr PinNumber kPinUnassigned = -1;

enum class HalStatus : uint8_t {
    OK = 0,
    NOT_CONFIGURED,
    NOT_INITIALIZED,
    INVALID_ARG,
    BUS_ERROR,
    TIMEOUT,
    NACK,
    UNAVAILABLE,
    SAFETY_LOCKED
};

enum class PinMode : uint8_t {
    GPIO_INPUT_FLOATING = 0,
    GPIO_INPUT_PULLUP,
    GPIO_INPUT_PULLDOWN,
    GPIO_OUTPUT
};

}  // namespace hal
}  // namespace tankview

#endif  // TANKVIEW_HAL_TYPES_H
