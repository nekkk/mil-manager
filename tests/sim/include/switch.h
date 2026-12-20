// Shim mínimo da libnx para compilar o MIL Manager no PC (simulador e testes).
// Não emula o console: só o necessário para a interface rodar, com entradas
// roteirizadas e capturas de tela. Ver tests/sim/README.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

typedef std::uint8_t u8;
typedef std::uint16_t u16;
typedef std::uint32_t u32;
typedef std::uint64_t u64;
typedef std::int8_t s8;
typedef std::int16_t s16;
typedef std::int32_t s32;
typedef std::int64_t s64;
typedef u32 Result;

#define R_SUCCEEDED(res) ((res) == 0)
#define R_FAILED(res) ((res) != 0)
#define R_VALUE(res) (res)
#define MAKERESULT(module, description) ((((module) & 0x1FF)) | ((description) & 0x1FFF) << 9)

#define ACC_USER_LIST_SIZE 8
#define RGBA8(r, g, b, a) ((((r) & 0xff) | (((g) & 0xff) << 8) | (((b) & 0xff) << 16) | (((a) & 0xff) << 24)))
#define RGBA8_MAXALPHA(r, g, b) RGBA8(r, g, b, 0xff)
#define FS_MAX_PATH 0x301

// ---- Vídeo ----------------------------------------------------------------
typedef enum { PIXEL_FORMAT_RGBA_8888 = 1, PIXEL_FORMAT_BGRA_8888 = 5 } PixelFormat;
struct NWindow;
typedef struct Framebuffer {
    bool has_init;
    u32 width;
    u32 height;
    u32 stride;
    void* buf;
} Framebuffer;
NWindow* nwindowGetDefault(void);
Result framebufferCreate(Framebuffer* fb, NWindow* win, u32 width, u32 height, u32 format, u32 num_fbs);
Result framebufferMakeLinear(Framebuffer* fb);
void framebufferClose(Framebuffer* fb);
void* framebufferBegin(Framebuffer* fb, u32* out_stride);
void framebufferEnd(Framebuffer* fb);

// ---- Entrada --------------------------------------------------------------
enum {
    HidNpadButton_A = 1ULL << 0,
    HidNpadButton_B = 1ULL << 1,
    HidNpadButton_X = 1ULL << 2,
    HidNpadButton_Y = 1ULL << 3,
    HidNpadButton_StickL = 1ULL << 4,
    HidNpadButton_StickR = 1ULL << 5,
    HidNpadButton_L = 1ULL << 6,
    HidNpadButton_R = 1ULL << 7,
    HidNpadButton_ZL = 1ULL << 8,
    HidNpadButton_ZR = 1ULL << 9,
    HidNpadButton_Plus = 1ULL << 10,
    HidNpadButton_Minus = 1ULL << 11,
    HidNpadButton_Left = 1ULL << 12,
    HidNpadButton_Up = 1ULL << 13,
    HidNpadButton_Right = 1ULL << 14,
    HidNpadButton_Down = 1ULL << 15,
};
enum { HidNpadStyleSet_NpadStandard = 0x1F };
typedef struct PadState {
    u64 buttons_cur;
    u64 buttons_old;
} PadState;
void padConfigureInput(u32 max_players, u32 style_set);
void padInitializeDefault(PadState* pad);
void padUpdate(PadState* pad);
u64 padGetButtonsDown(const PadState* pad);
u64 padGetButtons(const PadState* pad);
u64 padGetButtonsUp(const PadState* pad);

typedef struct HidTouchState {
    u64 delta_time;
    u32 attributes;
    u32 finger_id;
    u32 x;
    u32 y;
    u32 diameter_x;
    u32 diameter_y;
    u32 rotation_angle;
    u32 reserved;
} HidTouchState;
typedef struct HidTouchScreenState {
    u64 sampling_number;
    s32 count;
    u32 reserved;
    HidTouchState touches[16];
} HidTouchScreenState;
void hidInitializeTouchScreen(void);
size_t hidGetTouchScreenStates(HidTouchScreenState* states, size_t count);

// ---- Applet / ambiente ------------------------------------------------------
typedef enum {
    AppletType_None = -2,
    AppletType_Default = -1,
    AppletType_Application = 0,
    AppletType_SystemApplet = 1,
    AppletType_LibraryApplet = 2,
    AppletType_OverlayApplet = 3,
    AppletType_SystemApplication = 4,
} AppletType;
bool appletMainLoop(void);
AppletType appletGetAppletType(void);
Result appletSetHomeButtonAllowed(bool allowed);
Result appletLockExit(void);
Result appletUnlockExit(void);
void svcSleepThread(s64 nano);
const char* envGetLoaderInfo(void);
u64 envGetLoaderInfoSize(void);

