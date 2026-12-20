// Implementação do shim da libnx para o simulador de PC.
//
// Roteiro de entrada (arquivo em MIL_SIM_SCRIPT), um comando por linha:
//   wait N          espera N quadros
//   press BOTAO     aperta por um quadro (A B X Y L R PLUS MINUS UP DOWN LEFT RIGHT)
//   touch X Y       toca na tela (coordenadas 1280x720) por um quadro e solta
//   type TEXTO      próximo teclado do sistema devolve TEXTO
//   shot NOME       grava a próxima tela em $MIL_SIM_OUT/NOME.png
//   quit            encerra o laço principal
// Linhas vazias e iniciadas por # são ignoradas. Sem roteiro, o app roda
// MIL_SIM_FRAMES quadros (padrão 120) e grava "final.png".
#include <switch.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <mbedtls/aes.h>

#ifndef MIL_SHIM_NO_SCREENSHOTS
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"
#endif

namespace {

struct Command {
    std::string verb;
    std::string arg;
    int x = 0;
    int y = 0;
};

struct SimState {
    bool loaded = false;
    std::deque<Command> script;
    int waitFrames = 0;
    u64 pendingButtons = 0;
    bool touchPending = false;
    bool touchActive = false;
    int touchX = 0;
    int touchY = 0;
    std::vector<std::string> pendingShots;
    std::string keyboardText;
    bool quit = false;
    long frame = 0;
    long maxFrames = 0;
    std::string outDir = "sim-out";
    std::vector<u32> pixels;
};

SimState g_sim;

u64 ButtonFromName(const std::string& name) {
    static const std::pair<const char*, u64> kButtons[] = {
        {"A", HidNpadButton_A},       {"B", HidNpadButton_B},         {"X", HidNpadButton_X},
        {"Y", HidNpadButton_Y},       {"L", HidNpadButton_L},         {"R", HidNpadButton_R},
        {"ZL", HidNpadButton_ZL},     {"ZR", HidNpadButton_ZR},       {"PLUS", HidNpadButton_Plus},
        {"MINUS", HidNpadButton_Minus}, {"UP", HidNpadButton_Up},     {"DOWN", HidNpadButton_Down},
        {"LEFT", HidNpadButton_Left}, {"RIGHT", HidNpadButton_Right},
    };
    for (const auto& [label, value] : kButtons) {
        if (name == label) {
            return value;
        }
    }
    std::fprintf(stderr, "[sim] botão desconhecido: %s\n", name.c_str());
    return 0;
}

void LoadScript() {
    if (g_sim.loaded) {
        return;
    }
    g_sim.loaded = true;
    if (const char* out = std::getenv("MIL_SIM_OUT")) {
        g_sim.outDir = out;
    }
    std::filesystem::create_directories(g_sim.outDir);
    const char* path = std::getenv("MIL_SIM_SCRIPT");
    if (!path) {
        const char* frames = std::getenv("MIL_SIM_FRAMES");
        g_sim.maxFrames = frames ? std::atol(frames) : 120;
        return;
    }
    std::ifstream input(path);
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty() || line[0] == '#') {
            continue;
        }
        std::istringstream parts(line);
        Command cmd;
        parts >> cmd.verb;
        if (cmd.verb == "touch") {
            parts >> cmd.x >> cmd.y;
        } else {
            std::getline(parts >> std::ws, cmd.arg);
        }
        g_sim.script.push_back(cmd);
    }
    g_sim.script.push_back({"quit", "", 0, 0});
}

// Consome comandos até um que ocupe quadros (wait/press/touch/quit).
void AdvanceScript() {
    if (g_sim.waitFrames > 0) {
        --g_sim.waitFrames;
        return;
    }
    while (!g_sim.script.empty()) {
        Command cmd = g_sim.script.front();
        g_sim.script.pop_front();
        if (cmd.verb == "shot") {
            // A captura ocupa este quadro: mostra o estado depois dos comandos anteriores.
            g_sim.pendingShots.push_back(cmd.arg);
            return;
        } else if (cmd.verb == "type") {
            g_sim.keyboardText = cmd.arg;
        } else if (cmd.verb == "wait") {
            g_sim.waitFrames = std::max(0, std::atoi(cmd.arg.c_str()) - 1);
            return;
        } else if (cmd.verb == "press") {
            // Aperta neste quadro e solta no próximo, para dois "press" seguidos
            // contarem como dois toques.
            g_sim.pendingButtons |= ButtonFromName(cmd.arg);
            g_sim.waitFrames = 1;
            return;
        } else if (cmd.verb == "touch") {
            g_sim.touchPending = true;
            g_sim.touchX = cmd.x;
            g_sim.touchY = cmd.y;
            return;
        } else if (cmd.verb == "quit") {
            // Ainda desenha este quadro (para capturas pendentes) e sai no próximo.
            g_sim.quit = true;
            return;
        } else {
            std::fprintf(stderr, "[sim] comando desconhecido: %s\n", cmd.verb.c_str());
        }
    }
}

