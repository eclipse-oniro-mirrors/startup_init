/*
 * Copyright (c) 2021-2022 Huawei Device Co., Ltd.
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
 * @file  watchdog_report.c
 * @brief Thread 2: three-waterline verdict + hardware watchdog feeding.
 *
 * Key mechanism (read this before the code):
 *  1. Thread 2 runs every 2.5 s: increment all three waterlines -> verdict ->
 *     kick the dog. Their zeroers run every 5 s, so healthy counts idle at
 *     1~2.
 *  2. The verdict is strictly greater (count > 24): it fires on the 25th
 *     increment, i.e. after 62.5 s.
 *  3. On failure: dump mutexes + hung-task stacks, then an ACTIVE coredump
 *     resets immediately (soft dog). The hardware watchdog is only the
 *     fallback for a dead/suspended thread 2 -- nobody feeds, including the
 *     taken-over idle path, and the hw dog times out.
 */

#include <stdbool.h>
#include <string.h>

#include "cmsis_os2.h"
#include "los_swtmr.h"
#include "los_task.h"

#include "monitor_common.h"
#include "watchdog_report.h"

/* With CONFIG_WDT_MONITOR=0 this file compiles to an empty translation unit;
 * gate main.c's call site with the same macro. */
#if (CONFIG_WDT_MONITOR == 1)

/* Hardware watchdog platform API (provided by hal_iot_watchdog.c):
 * Enable / Kick / Disable. */
extern void IoTWatchDogEnable(void);
extern void IoTWatchDogKick(void);
extern void IoTWatchDogDisable(void);

/*
 * Weak reference to the idle-kick takeover hook (avoids including
 * device/soc's idle_config.h):
 *   void watchdog_port_idle_kick_register(void (*callback)(void));
 * A weak reference alone would not pull the static-library member in, but
 * idle_config.o is always present in the image via the idle default-feeding
 * path (idle_task_process's uapi_watchdog_kick branch), so it binds to the
 * strong definition. Without a board-side provider it resolves to NULL: the
 * takeover is skipped with a WARN ("idle kick hook unavailable") -- at that
 * point the stop-feeding fallback is ineffective.
 */
typedef void (*WdtIdleKickCallback)(void);
extern void watchdog_port_idle_kick_register(WdtIdleKickCallback callback) __attribute__((weak));

/* ==================== Idle kick takeover ==================== */

/*
 * Why the takeover is mandatory: the ws63 LiteOS idle task kicks the hw
 * watchdog on every idle pass (drivers/chips/ws63/porting/liteos/riscv31/
 * idle_config.c) and nothing else in the SDK registers the takeover hook.
 * Copying the "stop feeding = reset" design verbatim would be broken here:
 * after the verdict thread stops feeding, idle keeps feeding and the hw dog
 * never times out -- observed on board as "stop feeding printed, system runs
 * on forever". Replacing the idle kick with MonitorIdleKick() lets this
 * component decide per call:
 *   - fault latched (g_wdtFeedAllowed == false)         -> no kick
 *   - thread 2 silent for > IDLE_KICK_GRACE_MS (incl. suspended) -> no kick
 *   - otherwise                                         -> kick as usual
 * Both "verdict failed" and "thread 2 suspended" then genuinely reach a hw
 * reset, while normal operation is unchanged.
 */
#define IDLE_KICK_GRACE_MS        10000U   /* 4 feeding periods (2.5 s per round) of grace */

static volatile bool g_wdtFeedAllowed = true;   /* false = fault latched, kicking forbidden */
static volatile UINT32 g_lastWdtFeedTick = 0;   /* kernel tick of thread 2's latest kick */
/* Grace converted to ticks once: idle is the hottest loop and RISC-V has no
 * hardware division, so no per-call conversion happens in the callback. */
static UINT32 g_idleKickGraceTicks = 0;

/*
 * Idle-context feeding callback (takes over the idle default kick).
 * @note Runs at the lowest priority; IoTWatchDogKick disables IRQs inside and
 *       is context-safe. The tick comparison uses unsigned wraparound-safe
 *       subtraction.
 */
static void MonitorIdleKick(void)
{
    UINT32 now = (UINT32)osKernelGetTickCount();

    if ((g_wdtFeedAllowed == true) && ((now - g_lastWdtFeedTick) <= g_idleKickGraceTicks)) {
        IoTWatchDogKick();
    }
}

