#ifndef TANKVIEW_JSON_CODEC_H
#define TANKVIEW_JSON_CODEC_H

#include <stddef.h>
#include <stdint.h>

namespace tankview {
namespace api {

// Zero-heap bounded JSON serializer (Phase 9 Option A — keeps platformio.ini untouched!).
// - Automatically escapes JSON strings and rejects non-finite floats (emits `null`).
// - Tracks buffer overflow cleanly so truncated JSON is never sent as HTTP 200.
class JsonWriter {
public:
    JsonWriter(char* buffer, size_t capacity);

    void beginObject();
    void endObject();
    void beginArray();
    void endArray();

    void key(const char* name);
    void keyString(const char* name, const char* value);
    void keyBool(const char* name, bool value);
    void keyInt(const char* name, int32_t value);
    void keyUInt(const char* name, uint32_t value);
    void keyUInt64(const char* name, uint64_t value);
    void keyFloat(const char* name, float value, uint8_t decimals = 2U);
    void keyOptionalFloat(const char* name, bool hasVal, float value, uint8_t decimals = 2U);
    void keyNull(const char* name);
    void keyRawJson(const char* name, const char* rawJson);

    void valueString(const char* value);
    void valueUInt(uint32_t value);
    void valueFloat(float value, uint8_t decimals = 2U);
    void valueNull();

    size_t length() const { return pos_; }
    bool overflowed() const { return overflow_; }
    const char* c_str() const { return buf_; }

private:
    static constexpr size_t kMaxDepth = 12U;

    void prepareValue();
    void putChar(char c);
    void putRaw(const char* s);
    void putEscapedString(const char* s);

    char*  buf_;
    size_t cap_;
    size_t pos_;
    bool   overflow_;
    bool   expectingValueAfterKey_;
    bool   needComma_[kMaxDepth];
    size_t depth_;
};

// Strict RFC-8259 JSON validator & bounded field extractor for REST/WS payloads (zero heap!).
// - Rejects malformed JSON, trailing garbage, non-finite numbers (NaN/Infinity), unterminated
//   strings, and excessive nesting depth (> 6).
class JsonParser {
public:
    enum class ParseStatus : uint8_t {
        JSON_OK = 0,
        JSON_EMPTY,
        JSON_MALFORMED,
        JSON_DEPTH_EXCEEDED,
        JSON_NON_FINITE_NUMBER,
        JSON_TYPE_MISMATCH,
        JSON_NOT_FOUND
    };

    static ParseStatus validateObject(const char* json, size_t len);

    // Typed top-level field extraction from a validated JSON object
    static ParseStatus getString(const char* json, size_t len, const char* key, char* outBuf,
                                 size_t maxLen);
    static ParseStatus getInt(const char* json, size_t len, const char* key, int32_t& outVal);
    static ParseStatus getUInt(const char* json, size_t len, const char* key, uint32_t& outVal);
    static ParseStatus getFloat(const char* json, size_t len, const char* key, float& outVal);
    static ParseStatus getBool(const char* json, size_t len, const char* key, bool& outVal);
    static ParseStatus getStringArray(const char* json, size_t len, const char* key,
                                      char outItems[][32], size_t maxItems, size_t& outCount);
    static bool hasKey(const char* json, size_t len, const char* key);

private:
    static ParseStatus findKeyValueSpan(const char* json, size_t len, const char* key,
                                        size_t& outStart, size_t& outEnd);
    static ParseStatus validateValue(const char* s, size_t len, size_t& pos, uint8_t depth);
    static void skipWs(const char* s, size_t len, size_t& pos);
    static ParseStatus skipString(const char* s, size_t len, size_t& pos);
    static ParseStatus skipNumber(const char* s, size_t len, size_t& pos);
};

}  // namespace api
}  // namespace tankview

#endif  // TANKVIEW_JSON_CODEC_H
