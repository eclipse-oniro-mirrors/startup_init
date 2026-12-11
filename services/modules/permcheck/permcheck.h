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

#ifndef SERVICES_MODULES_PERMCHECK_PERMCHECK_H_
#define SERVICES_MODULES_PERMCHECK_PERMCHECK_H_

#include <stdint.h>

#include "list.h"

#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

#define PERMCHECK_ENABLE_PARAM "persist.init.permcheck.enabled"
#define PERMCHECK_STATUS_PREFIX "startup.permcheck.warn."

/* Rule severity levels. */
enum PermCheckLevel {
    PERMCHECK_INFO = 0,
    PERMCHECK_WARN = 1,
    PERMCHECK_ERROR = 2,
};

/* Rule identifiers — must match the rule table in permcheck_static.c. */
enum PermCheckRule {
    PC_R1_ROOT_WITH_CAPS = 1,   /* uid=0 and caps>0 */
    PC_R2_SYS_ADMIN_CAP = 2,    /* CAP_SYS_ADMIN present */
    PC_R3_NET_CAP_MISMATCH = 3, /* net caps on non-net service */
    PC_R4_NO_SECCOMP = 4,       /* seccompFilter missing */
    PC_R5_APL_UID_MISMATCH = 5, /* apl=system_core but uid!=0 */
    PC_R6_TOO_MANY_GIDS = 6,    /* gid count > threshold */
    PC_R7_CRITICAL_ROOT = 7,    /* once=0 + critical + root */
    PC_R8_BASELINE_EXCEED = 8,  /* caps exceed baseline */
    PC_R_MAX,
};

/* One warning entry per service, accumulated during parse. */
typedef struct {
    struct ListNode node;
    char serviceName[64];
    uint32_t warnBits;   /* bitmask of PC_R_* rules that fired */
} PermCheckEntry;

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif /* SERVICES_MODULES_PERMCHECK_PERMCHECK_H_ */