/** Thread 2 loop period: both the waterline step and the feeding period. */
#define SLEEP_TIME_MS             MONITOR_STEP_MS

/** Zeroing period of the two timers. */
#define TIMER_LOOP_MS             5000

/** Print the feeding round number every FEED_TIMES rounds. */
#define FEED_TIMES                10

/** Sentinel for "thread 2 task id not recorded yet". */
#define INVALID_TASKID            0xFFFFFFFFu

/** One monitored object's stall counter (three instances in g_waterLine). */
struct WaterLine {
    bool started;                    /* judged only when true (a failed timer must not false-trip) */
    unsigned int threshold;          /* verdict threshold (24 for all three) */
    volatile unsigned int count;     /* +1 by thread 2 every 2.5 s, zeroed every 5 s by its owner */
    unsigned int (*getStep)(void);   /* step number when tripped; waterline 0 only */
    unsigned int (*getCount)(void);  /* loop count when tripped; waterline 0 only */
    bool (*start)(void);             /* start callback: NULL for 0, timer creation for 1/2 */
    unsigned int taskID;             /* first zeroer's task id (its stack gets dumped) */
};

static bool StartOsTimer(void);
static bool StartThreadTimer(void);

/* Static waterline instances (index = enum WaterLineIndex):
 *   [0] thread 1 itself: getStep/getCount -> monitor_main.c queries, start NULL
 *   [1] CMSIS osTimer periodic timer: start = StartOsTimer
 *   [2] LiteOS software timer: start = StartThreadTimer */
static struct WaterLine g_waterLine[MAX_WATER_LINE] = {
    { false, MONITOR_THRESHOLD, 0, SystemMonitorGetStep, SystemMonitorGetLoopCount, NULL, INVALID_TASKID },
    { false, MONITOR_THRESHOLD, 0, NULL, NULL, StartOsTimer, INVALID_TASKID },
    { false, MONITOR_THRESHOLD, 0, NULL, NULL, StartThreadTimer, INVALID_TASKID }
};

/** Thread 2's task id (used by WdtMonitorReboot to suspend it). */
static unsigned int g_wdtTaskId = INVALID_TASKID;

/*
 * The swtmrId out-param type differs between the two LOS_SwtmrCreate
 * declarations:
 *   ws63 SDK (bundled LiteOS v208.5.0) -> UINT16 *, arg is UINTPTR
 *   upstream kernel/liteos_m (los_swtmr.h) -> UINT32 *, arg is UINT32
 * This component builds against the target board's header; if it ever builds
 * against the upstream header, change only this typedef.
 */
typedef UINT16 WdtSwtmrId;

/* Handles of the two timers (waterline 1 = CMSIS osTimer, waterline 2 = LOS sw timer). */
static osTimerId_t g_osTimerHandle = NULL;
static WdtSwtmrId g_swtmrId = 0;

/*
 * Set the calling thread's scheduling priority.
 * @note Native LOS_TaskPriSet: the value is the raw 0-31 LiteOS priority,
 *       bypassing the CMSIS mapping (which only accepts 11~40 and cannot
 *       express 30). The thread was created with its target priority already;
 *       setting it again keeps the "thread sets its own priority" structure.
 */
void PrioritySet(int priority)
{
    UINT32 ret;

    if ((priority < 0) || (priority > 31)) {
        LOG_W("[wdt] PrioritySet invalid priority %d\n", priority);
        return;
    }
    ret = LOS_TaskPriSet((UINT32)LOS_CurTaskIDGet(), (UINT16)priority);
    if (ret != LOS_OK) {
        LOG_W("[wdt] LOS_TaskPriSet(%d) failed, ret=0x%x\n", priority, ret);
    }
}

/*
 * Report the feeding elapsed time.
 * @note No event-reporting facility on this platform; degraded to a HiLog
 *       line. Never called on the main path.
 */
bool WdtBiReport(int feedDogTime)
{
    if (feedDogTime <= 0) {
        return false;
    }
    LOG_I("[wdt] the delay time of feeding dog is %d\n", feedDogTime);
    return true;
}

/*
 * Clear one waterline; on the first post-start clear, record the current
 * task id.
 * @param ptr waterline index (timer callbacks require void*, converted back)
 */
