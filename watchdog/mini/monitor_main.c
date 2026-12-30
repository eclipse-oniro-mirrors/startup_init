/*
 * Copyright (c) 2022-2022 Huawei Device Co., Ltd.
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

/**
 * @file  monitor_main.c
 * @brief Thread 1: service heartbeat monitoring + fault-scene dump.
 */

#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "broadcast_interface.h"
#include "cmsis_os2.h"
#include "hiview_log.h"   /* HILOG_INFO/WARN/ERROR -> HiLogPrintf (hilog_lite mini file layer) */
#include "los_task.h"
#include "ohos_init.h"
#include "samgr_lite.h"

/* Kernel task-pool bounds for the owner-TCP bounds check in DumpMutexInfo.
 * Declared verbatim as in kernel/base/include/los_task_pri.h:97/100, but as
 * untyped externs (void* / UINT32): kernel-private headers such as
 * los_task_base.h must NOT be included here -- they pull in the scheduler
 * headers, whose #error-gated sortlink config macros are only defined by the
 * SDK CMake build (-include menuconfig.h) and are absent from the hb
 * component build command line. Same source tree as the kernel, so the
 * declarations always match the linked libbase.a. */
extern UINT32 g_taskMaxNum;      /* maximum number of tasks in the pool */
extern void *g_osTaskCBArray;    /* starting address of the task pool */

/* sizeof(LosTaskCB) on ws63 liteos_v208.5.0: 108 bytes (DWARF-verified on
 * the built kernel elf). Used ONLY to bound the owner-pointer check; no
 * field is ever read at a hardcoded offset, so a future kernel that grows
 * the struct merely widens/narrows this validity window, it cannot cause a
 * misread. Re-verify with: readelf --debug-dump=info ws63-liteos-app.elf
 * | grep -A2 tagTaskCB. */
#define WDT_TASK_CB_SIZE 108u

/* Mutex control-block pool base (kernel/base/include/los_mux_pri.h:48
 * "extern LosMuxCB *g_osAllMux", liteos_v208.5.0; the ws63 prebuilt
 * libcmsis.a/libbase.a export exactly this symbol). Untyped for the same
 * reason as the task-pool externs above: a kernel that renames the symbol
 * fails the LINK (loud and safe), it can never silently mis-derive an id. */
extern void *g_osAllMux;

/* sizeof(LosMuxCB) on ws63 liteos_v208.5.0: 20 bytes = LOS_DL_LIST(8) +
 * owner ptr(4) + muxCount(2) + muxStat(1) + pad(1) + muxId(4), alignment 4.
 * Used ONLY to divide a pool pointer back into a slot index; no field is
 * ever read at a hardcoded offset. Re-verify on a kernel upgrade with:
 * readelf --debug-dump=info ws63-liteos-app.elf | grep -A12 LosMuxCB */
#define WDT_MUX_CB_SIZE 20u

/* LOSCFG_BASE_IPC_MUX_LIMIT on ws63: 60. Source of truth is the
 * BUILD-GENERATED menuconfig.h, not the kernel source-tree .config template
 * (board-proven pitfall: the template says 20, the ws63 product build
 * says 60 -- output/.../kernel/liteos/liteos_v208.5.0/menuconfig/include/
 * menuconfig.h:60). The macro is invisible to this component build (no
 * menuconfig.h on the hb command line), hence hardcoded like
 * WDT_TASK_CB_SIZE above. Re-verify on a kernel/config upgrade with:
 * grep MUX_LIMIT output/ws63/acore/ws63-liteos-app/kernel/liteos/
 * liteos_v208.5.0/menuconfig/include/menuconfig.h */
#define WDT_MUX_LIMIT 60u

#include "monitor_common.h"
#include "watchdog_report.h"

/* With CONFIG_WDT_MONITOR=0 this file compiles to an empty translation unit.
 * main.c's call site must gate on the same macro; a mismatch means not a
 * single [wdt] log line ever appears. */
#if (CONFIG_WDT_MONITOR == 1)

/* Hardware watchdog platform API (provided by hal_iot_watchdog.c). */
extern void IoTWatchDogEnable(void);
extern void IoTWatchDogKick(void);
extern void IoTWatchDogDisable(void);

/* ==================== Constants ==================== */

#define SYSTEM_MONITOR_DEFAULT_TICK        1111        /* degraded tick seed if the kernel tick reads 0 */
#define SYSTEM_MONITOR_OFFLINE_MAX_COUNT   6           /* offline threshold: strictly greater, fires on the 7th round */
#define SYSTEM_MONITOR_LOOP_DELAY_MS       5000        /* thread 1 period: 5 s */
#define SYSTEM_MONITOR_CHECK_RETRY         3           /* response-check retries */
#define SYSTEM_MONITOR_CHECK_DELAY_MS      10          /* per-retry interval: 10 ms */
#define SYSTEM_MONITOR_THREAD_DELAY_MS     100         /* settle time after thread start: 100 ms */
/* SYSTEM_MONITOR_INFO_FORMAT_LEN / SYSTEM_MONITOR_INFO_LEN live in
 * monitor_common.h (the blackbox Dump callback allocates the serializer
 * buffer there). */
#define BACK_TRACE_MAX_DEPTH               16          /* max candidate return addresses printed per backtrace */
#define STACK_SCAN_MAX_TASKS               64          /* task-table scan bound (missing ids are skipped) */

/* The heartbeat topic lives in monitor_common.h since the subscription-model
 * refactor (business code never needs it). */

/** Forward declaration: the pub/sub capability getter is defined further
 *  down; SystemMonitorAdd subscribes right after publishing the slot.
 *  MonitorSubscribeService needs no forward declaration here: it is
 *  declared in monitor_common.h (included above). */
static PubSubInterface* MonitorGetPubSub(void);

/* Detach the samgr ConsumerNode (symmetric unsubscribe, second half).
 * MonitorUnsubscribeService itself must stay a non-blocking soft-disable
 * (it runs under LOS_TaskLock in SystemMonitorRemove); the blocking samgr
 * Unsubscribe is called from here, OUTSIDE the scheduler lock. Defined
 * after MonitorUnsubscribeService; Remove calls it before that point. */
static void MonitorUnsubscribeDetach(struct MonitorService* slot);

/* ==================== Service table ==================== */

/** State of one monitored service. */
struct MonitorService {
    bool used;                        /* slot in use (Remove clears it; slots are never recycled, ids never reused) */
    unsigned int id;                  /* unique monotonic id, assigned by SystemMonitorAdd */
    char name[MONITOR_NAME_LEN];      /* registration name, for log locating only */
    bool responded;                   /* replied within the current round */
    bool sendErr;                     /* broadcast publish failed this round */
    bool everResponded;               /* has ever replied (first-packet distinction, see FaultCheck) */
    bool noFirstRespWarned;           /* the "never replied" WARN already emitted (once only) */
    bool subscribed;                  /* component-side heartbeat subscription done (Add path; retry otherwise) */
    long long tickValue;              /* tick carried by the most recent reply */
    unsigned int offLineTimes;        /* consecutive missed rounds; cleared on any reply */
    unsigned int errorCount;          /* publish-failure count (dump diagnostics only, never judged) */
    Identity identity;                /* the service's own samgr identity (dispatch target; copied at Add) */
    Consumer consumer;                /* the component-side subscriber carrying identity+Notify */
};

static struct MonitorService g_serviceTable[MONITOR_MAX_SERVICE];
static unsigned int g_nextServiceId = 1;      /* ids start at 1; 0 is reserved as the failure return value */

/* ==================== Service-table critical section (LOS_TaskLock) ==================== */

