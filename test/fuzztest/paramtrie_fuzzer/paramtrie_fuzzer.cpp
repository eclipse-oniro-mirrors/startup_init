/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include "paramtrie_fuzzer.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

#include "param_trie.h"
#include "param_manager.h"
#include "param_common.h"
#include "param_security.h"
#include "param_utils.h"
#include "param_osadp.h"
#include "securec.h"

namespace OHOS {

static constexpr uint32_t LOCAL_AREA_SIZE = 8192;
static constexpr uint32_t FUNC_COUNT = 9;

static constexpr int READ_WRITE = 0;
static constexpr int READ_ONLY = 1;

static constexpr uint8_t GET_PARAM_MAX_LEN_SCN_COUNT = 5;
static constexpr uint8_t INIT_WORKSPACE_SCN_COUNT = 5;
static constexpr uint8_t CLOSE_WORKSPACE_SCN_COUNT = 4;
static constexpr uint8_t ADD_TRIE_NODE_SCN_COUNT = 5;
static constexpr uint8_t ADD_PARAM_SECURITY_SCN_COUNT = 4;
static constexpr uint8_t ADD_PARAM_NODE_SCN_COUNT = 6;
static constexpr uint8_t GET_PARAM_NODE_SCN_COUNT = 3;
static constexpr uint8_t ADD_PARAM_ENTRY_SCN_COUNT = 3;
static constexpr uint8_t ADD_SECURITY_LABEL_SCN_COUNT = 5;

static constexpr uint8_t FUNC_GET_PARAM_MAX_LEN = 0;
static constexpr uint8_t FUNC_INIT_WORKSPACE = 1;
static constexpr uint8_t FUNC_CLOSE_WORKSPACE = 2;
static constexpr uint8_t FUNC_ADD_TRIE_NODE = 3;
static constexpr uint8_t FUNC_ADD_PARAM_SECURITY_NODE = 4;
static constexpr uint8_t FUNC_ADD_PARAM_NODE = 5;
static constexpr uint8_t FUNC_GET_PARAM_NODE = 6;
static constexpr uint8_t FUNC_ADD_PARAM_ENTRY = 7;
static constexpr uint8_t FUNC_ADD_SECURITY_LABEL = 8;

enum InitWsScn : uint8_t {
    IWS_SCN_NULL = 0,
    IWS_SCN_ALREADY_INIT = 1,
    IWS_SCN_SMALL_SIZE = 2,
    IWS_SCN_READ_WRITE = 3,
    IWS_SCN_READ_ONLY = 4,
};

enum CloseWsScn : uint8_t {
    CWS_SCN_NULL = 0,
    CWS_SCN_NO_INIT = 1,
    CWS_SCN_NULL_AREA = 2,
    CWS_SCN_FULL = 3,
};

enum AddTrieScn : uint8_t {
    ATN_SCN_NULL = 0,
    ATN_SCN_NO_INIT = 1,
    ATN_SCN_DOT = 2,
    ATN_SCN_SINGLE = 3,
    ATN_SCN_MULTI = 4,
};

enum AddSecScn : uint8_t {
    APSN_SCN_NULL_AUDIT = 0,
    APSN_SCN_NO_INIT = 1,
    APSN_SCN_NO_MEMBER = 2,
    APSN_SCN_WITH_MEMBER = 3,
};

enum AddParamScn : uint8_t {
    APN_SCN_NULL = 0,
    APN_SCN_BIG_VAL = 1,
    APN_SCN_NO_INIT = 2,
    APN_SCN_SHORT = 3,
    APN_SCN_LONG = 4,
    APN_SCN_PERSIST = 5,
};

enum GetParamScn : uint8_t {
    GPN_SCN_INVALID_INDEX = 0,
    GPN_SCN_EXISTING = 1,
    GPN_SCN_ROOT = 2,
};

enum AddEntryScn : uint8_t {
    APE_SCN_FUZZ_NAME = 0,
    APE_SCN_EXIST = 1,
    APE_SCN_NULL_WS = 2,
};

enum AddLabelScn : uint8_t {
    ASL_SCN_NULL = 0,
    ASL_SCN_NULL_NAME = 1,
    ASL_SCN_NEW = 2,
    ASL_SCN_DUP = 3,
    ASL_SCN_NULL_WS = 4,
};

static constexpr uint16_t MODE_RW_OWNER_GROUP = 0660;
static constexpr uint16_t MODE_RWX_GROUP_READ = 0774;
static constexpr uint16_t MODE_RW_OWNER_READ = 0644;

static constexpr uid_t TEST_UID_SYSTEM = 1000;
static constexpr uid_t TEST_UID_SECONDARY = 2000;
static constexpr uint32_t SMALL_SPACE_SIZE = 1024;
static constexpr uint32_t LONG_VAL_BUF_SIZE = 200;
static constexpr uint32_t FUZZ_NAME_MAX_LEN = 32;
static constexpr uint32_t ALPHA_COUNT = 26;
static constexpr uint32_t INVALID_INDEX_OFFSET = 10;
static constexpr uint32_t INVALID_SPACE_SIZE = 1;
static constexpr uint32_t ROOT_KEY_LEN = 1;
static constexpr uint32_t NULL_TERM_LEN = 1;
static constexpr uint32_t INITIAL_NODE_COUNT = 1;
static constexpr uint32_t SINGLE_MEMBER_NUM = 1;
static constexpr uint32_t FIRST_MEMBER_INDEX = 0;
static constexpr uint8_t PARAM_TYPE_OUT_OF_RANGE = 3;
static constexpr size_t MIN_DATA_LEN = 2;
static constexpr size_t SELECTOR_BYTE_SIZE = 1;
static constexpr size_t DEFAULT_NAME_LEN = 8;

static bool g_envInited = false;

static WorkSpace *AllocBareWorkSpace(const char *name)
{
    size_t nameLen = strlen(name) + 1;
    WorkSpace *ws = (WorkSpace *)calloc(1, sizeof(WorkSpace) + nameLen);
    if (ws != nullptr) {
        if (memcpy_s(ws->fileName, nameLen, name, nameLen) != EOK) {
            free(ws);
            return nullptr;
        }
        ws->flags = 0;
        ws->area = nullptr;
    }
    return ws;
}

static void InitRootNode(ParamTrieHeader *area)
{
    uint32_t rootLen = PARAM_ALIGN(sizeof(ParamTrieNode) + ROOT_KEY_LEN + NULL_TERM_LEN);
    ParamTrieNode *root = (ParamTrieNode *)area->data;
    root->length = ROOT_KEY_LEN;
    root->key[0] = '#';
    root->key[ROOT_KEY_LEN] = '\0';
    area->firstNode = 0;
    area->currOffset = rootLen;
    area->trieNodeCount = INITIAL_NODE_COUNT;
}

static WorkSpace *CreateLocalWS(const char *name, uint32_t areaSize)
{
    WorkSpace *ws = AllocBareWorkSpace(name);
    if (ws == nullptr) {
        return nullptr;
    }
    ws->area = (ParamTrieHeader *)calloc(1, areaSize);
    if (ws->area == nullptr) {
        free(ws);
        return nullptr;
    }
    ws->area->dataSize = areaSize - sizeof(ParamTrieHeader);
    ws->area->currOffset = 0;
    InitRootNode(ws->area);
    PARAM_SET_FLAG(ws->flags, WORKSPACE_FLAGS_INIT);
    return ws;
}

static void FreeLocalWS(WorkSpace *ws)
{
    if (ws == nullptr) {
        return;
    }
    if (ws->area != nullptr) {
        free(ws->area);
        ws->area = nullptr;
    }
    free(ws);
}

static void EnsureWorkSpaceArea(WorkSpace *ws, uint32_t areaSize)
{
    if (ws == nullptr || ws->area != nullptr) {
        return;
    }
    ws->area = (ParamTrieHeader *)calloc(1, areaSize);
    if (ws->area == nullptr) {
        return;
    }
    ws->area->dataSize = areaSize - sizeof(ParamTrieHeader);
    ws->area->currOffset = 0;
    InitRootNode(ws->area);
    PARAM_SET_FLAG(ws->flags, WORKSPACE_FLAGS_INIT);
}

static void EnsureGlobalWorkSpaces()
{
    ParamWorkSpace *ps = GetParamWorkSpace();
    if (ps == nullptr) {
        return;
    }
    if (ps->workSpace == nullptr) {
        ps->maxSpaceCount = WORKSPACE_INDEX_BASE + 1;
        ps->workSpace = (WorkSpace **)calloc(ps->maxSpaceCount, sizeof(WorkSpace *));
    }
    if (ps->maxSpaceCount <= WORKSPACE_INDEX_BASE) {
        WorkSpace **newArr = (WorkSpace **)calloc(WORKSPACE_INDEX_BASE + 1, sizeof(WorkSpace *));
        if (newArr != nullptr) {
            for (uint32_t i = 0; i < ps->maxSpaceCount; i++) {
                newArr[i] = ps->workSpace[i];
            }
            free(ps->workSpace);
            ps->workSpace = newArr;
            ps->maxSpaceCount = WORKSPACE_INDEX_BASE + 1;
        }
    }
    if (ps->workSpace[WORKSPACE_INDEX_DAC] == nullptr) {
        ps->workSpace[WORKSPACE_INDEX_DAC] = AllocBareWorkSpace(WORKSPACE_NAME_DAC);
    }
    if (ps->workSpace[WORKSPACE_INDEX_DAC] != nullptr) {
        EnsureWorkSpaceArea(ps->workSpace[WORKSPACE_INDEX_DAC], LOCAL_AREA_SIZE);
        ps->workSpace[WORKSPACE_INDEX_DAC]->spaceIndex = WORKSPACE_INDEX_DAC;
    }
    if (ps->workSpace[WORKSPACE_INDEX_BASE] == nullptr) {
        ps->workSpace[WORKSPACE_INDEX_BASE] = AllocBareWorkSpace(WORKSPACE_NAME_NORMAL);
    }
    if (ps->workSpace[WORKSPACE_INDEX_BASE] != nullptr) {
        EnsureWorkSpaceArea(ps->workSpace[WORKSPACE_INDEX_BASE], LOCAL_AREA_SIZE);
        ps->workSpace[WORKSPACE_INDEX_BASE]->spaceIndex = WORKSPACE_INDEX_BASE;
    }
    PARAM_SET_FLAG(ps->flags, WORKSPACE_FLAGS_INIT);
}

static void InitEnv()
{
    if (g_envInited) {
        return;
    }
    g_envInited = true;
    if (mkdir(STARTUP_INIT_UT_PATH, S_IRWXU | S_IRWXG | S_IRWXO) != 0 && errno != EEXIST) {
        return;
    }
    char path[FILENAME_LEN_MAX] = {0};
    if (snprintf_s(path, sizeof(path), sizeof(path) - 1, "%s/dev", STARTUP_INIT_UT_PATH) < 0) {
        return;
    }
    if (mkdir(path, S_IRWXU | S_IRWXG | S_IRWXO) != 0 && errno != EEXIST) {
        return;
    }
    if (snprintf_s(path, sizeof(path), sizeof(path) - 1,
        "%s/dev/__parameters__", STARTUP_INIT_UT_PATH) < 0) {
        return;
    }
    if (mkdir(path, S_IRWXU | S_IRWXG | S_IRWXO) != 0 && errno != EEXIST) {
        return;
    }
    InitParamWorkSpace(READ_WRITE, nullptr);
    EnsureGlobalWorkSpaces();
}

static void FuzzGetParamMaxLen(const uint8_t *data, size_t size)
{
    uint8_t type = (size > 0) ? data[0] % GET_PARAM_MAX_LEN_SCN_COUNT : 0;
    (void)GetParamMaxLen(type);
    (void)GetParamMaxLen(PARAM_TYPE_STRING);
    (void)GetParamMaxLen(PARAM_TYPE_INT);
    (void)GetParamMaxLen(PARAM_TYPE_BOOL);
    (void)GetParamMaxLen(PARAM_TYPE_OUT_OF_RANGE);
}

static void IwsCaseAlreadyInit()
{
    WorkSpace *ws = GetWorkSpace(WORKSPACE_INDEX_DAC);
    if (ws != nullptr) {
        (void)InitWorkSpace(ws, READ_WRITE, ws->spaceSize);
    }
}

static void IwsCaseReadOnly()
{
    WorkSpace *ws = AllocBareWorkSpace("fuzz_iws_rw");
    if (ws == nullptr) {
        return;
    }
    int ret = InitWorkSpace(ws, READ_WRITE, PARAM_WORKSPACE_DEF);
    if (ret == 0) {
        CloseWorkSpace(ws);
        ws->flags = 0;
        (void)InitWorkSpace(ws, READ_ONLY, PARAM_WORKSPACE_DEF);
        CloseWorkSpace(ws);
    }
    FreeLocalWS(ws);
}

static void FuzzInitWorkSpace(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % INIT_WORKSPACE_SCN_COUNT : 0;
    switch (scenario) {
        case IWS_SCN_NULL:
            (void)InitWorkSpace(nullptr, READ_WRITE, SMALL_SPACE_SIZE);
            break;
        case IWS_SCN_ALREADY_INIT:
            IwsCaseAlreadyInit();
            break;
        case IWS_SCN_SMALL_SIZE: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_iws_small");
            if (ws != nullptr) {
                (void)InitWorkSpace(ws, READ_WRITE, INVALID_SPACE_SIZE);
                FreeLocalWS(ws);
            }
            break;
        }
        case IWS_SCN_READ_WRITE: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_iws_rw");
            if (ws != nullptr) {
                int ret = InitWorkSpace(ws, READ_WRITE, PARAM_WORKSPACE_DEF);
                if (ret == 0) {
                    CloseWorkSpace(ws);
                }
                FreeLocalWS(ws);
            }
            break;
        }
        case IWS_SCN_READ_ONLY:
            IwsCaseReadOnly();
            break;
        default:
            break;
    }
}

