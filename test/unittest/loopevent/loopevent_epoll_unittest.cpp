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
#include <fcntl.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include "le_epoll.h"
#include "le_loop.h"
#include "le_task.h"
#include "le_timer.h"
#include "loop_event.h"

using namespace testing::ext;

static bool g_loopInitPid = false;

extern "C" {
pid_t LoopRealGetpid(void) __asm__("__real_getpid");
pid_t LoopWrapGetpid(void) __asm__("__wrap_getpid");

pid_t LoopWrapGetpid(void)
{
    return g_loopInitPid ? 1 : LoopRealGetpid();
}
}

namespace init_ut {
class LoopEpollUnitTest : public testing::Test {
public:
    static void SetUpTestCase(void) {};
    static void TearDownTestCase(void) {};
    void SetUp() {};
    void TearDown() {};
};

static void TestStopLoopTimer(const TimerHandle timer, void *context)
{
    LE_StopLoop(reinterpret_cast<LoopHandle>(context));
}

static void TestStopLoopWatcher(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    LE_StopLoop(reinterpret_cast<LoopHandle>(const_cast<void *>(context)));
}

HWTEST_F(LoopEpollUnitTest, Init_TestEpollExpiredTimer_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle timer = nullptr;
    ASSERT_EQ(LE_CreateTimer(loop, &timer, TestStopLoopTimer, loop), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, timer, 0, 1), LE_SUCCESS);
    LE_RunLoop(loop);
    EXPECT_TRUE(reinterpret_cast<EventLoop *>(loop)->stop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEpollUnitTest, Init_TestEpollLongTimer_001, TestSize.Level1)
{
    const uint64_t timerTimeout = 30000;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle timer = nullptr;
    ASSERT_EQ(LE_CreateTimer(loop, &timer, TestStopLoopTimer, loop), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, timer, timerTimeout, 1), LE_SUCCESS);
    int fd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_WatchInfo info = {};
    info.fd = fd;
    info.events = EVENT_READ;
    info.processEvent = TestStopLoopWatcher;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, loop), LE_SUCCESS);
    LE_RunLoop(loop);
    EXPECT_TRUE(reinterpret_cast<EventLoop *>(loop)->stop);
    LE_RemoveWatcher(loop, watcher);
    close(fd);
    LE_StopTimer(loop, timer);
    LE_CloseLoop(loop);
}

static int g_initWatcherCount = 0;
static void TestInitWatcherEvent(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    g_initWatcherCount++;
    LE_StopLoop(reinterpret_cast<LoopHandle>(const_cast<void *>(context)));
}


HWTEST_F(LoopEpollUnitTest, Init_TestEpollInitProcessEvents_001, TestSize.Level1)
{
    const int readyCount = 2;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int firstFd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    int secondFd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(firstFd, 0);
    ASSERT_GT(secondFd, 0);
    LE_WatchInfo info = {};
    info.fd = firstFd;
    info.events = EVENT_READ;
    info.processEvent = TestInitWatcherEvent;
    WatcherHandle first = nullptr;
    WatcherHandle second = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &first, &info, loop), LE_SUCCESS);
    info.fd = secondFd;
    ASSERT_EQ(LE_StartWatcher(loop, &second, &info, loop), LE_SUCCESS);
    g_initWatcherCount = 0;
    g_loopInitPid = true;
    LE_RunLoop(loop);
    g_loopInitPid = false;
    EXPECT_EQ(g_initWatcherCount, readyCount);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), firstFd), reinterpret_cast<BaseTask *>(first));
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), secondFd), reinterpret_cast<BaseTask *>(second));
    LE_RemoveWatcher(loop, first);
    LE_RemoveWatcher(loop, second);
    close(firstFd);
    close(secondFd);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEpollUnitTest, Init_TestEpollMultipleReadyEvents_001, TestSize.Level1)
{
    const int readyCount = 2;
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int firstFd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    int secondFd = eventfd(1, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(firstFd, 0);
    ASSERT_GT(secondFd, 0);
    LE_WatchInfo info = {};
    info.fd = firstFd;
    info.events = EVENT_READ;
    info.processEvent = TestInitWatcherEvent;
    WatcherHandle first = nullptr;
    WatcherHandle second = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &first, &info, loop), LE_SUCCESS);
    info.fd = secondFd;
    ASSERT_EQ(LE_StartWatcher(loop, &second, &info, loop), LE_SUCCESS);
    g_initWatcherCount = 0;
    g_loopInitPid = false;
    LE_RunLoop(loop);
    g_loopInitPid = false;
    EXPECT_EQ(g_initWatcherCount, readyCount);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), firstFd), reinterpret_cast<BaseTask *>(first));
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), secondFd), reinterpret_cast<BaseTask *>(second));
    LE_RemoveWatcher(loop, first);
    LE_RemoveWatcher(loop, second);
    close(firstFd);
    close(secondFd);
    LE_CloseLoop(loop);
}

static uint32_t g_watcherEvents = 0;

static void TestRecordWatcherEvent(WatcherHandle task, int fd, uint32_t *events, const void *context)
{
    (void)task;
    (void)fd;
    g_watcherEvents |= *events;
    LE_StopLoop(static_cast<LoopHandle>(const_cast<void *>(context)));
}

HWTEST_F(LoopEpollUnitTest, Init_TestEpollHangupEvent_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int pipeFds[2] = {-1, -1};
    ASSERT_EQ(pipe2(pipeFds, O_NONBLOCK | O_CLOEXEC), 0);
    LE_WatchInfo info = {};
    info.fd = pipeFds[0];
    info.events = EVENT_READ;
    info.processEvent = TestRecordWatcherEvent;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, loop), LE_SUCCESS);
    g_watcherEvents = 0;
    close(pipeFds[1]);
    LE_RunLoop(loop);
    EXPECT_NE(g_watcherEvents & EVENT_ERROR, 0u);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), pipeFds[0]),
        reinterpret_cast<BaseTask *>(watcher));
    LE_RemoveWatcher(loop, watcher);
    close(pipeFds[0]);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEpollUnitTest, Init_TestUnregisteredDescriptorEvent_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    auto eventLoop = reinterpret_cast<EventLoop *>(loop);
    ASSERT_EQ(GetTaskByFd(eventLoop, fd), nullptr);
    EXPECT_EQ(ProcessEvent(eventLoop, fd, EVENT_READ), LE_SUCCESS);
    EXPECT_EQ(GetTaskByFd(eventLoop, fd), nullptr);
    EXPECT_GE(fcntl(fd, F_GETFD), 0);
    close(fd);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopEpollUnitTest, Init_TestEpollWritableWatcherOnce_001, TestSize.Level1)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    ASSERT_GT(fd, 0);
    LE_WatchInfo info = {};
    info.fd = fd;
    info.flags = WATCHER_ONCE;
    info.events = EVENT_WRITE;
    info.processEvent = TestRecordWatcherEvent;
    WatcherHandle watcher = nullptr;
    ASSERT_EQ(LE_StartWatcher(loop, &watcher, &info, loop), LE_SUCCESS);
    g_watcherEvents = 0;
    LE_RunLoop(loop);
    EXPECT_NE(g_watcherEvents & EVENT_WRITE, 0u);
    EXPECT_EQ(GetTaskByFd(reinterpret_cast<EventLoop *>(loop), fd), nullptr);
    EXPECT_GE(fcntl(fd, F_GETFD), 0);
    LE_RemoveWatcher(loop, watcher);
    close(fd);
    LE_CloseLoop(loop);
}

} // namespace init_ut
