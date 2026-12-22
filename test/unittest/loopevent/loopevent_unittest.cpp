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
#include <climits>
#include <cstddef>
#include <netinet/in.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <sys/stat.h>

#include "le_timer.h"

#ifndef LOOPEVENT_PRODUCT_TEST
#include "begetctl.h"
#include "init.h"
#endif
#include "init_hashmap.h"
#include "init_param.h"
#include "init_utils.h"
#include "le_epoll.h"
#include "le_idle.h"
#include "le_signal.h"
#include "func_wrapper.h"
#include "le_loop.h"
#include "le_socket.h"
#include "le_task.h"
#include "loop_event.h"
#ifndef LOOPEVENT_PRODUCT_TEST
#include "param_manager.h"
#include "trigger_manager.h"
#endif
#include "param_message.h"
#include "param_utils.h"

using namespace testing::ext;
using namespace std;

extern "C" LE_STATUS CreateEpollLoopForTest(EventLoop **loop, uint32_t maxevents, uint32_t timeout)
    __asm__("CreateEpollLoop");
extern "C" LE_STATUS TestGetSockaddrFromServer(const char *server, struct sockaddr_in *addr);
extern "C" void TestDoAsyncEvent(const LoopHandle loop, const TaskHandle task);
extern "C" BaseTask *TestCreateTaskWithAddFailure(
    const LoopHandle loop, int fd, const LE_BaseInfo *info, uint32_t size);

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

#ifndef LOOPEVENT_PRODUCT_TEST
static LE_STATUS TestHandleTaskEvent(const LoopHandle loop, const TaskHandle task, uint32_t oper)
{
    return LE_SUCCESS;
}
#endif

static void OnReceiveRequest(const TaskHandle task, const uint8_t *buffer, uint32_t nread)
{
    UNUSED(task);
    UNUSED(buffer);
    UNUSED(nread);
}

#ifndef LOOPEVENT_PRODUCT_TEST
static void ProcessAsyncEvent(const TaskHandle taskHandle, uint64_t eventId, const uint8_t *buffer, uint32_t buffLen)
{
    UNUSED(taskHandle);
    UNUSED(eventId);
    UNUSED(buffer);
    UNUSED(buffLen);
}
#endif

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

static bool g_loopSocketFailure = false;
static bool g_loopListenFailure = false;
static int g_loopSocketOptionFailure = 0;
static int g_loopMockSocketFd = -1;
static bool g_loopEventfdFailure = false;
static bool g_loopEpollFailure = false;
static bool g_loopSignalfdFailure = false;
static bool g_loopChmodFailure = false;
static int g_loopSignalFd = -1;

extern "C" {
int LoopRealEpollCreate(int size) __asm__("__real_epoll_create");
int LoopWrapEpollCreate(int size) __asm__("__wrap_epoll_create");
int LoopRealEventfd(unsigned int count, int flags) __asm__("__real_eventfd");
int LoopWrapEventfd(unsigned int count, int flags) __asm__("__wrap_eventfd");
int LoopRealSignalfd(int fd, const sigset_t *mask, int flags) __asm__("__real_signalfd");
int LoopWrapSignalfd(int fd, const sigset_t *mask, int flags) __asm__("__wrap_signalfd");
int LoopRealChmod(const char *path, mode_t mode) __asm__("__real_chmod");
int LoopWrapChmod(const char *path, mode_t mode) __asm__("__wrap_chmod");
int LoopRealSocket(int domain, int type, int protocol) __asm__("__real_socket");
int LoopWrapSocket(int domain, int type, int protocol) __asm__("__wrap_socket");
int LoopRealListen(int fd, int backlog) __asm__("__real_listen");
int LoopWrapListen(int fd, int backlog) __asm__("__wrap_listen");
int LoopRealSetsockopt(int fd, int level, int option, const void *value, socklen_t size)
    __asm__("__real_setsockopt");
int LoopWrapSetsockopt(int fd, int level, int option, const void *value, socklen_t size)
    __asm__("__wrap_setsockopt");

int LoopWrapEpollCreate(int size)
{
    if (g_loopEpollFailure) {
        errno = EMFILE;
        return -1;
    }
    return LoopRealEpollCreate(size);
}

int LoopWrapEventfd(unsigned int count, int flags)
{
    if (g_loopEventfdFailure) {
        errno = EMFILE;
        return -1;
    }
    return LoopRealEventfd(count, flags);
}

int LoopWrapSignalfd(int fd, const sigset_t *mask, int flags)
{
    if (g_loopSignalfdFailure) {
        errno = EMFILE;
        return -1;
    }
    int result = LoopRealSignalfd(fd, mask, flags);
    if (fd < 0) {
        g_loopSignalFd = result;
    }
    return result;
}

int LoopWrapChmod(const char *path, mode_t mode)
{
    if (g_loopChmodFailure) {
        errno = EPERM;
        return -1;
    }
    return LoopRealChmod(path, mode);
}

int LoopWrapSocket(int domain, int type, int protocol)
{
    if (g_loopSocketFailure) {
        errno = EMFILE;
        return -1;
    }
    int fd = LoopRealSocket(domain, type, protocol);
    if (g_loopSocketOptionFailure != 0 || g_loopListenFailure || g_loopChmodFailure) {
        g_loopMockSocketFd = fd;
    }
    return fd;
}

int LoopWrapListen(int fd, int backlog)
{
    if (g_loopListenFailure) {
        errno = EIO;
        return -1;
    }
    return LoopRealListen(fd, backlog);
}

int LoopWrapSetsockopt(int fd, int level, int option, const void *value, socklen_t size)
{
    if (g_loopSocketOptionFailure != 0 && option == g_loopSocketOptionFailure) {
        errno = EINVAL;
        return -1;
    }
    return LoopRealSetsockopt(fd, level, option, value, size);
}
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
#ifndef LOOPEVENT_PRODUCT_TEST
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
#endif
};

// These cases also exercise the parameter service in init_unittest.
#ifndef LOOPEVENT_PRODUCT_TEST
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

#endif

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

static int g_asyncCallbackCount = 0;
static uint64_t g_asyncEventId = 0;
static uint32_t g_asyncDataSize = 0;

static void TestAsyncResult(const TaskHandle task, uint64_t eventId, const uint8_t *buffer, uint32_t size)
{
    g_asyncCallbackCount++;
    g_asyncEventId = eventId;
    g_asyncDataSize = size;
}

static void TestWatcherEvents(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    *events = *reinterpret_cast<const uint32_t *>(context);
}

HWTEST_F(LoopEventUnittest, Init_TestBufferBoundary_001, TestSize.Level1)
{
    EXPECT_EQ(LE_CreateBuffer(nullptr, LOOP_MAX_BUFFER), nullptr);
    EXPECT_EQ(LE_GetBufferInfo(nullptr, nullptr, nullptr), nullptr);
    EXPECT_EQ(LE_GetUserData(nullptr), nullptr);
    EXPECT_EQ(LE_GetSendResult(nullptr), 0);
    BufferHandle buffer = LE_CreateBuffer(nullptr, 0);
    ASSERT_NE(buffer, nullptr);
    uint32_t dataSize = 1;
    uint32_t bufferSize = 1;
    EXPECT_NE(LE_GetBufferInfo(buffer, &dataSize, &bufferSize), nullptr);
    EXPECT_EQ(dataSize, 0);
    EXPECT_EQ(bufferSize, 0);
    EXPECT_NE(LE_GetBufferInfo(buffer, nullptr, nullptr), nullptr);
    LE_FreeBuffer(nullptr, nullptr, buffer);
    LE_FreeBuffer(nullptr, nullptr, nullptr);
}

