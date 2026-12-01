#ifndef TANKVIEW_STORAGE_RESULT_H
#define TANKVIEW_STORAGE_RESULT_H

#include <stdint.h>

namespace tankview {
namespace storage {

// All 11 structured storage result codes (Phase 6 Section 5).
enum class StorageResult : uint8_t {
    SUCCESS = 0,
    NOT_INITIALIZED,
    NOT_FOUND,
    INVALID_DATA,
    STORAGE_FULL,
    WRITE_FAILED,
    READ_FAILED,
    CORRUPTED_RECORD,
    UNSUPPORTED_SCHEMA,
    RECOVERY_REQUIRED,
    BUSY
};

inline const char* storageResultToStr(StorageResult r) {
    switch (r) {
        case StorageResult::SUCCESS:
            return "OK";
        case StorageResult::NOT_INITIALIZED:
            return "NOT_INIT";
        case StorageResult::NOT_FOUND:
            return "NOT_FOUND";
        case StorageResult::INVALID_DATA:
            return "INVALID";
        case StorageResult::STORAGE_FULL:
            return "FULL";
        case StorageResult::WRITE_FAILED:
            return "WRITE_FAIL";
        case StorageResult::READ_FAILED:
            return "READ_FAIL";
        case StorageResult::CORRUPTED_RECORD:
            return "CORRUPT";
        case StorageResult::UNSUPPORTED_SCHEMA:
            return "BAD_SCHEMA";
        case StorageResult::RECOVERY_REQUIRED:
            return "RECOVERY";
        case StorageResult::BUSY:
            return "BUSY";
        default:
            return "UNKNOWN";
    }
}

}  // namespace storage
}  // namespace tankview

#endif  // TANKVIEW_STORAGE_RESULT_H