void WaterLineReset(void* ptr)
{
    unsigned int index = (unsigned int)(uintptr_t)ptr;

    if (index >= MAX_WATER_LINE) {
        return;
    }
    (void)__atomic_store_n(&g_waterLine[index].count, 0, __ATOMIC_SEQ_CST);

    /* Pre-start calls only initialize count; the first post-start call also
     * records the zeroer's task id (once). */
    if ((g_waterLine[index].started == true) && (g_waterLine[index].taskID == INVALID_TASKID)) {
        g_waterLine[index].taskID = (unsigned int)LOS_CurTaskIDGet();
    }
}

/*
 * Waterline 1: CMSIS periodic timer.
 */
static bool StartOsTimer(void)
{
    osTimerId_t timer;

    timer = osTimerNew((osTimerFunc_t)WaterLineReset, osTimerPeriodic,
                       (void*)(uintptr_t)OS_TIMER_WATER_LINE, NULL);
    if (timer == NULL) {
        LOG_E("[wdt] osTimerNew failed\n");
        return false;
    }
    if (osTimerStart(timer, MonitorMsToTicks(TIMER_LOOP_MS)) != osOK) {
        LOG_E("[wdt] osTimerStart failed\n");
        return false;
    }
    g_osTimerHandle = timer;
    return true;
}

/** LOS software-timer callback: hand the index back to the unified zeroer. */
static void ThreadTimerHandler(UINTPTR arg)
{
    WaterLineReset((void*)arg);
}

/*
 * Waterline 2: native LiteOS software timer.
 * @note Intervals are in ticks: everything goes through MonitorMsToTicks()
 *       (see the time-unit notes in monitor_common.h).
 *
 * @note This platform's CMSIS osTimer is itself built on LiteOS software
 *       timers (the ROM libcmsis.a references LOS_SwtmrCreate/Start/Delete
 *       and has no timer thread of its own), so BOTH callbacks run in the
 *       single kernel Swt_Task (TID=1, prio 0) -- two timer objects, one
 *       executor. Stopping one does not affect the other (waterlines 1/2
 *       rise independently), but a dead Swt_Task stalls both at once (no
 *       redundancy). The requirement's "two timer threads, prio 0 and prio
 *       15" does not hold here (the prio-15 task is hiview).
 */
static bool StartThreadTimer(void)
{
    WdtSwtmrId swtmrId = 0;
    UINT32 interval;
    UINT32 ret;

    interval = MonitorMsToTicks((UINT32)TIMER_LOOP_MS);

    ret = LOS_SwtmrCreate(interval, LOS_SWTMR_MODE_PERIOD, ThreadTimerHandler,
                          &swtmrId, (UINT32)THREAD_TIMER_WATER_LINE);
    if (ret != LOS_OK) {
        LOG_E("[wdt] LOS_SwtmrCreate failed, ret=0x%x\n", ret);
        return false;
    }
    ret = LOS_SwtmrStart(swtmrId);
    if (ret != LOS_OK) {
        LOG_E("[wdt] LOS_SwtmrStart failed, ret=0x%x\n", ret);
        return false;
    }
    g_swtmrId = swtmrId;
    return true;
}

/** Thread 2 per-round work: increment all three waterlines (atomic). */
static void UpdateWaterLine(void)
{
    unsigned int index;

    for (index = 0; index < MAX_WATER_LINE; index++) {
        (void)__atomic_fetch_add(&g_waterLine[index].count, 1, __ATOMIC_SEQ_CST);
    }
}

/*
 * Verdict core: increment first, then judge each waterline.
 * @return false = a waterline tripped (fault); true = all normal (inverted
 *         on purpose).
 */
static bool CheckWaterLine(void)
{
    unsigned int index;
    unsigned int step;
    unsigned int count;

    UpdateWaterLine();
    for (index = 0; index < MAX_WATER_LINE; index++) {
        /* NO per-round log here (log-slimming): this loop runs every 2.5 s,
         * one line per waterline was 72 lines/minute of pure noise (healthy
         * counts idle at 0~2). Health is visible in the 60 s heartbeat line
         * (WdtTask loop) and a trip prints full detail below. */
        if ((g_waterLine[index].started) && (g_waterLine[index].count > g_waterLine[index].threshold)) {
            if (g_waterLine[index].getStep != NULL) {
                step = g_waterLine[index].getStep();
            } else {
                step = 0;
            }
            if (g_waterLine[index].getCount != NULL) {
                count = g_waterLine[index].getCount();
            } else {
                count = g_waterLine[index].count;
            }
            MON_PRINT("[wdt] waterline %u PENDED count=%u threshold=%u\n",
                  index, g_waterLine[index].count, g_waterLine[index].threshold);
            LOG_E("[wdt] waterline %u pended: step=%u loopCount=%u count=%u threshold=%u window=%ums\n",
                  index, step, count, g_waterLine[index].count, g_waterLine[index].threshold,
                  MONITOR_WINDOW_MS);
            DumpMutexInfo();
            if (g_waterLine[index].taskID != INVALID_TASKID) {
                DumpTaskBackTrace(g_waterLine[index].taskID);
            }
            return false;
        }
    }
    return true;
}

