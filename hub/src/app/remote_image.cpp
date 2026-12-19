#include "app/remote_image.hpp"

#include "app/diag.hpp"

#include <atomic>

#include <sys/stat.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#include "mil/http.hpp"

namespace hub {

namespace {

constexpr const char* kImageCacheDir = "sdmc:/switch/mil_manager/cache/hub-images";

struct Decoded {
    int width = 0;
    int height = 0;
    std::vector<unsigned char> rgba;
};

struct Job {
    std::string url;
    int maxWidth = 0;
    int maxHeight = 0;
    std::weak_ptr<bool> alive;
    std::function<void(std::shared_ptr<Decoded>)> done;
};

std::string CachePathFor(const std::string& url) {
    std::uint64_t hash = 1469598103934665603ULL;  // FNV-1a
    for (unsigned char c : url) {
        hash = (hash ^ c) * 1099511628211ULL;
    }
    char name[40];
    std::snprintf(name, sizeof(name), "/%016llx.img", static_cast<unsigned long long>(hash));
    return std::string(kImageCacheDir) + name;
}

bool FileExists(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0 && info.st_size > 0;
}

void EnsureCacheDir() {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/mil_manager", 0777);
    mkdir("sdmc:/switch/mil_manager/cache", 0777);
    mkdir(kImageCacheDir, 0777);
}

// Redução por média de área (boa qualidade para encolher capas 1280x720 -> cards).
std::shared_ptr<Decoded> DecodeAndFit(const std::string& path, int maxWidth, int maxHeight) {
    int width = 0;
    int height = 0;
    int channels = 0;
    unsigned char* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (!pixels) {
        return nullptr;
    }
    const double scale = std::min({1.0, static_cast<double>(maxWidth) / width, static_cast<double>(maxHeight) / height});
    auto out = std::make_shared<Decoded>();
    out->width = std::max(1, static_cast<int>(width * scale));
    out->height = std::max(1, static_cast<int>(height * scale));
    out->rgba.resize(static_cast<std::size_t>(out->width) * out->height * 4);
    if (scale >= 1.0) {
        std::copy(pixels, pixels + out->rgba.size(), out->rgba.begin());
    } else {
        for (int y = 0; y < out->height; ++y) {
            const int y0 = y * height / out->height;
            const int y1 = std::max(y0 + 1, (y + 1) * height / out->height);
            for (int x = 0; x < out->width; ++x) {
                const int x0 = x * width / out->width;
                const int x1 = std::max(x0 + 1, (x + 1) * width / out->width);
                unsigned sum[4] = {0, 0, 0, 0};
                for (int sy = y0; sy < y1; ++sy) {
                    const unsigned char* row = pixels + (static_cast<std::size_t>(sy) * width + x0) * 4;
                    for (int sx = x0; sx < x1; ++sx, row += 4) {
                        sum[0] += row[0];
                        sum[1] += row[1];
                        sum[2] += row[2];
                        sum[3] += row[3];
                    }
                }
                const unsigned count = static_cast<unsigned>((y1 - y0) * (x1 - x0));
                unsigned char* dst = &out->rgba[(static_cast<std::size_t>(y) * out->width + x) * 4];
                for (int c = 0; c < 4; ++c) {
                    dst[c] = static_cast<unsigned char>(sum[c] / count);
                }
            }
        }
    }
    stbi_image_free(pixels);
    return out;
}

class ImageQueue {
public:
    static ImageQueue& instance() {
        static ImageQueue queue;
        return queue;
    }

    void push(Job job) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            jobs_.push_back(std::move(job));
        }
        wake_.notify_one();
    }

    void clear() {
        std::lock_guard<std::mutex> lock(mutex_);
        jobs_.clear();
    }

private:
    ImageQueue() {
        EnsureCacheDir();
        // Duas threads bastam para as capas visíveis e aliviam a rede do console
        // (o LiteFoil usa uma só para ícones remotos).
        // IMPORTANTE: nunca usar std::thread::detach() — a libnx não implementa
        // pthread_detach e o app termina (std::terminate) no console e no Eden.
        // As threads ficam guardadas e são encerradas com join no destrutor.
        for (int i = 0; i < 2; ++i) {
            try {
                workers_.emplace_back([this]() { run(); });
                diag::Step("imagens: thread " + std::to_string(i) + " criada");
            } catch (const std::exception& error) {
                diag::Step(std::string("imagens: não foi possível criar thread: ") + error.what());
            }
        }
    }

public:
    ~ImageQueue() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            cancel_ = true;  // interrompe o download em andamento
            jobs_.clear();
        }
        wake_.notify_all();
        for (auto& worker : workers_) {
            if (worker.joinable()) {
                worker.join();  // no máximo espera o download em andamento
            }
        }
    }

