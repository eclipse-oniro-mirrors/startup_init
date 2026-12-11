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
 * See the License for the specific language and governing permissions and
 * limitations under the License.
 */

/*
 * permcheck — service minimum-privilege checker (static plugin).
 *
 * Hooks INIT_SERVICE_PARSE to run static rule checks against each service's
 * cfg fields (uid/gid/caps/seccompFilter/apl). Results are accumulated in an
 * in-memory list keyed by service name. On INIT_SERVICE_SET_PERMS_BEFORE the
 * list is consulted and warnings are written as status params.
 *
 * Pure observer: never blocks service fork, never changes caps/uid/gid/seccomp.
 */

#include "permcheck.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beget_ext.h"
#include "bootstage.h"
#include "cJSON.h"
#include "hookmgr.h"
#include "init_log.h"
#include "init_module_engine.h"
#include "init_utils.h"
#include "plugin_adapter.h"
#include "securec.h"

#define PERMCHECK_DOMAIN (BASE_DOMAIN + 9)
#define PERMCHECK_TAG "PERMCHECK"
#define PC_LOGI(fmt, ...) STARTUP_LOGI(PERMCHECK_DOMAIN, PERMCHECK_TAG, fmt, ##__VA_ARGS__)
#define PC_LOGE(fmt, ...) STARTUP_LOGE(PERMCHECK_DOMAIN, PERMCHECK_TAG, fmt, ##__VA_ARGS__)
#define PC_LOGW(fmt, ...) STARTUP_LOGW(PERMCHECK_DOMAIN, PERMCHECK_TAG, fmt, ##__VA_ARGS__)

/* Linux capability numbers (see <linux/capability.h>). */
#define CAP_CHOWN 0
#define CAP_DAC_OVERRIDE 1
#define CAP_FOWNER 3
#define CAP_NET_ADMIN 12
#define CAP_NET_RAW 13
#define CAP_SYS_ADMIN 21
#define CAP_SYS_BOOT 22
#define CAP_SYS_MODULE 16
#define CAP_SYS_PTRACE 19

#define MAX_APL_NAME 32
#define PERMCHECK_GID_THRESHOLD 5

static int g_enabled = 0;
static ListNode g_entries = {&g_entries, &g_entries};

/* ---------- helpers ---------- */

static PermCheckEntry *FindEntry(const char *serviceName)
{
    if (serviceName == NULL) {
        return NULL;
    }
    ListNode *node = g_entries.next;
    while (node != &g_entries) {
        PermCheckEntry *e = (PermCheckEntry *)node;
        if (strcmp(e->serviceName, serviceName) == 0) {
            return e;
        }
        node = node->next;
    }
    return NULL;
}

static PermCheckEntry *GetOrCreateEntry(const char *serviceName)
{
    PermCheckEntry *e = FindEntry(serviceName);
    if (e != NULL) {
        return e;
    }
    e = (PermCheckEntry *)calloc(1, sizeof(PermCheckEntry));
    if (e == NULL) {
        return NULL;
    }
    OH_ListInit(&e->node);
    if (strcpy_s(e->serviceName, sizeof(e->serviceName), serviceName) != EOK) {
        free(e);
        return NULL;
    }
    OH_ListAddTail(&g_entries, &e->node);
    return e;
}

static void SetWarnBit(PermCheckEntry *e, enum PermCheckRule rule)
{
    if (e == NULL || rule <= 0 || rule >= PC_R_MAX) {
        return;
    }
    e->warnBits |= (1u << (rule - 1));
}

static int HasCap(const cJSON *capsArr, int capNum)
{
    if (capsArr == NULL || !cJSON_IsArray(capsArr)) {
        return 0;
    }
    int n = cJSON_GetArraySize(capsArr);
    for (int i = 0; i < n; i++) {
        cJSON *item = cJSON_GetArrayItem(capsArr, i);
        if (!cJSON_IsString(item)) {
            continue;
        }
        const char *s = item->valuestring;
        /* accept "CAP_NET_ADMIN" or "NET_ADMIN" */
        if (strncmp(s, "CAP_", 4) == 0) {
            s += 4;
        }
        static const struct {
            const char *name;
            int num;
        } map[] = {
            {"CHOWN", CAP_CHOWN}, {"DAC_OVERRIDE", CAP_DAC_OVERRIDE},
            {"FOWNER", CAP_FOWNER}, {"NET_ADMIN", CAP_NET_ADMIN},
            {"NET_RAW", CAP_NET_RAW}, {"SYS_ADMIN", CAP_SYS_ADMIN},
            {"SYS_BOOT", CAP_SYS_BOOT}, {"SYS_MODULE", CAP_SYS_MODULE},
            {"SYS_PTRACE", CAP_SYS_PTRACE},
        };
        for (size_t k = 0; k < sizeof(map) / sizeof(map[0]); k++) {
            if (strcmp(s, map[k].name) == 0 && map[k].num == capNum) {
                return 1;
            }
        }
    }
    return 0;
}

