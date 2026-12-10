#include "StaticFileServer.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

namespace tankview {
namespace staticfiles {

namespace {

bool endsWithIgnoreCase(const char* str, const char* suffix) {
    if (str == nullptr || suffix == nullptr) {
        return false;
    }
    const size_t sLen = strlen(str);
    const size_t xLen = strlen(suffix);
    if (xLen > sLen) {
        return false;
    }
    const char* tail = str + (sLen - xLen);
    for (size_t i = 0U; i < xLen; ++i) {
        if (tolower(static_cast<unsigned char>(tail[i])) !=
            tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

bool containsIgnoreCase(const char* haystack, const char* needle) {
    if (haystack == nullptr || needle == nullptr || needle[0] == '\0') {
        return false;
    }
    const size_t nLen = strlen(needle);
    for (const char* p = haystack; *p != '\0'; ++p) {
        size_t i = 0U;
        while (i < nLen && p[i] != '\0' &&
               tolower(static_cast<unsigned char>(p[i])) ==
                   tolower(static_cast<unsigned char>(needle[i]))) {
            ++i;
        }
        if (i == nLen) {
            return true;
        }
    }
    return false;
}

}  // namespace

StaticFileServer::StaticFileServer(const storage::IFileSystem* webFs, const char* rootDir)
    : fs_(webFs), rootDir_(rootDir != nullptr ? rootDir : app_config::WEB_STATIC_ROOT_DIR) {}

bool StaticFileServer::isSafeRequestPath(const char* uri) {
    if (uri == nullptr || uri[0] != '/') {
        return false;
    }
    const size_t len = strnlen(uri, app_config::HTTP_MAX_URI_LENGTH + 1U);
    if (len == 0U || len > app_config::HTTP_MAX_URI_LENGTH) {
        return false;
    }
    for (size_t i = 0U; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(uri[i]);
        if (c < 0x20U || c == 0x7FU || c == '\\') {
            return false;
        }
    }
    if (strstr(uri, "..") != nullptr || strstr(uri, "//") != nullptr ||
        containsIgnoreCase(uri, "%2e") || containsIgnoreCase(uri, "%2f") ||
        containsIgnoreCase(uri, "%5c") || containsIgnoreCase(uri, "%00")) {
        return false;
    }
    // Explicitly block any attempt to reference internal operational directories
    if (strncmp(uri, "/data", 5U) == 0 || strncmp(uri, "/models", 7U) == 0 ||
        strncmp(uri, "/history", 8U) == 0 || strncmp(uri, "/config", 7U) == 0 ||
        strncmp(uri, "/nvs", 4U) == 0) {
        return false;
    }
    return true;
}

const char* StaticFileServer::mimeTypeForPath(const char* path) {
    if (endsWithIgnoreCase(path, ".html") || endsWithIgnoreCase(path, ".htm")) {
        return "text/html; charset=utf-8";
    }
    if (endsWithIgnoreCase(path, ".css")) {
        return "text/css; charset=utf-8";
    }
    if (endsWithIgnoreCase(path, ".js") || endsWithIgnoreCase(path, ".mjs")) {
        return "application/javascript; charset=utf-8";
    }
    if (endsWithIgnoreCase(path, ".svg")) {
        return "image/svg+xml";
    }
    if (endsWithIgnoreCase(path, ".png")) {
        return "image/png";
    }
    if (endsWithIgnoreCase(path, ".json")) {
        return "application/json; charset=utf-8";
    }
    if (endsWithIgnoreCase(path, ".woff2")) {
        return "font/woff2";
    }
    if (endsWithIgnoreCase(path, ".ico")) {
        return "image/x-icon";
    }
    return "application/octet-stream";
}

const char* StaticFileServer::cacheControlForPath(const char* path) {
    if (endsWithIgnoreCase(path, ".html") || endsWithIgnoreCase(path, ".json")) {
        return "no-cache";
    }
    return "public, max-age=86400";
}

StaticFileDescriptor StaticFileServer::resolve(const char* requestUri, bool acceptGzip) const {
    StaticFileDescriptor desc{};
    desc.status       = StaticResolveStatus::STATIC_NOT_FOUND;
    desc.mimeType     = "application/octet-stream";
    desc.cacheControl = "no-cache";
    desc.isGzipped    = false;
    desc.fileSize     = 0U;

    if (fs_ == nullptr || !fs_->isMounted()) {
        desc.status = StaticResolveStatus::STATIC_FS_UNAVAILABLE;
        return desc;
    }

    // Strip query string before path validation
    char cleanUri[app_config::HTTP_MAX_URI_LENGTH + 1U];
    memset(cleanUri, 0, sizeof(cleanUri));
    if (requestUri != nullptr) {
        const char* q  = strchr(requestUri, '?');
        const size_t n = (q != nullptr) ? static_cast<size_t>(q - requestUri)
                                        : strnlen(requestUri, sizeof(cleanUri) - 1U);
        const size_t cp = (n < sizeof(cleanUri) - 1U) ? n : (sizeof(cleanUri) - 1U);
        memcpy(cleanUri, requestUri, cp);
        cleanUri[cp] = '\0';
    }

    if (!isSafeRequestPath(cleanUri)) {
        desc.status = StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL;
        return desc;
    }

    // Normalize "/" -> "/index.html", and prevent double "/www/www/" prefix
    const char* rel = cleanUri;
    if (strcmp(cleanUri, "/") == 0) {
        rel = "/index.html";
    } else if (strncmp(cleanUri, rootDir_, strlen(rootDir_)) == 0 &&
               (cleanUri[strlen(rootDir_)] == '/' || cleanUri[strlen(rootDir_)] == '\0')) {
        rel = cleanUri + strlen(rootDir_);
        if (rel[0] == '\0' || strcmp(rel, "/") == 0) {
            rel = "/index.html";
        }
    }

    char basePath[92];
    const int n = snprintf(basePath, sizeof(basePath), "%s%s", rootDir_, rel);
    if (n <= 0 || static_cast<size_t>(n) >= sizeof(basePath)) {
        desc.status = StaticResolveStatus::STATIC_FORBIDDEN_TRAVERSAL;
        return desc;
    }

    // Check precompressed `.gz` first when client supports gzip
    if (acceptGzip) {
        char gzPath[96];
        const int gn = snprintf(gzPath, sizeof(gzPath), "%s.gz", basePath);
        if (gn > 0 && static_cast<size_t>(gn) < sizeof(gzPath) && fs_->fileExists(gzPath)) {
            desc.status       = StaticResolveStatus::STATIC_OK;
            strncpy(desc.resolvedPath, gzPath, sizeof(desc.resolvedPath) - 1U);
            desc.mimeType     = mimeTypeForPath(basePath);
            desc.cacheControl = cacheControlForPath(basePath);
            desc.isGzipped    = true;
            desc.fileSize     = fs_->fileSize(gzPath);
            return desc;
        }
    }

    if (fs_->fileExists(basePath)) {
        desc.status       = StaticResolveStatus::STATIC_OK;
        strncpy(desc.resolvedPath, basePath, sizeof(desc.resolvedPath) - 1U);
        desc.mimeType     = mimeTypeForPath(basePath);
        desc.cacheControl = cacheControlForPath(basePath);
        desc.isGzipped    = false;
        desc.fileSize     = fs_->fileSize(basePath);
        return desc;
    }

    // SPA client-side route fallback: extensionless, safe non-API/WS routes resolve to index.html
    const bool isApiOrWs =
        (strncmp(cleanUri, "/api/", 5U) == 0 || strcmp(cleanUri, "/api") == 0 ||
         strncmp(cleanUri, "/ws/", 4U) == 0 || strcmp(cleanUri, "/ws") == 0);
    const char* lastSlash = strrchr(cleanUri, '/');
    const bool hasExt     = (lastSlash != nullptr && strchr(lastSlash, '.') != nullptr);
    if (!isApiOrWs && !hasExt) {
        char idxGz[96];
        snprintf(idxGz, sizeof(idxGz), "%s/index.html.gz", rootDir_);
        if (acceptGzip && fs_->fileExists(idxGz)) {
            desc.status       = StaticResolveStatus::STATIC_OK;
            strncpy(desc.resolvedPath, idxGz, sizeof(desc.resolvedPath) - 1U);
            desc.mimeType     = "text/html; charset=utf-8";
            desc.cacheControl = "no-cache";
            desc.isGzipped    = true;
            desc.fileSize     = fs_->fileSize(idxGz);
            return desc;
        }
        char idxPlain[92];
        snprintf(idxPlain, sizeof(idxPlain), "%s/index.html", rootDir_);
        if (fs_->fileExists(idxPlain)) {
            desc.status       = StaticResolveStatus::STATIC_OK;
            strncpy(desc.resolvedPath, idxPlain, sizeof(idxPlain) - 1U);
            desc.mimeType     = "text/html; charset=utf-8";
            desc.cacheControl = "no-cache";
            desc.isGzipped    = false;
            desc.fileSize     = fs_->fileSize(idxPlain);
            return desc;
        }
    }

    desc.status = StaticResolveStatus::STATIC_NOT_FOUND;
    return desc;
}

bool StaticFileServer::readChunk(const StaticFileDescriptor& desc, size_t offset, uint8_t* outBuf,
                                 size_t maxLen, size_t& outRead) const {
    outRead = 0U;
    if (fs_ == nullptr || desc.status != StaticResolveStatus::STATIC_OK || outBuf == nullptr ||
        maxLen == 0U) {
        return false;
    }
    return fs_->readSlice(desc.resolvedPath, offset, outBuf, maxLen, outRead) ==
           storage::StorageResult::SUCCESS;
}

bool StaticFileServer::streamFile(
    const StaticFileDescriptor& desc, uint8_t* chunkBuf, size_t chunkCap,
    bool (*onChunk)(const uint8_t* data, size_t len, void* ctx), void* ctx) const {
    if (fs_ == nullptr || desc.status != StaticResolveStatus::STATIC_OK || chunkBuf == nullptr ||
        chunkCap == 0U || onChunk == nullptr) {
        return false;
    }
    return fs_->streamFile(desc.resolvedPath, chunkBuf, chunkCap, onChunk, ctx) ==
           storage::StorageResult::SUCCESS;
}

}  // namespace staticfiles
}  // namespace tankview