// ---- Contas ------------------------------------------------------------------
typedef struct AccountUid {
    u64 uid[2];
} AccountUid;
typedef enum { AccountServiceType_NotInitialized = 0, AccountServiceType_Application = 1, AccountServiceType_System = 2 } AccountServiceType;
static inline bool accountUidIsValid(const AccountUid* uid) { return uid->uid[0] != 0 || uid->uid[1] != 0; }
AccountUid* envGetUserIdStorage(void);
Result accountInitialize(AccountServiceType type);
void accountExit(void);
Result accountGetPreselectedUser(AccountUid* uid);
Result accountGetLastOpenedUser(AccountUid* uid);
Result accountTrySelectUserWithoutInteraction(AccountUid* uid, bool is_network_service_account_required);
Result accountListAllUsers(AccountUid* uids, s32 max_uids, s32* actual_total);

// ---- NS / NACP ---------------------------------------------------------------
typedef struct NacpLanguageEntry {
    char name[0x200];
    char author[0x100];
} NacpLanguageEntry;
typedef struct NacpStruct {
    NacpLanguageEntry lang[16];
    char display_version[0x10];
    s64 user_account_save_data_size;
    s64 user_account_save_data_journal_size;
    s64 device_save_data_size;
    s64 device_save_data_journal_size;
    s64 user_account_save_data_size_max;
    s64 user_account_save_data_journal_size_max;
    s64 device_save_data_size_max;
    s64 device_save_data_journal_size_max;
    u64 save_data_owner_id;
} NacpStruct;
typedef struct NsApplicationControlData {
    NacpStruct nacp;
    u8 icon[0x20000];
} NsApplicationControlData;
typedef struct NsApplicationRecord {
    u64 application_id;
    u8 type;
    u8 unk_x09;
    u8 unk_x0A[6];
    u8 unk_x10;
    u8 unk_x11[7];
} NsApplicationRecord;
typedef struct NsApplicationContentMetaStatus {
    u8 meta_type;
    u8 storageID;
    u8 unk_x02;
    u8 padding;
    u32 version;
    u64 application_id;
} NsApplicationContentMetaStatus;
typedef enum { NsApplicationControlSource_CacheOnly = 0, NsApplicationControlSource_Storage = 1 } NsApplicationControlSource;
Result nsInitialize(void);
void nsExit(void);
Result nsListApplicationRecord(NsApplicationRecord* records, s32 count, s32 entry_offset, s32* out_entrycount);
Result nsGetApplicationControlData(NsApplicationControlSource source, u64 application_id, NsApplicationControlData* buffer, size_t size, u64* actual_size);
Result nsListApplicationContentMetaStatus(u64 application_id, s32 index, NsApplicationContentMetaStatus* list, s32 count, s32* out_entrycount);
Result nsDeleteApplicationCompletely(u64 application_id);
Result nacpGetLanguageEntry(NacpStruct* nacp, NacpLanguageEntry** langentry);

// Auxiliares apenas do simulador para testar instalação/remoção de títulos (forwarder).
void milSimRegisterInstalledApplication(u64 application_id, const char* name, const char* author, const char* display_version);
void milSimClearInstalledApplications(void);

// ---- Sistema de arquivos -----------------------------------------------------
typedef struct FsFileSystem { int handle; } FsFileSystem;
typedef struct FsFile { int handle; } FsFile;
typedef struct FsDir { int handle; } FsDir;
typedef struct FsSaveDataInfoReader { int handle; } FsSaveDataInfoReader;
typedef enum { FsDirEntryType_Dir = 0, FsDirEntryType_File = 1 } FsDirEntryType;
typedef struct FsDirectoryEntry {
    char name[FS_MAX_PATH];
    u8 pad[3];
    s8 type;
    u8 pad2[3];
    s64 file_size;
} FsDirectoryEntry;
enum { FsOpenMode_Read = 1, FsOpenMode_Write = 2, FsOpenMode_Append = 4 };
enum { FsDirOpenMode_ReadDirs = 1, FsDirOpenMode_ReadFiles = 2, FsDirOpenMode_NoFileSize = 0x80000000 };
enum { FsWriteOption_None = 0, FsWriteOption_Flush = 1 };
typedef enum { FsSaveDataSpaceId_System = 0, FsSaveDataSpaceId_User = 1 } FsSaveDataSpaceId;
typedef enum {
    FsSaveDataType_System = 0,
    FsSaveDataType_Account = 1,
    FsSaveDataType_Bcat = 2,
    FsSaveDataType_Device = 3,
    FsSaveDataType_Temporary = 4,
    FsSaveDataType_Cache = 5,
} FsSaveDataType;
typedef enum { FsSaveDataMetaType_None = 0, FsSaveDataMetaType_Thumbnail = 1 } FsSaveDataMetaType;
typedef enum { FsBisPartitionId_User = 30 } FsBisPartitionId;
typedef struct FsSaveDataInfo {
    u64 save_data_id;
    u8 save_data_space_id;
    u8 save_data_type;
    u8 pad[6];
    AccountUid uid;
    u64 system_save_data_id;
    u64 application_id;
    u64 size;
    u16 save_data_index;
    u8 save_data_rank;
} FsSaveDataInfo;
typedef struct FsSaveDataAttribute {
    u64 application_id;
    AccountUid uid;
    u64 system_save_data_id;
    u8 save_data_type;
    u8 save_data_rank;
    u16 save_data_index;
} FsSaveDataAttribute;
typedef struct FsSaveDataCreationInfo {
    s64 save_data_size;
    s64 journal_size;
    u64 available_size;
    u64 owner_id;
    u32 flags;
    u8 save_data_space_id;
    u8 unk;
} FsSaveDataCreationInfo;
typedef struct FsSaveDataMetaInfo {
    u32 size;
    u8 type;
} FsSaveDataMetaInfo;

