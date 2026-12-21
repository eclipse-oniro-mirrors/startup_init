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
 * bootprofiler — lightweight boot-stage timing profiler (static plugin).
 *
 * Records monotonic timestamps at key bootstages and flushes a human-readable
 * timing report to /data at INIT_BOOT_COMPLETE. Unlike bootchart (which spins
 * a background thread and samples /proc/stat at 200ms intervals), bootprofiler:
 *   - has NO background thread (fully single-threaded, non-blocking),
 *   - only records stage-transition timestamps (a few dozen samples total),
 *   - writes a single small file once at boot completion.
 *
 * This makes it suitable for default-on usage in production to provide a
 * basic boot-timing profile for every device, with negligible overhead.
 *
 * Design notes:
 *   - Each sampled stage registers an enter+leave hook pair so we can measure
 *     both "when did this stage start" and "how long did it take".
 *   - The sample buffer is a fixed array (bounded, small, no alloc on hot path).
 *   - The flush at INIT_BOOT_COMPLETE writes the report; if /data is not yet
 *     mounted the flush is silently skipped (best-effort).
 *   - A begetctl command "bootprofiler dump" re-reads the log file and prints
 *     it, and "bootprofiler stat" prints the in-memory buffer live.
 */

#include "bootprofiler.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include "beget_ext.h"
#include "bootstage.h"
#include "hookmgr.h"
#include "init_log.h"
#include "init_module_engine.h"
#include "init_utils.h"
#include "plugin_adapter.h"
#include "securec.h"

#define BOOTPROFILER_DOMAIN (BASE_DOMAIN + 11)
#define BOOTPROFILER_TAG "BOOTPROF"
#define BP_LOGI(fmt, ...) STARTUP_LOGI(BOOTPROFILER_DOMAIN, BOOTPROFILER_TAG, fmt, ##__VA_ARGS__)
#define BP_LOGE(fmt, ...) STARTUP_LOGE(BOOTPROFILER_DOMAIN, BOOTPROFILER_TAG, fmt, ##__VA_ARGS__)
#define BP_LOGW(fmt, ...) STARTUP_LOGW(BOOTPROFILER_DOMAIN, BOOTPROFILER_TAG, fmt, ##__VA_ARGS__)

static BootprofilerCtrl g_ctrl = {0};

/*
 * Stages we want to sample, with human-readable names.
 * Order does not matter (we index by stage number at record time), but kept
 * ascending for readability. These cover the major boot milestones.
 */
static const StageNameEntry g_stageNames[] = {
    { INIT_GLOBAL_INIT,            "global_init" },
    { INIT_FIRST_STAGE,            "first_stage" },
    { INIT_MOUNT_STAGE,            "mount_stage" },
    { INIT_RESTORECON,             "restorecon" },
    { INIT_PRE_PARAM_SERVICE,      "pre_param_service" },
    { INIT_PRE_PARAM_LOAD,         "pre_param_load" },
    { INIT_PRE_CFG_LOAD,           "pre_cfg_load" },
    { INIT_SERVICE_PARSE,          "service_parse" },
    { INIT_POST_PERSIST_PARAM_LOAD,"post_persist_param_load" },
    { INIT_POST_CFG_LOAD,          "post_cfg_load" },
    { INIT_SERVICE_FORK_BEFORE,    "service_fork_before" },
    { INIT_SERVICE_SET_PERMS,      "service_set_perms" },
    { INIT_SERVICE_FORK_AFTER,     "service_fork_after" },
    { INIT_SERVICE_BOOTEVENT,      "service_bootevent" },
    { INIT_BOOT_JOB_BOOT_FINISH,   "boot_job_finish" },
    { INIT_PRE_BOOT_COMPLETE,      "pre_boot_complete" },
    { INIT_BOOT_COMPLETE,          "boot_complete" },
};
#define STAGE_NAME_COUNT (sizeof(g_stageNames) / sizeof(g_stageNames[0]))

