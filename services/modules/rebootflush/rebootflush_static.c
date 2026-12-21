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
 * rebootflush — reboot-time data flush (static trigger + dynamic).
 *
 * Provides a deterministic flush extension point at INIT_REBOOT. Subsystems
 * register flush callbacks via RebootFlushRegister(); the INIT_REBOOT hook
 * (prio=10, after rebootmodule prio=0) invokes all callbacks and then issues
 * a single sync(). Best-effort on the panic path (ExecReboot("panic")): the
 * hook chain still fires, but callbacks may be incomplete if the system is
 * already in a fault state.
 *
 * Static part: registers an INIT_REBOOT hook that, when enabled, installs
 * the dynamic module which owns the callback registry and the flush logic.
 */

#include "rebootflush.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "beget_ext.h"
#include "bootstage.h"
#include "hookmgr.h"
#include "init_log.h"
#include "init_module_engine.h"
#include "init_utils.h"
#include "list.h"
#include "plugin_adapter.h"
#include "securec.h"

#define REBOOTFLUSH_DOMAIN (BASE_DOMAIN + 10)
#define REBOOTFLUSH_TAG "REBOOTFLUSH"
#define RF_LOGI(fmt, ...) STARTUP_LOGI(REBOOTFLUSH_DOMAIN, REBOOTFLUSH_TAG, fmt, ##__VA_ARGS__)
#define RF_LOGE(fmt, ...) STARTUP_LOGE(REBOOTFLUSH_DOMAIN, REBOOTFLUSH_TAG, fmt, ##__VA_ARGS__)
#define RF_LOGW(fmt, ...) STARTUP_LOGW(REBOOTFLUSH_DOMAIN, REBOOTFLUSH_TAG, fmt, ##__VA_ARGS__)

static int g_enabled = 0;
static int g_moduleInstalled = 0;

/* ---------- flush callback registry (owned by static part) ---------- */

typedef struct {
    RebootFlushCallback cb;
    void *cookie;
} FlushSlot;

static FlushSlot g_slots[REBOOTFLUSH_MAX_CALLBACKS];
static int g_slotCount = 0;

int RebootFlushRegister(RebootFlushCallback cb, void *cookie)
{
    if (cb == NULL) {
        return -1;
    }
    if (g_slotCount >= REBOOTFLUSH_MAX_CALLBACKS) {
        RF_LOGE("flush callback table full (%d/%d)", g_slotCount, REBOOTFLUSH_MAX_CALLBACKS);
        return -1;
    }
    for (int i = 0; i < g_slotCount; i++) {
        if (g_slots[i].cb == cb && g_slots[i].cookie == cookie) {
            return 0; /* already registered */
        }
    }
    g_slots[g_slotCount].cb = cb;
    g_slots[g_slotCount].cookie = cookie;
    g_slotCount++;
    RF_LOGI("flush callback registered (%d/%d)", g_slotCount, REBOOTFLUSH_MAX_CALLBACKS);
    return 0;
}

/* ---------- flush logic ---------- */

static void DoFlushAll(const char *reason)
{
    if (g_slotCount == 0) {
        RF_LOGI("no flush callbacks registered");
        return;
    }
    int okCnt = 0;
    int failCnt = 0;
    for (int i = 0; i < g_slotCount; i++) {
        int ret = g_slots[i].cb(g_slots[i].cookie);
        if (ret == 0) {
            okCnt++;
        } else {
            failCnt++;
            RF_LOGW("flush callback %d returned %d", i, ret);
        }
    }
    /* Single sync() after all callbacks. One syscall, bounded latency. */
    sync();
    RF_LOGI("flush complete reason=%s ok=%d fail=%d", reason ? reason : "NULL", okCnt, failCnt);
}

/*
 * INIT_REBOOT hook at prio=10 (after rebootmodule prio=0 which sets up the
 * reboot command table). Runs the flush then returns 0 so the reboot
 * command (PluginExecCmdByName("reboot", value)) executes normally.
 */
static int RebootFlushHook(const HOOK_INFO *info, void *executionContext)
{
    (void)info;
    if (!g_enabled) {
        return 0;
    }
    RebootHookCtx *ctx = (RebootHookCtx *)executionContext;
    const char *reason = (ctx != NULL && ctx->reason != NULL) ? ctx->reason : "reboot";
    DoFlushAll(reason);
    return 0;
}

/* ---------- enable / install ---------- */

static int RebootFlushEnableHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    char value[4] = {0};
    uint32_t len = sizeof(value);
    if (SystemReadParam(REBOOTFLUSH_ENABLE_PARAM, value, &len) != 0 || strcmp(value, "1") != 0) {
        RF_LOGI("rebootflush disabled");
        g_enabled = 0;
        return 0;
    }
    g_enabled = 1;
    RF_LOGI("rebootflush enabled");
    return 0;
}

static int RebootFlushInstallHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    if (g_moduleInstalled) {
        return 0;
    }
    /*
     * Install the dynamic module even when disabled: the module owns the
     * INIT_REBOOT hook registration via MODULE_CONSTRUCTOR. The g_enabled
     * flag is read lazily inside the hook. Alternatively, we could install
     * only when enabled, but pre-installing avoids a dlopen during the
     * reboot hot path (which may be a panic path with reduced services).
     * For now we register the hook directly here in the static part to keep
     * the panic-path dependency surface minimal.
     */
    HookMgrAdd(GetBootStageHookMgr(), INIT_REBOOT, 10, RebootFlushHook);
    (void)AddCmdExecutor("rebootflush", RebootFlushCmd);
    g_moduleInstalled = 1;
    RF_LOGI("rebootflush INIT_REBOOT hook installed (prio=10)");
    return 0;
}

/*
 * begetctl "rebootflush list" — prints the number of registered flush
 * callbacks and whether the plugin is enabled. Since callbacks are opaque
 * (we only store cb ptr + cookie), we cannot print their names, but the
 * count and fill ratio is useful for diagnosing "why didn't X flush?".
 *
 * Returns 0 on success.
 */
static int RebootFlushCmd(int id, const char *name, int argc, const char **argv)
{
    (void)id;
    (void)name;
    if (argc < 1) {
        INIT_LOGE("rebootflush: missing subcommand (list)");
        return -1;
    }
    if (strcmp(argv[0], "list") == 0) {
        INIT_LOGI("rebootflush: enabled=%d callbacks=%d/%d",
            g_enabled, g_slotCount, REBOOTFLUSH_MAX_CALLBACKS);
        for (int i = 0; i < g_slotCount; i++) {
            INIT_LOGI("  slot[%d]: cb=%p cookie=%p", i,
                (void *)g_slots[i].cb, g_slots[i].cookie);
        }
        return 0;
    }
    INIT_LOGE("rebootflush: unknown subcommand %s", argv[0]);
    return -1;
}

MODULE_CONSTRUCTOR(void)
{
    InitAddPreCfgLoadHook(0, RebootFlushInstallHook);
    InitAddPostPersistParamLoadHook(0, RebootFlushEnableHook);
}