private:

    void run() {
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this]() { return stopping_ || !jobs_.empty(); });
                if (stopping_) {
                    return;
                }
                // LIFO: as imagens pedidas por último são as que estão na tela agora.
                job = std::move(jobs_.back());
                jobs_.pop_back();
            }
            if (job.alive.expired()) {
                continue;
            }
            // Caminho local (ex.: ícone extraído do jogo instalado): decodifica direto.
            const bool isLocal = job.url.rfind("http://", 0) != 0 && job.url.rfind("https://", 0) != 0;
            if (isLocal) {
                auto decoded = DecodeAndFit(job.url, job.maxWidth, job.maxHeight);
                if (decoded && !job.alive.expired()) {
                    brls::sync([job, decoded]() {
                        if (!job.alive.expired()) {
                            job.done(decoded);
                        }
                    });
                }
                continue;
            }
            const std::string path = CachePathFor(job.url);
            const int traceId = traced_.fetch_add(1);
            const bool trace = traceId < 12;  // registra só as primeiras (o log fica curto)
            if (trace) {
                diag::Step("imagem " + std::to_string(traceId) + ": " + job.url);
            }
            // A mesma capa pode aparecer em várias linhas ao mesmo tempo: só uma thread
            // baixa cada arquivo (as outras esperam e usam o cache).
            std::unique_lock<std::mutex> fileLock(stripes_[std::hash<std::string>{}(path) % kStripes]);
            if (!FileExists(path)) {
                const std::string partial = path + ".part";
                std::size_t bytes = 0;
                std::string error;
                mil::HttpDownloadOptions options;
                options.retryCount = 2;
                options.probeDownloadInfo = false;
                options.allowResume = false;
                options.requestTimeoutMs = 30000;
                mil::HttpCancelScope cancelScope(&cancel_);
                if (!mil::HttpDownloadToFileWithOptions(job.url, partial, options, &bytes, error) || bytes == 0 ||
                    std::rename(partial.c_str(), path.c_str()) != 0) {
                    if (trace) {
                        diag::Step("imagem " + std::to_string(traceId) + ": falhou: " + error);
                    }
                    std::remove(partial.c_str());
                    continue;
                }
                if (trace) {
                    diag::Step("imagem " + std::to_string(traceId) + ": " + std::to_string(bytes) + " bytes");
                }
            }
            fileLock.unlock();
            if (job.alive.expired()) {
                continue;
            }
            auto decoded = DecodeAndFit(path, job.maxWidth, job.maxHeight);
            if (trace) {
                diag::Step("imagem " + std::to_string(traceId) + (decoded ? ": decodificada" : ": inválida"));
            }
            if (!decoded) {
                std::remove(path.c_str());  // arquivo inválido: baixa de novo na próxima vez
                continue;
            }
            brls::sync([job, decoded]() {
                if (!job.alive.expired()) {
                    job.done(decoded);
                }
            });
        }
    }

    std::atomic<int> traced_{0};
    bool stopping_ = false;
    std::atomic<bool> cancel_{false};
    static constexpr std::size_t kStripes = 16;
    std::mutex stripes_[kStripes];
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::vector<std::thread> workers_;
};

}  // namespace

RemoteImage::RemoteImage() : alive_(std::make_shared<bool>(true)) {
    setScalingType(brls::ImageScalingType::FILL);
}

RemoteImage::~RemoteImage() { alive_.reset(); }

void RemoteImage::setUrl(const std::string& url, int maxWidth, int maxHeight) {
    if (url.empty() || url == url_) {
        return;
    }
    url_ = url;
    alive_ = std::make_shared<bool>(true);  // invalida pedidos anteriores desta view
    Job job;
    job.url = url;
    job.maxWidth = maxWidth;
    job.maxHeight = maxHeight;
    job.alive = alive_;
    job.done = [this](std::shared_ptr<Decoded> decoded) {
        NVGcontext* vg = brls::Application::getNVGContext();
        const int texture = nvgCreateImageRGBA(vg, decoded->width, decoded->height, 0, decoded->rgba.data());
        if (texture > 0) {
            innerSetImage(texture);
        }
    };
    ImageQueue::instance().push(std::move(job));
}

void CancelPendingImages() { ImageQueue::instance().clear(); }

}  // namespace hub