/*
 * Add/Remove may run on any task context and can race with thread 1's scans.
 * Design and limits (do not widen the use):
 *  1. Scheduler lock (LOS_TaskLock), no mutex: no sleep, no priority
 *     inversion, no deadlock. A section is only a slot search plus a few
 *     stores (microseconds) -- irrelevant to the 5 s / 2.5 s timing.
 *  2. No blocking calls and no logging inside: a formatted log line needs
 *     hundreds of bytes of stack and would stretch the section to
 *     milliseconds. All logs go after LOS_TaskUnlock().
 *  3. Readers are lock-free, relying on published writes: Add fills id/name/
 *     counters first and sets used=true as the LAST step (single-word store);
 *     Remove sets used=false as the FIRST step. Scanners always check used
 *     before reading any field, so they see either a complete slot or an
 *     empty one, never a half-built one.
 *  4. Known residual gap: tickValue is 8 bytes, moved in two halves on RV32,
 *     so a torn read is possible in theory. The worst case is one spurious
 *     "no response" round; it self-clears on the next reply and never
 *     accumulates to the threshold. Locking every reader on the 5 s hot path
 *     is not worth it.
 */

static unsigned int g_monitorLoopCount = 0;   /* rounds completed by thread 1 */
static unsigned int g_monitorStep = 0;        /* current step of thread 1 */
static bool g_publishOk = false;              /* broadcast succeeded this round (verdict skipped otherwise) */

/* Init state for ThreadInit idempotency. Three states because init creates
 * tasks/timers, which must happen OUTSIDE the scheduler lock (no scheduling
 * inside); RUNNING makes concurrent callers return without duplicating work,
 * and a failure falls back to IDLE so the caller may retry. */
enum MonitorInitState {
    MONITOR_INIT_IDLE = 0,      /* not initialized (including after a failure) */
    MONITOR_INIT_RUNNING,       /* init in progress; other callers return */
    MONITOR_INIT_DONE,          /* completed; repeated calls return */
};

static volatile unsigned int g_initState = (unsigned int)MONITOR_INIT_IDLE;

/* Response counters. The unified heartbeat callback (MonitorHeartbeatNotifyImpl)
 * only stores a tick and never logs: it runs on the SERVICE's task context
 * and business stacks can be as small as 2 KB (the old Broadcast shared task
 * was 0x800, ~656 B free), while one log line (256 B buffer + vsnprintf)
 * overflows them. Visibility is printed by thread 1 (stack
 * 0x2000) at the end of ResponCheck. */
static volatile unsigned int g_responCount = 0;     /* cumulative valid replies */
static volatile unsigned int g_responUnknown = 0;   /* cumulative unknown-id replies */

/** Thread 1 execution trace: printed together with g_monitorStep when a
 *  waterline trips, to locate the exact hang point. */
enum MonitorStep {
    MONITOR_STEP_TASK_ENTER = 1,
    MONITOR_STEP_LOOP_ENTER,
    MONITOR_STEP_SEND_REQUEST,
    MONITOR_STEP_RESPON_CHECK,
    MONITOR_STEP_FAULT_CHECK,
    MONITOR_STEP_DUMP_INFO,
    MONITOR_STEP_TRIGGER_ACTION,
    MONITOR_STEP_COUNT_ADD
};

/* ==================== Logging ==================== */

/*
 * Component log funnel. Direct paths: the LOG_E/W/I/MON_PRINT macros
 * (monitor_common.h) forward a .rodata fmt literal + integer args straight
 * to HILOG_*; the flush-time formatter resolves them correctly.
 *
 * This section implements the LOGF_* dynamic path for the call sites the
 * direct macros cannot serve ("%s" strings, "%lld" 64-bit values -- see the
 * macro comment in monitor_common.h for the two hilog_lite limitations).
 *
 * The staging buffers are static, not stack: HiLogPrintf stores the format
 * string POINTER plus the argument values in its cache and formats only at
 * flush time (drained by the hiview service task, possibly seconds later).
 * A stack buffer would dangle by then; a static ring keeps every record's
 * text alive until it is drained. Single-writer by design (the monitor
 * threads), same assumption as the timers/timers of this component.
 */
/*
 * LOGF_* implementation (declared in monitor_common.h): pre-render with
 * vsnprintf into a static ring, then hand the TEXT to HiLogPrintf with zero
 * varargs.
 *
 * Sizing (do not shrink casually): a HiLogContent record costs 14 B + 4 B
 * per arg in the hilog cache (pack(1)), so a LOGF line (0 args) costs 14 B
 * and 12 lines cost 168 B -- still under the 512 B flush watermark. The
 * ring therefore ALWAYS holds every not-yet-flushed dynamic line, however
 * many logs pile up in one burst (a fault dump is ~17 lines, direct+LOGF
 * mixed; flush drains everything before any ring slot is reused). Flush
 * itself truncates display at LOG_FMT_MAX_LEN=128 (hiview_def.h): longer
 * rendered lines are clipped there, not here (256 B keeps the text intact
 * in RAM for the blackbox-era tooling).
 */
#define LOGF_RING_SLOTS  12          /* dynamic lines kept valid until flush */
#define LOGF_LINE_SIZE   256         /* per-line cap (RAM budget; display clips at 128) */

static char g_logfRing[LOGF_RING_SLOTS][LOGF_LINE_SIZE];
static unsigned int g_logfIndex = 0;

static void MonitorLogfImpl(int level, const char* fmt, va_list args)
{
    char* buf;

    if (fmt == NULL) {
        return;
    }
    buf = g_logfRing[g_logfIndex];
    g_logfIndex = (g_logfIndex + 1u) % LOGF_RING_SLOTS;
    (void)vsnprintf(buf, LOGF_LINE_SIZE, fmt, args);

    /* Zero-argument handoff: the rendered text IS the fmt and there are no
     * varargs at all -- LogValuesFmt copies the plain text verbatim at flush
     * time and its %s -> %p rewrite can never trigger (no specifiers left;
     * a literal '%' in rendered text would be skipped, not misprinted). */
    switch (level) {
        case LOG_LEVEL_ERROR:
            HILOG_ERROR(WDT_LOG_MODULE, buf);
            break;
        case LOG_LEVEL_WARN:
            HILOG_WARN(WDT_LOG_MODULE, buf);
            break;
        case LOG_LEVEL_INFO:
        default:
            HILOG_INFO(WDT_LOG_MODULE, buf);
            break;
    }
}

void LOGF_E(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    MonitorLogfImpl(LOG_LEVEL_ERROR, fmt, args);
    va_end(args);
}

void LOGF_W(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    MonitorLogfImpl(LOG_LEVEL_WARN, fmt, args);
    va_end(args);
}

void LOGF_I(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    MonitorLogfImpl(LOG_LEVEL_INFO, fmt, args);
    va_end(args);
}

/*
 * Create a thread via the native LiteOS API; prio is the raw 0-31 value.
 *
 * CMSIS osThreadNew is NOT used: the adaptation layer only accepts priorities
 * 11~40 and maps osPriorityNormal(24) to LiteOS 15 (smaller CMSIS value ==
 * LOWER LiteOS priority), so 30 is unrepresentable and creation fails with
 * "NOT in adapt priority range". LOS_TaskCreate takes the LiteOS priority
 * directly, no mapping table needed.
 */
