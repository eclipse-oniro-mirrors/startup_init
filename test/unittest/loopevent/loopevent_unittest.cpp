/*
 * Copyright (c) 2021 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
#include <gtest/gtest.h>
#include <pthread.h>
#include <sys/eventfd.h>

#include "begetctl.h"
#include "init.h"
#include "init_hashmap.h"
#include "init_param.h"
#include "init_utils.h"
#include "le_epoll.h"
#include "le_idle.h"
#include "le_loop.h"
#include "le_socket.h"
#include "le_task.h"
#include "loop_event.h"
#include "param_manager.h"
#include "param_message.h"
#include "param_utils.h"
#include "trigger_manager.h"

using namespace testing::ext;
using namespace std;

using HashTab = struct {
    HashNodeCompare nodeCompare;
    HashKeyCompare keyCompare;
    HashNodeFunction nodeHash;
    HashKeyFunction keyHash;
    HashNodeOnFree nodeFree;
    int maxBucket;
    uint32_t tableId;
    HashNode *buckets[0];
};

static LE_STATUS TestHandleTaskEvent(const LoopHandle loop, const TaskHandle task, uint32_t oper)
{
    return LE_SUCCESS;
}

static void OnReceiveRequest(const TaskHandle task, const uint8_t *buffer, uint32_t nread)
{
    UNUSED(task);
    UNUSED(buffer);
    UNUSED(nread);
}

static void ProcessAsyncEvent(const TaskHandle taskHandle, uint64_t eventId, const uint8_t *buffer, uint32_t buffLen)
{
    UNUSED(taskHandle);
    UNUSED(eventId);
    UNUSED(buffer);
    UNUSED(buffLen);
}

static int IncomingConnect(LoopHandle loop, TaskHandle server)
{
    UNUSED(loop);
    UNUSED(server);
    return 0;
}

static void ProcessWatchEventTest(WatcherHandle taskHandle, int fd, uint32_t *events, const void *context)
{
    UNUSED(taskHandle);
    UNUSED(fd);
    UNUSED(events);
    UNUSED(context);
}

namespace init_ut {
class LoopEventUnittest : public testing::Test {
public:
    LoopEventUnittest() {};
    virtual ~LoopEventUnittest() {};
    static void SetUpTestCase(void) {};
    static void TearDownTestCase(void) {};
    void SetUp() {};
    void TearDown() {};
    void TestBody(void) {};
    int CreateServerTask()
    {
        CheckTaskFlags(nullptr, EVENT_WRITE);
        ParamStreamInfo info = {};
        info.server = const_cast<char *>(PIPE_NAME);
        info.close = nullptr;
        info.recvMessage = nullptr;
        info.incomingConnect = OnIncomingConnect;
        return ParamServerCreate(&serverTask_, &info);
    }

    void StreamTaskTest ()
    {
        LE_StreamInfo streamInfo = {};
        streamInfo.recvMessage = OnReceiveRequest;
        streamInfo.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_CONNECT | TASK_TEST;
        streamInfo.server = (char *)"/data/testpipea";
        TaskHandle clientTaskHandle = nullptr;
        LE_AcceptStreamClient(LE_GetDefaultLoop(), (TaskHandle)serverTask_, &clientTaskHandle, &streamInfo);
        if (clientTaskHandle == nullptr) {
            return;
        }
        ((StreamConnectTask *)clientTaskHandle)->stream.base.handleEvent(LE_GetDefaultLoop(),
            (TaskHandle)clientTaskHandle, 0);
        ((StreamConnectTask *)clientTaskHandle)->stream.base.handleEvent(LE_GetDefaultLoop(),
            (TaskHandle)clientTaskHandle, EVENT_READ);

        TaskHandle clientTaskHandlec = nullptr;
        streamInfo.baseInfo.flags = TASK_STREAM | TASK_TCP | TASK_SERVER;
        streamInfo.server = (char *)"0.0.0.0:10110";
        LE_CreateStreamClient(LE_GetDefaultLoop(), &clientTaskHandlec, &streamInfo);
        if (clientTaskHandlec == nullptr) {
            return;
        }
        TaskHandle clientTaskHandled = nullptr;
        streamInfo.baseInfo.flags = TASK_STREAM | TASK_TCP | TASK_CONNECT;
        streamInfo.server = (char *)"127.0.0.1:10111";
        LE_CreateStreamClient(LE_GetDefaultLoop(), &clientTaskHandled, &streamInfo);
        if (clientTaskHandled == nullptr) {
            return;
        }
    }
    int LeTaskTest()
    {
        LE_StreamServerInfo info = {};
        info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER | TASK_TEST;
        info.server = (char *)"/data/testpipe";
        info.baseInfo.close = nullptr;
        info.incommingConnect = IncomingConnect;
        LE_CreateStreamServer(LE_GetDefaultLoop(), &serverTask_, &info);
        if (serverTask_ == nullptr) {
            return -1;
        }
        ((StreamServerTask *)serverTask_)->base.handleEvent(LE_GetDefaultLoop(), serverTask_, EVENT_READ);

        uint64_t eventId = 0;
        ParamStreamInfo paramStreamInfo = {};
        paramStreamInfo.flags = PARAM_TEST_FLAGS;
        paramStreamInfo.server = nullptr;
        paramStreamInfo.close = nullptr;
        paramStreamInfo.recvMessage = ProcessMessage;
        paramStreamInfo.incomingConnect = nullptr;
        ParamTaskPtr client = nullptr;
        int ret = ParamStreamCreate(&client, serverTask_, &paramStreamInfo, sizeof(ParamWatcher));
        PARAM_CHECK(ret == 0, return -1, "Failed to create client");

        BufferHandle handle = LE_CreateBuffer(LE_GetDefaultLoop(), 1 + sizeof(eventId));
        LE_Buffer *buffer = (LE_Buffer *)handle;
        AddBuffer((StreamTask *)client, buffer);
        ((StreamConnectTask *)client)->stream.base.handleEvent(LE_GetDefaultLoop(), (TaskHandle)(client), EVENT_WRITE);
        EXPECT_NE(LE_GetSendResult(handle), 0);

        ParamMessage *request = (ParamMessage *)CreateParamMessage(MSG_SET_PARAM, "name", sizeof(ParamMessage));
        ((StreamConnectTask *)client)->recvMessage(LE_GetDefaultLoop(), reinterpret_cast<uint8_t *>(request),
            sizeof(ParamMessage));

        LE_Buffer *next = nullptr;
        EXPECT_EQ(GetNextBuffer((StreamTask *)client, next), nullptr);
        ParamWatcher *watcher = (ParamWatcher *)ParamGetTaskUserData(client);
        PARAM_CHECK(watcher != nullptr, return -1, "Failed to get watcher");
        OH_ListInit(&watcher->triggerHead);
        LE_FreeBuffer(LE_GetDefaultLoop(), (TaskHandle)client, nullptr);
        return 0;
    }
    int ProcessEventTest()
    {
        ProcessEvent((EventLoop *)LE_GetDefaultLoop(), 1, EVENT_READ);
        LE_BaseInfo info = {TASK_EVENT, nullptr};
        int testfd = 65535; // 65535 is not exist fd
        BaseTask *task = CreateTask(LE_GetDefaultLoop(), testfd, &info, sizeof(StreamClientTask));
        if (task != nullptr) {
            task->handleEvent = TestHandleTaskEvent;
            ProcessEvent((EventLoop *)LE_GetDefaultLoop(), testfd, EVENT_READ);
        }
        return 0;
    }
    int ProcessasynEvent()
    {
        TaskHandle asynHandle = nullptr;
        LE_CreateAsyncTask(LE_GetDefaultLoop(), &asynHandle, ProcessAsyncEvent);
        if (asynHandle == nullptr) {
            return -1;
        }
        ((AsyncEventTask *)asynHandle)->stream.base.handleEvent(LE_GetDefaultLoop(), asynHandle, EVENT_READ);
        ((AsyncEventTask *)asynHandle)->stream.base.handleEvent(LE_GetDefaultLoop(), asynHandle, EVENT_WRITE);
        LE_StopAsyncTask(LE_GetDefaultLoop(), asynHandle);
        return 0;
    }
    int ProcessWatcherTask()
    {
        WatcherHandle handle = nullptr;
        LE_WatchInfo info = {};
        info.fd = -1;
        info.flags = WATCHER_ONCE;
        info.events = EVENT_READ;
        info.processEvent = ProcessWatchEventTest;
        LE_StartWatcher(LE_GetDefaultLoop(), &handle, &info, nullptr);
        if (handle == nullptr) {
            return -1;
        }
        ((WatcherTask *)handle)->base.handleEvent(LE_GetDefaultLoop(), (TaskHandle)handle, EVENT_READ);
        ((WatcherTask *)handle)->base.handleEvent(LE_GetDefaultLoop(), (TaskHandle)handle, 0);
        ((WatcherTask *)handle)->base.flags = WATCHER_ONCE;
        ((WatcherTask *)handle)->base.handleEvent(LE_GetDefaultLoop(), (TaskHandle)handle, EVENT_READ);
        LE_RemoveWatcher(LE_GetDefaultLoop(), handle);
        return 0;
    }
    int CreateSocketTest()
    {
        ParamTaskPtr serverTask = nullptr;
        LE_StreamServerInfo info = {};
        info.baseInfo.flags = TASK_PIPE | TASK_CONNECT | TASK_TEST;
        info.server = (char *)"/data/testpipe";
        info.baseInfo.close = nullptr;
        info.incommingConnect = IncomingConnect;
        info.socketId = 1111; // 1111 is test fd
        LE_CreateStreamServer(LE_GetDefaultLoop(), &serverTask, &info);
        EXPECT_NE(serverTask, nullptr);
        if (serverTask == nullptr) {
            return -1;
        }
        ((StreamServerTask *)serverTask)->base.taskId.fd = -1;
        OnIncomingConnect(LE_GetDefaultLoop(), serverTask);
        LE_GetSocketFd(serverTask);
        AcceptSocket(-1, TASK_PIPE);
        AcceptSocket(-1, TASK_TCP);
        AcceptSocket(-1, TASK_TEST);
        return 0;
    }

private:
    ParamTaskPtr serverTask_ = nullptr;
};

HWTEST_F(LoopEventUnittest, Init_LeTaskTest_001, TestSize.Level1)
{
    LoopEventUnittest loopevtest = LoopEventUnittest();
    int ret = loopevtest.LeTaskTest();
    EXPECT_EQ(ret, -1);
}
HWTEST_F(LoopEventUnittest, Init_TestRunServer_001, TestSize.Level1)
{
    LoopEventUnittest loopevtest = LoopEventUnittest();
    int ret = loopevtest.ProcessEventTest();
    EXPECT_EQ(ret, 0);
}
HWTEST_F(LoopEventUnittest, Init_TestProcessasynEvent_001, TestSize.Level1)
{
    LoopEventUnittest loopevtest = LoopEventUnittest();
    int ret = loopevtest.ProcessasynEvent();
    EXPECT_EQ(ret, 0);
}
HWTEST_F(LoopEventUnittest, Init_TestCreateSocketTest_001, TestSize.Level1)
{
    LoopEventUnittest loopevtest = LoopEventUnittest();
    int ret = loopevtest.CreateSocketTest();
    EXPECT_EQ(ret, 0);
}
HWTEST_F(LoopEventUnittest, Init_TestProcessWatcherTask_001, TestSize.Level1)
{
    LoopEventUnittest loopevtest = LoopEventUnittest();
    int ret = loopevtest.ProcessWatcherTask();
    EXPECT_EQ(ret, 0);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopAbnormal_001, TestSize.Level1)
{
    int ret = LE_StartWatcher(nullptr, nullptr, nullptr, nullptr);
    EXPECT_EQ(ret, LE_INVALID_PARAM);
    LE_WatchInfo info = {};
        info.fd = -1;
        info.flags = WATCHER_ONCE;
        info.events = EVENT_READ;
        info.processEvent = nullptr;
    ret = LE_StartWatcher(LE_GetDefaultLoop(), nullptr, &info, nullptr);
    EXPECT_EQ(ret, LE_INVALID_PARAM);
    ret = LE_StartWatcher(LE_GetDefaultLoop(), nullptr, nullptr, nullptr);
    EXPECT_EQ(ret, LE_INVALID_PARAM);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketTcp_001, TestSize.Level1)
{
    int fd = CreateSocket(TASK_TCP | TASK_SERVER, "127.0.0.1:18080");
    EXPECT_GT(fd, 0);
    if (fd > 0) {
        close(fd);
    }
}

HWTEST_F(LoopEventUnittest, Init_TestSocketTcpConnect_001, TestSize.Level1)
{
    int serverFd = CreateSocket(TASK_TCP | TASK_SERVER, "127.0.0.1:18081");
    ASSERT_GT(serverFd, 0);
    int clientFd = CreateSocket(TASK_TCP | TASK_CONNECT, "127.0.0.1:18081");
    EXPECT_GT(clientFd, 0);
    if (clientFd > 0) {
        close(clientFd);
    }
    if (serverFd > 0) {
        close(serverFd);
    }
}

HWTEST_F(LoopEventUnittest, Init_TestSocketPipeServer_001, TestSize.Level1)
{
    const char *pipePath = "/data/testpipe_ut_socket";
    int fd = CreateSocket(TASK_PIPE | TASK_SERVER, pipePath);
    EXPECT_GT(fd, 0);
    if (fd > 0) {
        int ret = listenSocket(fd, TASK_PIPE | TASK_SERVER, pipePath);
        EXPECT_EQ(ret, 0);
        close(fd);
    }
    unlink(pipePath);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketPipeConnect_001, TestSize.Level1)
{
    const char *pipePath = "/data/testpipe_ut_connect";
    int serverFd = CreateSocket(TASK_PIPE | TASK_SERVER, pipePath);
    ASSERT_GT(serverFd, 0);
    int clientFd = CreateSocket(TASK_PIPE | TASK_CONNECT, pipePath);
    EXPECT_GT(clientFd, 0);
    if (clientFd > 0) {
        close(clientFd);
    }
    if (serverFd > 0) {
        close(serverFd);
    }
    unlink(pipePath);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketPipePublic_001, TestSize.Level1)
{
    const char *pipePath = "/data/testpipe_ut_public";
    int fd = CreateSocket(TASK_PIPE | TASK_SERVER | TASK_PUBLIC, pipePath);
    EXPECT_GT(fd, 0);
    if (fd > 0) {
        close(fd);
    }
    unlink(pipePath);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketInvalid_001, TestSize.Level1)
{
    int fd = CreateSocket(TASK_TEST, "invalid");
    EXPECT_EQ(fd, -1);
    fd = CreateSocket(0, nullptr);
    EXPECT_EQ(fd, -1);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketAcceptPipe_001, TestSize.Level1)
{
    const char *pipePath = "/data/testpipe_ut_accept";
    int serverFd = CreateSocket(TASK_PIPE | TASK_SERVER, pipePath);
    ASSERT_GT(serverFd, 0);
    int clientFd = CreateSocket(TASK_PIPE | TASK_CONNECT, pipePath);
    ASSERT_GT(clientFd, 0);
    int acceptedFd = AcceptSocket(serverFd, TASK_PIPE);
    EXPECT_GE(acceptedFd, 0);
    if (acceptedFd >= 0) {
        close(acceptedFd);
    }
    close(clientFd);
    close(serverFd);
    unlink(pipePath);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketAcceptTcp_001, TestSize.Level1)
{
    int serverFd = CreateSocket(TASK_TCP | TASK_SERVER, "127.0.0.1:18090");
    ASSERT_GT(serverFd, 0);
    int clientFd = CreateSocket(TASK_TCP | TASK_CONNECT, "127.0.0.1:18090");
    ASSERT_GT(clientFd, 0);
    int acceptedFd = AcceptSocket(serverFd, TASK_TCP);
    EXPECT_GE(acceptedFd, 0);
    // Close the connecting socket first: the client side enters TIME_WAIT on
    // its ephemeral port, so the fixed 18090 listen port never gets stuck in
    // TIME_WAIT and reruns do not hit EADDRINUSE. Residual race (both ends
    // closing simultaneously -> CLOSING) remains, low probability, fails loud.
    close(clientFd);
    if (acceptedFd >= 0) {
        close(acceptedFd);
    }
    close(serverFd);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketListenInvalid_001, TestSize.Level1)
{
    int ret = listenSocket(-1, TASK_TCP | TASK_SERVER, "127.0.0.1:18082");
    EXPECT_NE(ret, 0);
    ret = listenSocket(-1, TASK_PIPE | TASK_SERVER, "/data/testpipe_listen");
    EXPECT_NE(ret, 0);
    ret = listenSocket(-1, TASK_TEST, "invalid");
    EXPECT_EQ(ret, 0);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketAcceptInvalid_001, TestSize.Level1)
{
    int fd = AcceptSocket(-1, TASK_TCP);
    EXPECT_LT(fd, 0);
    fd = AcceptSocket(-1, TASK_PIPE);
    EXPECT_LT(fd, 0);
    fd = AcceptSocket(-1, TASK_TEST);
    EXPECT_LT(fd, 0);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopIdle_001, TestSize.Level1)
{
    int ret = LE_DelayProc(LE_GetDefaultLoop(), nullptr, nullptr);
    ASSERT_NE(ret, 0);
    LE_DelIdle(nullptr);
}

static int g_idleCallCount = 0;
static void TestIdleCallback(IdleHandle handle, void *context)
{
    g_idleCallCount++;
    UNUSED(handle);
    UNUSED(context);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopIdle_002, TestSize.Level1)
{
    g_idleCallCount = 0;
    IdleHandle handle = nullptr;
    LE_STATUS ret = LE_AddIdle(LE_GetDefaultLoop(), &handle, TestIdleCallback, nullptr, 1);
    EXPECT_EQ(ret, LE_SUCCESS);
    ASSERT_NE(handle, nullptr);
    LE_RunIdle(LE_GetDefaultLoop());
    EXPECT_EQ(g_idleCallCount, 1);
    LE_DelIdle(handle);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopIdle_003, TestSize.Level1)
{
    g_idleCallCount = 0;
    IdleHandle handle = nullptr;
    LE_STATUS ret = LE_AddIdle(LE_GetDefaultLoop(), &handle, TestIdleCallback, nullptr, 1);
    EXPECT_EQ(ret, LE_SUCCESS);
    ASSERT_NE(handle, nullptr);
    LE_RunIdle(LE_GetDefaultLoop());
    EXPECT_EQ(g_idleCallCount, 1);
    LE_RunIdle(LE_GetDefaultLoop());
    EXPECT_EQ(g_idleCallCount, 2);
    LE_DelIdle(handle);
    LE_RunIdle(LE_GetDefaultLoop());
    EXPECT_EQ(g_idleCallCount, 2);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopIdle_004, TestSize.Level1)
{
    g_idleCallCount = 0;
    int ret = LE_DelayProc(LE_GetDefaultLoop(), TestIdleCallback, nullptr);
    EXPECT_EQ(ret, LE_SUCCESS);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopIdle_005, TestSize.Level1)
{
    LE_STATUS ret = LE_AddIdle(nullptr, nullptr, nullptr, nullptr, 0);
    EXPECT_NE(ret, LE_SUCCESS);
    LE_RunIdle(nullptr);
}

HWTEST_F(LoopEventUnittest, Init_TestLEFreeBuffer_001, TestSize.Level1)
{
    uint64_t eventId = 0;
    BufferHandle handle = LE_CreateBuffer(LE_GetDefaultLoop(), 1 + sizeof(eventId));
    ASSERT_NE(handle, nullptr);
    LE_FreeBuffer(LE_GetDefaultLoop(), nullptr, handle);
}

HWTEST_F(LoopEventUnittest, Init_TestGetNextBuffer_001, TestSize.Level1)
{
    StreamTask task = {};
    LoopMutexInit(&task.mutex);
    OH_ListInit(&task.buffHead);
    EXPECT_EQ(GetNextBuffer(&task, nullptr), nullptr);
    LoopMutexDestroy(&task.mutex);
}

HWTEST_F(LoopEventUnittest, Init_TestGetNextBuffer_002, TestSize.Level1)
{
    StreamTask task = {};
    LoopMutexInit(&task.mutex);
    OH_ListInit(&task.buffHead);
    LE_Buffer *first = CreateBuffer(1);
    LE_Buffer *second = CreateBuffer(1);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    AddBuffer(&task, first);
    AddBuffer(&task, second);
    EXPECT_EQ(GetNextBuffer(&task, nullptr), first);
    FreeBuffer(nullptr, nullptr, first);
    FreeBuffer(nullptr, nullptr, second);
    LoopMutexDestroy(&task.mutex);
}

HWTEST_F(LoopEventUnittest, Init_TestGetNextBuffer_003, TestSize.Level1)
{
    StreamTask task = {};
    LoopMutexInit(&task.mutex);
    OH_ListInit(&task.buffHead);
    LE_Buffer *first = CreateBuffer(1);
    LE_Buffer *second = CreateBuffer(1);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    AddBuffer(&task, first);
    AddBuffer(&task, second);
    EXPECT_EQ(GetNextBuffer(&task, first), second);
    FreeBuffer(nullptr, nullptr, first);
    FreeBuffer(nullptr, nullptr, second);
    LoopMutexDestroy(&task.mutex);
}

HWTEST_F(LoopEventUnittest, Init_TestGetNextBuffer_004, TestSize.Level1)
{
    StreamTask task = {};
    LoopMutexInit(&task.mutex);
    OH_ListInit(&task.buffHead);
    LE_Buffer *first = CreateBuffer(1);
    LE_Buffer *second = CreateBuffer(1);
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    AddBuffer(&task, first);
    AddBuffer(&task, second);
    EXPECT_EQ(GetNextBuffer(&task, second), nullptr);
    FreeBuffer(nullptr, nullptr, first);
    FreeBuffer(nullptr, nullptr, second);
    LoopMutexDestroy(&task.mutex);
}
}  // namespace init_ut