HWTEST_F(LoopEventUnittest, Init_TestTaskSizeBoundary_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    LE_BaseInfo info = {TASK_WATCHER, nullptr, 0};
    EXPECT_EQ(CreateTask(loop, -1, &info, LOOP_MAX_BUFFER), nullptr);
    info.userDataSize = LOOP_MAX_BUFFER - 1;
    EXPECT_EQ(CreateTask(loop, -1, &info, sizeof(BaseTask)), nullptr);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestAsyncInvalid_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    EXPECT_EQ(LE_CreateAsyncTask(nullptr, &task, TestAsyncResult), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateAsyncTask(loop, nullptr, TestAsyncResult), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateAsyncTask(loop, &task, nullptr), LE_INVALID_PARAM);
    EXPECT_EQ(LE_StartAsyncEvent(nullptr, nullptr, 0, nullptr, 0), LE_INVALID_PARAM);
    EXPECT_EQ(LE_StartAsyncEvent(loop, nullptr, 0, nullptr, 0), LE_INVALID_PARAM);
    LE_StopAsyncTask(nullptr, nullptr);
    LE_StopAsyncTask(loop, nullptr);
    LE_CloseTask(nullptr, nullptr);
    LE_CloseTask(loop, nullptr);
    LE_RunLoop(nullptr);
    LE_StopLoop(nullptr);
    LE_CloseLoop(nullptr);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestAsyncQueue_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &task, TestAsyncResult), LE_SUCCESS);
    auto *asyncTask = reinterpret_cast<AsyncEventTask *>(task);
    EXPECT_EQ(asyncTask->stream.base.handleEvent(nullptr, task, EVENT_READ), LE_INVALID_PARAM);
    EXPECT_EQ(asyncTask->stream.base.handleEvent(loop, nullptr, EVENT_READ), LE_INVALID_PARAM);
    g_asyncCallbackCount = 0;
    const uint8_t payload[] = "abc";
    ASSERT_EQ(LE_StartAsyncEvent(loop, task, 11, payload, sizeof(payload)), LE_SUCCESS);
    ASSERT_EQ(LE_StartAsyncEvent(loop, task, 12, nullptr, 0), LE_SUCCESS);
    LE_Buffer *first = GetFirstBuffer(&asyncTask->stream);
    ASSERT_NE(first, nullptr);
    LE_Buffer *second = GetNextBuffer(&asyncTask->stream, first);
    ASSERT_NE(second, nullptr);
    EXPECT_EQ(GetNextBuffer(&asyncTask->stream, nullptr), first);
    EXPECT_EQ(GetNextBuffer(&asyncTask->stream, second), nullptr);
    EXPECT_FALSE(IsBufferEmpty(&asyncTask->stream));
    EXPECT_EQ(asyncTask->stream.base.handleEvent(loop, task, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_asyncCallbackCount, 1);
    EXPECT_EQ(g_asyncEventId, 11);
    EXPECT_EQ(g_asyncDataSize, sizeof(payload));
    EXPECT_EQ(asyncTask->stream.base.handleEvent(loop, task, EVENT_WRITE), LE_SUCCESS);
    EXPECT_EQ(g_asyncCallbackCount, 1);
    EXPECT_EQ(asyncTask->stream.base.handleEvent(loop, task, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_asyncCallbackCount, 2);
    EXPECT_EQ(g_asyncEventId, 12);
    EXPECT_EQ(g_asyncDataSize, 0);
    EXPECT_TRUE(IsBufferEmpty(&asyncTask->stream));
    LE_StopAsyncTask(loop, task);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSendInvalid_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &task, TestAsyncResult), LE_SUCCESS);
    BufferHandle buffer = LE_CreateBuffer(loop, 8);
    ASSERT_NE(buffer, nullptr);
    EXPECT_EQ(LE_Send(nullptr, task, buffer, 0), LE_INVALID_PARAM);
    EXPECT_EQ(LE_Send(loop, task, nullptr, 0), LE_INVALID_PARAM);
    EXPECT_EQ(LE_Send(loop, nullptr, buffer, 0), LE_INVALID_TASK);
    reinterpret_cast<BaseTask *>(task)->flags |= TASK_FLAGS_INVALID;
    EXPECT_EQ(LE_Send(loop, task, buffer, 0), LE_INVALID_TASK);
    LE_StopAsyncTask(loop, task);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestWatcherInvalidInfo_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    WatcherHandle watcher = nullptr;
    LE_WatchInfo info = {};
    EXPECT_EQ(LE_StartWatcher(loop, &watcher, nullptr, nullptr), LE_INVALID_PARAM);
    EXPECT_EQ(LE_StartWatcher(loop, &watcher, &info, nullptr), LE_INVALID_PARAM);
    LE_RemoveWatcher(nullptr, nullptr);
    LE_RemoveWatcher(loop, nullptr);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestWatcherChangeEvents_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GE(fd, 0);
    uint32_t events = EVENT_WRITE;
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = TestWatcherEvents;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, &events), LE_SUCCESS);
    auto *task = reinterpret_cast<WatcherTask *>(watcher);
    EXPECT_EQ(task->base.handleEvent(loop, nullptr, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(task->base.handleEvent(loop, watcher, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(task->events, EVENT_WRITE);
    task->base.dumpTaskInfo(nullptr);
    task->base.dumpTaskInfo(watcher);
    EXPECT_EQ(task->base.handleEvent(loop, watcher, EVENT_WRITE), LE_SUCCESS);
    events = 0;
    EXPECT_EQ(task->base.handleEvent(loop, watcher, EVENT_WRITE), LE_SUCCESS);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), nullptr);
    LE_RemoveWatcher(loop, watcher);
    close(fd);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestEpollInvalid_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    auto *eventLoop = reinterpret_cast<EventLoop *>(loop);
    LE_BaseInfo info = {TASK_WATCHER, nullptr, 0};
    BaseTask *task = CreateTask(loop, -1, &info, sizeof(BaseTask));
    ASSERT_NE(task, nullptr);
    EXPECT_EQ(eventLoop->addEvent(nullptr, task, EVENT_READ), LE_FAILURE);
    EXPECT_EQ(eventLoop->modEvent(nullptr, task, EVENT_WRITE), LE_FAILURE);
    EXPECT_EQ(eventLoop->delEvent(nullptr, -1, EVENT_READ), LE_FAILURE);
    EXPECT_EQ(eventLoop->runLoop(nullptr), LE_FAILURE);
    EXPECT_EQ(eventLoop->close(nullptr), LE_FAILURE);
    EXPECT_EQ(eventLoop->addEvent(eventLoop, task, EVENT_READ), LE_FAILURE);
    EXPECT_EQ(eventLoop->modEvent(eventLoop, task, EVENT_WRITE), LE_FAILURE);
    EXPECT_EQ(eventLoop->delEvent(eventLoop, -1, EVENT_READ), LE_FAILURE);
    EXPECT_EQ(CreateEpollLoopForTest(nullptr, 1, 0), LE_FAILURE);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}


static int g_signalCallbackCount = 0;
static void TestSignalResult(const struct signalfd_siginfo *info)
{
    if (info->ssi_signo == SIGUSR1) {
        g_signalCallbackCount++;
    }
}

HWTEST_F(LoopEventUnittest, Init_TestSignalInvalid_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    SignalHandle signal = nullptr;
    EXPECT_EQ(LE_CreateSignalTask(nullptr, &signal, TestSignalResult), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateSignalTask(loop, nullptr, TestSignalResult), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateSignalTask(loop, &signal, nullptr), LE_FAILURE);
    EXPECT_EQ(LE_AddSignal(nullptr, nullptr, SIGUSR1), LE_INVALID_PARAM);
    EXPECT_EQ(LE_AddSignal(loop, nullptr, SIGUSR1), LE_INVALID_PARAM);
    EXPECT_EQ(LE_RemoveSignal(nullptr, nullptr, SIGUSR1), LE_INVALID_PARAM);
    EXPECT_EQ(LE_RemoveSignal(loop, nullptr, SIGUSR1), LE_INVALID_PARAM);
    LE_CloseSignalTask(nullptr, nullptr);
    LE_CloseSignalTask(loop, nullptr);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSignalDelivery_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    sigset_t oldMask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &oldMask), 0);
    SignalHandle signal = nullptr;
    ASSERT_EQ(LE_CreateSignalTask(loop, &signal, TestSignalResult), LE_SUCCESS);
    auto *task = reinterpret_cast<BaseTask *>(signal);
    task->dumpTaskInfo(nullptr);
    task->dumpTaskInfo(signal);
    EXPECT_EQ(task->handleEvent(loop, signal, EVENT_READ), LE_FAILURE);
    ASSERT_EQ(LE_AddSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    task->dumpTaskInfo(signal);
    g_signalCallbackCount = 0;
    ASSERT_EQ(raise(SIGUSR1), 0);
    EXPECT_EQ(task->handleEvent(loop, signal, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_signalCallbackCount, 1);
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    LE_CloseSignalTask(loop, signal);
    EXPECT_EQ(sigprocmask(SIG_SETMASK, &oldMask, nullptr), 0);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestStreamInvalid_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    LE_StreamServerInfo server = {};
    EXPECT_EQ(LE_CreateStreamServer(nullptr, &task, &server), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateStreamServer(loop, nullptr, &server), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateStreamServer(loop, &task, nullptr), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateStreamServer(loop, &task, &server), LE_INVALID_PARAM);
    server.server = const_cast<char *>("/data/local/tmp/loopevent_invalid");
    EXPECT_EQ(LE_CreateStreamServer(loop, &task, &server), LE_INVALID_PARAM);
    server.incommingConnect = IncomingConnect;
    EXPECT_EQ(LE_CreateStreamServer(loop, &task, &server), LE_FAILURE);
    LE_StreamInfo client = {};
    EXPECT_EQ(LE_CreateStreamClient(nullptr, &task, &client), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateStreamClient(loop, nullptr, &client), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateStreamClient(loop, &task, nullptr), LE_INVALID_PARAM);
    EXPECT_EQ(LE_CreateStreamClient(loop, &task, &client), LE_FAILURE);
    client.recvMessage = OnReceiveRequest;
    EXPECT_EQ(LE_CreateStreamClient(loop, &task, &client), LE_FAILURE);
    EXPECT_EQ(LE_AcceptStreamClient(nullptr, nullptr, &task, &client), LE_INVALID_PARAM);
    EXPECT_EQ(LE_AcceptStreamClient(loop, nullptr, &task, nullptr), LE_INVALID_PARAM);
    EXPECT_EQ(LE_AcceptStreamClient(loop, nullptr, &task, &client), LE_INVALID_PARAM);
    BaseTask base = {};
    EXPECT_EQ(LE_AcceptStreamClient(loop, reinterpret_cast<TaskHandle>(&base), nullptr, &client), LE_INVALID_PARAM);
    client.recvMessage = nullptr;
    EXPECT_EQ(LE_AcceptStreamClient(loop, reinterpret_cast<TaskHandle>(&base), &task, &client), LE_INVALID_PARAM);
    LE_CloseStreamTask(nullptr, nullptr);
    LE_CloseStreamTask(loop, nullptr);
    EXPECT_EQ(LE_GetSocketFd(nullptr), -1);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int g_streamCallbackCount = 0;
static void *TestMallocFailure(size_t size);
static int TestRecvError(const TaskHandle task, uint8_t *buffer, int size, int flags)
{
    errno = EIO;
    return -1;
}

static int TestRecvRetry(const TaskHandle task, uint8_t *buffer, int size, int flags)
{
    const int wouldBlockAttempt = 2;
    g_streamCallbackCount++;
    if (g_streamCallbackCount == 1) {
        errno = EINTR;
        return -1;
    }
    if (g_streamCallbackCount == wouldBlockAttempt) {
        errno = EWOULDBLOCK;
        return -1;
    }
    buffer[0] = 'a';
    return 1;
}

static void TestStreamResult(const TaskHandle task, const uint8_t *buffer, uint32_t size)
{
    EXPECT_EQ(size, 1);
    EXPECT_EQ(buffer[0], 'a');
}

HWTEST_F(LoopEventUnittest, Init_TestStreamReceive_001, TestSize.Level1)
{
    const int expectedReceiveAttempts = 3;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_CONNECT | TASK_TEST;
    info.recvMessage = TestStreamResult;
    info.handleRecvMsg = TestRecvRetry;
    BaseTask server = {};
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_AcceptStreamClient(loop, reinterpret_cast<TaskHandle>(&server), &client, &info), LE_SUCCESS);
    auto *task = reinterpret_cast<StreamConnectTask *>(client);
    g_streamCallbackCount = 0;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_streamCallbackCount, expectedReceiveAttempts);
    UpdateMallocFunc(TestMallocFailure);
    LE_STATUS ret = task->stream.base.handleEvent(loop, client, EVENT_READ);
    UpdateMallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    task->handleRecvMsg = TestRecvError;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_READ), LE_DIS_CONNECTED);
    task->stream.base.dumpTaskInfo(nullptr);
    task->stream.base.dumpTaskInfo(client);
    LE_CloseStreamTask(loop, client);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static void *TestCallocFailure(size_t count, size_t size)
{
    return nullptr;
}