bool MonitorCreateTask(const char* name, void (*entry)(void*), unsigned int prio,
                       unsigned int stackSize, unsigned int* outTaskId)
{
    TSK_INIT_PARAM_S param;
    UINT32 taskId = 0xFFFFFFFFu;
    UINT32 ret;

    if ((name == NULL) || (entry == NULL) || (prio > 31u)) {
        LOGF_I("[wdt] create task %s: bad param\n", (name != NULL) ? name : "null");
        return false;
    }

    (void)memset(&param, 0, sizeof(param));
    param.pfnTaskEntry = (TSK_ENTRY_FUNC)entry;
    param.usTaskPrio = (UINT16)prio;
    param.uwStackSize = (UINT32)stackSize;
    param.pcName = (CHAR*)name;

    ret = LOS_TaskCreate(&taskId, &param);
    if (ret != LOS_OK) {
        LOGF_I("[wdt] LOS_TaskCreate(%s) failed, prio=%u stack=%u ret=0x%x\n",
               name, prio, stackSize, ret);
        return false;
    }
    if (outTaskId != NULL) {
        *outTaskId = (unsigned int)taskId;
    }
    return true;
}

/* ==================== Service table: add / remove / query ==================== */

/** Linear slot lookup by id (<=16 slots, negligible cost). NULL if missed. */
static struct MonitorService* MonitorFindService(unsigned int id)
{
    unsigned int i;

    if (id == 0) {
        return NULL;
    }
    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if ((g_serviceTable[i].used) && (g_serviceTable[i].id == id)) {
            return &g_serviceTable[i];
        }
    }
    return NULL;
}

/*
 * Number of registered services. 0 means no business service registered
 * (deliverable default). Lock-free read-only scan, safe on any context.
 */
static unsigned int MonitorUsedServiceCount(void)
{
    unsigned int i;
    unsigned int count = 0;

    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (g_serviceTable[i].used) {
            count++;
        }
    }
    return count;
}

/*
 * Consumer equality (samgr calls it inside Subscribe to prevent duplicate
 * subscriptions; each slot owns exactly one static Consumer, so a pointer
 * comparison is enough).
 */
static BOOL MonitorConsumerEqual(const Consumer* current, const Consumer* other)
{
    return (BOOL)(current == other);
}

/*
 * Internal reply handler: the body of the old public SystemMonitorResponseAction
 * (kept as an internal function per the reviewer's design: the unified
 * callback calls it directly). Store the tick in the slot + bump the reply
 * counter; unknown slots count separately. The `responded` flag is NOT set
 * here on purpose: thread 1 derives it per round by comparing tickValue
 * against the CURRENT round's tick (clear-race and stale-message immune;
 * see SystemMonitorResponCheck). No logging, ever: runs on the service's
 * task context (stacks down to 2 KB).
 *
 * @param slot the target slot (may have been removed: counted as unknown)
 * @param tick the tick carried by the heartbeat message
 */
static void MonitorResponseActionInternal(struct MonitorService* slot, long long tick)
{
    LOS_TaskLock();
    if (slot->used) {
        slot->tickValue = tick;     /* store the tick only; never touch errorCount */
        g_responCount++;
    } else {
        g_responUnknown++;
    }
    LOS_TaskUnlock();
}

/*
 * Unified heartbeat callback (see monitor_common.h for the contract).
 * Runs on the SERVICE's own task (the slot consumer carries its identity):
 * reverse-lookup the slot from the embedded consumer, then hand the reply
 * to the internal action. No logging, ever.
 */
static void MonitorHeartbeatNotifyImpl(Consumer* consumer, const Topic* topic, const Request* origin)
{
    struct MonitorService* slot;
    long long tick = 0;

    if ((consumer == NULL) || (origin == NULL) || (origin->data == NULL) ||
        (origin->len < (int16)sizeof(tick))) {
        return;
    }
    (void)topic;

    /* consumer is embedded in its slot: CONTAINING_RECORD style reverse
     * lookup (offsetof). A slot removed between the dispatch and this call
     * is dropped as unknown by the internal action. */
    slot = (struct MonitorService*)((char*)consumer - offsetof(struct MonitorService, consumer));
    (void)memcpy(&tick, origin->data, sizeof(tick));

    MonitorResponseActionInternal(slot, tick);
}

unsigned int SystemMonitorAdd(const char* name, const Identity* identity)
{
    unsigned int i;
    unsigned int newId = 0;
    struct MonitorService* slot = NULL;
    PubSubInterface* pubSub;

    if ((name == NULL) || (identity == NULL) || (identity->queueId == NULL)) {
        LOG_E("[wdt] SystemMonitorAdd: bad argument (name/identity null or queueId null)\n");
        return 0;
    }

    /* Find a free slot, fill the fields, set used LAST (published write),
     * all under the scheduler lock; logs stay after unlock (see the
     * critical-section notes above). The identity is copied (the samgr
     * OnInitialize Identity is by value) and the embedded Consumer is wired
     * to it inside the same section, so the slot publishes complete. */
    LOS_TaskLock();
    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            slot = &g_serviceTable[i];
            break;
        }
    }
    if (slot != NULL) {
        (void)memset(slot, 0, sizeof(*slot));      /* zero the whole slot: no stale reuse */
        slot->id = g_nextServiceId++;              /* ids are monotonic, never reused */
        (void)strncpy(slot->name, name, MONITOR_NAME_LEN - 1);
        slot->name[MONITOR_NAME_LEN - 1] = '\0';
        slot->identity = *identity;
        slot->consumer.identity = &slot->identity;
        slot->consumer.Notify = MonitorHeartbeatNotifyImpl;
        slot->consumer.Equal = MonitorConsumerEqual;
        slot->used = true;                         /* must be the last step: publish */
        newId = slot->id;
    }
    LOS_TaskUnlock();

    if (newId == 0u) {
        LOGF_E("[wdt] SystemMonitorAdd(\"%s\") failed: table full (%d)\n",
               name, MONITOR_MAX_SERVICE);
        return 0;
    }
    LOGF_I("[wdt] service \"%s\" registered, id=%u\n", name, newId);

    /* Subscribe on the service's behalf, right after publishing the slot.
     * samgr may still be down here (init-time Add): MonitorSubscribeService
     * then leaves subscribed=false and thread 1 retries every round. */
    pubSub = MonitorGetPubSub();
    (void)MonitorSubscribeService(slot, pubSub);
    return newId;
}

unsigned int SystemMonitorRemove(unsigned int id)
{
    struct MonitorService* slot;
    char name[MONITOR_NAME_LEN] = {0};

    /* Set used=false FIRST (un-publish: scanners stop seeing the slot at
     * once; Notify also drops messages for used==false slots); then disable
     * the consumer (identity=NULL makes samgr skip this consumer and the
     * dispatch falls through). The fields stay dirty, the next Add memsets
     * the whole slot. The name is copied out for the post-unlock log. */
    LOS_TaskLock();
    slot = MonitorFindService(id);
    if (slot != NULL) {
        (void)strncpy(name, slot->name, MONITOR_NAME_LEN - 1);
        name[MONITOR_NAME_LEN - 1] = '\0';
        slot->used = false;
        (void)MonitorUnsubscribeService(slot);
    }
    LOS_TaskUnlock();

    if (slot == NULL) {
        LOG_W("[wdt] SystemMonitorRemove(%u): id not found\n", id);
        return 1;
    }
    /* Detach the samgr ConsumerNode AFTER the scheduler lock: samgr
     * Unsubscribe takes the feature mutex (osMutexAcquire osWaitForever),
     * a BLOCKING call -- running it under LOS_TaskLock would deadlock
     * against a lower-prio mutex holder (e.g. thread 1 mid-publish) that
     * can never be scheduled to release. Soft-disable above already
     * stopped the dispatch; this only reclaims the stale list node so a
     * later Add re-subscribes cleanly (no EC_ALREADY_SUBSCRIBED poison).
     * Review pass 12-28: first draft called this inside LOS_TaskLock --
     * caught and moved out. */
    (void)MonitorUnsubscribeDetach(slot);
    LOGF_I("[wdt] service \"%s\"(id=%u) removed\n", name, id);
    return 0;
}