static void FuzzCloseWorkSpace(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % CLOSE_WORKSPACE_SCN_COUNT : 0;
    switch (scenario) {
        case CWS_SCN_NULL:
            CloseWorkSpace(nullptr);
            break;
        case CWS_SCN_NO_INIT: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_cws_noinit");
            if (ws != nullptr) {
                CloseWorkSpace(ws);
                FreeLocalWS(ws);
            }
            break;
        }
        case CWS_SCN_NULL_AREA: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_cws_nullarea");
            if (ws != nullptr) {
                PARAM_SET_FLAG(ws->flags, WORKSPACE_FLAGS_INIT);
                ws->area = nullptr;
                CloseWorkSpace(ws);
                FreeLocalWS(ws);
            }
            break;
        }
        case CWS_SCN_FULL: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_cws_full");
            if (ws != nullptr) {
                int ret = InitWorkSpace(ws, READ_WRITE, PARAM_WORKSPACE_DEF);
                if (ret == 0) {
                    CloseWorkSpace(ws);
                }
                FreeLocalWS(ws);
            }
            break;
        }
        default:
            break;
    }
}

static void AtnCaseNoInit()
{
    WorkSpace *ws = AllocBareWorkSpace("fuzz_atn_noinit");
    if (ws != nullptr) {
        const char *key = "a.b";
        (void)AddTrieNode(ws, key, strlen(key));
        FreeLocalWS(ws);
    }
}

