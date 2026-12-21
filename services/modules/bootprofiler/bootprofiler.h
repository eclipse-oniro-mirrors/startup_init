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

#ifndef SERVICES_MODULES_BOOTPROFILER_BOOTPROFILER_H_
#define SERVICES_MODULES_BOOTPROFILER_BOOTPROFILER_H_

#include <stdint.h>

#include "list.h"

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

/* Enable switch (persist param). Default off. */
#define BOOTPROFILER_ENABLE_PARAM "persist.init.bootprofiler.enabled"
/* Output file path. /data must be mounted before flush. */
#define BOOTPROFILER_LOG_PATH "/data/service/el0/startup/init/bootprofiler.log"
#define BOOTPROFILER_DIRNAME "/data/service/el0/startup/init"

/* Upper bound on the number of stage samples we can collect. Must be large
 * enough to cover all interesting bootstages (see enum INIT_BOOTSTAGE in
 * bootstage.h, currently ~30 entries). */
#define BOOTPROFILER_MAX_SAMPLES 64

/* Sample kind: distinguishes enter vs leave timestamps for stages that may
 * span a measurable duration (e.g. cfg load, param load). */
enum BootprofSampleKind {
    BP_KIND_ENTER = 0,
    BP_KIND_LEAVE = 1,
};

/*
 * One timestamp sample recorded at a bootstage hook.
 */
typedef struct {
    int stage;              /* INIT_BOOTSTAGE value */
    const char *stageName;  /* human-readable name */
    double timestamp;       /* monotonic seconds */
    enum BootprofSampleKind kind;
} BootprofSample;

/*
 * In-memory sample buffer. Flushed to disk at INIT_BOOT_COMPLETE.
 * The buffer is a simple array (no linked list) because the number of
 * samples is bounded and small; traversal order == record order.
 */
typedef struct {
    BootprofSample samples[BOOTPROFILER_MAX_SAMPLES];
    int count;
    int enabled;
    double bootStart;      /* timestamp of first sample (INIT_GLOBAL_INIT) */
} BootprofilerCtrl;

/*
 * Human-readable names for the bootstages we sample. Indexed by stage number.
 * Kept in ascending stage order for readability. Stages not listed here are
 * simply not sampled (we only hook the ones that matter for boot timing).
 */
typedef struct {
    int stage;
    const char *name;
} StageNameEntry;

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif /* SERVICES_MODULES_BOOTPROFILER_BOOTPROFILER_H_ */
