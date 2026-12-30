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

#ifndef LOOPEVENT_TEST_CALLBACKS_H
#define LOOPEVENT_TEST_CALLBACKS_H
#include "le_loop.h"

typedef struct {
    LE_ProcessIdle idle;
    LE_ProcessTimer timer;
    LE_ProcessAsyncEvent async;
    LE_ProcessSignal signal;
    ProcessWatchEvent watcher;
    LE_RecvMessage receive;
    LE_HandleRecvMsg read;
    LE_SendMessageComplete send;
    LE_IncommingConnect incoming;
    LE_ConnectComplete task;
    HandleTaskEvent taskEvent;
    HandleTaskClose taskInnerClose;
    void (*installLoop)(EventLoop *loop);
    void (*removeTask)(EventLoop *loop, BaseTask *task);
    void (*closeTask)(const LoopHandle loop, BaseTask *task);
    void (*stopLoop)(const LoopHandle loop);
    unsigned int idleCalls;
    unsigned int timerCalls;
    unsigned int asyncCalls;
    unsigned int signalCalls;
    unsigned int watcherCalls;
    unsigned int receiveCalls;
    unsigned int readCalls;
    unsigned int sendCalls;
    unsigned int incomingCalls;
    unsigned int taskCalls;
    unsigned int eventCalls;
    unsigned int innerCloseCalls;
} LoopCallbackTestApi;

#ifdef __cplusplus
extern "C" {
#endif
LoopCallbackTestApi *GetLoopCallbackTestApi(void);
#ifdef __cplusplus
}
#endif
#endif