HWTEST_F(LoopEventUnittest, Init_TestTaskAllocationFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    LE_BaseInfo info = {TASK_WATCHER, nullptr, 0};
    UpdateCallocFunc(TestCallocFailure);
    BaseTask *task = CreateTask(loop, -1, &info, sizeof(BaseTask));
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(task, nullptr);
    IdleHandle idle = nullptr;
    UpdateCallocFunc(TestCallocFailure);
    LE_STATUS ret = LE_AddIdle(loop, &idle, TestIdleCallback, nullptr, 0);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    TaskHandle async = nullptr;
    UpdateCallocFunc(TestCallocFailure);
    ret = LE_CreateAsyncTask(loop, &async, TestAsyncResult);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    LE_WatchInfo watch = {};
    watch.fd = -1;
    watch.events = EVENT_READ;
    watch.processEvent = ProcessWatchEventTest;
    WatcherHandle watcher = nullptr;
    UpdateCallocFunc(TestCallocFailure);
    ret = LE_StartWatcher(loop, &watcher, &watch, nullptr);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketInvalidModes_001, TestSize.Level1)
{
    EXPECT_EQ(CreateSocket(TASK_TCP, "127.0.0.1:0"), -1);
    EXPECT_EQ(CreateSocket(TASK_PIPE, "/data/local/tmp/loopevent_none"), -1);
    EXPECT_EQ(CreateSocket(TASK_PIPE | TASK_CONNECT, "/data/local/tmp/loopevent_missing/socket"), -1);
    EXPECT_EQ(CreateSocket(TASK_PIPE | TASK_SERVER, "/data/local/tmp/loopevent_missing/socket"), -1);
    EXPECT_EQ(listenSocket(-1, TASK_PIPE, nullptr), 0);
}

static int g_sendResult = 0;
static int g_sendCount = 0;
static void TestSendResult(const TaskHandle task, BufferHandle buffer)
{
    g_sendCount++;
    g_sendResult = LE_GetSendResult(buffer);
}

static void TestStreamConnected(const TaskHandle task)
{
    g_streamCallbackCount++;
}

static int TestIncomingFailure(LoopHandle loop, TaskHandle server)
{
    return LE_FAILURE;
}

static void TestStreamSendEvents(LoopHandle loop, TaskHandle client)
{
    const uint32_t bufferCapacity = 64;
    const size_t keyOffset = offsetof(ParamMessage, key);
    const int expectedSendCount = 2;
    auto *task = reinterpret_cast<StreamClientTask *>(client);
    BufferHandle buffer = LE_CreateBuffer(loop, bufferCapacity);
    ASSERT_NE(buffer, nullptr);
    uint32_t bufferSize = 0;
    uint8_t *data = LE_GetBufferInfo(buffer, nullptr, &bufferSize);
    ASSERT_NE(data, nullptr);
    ASSERT_GT(bufferSize, keyOffset);
    ASSERT_EQ(memset_s(data, bufferSize, 0, bufferSize), 0);
    ASSERT_EQ(strcpy_s(reinterpret_cast<char *>(data) + keyOffset, bufferSize - keyOffset,
        "bootevent.boot.completed"), 0);
    ASSERT_EQ(LE_Send(loop, client, buffer, bufferSize), LE_SUCCESS);
    g_sendCount = 0;
    g_streamCallbackCount = 0;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_WRITE), LE_SUCCESS);
    EXPECT_EQ(g_sendCount, 1);
    EXPECT_EQ(g_sendResult, 0);
    EXPECT_EQ(g_streamCallbackCount, 1);
    buffer = LE_CreateBuffer(loop, bufferCapacity);
    ASSERT_NE(buffer, nullptr);
    data = LE_GetBufferInfo(buffer, nullptr, &bufferSize);
    ASSERT_NE(data, nullptr);
    ASSERT_EQ(memset_s(data, bufferSize, 0, bufferSize), 0);
    ASSERT_EQ(LE_Send(loop, client, buffer, bufferSize), LE_SUCCESS);
    int fd = task->stream.base.taskId.fd;
    task->stream.base.taskId.fd = -1;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_WRITE), LE_SUCCESS);
    task->stream.base.taskId.fd = fd;
    EXPECT_EQ(g_sendCount, expectedSendCount);
    EXPECT_NE(g_sendResult, 0);
}