static int IsNetServiceName(const char *name)
{
    static const char *keywords[] = {"net", "wifi", "conn", "bluetooth", "bt"};
    if (name == NULL) {
        return 0;
    }
    char lower[64] = {0};
    size_t i = 0;
    for (; name[i] && i < sizeof(lower) - 1; i++) {
        lower[i] = (char)tolower((unsigned char)name[i]);
    }
    lower[i] = '\0';
    for (size_t k = 0; k < sizeof(keywords) / sizeof(keywords[0]); k++) {
        if (strstr(lower, keywords[k]) != NULL) {
            return 1;
        }
    }
    return 0;
}

/* ---------- baseline (R8) ---------- */

/*
 * Baseline entry for one service: the set of caps that service is known to
 * need. Loaded from a JSON file (permcheck_baseline.json) at boot. If a
 * service's configured caps exceed the baseline, R8 fires.
 *
 * Baseline file format (example):
 *   {
 *     "wifi_manager": { "caps": ["CAP_NET_ADMIN", "CAP_NET_RAW"] },
 *     "account_manager": { "caps": ["CAP_DAC_OVERRIDE"] }
 *   }
 *
 * If the baseline file is absent or fails to parse, R8 is silently skipped
 * (no false positives). The baseline is opt-in per product.
 */
#define PERMCHECK_BASELINE_PATH "/system/etc/init/permcheck_baseline.json"
#define PERMCHECK_BASELINE_MAX_SVCS 128
#define PERMCHECK_BASELINE_MAX_CAPS 16

typedef struct {
    char serviceName[64];
    int capNums[PERMCHECK_BASELINE_MAX_CAPS];
    int capCount;
} BaselineEntry;

static BaselineEntry g_baseline[PERMCHECK_BASELINE_MAX_SVCS];
static int g_baselineCount = 0;
static int g_baselineLoaded = 0;

/* Parse a caps string array into cap numbers. Returns count, or -1 on error. */
static int ParseBaselineCaps(const cJSON *capsArr, int *outCaps, int maxCaps)
{
    if (capsArr == NULL || !cJSON_IsArray(capsArr)) {
        return 0;
    }
    int n = cJSON_GetArraySize(capsArr);
    int count = 0;
    for (int i = 0; i < n && count < maxCaps; i++) {
        cJSON *item = cJSON_GetArrayItem(capsArr, i);
        if (!cJSON_IsString(item)) {
            continue;
        }
        const char *s = item->valuestring;
        if (strncmp(s, "CAP_", 4) == 0) {
            s += 4;
        }
        static const struct {
            const char *name;
            int num;
        } map[] = {
            {"CHOWN", CAP_CHOWN}, {"DAC_OVERRIDE", CAP_DAC_OVERRIDE},
            {"FOWNER", CAP_FOWNER}, {"NET_ADMIN", CAP_NET_ADMIN},
            {"NET_RAW", CAP_NET_RAW}, {"SYS_ADMIN", CAP_SYS_ADMIN},
            {"SYS_BOOT", CAP_SYS_BOOT}, {"SYS_MODULE", CAP_SYS_MODULE},
            {"SYS_PTRACE", CAP_SYS_PTRACE},
        };
        int found = -1;
        for (size_t k = 0; k < sizeof(map) / sizeof(map[0]); k++) {
            if (strcmp(s, map[k].name) == 0) {
                found = map[k].num;
                break;
            }
        }
        if (found >= 0) {
            outCaps[count++] = found;
        }
    }
    return count;
}

