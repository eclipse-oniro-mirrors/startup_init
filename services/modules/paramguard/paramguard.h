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

#ifndef SERVICES_MODULES_PARAMGUARD_PARAMGUARD_H_
#define SERVICES_MODULES_PARAMGUARD_PARAMGUARD_H_

#include <stdint.h>

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

/* Enable switch (persist param). */
#define PARAMGUARD_ENABLE_PARAM "persist.init.paramguard.enabled"
/* Watermark thresholds (percent). Configurable via persist params. */
#define PARAMGUARD_WARN_PARAM "persist.init.paramguard.warn"
#define PARAMGUARD_CRITICAL_PARAM "persist.init.paramguard.critical"
/* Period (seconds) between watermark checks. */
#define PARAMGUARD_PERIOD_PARAM "persist.init.paramguard.period"

/* Aggregate status param written when watermark is breached. */
#define PARAMGUARD_STATUS_PARAM "startup.param.workspace.watermark"

/* Defaults. */
#define PARAMGUARD_DEFAULT_WARN 80
#define PARAMGUARD_DEFAULT_CRITICAL 95
#define PARAMGUARD_DEFAULT_PERIOD_SEC 60

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif /* SERVICES_MODULES_PARAMGUARD_PARAMGUARD_H_ */
