#include "app/forwarder_backend.hpp"

#include <switch.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "app/diag.hpp"
#include "mil/platform.hpp"
#include "platform/ns_app_record.h"

namespace hub::forwarder {
namespace {

constexpr std::uint32_t kPfs0Magic = 0x30534650;  // "PFS0"
constexpr std::size_t kStreamChunkBytes = 256 * 1024;
constexpr std::size_t kPackagedContentMetaHeaderSize = 0x20;
constexpr std::size_t kPackagedContentInfoSize = 0x38;
constexpr std::size_t kPackagedContentInfoOffset = 0x20;

struct Pfs0RawHeader {
    std::uint32_t magic;
    std::uint32_t fileCount;
    std::uint32_t stringTableSize;
    std::uint32_t reserved;
};
static_assert(sizeof(Pfs0RawHeader) == 0x10, "Pfs0RawHeader deve ter 16 bytes");

struct Pfs0RawFileEntry {
    std::uint64_t dataOffset;
    std::uint64_t dataSize;
    std::uint32_t stringOffset;
    std::uint32_t reserved;
};
static_assert(sizeof(Pfs0RawFileEntry) == 0x18, "Pfs0RawFileEntry deve ter 24 bytes");

struct PackagedCnmtHeader {
    std::uint64_t titleId;
    std::uint32_t version;
    std::uint8_t metaType;
    std::uint8_t platform;
    std::uint16_t extendedHeaderSize;
    std::uint16_t contentCount;
    std::uint16_t contentMetaCount;
    std::uint8_t attributes;
    std::uint8_t storageId;
    std::uint8_t installType;
    std::uint8_t committed;
    std::uint32_t requiredSystemVersion;
    std::uint32_t reserved;
};
static_assert(sizeof(PackagedCnmtHeader) == kPackagedContentMetaHeaderSize, "PackagedCnmtHeader deve ter 32 bytes");

struct NspEntry {
    std::string name;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
};

std::string LowerAscii(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

bool EndsWithIgnoreCase(const std::string& value, const std::string& suffix) {
    if (suffix.size() > value.size()) {
        return false;
    }
    return LowerAscii(value.substr(value.size() - suffix.size())) == LowerAscii(suffix);
}

std::string FormatResultHex(Result rc) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "0x%08X (%u-%04u)", static_cast<unsigned>(rc),
                  2000U + static_cast<unsigned>(R_MODULE(rc)), static_cast<unsigned>(R_DESCRIPTION(rc)));
    return buf;
}

bool ParseHexContentId(const std::string& name, NcmContentId& out) {
    if (name.size() < 32) {
        return false;
    }
    out = {};
    for (std::size_t i = 0; i < 16; ++i) {
        const char hi = name[i * 2];
        const char lo = name[i * 2 + 1];
        const auto hexVal = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
            return -1;
        };
        const int h = hexVal(hi);
        const int l = hexVal(lo);
        if (h < 0 || l < 0) {
            return false;
        }
        out.c[i] = static_cast<u8>((h << 4) | l);
    }
    return true;
}

std::string ContentIdToHex(const NcmContentId& id) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(32);
    for (int i = 0; i < 16; ++i) {
        out.push_back(kHex[id.c[i] >> 4]);
        out.push_back(kHex[id.c[i] & 0x0F]);
    }
    return out;
}

bool SameContentId(const NcmContentId& a, const NcmContentId& b) {
    return std::memcmp(a.c, b.c, sizeof(a.c)) == 0;
}