/* ==================== Internal: subscription (Add/Remove helpers) ==================== */

bool MonitorSubscribeService(struct MonitorService* slot, PubSubInterface* pubSub)
{
    Topic topic = (Topic)MONITOR_BROADCAST_TOPIC;
    int ret;

    if ((slot == NULL) || (!slot->used)) {
        return false;
    }
    if (slot->subscribed) {
        return true;
    }
    if ((pubSub == NULL) || (pubSub->subscriber.AddTopic == NULL) ||
        (pubSub->subscriber.Subscribe == NULL)) {
        return false;   /* samgr not up yet: thread 1 retries next round */
    }

    /* AddTopic failing is not fatal: EC_ALREADY_ADDED just means the topic
     * already exists, Subscribe can still succeed. */
    ret = pubSub->subscriber.AddTopic((IUnknown*)pubSub, &topic);
    if (ret != EC_SUCCESS) {
        LOGF_I("[wdt] service %s AddTopic ret=%d, continue to Subscribe\n", slot->name, ret);
    }
    ret = pubSub->subscriber.Subscribe((IUnknown*)pubSub, &topic, &slot->consumer);
    if ((ret != EC_SUCCESS) && (ret != EC_ALREADY_SUBSCRIBED)) {
        /* Not fatal: thread 1 retries every round (subscribe retry below).
         * ALREADY_SUBSCRIBED is treated as subscribed per the header con-
         * tract ("true subscribed (or already subscribed)"): it can only
         * happen when a stale ConsumerNode for this same static consumer
         * survived a Remove from the pre-symmetric-unsubscribe firmware --
         * the relation then still points at the live consumer, which is
         * exactly the subscribed state. */
        return false;
    }
    slot->subscribed = true;
    if (ret == EC_ALREADY_SUBSCRIBED) {
        LOGF_I("[wdt] service %s(id=%u) already subscribed (stale relation reused)\n",
               slot->name, slot->id);
        return true;
    }
    LOGF_I("[wdt] service %s(id=%u) subscribed (component-side)\n", slot->name, slot->id);
    return true;
}

bool MonitorUnsubscribeService(struct MonitorService* slot)
{
    /* Soft-disable ONLY, safe under LOS_TaskLock (no blocking call): used/
     * subscribed/identity cleared so dispatch stops immediately. The samgr
     * ConsumerNode detach lives in MonitorUnsubscribeDetach (called from
     * SystemMonitorRemove AFTER LOS_TaskUnlock) -- see its comment for why
     * the detach must never run under the scheduler lock. */
    if (slot == NULL) {
        return false;
    }
    slot->subscribed = false;
    slot->consumer.identity = NULL;
    return true;
}

static void MonitorUnsubscribeDetach(struct MonitorService* slot)
{
    /* Symmetric-unsubscribe second half (review verdict 12-26): Subscribe
     * mallocs a ConsumerNode into the topic relation, so Remove must call
     * the samgr Unsubscribe to detach that node -- otherwise the next Add
     * re-uses the SAME static consumer address, the samgr Equal() check
     * hits the stale node and returns EC_ALREADY_SUBSCRIBED, and Mon-
     * itorSubscribeService (EC_SUCCESS-only, pre-fix) would leave sub-
     * scribed=false FOREVER. samgr frees its OWN node and never touches
     * the consumer itself, so detaching the static consumer is safe. The
     * caller invokes this OUTSIDE LOS_TaskLock (blocking mutex inside the
     * scheduler lock = deadlock; soft-disable already stopped dispatch,
     * this is pure node reclamation). */
    PubSubInterface* pubSub = MonitorGetPubSub();
    if ((pubSub != NULL) && (pubSub->subscriber.Unsubscribe != NULL)) {
        Topic topic = (Topic)MONITOR_BROADCAST_TOPIC;
        (void)pubSub->subscriber.Unsubscribe((IUnknown*)pubSub, &topic,
                                             &slot->consumer);
    }
}

/* ==================== Thread 1 internals: dump / verdict / broadcast ==================== */

/** Log every service's offline/error counters ahead of the fault dump. */
static void SystemMonitorDumpInfo(void)
{
    unsigned int i;

    g_monitorStep = MONITOR_STEP_DUMP_INFO;
    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        LOGF_E("[wdt] service %s(id=%u) offLineTimes:%u errorCount:%u everResp:%u\n",
               g_serviceTable[i].name, g_serviceTable[i].id,
               g_serviceTable[i].offLineTimes, g_serviceTable[i].errorCount,
               (unsigned int)g_serviceTable[i].everResponded);
    }
}

/** Serialize all services into buff ("%x:%x:%x;") for the fault-time info
 *  line printed by the verdict path (declared in monitor_common.h). */
void SystemMonitorGetInfo(char* buff, int len)
{
    unsigned int i;
    int localLen = 0;
    int count;

    if ((buff == NULL) || (len < SYSTEM_MONITOR_INFO_LEN)) {
        return;
    }
    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        count = snprintf(buff + localLen, (size_t)(len - localLen), "%x:%x:%x;",
                         g_serviceTable[i].id, g_serviceTable[i].offLineTimes,
                         g_serviceTable[i].errorCount);
        if ((count < 0) || (count >= (len - localLen))) {
            return;
        }
        localLen += count;
    }
}

/** True when every monitored service replied; sendErr-marked ones are
 *  excluded from the verdict (a failed publish is not a missing reply). */
static bool SystemMonitorAllResponed(void)
{
    unsigned int i;

    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        if (g_serviceTable[i].sendErr) {
            continue;
        }
        if (!g_serviceTable[i].responded) {
            return false;
        }
    }
    return true;
}

/*
 * Response check (after the 5 s main delay): up to 3 retries x 10 ms to
 * collect replies, then update the offline counters.
 * @note A reply matches by exact tick equality, so a late reply from the
 *       previous round can never pollute this one.
 */
static void SystemMonitorResponCheck(long long tick)
{
    unsigned int i;
    unsigned int usedCount = 0;
    unsigned int okCount = 0;
    int retry;

    g_monitorStep = MONITOR_STEP_RESPON_CHECK;
    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        g_serviceTable[i].responded = false;
    }

    for (retry = 0; retry < SYSTEM_MONITOR_CHECK_RETRY; retry++) {
        (void)osDelay(MonitorMsToTicks(SYSTEM_MONITOR_CHECK_DELAY_MS));
        for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
            if ((!g_serviceTable[i].used) || g_serviceTable[i].sendErr || g_serviceTable[i].responded) {
                continue;
            }
            if (g_serviceTable[i].tickValue == tick) {
                g_serviceTable[i].responded = true;
            } else if (retry == (SYSTEM_MONITOR_CHECK_RETRY - 1)) {
                /* Log once, on the final retry only -- not 3x per round.
                 * LOGF: two %lld values (HiLogPrintf harvests varargs as
                 * uint32; long long would truncate and shift all slots). */
                LOGF_I("[wdt] service %s no respon: tickValue=%lld expect=%lld\n",
                       g_serviceTable[i].name, g_serviceTable[i].tickValue, tick);
            }
        }
        if (SystemMonitorAllResponed()) {
            break;
        }
    }

    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        usedCount++;
        if (g_serviceTable[i].sendErr) {
            continue;
        }
        if (!g_serviceTable[i].responded) {
            /* Counted regardless of first-packet state: the field means
             * "consecutive missed rounds" and is diagnostic; whether it
             * triggers a fault is decided by SystemServiceFaultCheck. */
            g_serviceTable[i].offLineTimes += 1;
        } else {
            g_serviceTable[i].offLineTimes = 0;
            g_serviceTable[i].everResponded = true;   /* first packet in: offline counting starts from here */
            okCount++;
        }
    }

    /* Reply visibility lives here: the unified callback (MonitorHeartbeatNotifyImpl)
     * runs on the service's task context (possibly a 2 KB stack) and must not
     * log. ok = responded / used = registered; total/dropped are cumulative
     * reply and unknown-id counts. Skipped when the table is empty
     * (deliverable default; otherwise one ok=0/0 line every 5 s). */
    if (usedCount > 0u) {
        LOG_I("[wdt] respon: ok=%u/%u total=%u dropped=%u\n",
              okCount, usedCount, g_responCount, g_responUnknown);
    }
}