static void LoadBaseline(void)
{
    if (g_baselineLoaded) {
        return;
    }
    g_baselineLoaded = 1; /* mark attempted, even on failure */
    FILE *fp = fopen(PERMCHECK_BASELINE_PATH, "r");
    if (fp == NULL) {
        PC_LOGI("baseline file %s not found, R8 skipped", PERMCHECK_BASELINE_PATH);
        return;
    }
    /* Read file into buffer (baseline file is expected to be small, <64KB). */
    char *buf = NULL;
    do {
        if (fseek(fp, 0, SEEK_END) != 0) {
            break;
        }
        long sz = ftell(fp);
        if (sz <= 0 || sz > 64 * 1024) {
            PC_LOGW("baseline file size out of range: %ld", sz);
            break;
        }
        if (fseek(fp, 0, SEEK_SET) != 0) {
            break;
        }
        buf = (char *)calloc(1, (size_t)sz + 1);
        if (buf == NULL) {
            break;
        }
        size_t rd = fread(buf, 1, (size_t)sz, fp);
        if (rd == 0) {
            free(buf);
            buf = NULL;
            break;
        }
        buf[rd] = '\0';
    } while (0);
    (void)fclose(fp);
    if (buf == NULL) {
        PC_LOGW("failed to read baseline file");
        return;
    }

    cJSON *root = cJSON_Parse(buf);
    free(buf);
    if (root == NULL) {
        PC_LOGW("baseline JSON parse failed");
        return;
    }
    /* root is an object: { "svcName": { "caps": [...] }, ... } */
    cJSON *svc = NULL;
    cJSON_ArrayForEach(svc, root) {
        if (g_baselineCount >= PERMCHECK_BASELINE_MAX_SVCS) {
            PC_LOGW("baseline table full (%d), truncating", g_baselineCount);
            break;
        }
        const char *svcName = svc->string;
        if (svcName == NULL || !cJSON_IsObject(svc)) {
            continue;
        }
        BaselineEntry *e = &g_baseline[g_baselineCount];
        if (strcpy_s(e->serviceName, sizeof(e->serviceName), svcName) != EOK) {
            continue;
        }
        cJSON *capsArr = cJSON_GetObjectItem(svc, "caps");
        e->capCount = ParseBaselineCaps(capsArr, e->capNums, PERMCHECK_BASELINE_MAX_CAPS);
        g_baselineCount++;
    }
    cJSON_Delete(root);
    PC_LOGI("baseline loaded: %d services", g_baselineCount);
}

static const BaselineEntry *FindBaseline(const char *serviceName)
{
    if (serviceName == NULL || !g_baselineLoaded) {
        return NULL;
    }
    for (int i = 0; i < g_baselineCount; i++) {
        if (strcmp(g_baseline[i].serviceName, serviceName) == 0) {
            return &g_baseline[i];
        }
    }
    return NULL;
}

/*
 * R8: check if the service's configured caps exceed its baseline.
 * "Exceed" means a configured cap is not in the baseline's cap set.
 * Returns 1 if R8 should fire (cap beyond baseline), 0 otherwise.
 */
static int CheckR8BaselineExceed(const cJSON *capsArr, const BaselineEntry *baseline)
{
    if (capsArr == NULL || !cJSON_IsArray(capsArr)) {
        return 0; /* no caps configured, can't exceed */
    }
    if (baseline == NULL) {
        return 0; /* no baseline for this service, skip R8 */
    }
    int n = cJSON_GetArraySize(capsArr);
    for (int i = 0; i < n; i++) {
        cJSON *item = cJSON_GetArrayItem(capsArr, i);
        if (!cJSON_IsString(item)) {
            continue;
        }
        const char *s = item->valuestring;
        if (strncmp(s, "CAP_", 4) == 0) {
            s += 4;
        }
        static const struct {
            const char *name;
            int num;
        } map[] = {
            {"CHOWN", CAP_CHOWN}, {"DAC_OVERRIDE", CAP_DAC_OVERRIDE},
            {"FOWNER", CAP_FOWNER}, {"NET_ADMIN", CAP_NET_ADMIN},
            {"NET_RAW", CAP_NET_RAW}, {"SYS_ADMIN", CAP_SYS_ADMIN},
            {"SYS_BOOT", CAP_SYS_BOOT}, {"SYS_MODULE", CAP_SYS_MODULE},
            {"SYS_PTRACE", CAP_SYS_PTRACE},
        };
        int capNum = -1;
        for (size_t k = 0; k < sizeof(map) / sizeof(map[0]); k++) {
            if (strcmp(s, map[k].name) == 0) {
                capNum = map[k].num;
                break;
            }
        }
        if (capNum < 0) {
            continue; /* unknown cap name, skip */
        }
        /* Check if this cap is in the baseline's allowed set. */
        int inBaseline = 0;
        for (int j = 0; j < baseline->capCount; j++) {
            if (baseline->capNums[j] == capNum) {
                inBaseline = 1;
                break;
            }
        }
        if (!inBaseline) {
            return 1; /* cap not in baseline → R8 fires */
        }
    }
    return 0;
}

/* ---------- rule engine ---------- */

