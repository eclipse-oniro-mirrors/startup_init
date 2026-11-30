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
    uint32_t rootLen = PARAM_ALIGN(sizeof(ParamTrieNode) + 1 + 1);
    ParamTrieNode *root = (ParamTrieNode *)ws->area->data;
    root->length = 1;
    root->key[0] = '#';
    root->key[1] = '\0';
    root->left = 0;
    root->right = 0;
    root->child = 0;
    root->dataIndex = 0;
    root->labelIndex = 0;
    ws->area->firstNode = 0;
    ws->area->currOffset = rootLen;
    ws->area->trieNodeCount = 1;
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
    uint32_t rootLen = PARAM_ALIGN(sizeof(ParamTrieNode) + 1 + 1);
    ParamTrieNode *root = (ParamTrieNode *)ws->area->data;
    root->length = 1;
    root->key[0] = '#';
    root->key[1] = '\0';
    ws->area->firstNode = 0;
    ws->area->currOffset = rootLen;
    ws->area->trieNodeCount = 1;
    PARAM_SET_FLAG(ws->flags, WORKSPACE_FLAGS_INIT);
}

static void InitEnv()
{
    if (g_envInited) {
        return;
    }
    g_envInited = true;

    mkdir(STARTUP_INIT_UT_PATH, S_IRWXU | S_IRWXG | S_IRWXO);
    char path[FILENAME_LEN_MAX] = {0};
    snprintf(path, sizeof(path), "%s/dev", STARTUP_INIT_UT_PATH);
    mkdir(path, S_IRWXU | S_IRWXG | S_IRWXO);
    snprintf(path, sizeof(path), "%s/dev/__parameters__", STARTUP_INIT_UT_PATH);
    mkdir(path, S_IRWXU | S_IRWXG | S_IRWXO);

    InitParamWorkSpace(0, nullptr);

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

static void FuzzGetParamMaxLen(const uint8_t *data, size_t size)
{
    uint8_t type = (size > 0) ? data[0] % 5 : 0;
    (void)GetParamMaxLen(type);
    (void)GetParamMaxLen(0);
    (void)GetParamMaxLen(1);
    (void)GetParamMaxLen(2);
    (void)GetParamMaxLen(3);
}

static void FuzzInitWorkSpace(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 5 : 0;
    switch (scenario) {
        case 0:
            (void)InitWorkSpace(nullptr, 0, 1024);
            break;
        case 1: {
            WorkSpace *ws = GetWorkSpace(WORKSPACE_INDEX_DAC);
            if (ws != nullptr) {
                (void)InitWorkSpace(ws, 0, ws->spaceSize);
            }
            break;
        }
        case 2: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_iws_small");
            if (ws != nullptr) {
                (void)InitWorkSpace(ws, 0, 1);
                FreeLocalWS(ws);
            }
            break;
        }
        case 3: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_iws_rw");
            if (ws != nullptr) {
                int ret = InitWorkSpace(ws, 0, PARAM_WORKSPACE_DEF);
                if (ret == 0) {
                    CloseWorkSpace(ws);
                }
                FreeLocalWS(ws);
            }
            break;
        }
        case 4: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_iws_rw");
            if (ws != nullptr) {
                int ret = InitWorkSpace(ws, 0, PARAM_WORKSPACE_DEF);
                if (ret == 0) {
                    CloseWorkSpace(ws);
                    ws->flags = 0;
                    (void)InitWorkSpace(ws, 1, PARAM_WORKSPACE_DEF);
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

static void FuzzCloseWorkSpace(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 4 : 0;
    switch (scenario) {
        case 0:
            CloseWorkSpace(nullptr);
            break;
        case 1: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_cws_noinit");
            if (ws != nullptr) {
                CloseWorkSpace(ws);
                FreeLocalWS(ws);
            }
            break;
        }
        case 2: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_cws_nullarea");
            if (ws != nullptr) {
                PARAM_SET_FLAG(ws->flags, WORKSPACE_FLAGS_INIT);
                ws->area = nullptr;
                CloseWorkSpace(ws);
                FreeLocalWS(ws);
            }
            break;
        }
        case 3: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_cws_full");
            if (ws != nullptr) {
                int ret = InitWorkSpace(ws, 0, PARAM_WORKSPACE_DEF);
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

static void FuzzAddTrieNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 5 : 0;
    switch (scenario) {
        case 0:
            (void)AddTrieNode(nullptr, nullptr, 0);
            break;
        case 1: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_atn_noinit");
            if (ws != nullptr) {
                (void)AddTrieNode(ws, "a.b", 3);
                FreeLocalWS(ws);
            }
            break;
        }
        case 2: {
            WorkSpace *ws = CreateLocalWS("fuzz_atn_dot", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddTrieNode(ws, ".", 1);
                FreeLocalWS(ws);
            }
            break;
        }
        case 3: {
            WorkSpace *ws = CreateLocalWS("fuzz_atn_single", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddTrieNode(ws, "key1", 4);
                (void)AddTrieNode(ws, "key2", 4);
                (void)AddTrieNode(ws, "key1", 4);
                FreeLocalWS(ws);
            }
            break;
        }
        case 4: {
            WorkSpace *ws = CreateLocalWS("fuzz_atn_multi", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddTrieNode(ws, "a.b.c", 5);
                (void)AddTrieNode(ws, "a.b.d", 5);
                (void)AddTrieNode(ws, "a.b.c", 5);
                (void)AddTrieNode(ws, "x.y.z", 5);
                FreeLocalWS(ws);
            }
            break;
        }
        default:
            break;
    }
}

static void FuzzAddParamSecurityNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 4 : 0;
    switch (scenario) {
        case 0: {
            WorkSpace *ws = CreateLocalWS("fuzz_apsn_valid", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddParamSecurityNode(ws, nullptr);
                FreeLocalWS(ws);
            }
            break;
        }
        case 1: {
            WorkSpace *ws = AllocBareWorkSpace("fuzz_apsn_noinit");
            if (ws != nullptr) {
                ParamAuditData audit = {};
                audit.name = "test.sec";
                audit.dacData.uid = 0;
                audit.dacData.gid = 0;
                audit.dacData.mode = 0777;
                audit.dacData.paramType = PARAM_TYPE_STRING;
                audit.memberNum = 0;
                (void)AddParamSecurityNode(ws, &audit);
                FreeLocalWS(ws);
            }
            break;
        }
        case 2: {
            WorkSpace *ws = CreateLocalWS("fuzz_apsn_nomember", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                ParamAuditData audit = {};
                audit.name = "test.sec";
                audit.dacData.uid = 1000;
                audit.dacData.gid = 1000;
                audit.dacData.mode = 0660;
                audit.dacData.paramType = PARAM_TYPE_INT;
                audit.memberNum = 0;
                (void)AddParamSecurityNode(ws, &audit);
                FreeLocalWS(ws);
            }
            break;
        }
        case 3: {
            WorkSpace *ws = CreateLocalWS("fuzz_apsn_member", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                ParamAuditData audit = {};
                audit.name = "test.sec";
                audit.dacData.uid = 0;
                audit.dacData.gid = 0;
                audit.dacData.mode = 0774;
                audit.dacData.paramType = PARAM_TYPE_BOOL;
                audit.memberNum = 1;
                audit.members[0] = 1000;
                (void)AddParamSecurityNode(ws, &audit);
                FreeLocalWS(ws);
            }
            break;
        }
        default:
            break;
    }
}

static void FuzzAddParamNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 6 : 0;
    switch (scenario) {
        case 0: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_null", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddParamNode(ws, 0, nullptr, 0, "val", 3, 0);
                (void)AddParamNode(ws, 0, "key", 3, nullptr, 0, 0);
                FreeLocalWS(ws);
            }
            break;
        }
        case 1: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_bigval", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddParamNode(ws, 0, "key", 3, "val", PARAM_CONST_VALUE_LEN_MAX, 0);
                FreeLocalWS(ws);
            }
            break;
        }
        case 2: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_noinit", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                ws->flags = 0;
                (void)AddParamNode(ws, 0, "key", 3, "val", 3, 0);
                FreeLocalWS(ws);
            }
            break;
        }
        case 3: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_short", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddParamNode(ws, PARAM_TYPE_STRING, "test.key", 8, "value1", 6, 0);
                FreeLocalWS(ws);
            }
            break;
        }
        case 4: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_long", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                char longVal[200];
                memset(longVal, 'B', sizeof(longVal) - 1);
                longVal[sizeof(longVal) - 1] = '\0';
                (void)AddParamNode(ws, PARAM_TYPE_STRING, "const.test", 10, longVal, strlen(longVal), 0);
                FreeLocalWS(ws);
            }
            break;
        }
        case 5: {
            WorkSpace *ws = CreateLocalWS("fuzz_apn_persist", LOCAL_AREA_SIZE);
            if (ws != nullptr) {
                (void)AddParamNode(ws, PARAM_TYPE_INT, "persist.test", 12, "100", 3, LOAD_PARAM_PERSIST);
                FreeLocalWS(ws);
            }
            break;
        }
        default:
            break;
    }
}