static void AtnCaseSingle()
{
    WorkSpace *ws = CreateLocalWS("fuzz_atn_single", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    const char *k1 = "key1";
    const char *k2 = "key2";
    (void)AddTrieNode(ws, k1, strlen(k1));
    (void)AddTrieNode(ws, k2, strlen(k2));
    (void)AddTrieNode(ws, k1, strlen(k1));
    FreeLocalWS(ws);
}

static void AtnCaseMulti()
{
    WorkSpace *ws = CreateLocalWS("fuzz_atn_multi", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    const char *k1 = "a.b.c";
    const char *k2 = "a.b.d";
    const char *k3 = "x.y.z";
    (void)AddTrieNode(ws, k1, strlen(k1));
    (void)AddTrieNode(ws, k2, strlen(k2));
    (void)AddTrieNode(ws, k1, strlen(k1));
    (void)AddTrieNode(ws, k3, strlen(k3));
    FreeLocalWS(ws);
}

static void FuzzAddTrieNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % ADD_TRIE_NODE_SCN_COUNT : 0;
    switch (scenario) {
        case ATN_SCN_NULL:
            (void)AddTrieNode(nullptr, nullptr, 0);
            break;
        case ATN_SCN_NO_INIT:
            AtnCaseNoInit();
            break;
        case ATN_SCN_DOT: {
            WorkSpace *ws = CreateLocalWS("fuzz_atn_dot", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                const char *key = ".";
                (void)AddTrieNode(ws, key, strlen(key));
                FreeLocalWS(ws);
            }
            break;
        }
        case ATN_SCN_SINGLE:
            AtnCaseSingle();
            break;
        case ATN_SCN_MULTI:
            AtnCaseMulti();
            break;
        default:
            break;
    }
}

static void ApsnCaseNoInit()
{
    WorkSpace *ws = AllocBareWorkSpace("fuzz_apsn_noinit");
    if (ws == nullptr) {
        return;
    }
    ParamAuditData audit = {};
    audit.name = "test.sec";
    audit.dacData.uid = DAC_DEFAULT_USER;
    audit.dacData.gid = DAC_DEFAULT_GROUP;
    audit.dacData.mode = DAC_ALL_PERMISSION;
    audit.dacData.paramType = PARAM_TYPE_STRING;
    audit.memberNum = 0;
    (void)AddParamSecurityNode(ws, &audit);
    FreeLocalWS(ws);
}

static void ApsnCaseNoMember()
{
    WorkSpace *ws = CreateLocalWS("fuzz_apsn_nomember", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    ParamAuditData audit = {};
    audit.name = "test.sec";
    audit.dacData.uid = TEST_UID_SYSTEM;
    audit.dacData.gid = TEST_UID_SYSTEM;
    audit.dacData.mode = MODE_RW_OWNER_GROUP;
    audit.dacData.paramType = PARAM_TYPE_INT;
    audit.memberNum = 0;
    (void)AddParamSecurityNode(ws, &audit);
    FreeLocalWS(ws);
}

static void ApsnCaseWithMember()
{
    WorkSpace *ws = CreateLocalWS("fuzz_apsn_member", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    ParamAuditData audit = {};
    audit.name = "test.sec";
    audit.dacData.uid = DAC_DEFAULT_USER;
    audit.dacData.gid = DAC_DEFAULT_GROUP;
    audit.dacData.mode = MODE_RWX_GROUP_READ;
    audit.dacData.paramType = PARAM_TYPE_BOOL;
    audit.memberNum = SINGLE_MEMBER_NUM;
    audit.members[FIRST_MEMBER_INDEX] = TEST_UID_SYSTEM;
    (void)AddParamSecurityNode(ws, &audit);
    FreeLocalWS(ws);
}

static void FuzzAddParamSecurityNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % ADD_PARAM_SECURITY_SCN_COUNT : 0;
    switch (scenario) {
        case APSN_SCN_NULL_AUDIT: {
            WorkSpace *ws = CreateLocalWS("fuzz_apsn_valid", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddParamSecurityNode(ws, nullptr);
                FreeLocalWS(ws);
            }
            break;
        }
        case APSN_SCN_NO_INIT:
            ApsnCaseNoInit();
            break;
        case APSN_SCN_NO_MEMBER:
            ApsnCaseNoMember();
            break;
        case APSN_SCN_WITH_MEMBER:
            ApsnCaseWithMember();
            break;
        default:
            break;
    }
}

static void ApnCaseBigVal()
{
    WorkSpace *ws = CreateLocalWS("fuzz_apn_bigval", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    const char *key = "key";
    const char *val = "val";
    (void)AddParamNode(ws, PARAM_TYPE_STRING, key, strlen(key), val,
        PARAM_CONST_VALUE_LEN_MAX, LOAD_PARAM_NORMAL);
    FreeLocalWS(ws);
}

static void ApnCaseNoInit()
{
    WorkSpace *ws = CreateLocalWS("fuzz_apn_noinit", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    ws->flags = 0;
    const char *key = "key";
    const char *val = "val";
    (void)AddParamNode(ws, PARAM_TYPE_STRING, key, strlen(key), val,
        strlen(val), LOAD_PARAM_NORMAL);
    FreeLocalWS(ws);
}

static void ApnCaseLong()
{
    WorkSpace *ws = CreateLocalWS("fuzz_apn_long", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    char longVal[LONG_VAL_BUF_SIZE];
    if (memset_s(longVal, sizeof(longVal), 'B', sizeof(longVal) - 1) != EOK) {
        FreeLocalWS(ws);
        return;
    }
    longVal[sizeof(longVal) - 1] = '\0';
    const char *key = "const.test";
    (void)AddParamNode(ws, PARAM_TYPE_STRING, key, strlen(key), longVal,
        strlen(longVal), LOAD_PARAM_NORMAL);
    FreeLocalWS(ws);
}

static void ApnCasePersist()
{
    WorkSpace *ws = CreateLocalWS("fuzz_apn_persist", LOCAL_AREA_SIZE);
    if (ws == nullptr) {
        return;
    }
    const char *key = "persist.test";
    const char *val = "100";
    (void)AddParamNode(ws, PARAM_TYPE_INT, key, strlen(key), val,
        strlen(val), LOAD_PARAM_PERSIST);
    FreeLocalWS(ws);
}

static void FuzzAddParamNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % ADD_PARAM_NODE_SCN_COUNT : 0;
    switch (scenario) {
        case APN_SCN_NULL: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_null", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                const char *val = "val";
                (void)AddParamNode(ws, PARAM_TYPE_STRING, nullptr, 0, val,
                    strlen(val), LOAD_PARAM_NORMAL);
                const char *key = "key";
                (void)AddParamNode(ws, PARAM_TYPE_STRING, key, strlen(key),
                    nullptr, 0, LOAD_PARAM_NORMAL);
                FreeLocalWS(ws);
            }
            break;
        }
        case APN_SCN_BIG_VAL:
            ApnCaseBigVal();
            break;
        case APN_SCN_NO_INIT:
            ApnCaseNoInit();
            break;
        case APN_SCN_SHORT: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_short", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                const char *key = "test.key";
                const char *val = "value1";
                (void)AddParamNode(ws, PARAM_TYPE_STRING, key, strlen(key),
                    val, strlen(val), LOAD_PARAM_NORMAL);
                FreeLocalWS(ws);
            }
            break;
        }
        case APN_SCN_LONG:
            ApnCaseLong();
            break;
        case APN_SCN_PERSIST:
            ApnCasePersist();
            break;
        default:
            break;
    }
}

