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

#include "loopevent_test_callbacks.h"

static LoopCallbackTestApi g_callbacks;
static LE_STATUS (*g_closeLoop)(const EventLoop *loop);
static LE_STATUS (*g_runLoop)(const EventLoop *loop);
static LE_STATUS (*g_addEvent)(const EventLoop *loop, const BaseTask *task, int op);
static LE_STATUS (*g_modEvent)(const EventLoop *loop, const BaseTask *task, int op);
static LE_STATUS (*g_delEvent)(const EventLoop *loop, int fd, int op);

static LE_STATUS SharedCloseLoop(const EventLoop *loop)
{
    return g_closeLoop(loop);
}

static LE_STATUS SharedRunLoop(const EventLoop *loop)
{
    return g_runLoop(loop);
}

static LE_STATUS SharedAddEvent(const EventLoop *loop, const BaseTask *task, int op)
{
    return g_addEvent(loop, task, op);
}

static LE_STATUS SharedModEvent(const EventLoop *loop, const BaseTask *task, int op)
{
    return g_modEvent(loop, task, op);
}

static LE_STATUS SharedDelEvent(const EventLoop *loop, int fd, int op)
{
    return g_delEvent(loop, fd, op);
}

static void InstallLoopCallbacks(EventLoop *loop)
{
    g_closeLoop = loop->close;
    g_runLoop = loop->runLoop;
    g_addEvent = loop->addEvent;
    g_modEvent = loop->modEvent;
    g_delEvent = loop->delEvent;
    loop->close = SharedCloseLoop;
    loop->runLoop = SharedRunLoop;
    loop->addEvent = SharedAddEvent;
    loop->modEvent = SharedModEvent;
    loop->delEvent = SharedDelEvent;
}

static void SharedIdle(IdleHandle idle, void *context)
{
    g_callbacks.idleCalls++;
}

static void SharedTimer(const TimerHandle timer, void *context)
{
    g_callbacks.timerCalls++;
    g_callbacks.stopLoop((LoopHandle)context);
}

static void SharedAsync(const TaskHandle task, uint64_t eventId, const uint8_t *data, uint32_t size)
{
    g_callbacks.asyncCalls++;
}

static void SharedSignal(const struct signalfd_siginfo *info)
{
    g_callbacks.signalCalls++;
}

static void SharedWatcher(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    g_callbacks.watcherCalls++;
    *events = EVENT_WRITE;
}

static void SharedReceive(const TaskHandle task, const uint8_t *data, uint32_t size)
{
    g_callbacks.receiveCalls++;
}

static int SharedRead(const TaskHandle task, uint8_t *data, int size, int flags)
{
    g_callbacks.readCalls++;
    data[0] = 'a';
    return 1;
}

static void SharedSend(const TaskHandle task, BufferHandle buffer)
{
    g_callbacks.sendCalls++;
}

static int SharedIncoming(const LoopHandle loop, const TaskHandle server)
{
    g_callbacks.incomingCalls++;
    return LE_SUCCESS;
}

static void SharedTask(const TaskHandle task)
{
    g_callbacks.taskCalls++;
}

static LE_STATUS SharedTaskEvent(const LoopHandle loop, const TaskHandle task, uint32_t oper)
{
    g_callbacks.eventCalls++;
    return LE_SUCCESS;
}

static void SharedInnerClose(const LoopHandle loop, const TaskHandle task)
{
    g_callbacks.innerCloseCalls++;
    g_callbacks.removeTask((EventLoop *)loop, (BaseTask *)task);
    g_callbacks.closeTask(loop, (BaseTask *)task);
}

LoopCallbackTestApi *GetLoopCallbackTestApi(void)
{
    LoopCallbackTestApi api = {
        .idle = SharedIdle,
        .timer = SharedTimer,
        .async = SharedAsync,
        .signal = SharedSignal,
        .watcher = SharedWatcher,
        .receive = SharedReceive,
        .read = SharedRead,
        .send = SharedSend,
        .incoming = SharedIncoming,
        .task = SharedTask,
        .taskEvent = SharedTaskEvent,
        .taskInnerClose = SharedInnerClose,
        .installLoop = InstallLoopCallbacks,
    };
    g_callbacks = api;
    return &g_callbacks;
}
