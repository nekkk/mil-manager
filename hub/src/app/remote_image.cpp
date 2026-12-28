#include "app/remote_image.hpp"

#include "app/diag.hpp"
#include "app/threads.hpp"

#include <atomic>
#include <chrono>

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

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "app/stb_image_write.h"

#include <dirent.h>
#include <list>
#include <unordered_map>

#include "mil/http.hpp"

namespace hub {

namespace {

constexpr const char* kImageCacheDir = "sdmc:/switch/mil_hub/cache/hub-images";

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

std::uint64_t HashUrl(const std::string& url) {
    std::uint64_t hash = 1469598103934665603ULL;  // FNV-1a
    for (unsigned char c : url) {
        hash = (hash ^ c) * 1099511628211ULL;
    }
    return hash;
}

// Original baixado (temporário: apagado assim que a versão reduzida é gravada).
std::string CachePathFor(const std::string& url) {
    char name[40];
    std::snprintf(name, sizeof(name), "/%016llx.dl", static_cast<unsigned long long>(HashUrl(url)));
    return std::string(kImageCacheDir) + name;
}

// Versão já reduzida ao tamanho de exibição: é o que fica no cartão.
// Abrir uma capa 1920x1080 custava ~500 KB de download e um decode pesado a cada
// troca de aba; a versão reduzida tem ~20-40 KB e decodifica em poucos ms.
std::string ProcessedPathFor(const std::string& url, int maxWidth, int maxHeight) {
    char name[64];
    std::snprintf(name, sizeof(name), "/%016llx-%dx%d.pic", static_cast<unsigned long long>(HashUrl(url)), maxWidth, maxHeight);
    return std::string(kImageCacheDir) + name;
}

bool IsRemote(const std::string& url) { return url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0; }

std::string HostOf(const std::string& url) {
    const std::size_t start = url.find("://");
    const std::size_t from = start == std::string::npos ? 0 : start + 3;
    return url.substr(from, url.find('/', from) - from);
}

std::string MemoryKey(const std::string& url, int maxWidth, int maxHeight) {
    return url + "|" + std::to_string(maxWidth) + "x" + std::to_string(maxHeight);
}

bool FileExists(const std::string& path) {
    struct stat info {};
    return stat(path.c_str(), &info) == 0 && info.st_size > 0;
}

void EnsureCacheDir() {
    mkdir("sdmc:/switch", 0777);
    mkdir("sdmc:/switch/mil_hub", 0777);
    mkdir("sdmc:/switch/mil_hub/cache", 0777);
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

bool HasTransparency(const Decoded& image) {
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) {
        if (image.rgba[i] != 255) {
            return true;
        }
    }
    return false;
}

void StbWriteToFile(void* context, void* data, int size) {
    std::fwrite(data, 1, static_cast<std::size_t>(size), static_cast<std::FILE*>(context));
}

// Grava a imagem reduzida (PNG se tiver transparência, senão JPEG).
bool WriteProcessed(const Decoded& image, const std::string& path) {
    const std::string partial = path + ".part";
    std::FILE* file = std::fopen(partial.c_str(), "wb");
    if (!file) {
        return false;
    }
    const int ok = HasTransparency(image)
                       ? stbi_write_png_to_func(StbWriteToFile, file, image.width, image.height, 4, image.rgba.data(),
                                                image.width * 4)
                       : stbi_write_jpg_to_func(StbWriteToFile, file, image.width, image.height, 4, image.rgba.data(), 88);
    std::fclose(file);
    if (!ok || std::rename(partial.c_str(), path.c_str()) != 0) {
        std::remove(partial.c_str());
        return false;
    }
    return true;
}

// Imagens já decodificadas, em memória: trocar de aba e voltar não recarrega nada.
class MemoryCache {
public:
    static MemoryCache& instance() {
        static MemoryCache cache;
        return cache;
    }

    std::shared_ptr<Decoded> get(const std::string& key) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = index_.find(key);
        if (it == index_.end()) {
            return nullptr;
        }
        order_.splice(order_.begin(), order_, it->second);
        return it->second->second;
    }

    void put(const std::string& key, std::shared_ptr<Decoded> image) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (index_.count(key)) {
            return;
        }
        bytes_ += image->rgba.size();
        order_.emplace_front(key, std::move(image));
        index_[key] = order_.begin();
        while (bytes_ > kBudgetBytes && order_.size() > 1) {
            bytes_ -= order_.back().second->rgba.size();
            index_.erase(order_.back().first);
            order_.pop_back();
        }
    }

private:
    static constexpr std::size_t kBudgetBytes = 24u * 1024u * 1024u;  // miniaturas e as últimas artes grandes
    std::mutex mutex_;
    std::list<std::pair<std::string, std::shared_ptr<Decoded>>> order_;
    std::unordered_map<std::string, std::list<std::pair<std::string, std::shared_ptr<Decoded>>>::iterator> index_;
    std::size_t bytes_ = 0;
};

class ImageQueue {
public:
    static ImageQueue& instance() {
        static ImageQueue queue;
        return queue;
    }