static void FuzzGetParamNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % GET_PARAM_NODE_SCN_COUNT : 0;
    switch (scenario) {
        case GPN_SCN_INVALID_INDEX:
            (void)GetParamNode(WORKSPACE_INDEX_BASE + INVALID_INDEX_OFFSET, "nonexistent");
            break;
        case GPN_SCN_EXISTING: {
            (void)AddParamEntry(WORKSPACE_INDEX_BASE, PARAM_TYPE_STRING,
                "fuzz.getparam", "fuzzval");
            (void)GetParamNode(WORKSPACE_INDEX_BASE, "fuzz.getparam");
            (void)GetParamNode(WORKSPACE_INDEX_BASE, "nonexistent.param");
            break;
        }
        case GPN_SCN_ROOT:
            (void)GetParamNode(WORKSPACE_INDEX_DAC, "#");
            break;
        default:
            break;
    }
}

static void ApeCaseExist()
{
    WorkSpace *ws = GetWorkSpace(WORKSPACE_INDEX_BASE);
    if (ws == nullptr) {
        return;
    }
    const char *entryName = "fuzz.entry.exist";
    (void)AddTrieNode(ws, entryName, strlen(entryName));
    ParamTrieNode *node = FindTrieNode(ws, entryName, strlen(entryName), nullptr);
    if (node != nullptr) {
        const char *firstVal = "firstval";
        uint32_t offset = AddParamNode(ws, PARAM_TYPE_STRING,
            entryName, strlen(entryName), firstVal, strlen(firstVal), LOAD_PARAM_NORMAL);
        if (offset > 0) {
            SaveIndex(&node->dataIndex, offset);
        }
    }
    (void)AddParamEntry(WORKSPACE_INDEX_BASE, PARAM_TYPE_STRING, entryName, "secondval");
}