/*
 * Run static checks R1..R8 against the parsed service cfg node.
 * Reads: uid, gid array, caps array, seccompFilter, apl, critical, once.
 */
static void RunRules(const char *serviceName, const cJSON *svc)
{
    if (serviceName == NULL || svc == NULL) {
        return;
    }
    PermCheckEntry *e = GetOrCreateEntry(serviceName);
    if (e == NULL) {
        return;
    }

    cJSON *uidNode = cJSON_GetObjectItem(svc, "uid");
    cJSON *gidArr = cJSON_GetObjectItem(svc, "gid");
    cJSON *capsArr = cJSON_GetObjectItem(svc, "caps");
    cJSON *seccompNode = cJSON_GetObjectItem(svc, "seccompFilter");
    cJSON *aplNode = cJSON_GetObjectItem(svc, "apl");
    cJSON *criticalNode = cJSON_GetObjectItem(svc, "critical");
    cJSON *onceNode = cJSON_GetObjectItem(svc, "once");

    int uidIsRoot = 0;
    if (cJSON_IsString(uidNode)) {
        uidIsRoot = (strcmp(uidNode->valuestring, "root") == 0 ||
                     strcmp(uidNode->valuestring, "0") == 0);
    } else if (cJSON_IsNumber(uidNode)) {
        uidIsRoot = (uidNode->valueint == 0);
    }

    int capsCnt = (capsArr != NULL && cJSON_IsArray(capsArr)) ? cJSON_GetArraySize(capsArr) : 0;
    int gidCnt = (gidArr != NULL && cJSON_IsArray(gidArr)) ? cJSON_GetArraySize(gidArr) : 0;

    /* R1: root + caps */
    if (uidIsRoot && capsCnt > 0) {
        SetWarnBit(e, PC_R1_ROOT_WITH_CAPS);
    }
    /* R2: CAP_SYS_ADMIN */
    if (HasCap(capsArr, CAP_SYS_ADMIN)) {
        SetWarnBit(e, PC_R2_SYS_ADMIN_CAP);
    }
    /* R3: net caps on non-net service */
    if (!IsNetServiceName(serviceName) &&
        (HasCap(capsArr, CAP_NET_ADMIN) || HasCap(capsArr, CAP_NET_RAW))) {
        SetWarnBit(e, PC_R3_NET_CAP_MISMATCH);
    }
    /* R4: no seccompFilter */
    if (seccompNode == NULL || !cJSON_IsString(seccompNode) ||
        seccompNode->valuestring[0] == '\0') {
        SetWarnBit(e, PC_R4_NO_SECCOMP);
    }
    /* R5: apl=system_core but uid!=0 */
    if (aplNode != NULL && cJSON_IsString(aplNode) &&
        strcmp(aplNode->valuestring, "system_core") == 0 && !uidIsRoot) {
        SetWarnBit(e, PC_R5_APL_UID_MISMATCH);
    }
    /* R6: too many gids */
    if (gidCnt > PERMCHECK_GID_THRESHOLD) {
        SetWarnBit(e, PC_R6_TOO_MANY_GIDS);
    }
    /* R7: critical + once==0 + root */
    int isCritical = (criticalNode != NULL);
    int once0 = 1;
    if (onceNode != NULL && cJSON_IsNumber(onceNode) && onceNode->valueint != 0) {
        once0 = 0;
    }
    if (isCritical && once0 && uidIsRoot) {
        SetWarnBit(e, PC_R7_CRITICAL_ROOT);
    }

    /* R8: caps exceed baseline (only if baseline was loaded for this service). */
    const BaselineEntry *baseline = FindBaseline(serviceName);
    if (CheckR8BaselineExceed(capsArr, baseline)) {
        SetWarnBit(e, PC_R8_BASELINE_EXCEED);
    }

    if (e->warnBits != 0) {
        PC_LOGW("service [%s] warnings bits=0x%x", serviceName, e->warnBits);
    }
}

/* ---------- hooks ---------- */

static int PermCheckParseHook(const HOOK_INFO *info, void *executionContext)
{
    (void)info;
    if (!g_enabled) {
        return 0;
    }
    SERVICE_PARSE_CTX *ctx = (SERVICE_PARSE_CTX *)executionContext;
    if (ctx == NULL || ctx->serviceName == NULL || ctx->serviceNode == NULL) {
        return 0;
    }
    RunRules(ctx->serviceName, ctx->serviceNode);
    return 0;
}