HWTEST_F(LoopEventUnittest, Init_TestStreamClientEvents_001, TestSize.Level1)
{
    const int expectedReceiveAttempts = 3;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    const char *path = "/data/local/tmp/loopevent_client_coverage";
    LE_StreamServerInfo serverInfo = {};
    serverInfo.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
    serverInfo.server = const_cast<char *>(path);
    serverInfo.incommingConnect = TestIncomingFailure;
    TaskHandle server = nullptr;
    ASSERT_EQ(LE_CreateStreamServer(loop, &server, &serverInfo), LE_SUCCESS);
    auto *serverTask = reinterpret_cast<BaseTask *>(server);
    serverTask->dumpTaskInfo(nullptr);
    serverTask->dumpTaskInfo(server);
    EXPECT_EQ(serverTask->handleEvent(loop, server, EVENT_WRITE), LE_FAILURE);
    EXPECT_EQ(serverTask->handleEvent(loop, server, EVENT_READ), LE_SUCCESS);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_CONNECT;
    info.server = const_cast<char *>(path);
    info.recvMessage = TestStreamResult;
    info.connectComplete = TestStreamConnected;
    info.disConnectComplete = TestStreamConnected;
    info.sendMessageComplete = TestSendResult;
    info.handleRecvMsg = TestRecvRetry;
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_CreateStreamClient(loop, &client, &info), LE_SUCCESS);
    auto *task = reinterpret_cast<StreamClientTask *>(client);
    TestStreamSendEvents(loop, client);
    g_streamCallbackCount = 0;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_streamCallbackCount, expectedReceiveAttempts);
    UpdateMallocFunc(TestMallocFailure);
    LE_STATUS ret = task->stream.base.handleEvent(loop, client, EVENT_READ);
    UpdateMallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    task->handleRecvMsg = TestRecvError;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_READ), LE_DIS_CONNECTED);
    LE_CloseStreamTask(loop, server);
    unlink(path);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int TestFcntlFailure(int fd, int flag, unsigned long arg)
{
    errno = EBADF;
    return -1;
}

HWTEST_F(LoopEventUnittest, Init_TestEpollInvalidDescriptor_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    auto *epoll = reinterpret_cast<EventEpoll *>(loop);
    BaseTask task = {};
    int fd = epoll->epollFd;
    epoll->epollFd = -1;
    EXPECT_EQ(epoll->loop.addEvent(&epoll->loop, &task, EVENT_READ), LE_FAILURE);
    EXPECT_EQ(epoll->loop.modEvent(&epoll->loop, &task, EVENT_WRITE), LE_FAILURE);
    EXPECT_EQ(epoll->loop.delEvent(&epoll->loop, 0, EVENT_READ), LE_FAILURE);
    EXPECT_EQ(epoll->loop.runLoop(&epoll->loop), LE_FAILURE);
    epoll->epollFd = fd;
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
    EventLoop *rawLoop = nullptr;
    g_loopEpollFailure = true;
    LE_STATUS ret = CreateEpollLoopForTest(&rawLoop, 1, 0);
    g_loopEpollFailure = false;
    EXPECT_EQ(ret, LE_FAILURE);
    EXPECT_EQ(rawLoop, nullptr);
    UpdateFcntlFunc(TestFcntlFailure, -1);
    ret = CreateEpollLoopForTest(&rawLoop, 1, 0);
    UpdateFcntlFunc(nullptr, -1);
    EXPECT_EQ(ret, LE_SUCCESS);
    ASSERT_NE(rawLoop, nullptr);
    EXPECT_EQ(rawLoop->close(rawLoop), LE_SUCCESS);
}

HWTEST_F(LoopEventUnittest, Init_TestAsyncDrain_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle handle = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &handle, TestAsyncResult), LE_SUCCESS);
    auto *task = reinterpret_cast<AsyncEventTask *>(handle);
    task->stream.base.dumpTaskInfo(nullptr);
    task->stream.base.dumpTaskInfo(handle);
    uint8_t data = 1;
    ASSERT_EQ(LE_StartAsyncEvent(loop, handle, 21, &data, 0), LE_SUCCESS);
    ASSERT_EQ(LE_StartAsyncEvent(loop, handle, 22, nullptr, 0), LE_SUCCESS);
    g_asyncCallbackCount = 0;
    LE_DoAsyncEvent(loop, handle);
    EXPECT_EQ(g_asyncCallbackCount, 2);
    EXPECT_TRUE(IsBufferEmpty(&task->stream));
    EXPECT_EQ(task->stream.base.handleEvent(loop, handle, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_asyncCallbackCount, 2);
    LE_StopAsyncTask(loop, handle);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static void TestUnusedTimer(const TimerHandle timer, void *context)
{
}

HWTEST_F(LoopEventUnittest, Init_TestTaskCloseTimer_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle timer = nullptr;
    ASSERT_EQ(LE_CreateTimer(loop, &timer, TestUnusedTimer, nullptr), LE_SUCCESS);
    LE_CloseTask(loop, timer);
    EXPECT_EQ(CheckTaskFlags(nullptr, TASK_STREAM), 0);
    LE_BaseInfo info = {TASK_WATCHER, nullptr, 0};
    BaseTask *task = CreateTask(loop, -1, &info, sizeof(BaseTask));
    ASSERT_NE(task, nullptr);
    DelTask(reinterpret_cast<EventLoop *>(loop), task);
    LE_CloseTask(loop, reinterpret_cast<TaskHandle>(task));
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static void *TestMallocFailure(size_t size)
{
    return nullptr;
}

HWTEST_F(LoopEventUnittest, Init_TestMallocFailure_001, TestSize.Level1)
{
    LoopHandle failedLoop = nullptr;
    UpdateMallocFunc(TestMallocFailure);
    LE_STATUS ret = LE_CreateLoop(&failedLoop);
    UpdateMallocFunc(nullptr);
    EXPECT_EQ(ret, LE_FAILURE);
    EXPECT_EQ(failedLoop, nullptr);
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle timer = nullptr;
    UpdateMallocFunc(TestMallocFailure);
    ret = LE_CreateTimer(loop, &timer, TestUnusedTimer, nullptr);
    UpdateMallocFunc(nullptr);
    EXPECT_EQ(ret, LE_FAILURE);
    EXPECT_EQ(timer, nullptr);
    UpdateMallocFunc(TestMallocFailure);
    BufferHandle buffer = LE_CreateBuffer(loop, 8);
    UpdateMallocFunc(nullptr);
    EXPECT_EQ(buffer, nullptr);
    TaskHandle task = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &task, TestAsyncResult), LE_SUCCESS);
    UpdateMallocFunc(TestMallocFailure);
    ret = LE_StartAsyncEvent(loop, task, 1, nullptr, 0);
    UpdateMallocFunc(nullptr);
    EXPECT_EQ(ret, LE_FAILURE);
    LE_StopAsyncTask(loop, task);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketListenAndBind_001, TestSize.Level1)
{
    const char *address = "127.0.0.1:0";
    int fd = CreateSocket(TASK_TCP | TASK_SERVER, address);
    ASSERT_GT(fd, 0);
    EXPECT_EQ(listenSocket(fd, TASK_TCP | TASK_SERVER, address), 0);
    struct sockaddr_in local = {};
    socklen_t size = sizeof(local);
    ASSERT_EQ(getsockname(fd, reinterpret_cast<struct sockaddr *>(&local), &size), 0);
    std::string busyAddress = "127.0.0.1:" + std::to_string(ntohs(local.sin_port));
    EXPECT_EQ(CreateSocket(TASK_TCP | TASK_SERVER, busyAddress.c_str()), -1);
    close(fd);
    EXPECT_EQ(CreateSocket(TASK_TCP | TASK_CONNECT, address), -1);
    const char *path = "/data/local/tmp/loopevent_chmod_coverage";
    fd = CreateSocket(TASK_PIPE | TASK_SERVER, path);
    ASSERT_GT(fd, 0);
    ASSERT_EQ(unlink(path), 0);
    EXPECT_EQ(listenSocket(fd, TASK_PIPE | TASK_SERVER, path), -1);
}