static void ApeCaseNullWs()
{
    ParamWorkSpace *ps = GetParamWorkSpace();
    if (ps == nullptr || ps->workSpace == nullptr) {
        return;
    }
    WorkSpace *saved = ps->workSpace[WORKSPACE_INDEX_DAC];
    ps->workSpace[WORKSPACE_INDEX_DAC] = nullptr;
    (void)AddParamEntry(WORKSPACE_INDEX_BASE, PARAM_TYPE_STRING, "invalid", "val");
    ps->workSpace[WORKSPACE_INDEX_DAC] = saved;
}

static void FuzzAddParamEntry(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % ADD_PARAM_ENTRY_SCN_COUNT : 0;
    switch (scenario) {
        case APE_SCN_FUZZ_NAME: {
            size_t nameLen = (size > SELECTOR_BYTE_SIZE)
                ? (data[SELECTOR_BYTE_SIZE] % FUZZ_NAME_MAX_LEN) + 1 : DEFAULT_NAME_LEN;
            char *name = (char *)calloc(1, nameLen + 1);
            if (name != nullptr) {
                for (size_t i = 0; i < nameLen && i + MIN_DATA_LEN < size; i++) {
                    name[i] = (data[i + MIN_DATA_LEN] % ALPHA_COUNT) + 'a';
                }
                name[nameLen] = '\0';
                (void)AddParamEntry(WORKSPACE_INDEX_BASE,
                    data[0] % ADD_PARAM_ENTRY_SCN_COUNT, name, "fuzzval");
                free(name);
            }
            break;
        }
        case APE_SCN_EXIST:
            ApeCaseExist();
            break;
        case APE_SCN_NULL_WS:
            ApeCaseNullWs();
            break;
        default:
            break;
    }
}

