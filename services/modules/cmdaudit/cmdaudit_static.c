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
 * cmdaudit — command audit plugin (static trigger part)
 *
 * This file is statically linked into init core. It registers a hook on
 * INIT_CMD_RECORD (fired for every cfg command) that, when enabled by
 * persist.init.cmdaudit.enabled, appends an audit record to a log file.
 *
 * Pure-side-effect: never blocks command execution, never changes return value.
 */

#include "cmdaudit.h"

#include <errno.h>
#include <fcntl.h>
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
#include "list.h"
#include "plugin_adapter.h"
#include "securec.h"

#define CMD_AUDIT_ENABLE_PARAM "persist.init.cmdaudit.enabled"
#define CMD_AUDIT_CMDS_PARAM "persist.init.cmdaudit.cmds"
#define CMD_AUDIT_LINE_MAX 512
#define CMD_AUDIT_DIRNAME "/data/service/el0/startup/init"

/* Plugin domain must not collide with BASE_DOMAIN + 6 (existing plugins). */
#define CMD_AUDIT_DOMAIN (BASE_DOMAIN + 7)
#define CMD_AUDIT_TAG "CMDAUDIT"
#define AUDIT_LOGI(fmt, ...) STARTUP_LOGI(CMD_AUDIT_DOMAIN, CMD_AUDIT_TAG, fmt, ##__VA_ARGS__)
#define AUDIT_LOGE(fmt, ...) STARTUP_LOGE(CMD_AUDIT_DOMAIN, CMD_AUDIT_TAG, fmt, ##__VA_ARGS__)
#define AUDIT_LOGW(fmt, ...) STARTUP_LOGW(CMD_AUDIT_DOMAIN, CMD_AUDIT_TAG, fmt, ##__VA_ARGS__)

/* Currently audited command name table (parsed from persist param at boot). */
static char g_cmds[256] = {0};
static int g_enabled = 0;
static int g_fd = -1;
static uint32_t g_writtenBytes = 0;

/*
 * Check whether a command name is in the audit allowlist.
 * Format: "mkdir,chmod,chown" comma-separated.
 */
static int IsCmdAudited(const char *cmdName)
{
    if (cmdName == NULL || g_cmds[0] == '\0') {
        return 0;
    }
    const char *p = g_cmds;
    while (*p != '\0') {
        const char *comma = strchr(p, ',');
        size_t len = (comma != NULL) ? (size_t)(comma - p) : strlen(p);
        if (strlen(cmdName) == len && strncmp(p, cmdName, len) == 0) {
            return 1;
        }
        if (comma == NULL) {
            break;
        }
        p = comma + 1;
    }
    return 0;
}

static void LoadAuditConfig(void)
{
    char cmds[256] = {0};
    uint32_t len = sizeof(cmds);
    int ret = SystemReadParam(CMD_AUDIT_CMDS_PARAM, cmds, &len);
    if (ret == 0 && cmds[0] != '\0') {
        if (strcpy_s(g_cmds, sizeof(g_cmds), cmds) != EOK) {
            AUDIT_LOGE("failed to copy cmds config");
            g_cmds[0] = '\0';
        }
    } else {
        /* fallback to default audited command list */
        if (strcpy_s(g_cmds, sizeof(g_cmds), CMD_AUDIT_DEFAULT_CMDS) != EOK) {
            AUDIT_LOGE("failed to copy default cmds");
        }
    }
    AUDIT_LOGI("audit cmds configured: %s", g_cmds);
}

/*
 * Open (or reopen) the audit log file. If /data is not yet mounted, the open
 * will fail and auditing is silently disabled until the next command triggers
 * an attempt.
 */
static void EnsureAuditFile(void)
{
    if (g_fd >= 0) {
        return;
    }
    /* best-effort: ensure parent dir exists; mkdir may fail if /data absent */
    (void)mkdir(CMD_AUDIT_DIRNAME, 0755);
    g_fd = open(CMD_AUDIT_LOG_PATH, O_WRONLY | O_CREAT | O_APPEND, 0644);
    if (g_fd < 0) {
        AUDIT_LOGW("open audit log failed, /data may not be mounted yet, errno=%d", errno);
        return;
    }
    g_writtenBytes = 0;
}

/*
 * Ring-buffer behaviour: once the file exceeds CMD_AUDIT_LOG_MAX_SIZE, truncate
 * and start over. This bounds disk usage. Non-fsync writes keep the main loop
 * non-blocking (data goes to kernel page cache).
 */
static void MaybeRotate(void)
{
    struct stat st;
    if (fstat(g_fd, &st) != 0) {
        return;
    }
    if ((uint32_t)st.st_size < CMD_AUDIT_LOG_MAX_SIZE) {
        return;
    }
    /* truncate to empty, keep fd */
    if (ftruncate(g_fd, 0) != 0) {
        AUDIT_LOGW("failed to rotate audit log, errno=%d", errno);
        return;
    }
    g_writtenBytes = 0;
    AUDIT_LOGI("audit log rotated");
}

