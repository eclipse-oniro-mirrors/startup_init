/*
 * Copyright (c) 2024 Huawei Device Co., Ltd.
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
#include <ctime>
#include <cstdint>
#include <cstdlib>
#include <unistd.h>
#include "le_loop.h"
#include "loop_event.h"
#include "le_timer.h"

using namespace testing::ext;
using namespace std;

namespace init_ut {
class LoopTimerUnitTest : public testing::Test {
public:
    static void SetUpTestCase(void) {};
    static void TearDownTestCase(void) {};
    void SetUp() {};
    void TearDown() {};
};

static LoopHandle g_loop = NULL;
int32_t g_maxCount = 0;
static void Test_ProcessTimer(const TimerHandle taskHandle, void *context)
{
    g_maxCount--;
    if (g_maxCount <= 0) {
         LE_StopLoop(g_loop);
    }
    printf("WaitTimeout count %d\n", g_maxCount);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_001, TestSize.Level0)
{
    EXPECT_EQ(LE_CreateLoop(&g_loop), 0);

    TimerHandle timer = NULL;
    int ret = LE_CreateTimer(NULL, &timer, Test_ProcessTimer, NULL);
    EXPECT_NE(ret, 0);

    ret = LE_CreateTimer(g_loop, NULL, Test_ProcessTimer, NULL);
    EXPECT_NE(ret, 0);

    ret = LE_CreateTimer(g_loop,  &timer, NULL, NULL);
    EXPECT_NE(ret, 0);

    CancelTimer(timer);

    uint64_t time = GetCurrentTimespec(0);
    EXPECT_GT(time, 0);

    time = GetMinTimeoutPeriod(NULL);
    EXPECT_EQ(time, 0);

    EventLoop *loop = reinterpret_cast<EventLoop *>(g_loop);
    DestroyTimerList(loop);
    printf("Init_Timer_001 %d end", g_maxCount);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_002, TestSize.Level0)
{
    EXPECT_EQ(LE_CreateLoop(&g_loop), 0);
    EventLoop *loop = reinterpret_cast<EventLoop *>(g_loop);

    TimerHandle timer = NULL;
    g_maxCount = 1;
    int ret = LE_CreateTimer(g_loop, &timer, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer, 200, 1);
    EXPECT_EQ(ret, 0);
    usleep(200000);
    CheckTimeoutOfTimer(loop, GetCurrentTimespec(0));
    EXPECT_EQ(g_maxCount, 0);
    LE_CloseLoop(g_loop);

    printf("Init_Timer_002 %d end", g_maxCount);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_003, TestSize.Level0)
{
    EXPECT_EQ(LE_CreateLoop(&g_loop), 0);

    TimerHandle timer = NULL;
    int ret = LE_CreateTimer(g_loop, &timer, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer, 200, 2);
    EXPECT_EQ(ret, 0);
    g_maxCount = 2;
    LE_RunLoop(g_loop);
    EXPECT_EQ(g_maxCount, 0);
    LE_CloseLoop(g_loop);

    printf("Init_Timer_003 %d end", g_maxCount);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_004, TestSize.Level0)
{
    EXPECT_EQ(LE_CreateLoop(&g_loop), 0);

    g_maxCount = 3;
    TimerHandle timer = NULL;
    int ret = LE_CreateTimer(g_loop, &timer, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer, 100, 1);
    EXPECT_EQ(ret, 0);

    TimerHandle timer1 = NULL;
    ret = LE_CreateTimer(g_loop, &timer1, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer1, 150, 1);
    EXPECT_EQ(ret, 0);

    TimerHandle timer2 = NULL;
    ret = LE_CreateTimer(g_loop, &timer2, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer2, 300, 1);
    EXPECT_EQ(ret, 0);

    usleep(150);
    LE_RunLoop(g_loop);
    EXPECT_EQ(g_maxCount, 0);
    LE_CloseLoop(g_loop);

    printf("Init_Timer_004 %d end", g_maxCount);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_005, TestSize.Level0)
{
    EXPECT_EQ(LE_CreateLoop(&g_loop), 0);

    g_maxCount = 3;
    TimerHandle timer = NULL;
    int ret = LE_CreateTimer(g_loop, &timer, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer, 100, 2);
    EXPECT_EQ(ret, 0);

    TimerHandle timer1 = NULL;
    ret = LE_CreateTimer(g_loop, &timer1, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer1, 150, 2);
    EXPECT_EQ(ret, 0);

    TimerHandle timer2 = NULL;
    ret = LE_CreateTimer(g_loop, &timer2, Test_ProcessTimer, NULL);
    EXPECT_EQ(ret, 0);
    ret = LE_StartTimer(g_loop, timer2, 300, 1);
    EXPECT_EQ(ret, 0);

    CancelTimer(timer);
    LE_RunLoop(g_loop);
    EXPECT_EQ(g_maxCount, 0);
    LE_CloseLoop(g_loop);

    printf("Init_Timer_005 %d end", g_maxCount);
}

static void TestCancelProcessingTimer(const TimerHandle timer, void *context)
{
    int *count = reinterpret_cast<int *>(context);
    (*count)++;
    CancelTimer(timer);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_InvalidStart_001, TestSize.Level0)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle timer = nullptr;
    int count = 0;
    ASSERT_EQ(LE_CreateTimer(loop, &timer, TestCancelProcessingTimer, &count), LE_SUCCESS);
    EXPECT_EQ(LE_StartTimer(nullptr, timer, 0, 1), LE_INVALID_PARAM);
    EXPECT_EQ(LE_StartTimer(loop, nullptr, 0, 1), LE_INVALID_PARAM);
    EXPECT_EQ(GetMinTimeoutPeriod(reinterpret_cast<EventLoop *>(loop)), 0);
    ASSERT_EQ(LE_StartTimer(loop, timer, 0, 0), LE_SUCCESS);
    EXPECT_GT(GetMinTimeoutPeriod(reinterpret_cast<EventLoop *>(loop)), 0);
    CheckTimeoutOfTimer(reinterpret_cast<EventLoop *>(loop), GetCurrentTimespec(0));
    EXPECT_EQ(count, 1);
    EXPECT_EQ(GetMinTimeoutPeriod(reinterpret_cast<EventLoop *>(loop)), 0);
    LE_StopTimer(loop, nullptr);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_CancelInCallback_001, TestSize.Level0)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle timer = nullptr;
    int count = 0;
    ASSERT_EQ(LE_CreateTimer(loop, &timer, TestCancelProcessingTimer, &count), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, timer, 0, 3), LE_SUCCESS);
    CheckTimeoutOfTimer(reinterpret_cast<EventLoop *>(loop), GetCurrentTimespec(0));
    EXPECT_EQ(count, 1);
    CheckTimeoutOfTimer(reinterpret_cast<EventLoop *>(loop), GetCurrentTimespec(0));
    EXPECT_EQ(count, 1);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_Order_001, TestSize.Level0)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    TimerHandle late = nullptr;
    TimerHandle early = nullptr;
    int count = 0;
    ASSERT_EQ(LE_CreateTimer(loop, &late, TestCancelProcessingTimer, &count), LE_SUCCESS);
    ASSERT_EQ(LE_CreateTimer(loop, &early, TestCancelProcessingTimer, &count), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, late, 10000, 1), LE_SUCCESS);
    ASSERT_EQ(LE_StartTimer(loop, early, 0, 1), LE_SUCCESS);
    auto *eventLoop = reinterpret_cast<EventLoop *>(loop);
    CheckTimeoutOfTimer(eventLoop, GetCurrentTimespec(0));
    EXPECT_EQ(count, 1);
    CheckTimeoutOfTimer(eventLoop, GetCurrentTimespec(20000));
    EXPECT_EQ(count, 2);
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

HWTEST_F(LoopTimerUnitTest, Init_Timer_SameTimeout_001, TestSize.Level0)
{
    LoopHandle loop = nullptr;
    ASSERT_EQ(LE_CreateLoop(&loop), LE_SUCCESS);
    int count = 0;
    for (int index = 0; index < 10; index++) {
        TimerHandle first = nullptr;
        TimerHandle second = nullptr;
        ASSERT_EQ(LE_CreateTimer(loop, &first, TestCancelProcessingTimer, &count), LE_SUCCESS);
        ASSERT_EQ(LE_CreateTimer(loop, &second, TestCancelProcessingTimer, &count), LE_SUCCESS);
        ASSERT_EQ(LE_StartTimer(loop, first, 0, 1), LE_SUCCESS);
        ASSERT_EQ(LE_StartTimer(loop, second, 0, 1), LE_SUCCESS);
        CheckTimeoutOfTimer(reinterpret_cast<EventLoop *>(loop), GetCurrentTimespec(20));
        EXPECT_EQ(count, (index + 1) * 2);
    }
    LE_StopLoop(loop);
    LE_CloseLoop(loop);
}

}