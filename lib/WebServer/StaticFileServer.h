#ifndef TANKVIEW_STATIC_FILE_SERVER_H
#define TANKVIEW_STATIC_FILE_SERVER_H

#include <stddef.h>
#include <stdint.h>

#include "IFileSystem.h"
#include "app_config.h"

namespace tankview {
namespace staticfiles {

enum class StaticResolveStatus : uint8_t {
    STATIC_OK = 0,
    STATIC_NOT_FOUND,
    STATIC_FORBIDDEN_TRAVERSAL,
    STATIC_FS_UNAVAILABLE,
    STATIC_METHOD_NOT_ALLOWED
};

struct StaticFileDescriptor {
    StaticResolveStatus status;
    char                resolvedPath[96];
    const char*         mimeType;
    const char*         cacheControl;
    bool                isGzipped;
    size_t              fileSize;
};

// Strictly isolated LittleFS static web asset server (Phase 9 Section 29).
// - Operates ONLY on the dedicated `webui` IFileSystem partition (NEVER `datafs` or NVS!).
// - Enforces strict containment under WEB_STATIC_ROOT_DIR ("/www") and blocks all traversal
//   attempts ("..", "%2e", "\\", null bytes, control chars, or forbidden paths).
// - Supports precompressed `.gz` assets, correct MIME types, and Cache-Control headers.
class StaticFileServer {
public:
    explicit StaticFileServer(const storage::IFileSystem* webFs,
                              const char* rootDir = app_config::WEB_STATIC_ROOT_DIR);

    StaticFileDescriptor resolve(const char* requestUri, bool acceptGzip) const;

    // Stream chunk from resolved file (bounded caller buffer — never loads full file into RAM)
    bool readChunk(const StaticFileDescriptor& desc, size_t offset, uint8_t* outBuf, size_t maxLen,
                   size_t& outRead) const;

    // Stream entire resolved file sequentially with a single open file handle.
    bool streamFile(const StaticFileDescriptor& desc, uint8_t* chunkBuf, size_t chunkCap,
                    bool (*onChunk)(const uint8_t* data, size_t len, void* ctx),
                    void* ctx) const;

    static bool isSafeRequestPath(const char* uri);
    static const char* mimeTypeForPath(const char* path);
    static const char* cacheControlForPath(const char* path);

private:
    const storage::IFileSystem* fs_;
    const char*                 rootDir_;
};

}  // namespace staticfiles
}  // namespace tankview

#endif  // TANKVIEW_STATIC_FILE_SERVER_H
