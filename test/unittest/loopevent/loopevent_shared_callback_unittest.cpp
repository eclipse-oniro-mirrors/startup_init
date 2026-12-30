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

#include <gtest/gtest.h>
#include <dlfcn.h>
#include <csignal>
#include <sys/eventfd.h>
#include "le_idle.h"
#include "le_signal.h"
#include "le_timer.h"
#include "common/loopevent_test_callbacks.h"

using namespace testing::ext;

namespace init_ut {
class LoopSharedCallbackTest : public testing::Test {
public:
    void SetUp() override
    {
        library_ = dlopen(STARTUP_INIT_UT_PATH "/libloopevent_callbacks.so", RTLD_NOW | RTLD_LOCAL);
        ASSERT_NE(library_, nullptr) << dlerror();
        using GetApi = LoopCallbackTestApi *(*)();
        auto getApi = reinterpret_cast<GetApi>(dlsym(library_, "GetLoopCallbackTestApi"));
        ASSERT_NE(getApi, nullptr);
        callbacks_ = getApi();
        ASSERT_NE(callbacks_, nullptr);
        ASSERT_EQ(LE_CreateLoop(&loop_), LE_SUCCESS);
        callbacks_->removeTask = DelTask;
        callbacks_->closeTask = CloseTask;
        callbacks_->stopLoop = LE_StopLoop;
        callbacks_->installLoop(reinterpret_cast<EventLoop *>(loop_));
    }

    void TearDown() override
    {
        if (loop_ != nullptr) {
            LE_StopLoop(loop_);
            DestroyTimerList(reinterpret_cast<EventLoop *>(loop_));
            LE_CloseLoop(loop_);
        }
        if (library_ != nullptr) {
            dlclose(library_);
        }
    }

    LE_STATUS CreateServer(TaskHandle *server)
    {
        LE_StreamServerInfo info = {};
        info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
        info.server = const_cast<char *>(socketPath);
        info.incommingConnect = callbacks_->incoming;
        return LE_CreateStreamServer(loop_, server, &info);
    }

    LE_StreamInfo StreamInfo()
    {
        LE_StreamInfo info = {};
        info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_CONNECT;
        info.server = const_cast<char *>(socketPath);
        info.connectComplete = callbacks_->task;
        info.disConnectComplete = callbacks_->task;
        info.sendMessageComplete = callbacks_->send;
        info.recvMessage = callbacks_->receive;
        info.handleRecvMsg = callbacks_->read;
        return info;
    }

    void SendBuffer(TaskHandle client)
    {
        const uint32_t bufferCapacity = 64;
        BufferHandle buffer = LE_CreateBuffer(loop_, bufferCapacity);
        ASSERT_NE(buffer, nullptr);
        uint32_t capacity = 0;
        uint8_t *data = LE_GetBufferInfo(buffer, nullptr, &capacity);
        ASSERT_NE(data, nullptr);
        ASSERT_EQ(memset_s(data, capacity, 0, capacity), 0);
        ASSERT_EQ(LE_Send(loop_, client, buffer, capacity), LE_SUCCESS);
        auto *task = reinterpret_cast<BaseTask *>(client);
        EXPECT_EQ(task->handleEvent(loop_, client, EVENT_WRITE), LE_SUCCESS);
        EXPECT_EQ(callbacks_->sendCalls, 1);
    }

    static constexpr const char *socketPath = "/data/local/tmp/loopevent_shared_callback";
    LoopHandle loop_ = nullptr;
    LoopCallbackTestApi *callbacks_ = nullptr;
    void *library_ = nullptr;
};

HWTEST_F(LoopSharedCallbackTest, Init_SharedIdleTimer_001, TestSize.Level1)
{
    ASSERT_EQ(LE_DelayProc(loop_, callbacks_->idle, nullptr), LE_SUCCESS);
    TimerHandle timer = nullptr;
    ASSERT_EQ(LE_CreateTimer(loop_, &timer, callbacks_->timer, loop_), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop_, timer, 0, 1), LE_SUCCESS);
    LE_RunLoop(loop_);
    EXPECT_EQ(callbacks_->idleCalls, 1);
    EXPECT_EQ(callbacks_->timerCalls, 1);
}