bool IsEmulatorLoader() {
    if (mil::IsEmulatorEnvironment()) {
        return true;
    }
    const char* raw = envGetLoaderInfo();
    if (!raw) {
        return false;
    }
    const u64 rawLen = envGetLoaderInfoSize();
    const std::string info = LowerAscii(rawLen > 0 ? std::string(raw, static_cast<std::size_t>(rawLen)) : std::string(raw));
    for (const char* marker : {"ryujinx", "eden", "yuzu", "suyu", "torzu", "sudachi"}) {
        if (info.find(marker) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool ParsePfs0Entries(std::FILE* file, std::uint64_t fileSize, std::vector<NspEntry>& entries, std::string& error) {
    entries.clear();
    Pfs0RawHeader header{};
    if (std::fseek(file, 0, SEEK_SET) != 0 || std::fread(&header, sizeof(header), 1, file) != 1) {
        error = "Não foi possível ler o cabeçalho do NSP.";
        return false;
    }
    if (header.magic != kPfs0Magic || header.fileCount == 0 || header.fileCount > 64 || header.stringTableSize == 0 ||
        header.stringTableSize > 64 * 1024) {
        error = "Arquivo NSP inválido (cabeçalho PFS0 inesperado).";
        return false;
    }

    std::vector<Pfs0RawFileEntry> rawEntries(header.fileCount);
    if (std::fread(rawEntries.data(), sizeof(Pfs0RawFileEntry), header.fileCount, file) != header.fileCount) {
        error = "Tabela de entradas do NSP truncada.";
        return false;
    }

    std::vector<char> stringTable(header.stringTableSize + 1, '\0');
    if (std::fread(stringTable.data(), 1, header.stringTableSize, file) != header.stringTableSize) {
        error = "Tabela de nomes do NSP truncada.";
        return false;
    }

    const std::uint64_t dataBase =
        sizeof(Pfs0RawHeader) + static_cast<std::uint64_t>(header.fileCount) * sizeof(Pfs0RawFileEntry) + header.stringTableSize;
    if (dataBase > fileSize) {
        error = "Cabeçalho do NSP excede o tamanho do arquivo.";
        return false;
    }

    entries.reserve(header.fileCount);
    for (std::uint32_t i = 0; i < header.fileCount; ++i) {
        if (rawEntries[i].stringOffset >= header.stringTableSize) {
            error = "Nome de entrada inválido no NSP.";
            return false;
        }
        const std::uint64_t absOffset = dataBase + rawEntries[i].dataOffset;
        if (absOffset > fileSize || rawEntries[i].dataSize > fileSize - absOffset) {
            error = "Entrada do NSP aponta para fora do arquivo.";
            return false;
        }
        NspEntry entry;
        entry.name = &stringTable[rawEntries[i].stringOffset];
        entry.offset = absOffset;
        entry.size = rawEntries[i].dataSize;
        entries.push_back(std::move(entry));
    }
    return true;
}

const NspEntry* FindNcaEntry(const std::vector<NspEntry>& entries, const std::string& contentIdHex) {
    const std::string needle = LowerAscii(contentIdHex);
    for (const auto& entry : entries) {
        if (entry.name.size() >= 32 && EndsWithIgnoreCase(entry.name, ".nca") &&
            LowerAscii(entry.name.substr(0, 32)) == needle) {
            return &entry;
        }
    }
    return nullptr;
}

bool StreamNcaToStorage(std::FILE* file, const NspEntry& entry, NcmContentStorage& storage, const NcmContentId& contentId,
                        std::uint64_t& progressDone, std::uint64_t progressTotal, const Progress& progress,
                        std::string& error) {
    NcmPlaceHolderId placeholderId{};
    std::memcpy(&placeholderId, &contentId, sizeof(placeholderId));

    ncmContentStorageDeletePlaceHolder(&storage, &placeholderId);
    Result rc = ncmContentStorageCreatePlaceHolder(&storage, &contentId, &placeholderId, static_cast<s64>(entry.size));
    if (R_FAILED(rc)) {
        error = "Falha ao reservar espaço no NCM (" + FormatResultHex(rc) + ").";
        return false;
    }

    struct PlaceholderCleanup {
        NcmContentStorage* cs;
        const NcmPlaceHolderId* id;
        ~PlaceholderCleanup() { ncmContentStorageDeletePlaceHolder(cs, id); }
    } cleanup{&storage, &placeholderId};

    if (std::fseek(file, static_cast<long>(entry.offset), SEEK_SET) != 0) {
        error = "Falha ao posicionar leitura do NCA " + entry.name + ".";
        return false;
    }

    std::vector<std::uint8_t> buffer(kStreamChunkBytes);
    std::uint64_t written = 0;
    while (written < entry.size) {
        const std::size_t toRead = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), entry.size - written));
        const std::size_t got = std::fread(buffer.data(), 1, toRead, file);
        if (got != toRead) {
            error = "Leitura incompleta do NCA " + entry.name + ".";
            return false;
        }
        rc = ncmContentStorageWritePlaceHolder(&storage, &placeholderId, written, buffer.data(), got);
        if (R_FAILED(rc)) {
            error = "Falha ao gravar NCA no armazenamento (" + FormatResultHex(rc) + ").";
            return false;
        }
        written += got;
        progressDone += got;
        if (progress) {
            progress(std::min(progressDone, progressTotal), progressTotal);
        }
    }

    bool alreadyExists = false;
    if (R_SUCCEEDED(ncmContentStorageHas(&storage, &alreadyExists, &contentId)) && alreadyExists) {
        ncmContentStorageDelete(&storage, &contentId);
    }

    rc = ncmContentStorageRegister(&storage, &contentId, &placeholderId);
    if (R_FAILED(rc)) {
        error = "Falha ao registrar NCA " + entry.name + " (" + FormatResultHex(rc) + ").";
        return false;
    }
    return true;
}