HWTEST_F(LoopEventUnittest, Init_TestSignalDescriptorFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    sigset_t oldMask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &oldMask), 0);
    SignalHandle signal = nullptr;
    ASSERT_EQ(LE_CreateSignalTask(loop, &signal, TestSignalResult), LE_SUCCESS);
    auto *task = reinterpret_cast<BaseTask *>(signal);
    int fd = task->taskId.fd;
    task->taskId.fd = INT_MAX;
    EXPECT_EQ(LE_AddSignal(loop, signal, SIGUSR1), -1);
    task->taskId.fd = fd;
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    EXPECT_EQ(LE_AddSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    task->taskId.fd = INT_MAX;
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR1), -1);
    task->taskId.fd = fd;
    LE_CloseSignalTask(loop, signal);
    EXPECT_EQ(sigprocmask(SIG_SETMASK, &oldMask, nullptr), 0);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketCreateFailure_001, TestSize.Level1)
{
    const int flags[] = {TASK_PIPE | TASK_SERVER, TASK_PIPE | TASK_CONNECT,
        TASK_TCP | TASK_SERVER, TASK_TCP | TASK_CONNECT};
    for (int flag : flags) {
        const char *server = (flag & TASK_TCP) ? "127.0.0.1:0" : "/data/local/tmp/loopevent_socket_failure";
        g_loopSocketFailure = true;
        int fd = CreateSocket(flag, server);
        g_loopSocketFailure = false;
        EXPECT_EQ(fd, -1);
    }
}

HWTEST_F(LoopEventUnittest, Init_TestSocketOptionsFailure_001, TestSize.Level1)
{
    const int flags[] = {TASK_PIPE | TASK_SERVER, TASK_PIPE | TASK_CONNECT,
        TASK_TCP | TASK_SERVER, TASK_TCP | TASK_CONNECT};
    const int options[] = {SO_SNDTIMEO, SO_RCVTIMEO, SO_PASSCRED};
    for (int flag : flags) {
        for (int option : options) {
            if (option == SO_PASSCRED && (flag & TASK_SERVER)) {
                continue;
            }
            const char *server = (flag & TASK_TCP) ? "127.0.0.1:0" : "/data/local/tmp/loopevent_option_failure";
            g_loopMockSocketFd = -1;
            g_loopSocketOptionFailure = option;
            int fd = CreateSocket(flag, server);
            g_loopSocketOptionFailure = 0;
            if (g_loopMockSocketFd >= 0 && fcntl(g_loopMockSocketFd, F_GETFD) >= 0) {
                close(g_loopMockSocketFd);
            }
            EXPECT_EQ(fd, -1);
        }
    }
}

HWTEST_F(LoopEventUnittest, Init_TestSocketListenFailure_001, TestSize.Level1)
{
    const int flags[] = {TASK_PIPE | TASK_SERVER, TASK_TCP | TASK_SERVER};
    const char *path = "/data/local/tmp/loopevent_listen_failure";
    for (int flag : flags) {
        const char *server = (flag & TASK_TCP) ? "127.0.0.1:0" : path;
        g_loopListenFailure = true;
        int fd = CreateSocket(flag, server);
        g_loopListenFailure = false;
        EXPECT_EQ(fd, -1);
    }
    unlink(path);
}

HWTEST_F(LoopEventUnittest, Init_TestStreamAllocationFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    const char *path = "/data/local/tmp/loopevent_stream_allocation";
    LE_StreamServerInfo serverInfo = {};
    serverInfo.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
    serverInfo.server = const_cast<char *>(path);
    serverInfo.incommingConnect = IncomingConnect;
    TaskHandle server = nullptr;
    UpdateCallocFunc(TestCallocFailure);
    LE_STATUS ret = LE_CreateStreamServer(loop, &server, &serverInfo);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    EXPECT_EQ(server, nullptr);
    ASSERT_EQ(LE_CreateStreamServer(loop, &server, &serverInfo), LE_SUCCESS);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_CONNECT;
    info.server = const_cast<char *>(path);
    info.recvMessage = OnReceiveRequest;
    TaskHandle client = nullptr;
    UpdateCallocFunc(TestCallocFailure);
    ret = LE_CreateStreamClient(loop, &client, &info);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    EXPECT_EQ(client, nullptr);
    info.baseInfo.flags |= TASK_TEST;
    UpdateCallocFunc(TestCallocFailure);
    ret = LE_AcceptStreamClient(loop, server, &client, &info);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, LE_NO_MEMORY);
    EXPECT_EQ(client, nullptr);
    LE_CloseStreamTask(loop, server);
    unlink(path);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopMapAllocationFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    UpdateCallocFunc(TestCallocFailure);
    LE_STATUS ret = LE_CreateLoop(&loop);
    UpdateCallocFunc(nullptr);
    EXPECT_NE(ret, LE_SUCCESS);
    ASSERT_NE(loop, nullptr);
    auto *eventLoop = reinterpret_cast<EventLoop *>(loop);
    // The failed hash-map creation leaves the epoll allocation to the caller.
    EXPECT_EQ(eventLoop->close(eventLoop), LE_SUCCESS);
}

HWTEST_F(LoopEventUnittest, Init_TestEventDescriptorFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    g_loopEventfdFailure = true;
    LE_STATUS ret = LE_CreateAsyncTask(loop, &task, TestAsyncResult);
    g_loopEventfdFailure = false;
    EXPECT_EQ(ret, LE_FAILURE);
    EXPECT_EQ(task, nullptr);
    SignalHandle signal = nullptr;
    g_loopSignalfdFailure = true;
    ret = LE_CreateSignalTask(loop, &signal, TestSignalResult);
    g_loopSignalfdFailure = false;
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(signal, nullptr);
    g_loopSignalFd = -1;
    UpdateCallocFunc(TestCallocFailure);
    ret = LE_CreateSignalTask(loop, &signal, TestSignalResult);
    UpdateCallocFunc(nullptr);
    int fd = g_loopSignalFd;
    // LE_CreateSignalTask does not close its fd when CreateTask fails.
    if (fd >= 0) {
        close(fd);
    }
    EXPECT_EQ(ret, LE_NO_MEMORY);
    EXPECT_EQ(signal, nullptr);
    EXPECT_GE(fd, 0);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int TestMemorySetFailure(void *dest, size_t destMax, int value, size_t count)
{
    return -1;
}

static int TestStringCopyFailure(char *dest, size_t destMax, const char *source)
{
    return -1;
}

HWTEST_F(LoopEventUnittest, Init_TestPipeAddressFailure_001, TestSize.Level1)
{
    const int flags[] = {TASK_PIPE | TASK_SERVER, TASK_PIPE | TASK_CONNECT};
    const char *path = "/data/local/tmp/loopevent_address_failure";
    for (int flag : flags) {
        UpdateMemsetSFunc(TestMemorySetFailure);
        int fd = CreateSocket(flag, path);
        UpdateMemsetSFunc(nullptr);
        EXPECT_EQ(fd, -1);
        UpdateStrcpySFunc(TestStringCopyFailure);
        fd = CreateSocket(flag, path);
        UpdateStrcpySFunc(nullptr);
        EXPECT_EQ(fd, -1);
    }
}

HWTEST_F(LoopEventUnittest, Init_TestPipeChmodFailure_001, TestSize.Level1)
{
    const char *path = "/data/local/tmp/loopevent_server_chmod_failure";
    g_loopMockSocketFd = -1;
    g_loopChmodFailure = true;
    int fd = CreateSocket(TASK_PIPE | TASK_SERVER, path);
    g_loopChmodFailure = false;
    // The chmod error path leaves the listening descriptor open.
    if (g_loopMockSocketFd >= 0) {
        close(g_loopMockSocketFd);
    }
    unlink(path);
    EXPECT_EQ(fd, -1);
}

static void TestRemoveWatcherOnEvent(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    LE_RemoveWatcher(reinterpret_cast<LoopHandle>(const_cast<void *>(context)), task);
}

HWTEST_F(LoopEventUnittest, Init_TestWatcherRemoveInCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = TestRemoveWatcherOnEvent;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, loop), LE_SUCCESS);
    auto *task = reinterpret_cast<BaseTask *>(watcher);
    EXPECT_EQ(task->handleEvent(loop, watcher, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), nullptr);
    CloseTask(nullptr, nullptr);
    CloseTask(loop, nullptr);
    close(fd);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}


