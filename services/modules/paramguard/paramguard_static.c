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
 * paramguard — parameter workspace watermark guard (static trigger + dynamic).
 *
 * Periodically samples each ParamWorkSpace's currOffset/spaceSize and writes
 * an aggregate status param when usage breaches the warn/critical threshold.
 * Read-only w.r.t. the param store: never mutates workspaces, never changes
 * param read/write behaviour.
 *
 * Static part: registers an INIT_POST_PERSIST_PARAM_LOAD hook that reads the
 * enable switch. When enabled, it installs a recurring loopevent timer (no
 * thread, non-blocking) that performs the sampling.
 */

#include "paramguard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "beget_ext.h"
#include "bootstage.h"
#include "hookmgr.h"
#include "init_log.h"
#include "init_module_engine.h"
#include "init_utils.h"
#include "loop_event.h"
#include "param_manager.h"
#include "param_osadp.h"
#include "plugin_adapter.h"
#include "securec.h"

#define PARAMGUARD_DOMAIN (BASE_DOMAIN + 8)
#define PARAMGUARD_TAG "PARAMGUARD"
#define PG_LOGI(fmt, ...) STARTUP_LOGI(PARAMGUARD_DOMAIN, PARAMGUARD_TAG, fmt, ##__VA_ARGS__)
#define PG_LOGE(fmt, ...) STARTUP_LOGE(PARAMGUARD_DOMAIN, PARAMGUARD_TAG, fmt, ##__VA_ARGS__)
#define PG_LOGW(fmt, ...) STARTUP_LOGW(PARAMGUARD_DOMAIN, PARAMGUARD_TAG, fmt, ##__VA_ARGS__)

static int g_enabled = 0;
static uint32_t g_warnPct = PARAMGUARD_DEFAULT_WARN;
static uint32_t g_criticalPct = PARAMGUARD_DEFAULT_CRITICAL;
static uint64_t g_periodSec = PARAMGUARD_DEFAULT_PERIOD_SEC;
static TimerHandle g_timer = NULL;

static uint32_t ReadUintParam(const char *name, uint32_t defVal)
{
    char buf[16] = {0};
    uint32_t len = sizeof(buf);
    if (SystemReadParam(name, buf, &len) != 0 || buf[0] == '\0') {
        return defVal;
    }
    unsigned int v = 0;
    if (StringToUint(buf, &v) != 0) {
        return defVal;
    }
    return (uint32_t)v;
}

static void LoadGuardConfig(void)
{
    g_warnPct = ReadUintParam(PARAMGUARD_WARN_PARAM, PARAMGUARD_DEFAULT_WARN);
    g_criticalPct = ReadUintParam(PARAMGUARD_CRITICAL_PARAM, PARAMGUARD_DEFAULT_CRITICAL);
    g_periodSec = (uint64_t)ReadUintParam(PARAMGUARD_PERIOD_PARAM, PARAMGUARD_DEFAULT_PERIOD_SEC);
    if (g_warnPct > 100) {
        g_warnPct = 100;
    }
    if (g_criticalPct > 100) {
        g_criticalPct = 100;
    }
    if (g_periodSec == 0) {
        g_periodSec = PARAMGUARD_DEFAULT_PERIOD_SEC;
    }
    PG_LOGI("config: warn=%u%% critical=%u%% period=%llu s", g_warnPct, g_criticalPct,
        (unsigned long long)g_periodSec);
}

/*
 * Walk every workspace and compute the maximum usage percentage. Returns the
 * index/spaceSize/currOffset of the worst workspace via out params.
 */
static uint32_t SampleMaxUsage(uint32_t *outIdx, uint32_t *outTotal, uint32_t *outUsed)
{
    ParamWorkSpace *paramSpace = GetParamWorkSpace();
    if (paramSpace == NULL || paramSpace->workSpace == NULL) {
        return 0;
    }
    uint32_t maxPct = 0;
    for (uint32_t i = 0; i < paramSpace->maxLabelIndex; i++) {
        WorkSpace *ws = paramSpace->workSpace[i];
        if (ws == NULL || ws->area == NULL || ws->spaceSize == 0) {
            continue;
        }
        uint32_t used = ws->area->currOffset;
        uint32_t total = ws->spaceSize;
        uint32_t pct = (uint32_t)(((uint64_t)used * 100) / total);
        if (pct > maxPct) {
            maxPct = pct;
            if (outIdx != NULL) {
                *outIdx = i;
            }
            if (outTotal != NULL) {
                *outTotal = total;
            }
            if (outUsed != NULL) {
                *outUsed = used;
            }
        }
    }
    return maxPct;
}