void SaveShot(const std::string& name, const Framebuffer* fb) {
    const std::string path = g_sim.outDir + "/" + name + ".png";
#ifndef MIL_SHIM_NO_SCREENSHOTS
    stbi_write_png(path.c_str(), static_cast<int>(fb->width), static_cast<int>(fb->height), 4, fb->buf,
                   static_cast<int>(fb->stride));
#endif
    std::printf("[sim] quadro %ld -> %s\n", g_sim.frame, path.c_str());
}

std::filesystem::path DevicePath(const char* name) { return std::filesystem::path(std::string(name) + ":"); }

}  // namespace

// ---- Vídeo ----------------------------------------------------------------
NWindow* nwindowGetDefault(void) { return nullptr; }
Result framebufferCreate(Framebuffer* fb, NWindow*, u32 width, u32 height, u32, u32) {
    g_sim.pixels.assign(static_cast<std::size_t>(width) * height, 0);
    fb->has_init = true;
    fb->width = width;
    fb->height = height;
    fb->stride = width * 4;
    fb->buf = g_sim.pixels.data();
    return 0;
}
Result framebufferMakeLinear(Framebuffer*) { return 0; }
void framebufferClose(Framebuffer* fb) { fb->has_init = false; }
void* framebufferBegin(Framebuffer* fb, u32* out_stride) {
    if (out_stride) {
        *out_stride = fb->stride;
    }
    return fb->buf;
}
void framebufferEnd(Framebuffer* fb) {
    for (const auto& name : g_sim.pendingShots) {
        SaveShot(name, fb);
    }
    g_sim.pendingShots.clear();
    if (!std::getenv("MIL_SIM_SCRIPT") && g_sim.maxFrames > 0 && g_sim.frame == g_sim.maxFrames - 1) {
        SaveShot("final", fb);
    }
}

// ---- Entrada --------------------------------------------------------------
void padConfigureInput(u32, u32) {}
void padInitializeDefault(PadState* pad) { *pad = {}; }
void padUpdate(PadState* pad) {
    pad->buttons_old = pad->buttons_cur;
    pad->buttons_cur = g_sim.pendingButtons;
    g_sim.pendingButtons = 0;
}
u64 padGetButtonsDown(const PadState* pad) { return pad->buttons_cur & ~pad->buttons_old; }
u64 padGetButtons(const PadState* pad) { return pad->buttons_cur; }
u64 padGetButtonsUp(const PadState* pad) { return ~pad->buttons_cur & pad->buttons_old; }
void hidInitializeTouchScreen(void) {}
size_t hidGetTouchScreenStates(HidTouchScreenState* states, size_t count) {
    if (count == 0) {
        return 0;
    }
    *states = {};
    if (g_sim.touchActive) {
        states->count = 1;
        states->touches[0].x = static_cast<u32>(g_sim.touchX);
        states->touches[0].y = static_cast<u32>(g_sim.touchY);
    }
    return 1;
}

// ---- Applet ---------------------------------------------------------------
bool appletMainLoop(void) {
    LoadScript();
    ++g_sim.frame;
    // Toque dura um quadro: ativo neste, solto no próximo (gera o "clique").
    g_sim.touchActive = false;
    if (g_sim.touchPending) {
        g_sim.touchActive = true;
        g_sim.touchPending = false;
    }
    if (std::getenv("MIL_SIM_SCRIPT")) {
        if (g_sim.quit) {
            return false;
        }
        AdvanceScript();
        return true;
    }
    return g_sim.frame <= g_sim.maxFrames;
}
AppletType appletGetAppletType(void) { return AppletType_Application; }
Result appletSetHomeButtonAllowed(bool) { return 0; }
Result appletLockExit(void) { return 0; }
Result appletUnlockExit(void) { return 0; }
void svcSleepThread(s64 nano) {
    // Encurta esperas longas para o simulador não ficar lento.
    std::this_thread::sleep_for(std::chrono::nanoseconds(std::min<s64>(nano, 5'000'000)));
}
const char* envGetLoaderInfo(void) {
    static const char kInfo[] = "nx-hbloader (mil-sim)";
    return kInfo;
}
u64 envGetLoaderInfoSize(void) { return sizeof("nx-hbloader (mil-sim)") - 1; }