HWTEST_F(LoopEventUnittest, Init_TestStreamOptionalCallbacks_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    const char *path = "/data/local/tmp/loopevent_optional_callbacks";
    LE_StreamServerInfo serverInfo = {};
    serverInfo.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
    serverInfo.server = const_cast<char *>(path);
    serverInfo.incommingConnect = IncomingConnect;
    TaskHandle server = nullptr;
    ASSERT_EQ(LE_CreateStreamServer(loop, &server, &serverInfo), LE_SUCCESS);
    int serverFd = LE_GetSocketFd(server);
    ASSERT_EQ(fcntl(serverFd, F_SETFL, O_NONBLOCK), 0);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_CONNECT;
    info.server = const_cast<char *>(path);
    info.recvMessage = OnReceiveRequest;
    info.handleRecvMsg = TestRecvError;
    TaskHandle accepted = nullptr;
    EXPECT_EQ(LE_AcceptStreamClient(loop, server, &accepted, &info), LE_FAILURE);
    EXPECT_EQ(accepted, nullptr);
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_CreateStreamClient(loop, &client, &info), LE_SUCCESS);
    auto *clientTask = reinterpret_cast<BaseTask *>(client);
    EXPECT_EQ(clientTask->handleEvent(loop, client, EVENT_WRITE), LE_SUCCESS);
    info.disConnectComplete = TestStreamConnected;
    ASSERT_EQ(LE_AcceptStreamClient(loop, server, &accepted, &info), LE_SUCCESS);
    int acceptedFd = LE_GetSocketFd(accepted);
    int clientFd = LE_GetSocketFd(client);
    auto *acceptedTask = reinterpret_cast<BaseTask *>(accepted);
    acceptedTask->dumpTaskInfo(accepted);
    g_streamCallbackCount = 0;
    EXPECT_EQ(acceptedTask->handleEvent(loop, accepted, EVENT_ERROR), LE_SUCCESS);
    EXPECT_EQ(g_streamCallbackCount, 1);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), acceptedFd), nullptr);
    EXPECT_EQ(fcntl(acceptedFd, F_GETFD), -1);
    EXPECT_EQ(clientTask->handleEvent(loop, client, EVENT_READ), LE_DIS_CONNECTED);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), clientFd), nullptr);
    EXPECT_EQ(fcntl(clientFd, F_GETFD), -1);
    LE_CloseStreamTask(loop, server);
    unlink(path);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestStreamWithoutDisconnectCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    const char *path = "/data/local/tmp/loopevent_optional_callbacks";
    LE_StreamServerInfo serverInfo = {};
    serverInfo.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
    serverInfo.server = const_cast<char *>(path);
    serverInfo.incommingConnect = IncomingConnect;
    TaskHandle server = nullptr;
    ASSERT_EQ(LE_CreateStreamServer(loop, &server, &serverInfo), LE_SUCCESS);
    int serverFd = LE_GetSocketFd(server);
    ASSERT_EQ(fcntl(serverFd, F_SETFL, O_NONBLOCK), 0);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_CONNECT;
    info.server = const_cast<char *>(path);
    info.recvMessage = OnReceiveRequest;
    info.handleRecvMsg = TestRecvError;
    TaskHandle accepted = nullptr;
    EXPECT_EQ(LE_AcceptStreamClient(loop, server, &accepted, &info), LE_FAILURE);
    EXPECT_EQ(accepted, nullptr);
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_CreateStreamClient(loop, &client, &info), LE_SUCCESS);
    auto *clientTask = reinterpret_cast<BaseTask *>(client);
    EXPECT_EQ(clientTask->handleEvent(loop, client, EVENT_WRITE), LE_SUCCESS);
    info.disConnectComplete = nullptr;
    ASSERT_EQ(LE_AcceptStreamClient(loop, server, &accepted, &info), LE_SUCCESS);
    int acceptedFd = LE_GetSocketFd(accepted);
    int clientFd = LE_GetSocketFd(client);
    auto *acceptedTask = reinterpret_cast<BaseTask *>(accepted);
    acceptedTask->dumpTaskInfo(accepted);
    g_streamCallbackCount = 0;
    EXPECT_EQ(acceptedTask->handleEvent(loop, accepted, EVENT_ERROR), LE_SUCCESS);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), acceptedFd), nullptr);
    EXPECT_EQ(fcntl(acceptedFd, F_GETFD), -1);
    EXPECT_EQ(clientTask->handleEvent(loop, client, EVENT_READ), LE_DIS_CONNECTED);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), clientFd), nullptr);
    EXPECT_EQ(fcntl(clientFd, F_GETFD), -1);
    LE_CloseStreamTask(loop, server);
    unlink(path);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int g_shortWriteCount = 0;
static ssize_t TestShortWrite(int fd, const void *buffer, size_t size)
{
    if (fd == -1 && size > 1) {
        g_shortWriteCount++;
        errno = EIO;
        return static_cast<ssize_t>(size - 1);
    }
    return __real_write(fd, buffer, size);
}

HWTEST_F(LoopEventUnittest, Init_TestStreamShortWrite_001, TestSize.Level1)
{
    const uint32_t bufferCapacity = 64;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_CONNECT | TASK_TEST;
    info.recvMessage = OnReceiveRequest;
    info.sendMessageComplete = TestSendResult;
    BaseTask server = {};
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_AcceptStreamClient(loop, reinterpret_cast<TaskHandle>(&server), &client, &info), LE_SUCCESS);
    BufferHandle buffer = LE_CreateBuffer(loop, bufferCapacity);
    ASSERT_NE(buffer, nullptr);
    uint32_t capacity = 0;
    uint8_t *data = LE_GetBufferInfo(buffer, nullptr, &capacity);
    ASSERT_NE(data, nullptr);
    ASSERT_EQ(memset_s(data, capacity, 0, capacity), 0);
    ASSERT_EQ(LE_Send(loop, client, buffer, capacity), LE_SUCCESS);
    auto *task = reinterpret_cast<BaseTask *>(client);
    g_sendCount = 0;
    g_shortWriteCount = 0;
    UpdateWriteFunc(TestShortWrite);
    LE_STATUS ret = task->handleEvent(loop, client, EVENT_WRITE);
    UpdateWriteFunc(nullptr);
    EXPECT_EQ(ret, LE_SUCCESS);
    EXPECT_EQ(g_sendCount, 1);
    EXPECT_EQ(g_shortWriteCount, 1);
    // Logging can change errno; the completion must still report a failed send.
    EXPECT_NE(g_sendResult, 0);
    LE_CloseStreamTask(loop, client);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int TestCopyMemoryFailure(void *dest, size_t destMax, const void *source, size_t size)
{
    return -1;
}