static void AslCaseNullName()
{
    ParamAuditData audit = {};
    audit.name = nullptr;
    audit.dacData.uid = DAC_DEFAULT_USER;
    audit.dacData.gid = DAC_DEFAULT_GROUP;
    audit.dacData.mode = DAC_ALL_PERMISSION;
    audit.dacData.paramType = PARAM_TYPE_STRING;
    audit.memberNum = 0;
    (void)AddSecurityLabel(&audit);
}

static void AslCaseNewLabel()
{
    ParamAuditData audit = {};
    audit.name = "fuzz.label.new";
    audit.dacData.uid = TEST_UID_SYSTEM;
    audit.dacData.gid = TEST_UID_SYSTEM;
    audit.dacData.mode = MODE_RW_OWNER_GROUP;
    audit.dacData.paramType = PARAM_TYPE_STRING;
    audit.memberNum = 0;
    (void)AddSecurityLabel(&audit);
}

static void AslCaseDupLabel()
{
    ParamAuditData audit = {};
    audit.name = "fuzz.label.dup";
    audit.dacData.uid = DAC_DEFAULT_USER;
    audit.dacData.gid = DAC_DEFAULT_GROUP;
    audit.dacData.mode = MODE_RWX_GROUP_READ;
    audit.dacData.paramType = PARAM_TYPE_INT;
    audit.memberNum = 0;
    (void)AddSecurityLabel(&audit);
    audit.dacData.uid = TEST_UID_SECONDARY;
    audit.dacData.gid = TEST_UID_SECONDARY;
    audit.dacData.mode = MODE_RW_OWNER_READ;
    audit.dacData.paramType = PARAM_TYPE_BOOL;
    (void)AddSecurityLabel(&audit);
}