static void FuzzGetParamNode(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 3 : 0;
    switch (scenario) {
        case 0:
            (void)GetParamNode(WORKSPACE_INDEX_BASE + 10, "nonexistent");
            break;
        case 1: {
            (void)AddParamEntry(WORKSPACE_INDEX_BASE, PARAM_TYPE_STRING, "fuzz.getparam", "fuzzval");
            (void)GetParamNode(WORKSPACE_INDEX_BASE, "fuzz.getparam");
            (void)GetParamNode(WORKSPACE_INDEX_BASE, "nonexistent.param");
            break;
        }
        case 2:
            (void)GetParamNode(WORKSPACE_INDEX_DAC, "#");
            break;
        default:
            break;
    }
}

static void FuzzAddParamEntry(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 3 : 0;
    switch (scenario) {
        case 0: {
            size_t nameLen = (size > 1) ? (data[1] % 32) + 1 : 8;
            char *name = (char *)calloc(1, nameLen + 1);
            if (name != nullptr) {
                for (size_t i = 0; i < nameLen && i + 2 < size; i++) {
                    name[i] = (data[i + 2] % 26) + 'a';
                }
                name[nameLen] = '\0';
                (void)AddParamEntry(WORKSPACE_INDEX_BASE, data[0] % 3, name, "fuzzval");
                free(name);
            }
            break;
        }
        case 1: {
            WorkSpace *ws = GetWorkSpace(WORKSPACE_INDEX_BASE);
            if (ws != nullptr) {
                (void)AddTrieNode(ws, "fuzz.entry.exist", 16);
                ParamTrieNode *node = FindTrieNode(ws, "fuzz.entry.exist", 16, nullptr);
                if (node != nullptr) {
                    uint32_t offset = AddParamNode(ws, PARAM_TYPE_STRING,
                        "fuzz.entry.exist", 16, "firstval", 8, 0);
                    if (offset > 0) {
                        SaveIndex(&node->dataIndex, offset);
                    }
                }
                (void)AddParamEntry(WORKSPACE_INDEX_BASE, PARAM_TYPE_STRING, "fuzz.entry.exist", "secondval");
            }
            break;
        }
        case 2: {
            ParamWorkSpace *ps = GetParamWorkSpace();
            if (ps != nullptr && ps->workSpace != nullptr) {
                WorkSpace *saved = ps->workSpace[0];
                ps->workSpace[0] = nullptr;
                (void)AddParamEntry(WORKSPACE_INDEX_BASE, 0, "invalid", "val");
                ps->workSpace[0] = saved;
            }
            break;
        }
        default:
            break;
    }
}

