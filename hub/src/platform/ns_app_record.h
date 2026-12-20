#pragma once
#include <switch.h>

#ifdef __cplusplus
extern "C" {
#endif

// Registra o título instalado na lista do menu inicial (ns:am IApplicationManagerInterface).
Result milNsPushApplicationRecord(u64 applicationId, const NcmContentMetaKey* metaKey, u8 storageId);
Result milNsDeleteApplicationRecord(u64 applicationId);
Result milNsInvalidateApplicationControlCache(u64 applicationId);

#ifdef __cplusplus
}
#endif