// ---- Contas ---------------------------------------------------------------
namespace {
AccountUid g_simUser = {{0x0123456789ABCDEFULL, 0x0FEDCBA987654321ULL}};
}
AccountUid* envGetUserIdStorage(void) { return &g_simUser; }
Result accountInitialize(AccountServiceType) { return 0; }
void accountExit(void) {}
Result accountGetPreselectedUser(AccountUid* uid) {
    *uid = g_simUser;
    return 0;
}
Result accountGetLastOpenedUser(AccountUid* uid) {
    *uid = g_simUser;
    return 0;
}
Result accountTrySelectUserWithoutInteraction(AccountUid* uid, bool) {
    *uid = g_simUser;
    return 0;
}
Result accountListAllUsers(AccountUid* uids, s32 max_uids, s32* actual_total) {
    if (max_uids > 0) {
        uids[0] = g_simUser;
    }
    *actual_total = max_uids > 0 ? 1 : 0;
    return 0;
}

// ---- NS -------------------------------------------------------------------
namespace {
struct SimInstalledApp {
    std::string name;
    std::string author;
    std::string displayVersion;
};
std::mutex g_simAppsMutex;
std::unordered_map<u64, SimInstalledApp> g_simApps;
}  // namespace

void milSimRegisterInstalledApplication(u64 application_id, const char* name, const char* author, const char* display_version) {
    std::lock_guard<std::mutex> lock(g_simAppsMutex);
    SimInstalledApp app;
    app.name = name ? name : "";
    app.author = author ? author : "";
    app.displayVersion = display_version ? display_version : "";
    g_simApps[application_id] = std::move(app);
}

void milSimClearInstalledApplications(void) {
    std::lock_guard<std::mutex> lock(g_simAppsMutex);
    g_simApps.clear();
}

Result nsInitialize(void) { return 0; }
void nsExit(void) {}
Result nsListApplicationRecord(NsApplicationRecord* records, s32 count, s32 entry_offset, s32* out_entrycount) {
    std::lock_guard<std::mutex> lock(g_simAppsMutex);
    s32 written = 0;
    s32 idx = 0;
    for (const auto& [appId, _] : g_simApps) {
        if (idx++ < entry_offset) {
            continue;
        }
        if (records && written < count) {
            records[written] = {};
            records[written].application_id = appId;
            records[written].type = 3;
            ++written;
        }
    }
    if (out_entrycount) {
        *out_entrycount = written;
    }
    return 0;
}
Result nsGetApplicationControlData(NsApplicationControlSource, u64 application_id, NsApplicationControlData* buffer, size_t size, u64* actual_size) {
    std::lock_guard<std::mutex> lock(g_simAppsMutex);
    auto it = g_simApps.find(application_id);
    if (it == g_simApps.end() || !buffer || size < sizeof(NacpStruct)) {
        if (actual_size) {
            *actual_size = 0;
        }
        return 1;
    }
    std::memset(buffer, 0, sizeof(NacpStruct));
    std::snprintf(buffer->nacp.lang[0].name, sizeof(buffer->nacp.lang[0].name), "%s", it->second.name.c_str());
    std::snprintf(buffer->nacp.lang[0].author, sizeof(buffer->nacp.lang[0].author), "%s", it->second.author.c_str());
    std::snprintf(buffer->nacp.display_version, sizeof(buffer->nacp.display_version), "%s", it->second.displayVersion.c_str());
    if (actual_size) {
        *actual_size = sizeof(NacpStruct);
    }
    return 0;
}
Result nsListApplicationContentMetaStatus(u64, s32, NsApplicationContentMetaStatus*, s32, s32* out_entrycount) {
    *out_entrycount = 0;
    return 1;
}
Result nsDeleteApplicationCompletely(u64 application_id) {
    std::lock_guard<std::mutex> lock(g_simAppsMutex);
    auto it = g_simApps.find(application_id);
    if (it == g_simApps.end()) {
        return 0x410;
    }
    g_simApps.erase(it);
    return 0;
}
Result nacpGetLanguageEntry(NacpStruct* nacp, NacpLanguageEntry** langentry) {
    *langentry = &nacp->lang[0];
    return 0;
}