/*
 * INIT_SERVICE_SET_PERMS_BEFORE runs in the child process after fork, before
 * SetPerms. We only read our in-memory map here; we do NOT write params from
 * the child (param write path may be unavailable post-fork pre-exec). The
 * status params are written lazily from the init main process instead — see
 * PermCheckPostCfgHook which runs in init main process after all services
 * are parsed.
 */
static int PermCheckSetPermsHook(const HOOK_INFO *info, void *executionContext)
{
    (void)info;
    if (!g_enabled) {
        return 0;
    }
    SERVICE_INFO_CTX *ctx = (SERVICE_INFO_CTX *)executionContext;
    if (ctx == NULL || ctx->serviceName == NULL) {
        return 0;
    }
    PermCheckEntry *e = FindEntry(ctx->serviceName);
    if (e == NULL || e->warnBits == 0) {
        return 0;
    }
    PC_LOGW("fork [%s] warnBits=0x%x (review before exec)", ctx->serviceName, e->warnBits);
    return 0; /* never block */
}

/*
 * After cfg load, walk the entry list and write one status param per warned
 * service. This runs in the init main process (param-write-safe).
 */
static void FlushWarningsToParams(void)
{
    ListNode *node = g_entries.next;
    while (node != &g_entries) {
        PermCheckEntry *e = (PermCheckEntry *)node;
        node = node->next;
        if (e->warnBits == 0) {
            continue;
        }
        char paramName[96];
        int n = snprintf_s(paramName, sizeof(paramName), sizeof(paramName) - 1,
            "%s%s", PERMCHECK_STATUS_PREFIX, e->serviceName);
        if (n <= 0) {
            continue;
        }
        char value[16] = {0};
        snprintf_s(value, sizeof(value), sizeof(value) - 1, "0x%x", e->warnBits);
        SystemWriteParam(paramName, value);
        PC_LOGI("flushed warn param %s=%s", paramName, value);
    }
}

static int PermCheckPostCfgHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    if (!g_enabled) {
        return 0;
    }
    FlushWarningsToParams();
    return 0;
}

/* begetctl: "permcheck report" dumps all entries to log */
static int PermCheckCmd(int id, const char *name, int argc, const char **argv)
{
    (void)id;
    (void)name;
    if (argc < 1) {
        INIT_LOGE("permcheck: missing subcommand");
        return -1;
    }
    if (strcmp(argv[0], "report") == 0) {
        INIT_LOGI("permcheck enabled=%d entries:", g_enabled);
        ListNode *node = g_entries.next;
        while (node != &g_entries) {
            PermCheckEntry *e = (PermCheckEntry *)node;
            node = node->next;
            INIT_LOGI("  [%s] warnBits=0x%x", e->serviceName, e->warnBits);
        }
        return 0;
    }
    if (strcmp(argv[0], "baseline") == 0) {
        if (argc < 2) {
            INIT_LOGI("permcheck baseline: %d services loaded", g_baselineCount);
            for (int i = 0; i < g_baselineCount; i++) {
                INIT_LOGI("  [%s] caps=%d", g_baseline[i].serviceName, g_baseline[i].capCount);
            }
            return 0;
        }
        if (strcmp(argv[1], "reload") == 0) {
            g_baselineLoaded = 0;
            g_baselineCount = 0;
            LoadBaseline();
            INIT_LOGI("permcheck baseline reloaded: %d services", g_baselineCount);
            return 0;
        }
        INIT_LOGE("permcheck baseline: unknown sub-action %s", argv[1]);
        return -1;
    }
    INIT_LOGE("permcheck: unknown subcommand %s", argv[0]);
    return -1;
}

static int PermCheckEnableHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    char value[4] = {0};
    uint32_t len = sizeof(value);
    if (SystemReadParam(PERMCHECK_ENABLE_PARAM, value, &len) != 0 || strcmp(value, "1") != 0) {
        PC_LOGI("permcheck disabled");
        g_enabled = 0;
        return 0;
    }
    g_enabled = 1;
    LoadBaseline();
    PC_LOGI("permcheck enabled");
    return 0;
}

MODULE_CONSTRUCTOR(void)
{
    InitAddPostPersistParamLoadHook(0, PermCheckEnableHook);
    HookMgrAdd(GetBootStageHookMgr(), INIT_SERVICE_PARSE, 0, PermCheckParseHook);
    HookMgrAdd(GetBootStageHookMgr(), INIT_SERVICE_SET_PERMS_BEFORE, 0, PermCheckSetPermsHook);
    InitAddPostCfgLoadHook(0, PermCheckPostCfgHook);
    (void)AddCmdExecutor("permcheck", PermCheckCmd);
}
