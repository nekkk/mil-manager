#include "app/diag.hpp"

#if !defined(MIL_FORWARDER_NO_BRLS)
#include <borealis.hpp>
#endif

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <exception>
#include <mutex>
#include <sys/stat.h>
#include <thread>

namespace hub::diag {
namespace {

constexpr const char* kDir = "sdmc:/switch/mil_hub";
constexpr const char* kLogPath = "sdmc:/switch/mil_hub/hub.log";
constexpr const char* kCrashPath = "sdmc:/switch/mil_hub/crash.log";
constexpr const char* kBorealisLogPath = "sdmc:/switch/mil_hub/borealis.log";

std::mutex g_mutex;
std::FILE* g_log = nullptr;
std::deque<std::string> g_recent;  // últimas etapas, repetidas no crash.log
const auto g_start = std::chrono::steady_clock::now();

std::string Stamp() {
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - g_start).count();
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "[%7.3f] ", static_cast<double>(ms) / 1000.0);
    return buffer;
}

[[noreturn]] void OnTerminate() {
    std::string reason = "término sem exceção ativa (std::terminate)";
    if (std::exception_ptr current = std::current_exception()) {
        try {
            std::rethrow_exception(current);
        } catch (const std::exception& error) {
            reason = std::string("exceção não tratada: ") + error.what();
        } catch (...) {
            reason = "exceção não tratada de tipo desconhecido";
        }
    }
    if (std::FILE* crash = std::fopen(kCrashPath, "w")) {
        std::fprintf(crash, "MIL Hub encerrou: %s\n\nÚltimas etapas:\n", reason.c_str());
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            for (const auto& line : g_recent) {
                std::fprintf(crash, "%s\n", line.c_str());
            }
        }
        std::fclose(crash);
    }
    Step("ENCERRADO: " + reason);
    std::abort();
}

}  // namespace

void Start() {
    mkdir("sdmc:/switch", 0777);
    mkdir(kDir, 0777);
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        // Guarda o log da execução anterior (útil quando o app fechou com erro e
        // foi reaberto antes de alguém copiar o hub.log).
        std::remove("sdmc:/switch/mil_hub/hub.prev.log");
        std::rename(kLogPath, "sdmc:/switch/mil_hub/hub.prev.log");
        g_log = std::fopen(kLogPath, "w");
    }
    std::remove("sdmc:/switch/mil_hub/crash.prev.log");
    std::rename(kCrashPath, "sdmc:/switch/mil_hub/crash.prev.log");
    std::set_terminate(OnTerminate);
#if !defined(MIL_FORWARDER_NO_BRLS)
    // Mensagens do borealis (incluindo erros fatais da interface) em arquivo próprio.
    if (std::FILE* borealisLog = std::fopen(kBorealisLogPath, "w")) {
        brls::Logger::setLogOutput(borealisLog);
    }
#endif
    Step("início");
}

void Step(const std::string& message) {
    const std::string line = Stamp() + message;
    std::lock_guard<std::mutex> lock(g_mutex);
    g_recent.push_back(line);
    if (g_recent.size() > 60) {
        g_recent.pop_front();
    }
    if (g_log) {
        std::fprintf(g_log, "%s\n", line.c_str());
        std::fflush(g_log);
    }
}

}  // namespace hub::diag
