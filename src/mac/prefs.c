/*
 * Created by DINKIssTyle on 2026.
 * Copyright (C) 2026 DINKI'ssTyle. All rights reserved.
 */

#include "mac/prefs.h"

#include <Files.h>
#include <Folders.h>
#include <Script.h>

#include <stdint.h>
#include <string.h>

#define PREFS_MAGIC   0x444B4C4Du  /* 'DKLM' */
#define PREFS_VERSION 4u

typedef struct {
    uint32_t     magic;
    uint32_t     version;
    llm_config_t cfg;
} prefs_blob_t;

static OSErr get_prefs_fsspec(FSSpec *spec) {
    short vRefNum = 0;
    long dirID = 0;
    OSErr err = FindFolder(kOnSystemDisk, kPreferencesFolderType, kCreateFolder,
                           &vRefNum, &dirID);
    if (err != noErr) {
        return err;
    }
    return FSMakeFSSpec(vRefNum, dirID, "\pDKST OldMac LLM Prefs", spec);
}

bool prefs_load(llm_config_t *cfg) {
    if (!cfg) return false;
    llm_config_init_defaults(cfg);

    FSSpec spec;
    OSErr err = get_prefs_fsspec(&spec);
    if (err != noErr) {
        return false;
    }

    short refNum = 0;
    err = FSpOpenDF(&spec, fsRdPerm, &refNum);
    if (err != noErr) {
        return false;
    }

    prefs_blob_t blob;
    long count = (long)sizeof(blob);
    err = FSRead(refNum, &count, &blob);
    FSClose(refNum);

    if (err != noErr || count != (long)sizeof(blob) ||
        blob.magic != PREFS_MAGIC || blob.version != PREFS_VERSION) {
        return false;
    }

    *cfg = blob.cfg;
    /* Ensure NUL-termination safety */
    cfg->host_port[LLM_MAX_HOST_LEN - 1] = '\0';
    cfg->api_key[LLM_MAX_APIKEY_LEN - 1] = '\0';
    cfg->model[LLM_MAX_MODEL_ID_LEN - 1] = '\0';
    cfg->system_prompt[LLM_MAX_SYS_PROMPT_LEN - 1] = '\0';
    cfg->temperature[LLM_MAX_TEMP_LEN - 1] = '\0';
    cfg->font_name[sizeof(cfg->font_name) - 1] = '\0';
    if (cfg->font_size < 9 || cfg->font_size > 24) cfg->font_size = 12;
    return true;
}

bool prefs_save(const llm_config_t *cfg) {
    if (!cfg) return false;

    FSSpec spec;
    OSErr err = get_prefs_fsspec(&spec);
    if (err == fnfErr) {
        err = FSpCreate(&spec, 'DKLM', 'PREF', smSystemScript);
    }
    if (err != noErr) {
        return false;
    }

    short refNum = 0;
    err = FSpOpenDF(&spec, fsWrPerm, &refNum);
    if (err != noErr) {
        return false;
    }

    prefs_blob_t blob;
    memset(&blob, 0, sizeof(blob));
    blob.magic = PREFS_MAGIC;
    blob.version = PREFS_VERSION;
    blob.cfg = *cfg;

    SetEOF(refNum, 0);
    long count = (long)sizeof(blob);
    err = FSWrite(refNum, &count, &blob);
    FSClose(refNum);
    return (err == noErr && count == (long)sizeof(blob));
}