/*
 * Fault verdict.
 * @return false = fault found; true = all healthy (inverted on purpose; the
 *         caller writes `== false` to trigger).
 *
 * @note First-packet distinction: with runtime Add supported, a service can
 *       be registered without ever subscribing to the heartbeat topic.
 *       Judging it by offLineTimes alone would reset the whole device 7
 *       rounds (35 s) after such a registration -- "plug-in = reset" -- and
 *       the field would misread it as a kernel or monitor bug. Therefore:
 *         - everResponded == false: "registered but not wired up" (an
 *           integration issue, not a hang) -> warn once, keep counting for
 *           diagnosis, NO reset;
 *         - everResponded == true : was responding, then went silent -> a
 *           real service hang -> dump + soft-dog reset per threshold.
 *       Trade-off: a service dead from boot (never a single reply) is only
 *       exposed by the WARN above -- accepted over "plug-in = reset".
 *
 * @note Publish failures only bump errorCount for the dump, never judged:
 *       a failed publish is a subscription-relation problem (samgr Publish
 *       returns FALSE when nobody subscribed), not a service hang.
 */
static bool SystemServiceFaultCheck(void)
{
    unsigned int i;

    g_monitorStep = MONITOR_STEP_FAULT_CHECK;
    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        if (g_serviceTable[i].offLineTimes > SYSTEM_MONITOR_OFFLINE_MAX_COUNT) {
            if (!g_serviceTable[i].everResponded) {
                /* Never a first packet: warn once, no reset (see above). */
                if (!g_serviceTable[i].noFirstRespWarned) {
                    g_serviceTable[i].noFirstRespWarned = true;
                    LOGF_W("[wdt] service %s(id=%u) never responded yet: %u rounds, "
                           "check its heartbeat subscribe (not treated as offline)\n",
                           g_serviceTable[i].name, g_serviceTable[i].id,
                           g_serviceTable[i].offLineTimes);
                }
                continue;
            }
            LOGF_E("[wdt] service %s offLine too many: %u\n",
                   g_serviceTable[i].name, g_serviceTable[i].offLineTimes);
            return false;
        }
    }
    return true;
}

/* ==================== Scene dump ==================== */

/* .text boundaries from the linker script (__text_begin__/__text_end__ in
 * the ws63_liteos_app linker.prelds). A fixed address range must NOT be used:
 * stack fill patterns (e.g. 0x20202020) would land inside it and get printed
 * as "code", while real return addresses (0x0036xxxx) would be filtered out. */
extern char __text_begin__[];
extern char __text_end__[];

/** True if the value looks like a code address; rv32imfc allows 2-byte
 *  compressed instructions, so only odd values are rejected. */
static bool MonitorIsCodeAddr(UINTPTR val)
{
    if (val == 0) {
        return false;
    }
    if ((val & 0x1u) != 0) {
        return false;
    }
    return ((val >= (UINTPTR)__text_begin__) && (val < (UINTPTR)__text_end__));
}

/*
 * Print a stack backtrace for one task.
 * @param taskId task to dump (first waterline zeroer, or mutex holder/waiter)
 * @note Scan start (uwSP) and bound (uwTopOfStack) come from LOS_TaskInfoGet.
 */
void DumpTaskBackTrace(unsigned int taskId)
{
    TSK_INFO_S info;
    UINTPTR sp;
    UINTPTR end;
    int depth = 0;

    if (LOS_TaskInfoGet((UINT32)taskId, &info) != LOS_OK) {
        LOG_W("[wdt] task %u: LOS_TaskInfoGet failed\n", taskId);
        return;
    }
    LOGF_E("[wdt] task:%s(id=%u prio=%u status=0x%04x) backtrace\n",
           info.acName, taskId, (unsigned int)info.usTaskPrio, (unsigned int)info.usTaskStatus);
    /* Two lines instead of one: the line below has 7 args but the hilog
     * FUN_ARG_NUM counter caps at 6 (LOG_MULTI_PARA_MAX) -- a 7th arg would
     * never be harvested (the trailing "ovf=%d" would print nothing). */
    LOG_E("[wdt] stack sp=0x%08x top=0x%08x bottom=0x%08x size=%u used=%u peak=%u\n",
          (unsigned int)info.uwSP, (unsigned int)info.uwTopOfStack,
          (unsigned int)info.uwBottomOfStack, (unsigned int)info.uwStackSize,
          (unsigned int)info.uwCurrUsed, (unsigned int)info.uwPeakUsed);
    LOG_E("[wdt] stack ovf=%d\n", (int)info.bOvf);

    /* Scan range = [uwTopOfStack, uwTopOfStack + uwStackSize).
     * CAREFUL: on this kernel uwTopOfStack is the LOW-address end of the
     * stack, not the usual high "top": with sp=0xa4bb90, top=0xa49d30 and
     * size=8192, (top+size)-sp == used == 416. Treating top as the scan
     * upper bound makes sp>top look invalid and prints zero frames. */
    sp = info.uwSP;
    end = info.uwTopOfStack + info.uwStackSize;
    if ((info.uwStackSize == 0) || (sp < info.uwTopOfStack) || (sp >= end)) {
        LOG_W("[wdt] task %u: invalid stack range (sp=0x%08x top=0x%08x bottom=0x%08x size=%u)\n",
              taskId, (unsigned int)sp, (unsigned int)info.uwTopOfStack,
              (unsigned int)info.uwBottomOfStack, (unsigned int)info.uwStackSize);
        return;
    }
    while ((sp < end) && (depth < BACK_TRACE_MAX_DEPTH)) {
        UINTPTR val = *(volatile UINTPTR*)sp;
        if (MonitorIsCodeAddr(val)) {
            LOG_E("[wdt]   #%02d 0x%08x\n", depth, (unsigned int)val);
            depth++;
        }
        sp += sizeof(UINTPTR);
    }
    if (depth == 0) {
        LOG_W("[wdt] task %u: no candidate return address in [sp, top+size)\n", taskId);
    }
}

/*
 * Derive the reference-style mutexId (pool slot index [0, WDT_MUX_LIMIT))
 * from the mutex pointer recorded in the TCB. Pure pointer arithmetic on
 * two exported kernel symbols -- no kernel-private field is read, keeping
 * the component's no-private-struct policy intact. Returns -1u when the
 * pointer is outside the mutex pool (garbage or a future non-pool mutex),
 * which the caller prints as-is instead of a slot number.
 */
static unsigned int WdtMuxPtrToId(const void *muxPtr)
{
    UINTPTR base = (UINTPTR)g_osAllMux;
    UINTPTR ptr = (UINTPTR)muxPtr;
    UINTPTR off;

    if ((base == 0) || (ptr < base) ||
        (ptr >= base + WDT_MUX_LIMIT * WDT_MUX_CB_SIZE)) {
        return (unsigned int)-1;
    }
    off = ptr - base;
    /* The slot stride must divide the offset exactly; otherwise the struct
     * layout assumption is wrong on this kernel -- refuse to guess. */
    if ((off % WDT_MUX_CB_SIZE) != 0) {
        return (unsigned int)-1;
    }
    return (unsigned int)(off / WDT_MUX_CB_SIZE);
}