    void push(Job job) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            // Arquivos do cartão abrem na hora: não esperam os downloads da fila.
            if (IsRemote(job.url)) {
                jobs_.push_back(std::move(job));
            } else {
                jobs_.push_front(std::move(job));
            }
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
                workers_.push_back(std::make_unique<BigThread>([this]() { run(); }, 512 * 1024));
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
        workers_.clear();  // join (no máximo espera o download em andamento)
    }

private:
    // Falha de rede (comum no Wi-Fi do console e no SSL dos emuladores): tenta de novo
    // mais tarde, com prioridade baixa (frente da fila = última a ser atendida).
    void failed(Job job) {
        std::lock_guard<std::mutex> lock(mutex_);
        int& attempts = failures_[job.url];
        if (++attempts > 3 || job.alive.expired()) {
            return;
        }
        jobs_.push_back(std::move(job));  // volta para o fim da fila
        wake_.notify_one();
    }

    // Um servidor que não responde (ex.: DNS que bloqueia a Nintendo) prenderia as duas
    // threads em tentativas: depois de três falhas seguidas ele descansa um minuto.
    bool hostPaused(const std::string& url) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = hosts_.find(HostOf(url));
        return it != hosts_.end() && std::chrono::steady_clock::now() < it->second.pausedUntil;
    }

    void hostResult(const std::string& url, bool ok, const std::string& error) {
        std::lock_guard<std::mutex> lock(mutex_);
        const std::string host = HostOf(url);
        if (ok) {
            hosts_.erase(host);
            return;
        }
        HostState& state = hosts_[host];
        if (++state.failures >= 3) {
            state.failures = 0;
            state.pausedUntil = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            diag::Step("imagens: " + host + " não responde, pausa de 1 min (" + error + ")");
        }
    }

    // Uma vez por execução: remove os originais grandes do formato anterior (*.img).
    void cleanupLegacyCache() {
        if (DIR* dir = opendir(kImageCacheDir)) {
            std::vector<std::string> stale;
            while (dirent* item = readdir(dir)) {
                const std::string name = item->d_name;
                if (name.size() > 4 && (name.compare(name.size() - 4, 4, ".img") == 0 ||
                                        name.compare(name.size() - 3, 3, ".dl") == 0 ||
                                        name.compare(name.size() - 5, 5, ".part") == 0)) {
                    stale.push_back(std::string(kImageCacheDir) + "/" + name);
                }
            }
            closedir(dir);
            for (const auto& path : stale) {
                std::remove(path.c_str());
            }
            if (!stale.empty()) {
                diag::Step("imagens: " + std::to_string(stale.size()) + " arquivos antigos removidos do cache");
            }
        }
    }

    void run() {
        if (cleanupClaimed_.exchange(true) == false) {
            cleanupLegacyCache();
        }
        for (;;) {
            Job job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this]() { return stopping_ || !jobs_.empty(); });
                if (stopping_) {
                    return;
                }
                // LIFO: as imagens pedidas por último são as que estão na tela agora.
                // FIFO: os pedidos chegam na ordem em que as imagens aparecem na tela.
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            if (job.alive.expired()) {
                continue;
            }
            // Caminho local (ex.: ícone extraído do jogo instalado): decodifica direto.
            if (!IsRemote(job.url)) {
                auto decoded = DecodeAndFit(job.url, job.maxWidth, job.maxHeight);
                if (decoded) {
                    MemoryCache::instance().put(MemoryKey(job.url, job.maxWidth, job.maxHeight), decoded);
                }
                if (decoded && !job.alive.expired()) {
                    brls::sync([job, decoded]() {
                        if (!job.alive.expired()) {
                            job.done(decoded);
                        }
                    });
                }
                continue;
            }
            const std::string processed = ProcessedPathFor(job.url, job.maxWidth, job.maxHeight);
            const int traceId = traced_.fetch_add(1);
            const bool trace = traceId < 12;  // registra só as primeiras (o log fica curto)
            // A mesma capa pode aparecer em várias linhas ao mesmo tempo: só uma thread
            // prepara cada arquivo (as outras esperam e usam o resultado).
            std::unique_lock<std::mutex> fileLock(stripes_[HashUrl(processed) % kStripes]);
            std::shared_ptr<Decoded> decoded;
            if (FileExists(processed)) {
                decoded = DecodeAndFit(processed, job.maxWidth, job.maxHeight);
                if (!decoded) {
                    std::remove(processed.c_str());
                }
            }
            if (!decoded) {
                if (trace) {
                    diag::Step("imagem " + std::to_string(traceId) + ": baixando " + job.url);
                }
                if (hostPaused(job.url)) {
                    continue;
                }
                const std::string original = CachePathFor(job.url);
                const std::string partial = original + ".part";
                std::size_t bytes = 0;
                std::string error;
                mil::HttpDownloadOptions options;
                options.retryCount = 2;
                options.probeDownloadInfo = false;
                options.allowResume = false;
                options.requestTimeoutMs = 30000;
                mil::HttpCancelScope cancelScope(&cancel_);
                if (!mil::HttpDownloadToFileWithOptions(job.url, partial, options, &bytes, error) || bytes == 0 ||
                    std::rename(partial.c_str(), original.c_str()) != 0) {
                    if (trace) {
                        diag::Step("imagem " + std::to_string(traceId) + ": falhou: " + error);
                    }
                    std::remove(partial.c_str());
                    hostResult(job.url, false, error);
                    failed(job);
                    continue;
                }
                hostResult(job.url, true, error);
                decoded = DecodeAndFit(original, job.maxWidth, job.maxHeight);
                std::remove(original.c_str());  // só a versão reduzida fica no cartão
                if (!decoded) {
                    failed(job);
                    continue;
                }
                WriteProcessed(*decoded, processed);
                if (trace) {
                    diag::Step("imagem " + std::to_string(traceId) + ": " + std::to_string(bytes) + " bytes -> " +
                               std::to_string(decoded->width) + "x" + std::to_string(decoded->height));
                }
            }
            fileLock.unlock();
            MemoryCache::instance().put(MemoryKey(job.url, job.maxWidth, job.maxHeight), decoded);
            if (job.alive.expired()) {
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
    std::atomic<bool> cleanupClaimed_{false};
    std::unordered_map<std::string, int> failures_;
    struct HostState {
        int failures = 0;  // seguidas
        std::chrono::steady_clock::time_point pausedUntil{};
    };
    std::unordered_map<std::string, HostState> hosts_;
    std::atomic<bool> cancel_{false};
    static constexpr std::size_t kStripes = 16;
    std::mutex stripes_[kStripes];
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Job> jobs_;
    std::vector<std::unique_ptr<BigThread>> workers_;
};

}  // namespace