bool ReadCnmtFromRegisteredNca(NcmContentStorage& storage, const NcmContentId& cnmtId,
                               std::vector<std::uint8_t>& cnmtBytes, std::string& error) {
    cnmtBytes.clear();
    std::vector<char> ncaPath(FS_MAX_PATH, '\0');
    Result rc = ncmContentStorageGetPath(&storage, ncaPath.data(), ncaPath.size(), &cnmtId);
    if (R_FAILED(rc)) {
        error = "Não foi possível localizar o NCA de metadados (" + FormatResultHex(rc) + ").";
        return false;
    }

    FsFileSystem metaFs{};
    rc = fsOpenFileSystemWithId(&metaFs, 0, FsFileSystemType_ContentMeta, ncaPath.data(), FsContentAttributes_All);
    if (R_FAILED(rc)) {
        error = "Não foi possível abrir os metadados do NSP (" + FormatResultHex(rc) +
                "). Verifique se os sigpatches / sys-patch estão ativos no Atmosphère.";
        return false;
    }
    struct FsGuard {
        FsFileSystem* fs;
        ~FsGuard() { fsFsClose(fs); }
    } fsGuard{&metaFs};

    FsDir dir{};
    rc = fsFsOpenDirectory(&metaFs, "/", FsDirOpenMode_ReadFiles, &dir);
    if (R_FAILED(rc)) {
        error = "Não foi possível listar o conteúdo do CNMT (" + FormatResultHex(rc) + ").";
        return false;
    }
    auto dirEntry = std::make_unique<FsDirectoryEntry>();
    s64 entriesRead = 0;
    rc = fsDirRead(&dir, &entriesRead, 1, dirEntry.get());
    fsDirClose(&dir);
    if (R_FAILED(rc) || entriesRead <= 0) {
        error = "Arquivo .cnmt não encontrado dentro do NCA de metadados.";
        return false;
    }

    const std::string cnmtPath = std::string("/") + dirEntry->name;
    FsFile cnmtFile{};
    rc = fsFsOpenFile(&metaFs, cnmtPath.c_str(), FsOpenMode_Read, &cnmtFile);
    if (R_FAILED(rc)) {
        error = "Não foi possível abrir " + cnmtPath + " (" + FormatResultHex(rc) + ").";
        return false;
    }
    struct FileGuard {
        FsFile* f;
        ~FileGuard() { fsFileClose(f); }
    } fileGuard{&cnmtFile};

    s64 cnmtSize = 0;
    rc = fsFileGetSize(&cnmtFile, &cnmtSize);
    if (R_FAILED(rc) || cnmtSize < static_cast<s64>(kPackagedContentMetaHeaderSize) || cnmtSize > 1024 * 1024) {
        error = "Tamanho inválido do arquivo .cnmt.";
        return false;
    }

    cnmtBytes.resize(static_cast<std::size_t>(cnmtSize));
    u64 bytesRead = 0;
    rc = fsFileRead(&cnmtFile, 0, cnmtBytes.data(), cnmtBytes.size(), FsReadOption_None, &bytesRead);
    if (R_FAILED(rc) || bytesRead != cnmtBytes.size()) {
        cnmtBytes.clear();
        error = "Falha ao ler os dados do .cnmt (" + FormatResultHex(rc) + ").";
        return false;
    }
    return true;
}

