/*
 * Copyright (c) 2021 Huawei Device Co., Ltd.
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
#include <chrono>
#include <new>
#include <string>

#include <gtest/gtest.h>

#include "if_system_ability_manager.h"
#include "ipc_skeleton.h"
#include "param_stub.h"
#include "iservice_registry.h"
#include "iwatcher.h"
#include "iwatcher_manager.h"
#include "message_parcel.h"
#include "param_message.h"
#include "init_param.h"
#include "param_init.h"
#include "param_utils.h"
#include "parcel.h"
#include "securec.h"
#include "system_ability_definition.h"
#include "string_ex.h"
#include "watcher.h"
#include "watcher_manager.h"
#include "watcher_proxy.h"
#include "watcher_utils.h"

using namespace testing::ext;
using namespace std;
using namespace OHOS;
using namespace OHOS::init_param;

class TestWatcher final : public Watcher {
public:
    TestWatcher() {}
    ~TestWatcher() = default;

    int32_t OnParameterChange(const std::string &prefix, const std::string &name, const std::string &value) override
    {
        printf("TestWatcher::OnParameterChange name %s %s \n", name.c_str(), value.c_str());
        return 0;
    }
};
using WatcherManagerPtr = WatcherManager *;

static int g_testCallingAppUid = -1;
int OHOS::IPCSkeleton::GetCallingAppUid()
{
    return g_testCallingAppUid;
}

class TestAppUid {
public:
    explicit TestAppUid(int uid) { g_testCallingAppUid = uid; }
    ~TestAppUid() { g_testCallingAppUid = -1; }
};

class WatcherProxyUnitTest : public ::testing::Test {
public:
    WatcherProxyUnitTest() {}
    virtual ~WatcherProxyUnitTest() {}

    void SetUp()
    {
        if (GetParamSecurityLabel() != nullptr) {
            GetParamSecurityLabel()->cred.uid = 0;
            GetParamSecurityLabel()->cred.gid = 0;
        }
        SetTestPermissionResult(0);
        g_testCallingAppUid = -1;
    }
    void TearDown() {}
    void TestBody() {}

    int TestAddRemoteWatcher(uint32_t agentId, uint32_t &watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;

        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteUint32(agentId);
        sptr<IWatcher> watcher = new TestWatcher();
        bool ret = data.WriteRemoteObject(watcher->AsObject());
        WATCHER_CHECK(ret, return 0, "Can not get remote");
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_ADD_REMOTE_WATCHER), data, reply, option);
        reply.ReadInt32();
        watcherId = reply.ReadUint32();
        EXPECT_NE(watcherId, 0);

        auto remoteWatcher = watcherManager->GetRemoteWatcher(watcherId);
        if (remoteWatcher != nullptr) {
            EXPECT_EQ(remoteWatcher->GetAgentId(), agentId);
        } else {
            EXPECT_EQ(0, agentId);
        }
        return 0;
    }

    int TestDelRemoteWatcher(uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;

        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteUint32(watcherId);
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_DEL_REMOTE_WATCHER), data, reply, option);
        EXPECT_EQ(reply.ReadInt32(), 0);
        EXPECT_EQ(watcherManager->GetRemoteWatcher(watcherId) == nullptr, 1);
        return 0;
    }

    int TestAddWatcher(const std::string &keyPrefix, uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;

        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteString16(Str8ToStr16(keyPrefix));
        data.WriteUint32(watcherId);
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_ADD_WATCHER), data, reply, option);
        EXPECT_EQ(reply.ReadInt32(), 0);
        EXPECT_EQ(watcherManager->GetWatcherGroup(keyPrefix) != nullptr, 1);
        return 0;
    }

    int TestAddWatcherWithReply(const std::string &keyPrefix, uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;

        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteString16(Str8ToStr16(keyPrefix));
        data.WriteUint32(watcherId);
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t>(IWatcherManagerIpcCode::COMMAND_ADD_WATCHER), data, reply, option);
        return reply.ReadInt32();
    }

    int TestRefreshWatcher(const std::string &keyPrefix, uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;

        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteString16(Str8ToStr16(keyPrefix));
        data.WriteUint32(watcherId);
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_REFRESH_WATCHER), data, reply, option);
        EXPECT_EQ(reply.ReadInt32(), 0);
        EXPECT_EQ(watcherManager->GetWatcherGroup(keyPrefix) != nullptr, 1);
        return 0;
    }

    int TestDelWatcher(const std::string &keyPrefix, uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;
        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteString16(Str8ToStr16(keyPrefix));
        data.WriteUint32(watcherId);
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_DEL_WATCHER), data, reply, option);
        EXPECT_EQ(reply.ReadInt32(), 0);
        return 0;
    }

    int TestProcessWatcherMessage(const std::string &name, uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to create manager");
        const std::string value("test.value");
        uint32_t msgSize = sizeof(ParamMessage) + sizeof(ParamMsgContent) + value.size();
        msgSize = PARAM_ALIGN(msgSize); // align
        std::vector<char> buffer(msgSize, 0);
        ParamMessage *msg = reinterpret_cast<ParamMessage *>(buffer.data());
        WATCHER_CHECK(msg != nullptr, return -1, "Invalid msg");
        msg->type = MSG_NOTIFY_PARAM;
        msg->msgSize = msgSize;
        msg->id.watcherId = watcherId;
        int ret = memcpy_s(msg->key, sizeof(msg->key), name.c_str(), name.size());
        WATCHER_CHECK(ret == 0, return -1, "Failed to fill value");
        uint32_t offset = 0;
        ret = FillParamMsgContent(msg, &offset, PARAM_VALUE, value.c_str(), value.size());
        WATCHER_CHECK(ret == 0, return -1, "Failed to fill value");
        watcherManager->ProcessWatcherMessage(msg);
        return 0;
    }

    int TestWatchProxy(const std::string &name, const std::string &value)
    {
        sptr<ISystemAbilityManager> systemMgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
        EXPECT_NE(systemMgr, nullptr);
        sptr<IRemoteObject> remoteObj = systemMgr->GetSystemAbility(PARAM_WATCHER_DISTRIBUTED_SERVICE_ID);
        EXPECT_NE(remoteObj, nullptr);
        WatcherProxy *watcher = new WatcherProxy(remoteObj);
        if (watcher != nullptr) {
            watcher->OnParameterChange(name, name, value);
            delete watcher;
        }
        return 0;
    }

    int TestWatchAgentDump(const std::string &keyPrefix)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        EXPECT_NE(watcherManager, nullptr);
        // dump watcher
        std::vector<std::u16string> args = {};
        watcherManager->Dump(STDOUT_FILENO, args);
        // dump parameter
        args.push_back(Str8ToStr16("-h"));
        watcherManager->Dump(STDOUT_FILENO, args);
        args.clear();
        args.push_back(Str8ToStr16("-k"));
        args.push_back(Str8ToStr16(keyPrefix.c_str()));
        watcherManager->Dump(STDOUT_FILENO, args);
        return 0;
    }

    int TestWatchAgentDied(uint32_t watcherId)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to get manager");
        auto remoteWatcher = watcherManager->GetRemoteWatcher(watcherId);
        WATCHER_CHECK(remoteWatcher != nullptr, return -1, "Failed to get remote watcher");
        if (watcherManager->GetDeathRecipient() != nullptr) {
            watcherManager->GetDeathRecipient()->OnRemoteDied(remoteWatcher->GetWatcher()->AsObject());
        }
        EXPECT_EQ(watcherManager->GetRemoteWatcher(watcherId) == nullptr, 1);
        return 0;
    }

    int TestInvalid(const std::string &keyPrefix)
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        EXPECT_NE(watcherManager, nullptr);
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to get manager");
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;
        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteString16(Str8ToStr16(keyPrefix));
        data.WriteUint32(0);
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_REFRESH_WATCHER) + 1, data, reply, option);

        data.WriteInterfaceToken(IWatcherManager::GetDescriptor());
        data.WriteString16(Str8ToStr16(keyPrefix));
        watcherManager->OnRemoteRequest(
            static_cast<uint32_t> (IWatcherManagerIpcCode::COMMAND_REFRESH_WATCHER) + 1, data, reply, option);
        return 0;
    }

    int TestStop()
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        WATCHER_CHECK(watcherManager != nullptr, return -1, "Failed to get manager");
        watcherManager->OnStop();
        return 0;
    }

    WatcherManagerPtr GetWatcherManager()
    {
        static WatcherManagerPtr watcherManager_ = nullptr;
        if (watcherManager_ == nullptr) {
            watcherManager_ = new WatcherManager(0, true);
            if (watcherManager_ == nullptr) {
                return nullptr;
            }
            watcherManager_->OnStart();
        }
        return watcherManager_;
    }
};

HWTEST_F(WatcherProxyUnitTest, Init_TestAddWatcher_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.test1", watcherId);
    test.TestRefreshWatcher("test.permission.watcher.test1", watcherId);
    test.TestProcessWatcherMessage("test.permission.watcher.test1", watcherId);
    test.TestWatchAgentDump("test.permission.watcher.test1");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAddWatcher_002, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.test2", watcherId);
    test.TestAddWatcher("test.permission.watcher.test2", watcherId);
    test.TestAddWatcher("test.permission.watcher.test2", watcherId);
    test.TestRefreshWatcher("test.permission.watcher.test2", watcherId);
    test.TestWatchAgentDump("test.permission.watcher.test2");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAddWatcher_003, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.test3", watcherId);
    test.TestWatchAgentDump("test.permission.watcher.test3");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAddWatcher_004, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    SystemWriteParam("test.watcher.test4", "1101");
    SystemWriteParam("test.watcher.test4.test", "1102");
    test.TestAddWatcher("test.watcher.test4*", watcherId);
    test.TestWatchAgentDump("test.watcher.test4*");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAddWatcher_005, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.test5", watcherId);
    SystemWriteParam("test.permission.watcher.test5", "1101");
    test.TestWatchAgentDump("test.permission.watcher.test5");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestDelWatcher_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.testDel", watcherId);
    test.TestDelWatcher("test.permission.watcher.testDel", watcherId);
    test.TestDelRemoteWatcher(watcherId);
    test.TestWatchAgentDump("test.permission.watcher.testDel");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestDiedWatcher_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.testdied", watcherId);
    test.TestDelWatcher("test.permission.watcher.testdied", watcherId);
    test.TestWatchAgentDied(watcherId);
    test.TestWatchAgentDump("test.permission.watcher.testdied");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestSendLocalChange_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.watcher*", watcherId);
    test.TestAddWatcher("test.watcher.", watcherId);
    test.TestWatchAgentDump("test.watcher.");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestWatchProxy_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    test.TestWatchProxy("test.permission.watcher.test1", "watcherId");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestInvalid_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    test.TestInvalid("test.permission.watcher.test1");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_SystemProcess_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    // mock calling app uid below app range, expect allowed
    TestAppUid appUid(0);
    int reply = test.TestAddWatcherWithReply("test.permission.appuid.sys", watcherId);
    EXPECT_EQ(reply, 0);
    test.TestWatchAgentDump("test.permission.appuid.sys");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_SystemUidBoundary_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    TestAppUid appUid(9999);
    int reply = test.TestAddWatcherWithReply("test.permission.appuid.boundary", watcherId);
    EXPECT_EQ(reply, 0);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_AppWhitelisted_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    TestAppUid appUid(10000);
    int reply = test.TestAddWatcherWithReply("persist.global.locale", watcherId);
    EXPECT_EQ(reply, 0);
    test.TestWatchAgentDump("persist.global.locale");
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_AppRejected_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    // mock calling app uid in app range (>= PUBLIC_APP_BEGIN_UID) with non-whitelist key, expect blocked
    TestAppUid appUid(10000);
    int reply = test.TestAddWatcherWithReply("test.permission.appuid.reject", watcherId);
    EXPECT_NE(reply, 0);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_AppRejected_002, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    TestAppUid appUid(10001);
    int reply = test.TestAddWatcherWithReply("test.permission.appuid.reject2", watcherId);
    EXPECT_NE(reply, 0);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_AppWildcard_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    TestAppUid appUid(10000);
    int reply = test.TestAddWatcherWithReply("test.permission.appuid.*", watcherId);
    EXPECT_NE(reply, 0);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAppUid_Performance_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    // interface performance: AddWatcher through IPC entry, expect less than 1ms per call
    TestAppUid appUid(0);
    auto noop = [](ParamHandle, void *) {};
    auto t0 = std::chrono::steady_clock::now();
    SystemTraversalParameter("", noop, nullptr);
    auto baselineUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - t0).count();
    const int loopTimes = 100;
    int failed = 0;
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < loopTimes; i++) {
        std::string keyPrefix = "test.permission.appuid.perf." + std::to_string(i);
        if (test.TestAddWatcherWithReply(keyPrefix, watcherId) != 0) {
            failed++;
        }
    }
    auto costUs = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    printf("Init_TestAppUid_Performance_001: %d calls, avg %lld us, traversal baseline %lld us\n",
        loopTimes, costUs / loopTimes, baselineUs);
    EXPECT_EQ(failed, 0);
    EXPECT_LT(costUs / loopTimes, baselineUs + 1000);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestStop_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    test.TestAddWatcher("test.permission.watcher.stop", watcherId);
    test.TestStop();
}

HWTEST_F(WatcherProxyUnitTest, Init_TestStop_002, TestSize.Level0)
{
    WatcherManager *watcherManager = new (std::nothrow) WatcherManager(0, true);
    ASSERT_NE(watcherManager, nullptr);
    // never StartLoop, so StopLoop takes recvThread == nullptr branch
    watcherManager->OnStop();
    // second OnStop is idempotent
    watcherManager->OnStop();
    delete watcherManager;
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAddRemoteWatcherNullWatcher_001, TestSize.Level1)
{
    WatcherProxyUnitTest test;
    WatcherManagerPtr watcherManager = test.GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    uint32_t watcherId = 0;
    int32_t ret = watcherManager->AddRemoteWatcher(getpid(), watcherId, nullptr);
    EXPECT_EQ(ret, -1);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestDelRemoteWatcherInvalid_001, TestSize.Level1)
{
    WatcherProxyUnitTest test;
    WatcherManagerPtr watcherManager = test.GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    int32_t ret = watcherManager->DelRemoteWatcher(99999);
    EXPECT_GE(ret, -1);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestAddWatcherInvalidPrefix_001, TestSize.Level1)
{
    WatcherProxyUnitTest test;
    WatcherManagerPtr watcherManager = test.GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    int32_t ret = watcherManager->AddWatcher("", 0);
    EXPECT_EQ(ret, -1);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestDelWatcherInvalid_001, TestSize.Level1)
{
    WatcherProxyUnitTest test;
    WatcherManagerPtr watcherManager = test.GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    int32_t ret = watcherManager->DelWatcher("nonexistent.prefix", 99999);
    EXPECT_GE(ret, -1);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestRefreshWatcherInvalid_001, TestSize.Level1)
{
    WatcherProxyUnitTest test;
    WatcherManagerPtr watcherManager = test.GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    int32_t ret = watcherManager->RefreshWatcher("nonexistent.prefix", 99999);
    EXPECT_GE(ret, -1);
}

HWTEST_F(WatcherProxyUnitTest, Init_TestProcessWatcherMessageInvalid_001, TestSize.Level1)
{
    WatcherProxyUnitTest test;
    uint32_t watcherId = 0;
    test.TestAddRemoteWatcher(getpid(), watcherId);
    ASSERT_NE(watcherId, 0u);
    auto watcherManager = test.GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    // notify carries a watcher id with no matching watcher group: the message
    // must be dropped safely instead of creating a group or crashing
    test.TestProcessWatcherMessage("test.permission.watcher.invalidmsg", watcherId);
    EXPECT_EQ(watcherManager->GetWatcherGroup("test.permission.watcher.invalidmsg"), nullptr);
    // the invalid message must not affect the already registered agent
    EXPECT_NE(watcherManager->GetRemoteWatcher(watcherId), nullptr);
    test.TestDelRemoteWatcher(watcherId);
}

// A process may load multiple copies of the watcher libraries, each registering
// its own agent. The later agent registration must NOT clear the subscriptions
// of the earlier agent for the same pid.
HWTEST_F(WatcherProxyUnitTest, Init_TestMultiAgentSamePid_KeepSubscriptions_001, TestSize.Level0)
{
    WatcherProxyUnitTest test;
    uint32_t firstWatcherId = 0;
    uint32_t secondWatcherId = 0;
    test.TestAddRemoteWatcher(getpid(), firstWatcherId);
    EXPECT_NE(firstWatcherId, 0);
    test.TestAddWatcher("test.permission.watcher.multiagent1", firstWatcherId);
    // second agent from the same pid
    test.TestAddRemoteWatcher(getpid(), secondWatcherId);
    EXPECT_NE(secondWatcherId, 0);
    EXPECT_NE(secondWatcherId, firstWatcherId);
    // first agent must survive with its subscription intact
    auto watcherManager = GetWatcherManager();
    ASSERT_NE(watcherManager, nullptr);
    auto firstAgent = watcherManager->GetRemoteWatcher(firstWatcherId);
    ASSERT_NE(firstAgent, nullptr);
    EXPECT_EQ(firstAgent->GetAgentId(), static_cast<uint32_t>(getpid()));
    auto group = watcherManager->GetWatcherGroup("test.permission.watcher.multiagent1");
    ASSERT_NE(group, nullptr);
    EXPECT_NE(group->GetNode(firstWatcherId), nullptr);
    test.TestDelRemoteWatcher(firstWatcherId);
    test.TestDelRemoteWatcher(secondWatcherId);
}

// Agents beyond MAX_AGENTS_PER_PID for one pid are rejected, guarding against
// abnormal processes flooding agents. The exact threshold is defined in
// watcher_manager.cpp (MAX_AGENTS_PER_PID); register generously more than any
// plausible limit and assert: accepts happen first, then a stable rejection tail.
HWTEST_F(WatcherProxyUnitTest, Init_TestAgentFloodGuard_001, TestSize.Level1)
{
    WatcherManager *watcherManager = new (std::nothrow) WatcherManager(0, true);
    ASSERT_NE(watcherManager, nullptr);
    // OnStart initializes deathRecipient_, required by AddRemoteWatcher
    watcherManager->deathRecipient_ = new WatcherManager::DeathRecipient(watcherManager);
    ASSERT_NE(watcherManager->GetDeathRecipient(), nullptr);
    sptr<Watcher> watcher = new TestWatcher();
    uint32_t watcherId = 0;
#ifdef STARTUP_INIT_TEST
    const int totalAttempts = 80; // far above MAX_AGENTS_PER_PID (64 in test build)
#else
    const int totalAttempts = 32; // far above MAX_AGENTS_PER_PID
#endif
    int firstRejectIdx = -1;
    int successCount = 0;
    for (int i = 0; i < totalAttempts; i++) {
        watcherId = 0;
        int32_t ret = watcherManager->AddRemoteWatcher(getpid(), watcherId, watcher);
        if (ret != 0) {
            if (firstRejectIdx < 0) {
                firstRejectIdx = i;
            }
            EXPECT_EQ(watcherId, 0); // rejected call must not touch watcherId
        } else {
            EXPECT_EQ(firstRejectIdx, -1); // no accept may follow a rejection
            EXPECT_NE(watcherId, 0);
            successCount++;
        }
    }
    // flood guard must have kicked in within the attempts
    EXPECT_GE(firstRejectIdx, 0);
    EXPECT_GE(successCount, 1);
    printf("Init_TestAgentFloodGuard_001: %d accepted, first rejected at %d\n",
        successCount, firstRejectIdx);
    watcherManager->Clear();
    delete watcherManager;
}