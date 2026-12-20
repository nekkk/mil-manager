#include "platform/ns_app_record.h"

#include <string.h>

typedef struct {
    NcmContentMetaKey key;
    u8 storage_id;
    u8 padding[7];
} MilContentStorageRecord;

Result milNsPushApplicationRecord(u64 applicationId, const NcmContentMetaKey* metaKey, u8 storageId) {
    if (!metaKey) {
        return MAKERESULT(Module_Libnx, LibnxError_BadInput);
    }
    Result rc = nsInitialize();
    if (R_FAILED(rc)) {
        return rc;
    }
    Service appMan;
    rc = nsGetApplicationManagerInterface(&appMan);
    if (R_SUCCEEDED(rc)) {
        MilContentStorageRecord record;
        memset(&record, 0, sizeof(record));
        record.key = *metaKey;
        record.storage_id = storageId;

        struct {
            u8 last_modified_event;
            u8 padding[7];
            u64 application_id;
        } in;
        memset(&in, 0, sizeof(in));
        in.last_modified_event = 3;  // ApplicationRecordType_Installed
        in.application_id = applicationId;

        rc = serviceDispatchIn(&appMan, 16, in,
            .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
            .buffers = { { &record, sizeof(record) } },
        );
        serviceClose(&appMan);
    }
    nsExit();
    return rc;
}

Result milNsDeleteApplicationRecord(u64 applicationId) {
    Result rc = nsInitialize();
    if (R_FAILED(rc)) {
        return rc;
    }
    Service appMan;
    rc = nsGetApplicationManagerInterface(&appMan);
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatchIn(&appMan, 27, applicationId);
        serviceClose(&appMan);
    }
    nsExit();
    return rc;
}

Result milNsInvalidateApplicationControlCache(u64 applicationId) {
    Result rc = nsInitialize();
    if (R_FAILED(rc)) {
        return rc;
    }
    Service appMan;
    rc = nsGetApplicationManagerInterface(&appMan);
    if (R_SUCCEEDED(rc)) {
        rc = serviceDispatchIn(&appMan, 404, applicationId);
        serviceClose(&appMan);
    }
    nsExit();
    return rc;
}