bool ParseCnmtAndBuildRecord(const std::vector<std::uint8_t>& cnmtBytes, const NcmContentId& cnmtNcaId,
                             std::uint64_t cnmtNcaSize, NcmContentMetaKey& outKey,
                             std::vector<NcmContentInfo>& outContentInfos, std::vector<std::uint8_t>& outMetaRecord,
                             std::string& error) {
    if (cnmtBytes.size() < sizeof(PackagedCnmtHeader)) {
        error = "Cabeçalho CNMT truncado.";
        return false;
    }
    PackagedCnmtHeader pkgHeader{};
    std::memcpy(&pkgHeader, cnmtBytes.data(), sizeof(pkgHeader));

    const std::size_t extOffset = sizeof(PackagedCnmtHeader);
    const std::size_t infosOffset = extOffset + pkgHeader.extendedHeaderSize;
    const std::size_t infosEnd = infosOffset + static_cast<std::size_t>(pkgHeader.contentCount) * kPackagedContentInfoSize;
    if (infosEnd > cnmtBytes.size()) {
        error = "Tabela de conteúdos do CNMT truncada.";
        return false;
    }

    outContentInfos.clear();
    outContentInfos.reserve(pkgHeader.contentCount);
    for (std::uint16_t i = 0; i < pkgHeader.contentCount; ++i) {
        NcmContentInfo info{};
        std::memcpy(&info, cnmtBytes.data() + infosOffset + i * kPackagedContentInfoSize + kPackagedContentInfoOffset,
                    sizeof(info));
        if (info.content_type != NcmContentType_DeltaFragment) {
            outContentInfos.push_back(info);
        }
    }

    outKey = {};
    outKey.id = pkgHeader.titleId;
    outKey.version = pkgHeader.version;
    outKey.type = pkgHeader.metaType;
    outKey.install_type = NcmContentInstallType_Full;

    NcmContentMetaHeader dbHeader{};
    dbHeader.extended_header_size = pkgHeader.extendedHeaderSize;
    dbHeader.content_count = static_cast<u16>(outContentInfos.size() + 1);
    dbHeader.content_meta_count = pkgHeader.contentMetaCount;
    dbHeader.attributes = pkgHeader.attributes;
    dbHeader.storage_id = 0;

    NcmContentInfo cnmtInfo{};
    cnmtInfo.content_id = cnmtNcaId;
    ncmU64ToContentInfoSize(cnmtNcaSize & 0xFFFFFFFFFFFFULL, &cnmtInfo);
    cnmtInfo.content_type = NcmContentType_Meta;
    cnmtInfo.id_offset = 0;

    outMetaRecord.clear();
    outMetaRecord.resize(sizeof(NcmContentMetaHeader) + pkgHeader.extendedHeaderSize +
                         (outContentInfos.size() + 1) * sizeof(NcmContentInfo));
    std::uint8_t* dst = outMetaRecord.data();
    std::memcpy(dst, &dbHeader, sizeof(dbHeader));
    dst += sizeof(dbHeader);

    if (pkgHeader.extendedHeaderSize > 0) {
        std::memcpy(dst, cnmtBytes.data() + extOffset, pkgHeader.extendedHeaderSize);
        // Zera required_system_version (offset 8 do extended header de Application/Patch)
        // para não bloquear a abertura em firmwares mais antigos.
        if (pkgHeader.extendedHeaderSize >= 12 &&
            (pkgHeader.metaType == NcmContentMetaType_Application || pkgHeader.metaType == NcmContentMetaType_Patch)) {
            const std::uint32_t zeroVersion = 0;
            std::memcpy(dst + 8, &zeroVersion, sizeof(zeroVersion));
        }
        dst += pkgHeader.extendedHeaderSize;
    }

    std::memcpy(dst, &cnmtInfo, sizeof(cnmtInfo));
    dst += sizeof(cnmtInfo);
    for (const auto& info : outContentInfos) {
        std::memcpy(dst, &info, sizeof(info));
        dst += sizeof(info);
    }
    return true;
}

class NcmForwarderBackend final : public Backend {
public:
    const char* name() const override { return "ncm"; }

    bool available(std::string& reason) override {
        if (IsEmulatorLoader()) {
            reason = "Atalho na tela inicial não é suportado em emuladores; abra o mil_hub.nro direto pela lista do emulador.";
            return false;
        }
        const Result rc = ncmInitialize();
        if (R_FAILED(rc)) {
            reason = "Serviço NCM indisponível neste ambiente (" + FormatResultHex(rc) + ").";
            return false;
        }
        ncmExit();
        return true;
    }

