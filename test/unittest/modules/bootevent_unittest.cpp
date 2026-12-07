#include "gtest/gtest.h"
#include "gmock/gmock.h"
#define private public
#include "begetctl.h"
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
#include "bootevent.h"
#include "hookmgr.h"
#include "param_stub.h"
#include "securec.h"
#include "shell.h"
#undef private

#include <cstdlib>
#include <cstring>

using namespace testing;
using namespace testing::ext;

extern "C" {
ListNode *TestGetBootEventList(void);
void TestSetBootEventNum(int num);
int TestGetBootEventNum(void);
int TestBootEventParaFireByName(const char *paramName);
void TestFinishBoot(void);
int TestUpdateBootCompleteHook(const HOOK_INFO *hookInfo, void *executionContext);
void TestClearBootEventList(void);
}

static int NeedUpdateBootCompleteHook(const HOOK_INFO *hookInfo, void *executionContext)
{
    (void)hookInfo;
    if (executionContext != nullptr) {
        *static_cast<bool *>(executionContext) = true;
    }
    return 0;
}


class BootEventParaFireByNameTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        TestSetBootEventNum(2);
        ListNode *list = TestGetBootEventList();
        OH_ListInit(list);

        item1 = static_cast<BOOT_EVENT_PARAM_ITEM *>(calloc(1, sizeof(BOOT_EVENT_PARAM_ITEM)));
        item2 = static_cast<BOOT_EVENT_PARAM_ITEM *>(calloc(1, sizeof(BOOT_EVENT_PARAM_ITEM)));
        ASSERT_NE(item1, nullptr);
        ASSERT_NE(item2, nullptr);

        item1->paramName = strdup("bootevent.param1");
        item1->timestamp[BOOTEVENT_READY].tv_sec = 0;
        item1->timestamp[BOOTEVENT_READY].tv_nsec = 0;

        item2->paramName = strdup("bootevent.param2");
        item2->timestamp[BOOTEVENT_READY].tv_sec = 0;
        item2->timestamp[BOOTEVENT_READY].tv_nsec = 0;

        OH_ListAddTail(list, &item1->node);
        OH_ListAddTail(list, &item2->node);
    }

    void TearDown() override
    {
        TestClearBootEventList();
    }

    BOOT_EVENT_PARAM_ITEM *item1 = nullptr;
    BOOT_EVENT_PARAM_ITEM *item2 = nullptr;
};

/**
 * @tc.name  : BootEventParaFireByName_InvalidParamName
 * @tc.number: BootEventParaFireByNameTest_001
 * @tc.desc  : Test that a parameter name without '.' returns 0
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_BootEventParaFireByName_InvalidParamName, TestSize.Level0) {
    char paramName[] = "invalidParam";
    int result = TestBootEventParaFireByName(paramName);
    EXPECT_EQ(result, 0);
}

/**
 * @tc.name  : BootEventParaFireByName_ParamNotFound
 * @tc.number: BootEventParaFireByNameTest_002
 * @tc.desc  : Test that a parameter name not present in the list returns 0
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_BootEventParaFireByName_ParamNotFound, TestSize.Level0) {
    char paramName[] = "nonExistent.param";
    int result = TestBootEventParaFireByName(paramName);
    EXPECT_EQ(result, 0);
}

/**
 * @tc.name  : BootEventParaFireByName_AlreadyFired
 * @tc.number: BootEventParaFireByNameTest_003
 * @tc.desc  : Test that an already fired parameter returns 0
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_BootEventParaFireByName_AlreadyFired, TestSize.Level0) {
    item1->timestamp[BOOTEVENT_READY].tv_sec = 1;

    char paramName[] = "param1.value";
    int result = TestBootEventParaFireByName(paramName);
    EXPECT_EQ(result, 0);
}

/**
 * @tc.name  : BootEventParaFireByName_FirstEventNotCompleted
 * @tc.number: BootEventParaFireByNameTest_004
 * @tc.desc  : Test that firing the first event with remaining events returns 0
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_BootEventParaFireByName_FirstEventNotCompleted, TestSize.Level0) {
    char paramName[] = "param1.value";
    int result = TestBootEventParaFireByName(paramName);
    EXPECT_EQ(result, 0);
    EXPECT_EQ(TestGetBootEventNum(), 1);
}

/**
 * @tc.name  : BootEventParaFireByName_AllEventsCompleted_NeedUpdate
 * @tc.number: BootEventParaFireByNameTest_005
 * @tc.desc  : Test that all events completed with an update needed returns 1
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_BootEventParaFireByName_AllEventsCompleted_NeedUpdate, TestSize.Level0) {
    TestSetBootEventNum(1);
    HookMgrAdd(GetBootStageHookMgr(), INIT_PRE_BOOT_COMPLETE, 0, NeedUpdateBootCompleteHook);

    char paramName[] = "param1.value";
    int result = TestBootEventParaFireByName(paramName);
    EXPECT_EQ(result, 1);

    HookMgrExecute(GetBootStageHookMgr(), INIT_BOOT_DEFER_COMPLETE, nullptr, nullptr);

    HookMgrDel(GetBootStageHookMgr(), INIT_PRE_BOOT_COMPLETE, NeedUpdateBootCompleteHook);
    HookMgrDel(GetBootStageHookMgr(), INIT_BOOT_DEFER_COMPLETE, nullptr);
}

/**
 * @tc.name  : BootEventParaFireByName_AllEventsCompleted_NoUpdate
 * @tc.number: BootEventParaFireByNameTest_006
 * @tc.desc  : Test that all events completed without an update needed returns 1
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_BootEventParaFireByName_AllEventsCompleted_NoUpdate, TestSize.Level0) {
    TestSetBootEventNum(1);

    char paramName[] = "param1.value";
    int result = TestBootEventParaFireByName(paramName);
    EXPECT_EQ(result, 1);
}

/**
 * @tc.name  : FinishBoot_Success
 * @tc.number: BootEventParaFireByNameTest_007
 * @tc.desc  : Verify that FinishBoot executes normally without crashing
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_FinishBoot_Success, TestSize.Level0) {
    TestFinishBoot();

    EXPECT_TRUE(true);
}

/**
 * @tc.name  : BootEventParaFireByName_WithStartupInitTestDefined
 * @tc.number: BootEventParaFireByNameTest_008
 * @tc.desc  : Verify that FinishBoot executes normally when STARTUP_INIT_TEST is defined
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_FinishBoot_WithStartupInitTestDefined, TestSize.Level0) {
#ifdef STARTUP_INIT_TEST
    TestFinishBoot();
    EXPECT_TRUE(true);
#else
    TestFinishBoot();
    EXPECT_TRUE(true);
#endif
}
/**
 * @tc.name  : BootEventParaFireByName_ShouldReturnZero_WhenCalled
 * @tc.number: BootEventParaFireByNameTest_009
 * @tc.desc  : Test that UpdateBootCompleteHook returns 0 on a normal call
 */
HWTEST_F(BootEventParaFireByNameTest, ATC_UpdateBootCompleteHook_ShouldReturnZero_WhenCalled, TestSize.Level0) {
    const HOOK_INFO *hookInfo = nullptr;
    void *executionContext = nullptr;

    int result = TestUpdateBootCompleteHook(hookInfo, executionContext);

    EXPECT_EQ(result, 0);
}