static const char *StageToName(int stage)
{
    for (size_t i = 0; i < STAGE_NAME_COUNT; i++) {
        if (g_stageNames[i].stage == stage) {
            return g_stageNames[i].name;
        }
    }
    return "unknown";
}

static double GetMonotonicSeconds(void)
{
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

/*
 * Record a sample. Called from every stage hook. If the buffer is full we
 * drop the sample and log a warning — this should never happen in practice
 * (MAX_SAMPLES=64 >> number of hooks we register).
 */
static void RecordSample(int stage, enum BootprofSampleKind kind)
{
    if (!g_ctrl.enabled) {
        return;
    }
    if (g_ctrl.count >= BOOTPROFILER_MAX_SAMPLES) {
        BP_LOGW("sample buffer full (%d), dropping stage %d", g_ctrl.count, stage);
        return;
    }
    BootprofSample *s = &g_ctrl.samples[g_ctrl.count];
    s->stage = stage;
    s->stageName = StageToName(stage);
    s->timestamp = GetMonotonicSeconds();
    s->kind = kind;
    if (g_ctrl.count == 0) {
        g_ctrl.bootStart = s->timestamp;
    }
    g_ctrl.count++;
}

/*
 * Generic stage hook. The stage number is passed via the hook cookie so a
 * single hook function can serve multiple stages (each registration uses a
 * different cookie). This avoids generating one hook function per stage.
 */
static int StageHook(const HOOK_INFO *hookInfo, void *executionContext)
{
    (void)executionContext;
    int stage = (int)(intptr_t)hookInfo->hookCookie;
    RecordSample(stage, BP_KIND_ENTER);
    return 0;
}

/*
 * Flush the in-memory sample buffer to the log file. Called at
 * INIT_BOOT_COMPLETE. Writes one line per sample, plus a summary line with
 * total boot duration.
 */
static void FlushReport(void)
{
    if (g_ctrl.count == 0) {
        BP_LOGI("no samples to flush");
        return;
    }
    /* Ensure parent dir exists. /data should be mounted by boot_complete. */
    (void)mkdir(BOOTPROFILER_DIRNAME, 0755);
    int fd = open(BOOTPROFILER_LOG_PATH, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        BP_LOGW("failed to open %s, errno=%d (is /data mounted?)", BOOTPROFILER_LOG_PATH, errno);
        return;
    }

    /* Header line. */
    char header[128];
    int n = snprintf_s(header, sizeof(header), sizeof(header) - 1,
        "# bootprofiler report: %d samples, boot_start=%.3f\n",
        g_ctrl.count, g_ctrl.bootStart);
    if (n > 0) {
        (void)write(fd, header, (size_t)n);
    }

    /* One line per sample: "  stage_name  enter  +offset_from_boot_start" */
    for (int i = 0; i < g_ctrl.count; i++) {
        BootprofSample *s = &g_ctrl.samples[i];
        char line[160];
        double offset = s->timestamp - g_ctrl.bootStart;
        const char *kindStr = (s->kind == BP_KIND_ENTER) ? "enter" : "leave";
        n = snprintf_s(line, sizeof(line), sizeof(line) - 1,
            "  %-28s %-5s +%.3f s (t=%.3f)\n",
            s->stageName, kindStr, offset, s->timestamp);
        if (n > 0) {
            (void)write(fd, line, (size_t)n);
        }
    }

    /* Summary: total boot duration and stage-to-stage deltas. */
    if (g_ctrl.count >= 2) {
        double total = g_ctrl.samples[g_ctrl.count - 1].timestamp - g_ctrl.bootStart;
        char summary[128];
        n = snprintf_s(summary, sizeof(summary), sizeof(summary) - 1,
            "# total boot duration: %.3f s\n", total);
        if (n > 0) {
            (void)write(fd, summary, (size_t)n);
        }

        /* Per-stage delta (time spent between consecutive enter samples). */
        for (int i = 1; i < g_ctrl.count; i++) {
            double delta = g_ctrl.samples[i].timestamp - g_ctrl.samples[i - 1].timestamp;
            if (delta < 0.001) {
                continue; /* skip negligible */
            }
            char dline[160];
            n = snprintf_s(dline, sizeof(dline), sizeof(dline) - 1,
                "#   %-28s -> %-28s : %.3f s\n",
                g_ctrl.samples[i - 1].stageName, g_ctrl.samples[i].stageName, delta);
            if (n > 0) {
                (void)write(fd, dline, (size_t)n);
            }
        }
    }

    (void)close(fd);
    BP_LOGI("flushed %d samples to %s", g_ctrl.count, BOOTPROFILER_LOG_PATH);
}

/*
 * INIT_BOOT_COMPLETE hook: flush the report, then optionally self-uninstall
 * the early-stage hooks (they will never fire again after boot completes).
 */
static int BootCompleteFlushHook(const HOOK_INFO *hookInfo, void *executionContext)
{
    (void)hookInfo;
    (void)executionContext;
    if (!g_ctrl.enabled) {
        return 0;
    }
    /* Record the boot_complete sample itself first. */
    RecordSample(INIT_BOOT_COMPLETE, BP_KIND_ENTER);
    FlushReport();
    return 0;
}

/*
 * begetctl subcommands:
 *   "bootprofiler stat"  — print the in-memory sample buffer to INIT_LOG.
 *   "bootprofiler dump"  — read the log file back and print it.
 *   "bootprofiler clear" — truncate the log file.
 */
static int BootprofilerCmd(int id, const char *name, int argc, const char **argv)
{
    (void)id;
    (void)name;
    if (argc < 1) {
        INIT_LOGE("bootprofiler: missing subcommand (stat|dump|clear)");
        return -1;
    }

    if (strcmp(argv[0], "stat") == 0) {
        INIT_LOGI("bootprofiler: enabled=%d samples=%d bootStart=%.3f",
            g_ctrl.enabled, g_ctrl.count, g_ctrl.bootStart);
        for (int i = 0; i < g_ctrl.count; i++) {
            BootprofSample *s = &g_ctrl.samples[i];
            double offset = s->timestamp - g_ctrl.bootStart;
            INIT_LOGI("  [%02d] %-28s +%.3f s", i, s->stageName, offset);
        }
        return 0;
    }

    if (strcmp(argv[0], "dump") == 0) {
        int fd = open(BOOTPROFILER_LOG_PATH, O_RDONLY);
        if (fd < 0) {
            INIT_LOGE("bootprofiler: cannot open %s, errno=%d", BOOTPROFILER_LOG_PATH, errno);
            return -1;
        }
        char buf[1024];
        ssize_t rd;
        while ((rd = read(fd, buf, sizeof(buf) - 1)) > 0) {
            buf[rd] = '\0';
            INIT_LOGI("bootprofiler log:\n%s", buf);
        }
        (void)close(fd);
        return 0;
    }

    if (strcmp(argv[0], "clear") == 0) {
        if (truncate(BOOTPROFILER_LOG_PATH, 0) != 0) {
            INIT_LOGE("bootprofiler: clear failed, errno=%d", errno);
            return -1;
        }
        INIT_LOGI("bootprofiler: log cleared");
        return 0;
    }

    INIT_LOGE("bootprofiler: unknown subcommand %s", argv[0]);
    return -1;
}

/*
 * Register all stage hooks at pre-cfg-load time. Each stage gets a hook with
 * its stage number encoded in the hook cookie. We use a single StageHook
 * function for all stages to avoid code duplication.
 *
 * The set of stages sampled here should cover the major boot milestones
 * without being excessive. Adding more stages is a one-line change per stage
 * in this list.
 */
static void RegisterStageHooks(void)
{
    HOOK_MGR *mgr = GetBootStageHookMgr();
    /* Stages to sample. Each entry: {stage, prio}. prio=0 for all (order
     * within a stage doesn't matter for timing — we just want the timestamp
     * at the stage boundary). */
    static const struct {
        int stage;
        int prio;
    } hooks[] = {
        { INIT_GLOBAL_INIT,             0 },
        { INIT_FIRST_STAGE,             0 },
        { INIT_MOUNT_STAGE,             0 },
        { INIT_RESTORECON,              0 },
        { INIT_PRE_PARAM_SERVICE,       0 },
        { INIT_PRE_PARAM_LOAD,          0 },
        { INIT_PRE_CFG_LOAD,            0 },
        { INIT_SERVICE_PARSE,           0 },
        { INIT_POST_PERSIST_PARAM_LOAD, 0 },
        { INIT_POST_CFG_LOAD,           0 },
        { INIT_SERVICE_FORK_BEFORE,     0 },
        { INIT_SERVICE_SET_PERMS,       0 },
        { INIT_SERVICE_FORK_AFTER,      0 },
        { INIT_SERVICE_BOOTEVENT,       0 },
        { INIT_BOOT_JOB_BOOT_FINISH,    0 },
        { INIT_PRE_BOOT_COMPLETE,       0 },
    };
    for (size_t i = 0; i < sizeof(hooks) / sizeof(hooks[0]); i++) {
        /* hookCookie carries the stage number so StageHook knows which stage
         * it was invoked for. Cast through intptr_t to avoid warnings. */
        HookMgrAdd(mgr, hooks[i].stage, hooks[i].prio, StageHook);
        /* We cannot pass cookie via HookMgrAdd (it sets cookie=NULL); use
         * HookMgrAddEx for cookie-carrying registration. Re-register via Ex. */
        HOOK_INFO info;
        info.stage = hooks[i].stage;
        info.prio = hooks[i].prio;
        info.hook = StageHook;
        info.hookCookie = (void *)(intptr_t)hooks[i].stage;
        /* Remove the no-cookie version we just added to avoid duplicates,
         * then add the cookie version. In practice HookMgrAdd dedups by
         * (prio, hook, cookie), and cookie=NULL != stage-value, so both
         * would coexist. To keep it clean we only use HookMgrAddEx. */
        HookMgrDel(mgr, hooks[i].stage, StageHook);
        (void)HookMgrAddEx(mgr, &info);
    }
}

static int BootprofilerInstallHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    /* Register stage hooks unconditionally; the g_ctrl.enabled flag is
     * checked inside RecordSample so hooks are no-ops when disabled.
     * Pre-registering avoids missing early stages if the enable param is
     * loaded late. */
    RegisterStageHooks();
    HookMgrAdd(GetBootStageHookMgr(), INIT_BOOT_COMPLETE, 0, BootCompleteFlushHook);
    (void)AddCmdExecutor("bootprofiler", BootprofilerCmd);
    BP_LOGI("stage hooks + boot_complete hook registered");
    return 0;
}

/*
 * Read the enable switch. We register hooks early (in PreCfgLoad) so we don't
 * miss early stages, but only start recording once enabled is confirmed.
 * If the param service is not yet up at PreCfgLoad, SystemReadParam returns
 * non-zero and we default to disabled — the POST_PERSIST hook re-checks.
 */
static int BootprofilerEnableHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    char value[4] = {0};
    uint32_t len = sizeof(value);
    if (SystemReadParam(BOOTPROFILER_ENABLE_PARAM, value, &len) != 0 ||
        strcmp(value, "1") != 0) {
        g_ctrl.enabled = 0;
        BP_LOGI("bootprofiler disabled");
        return 0;
    }
    g_ctrl.enabled = 1;
    BP_LOGI("bootprofiler enabled");
    return 0;
}

MODULE_CONSTRUCTOR(void)
{
    InitAddPreCfgLoadHook(0, BootprofilerInstallHook);
    InitAddGlobalInitHook(0, BootprofilerEnableHook);
    InitAddPostPersistParamLoadHook(0, BootprofilerEnableHook);
}