/*
 * Print mutex-related info.
 * @note The task table is scanned for tasks associated with any mutex
 *       (pTaskMux != NULL: LiteOS records the mutex a task is pend-blocked
 *       on). The OWNER of each mutex is resolved through the CMSIS-RTOS2
 *       osMutexGetOwner() adapter (ws63 cmsis_liteos2.c: it reads
 *       LosMuxCB.owner under LOS_IntLock) -- an official API. The mutexId
 *       slot number is derived by WdtMuxPtrToId() from the exported pool
 *       base symbol plus two compile-time constants (WDT_MUX_CB_SIZE /
 *       WDT_MUX_LIMIT): pointer arithmetic only, no kernel-private field
 *       is ever read. The owner TCB pointer
 *       is validated against the kernel task pool bounds [g_osTaskCBArray,
 *       g_osTaskCBArray + g_taskMaxNum) before any dereference: on a corrupted
 *       heap the pointer can be garbage, and a blind osThreadGetName() on it
 *       could hard-fault inside the evidence-gathering path. An out-of-pool
 *       owner is reported as its own line instead.
 */
void DumpMutexInfo(void)
{
    TSK_INFO_S info;
    unsigned int id;
    unsigned int count = 0;

    LOG_E("[wdt] mutexInfo:\n");
    for (id = 0; id < STACK_SCAN_MAX_TASKS; id++) {
        if (LOS_TaskInfoGet((UINT32)id, &info) != LOS_OK) {
            continue;
        }
        if (info.pTaskMux == NULL) {
            continue;
        }
        count++;
        /* Reference-code format keywords kept searchable: "mutexId:<id>",
         * "pendTask:<name>" / "owner:<name>" (the interface person greps
         * these). The pointer dump stays on the line for raw-address
         * correlation with crash logs. */
        unsigned int muxId = WdtMuxPtrToId(info.pTaskMux);
        if (muxId == (unsigned int)-1) {
            LOGF_E("[wdt] mutex task=%s(id=%u prio=%u status=0x%04x mux=0x%08x)\n",
                   info.acName, id, (unsigned int)info.usTaskPrio,
                   (unsigned int)info.usTaskStatus,
                   (unsigned int)(UINTPTR)info.pTaskMux);
        } else {
            LOGF_E("[wdt] mutexId:%u pendTask:%s (id=%u prio=%u status=0x%04x mux=0x%08x)\n",
                   muxId, info.acName, id, (unsigned int)info.usTaskPrio,
                   (unsigned int)info.usTaskStatus,
                   (unsigned int)(UINTPTR)info.pTaskMux);
        }
        /* Backtrace each mutex-associated task; output scales with the
         * (usually 0~3) associated tasks only, never floods the log. */
        DumpTaskBackTrace(id);

        /* Resolve and report the OWNER of the mutex this task waits on.
         * Runs in WdtTask (task context) -- osMutexGetOwner returns NULL in
         * interrupt context, which cannot happen here. */
        void *owner = osMutexGetOwner((osMutexId_t)info.pTaskMux);
        if (owner == NULL) {
            /* Waiter(s) exist but nobody owns the lock: half-released or
             * corrupted mutex state -- itself a diagnostic finding. */
            /* LOG_E forbids %s (LogValuesFmt rewrites it to %p), so the
             * slot number goes out as %u, or 0xFFFFFFFF when underivable. */
            LOG_E("[wdt] mutexId:%u owner:none (mux=0x%08x has waiters but no owner)\n",
                  muxId, (unsigned int)(UINTPTR)info.pTaskMux);
            continue;
        }
        /* Bounds-check the owner TCB against the kernel task pool before
         * dereferencing anything from it (fault path must not double-fault).
         * Untyped on purpose: no kernel-private struct is read directly. */
        if (((UINTPTR)owner < (UINTPTR)g_osTaskCBArray) ||
            ((UINTPTR)owner >= (UINTPTR)((char *)g_osTaskCBArray +
            g_taskMaxNum * WDT_TASK_CB_SIZE)) ) {
            LOG_E("[wdt] mutexId:%u owner=INVALID (ptr=0x%08x outside task pool "
                  "[0x%08x,+%u cb)\n",
                  muxId, (unsigned int)(UINTPTR)owner,
                  (unsigned int)(UINTPTR)g_osTaskCBArray, g_taskMaxNum);
            continue;
        }
        /* Owner name through the public CMSIS API only. NO direct field
         * reads from the TCB: the taskId needed by DumpTaskBackTrace is
         * recovered by matching the name against the task table (safe on
         * this kernel: osThreadGetName reads TCB->taskName, a pointer that
         * stays valid for the task's lifetime). */
        const char *ownerName = osThreadGetName((osThreadId_t)owner);
        if ((ownerName == NULL) || (ownerName[0] == '\0')) {
            LOG_E("[wdt] mutexId:%u owner=UNKNOWN (in pool, osThreadGetName "
                  "returned no name, ptr=0x%08x)\n",
                  muxId, (unsigned int)(UINTPTR)owner);
            continue;
        }
        /* Match by name against the task table to get the id for the
         * backtrace. Same-name tasks would be ambiguous in theory; in the
         * fault dump context the (name,id) pair printed by LOS_TaskInfoGet
         * still gives the interface person a unique lead. */
        unsigned int ownerFound = 0;
        for (unsigned int j = 0; j < STACK_SCAN_MAX_TASKS; j++) {
            TSK_INFO_S oinfo;
            if (LOS_TaskInfoGet(j, &oinfo) != LOS_OK) {
                continue;
            }
            if (strncmp(oinfo.acName, ownerName, sizeof(oinfo.acName)) == 0) {
                if (muxId == (unsigned int)-1) {
                    LOGF_E("[wdt] mutex owner=%s(id=%u prio=%u status=0x%04x)\n",
                           oinfo.acName, j, (unsigned int)oinfo.usTaskPrio,
                           (unsigned int)oinfo.usTaskStatus);
                } else {
                    LOGF_E("[wdt] mutexId:%u owner:%s (id=%u prio=%u status=0x%04x)\n",
                           muxId, oinfo.acName, j,
                           (unsigned int)oinfo.usTaskPrio,
                           (unsigned int)oinfo.usTaskStatus);
                }
                DumpTaskBackTrace(j);
                ownerFound = 1;
                break;
            }
        }
        if (!ownerFound) {
            /* LOGF_E not LOG_E: %s is forbidden in the direct macros
             * (LogValuesFmt rewrites it to %p and the name prints as a
             * raw pointer). */
            LOGF_E("[wdt] mutexId:%u owner=%s (in pool, not found in task-table "
                   "scan -- likely exiting/exited)\n", muxId, ownerName);
        }
    }
    if (count == 0) {
        LOG_E("[wdt] mutex: no task is holding or waiting a mutex\n");
    } else {
        LOG_E("[wdt] mutex summary: %u task(s) associated with a mutex\n", count);
    }
}

/*
 * Fault action: dump scene -> serialize service info -> forced coredump reset
 * (soft dog).
 * @note ASSERT(0) is not used (its behavior on ws63 is unverified). Writing
 *       an illegal address enters the kernel exception path
 *       (do_hard_fault_handler), which prints exception/mcause, registers,
 *       the task table and stack info, then resets. WdtStopFeed() runs first
 *       so the hw watchdog still fires if the exception somehow doesn't.
 */