/*
 * Initialize the three waterlines and start the two timers.
 * @note Waterline 0 always starts; waterlines 1/2 follow their timer
 *       creation result.
 */
void LoopTimerStart(void)
{
    unsigned int index;

    for (index = 0; index < MAX_WATER_LINE; index++) {
        WaterLineReset((void*)(uintptr_t)index);
        if (g_waterLine[index].start == NULL) {
            g_waterLine[index].started = true;
        } else {
            g_waterLine[index].started = g_waterLine[index].start();
        }
        LOG_I("[wdt] waterline %u started=%d\n", index, (int)g_waterLine[index].started);
    }
}

/*
 * Thread 2 body (watchdogTask, prio 30).
 *
 * One round: sleep 2.5 s -> (feeding round printed every 10) -> CheckWaterLine
 * -> break on failure (stop feeding; hw watchdog is the fallback) -> on
 * success kick the dog -> round++.
 *
 * The feeding print is rate-limited by round counting, no POSIX clock.
 */
static void WdtTask(void* arg)
{
    unsigned int feedTimes = FEED_TIMES;
    unsigned int feedRound = 0;
    unsigned int roundCount = 0;

    (void)arg;
    g_wdtTaskId = (unsigned int)LOS_CurTaskIDGet();
    PrioritySet(WDT_THREAD_PRIO);

    IoTWatchDogKick();   /* one kick before the loop so startup never false-resets */
    /* Take over the idle kick: from here the idle loop feeds via
     * MonitorIdleKick, under this component's control. */
    g_idleKickGraceTicks = MonitorMsToTicks(IDLE_KICK_GRACE_MS);
    g_lastWdtFeedTick = (UINT32)osKernelGetTickCount();
    if (watchdog_port_idle_kick_register != NULL) {
        watchdog_port_idle_kick_register(MonitorIdleKick);
        MON_PRINT("[wdt] idle kick taken over, grace=%ums\n", IDLE_KICK_GRACE_MS);
    } else {
        /* No board hook: idle keeps the default feeding, and the hw watchdog
         * will NOT time out after a latched fault. */
        MON_PRINT("[wdt] idle kick hook unavailable, skip (hard dog fallback disabled)\n");
        LOG_E("[wdt] idle kick hook unavailable, hard dog fallback disabled\n");
    }
    MON_PRINT("[wdt] watchdogTask running\n");

    LOG_I("[wdt] watchdog thread start, step=%ums window=%ums\n", MONITOR_STEP_MS, MONITOR_WINDOW_MS);

    while (1) {
        (void)osDelay(MonitorMsToTicks(SLEEP_TIME_MS));
        roundCount++;
        if (feedTimes >= FEED_TIMES) {
            /* feedTimes resets each cycle, so it cannot serve as the round
             * counter (would always print 1); feedRound counts separately.
             * Only the FIRST ever feeding logs a line (log-slimming: one
             * line per 25 s proved to be noise once the 2.5 s waterline
             * spam was removed; feeding liveness is carried by thread 1's
             * `alive loop=` 60 s line and the 60 s waterline heartbeat). */
            feedRound++;
            if (feedRound == 1u) {
                LOG_I("[wdt] feed dog round 1 (first feed; later rounds silent)\n");
            }
            feedTimes = 0;
        }

        if (CheckWaterLine() == false) {
            LOG_E("[wdt] waterline check failed, trigger coredump\n");
            g_wdtFeedAllowed = false;   /* fallback: hw dog still fires if the coredump doesn't */
            break;
        }

        IoTWatchDogKick();
        g_lastWdtFeedTick = (UINT32)osKernelGetTickCount();   /* for the idle callback's liveness check */
        feedTimes++;

        /* Waterline heartbeat every 24 rounds (60 s): healthy values idle at
         * 0~2; a monotonic climb toward 25 shows up here first. */
        if ((roundCount % 24u) == 0u) {
            MON_PRINT("[wdt] heartbeat: waterline %u/%u/%u thr=%u ok=%d\n",
                      g_waterLine[0].count, g_waterLine[1].count, g_waterLine[2].count,
                      MONITOR_THRESHOLD, (int)g_waterLine[0].started);
        }
    }

    /* Fault latched: the dump already ran inside CheckWaterLine; trigger the
     * coredump now for an immediate (soft-dog) reset. Do NOT just stop
     * feeding and wait for the hw dog -- that is only the fallback for a
     * dead/suspended thread 2. */
    MonitorTriggerCoredump("waterline over threshold");
    while (1) {
        (void)osDelay(MonitorMsToTicks(1000));
    }
}