HWTEST_F(LoopEventUnittest, Init_TestStreamServerSetupFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    const char *path = "/data/local/tmp/loopevent_server_setup_failure";
    LE_StreamServerInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
    info.server = const_cast<char *>(path);
    info.incommingConnect = IncomingConnect;
    info.socketId = socket(AF_UNIX, SOCK_STREAM, 0);
    ASSERT_GT(info.socketId, 0);
    TaskHandle server = nullptr;
    g_loopListenFailure = true;
    LE_STATUS ret = LE_CreateStreamServer(loop, &server, &info);
    g_loopListenFailure = false;
    EXPECT_EQ(ret, LE_FAILURE);
    EXPECT_EQ(server, nullptr);
    EXPECT_EQ(fcntl(info.socketId, F_GETFD), -1);
    info.socketId = CreateSocket(TASK_PIPE | TASK_SERVER, path);
    ASSERT_GT(info.socketId, 0);
    UpdateMemcpySFunc(TestCopyMemoryFailure);
    ret = LE_CreateStreamServer(loop, &server, &info);
    UpdateMemcpySFunc(nullptr);
    EXPECT_EQ(ret, LE_FAILURE);
    EXPECT_EQ(server, nullptr);
    // The copy failure leaves a registered task; release it through the loop.
    BaseTask *task = GetTaskByFd(reinterpret_cast<EventLoop *>(loop), info.socketId);
    ASSERT_NE(task, nullptr);
    task->dumpTaskInfo(reinterpret_cast<TaskHandle>(task));
    BufferHandle buffer = LE_CreateBuffer(loop, 1);
    ASSERT_NE(buffer, nullptr);
    LE_FreeBuffer(loop, reinterpret_cast<TaskHandle>(task), buffer);
    LE_CloseStreamTask(loop, reinterpret_cast<TaskHandle>(task));
    unlink(path);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int g_asyncCopyCount = 0;
static int g_asyncCopyFailure = 0;
static LE_Buffer *g_asyncCopyBuffer = nullptr;
static int TestAsyncCopyFailure(void *dest, size_t destMax, const void *source, size_t size)
{
    g_asyncCopyCount++;
    if (g_asyncCopyCount == 1) {
        g_asyncCopyBuffer = reinterpret_cast<LE_Buffer *>(
            static_cast<char *>(dest) - offsetof(LE_Buffer, data));
    }
    if (g_asyncCopyCount == g_asyncCopyFailure) {
        return -1;
    }
    return __real_memcpy_s(dest, destMax, source, size);
}

HWTEST_F(LoopEventUnittest, Init_TestAsyncCopyFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &task, TestAsyncResult), LE_SUCCESS);
    const uint8_t payload[] = "abc";
    const int failures[] = {1, 2};
    for (int failure : failures) {
        g_asyncCopyCount = 0;
        g_asyncCopyFailure = failure;
        g_asyncCopyBuffer = nullptr;
        UpdateMemcpySFunc(TestAsyncCopyFailure);
        LE_STATUS ret = LE_StartAsyncEvent(loop, task, 1, payload, sizeof(payload));
        UpdateMemcpySFunc(nullptr);
        // Copy failures do not enqueue or release the temporary buffer.
        LE_FreeBuffer(loop, nullptr, g_asyncCopyBuffer);
        EXPECT_EQ(ret, -1);
        EXPECT_EQ(g_asyncCopyCount, failure);
        EXPECT_TRUE(IsBufferEmpty(&reinterpret_cast<AsyncEventTask *>(task)->stream));
    }
    LE_StopAsyncTask(loop, task);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestDestroyPendingTimers_001, TestSize.Level1)
{
    const uint64_t timerTimeout = 30000;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle first = nullptr;
    TimerHandle second = nullptr;
    ASSERT_EQ(LE_CreateTimer(loop, &first, TestUnusedTimer, nullptr), LE_SUCCESS);
    ASSERT_EQ(LE_CreateTimer(loop, &second, TestUnusedTimer, nullptr), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, first, timerTimeout, 1), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, second, timerTimeout, 1), LE_SUCCESS);
    auto *eventLoop = reinterpret_cast<EventLoop *>(loop);
    EXPECT_GT(GetMinTimeoutPeriod(eventLoop), 0);
    DestroyTimerList(eventLoop);
    EXPECT_EQ(GetMinTimeoutPeriod(eventLoop), 0);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSocketAddressParser_001, TestSize.Level1)
{
    struct sockaddr_in address = {};
    EXPECT_EQ(TestGetSockaddrFromServer(nullptr, &address), LE_FAILURE);
    EXPECT_EQ(TestGetSockaddrFromServer("127.0.0.1", &address), LE_FAILURE);
    UpdateMemsetSFunc(TestMemorySetFailure);
    LE_STATUS ret = TestGetSockaddrFromServer("127.0.0.1:0", &address);
    UpdateMemsetSFunc(nullptr);
    EXPECT_EQ(ret, -1);
}

