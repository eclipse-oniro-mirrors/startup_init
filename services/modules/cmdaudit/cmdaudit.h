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

#ifndef SERVICES_MODULES_CMDAUDIT_CMDAUDIT_H_
#define SERVICES_MODULES_CMDAUDIT_CMDAUDIT_H_

#include <stdint.h>

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

/*
 * Audit log file path. /data is only available after mount, so early-stage
 * commands (pre-init before /data mount) will be skipped.
 */
#define CMD_AUDIT_LOG_PATH "/data/service/el0/startup/init/cmdaudit.log"
#define CMD_AUDIT_LOG_MAX_SIZE (1024 * 1024) /* 1MB ring buffer */

/*
 * Default audited command names (comma-separated in persist param).
 * These are the file-system / privilege-affecting commands that warrant audit.
 */
#define CMD_AUDIT_DEFAULT_CMDS "mkdir,chmod,chown,mount,umount,exec,exec_sync"

/*
 * Severity levels for audit entries.
 */
enum CmdAuditLevel {
    CMD_AUDIT_LEVEL_INFO = 0,
    CMD_AUDIT_LEVEL_WARN = 1,
    CMD_AUDIT_LEVEL_ERROR = 2,
};

/*
 * One audit record written to the log file.
 * Format: [timestamp][job][cmdName] cmdContent
 */
typedef struct {
    double timestamp;      /* monotonic seconds */
    const char *cmdName;   /* e.g. "mkdir" */
    const char *cmdContent;  /* full command arguments string */
} CmdAuditRecord;

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif /* SERVICES_MODULES_CMDAUDIT_CMDAUDIT_H_ */