RemoteImage::RemoteImage() : alive_(std::make_shared<bool>(true)) {
    setScalingType(brls::ImageScalingType::FILL);
}

RemoteImage::~RemoteImage() { alive_.reset(); }

namespace {
// Orçamento de texturas por quadro: criar muitas de uma vez trava a rolagem.
constexpr int kUploadsPerFrame = 2;
int g_uploadsLeft = kUploadsPerFrame;
std::chrono::steady_clock::time_point g_budgetReset;

bool TakeUploadBudget() {
    const auto now = std::chrono::steady_clock::now();
    if (now - g_budgetReset > std::chrono::milliseconds(12)) {  // novo quadro
        g_budgetReset = now;
        g_uploadsLeft = kUploadsPerFrame;
    }
    if (g_uploadsLeft <= 0) {
        return false;
    }
    --g_uploadsLeft;
    return true;
}
}  // namespace

void RemoteImage::setUrl(const std::string& url, int maxWidth, int maxHeight) {
    if (url.empty() || url == url_) {
        return;
    }
    url_ = url;
    maxWidth_ = maxWidth;
    maxHeight_ = maxHeight;
    alive_ = std::make_shared<bool>(true);  // invalida pedidos anteriores desta view
    readyDecoded_.reset();
    // Já decodificada nesta sessão: entra na fila de texturas sem tocar na rede/SD.
    if (auto cached = MemoryCache::instance().get(MemoryKey(url, maxWidth, maxHeight))) {
        readyDecoded_ = cached;
        requested_ = true;
        return;
    }
    requested_ = false;  // pedido só quando aparecer na tela (ver draw)
}

void RemoteImage::prepare(NVGcontext* vg, float x, float y, float width, float height) {
    if (readyDecoded_ && TakeUploadBudget()) {
        auto decoded = std::static_pointer_cast<Decoded>(readyDecoded_);
        readyDecoded_.reset();
        const int texture = nvgCreateImageRGBA(vg, decoded->width, decoded->height, 0, decoded->rgba.data());
        if (texture > 0) {
            innerSetImage(texture);
        }
    }
    if (!requested_) {
        // Visível ou a até meia tela de distância (pré-carrega o próximo trecho da rolagem).
        const float marginX = brls::Application::contentWidth * 0.5f;
        const float marginY = brls::Application::contentHeight * 0.5f;
        const bool nearScreen = x + width > -marginX && x < brls::Application::contentWidth + marginX &&
                                y + height > -marginY && y < brls::Application::contentHeight + marginY;
        if (nearScreen) {
            requested_ = true;
            Job job;
            job.url = url_;
            job.maxWidth = maxWidth_;
            job.maxHeight = maxHeight_;
            job.alive = alive_;
            job.done = [this](std::shared_ptr<Decoded> decoded) {
                readyDecoded_ = decoded;  // a textura é criada no próximo draw, com orçamento

            };
            ImageQueue::instance().push(std::move(job));
        }
    }
}

void RemoteImage::draw(NVGcontext* vg, float x, float y, float width, float height, brls::Style style,
                       brls::FrameContext* ctx) {
    prepare(vg, x, y, width, height);
    brls::Image::draw(vg, x, y, width, height, style, ctx);
}

void CancelPendingImages() { ImageQueue::instance().clear(); }

}  // namespace hub