static double GetMonotonicSeconds(void)
{
    struct timespec ts = {0};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

/*
 * The INIT_CMD_RECORD hook. Context is INIT_CMD_INFO (cmdName/cmdContent).
 * Returns 0 always — auditing must never influence command execution.
 */
static int CmdAuditHook(const HOOK_INFO *hookInfo, void *executionContext)
{
    (void)hookInfo;
    if (!g_enabled) {
        return 0;
    }
    INIT_CMD_INFO *ctx = (INIT_CMD_INFO *)executionContext;
    if (ctx == NULL || ctx->cmdName == NULL) {
        return 0;
    }
    if (!IsCmdAudited(ctx->cmdName)) {
        return 0;
    }

    EnsureAuditFile();
    if (g_fd < 0) {
        return 0; /* /data not ready yet, skip silently */
    }
    MaybeRotate();

    char line[CMD_AUDIT_LINE_MAX];
    const char *content = (ctx->cmdContent != NULL) ? ctx->cmdContent : "";
    int n = snprintf_s(line, sizeof(line), sizeof(line) - 1,
        "%.3f [%s] %s\n", GetMonotonicSeconds(), ctx->cmdName, content);
    if (n <= 0) {
        return 0;
    }
    ssize_t wr = write(g_fd, line, (size_t)n);
    if (wr > 0) {
        g_writtenBytes += (uint32_t)wr;
    }
    return 0;
}

/*
 * begetctl "cmdaudit clear" — truncate the audit log file on demand.
 */
static int CmdAuditCmd(int id, const char *name, int argc, const char **argv)
{
    (void)id;
    (void)name;
    if (argc < 1) {
        INIT_LOGE("cmdaudit: missing subcommand");
        return -1;
    }
    if (strcmp(argv[0], "clear") == 0) {
        if (g_fd >= 0 && ftruncate(g_fd, 0) == 0) {
            g_writtenBytes = 0;
            AUDIT_LOGI("audit log cleared by begetctl");
        }
        return 0;
    }
    if (strcmp(argv[0], "stat") == 0) {
        INIT_LOGI("cmdaudit enabled=%d fd=%d written=%u cmds=%s", g_enabled, g_fd, g_writtenBytes, g_cmds);
        return 0;
    }
    if (strcmp(argv[0], "dump") == 0) {
        /* Read the audit log file back and print it to INIT_LOG.
         * Useful for on-device inspection via begetctl. */
        int fd = open(CMD_AUDIT_LOG_PATH, O_RDONLY);
        if (fd < 0) {
            INIT_LOGE("cmdaudit dump: cannot open %s, errno=%d", CMD_AUDIT_LOG_PATH, errno);
            return -1;
        }
        char buf[1024];
        ssize_t rd;
        int lineNo = 0;
        while ((rd = read(fd, buf, sizeof(buf) - 1)) > 0) {
            buf[rd] = '\0';
            /* Print line by line so each line gets a log prefix. */
            char *p = buf;
            char *nl;
            while ((nl = strchr(p, '\n')) != NULL) {
                *nl = '\0';
                INIT_LOGI("cmdaudit[%d]: %s", lineNo++, p);
                p = nl + 1;
            }
            if (*p != '\0') {
                INIT_LOGI("cmdaudit[%d]: %s (partial)", lineNo++, p);
            }
        }
        (void)close(fd);
        INIT_LOGI("cmdaudit dump: %d lines", lineNo);
        return 0;
    }
    if (strcmp(argv[0], "reload") == 0) {
        /* Re-read the audited-commands config without rebooting. */
        LoadAuditConfig();
        INIT_LOGI("cmdaudit cmds reloaded: %s", g_cmds);
        return 0;
    }
    INIT_LOGE("cmdaudit: unknown subcommand %s", argv[0]);
    return -1;
}

static void EnableAudit(void)
{
    char value[4] = {0};
    uint32_t len = sizeof(value);
    int ret = SystemReadParam(CMD_AUDIT_ENABLE_PARAM, value, &len);
    if (ret != 0 || strcmp(value, "1") != 0) {
        AUDIT_LOGI("cmdaudit disabled");
        g_enabled = 0;
        return;
    }
    g_enabled = 1;
    LoadAuditConfig();
    EnsureAuditFile();
    AUDIT_LOGI("cmdaudit enabled");
}

static int CmdAuditPostPersistHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    EnableAudit();
    return 0;
}

/*
 * Register the INIT_CMD_RECORD hook at pre-cfg-load so it is in place before
 * any cfg command runs. Actual enabling happens after persist param load.
 */
static int CmdAuditInstallHook(const HOOK_INFO *info, void *cookie)
{
    (void)info;
    (void)cookie;
    HookMgrAdd(GetBootStageHookMgr(), INIT_CMD_RECORD, 0, CmdAuditHook);
    (void)AddCmdExecutor("cmdaudit", CmdAuditCmd);
    return 0;
}

MODULE_CONSTRUCTOR(void)
{
    InitAddPreCfgLoadHook(0, CmdAuditInstallHook);
    InitAddPostPersistParamLoadHook(0, CmdAuditPostPersistHook);
}