HWTEST_F(LoopSharedCallbackTest, Init_SharedAsync_001, TestSize.Level1)
{
    const unsigned int expectedCalls = 2;
    TaskHandle handle = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop_, &handle, callbacks_->async), LE_SUCCESS);
    ASSERT_EQ(LE_StartAsyncEvent(loop_, handle, 1, nullptr, 0), LE_SUCCESS);
    ASSERT_EQ(LE_StartAsyncEvent(loop_, handle, 1, nullptr, 0), LE_SUCCESS);
    auto *task = reinterpret_cast<BaseTask *>(handle);
    EXPECT_EQ(task->handleEvent(loop_, handle, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(task->handleEvent(loop_, handle, EVENT_WRITE), LE_SUCCESS);
    EXPECT_EQ(task->handleEvent(loop_, handle, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(callbacks_->asyncCalls, expectedCalls);
    LE_StopAsyncTask(loop_, handle);
}

HWTEST_F(LoopSharedCallbackTest, Init_SharedSignal_001, TestSize.Level1)
{
    SignalHandle signal = nullptr;
    ASSERT_EQ(LE_CreateSignalTask(loop_, &signal, callbacks_->signal), LE_SUCCESS);
    sigset_t oldMask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &oldMask), 0);
    ASSERT_EQ(LE_AddSignal(loop_, signal, SIGUSR1), LE_SUCCESS);
    ASSERT_EQ(LE_AddSignal(loop_, signal, SIGUSR2), LE_SUCCESS);
    ASSERT_EQ(raise(SIGUSR1), 0);
    auto *task = reinterpret_cast<BaseTask *>(signal);
    EXPECT_EQ(task->handleEvent(loop_, signal, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(callbacks_->signalCalls, 1);
    EXPECT_EQ(LE_RemoveSignal(loop_, signal, SIGUSR1), LE_SUCCESS);
    EXPECT_EQ(LE_RemoveSignal(loop_, signal, SIGUSR2), LE_SUCCESS);
    LE_CloseSignalTask(loop_, signal);
    EXPECT_EQ(sigprocmask(SIG_SETMASK, &oldMask, nullptr), 0);
}

HWTEST_F(LoopSharedCallbackTest, Init_SharedWatcher_001, TestSize.Level1)
{
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = callbacks_->watcher;
    info.close = callbacks_->task;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop_, &watcher, &info, nullptr), LE_SUCCESS);
    auto *task = reinterpret_cast<BaseTask *>(watcher);
    EXPECT_EQ(task->handleEvent(loop_, watcher, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(callbacks_->watcherCalls, 1);
    LE_RemoveWatcher(loop_, watcher);
    EXPECT_EQ(callbacks_->taskCalls, 1);
    close(fd);
}

HWTEST_F(LoopSharedCallbackTest, Init_SharedStreamClient_001, TestSize.Level1)
{
    TaskHandle server = nullptr;
    ASSERT_EQ(CreateServer(&server), LE_SUCCESS);
    auto *serverTask = reinterpret_cast<BaseTask *>(server);
    EXPECT_EQ(serverTask->handleEvent(loop_, server, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(callbacks_->incomingCalls, 1);
    LE_StreamInfo info = StreamInfo();
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_CreateStreamClient(loop_, &client, &info), LE_SUCCESS);
    SendBuffer(client);
    auto *task = reinterpret_cast<StreamClientTask *>(client);
    auto complete = task->sendMessageComplete;
    task->sendMessageComplete = nullptr;
    SendBuffer(client);
    task->sendMessageComplete = complete;
    EXPECT_EQ(callbacks_->sendCalls, 1);
    EXPECT_EQ(callbacks_->taskCalls, 1);
    EXPECT_EQ(task->stream.base.handleEvent(loop_, client, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(callbacks_->readCalls, 1);
    EXPECT_EQ(callbacks_->receiveCalls, 1);
    LE_CloseStreamTask(loop_, client);
    LE_CloseStreamTask(loop_, server);
    unlink(socketPath);
}

HWTEST_F(LoopSharedCallbackTest, Init_SharedAcceptedStream_001, TestSize.Level1)
{
    TaskHandle server = nullptr;
    ASSERT_EQ(CreateServer(&server), LE_SUCCESS);
    LE_StreamInfo info = StreamInfo();
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_CreateStreamClient(loop_, &client, &info), LE_SUCCESS);
    TaskHandle accepted = nullptr;
    ASSERT_EQ(LE_AcceptStreamClient(loop_, server, &accepted, &info), LE_SUCCESS);
    auto *acceptedTask = reinterpret_cast<BaseTask *>(accepted);
    EXPECT_EQ(acceptedTask->handleEvent(loop_, accepted, EVENT_ERROR), LE_SUCCESS);
    EXPECT_EQ(callbacks_->taskCalls, 1);
    auto *clientTask = reinterpret_cast<StreamClientTask *>(client);
    clientTask->handleRecvMsg = nullptr;
    EXPECT_EQ(clientTask->stream.base.handleEvent(loop_, client, EVENT_READ), LE_DIS_CONNECTED);
    const unsigned int expectedDisconnects = 2;
    EXPECT_EQ(callbacks_->taskCalls, expectedDisconnects);
    LE_CloseStreamTask(loop_, server);
    unlink(socketPath);
}

HWTEST_F(LoopSharedCallbackTest, Init_SharedTaskDispatch_001, TestSize.Level1)
{
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_BaseInfo info = {TASK_WATCHER, callbacks_->task};
    BaseTask *task = CreateTask(loop_, fd, &info, sizeof(BaseTask));
    ASSERT_NE(task, nullptr);
    task->handleEvent = callbacks_->taskEvent;
    task->innerClose = callbacks_->taskInnerClose;
    auto *loop = reinterpret_cast<EventLoop *>(loop_);
    ASSERT_EQ(loop->addEvent(loop, task, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(ProcessEvent(loop, fd, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(callbacks_->eventCalls, 1);
    LE_CloseTask(loop_, reinterpret_cast<TaskHandle>(task));
    EXPECT_EQ(callbacks_->innerCloseCalls, 1);
    EXPECT_EQ(callbacks_->taskCalls, 1);
    EXPECT_EQ(GetTaskByFd(loop, fd), nullptr);
    close(fd);
}
}  // namespace init_ut