static void SystemMonitorTriggerAction(void)
{
    char info[SYSTEM_MONITOR_INFO_LEN] = {0};

    g_monitorStep = MONITOR_STEP_TRIGGER_ACTION;
    LOG_E("[wdt] ==== monitor trigger action ====\n");
    DumpMutexInfo();
    SystemMonitorGetInfo(info, (int)sizeof(info));
    LOGF_E("[wdt] service info: %s\n", info);
    LOG_E("[wdt] step=%u loopCount=%u window=%ums\n",
          g_monitorStep, g_monitorLoopCount, MONITOR_WINDOW_MS);

    WdtStopFeed();   /* fallback: hw watchdog still resets if the exception doesn't fire */
    MonitorTriggerCoredump("service offline");
    while (1) {
        (void)osDelay(MonitorMsToTicks(1000));
    }
}

/** Publish failed: errorCount+1 and sendErr on every service (verdict then
 *  skipped for the round). */
static void SystemSetMonitorErrCount(void)
{
    unsigned int i;

    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        g_serviceTable[i].errorCount++;
        g_serviceTable[i].sendErr = true;
    }
}

/** Publish succeeded: clear errorCount and sendErr on every service. */
static void SystemClearMonitorErrCount(void)
{
    unsigned int i;

    for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
        if (!g_serviceTable[i].used) {
            continue;
        }
        g_serviceTable[i].errorCount = 0;
        g_serviceTable[i].sendErr = false;
    }
}

/* ==================== Broadcast (bes BroadcastApi -> samgr_lite publish) ==================== */

/*
 * Get the samgr pub/sub capability handle; NULL when unavailable.
 * @note Failures are never cached: samgr may not be up yet when main starts
 *       this component, and later rounds must be able to acquire it.
 */
static PubSubInterface* MonitorGetPubSub(void)
{
    static PubSubInterface* s_pubSub = NULL;
    static bool s_announced = false;
    static unsigned int s_diag = 0;
    SamgrLite* samgr;
    IUnknown* api;

    if (s_pubSub != NULL) {
        return s_pubSub;
    }

    samgr = SAMGR_GetInstance();
    if (samgr == NULL) {
        if (s_diag < 3u) {
            s_diag++;
            MON_PRINT("[wdt] diag1: SAMGR_GetInstance() returned null\n");
        }
        return NULL;
    }

    /* The broadcast API is registered under a FEATURE, not as the default
     * API: pub_sub_feature.c ->
     *   RegisterFeatureApi(BROADCAST_SERVICE, PUB_SUB_FEATURE, api)
     * while GetDefaultFeatureApi walks GetFeatureApi(service, NULL) and keeps
     * returning NULL (observed: NULL for 30+ s). Try the exact feature name
     * first, then fall back to the default path. */
    api = NULL;
    if (samgr->GetFeatureApi != NULL) {
        api = samgr->GetFeatureApi(BROADCAST_SERVICE, PUB_SUB_FEATURE);
    }
    if (api == NULL) {
        api = samgr->GetDefaultFeatureApi(BROADCAST_SERVICE);
    }
    if (api == NULL) {
        if (s_diag < 3u) {
            s_diag++;
            LOGF_I("[wdt] diag2: no feature api for service \"%s\"\n", BROADCAST_SERVICE);
        }
        return NULL;
    }

    if ((api->QueryInterface == NULL) ||
        (api->QueryInterface(api, DEFAULT_VERSION, (void**)&s_pubSub) != EC_SUCCESS)) {
        s_pubSub = NULL;
        if (s_diag < 3u) {
            s_diag++;
            MON_PRINT("[wdt] diag3: QueryInterface to PubSubInterface failed\n");
        }
        return NULL;
    }
    if (!s_announced) {
        s_announced = true;
        /* Printed once, on first acquisition -- later rounds reuse silently. */
        MON_PRINT("[wdt] broadcast api acquired, service monitoring active\n");
    }
    return s_pubSub;
}

/** Publish outcome: ok / publish failed / capability unavailable. */
typedef enum {
    MONITOR_PUB_OK = 0,
    MONITOR_PUB_FAIL,
    MONITOR_PUB_UNAVAILABLE
} MonitorPubResult;

/** Publish this round's tick (8-byte payload) to MONITOR_BROADCAST_TOPIC. */
static MonitorPubResult MonitorPublishTick(long long tick)
{
    PubSubInterface* pubSub = MonitorGetPubSub();
    Topic topic = (Topic)MONITOR_BROADCAST_TOPIC;

    /* Subscription-model: make sure every registered service is subscribed
     * before publishing (SystemMonitorAdd retries here when samgr was down
     * at Add time). A slot whose subscribe-pending persists does not block
     * the others; Publish returns FALSE while NOBODY is subscribed. */
    {
        unsigned int i;
        for (i = 0; i < MONITOR_MAX_SERVICE; i++) {
            if (g_serviceTable[i].used && !g_serviceTable[i].subscribed) {
                (void)MonitorSubscribeService(&g_serviceTable[i], pubSub);
            }
        }
    }

    if ((pubSub == NULL) || (pubSub->provider.Publish == NULL)) {
        return MONITOR_PUB_UNAVAILABLE;
    }
    /* INHERIT_IUNKNOWN expands the three vtable pointers inline -- the struct
     * has no iUnknown member; cast the struct itself to IUnknown*. */
    if (pubSub->provider.Publish((IUnknown*)pubSub, &topic, (uint8*)&tick, (int16)sizeof(tick))) {
        return MONITOR_PUB_OK;
    }
    return MONITOR_PUB_FAIL;
}

/*
 * Broadcast this round's heartbeat.
 * @note When the capability is unavailable (samgr not up yet): no counting,
 *       no verdict -- otherwise every service would be judged offline over a
 *       "broadcast not ready" problem and the device would reset after 7
 *       rounds on a non-issue.
 */
static void SystemSendRequestToService(long long msgValue)
{
    MonitorPubResult ret;

    g_monitorStep = MONITOR_STEP_SEND_REQUEST;
    ret = MonitorPublishTick(msgValue);
    if (ret == MONITOR_PUB_OK) {
        g_publishOk = true;
        SystemClearMonitorErrCount();
    } else if (ret == MONITOR_PUB_FAIL) {
        g_publishOk = false;
        /* Publish returns FALSE exactly when the topic has no subscriber
         * (samgr_lite pub_sub_implement.c: relation == NULL -> FALSE).
         * Deliverable default: no business service registered -> the topic is
         * always unsubscribed -> one ERROR line every 5 s would read as a
         * fault. Only "registered yet unpublishable" (typically a missing
         * AddTopic/Subscribe) is a real problem, so gate the log on that. */
        if (MonitorUsedServiceCount() > 0u) {
            LOG_E("[wdt] publish heartbeat failed\n");
        }
        SystemSetMonitorErrCount();
    } else {
        g_publishOk = false;
        LOG_E("[wdt] broadcast unavailable, skip this round\n");
    }
}

/* ==================== Thread 1 body ==================== */

/*
 * Thread 1 body (sysMonTask, prio 10, 5 s period).
 *
 * One round: take tick -> broadcast -> sleep 5 s -> response check (3x10 ms)
 * -> fault verdict -> (on fault: dump + stop feed) -> reset waterline 0 ->
 * round++.
 *
 * tick is the millisecond count (not seconds) so every round has a unique
 * tick and same-second rounds cannot double-match.
 */
