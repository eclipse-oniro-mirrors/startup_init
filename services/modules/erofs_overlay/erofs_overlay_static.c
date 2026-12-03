/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <string.h>
#include <stdbool.h>

#include "init_module_engine.h"
#include "plugin_adapter.h"
#include "erofs_overlay.h"

#define OVERLAY_TRIGGER_CMD  "load_persist_params"
#define OVERLAY_ERROR_PUBLISH_CMD "load_private_persist_params"
#define OVERLAY_CMD_HOOK_PRIORITY 100

static bool g_overlayHookDone = false;

static bool HasCommand(const char *str, const char *name)
{
    size_t length = strlen(name);
    return strncmp(str, name, length) == 0 && (str[length] == '\0' || str[length] == ' ');
}

static int OverlayCmdRecordHook(const HOOK_INFO *hookInfo, void *context)
{
    (void)hookInfo;
    INIT_CMD_INFO *cmdInfo = (INIT_CMD_INFO *)context;
    if (cmdInfo == NULL || cmdInfo->cmdName == NULL) {
        return OVERLAY_OK;
    }

    if (HasCommand(cmdInfo->cmdName, OVERLAY_ERROR_PUBLISH_CMD)) {
        ErofsOverlayPublishLastError();
        return OVERLAY_OK;
    }
    if (g_overlayHookDone || !HasCommand(cmdInfo->cmdName, OVERLAY_TRIGGER_CMD)) {
        return OVERLAY_OK;
    }
    g_overlayHookDone = true;
    PLUGIN_LOGI("trigger overlay before sandbox, after %s", cmdInfo->cmdName);
    (void)ErofsOverlayBoot();
    return OVERLAY_OK;
}

static int OverlayCmd(int id, const char *name, int argc, const char **argv)
{
    (void)id;
    (void)name;
    (void)argc;
    (void)argv;
    return ErofsOverlayBoot();
}

// 注册启动 hook 和命令
MODULE_CONSTRUCTOR(void)
{
    if (AddCmdExecutor("mount_erofs_overlay", OverlayCmd) < 0) {
        PLUGIN_LOGE("register command mount_erofs_overlay failed");
    }
    if (HookMgrAdd(GetBootStageHookMgr(), INIT_CMD_RECORD,
        OVERLAY_CMD_HOOK_PRIORITY, OverlayCmdRecordHook) != 0) {
        PLUGIN_LOGE("register INIT_CMD_RECORD hook failed");
    }
}
