#ifndef TANKVIEW_OPTIONAL_VALUE_H
#define TANKVIEW_OPTIONAL_VALUE_H

namespace tankview {

// Zero-heap C++11 optional wrapper so unavailable sensor/model values
// are NEVER silently represented as 0.
template <typename T>
struct OptionalValue {
    bool valid;
    T    value;

    constexpr OptionalValue() : valid(false), value{} {}
    constexpr explicit OptionalValue(const T& v) : valid(true), value(v) {}

    static constexpr OptionalValue<T> none() { return OptionalValue<T>(); }
    static constexpr OptionalValue<T> some(const T& v) { return OptionalValue<T>(v); }

    constexpr bool hasValue() const { return valid; }
    T valueOr(const T& fallback) const { return valid ? value : fallback; }
    void reset() {
        valid = false;
        value = T{};
    }
    void set(const T& v) {
        value = v;
        valid = true;
    }
};

using OptionalFloat  = OptionalValue<float>;
using OptionalInt32  = OptionalValue<int32_t>;
using OptionalUint8  = OptionalValue<uint8_t>;
using OptionalBool   = OptionalValue<bool>;

}  // namespace tankview

#endif  // TANKVIEW_OPTIONAL_VALUE_H