static void SystemMonitorTask(void* arg)
{
    long long msgValue;
    long long localTick = SYSTEM_MONITOR_DEFAULT_TICK;

    (void)arg;
    g_monitorStep = MONITOR_STEP_TASK_ENTER;
    PrioritySet(MONITOR_THREAD_PRIO);
    (void)osDelay(MonitorMsToTicks(SYSTEM_MONITOR_THREAD_DELAY_MS));
    MON_PRINT("[wdt] sysMonTask running\n");
    LOG_I("[wdt] system service monitor thread is boot up\n");

    while (true) {
        g_monitorStep = MONITOR_STEP_LOOP_ENTER;
        msgValue = (long long)osKernelGetTickCount();
        if (msgValue == 0) {
            msgValue = localTick++;
        }
        SystemSendRequestToService(msgValue);
        (void)osDelay(MonitorMsToTicks(SYSTEM_MONITOR_LOOP_DELAY_MS));

        if (g_publishOk) {
            SystemMonitorResponCheck(msgValue);
            if (SystemServiceFaultCheck() == false) {
                SystemMonitorDumpInfo();
                SystemMonitorTriggerAction();    /* never returns */
                break;
            }
        }


        WaterLineReset((void*)(uintptr_t)MONITOR_WATER_LINE);
        g_monitorStep = MONITOR_STEP_COUNT_ADD;
        g_monitorLoopCount++;
        /* NO per-round log here (log-slimming): 12 lines/minute of noise.
         * The round counter is visible in the 60 s `alive loop=` line below;
         * per-round reply health is in `respon: ok=x/y` (only when services
         * are registered). */

        /* Liveness line every 12 rounds (60 s): thread 1 alive, and
         * publishOk=1 means real service monitoring is active. */
        if ((g_monitorLoopCount % 12u) == 0u) {
            MON_PRINT("[wdt] alive loop=%u publishOk=%d\n",
                      g_monitorLoopCount, (int)g_publishOk);
        }
    }
}

unsigned int SystemMonitorGetLoopCount(void)
{
    return g_monitorLoopCount;
}

unsigned int SystemMonitorGetStep(void)
{
    return g_monitorStep;
}

/*
 * Start both threads and the three waterlines.
 * @note Order: thread 1 -> waterlines -> thread 2. Broadcast readiness is not
 *       required here: thread 1 retries every round and skips the verdict
 *       (no counting, no false offline) until samgr comes up.
 */
static bool MonitorDoStart(void)
{
    unsigned int taskId = 0xFFFFFFFFu;

    IoTWatchDogEnable();   /* enable explicitly once; the platform may boot with it disabled */

    if (!MonitorCreateTask("sysMonTask", SystemMonitorTask,
                           MONITOR_THREAD_PRIO, MONITOR_THREAD_STACK, &taskId)) {
        MON_PRINT("[wdt] create sysMonTask FAILED\n");
        return false;
    }
    MON_PRINT("[wdt] thread sysMonTask created, id=0x%x liteosPrio=%u stack=%u\n",
              taskId, MONITOR_THREAD_PRIO, MONITOR_THREAD_STACK);

    LoopTimerStart();   /* three waterlines init + two 5 s timers */

    WdtThreadInit();    /* thread 2: waterline verdict + watchdog feeding */

    MON_PRINT("[wdt] init finished\n");
    return true;
}

/*
 * Start both monitor threads (public API).
 * @note IDEMPOTENT: only the first call initializes; later calls return with
 *       a "ThreadInit skipped" line -- no duplicate threads, waterlines or
 *       feeding. On failure the state returns to IDLE and the caller may
 *       retry.
 *       SystemMonitorAdd() works before this call (init-time registration) or
 *       after it from business tasks (runtime registration); runtime
 *       registration shares the short LOS_TaskLock critical section with
 *       thread 1's scans (see the critical-section notes).
 *       samgr is usually not up yet when main calls this; thread 1 degrades
 *       gracefully (skip the round until the broadcast is ready), so we start
 *       unconditionally. A "wait for broadcast" helper thread is deliberately
 *       NOT used: a 0x800 stack cannot hold samgr calls (overflow).
 */
void SystemMonitorThreadInit(void)
{
    unsigned int state;

    /* Register the component's hilog_lite module name. Hard requirement:
     * CheckParameters (hiview_log.c) drops every record whose module has no
     * registered name, regardless of the LOG_OUTPUT_MODULE bitmask -- without
     * this call all component logs are silently discarded and debug.log is
     * never created (board-verified root cause of "no hilog file").
     * Safe to call before any LOG_* output: MonitorSelfStart (this function's
     * only caller) runs from the sys.feature zinit section during bootstrap,
     * before samgr services and the monitor threads exist. Re-registering is
     * a no-op (HiLogRegisterModule returns FALSE if the slot is taken). */
    (void)HiLogRegisterModule(WDT_LOG_MODULE, "WDT");

    /* The section only checks and claims the state (a dozen instructions);
     * task/timer creation happens outside the lock. */
    LOS_TaskLock();
    if (g_initState != (unsigned int)MONITOR_INIT_IDLE) {
        state = g_initState;
        LOS_TaskUnlock();
        /* Plain literals, no format specifiers: %s is rewritten to %p by the
         * flush formatter (see monitor_common.h), and %d would print the raw
         * enum value (1/2) instead of a readable state word. */
        if (state == (unsigned int)MONITOR_INIT_DONE) {
            MON_PRINT("[wdt] ThreadInit skipped, already initialized\n");
        } else {
            MON_PRINT("[wdt] ThreadInit skipped, already initializing\n");
        }
        return;
    }
    g_initState = (unsigned int)MONITOR_INIT_RUNNING;
    LOS_TaskUnlock();

    MON_PRINT("[wdt] ThreadInit enter (sys_feature layer), window=%ums waterlines=%u\n",
              MONITOR_WINDOW_MS, MONITOR_MAX_WATERLINE);
    LOG_I("[wdt] watchdog monitor component start\n");
    LOG_I("[wdt] threshold=%u step=%ums window=%ums maxService=%u waterlines=%u\n",
          MONITOR_THRESHOLD, MONITOR_STEP_MS, MONITOR_WINDOW_MS,
          MONITOR_MAX_SERVICE, MONITOR_MAX_WATERLINE);

    if (MonitorGetPubSub() != NULL) {
        MON_PRINT("[wdt] broadcast api ok\n");
    } else {
        MON_PRINT("[wdt] broadcast not ready yet, thread1 will retry each round\n");
    }

    if (!MonitorDoStart()) {
        /* Do not latch the state on failure; allow the caller to retry. */
        LOS_TaskLock();
        g_initState = (unsigned int)MONITOR_INIT_IDLE;
        LOS_TaskUnlock();
        LOG_E("[wdt] ThreadInit failed, state reset to idle for retry\n");
        return;
    }

    LOS_TaskLock();
    g_initState = (unsigned int)MONITOR_INIT_DONE;
    LOS_TaskUnlock();
}

/*
 * Self-start (subscription-model): the component no longer depends on the
 * product main calling SystemMonitorThreadInit() -- it registers itself on
 * the sys.feature layer, the same layer libbroadcast's pub_sub_feature.c
 * (SYS_FEATURE_INIT) and dslm-mini's dslm_service_feature.c use on this
 * platform. APP_FEATURE_INIT was verified dead on mini (the app_feature
 * section is empty; bootstrap never walks it), hence SYS_FEATURE_INIT.
 * ThreadInit is idempotent, so a product main that still calls it is
 * harmless (the second call just logs "ThreadInit skipped").
 */
static void MonitorSelfStart(void)
{
    SystemMonitorThreadInit();
}
SYS_FEATURE_INIT(MonitorSelfStart);

#endif /* CONFIG_WDT_MONITOR */