static void OnGuardTimer(const TimerHandle timer, void *context)
{
    (void)timer;
    (void)context;
    if (!g_enabled) {
        return;
    }
    uint32_t idx = 0;
    uint32_t total = 0;
    uint32_t used = 0;
    uint32_t pct = SampleMaxUsage(&idx, &total, &used);
    if (pct < g_warnPct) {
        return;
    }
    /* Build status value: "<wsIdx>:<used>/<total>:<pct>" e.g. "1:1024/4096:25" */
    char value[64] = {0};
    int n = snprintf_s(value, sizeof(value), sizeof(value) - 1,
        "%u:%u/%u:%u", idx, used, total, pct);
    if (n <= 0) {
        return;
    }
    SystemWriteParam(PARAMGUARD_STATUS_PARAM, value);
    if (pct >= g_criticalPct) {
        PG_LOGE("CRITICAL watermark: ws[%u] used=%u/%u (%u%% >= %u%%)",
            idx, used, total, pct, g_criticalPct);
    } else {
        PG_LOGW("WARN watermark: ws[%u] used=%u/%u (%u%% >= %u%%)",
            idx, used, total, pct, g_warnPct);
    }
}

static void StartGuardTimer(void)
{
    if (g_timer != NULL) {
        return; /* already running */
    }
    LoopHandle loop = LE_GetDefaultLoop();
    if (loop == NULL) {
        PG_LOGE("default loop not ready");
        return;
    }
    LE_STATUS st = LE_CreateTimer(loop, &g_timer, OnGuardTimer, NULL);
    if (st != 0 || g_timer == NULL) {
        PG_LOGE("LE_CreateTimer failed ret=%d", st);
        g_timer = NULL;
        return;
    }
    /* repeat in ms; repeat>0 => recurring timer */
    uint64_t timeoutMs = g_periodSec * 1000;
    st = LE_StartTimer(loop, g_timer, timeoutMs, timeoutMs);
    if (st != 0) {
        PG_LOGE("LE_StartTimer failed ret=%d", st);
        g_timer = NULL;
    } else {
        PG_LOGI("guard timer started, period=%llu ms", (unsigned long long)timeoutMs);
    }
}

static int ParamGuardInstallHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    char value[4] = {0};
    uint32_t len = sizeof(value);
    if (SystemReadParam(PARAMGUARD_ENABLE_PARAM, value, &len) != 0 || strcmp(value, "1") != 0) {
        PG_LOGI("paramguard disabled");
        g_enabled = 0;
        return 0;
    }
    g_enabled = 1;
    LoadGuardConfig();
    StartGuardTimer();
    (void)AddCmdExecutor("paramguard", ParamGuardCmd);
    return 0;
}

/*
 * begetctl "paramguard stat" — performs an immediate one-shot sampling of
 * all workspaces and logs the per-workspace usage. Does NOT depend on the
 * timer being active, so it works even before the timer fires or after it
 * is stopped. Useful for on-demand diagnostics.
 *
 * Returns 0 on success.
 */
static int ParamGuardCmd(int id, const char *name, int argc, const char **argv)
{
    (void)id;
    (void)name;
    if (argc < 1) {
        INIT_LOGE("paramguard: missing subcommand (stat)");
        return -1;
    }
    if (strcmp(argv[0], "stat") != 0) {
        INIT_LOGE("paramguard: unknown subcommand %s", argv[0]);
        return -1;
    }
    ParamWorkSpace *paramSpace = GetParamWorkSpace();
    if (paramSpace == NULL || paramSpace->workSpace == NULL) {
        INIT_LOGE("paramguard stat: param workspace not initialized");
        return -1;
    }
    INIT_LOGI("paramguard stat: maxLabelIndex=%u warn=%u%% critical=%u%% period=%llu s",
        paramSpace->maxLabelIndex, g_warnPct, g_criticalPct, (unsigned long long)g_periodSec);
    uint32_t maxPct = 0;
    uint32_t maxIdx = 0;
    for (uint32_t i = 0; i < paramSpace->maxLabelIndex; i++) {
        WorkSpace *ws = paramSpace->workSpace[i];
        if (ws == NULL || ws->area == NULL || ws->spaceSize == 0) {
            INIT_LOGI("  ws[%u]: <empty>", i);
            continue;
        }
        uint32_t used = ws->area->currOffset;
        uint32_t total = ws->spaceSize;
        uint32_t pct = (uint32_t)(((uint64_t)used * 100) / total);
        const char *flag = "";
        if (pct >= g_criticalPct) {
            flag = " [CRITICAL]";
        } else if (pct >= g_warnPct) {
            flag = " [WARN]";
        }
        INIT_LOGI("  ws[%u]: used=%u/%u (%u%%)%s", i, used, total, pct, flag);
        if (pct > maxPct) {
            maxPct = pct;
            maxIdx = i;
        }
    }
    INIT_LOGI("paramguard stat: max usage ws[%u] = %u%%", maxIdx, maxPct);
    return 0;
}

MODULE_CONSTRUCTOR(void)
{
    /* Depends on param service being up + persist params loaded. */
    InitAddPostPersistParamLoadHook(0, ParamGuardInstallHook);
}