HWTEST_F(LoopEventUnittest, Init_TestTaskRegistrationFailure_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_BaseInfo baseInfo = {TASK_WATCHER, nullptr};
    BaseTask *task = TestCreateTaskWithAddFailure(loop, fd, &baseInfo, sizeof(BaseTask));
    EXPECT_EQ(task, nullptr);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), nullptr);
    EXPECT_GE(fcntl(fd, F_GETFD), 0);
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = ProcessWatchEventTest;
    WatcherHandle watcher = nullptr;
    LE_STATUS ret = LE_StartWatcher(loop, &watcher, &info, nullptr);
    EXPECT_EQ(ret, LE_SUCCESS);
    if (ret == LE_SUCCESS) {
        EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd),
            reinterpret_cast<BaseTask *>(watcher));
        LE_RemoveWatcher(loop, watcher);
    }
    close(fd);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestAsyncHandlerInvalid_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle handle = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &handle, TestAsyncResult), LE_SUCCESS);
    const uint8_t payload[] = "guard";
    const uint64_t eventId = 42;
    ASSERT_EQ(LE_StartAsyncEvent(loop, handle, eventId, payload, sizeof(payload)), LE_SUCCESS);
    auto *task = reinterpret_cast<AsyncEventTask *>(handle);
    g_asyncCallbackCount = 0;
    LE_Buffer *pending = GetFirstBuffer(&task->stream);
    ASSERT_NE(pending, nullptr);
    TestDoAsyncEvent(nullptr, handle);
    EXPECT_EQ(GetFirstBuffer(&task->stream), pending);
    TestDoAsyncEvent(loop, nullptr);
    EXPECT_EQ(GetFirstBuffer(&task->stream), pending);
    EXPECT_FALSE(IsBufferEmpty(&task->stream));
    TestDoAsyncEvent(loop, handle);
    EXPECT_EQ(g_asyncCallbackCount, 1);
    EXPECT_EQ(g_asyncEventId, eventId);
    EXPECT_EQ(g_asyncDataSize, sizeof(payload));
    EXPECT_TRUE(IsBufferEmpty(&task->stream));
    LE_StopAsyncTask(loop, handle);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestAsyncHandlerWithoutCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle handle = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &handle, TestAsyncResult), LE_SUCCESS);
    ASSERT_EQ(LE_StartAsyncEvent(loop, handle, 1, nullptr, 0), LE_SUCCESS);
    auto *task = reinterpret_cast<AsyncEventTask *>(handle);
    g_asyncCallbackCount = 0;
    task->processAsyncEvent = nullptr;
    LE_STATUS ret = task->stream.base.handleEvent(loop, handle, EVENT_READ);
    task->processAsyncEvent = TestAsyncResult;
    EXPECT_EQ(ret, LE_SUCCESS);

    EXPECT_TRUE(IsBufferEmpty(&task->stream));
    uint64_t value = 0;
    errno = 0;
    EXPECT_EQ(read(LE_GetSocketFd(handle), &value, sizeof(value)), -1);
    EXPECT_EQ(errno, EAGAIN);
    ASSERT_EQ(LE_StartAsyncEvent(loop, handle, 2, nullptr, 0), LE_SUCCESS);
    EXPECT_EQ(task->stream.base.handleEvent(loop, handle, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_asyncCallbackCount, 1);
    EXPECT_EQ(g_asyncEventId, 2u);
    EXPECT_TRUE(IsBufferEmpty(&task->stream));
    LE_StopAsyncTask(loop, handle);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestSignalHandlerWithoutCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    SignalHandle signal = nullptr;
    ASSERT_EQ(LE_CreateSignalTask(loop, &signal, TestSignalResult), LE_SUCCESS);
    sigset_t oldMask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &oldMask), 0);
    ASSERT_EQ(LE_AddSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    ASSERT_EQ(raise(SIGUSR1), 0);
    auto *task = reinterpret_cast<SignalTask *>(signal);
    g_signalCallbackCount = 0;
    task->processSignal = nullptr;
    LE_STATUS ret = task->base.handleEvent(loop, signal, EVENT_READ);
    task->processSignal = TestSignalResult;
    EXPECT_EQ(ret, LE_SUCCESS);
    struct signalfd_siginfo pending = {};
    errno = 0;
    EXPECT_EQ(read(LE_GetSocketFd(signal), &pending, sizeof(pending)), -1);
    EXPECT_EQ(errno, EAGAIN);
    EXPECT_EQ(raise(SIGUSR1), 0);
    EXPECT_EQ(task->base.handleEvent(loop, signal, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_signalCallbackCount, 1);
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    LE_CloseSignalTask(loop, signal);
    EXPECT_EQ(sigprocmask(SIG_SETMASK, &oldMask, nullptr), 0);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int g_optionalCallbackCount = 0;
static void TestOptionalWatcher(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    g_optionalCallbackCount++;
}

HWTEST_F(LoopEventUnittest, Init_TestWatcherHandlerWithoutCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = TestOptionalWatcher;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, nullptr), LE_SUCCESS);
    auto *task = reinterpret_cast<WatcherTask *>(watcher);
    g_optionalCallbackCount = 0;
    task->processEvent = nullptr;
    LE_STATUS ret = task->base.handleEvent(loop, watcher, EVENT_READ);
    task->processEvent = TestOptionalWatcher;
    EXPECT_EQ(ret, LE_SUCCESS);
    uint64_t pending = 0;
    EXPECT_EQ(read(fd, &pending, sizeof(pending)), static_cast<ssize_t>(sizeof(pending)));
    EXPECT_EQ(pending, 1u);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), &task->base);
    EXPECT_EQ(task->base.handleEvent(loop, watcher, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_optionalCallbackCount, 1);
    LE_RemoveWatcher(loop, watcher);
    close(fd);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static int TestOptionalIncoming(LoopHandle loop, TaskHandle server)
{
    g_optionalCallbackCount++;
    return LE_SUCCESS;
}

HWTEST_F(LoopEventUnittest, Init_TestServerHandlerWithoutCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    const char *path = "/data/local/tmp/loopevent_server_callback";
    LE_StreamServerInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_PIPE | TASK_SERVER;
    info.server = const_cast<char *>(path);
    info.incommingConnect = TestOptionalIncoming;
    TaskHandle server = nullptr;
    ASSERT_EQ(LE_CreateStreamServer(loop, &server, &info), LE_SUCCESS);
    int clientFd = CreateSocket(TASK_PIPE | TASK_CONNECT, path);
    ASSERT_GT(clientFd, 0);
    auto *task = reinterpret_cast<StreamServerTask *>(server);
    g_optionalCallbackCount = 0;
    task->incommingConnect = nullptr;
    LE_STATUS ret = task->base.handleEvent(loop, server, EVENT_READ);
    task->incommingConnect = TestOptionalIncoming;
    EXPECT_EQ(ret, LE_SUCCESS);
    int acceptedFd = AcceptSocket(LE_GetSocketFd(server), TASK_PIPE);
    EXPECT_GT(acceptedFd, 0);
    if (acceptedFd >= 0) {
        close(acceptedFd);
    }
    close(clientFd);
    EXPECT_EQ(task->base.handleEvent(loop, server, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_optionalCallbackCount, 1);
    LE_CloseStreamTask(loop, server);
    unlink(path);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

static void TestOptionalReceive(const TaskHandle task, const uint8_t *data, uint32_t size)
{
    g_optionalCallbackCount++;
}

HWTEST_F(LoopEventUnittest, Init_TestStreamReceiveWithoutCallback_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    LE_StreamInfo info = {};
    info.baseInfo.flags = TASK_STREAM | TASK_CONNECT | TASK_TEST;
    info.recvMessage = TestOptionalReceive;
    info.handleRecvMsg = TestRecvRetry;
    BaseTask server = {};
    TaskHandle client = nullptr;
    ASSERT_EQ(LE_AcceptStreamClient(loop, reinterpret_cast<TaskHandle>(&server), &client, &info), LE_SUCCESS);
    auto *task = reinterpret_cast<StreamConnectTask *>(client);
    g_optionalCallbackCount = 0;
    g_streamCallbackCount = 0;
    task->recvMessage = nullptr;
    LE_STATUS ret = task->stream.base.handleEvent(loop, client, EVENT_READ);
    task->recvMessage = TestOptionalReceive;
    EXPECT_EQ(ret, LE_SUCCESS);
    const int expectedReadAttempts = 3;
    EXPECT_EQ(g_streamCallbackCount, expectedReadAttempts);
    g_streamCallbackCount = 0;
    EXPECT_EQ(task->stream.base.handleEvent(loop, client, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(g_streamCallbackCount, expectedReadAttempts);
    EXPECT_EQ(g_optionalCallbackCount, 1);
    LE_CloseStreamTask(loop, client);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestLoopWithoutCloseCallback_001, TestSize.Level1)
{
    LoopHandle handle = nullptr;
    ASSERT_EQ(LE_CreateLoop(&handle), LE_SUCCESS);
    auto *loop = reinterpret_cast<EventLoop *>(handle);
    auto closeLoop = loop->close;
    LE_StopLoop(handle);
    loop->close = nullptr;
    LE_STATUS ret = CloseLoop(loop);
    loop->close = closeLoop;
    EXPECT_EQ(ret, LE_SUCCESS);
    EXPECT_EQ(closeLoop(loop), LE_SUCCESS);
}

HWTEST_F(LoopEventUnittest, Init_TestListenWithoutTransport_001, TestSize.Level1)
{
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    int originalFlags = fcntl(fd, F_GETFD);
    ASSERT_GE(originalFlags, 0);
    EXPECT_EQ(listenSocket(fd, TASK_SERVER, ""), 0);
    EXPECT_EQ(fcntl(fd, F_GETFD), originalFlags);
    close(fd);
}

HWTEST_F(LoopEventUnittest, Init_TestSendPreservesWatcher_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    uint64_t context = 0;
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = ProcessWatchEventTest;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, &context), LE_SUCCESS);
    BufferHandle buffer = LE_CreateBuffer(loop, sizeof(context));
    ASSERT_NE(buffer, nullptr);
    // A non-stream task must not be cast to a stream queue or corrupt its context.
    (void)LE_Send(loop, watcher, buffer, sizeof(context));
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd),
        reinterpret_cast<BaseTask *>(watcher));
    EXPECT_EQ(*static_cast<uint64_t *>(LE_GetUserData(watcher)), reinterpret_cast<uint64_t>(&context));
    EXPECT_GE(fcntl(fd, F_GETFD), 0);
    LE_FreeBuffer(loop, watcher, buffer);
    LE_RemoveWatcher(loop, watcher);
    close(fd);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}


HWTEST_F(LoopEventUnittest, Init_TestSignalMembership_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    SignalHandle signal = nullptr;
    ASSERT_EQ(LE_CreateSignalTask(loop, &signal, TestSignalResult), LE_SUCCESS);
    sigset_t oldMask;
    ASSERT_EQ(sigprocmask(SIG_SETMASK, nullptr, &oldMask), 0);
    ASSERT_EQ(LE_AddSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    EXPECT_EQ(LE_AddSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    ASSERT_EQ(LE_AddSignal(loop, signal, SIGUSR2), LE_SUCCESS);
    auto *task = reinterpret_cast<SignalTask *>(signal);
    EXPECT_EQ(task->sigNumber, 2);
    EXPECT_EQ(task->base.handleEvent(loop, signal, EVENT_WRITE), LE_FAILURE);
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR1), LE_SUCCESS);
    EXPECT_EQ(task->sigNumber, 1);
    EXPECT_EQ(LE_RemoveSignal(loop, signal, SIGUSR2), LE_SUCCESS);
    EXPECT_EQ(task->sigNumber, 0);
    LE_CloseSignalTask(loop, signal);
    EXPECT_EQ(sigprocmask(SIG_SETMASK, &oldMask, nullptr), 0);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEventUnittest, Init_TestStopAsyncWithPendingBuffer_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TaskHandle task = nullptr;
    ASSERT_EQ(LE_CreateAsyncTask(loop, &task, TestAsyncResult), LE_SUCCESS);
    int fd = LE_GetSocketFd(task);
    const uint8_t payload[] = "pending";
    ASSERT_EQ(LE_StartAsyncEvent(loop, task, 1, payload, sizeof(payload)), LE_SUCCESS);
    EXPECT_FALSE(IsBufferEmpty(&reinterpret_cast<AsyncEventTask *>(task)->stream));
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), reinterpret_cast<BaseTask *>(task));
    EXPECT_GE(fcntl(fd, F_GETFD), 0);
    LE_StopAsyncTask(loop, task);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), nullptr);
    errno = 0;
    EXPECT_EQ(fcntl(fd, F_GETFD), -1);
    EXPECT_EQ(errno, EBADF);
    LE_CloseLoop(loop);
}

#ifdef LOOPEVENT_PRODUCT_TEST
// Keep default-loop lifetime changes isolated from parameter-service integration tests.
HWTEST_F(LoopEventUnittest, Init_TestDefaultLoopRecreation_001, TestSize.Level1)
{
    LoopHandle first = LE_GetDefaultLoop();
    ASSERT_NE(first, nullptr);
    LE_StopLoop(first);
    LE_CloseLoop(first);
    LoopHandle second = LE_GetDefaultLoop();
    ASSERT_NE(second, nullptr);
    EXPECT_FALSE(reinterpret_cast<EventLoop *>(second)->stop);
    LE_CloseLoop(second);
}
#endif

}  // namespace init_ut