static void AslCaseNullWs()
{
    ParamWorkSpace *ps = GetParamWorkSpace();
    if (ps == nullptr || ps->workSpace == nullptr) {
        return;
    }
    WorkSpace *saved = ps->workSpace[WORKSPACE_INDEX_DAC];
    ps->workSpace[WORKSPACE_INDEX_DAC] = nullptr;
    ParamAuditData audit = {};
    audit.name = "fuzz.label.nullws";
    audit.dacData.uid = DAC_DEFAULT_USER;
    audit.dacData.gid = DAC_DEFAULT_GROUP;
    audit.dacData.mode = DAC_ALL_PERMISSION;
    audit.dacData.paramType = PARAM_TYPE_STRING;
    audit.memberNum = 0;
    (void)AddSecurityLabel(&audit);
    ps->workSpace[WORKSPACE_INDEX_DAC] = saved;
}

static void FuzzAddSecurityLabel(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % ADD_SECURITY_LABEL_SCN_COUNT : 0;
    switch (scenario) {
        case ASL_SCN_NULL:
            (void)AddSecurityLabel(nullptr);
            break;
        case ASL_SCN_NULL_NAME:
            AslCaseNullName();
            break;
        case ASL_SCN_NEW:
            AslCaseNewLabel();
            break;
        case ASL_SCN_DUP:
            AslCaseDupLabel();
            break;
        case ASL_SCN_NULL_WS:
            AslCaseNullWs();
            break;
        default:
            break;
    }
}