    BackendResult install(const std::string& nspPath, const Progress& progress) override {
        std::string reason;
        if (!available(reason)) {
            return {false, reason};
        }

        diag::Step("forwarder[ncm]: abrindo " + nspPath);
        std::FILE* file = std::fopen(nspPath.c_str(), "rb");
        if (!file) {
            return {false, "Não foi possível abrir o NSP temporário no cartão SD."};
        }
        struct CFileGuard {
            std::FILE* f;
            ~CFileGuard() { std::fclose(f); }
        } fileGuard{file};

        if (std::fseek(file, 0, SEEK_END) != 0) {
            return {false, "Não foi possível determinar o tamanho do NSP."};
        }
        const long endPos = std::ftell(file);
        if (endPos <= 0) {
            return {false, "Arquivo NSP temporário está vazio."};
        }
        const std::uint64_t fileSize = static_cast<std::uint64_t>(endPos);

        std::vector<NspEntry> entries;
        std::string error;
        if (!ParsePfs0Entries(file, fileSize, entries, error)) {
            return {false, error};
        }

        const NspEntry* cnmtEntry = nullptr;
        std::uint64_t totalNcaBytes = 0;
        for (const auto& entry : entries) {
            if (EndsWithIgnoreCase(entry.name, ".nca")) {
                totalNcaBytes += entry.size;
            }
            if (EndsWithIgnoreCase(entry.name, ".cnmt.nca")) {
                cnmtEntry = &entry;
            }
        }
        if (!cnmtEntry) {
            return {false, "NSP do atalho não contém arquivo .cnmt.nca."};
        }

        NcmContentId cnmtNcaId{};
        if (!ParseHexContentId(cnmtEntry->name, cnmtNcaId)) {
            return {false, "Identificador do CNMT NCA inválido."};
        }

        Result rc = ncmInitialize();
        if (R_FAILED(rc)) {
            return {false, "Falha ao iniciar o serviço NCM (" + FormatResultHex(rc) + ")."};
        }
        struct NcmInitGuard {
            ~NcmInitGuard() { ncmExit(); }
        } ncmGuard;

        // Prefere o cartão SD (onde já fica o mil_hub.nro); cai para a memória interna se necessário.
        NcmStorageId targetStorage = NcmStorageId_SdCard;
        NcmContentStorage storage{};
        NcmContentMetaDatabase metaDb{};
        if (R_FAILED(ncmOpenContentStorage(&storage, targetStorage)) ||
            R_FAILED(ncmOpenContentMetaDatabase(&metaDb, targetStorage))) {
            ncmContentStorageClose(&storage);
            storage = {};
            targetStorage = NcmStorageId_BuiltInUser;
            rc = ncmOpenContentStorage(&storage, targetStorage);
            if (R_FAILED(rc)) {
                return {false, "Não foi possível abrir o armazenamento do console (" + FormatResultHex(rc) + ")."};
            }
            rc = ncmOpenContentMetaDatabase(&metaDb, targetStorage);
            if (R_FAILED(rc)) {
                ncmContentStorageClose(&storage);
                return {false, "Não foi possível abrir o banco de metadados NCM (" + FormatResultHex(rc) + ")."};
            }
        }
        struct StorageGuard {
            NcmContentStorage* cs;
            NcmContentMetaDatabase* db;
            ~StorageGuard() {
                ncmContentMetaDatabaseClose(db);
                ncmContentStorageClose(cs);
            }
        } storageGuard{&storage, &metaDb};

        diag::Step(std::string("forwarder[ncm]: instalando em ") +
                   (targetStorage == NcmStorageId_SdCard ? "SdCard" : "BuiltInUser"));

        std::vector<NcmContentId> registeredIds;
        bool committed = false;
        struct RollbackGuard {
            NcmContentStorage* cs;
            std::vector<NcmContentId>* ids;
            bool* ok;
            ~RollbackGuard() {
                if (!*ok) {
                    for (const auto& id : *ids) {
                        ncmContentStorageDelete(cs, &id);
                    }
                }
            }
        } rollback{&storage, &registeredIds, &committed};

        std::uint64_t progressDone = 0;
        if (progress && totalNcaBytes > 0) {
            progress(0, totalNcaBytes);
        }

        diag::Step("forwarder[ncm]: gravando CNMT NCA " + cnmtEntry->name);
        if (!StreamNcaToStorage(file, *cnmtEntry, storage, cnmtNcaId, progressDone, totalNcaBytes, progress, error)) {
            return {false, error};
        }
        registeredIds.push_back(cnmtNcaId);

        diag::Step("forwarder[ncm]: lendo metadados CNMT");
        std::vector<std::uint8_t> cnmtBytes;
        if (!ReadCnmtFromRegisteredNca(storage, cnmtNcaId, cnmtBytes, error)) {
            return {false, error};
        }

        NcmContentMetaKey metaKey{};
        std::vector<NcmContentInfo> contentInfos;
        std::vector<std::uint8_t> metaRecord;
        if (!ParseCnmtAndBuildRecord(cnmtBytes, cnmtNcaId, cnmtEntry->size, metaKey, contentInfos, metaRecord, error)) {
            return {false, error};
        }

        // Guarda lista de NCAs antigos caso seja uma atualização do mesmo Title ID, para limpeza após o commit.
        std::vector<NcmContentInfo> previousInfos(16);
        s32 previousCount = 0;
        u64 existingMetaSize = 0;
        if (R_SUCCEEDED(ncmContentMetaDatabaseGetSize(&metaDb, &existingMetaSize, &metaKey)) && existingMetaSize > 0) {
            if (R_FAILED(ncmContentMetaDatabaseListContentInfo(
                    &metaDb, &previousCount, previousInfos.data(), static_cast<s32>(previousInfos.size()), &metaKey, 0))) {
                previousCount = 0;
            }
        }
        previousInfos.resize(previousCount > 0 ? static_cast<std::size_t>(previousCount) : 0);

        for (const auto& info : contentInfos) {
            const std::string idHex = ContentIdToHex(info.content_id);
            const NspEntry* ncaEntry = FindNcaEntry(entries, idHex);
            if (!ncaEntry) {
                return {false, "NCA referenciado pelo CNMT não está no pacote: " + idHex};
            }
            diag::Step("forwarder[ncm]: gravando NCA " + ncaEntry->name);
            if (!StreamNcaToStorage(file, *ncaEntry, storage, info.content_id, progressDone, totalNcaBytes, progress, error)) {
                return {false, error};
            }
            registeredIds.push_back(info.content_id);
        }

        diag::Step("forwarder[ncm]: gravando banco de metadados NCM");
        rc = ncmContentMetaDatabaseSet(&metaDb, &metaKey, metaRecord.data(), metaRecord.size());
        if (R_FAILED(rc)) {
            return {false, "Falha ao atualizar metadados no NCM (" + FormatResultHex(rc) + ")."};
        }
        rc = ncmContentMetaDatabaseCommit(&metaDb);
        if (R_FAILED(rc)) {
            return {false, "Falha ao confirmar banco de metadados NCM (" + FormatResultHex(rc) + ")."};
        }

        diag::Step("forwarder[ncm]: registrando aplicativo no menu do console");
        milNsDeleteApplicationRecord(metaKey.id);
        rc = milNsPushApplicationRecord(metaKey.id, &metaKey, static_cast<u8>(targetStorage));
        if (R_FAILED(rc)) {
            return {false, "Falha ao registrar o atalho no menu do console (" + FormatResultHex(rc) + ")."};
        }
        milNsInvalidateApplicationControlCache(metaKey.id);

        committed = true;

        // Remove NCAs obsoletos de uma versão anterior do atalho, se houver.
        for (const auto& oldInfo : previousInfos) {
            const bool stillUsed = std::any_of(registeredIds.begin(), registeredIds.end(),
                                               [&](const NcmContentId& id) { return SameContentId(id, oldInfo.content_id); });
            if (!stillUsed) {
                ncmContentStorageDelete(&storage, &oldInfo.content_id);
            }
        }

        if (progress && totalNcaBytes > 0) {
            progress(totalNcaBytes, totalNcaBytes);
        }
        diag::Step("forwarder[ncm]: instalação concluída");
        return {true, "Atalho instalado na tela inicial."};
    }
};

}  // namespace

Backend* GetBackend() {
    static NcmForwarderBackend backend;
    return &backend;
}

}  // namespace hub::forwarder
