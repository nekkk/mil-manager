#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "mil/encoding.hpp"

namespace mil {

using HttpProgressCallback = void (*)(std::uint64_t downloadedBytes,
                                      std::uint64_t totalBytes,
                                      bool totalKnown,
                                      void* userData);

struct HttpResponse {
    long statusCode = 0;
    std::string body;
};

struct HttpDownloadInfo {
    bool sizeKnown = false;
    std::uint64_t contentLength = 0;
    bool acceptRanges = false;
};

struct HttpDownloadOptions {
    long connectTimeoutMs = 12000;
    long requestTimeoutMs = 120000;
    int retryCount = 3;
    bool probeDownloadInfo = true;
    bool allowResume = true;
    HttpProgressCallback progressCallback = nullptr;
    void* progressUserData = nullptr;
};

bool HttpGetToString(const std::string& url, HttpResponse& response, std::string& error);
bool HttpGetDownloadInfo(const std::string& url, HttpDownloadInfo& info, std::string& error);
bool HttpDownloadToFile(const std::string& url, const std::string& outputPath, std::size_t* downloadedBytes, std::string& error);
bool HttpDownloadToFileWithOptions(const std::string& url,
                                   const std::string& outputPath,
                                   const HttpDownloadOptions& options,
                                   std::size_t* downloadedBytes,
                                   std::string& error);
bool HttpGetWithCache(const std::vector<std::string>& urls,
                      const std::string& cachePath,
                      HttpResponse& response,
                      std::string& source,
                      std::string& error);

// Cancelamento cooperativo: enquanto um HttpCancelScope estiver vivo na thread,
// os downloads dela são interrompidos assim que *token virar true.
class HttpCancelScope {
public:
    explicit HttpCancelScope(const std::atomic<bool>* token);
    ~HttpCancelScope();
    HttpCancelScope(const HttpCancelScope&) = delete;
    HttpCancelScope& operator=(const HttpCancelScope&) = delete;

private:
    const std::atomic<bool>* previous_;
};

// true se a thread atual tem um pedido de cancelamento ativo.
bool HttpCancelRequested();

constexpr const char* kHttpCancelledError = "Download cancelado.";

// Liga/desliga a verificação de certificados HTTPS (padrão: ligada).
// caBundlePath: arquivo PEM com as autoridades confiáveis.
void ConfigureHttpTls(bool verify, const std::string& caBundlePath);
constexpr const char* kDefaultCaBundlePath = "romfs:/certs/cacert.pem";

}  // namespace mil