Result fsOpenBisFileSystem(FsFileSystem* out, FsBisPartitionId partition, const char* string);
Result fsCreateSaveDataFileSystem(const FsSaveDataAttribute* attr, const FsSaveDataCreationInfo* creation, const FsSaveDataMetaInfo* meta);
Result fsOpenSaveDataInfoReader(FsSaveDataInfoReader* out, FsSaveDataSpaceId space);
Result fsSaveDataInfoReaderRead(FsSaveDataInfoReader* s, FsSaveDataInfo* buf, size_t max_entries, s64* total_entries);
void fsSaveDataInfoReaderClose(FsSaveDataInfoReader* s);
Result fsOpen_SaveData(FsFileSystem* out, u64 application_id, AccountUid uid);
Result fsOpen_DeviceSaveData(FsFileSystem* out, u64 application_id);
Result fsFsOpenFile(FsFileSystem* fs, const char* path, u32 mode, FsFile* out);
Result fsFsCreateFile(FsFileSystem* fs, const char* path, s64 size, u32 option);
Result fsFsDeleteFile(FsFileSystem* fs, const char* path);
Result fsFsCreateDirectory(FsFileSystem* fs, const char* path);
Result fsFsDeleteDirectoryRecursively(FsFileSystem* fs, const char* path);
Result fsFsOpenDirectory(FsFileSystem* fs, const char* path, u32 mode, FsDir* out);
Result fsFsGetEntryType(FsFileSystem* fs, const char* path, FsDirEntryType* out);
Result fsFsCommit(FsFileSystem* fs);
void fsFsClose(FsFileSystem* fs);
Result fsFileRead(FsFile* f, s64 off, void* buf, u64 read_size, u32 option, u64* bytes_read);
Result fsFileWrite(FsFile* f, s64 off, const void* buf, u64 write_size, u32 option);
Result fsFileSetSize(FsFile* f, s64 sz);
Result fsFileGetSize(FsFile* f, s64* out);
Result fsFileFlush(FsFile* f);
void fsFileClose(FsFile* f);
Result fsDirRead(FsDir* d, s64* total_entries, size_t max_entries, FsDirectoryEntry* buf);
void fsDirClose(FsDir* d);

// fsdev: no simulador, montar "nome" cria/usa a pasta "nome:" no diretório atual.
int fsdevMountDevice(const char* name, FsFileSystem fs);
int fsdevUnmountDevice(const char* name);
Result fsdevCommitDevice(const char* name);
Result fsdevMountSaveData(const char* name, u64 application_id, AccountUid uid);
Result fsdevMountDeviceSaveData(const char* name, u64 application_id);

// ---- Cripto (AES-128-CTR, usado nos downloads do MEGA) --------------------
typedef struct Aes128CtrContext {
    unsigned char key[16];
    unsigned char counter[16];
    unsigned char stream_block[16];
    size_t offset;
} Aes128CtrContext;
void aes128CtrContextCreate(Aes128CtrContext* out, const void* key, const void* ctr);
void aes128CtrCrypt(Aes128CtrContext* ctx, void* dst, const void* src, size_t size);

// ---- Console de texto ---------------------------------------------------------
void consoleClear(void);

// ---- Teclado -----------------------------------------------------------------
typedef struct SwkbdConfig { int unused; } SwkbdConfig;
Result swkbdCreate(SwkbdConfig* c, s32 max_dictwords);
void swkbdConfigMakePresetDefault(SwkbdConfig* c);
void swkbdConfigSetGuideText(SwkbdConfig* c, const char* str);
void swkbdConfigSetHeaderText(SwkbdConfig* c, const char* str);
void swkbdConfigSetInitialText(SwkbdConfig* c, const char* str);
void swkbdConfigSetStringLenMax(SwkbdConfig* c, u32 len);
Result swkbdShow(SwkbdConfig* c, char* out_string, size_t out_string_size);
void swkbdClose(SwkbdConfig* c);

// ---- Rede / romfs ------------------------------------------------------------
typedef enum { NifmServiceType_User = 0, NifmServiceType_System = 1, NifmServiceType_Admin = 2 } NifmServiceType;
Result nifmInitialize(NifmServiceType type);
void nifmExit(void);
Result socketInitializeDefault(void);
void socketExit(void);
Result romfsInit(void);
Result romfsExit(void);