static void FuzzAddSecurityLabel(const uint8_t *data, size_t size)
{
    uint8_t scenario = (size > 0) ? data[0] % 5 : 0;
    switch (scenario) {
        case 0:
            (void)AddSecurityLabel(nullptr);
            break;
        case 1: {
            ParamAuditData audit = {};
            audit.name = nullptr;
            audit.dacData.uid = 0;
            audit.dacData.gid = 0;
            audit.dacData.mode = 0777;
            audit.dacData.paramType = PARAM_TYPE_STRING;
            audit.memberNum = 0;
            (void)AddSecurityLabel(&audit);
            break;
        }
        case 2: {
            ParamAuditData audit = {};
            audit.name = "fuzz.label.new";
            audit.dacData.uid = 1000;
            audit.dacData.gid = 1000;
            audit.dacData.mode = 0660;
            audit.dacData.paramType = PARAM_TYPE_STRING;
            audit.memberNum = 0;
            (void)AddSecurityLabel(&audit);
            break;
        }
        case 3: {
            ParamAuditData audit = {};
            audit.name = "fuzz.label.dup";
            audit.dacData.uid = 0;
            audit.dacData.gid = 0;
            audit.dacData.mode = 0774;
            audit.dacData.paramType = PARAM_TYPE_INT;
            audit.memberNum = 0;
            (void)AddSecurityLabel(&audit);
            audit.dacData.uid = 2000;
            audit.dacData.gid = 2000;
            audit.dacData.mode = 0644;
            audit.dacData.paramType = PARAM_TYPE_BOOL;
            (void)AddSecurityLabel(&audit);
            break;
        }
        case 4: {
            ParamWorkSpace *ps = GetParamWorkSpace();
            if (ps != nullptr && ps->workSpace != nullptr) {
                WorkSpace *saved = ps->workSpace[0];
                ps->workSpace[0] = nullptr;
                ParamAuditData audit = {};
                audit.name = "fuzz.label.nullws";
                audit.dacData.uid = 0;
                audit.dacData.gid = 0;
                audit.dacData.mode = 0777;
                audit.dacData.paramType = PARAM_TYPE_STRING;
                audit.memberNum = 0;
                (void)AddSecurityLabel(&audit);
                ps->workSpace[0] = saved;
            }
            break;
        }
        default:
            break;
    }
}

bool FuzzParamTrie(const uint8_t* data, size_t size)
{
    if (data == nullptr || size < 2) {
        return false;
    }
    uint8_t funcId = data[0] % FUNC_COUNT;
    const uint8_t *rest = data + 1;
    size_t restLen = size - 1;

    switch (funcId) {
        case 0:
            FuzzGetParamMaxLen(rest, restLen);
            break;
        case 1:
            FuzzInitWorkSpace(rest, restLen);
            break;
        case 2:
            FuzzCloseWorkSpace(rest, restLen);
            break;
        case 3:
            FuzzAddTrieNode(rest, restLen);
            break;
        case 4:
            FuzzAddParamSecurityNode(rest, restLen);
            break;
        case 5:
            FuzzAddParamNode(rest, restLen);
            break;
        case 6:
            FuzzGetParamNode(rest, restLen);
            break;
        case 7:
            FuzzAddParamEntry(rest, restLen);
            break;
        case 8:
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