/*
 * Create thread 2.
 */
void WdtThreadInit(void)
{
    unsigned int taskId = 0xFFFFFFFFu;

    if (!MonitorCreateTask("watchdogTask", WdtTask,
                           WDT_THREAD_PRIO, WDT_THREAD_STACK, &taskId)) {
        MON_PRINT("[wdt] create watchdogTask FAILED, prio=%u stack=%u\n",
                  WDT_THREAD_PRIO, WDT_THREAD_STACK);
        return;
    }
    MON_PRINT("[wdt] thread watchdogTask created, id=0x%x liteosPrio=%u stack=%u\n",
              taskId, WDT_THREAD_PRIO, WDT_THREAD_STACK);
}

/*
 * Forbid ALL feeding (thread 2 and the idle callback alike) for fault actions.
 * @note Must stay: if the crash below fails to fire, the hw watchdog is the
 *       only remaining reset. Stopping only thread 2 leaves idle feeding and
 *       the board never resets.
 */
void WdtStopFeed(void)
{
    g_wdtFeedAllowed = false;
    LOG_E("[wdt] feed disabled, hw watchdog will time out\n");
}

/*
 * Trigger a kernel coredump and reset immediately (soft-dog reset).
 * @param reason cause, for the log only.
 * @note ASSERT(0) is not used (its ws63 behavior is unverified). Writing once
 *       to an illegal address enters do_hard_fault_handler
 *       (middleware/chips/ws63/exception/exception_riscv.c): exception/mcause
 *       -> saved register dump -> task table and stack info -> reset. More
 *       controllable than ASSERT and still emits the dying-gasp logs.
 */
void MonitorTriggerCoredump(const char *reason)
{
    volatile unsigned int *nullPtr = (volatile unsigned int *)0;

    /* LOGF for the %s reason string (flush formatter rewrites %s -> %p). */
    LOGF_E("[wdt] ==== trigger coredump: %s ====\n", (reason == NULL) ? "unknown" : reason);
    /*
     * Flush the cached logs before the fault: the file layer writes only once
     * its cache is full, so the dump lines above are still in RAM and would
     * be lost on reset.
     */
    HiLogFlush(TRUE);
    (void)osDelay(MonitorMsToTicks(200));   /* let the serial drain the dump above */

    /* Store to address 0 (ROM on ws63): guaranteed store access fault ->
     * exception -> coredump -> reset. volatile keeps the compiler from
     * dropping the store. */
    *nullPtr = 0xdeadbeefu;

    /* Unreachable in practice; if the address were writable, degrade to a
     * dead loop and let the hw watchdog reset. */
    while (1) {
        (void)osDelay(MonitorMsToTicks(1000));
    }
}

/*
 * Suspend thread 2 (the name keeps Reboot; the behavior is suspend).
 * @note Once suspended thread 2 stops feeding; after the idle grace period
 *       the idle callback stops too, and the hw dog resets. Never called on
 *       the main path.
 */
void WdtMonitorReboot(void)
{
    if (g_wdtTaskId == INVALID_TASKID) {
        LOG_W("[wdt] WdtMonitorReboot: thread not started\n");
        return;
    }
    (void)LOS_TaskSuspend(g_wdtTaskId);
}

/*
 * First zeroer's task id of one waterline (blackbox scene dump source).
 * @note Read-only access to g_waterLine[index].taskID; INVALID_TASKID when
 *       the line never ran (its stack cannot be dumped).
 */
unsigned int WdtWaterLineTaskId(unsigned int index)
{
    if (index >= MAX_WATER_LINE) {
        return INVALID_TASKID;
    }
    return g_waterLine[index].taskID;
}

#endif /* CONFIG_WDT_MONITOR */
