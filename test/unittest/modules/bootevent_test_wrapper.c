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

#include "init_group_manager.h"
#include "init_module_engine.h"

/*
 * bootevent.c is also compiled as a standalone object in this test target.
 * Pull its module constructor in without registering the hooks a second time.
 */
#undef MODULE_CONSTRUCTOR
#define MODULE_CONSTRUCTOR(void) static void __attribute__((unused)) BootEventTestUnusedConstructor(void)

/*
 * Rename the two exported symbols of the included copy so that they do not
 * conflict with the ones provided by the standalone bootevent.c object.
 */
#define GetBootEventList TestBootEventGetBootEventList
#define UpdateBootCount TestBootEventUpdateBootCount
#include "bootevent.c"
#undef GetBootEventList
#undef UpdateBootCount

ListNode *TestGetBootEventList(void)
{
    return &bootEventList;
}

void TestSetBootEventNum(int num)
{
    g_bootEventNum = num;
}

int TestGetBootEventNum(void)
{
    return g_bootEventNum;
}

int TestBootEventParaFireByName(const char *paramName)
{
    if (g_bootEventNum <= 1) {
        /*
         * FinishBoot writes "bootevent.boot.completed", which would otherwise
         * trigger the bootevent param hook and leave "ohos.boot.time.boot.completed"
         * set for later tests.
         */
        DelGroupNode(NODE_TYPE_CMDS, "bootevent");
    }
    return BootEventParaFireByName(paramName);
}

void TestFinishBoot(void)
{
    DelGroupNode(NODE_TYPE_CMDS, "bootevent");
    FinishBoot();
}

int TestUpdateBootCompleteHook(const HOOK_INFO *hookInfo, void *executionContext)
{
    return UpdateBootCompleteHook(hookInfo, executionContext);
}

void TestClearBootEventList(void)
{
    OH_ListRemoveAll(&bootEventList, BootEventDestroy);
    g_bootEventNum = 0;
}