// ---- Sistema de arquivos ----------------------------------------------------
// Acesso direto ao NAND/saves não é simulado: essas chamadas falham e o app
// segue pelos caminhos de erro (que também precisam ficar testados).
constexpr Result kSimUnsupported = 0x7D402;
Result fsOpenBisFileSystem(FsFileSystem*, FsBisPartitionId, const char*) { return kSimUnsupported; }
Result fsCreateSaveDataFileSystem(const FsSaveDataAttribute*, const FsSaveDataCreationInfo*, const FsSaveDataMetaInfo*) {
    return kSimUnsupported;
}
Result fsOpenSaveDataInfoReader(FsSaveDataInfoReader*, FsSaveDataSpaceId) { return 0; }
Result fsSaveDataInfoReaderRead(FsSaveDataInfoReader*, FsSaveDataInfo*, size_t, s64* total_entries) {
    *total_entries = 0;
    return 0;
}
void fsSaveDataInfoReaderClose(FsSaveDataInfoReader*) {}
Result fsOpen_SaveData(FsFileSystem*, u64, AccountUid) { return kSimUnsupported; }
Result fsOpen_DeviceSaveData(FsFileSystem*, u64) { return kSimUnsupported; }
Result fsFsOpenFile(FsFileSystem*, const char*, u32, FsFile*) { return kSimUnsupported; }
Result fsFsCreateFile(FsFileSystem*, const char*, s64, u32) { return kSimUnsupported; }
Result fsFsDeleteFile(FsFileSystem*, const char*) { return kSimUnsupported; }
Result fsFsCreateDirectory(FsFileSystem*, const char*) { return kSimUnsupported; }
Result fsFsDeleteDirectoryRecursively(FsFileSystem*, const char*) { return kSimUnsupported; }
Result fsFsOpenDirectory(FsFileSystem*, const char*, u32, FsDir*) { return kSimUnsupported; }
Result fsFsGetEntryType(FsFileSystem*, const char*, FsDirEntryType*) { return kSimUnsupported; }
Result fsFsCommit(FsFileSystem*) { return 0; }
void fsFsClose(FsFileSystem*) {}
Result fsFileRead(FsFile*, s64, void*, u64, u32, u64* bytes_read) {
    *bytes_read = 0;
    return kSimUnsupported;
}
Result fsFileWrite(FsFile*, s64, const void*, u64, u32) { return kSimUnsupported; }
Result fsFileSetSize(FsFile*, s64) { return kSimUnsupported; }
Result fsFileGetSize(FsFile*, s64* out) {
    *out = 0;
    return kSimUnsupported;
}
Result fsFileFlush(FsFile*) { return 0; }
void fsFileClose(FsFile*) {}
Result fsDirRead(FsDir*, s64* total_entries, size_t, FsDirectoryEntry*) {
    *total_entries = 0;
    return kSimUnsupported;
}
void fsDirClose(FsDir*) {}

int fsdevMountDevice(const char* name, FsFileSystem) {
    std::filesystem::create_directories(DevicePath(name));
    return 0;
}
int fsdevUnmountDevice(const char*) { return 0; }
Result fsdevCommitDevice(const char*) { return 0; }
Result fsdevMountSaveData(const char* name, u64, AccountUid) {
    std::filesystem::create_directories(DevicePath(name));
    return 0;
}
Result fsdevMountDeviceSaveData(const char* name, u64) {
    std::filesystem::create_directories(DevicePath(name));
    return 0;
}

// ---- Teclado --------------------------------------------------------------
Result swkbdCreate(SwkbdConfig*, s32) { return 0; }
void swkbdConfigMakePresetDefault(SwkbdConfig*) {}
void swkbdConfigSetGuideText(SwkbdConfig*, const char*) {}
void swkbdConfigSetHeaderText(SwkbdConfig*, const char*) {}
void swkbdConfigSetInitialText(SwkbdConfig*, const char*) {}
void swkbdConfigSetStringLenMax(SwkbdConfig*, u32) {}
Result swkbdShow(SwkbdConfig*, char* out_string, size_t out_string_size) {
    std::snprintf(out_string, out_string_size, "%s", g_sim.keyboardText.c_str());
    g_sim.keyboardText.clear();
    return 0;
}
void swkbdClose(SwkbdConfig*) {}

// ---- Rede / romfs ---------------------------------------------------------
Result nifmInitialize(NifmServiceType) { return 0; }
void nifmExit(void) {}
Result socketInitializeDefault(void) { return 0; }
void socketExit(void) {}
Result romfsInit(void) { return 0; }
Result romfsExit(void) { return 0; }

// ---- Cripto ---------------------------------------------------------------
void aes128CtrContextCreate(Aes128CtrContext* out, const void* key, const void* ctr) {
    std::memcpy(out->key, key, 16);
    std::memcpy(out->counter, ctr, 16);
    std::memset(out->stream_block, 0, 16);
    out->offset = 0;
}
void aes128CtrCrypt(Aes128CtrContext* ctx, void* dst, const void* src, size_t size) {
    mbedtls_aes_context aes;
    mbedtls_aes_init(&aes);
    mbedtls_aes_setkey_enc(&aes, ctx->key, 128);
    mbedtls_aes_crypt_ctr(&aes, size, &ctx->offset, ctx->counter, ctx->stream_block,
                          static_cast<const unsigned char*>(src), static_cast<unsigned char*>(dst));
    mbedtls_aes_free(&aes);
}

void consoleClear(void) {}
