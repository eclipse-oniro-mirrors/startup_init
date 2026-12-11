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

#ifndef SERVICES_MODULES_REBOOTFLUSH_REBOOTFLUSH_H_
#define SERVICES_MODULES_REBOOTFLUSH_REBOOTFLUSH_H_

#include <stdint.h>

#include "bootstage.h"

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

#define REBOOTFLUSH_ENABLE_PARAM "persist.init.rebootflush.enabled"
/* Upper bound on registered flush callbacks, to bound reboot latency. */
#define REBOOTFLUSH_MAX_CALLBACKS 8

/*
 * Flush callback prototype. Called in INIT_REBOOT hook chain with prio=10
 * (after the rebootmodule prio=0 hook). Each callback must be non-blocking
 * (no fsync, no sleep); a single sync() is issued once after all callbacks.
 * Returns 0 on success, non-zero to record (but not abort) a failure.
 */
typedef int (*RebootFlushCallback)(void *cookie);

/*
 * Register a flush callback. Other subsystems (param persist, bootevent,
 * sysevent) call this so their in-memory data is flushed before reboot.
 * Registered callbacks fire on every ExecReboot path including panic.
 */
int RebootFlushRegister(RebootFlushCallback cb, void *cookie);

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif /* SERVICES_MODULES_REBOOTFLUSH_REBOOTFLUSH_H_ */