bool FuzzParamTrie(const uint8_t* data, size_t size)
{
    if (data == nullptr || size < MIN_DATA_LEN) {
        return false;
    }
    uint8_t funcId = data[0] % FUNC_COUNT;
    const uint8_t *rest = data + SELECTOR_BYTE_SIZE;
    size_t restLen = size - SELECTOR_BYTE_SIZE;
    switch (funcId) {
        case FUNC_GET_PARAM_MAX_LEN:
            FuzzGetParamMaxLen(rest, restLen);
            break;
        case FUNC_INIT_WORKSPACE:
            FuzzInitWorkSpace(rest, restLen);
            break;
        case FUNC_CLOSE_WORKSPACE:
            FuzzCloseWorkSpace(rest, restLen);
            break;
        case FUNC_ADD_TRIE_NODE:
            FuzzAddTrieNode(rest, restLen);
            break;
        case FUNC_ADD_PARAM_SECURITY_NODE:
            FuzzAddParamSecurityNode(rest, restLen);
            break;
        case FUNC_ADD_PARAM_NODE:
            FuzzAddParamNode(rest, restLen);
            break;
        case FUNC_GET_PARAM_NODE:
            FuzzGetParamNode(rest, restLen);
            break;
        case FUNC_ADD_PARAM_ENTRY:
            FuzzAddParamEntry(rest, restLen);
            break;
        case FUNC_ADD_SECURITY_LABEL:
            FuzzAddSecurityLabel(rest, restLen);
            break;
        default:
            break;
    }
    return true;
}

}

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    OHOS::InitEnv();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    OHOS::FuzzParamTrie(data, size);
    return 0;
}
