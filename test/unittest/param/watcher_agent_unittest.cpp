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
#include <gtest/gtest.h>

#include <queue>

#include "if_system_ability_manager.h"
#include "init_param.h"
#include "iservice_registry.h"
#include "iwatcher.h"
#include "iwatcher_manager.h"
#include "message_parcel.h"
#include "parameter.h"
#include "param_manager.h"
#include "param_stub.h"
#include "param_utils.h"
#include "system_ability_definition.h"
#include "watcher.h"
#include "watcher_manager.h"
#include "watcher_manager_kits.h"
#include "watcher_manager_proxy.h"
#include "service_watcher.h"
#include "sysparam_errno.h"

using namespace testing::ext;
using namespace std;
using namespace OHOS;
using namespace OHOS::init_param;

int g_callbackCount = 0;
static void TestParameterChange(const char *key, const char *value, void *context)
{
    printf("TestParameterChange key:%s %s \n", key, value);
    g_callbackCount++;
}

static void TestWatcherCallBack(const char *key, const ServiceInfo *status)
{
    printf("TestWatcherCallBack key:%s %d", key, status->status);
}

static int g_serviceCallbackCount = 0;
static std::string g_serviceCallbackName;
static ServiceInfo g_serviceCallbackInfo = {};
static bool g_serviceWatcherRegistered = false;
static const char *TEST_SERVICE_NAME = "coverage_service";

static void TestServiceStatusChange(const char *key, const ServiceInfo *info)
{
    g_serviceCallbackCount++;
    g_serviceCallbackName = key;
    g_serviceCallbackInfo = *info;
}

using WatcherManagerPtr = WatcherManager *;

// Stub with scriptable per-method return sequences, used to inject IPC failures
// and verify that a failed subscribe keeps the existing agent and subscriptions.
class TestWatcherManagerStub : public WatcherManagerStub {
public:
    TestWatcherManagerStub() = default;
    ~TestWatcherManagerStub() override = default;

    int32_t AddRemoteWatcher(uint32_t id, uint32_t &watcherId, const sptr<IWatcher> &watcher) override
    {
        (void)id;
        (void)watcher;
        addRemoteWatcherCount_++;
        int32_t ret = PopResult(addRemoteWatcherResults_);
        if (ret != 0) {
            // keep the out watcherId untouched on failure, same as real IPC stub
            return ret;
        }
        if (addRemoteWatcherIds_.empty()) {
            watcherId = nextWatcherId_++;
        } else {
            watcherId = addRemoteWatcherIds_.front();
            addRemoteWatcherIds_.pop();
        }
        return ret;
    }

    int32_t DelRemoteWatcher(uint32_t remoteWatcherId) override
    {
        (void)remoteWatcherId;
        return 0;
    }

    int32_t AddWatcher(const std::string &keyPrefix, uint32_t remoteWatcherId) override
    {
        (void)keyPrefix;
        (void)remoteWatcherId;
        addWatcherCount_++;
        return PopResult(addWatcherResults_);
    }

    int32_t DelWatcher(const std::string &keyPrefix, uint32_t remoteWatcherId) override
    {
        (void)keyPrefix;
        (void)remoteWatcherId;
        return 0;
    }

    int32_t RefreshWatcher(const std::string &keyPrefix, uint32_t remoteWatcherId) override
    {
        (void)keyPrefix;
        (void)remoteWatcherId;
        refreshWatcherCount_++;
        return PopResult(refreshWatcherResults_);
    }

    int32_t AddWatcherInImage(const std::string &keyPrefix, uint32_t remoteWatcherId) override
    {
        (void)keyPrefix;
        (void)remoteWatcherId;
        addWatcherInImageCount_++;
        return PopResult(addWatcherInImageResults_);
    }

    static int32_t PopResult(std::queue<int32_t> &results)
    {
        if (results.empty()) {
            return 0;
        }
        int32_t ret = results.front();
        results.pop();
        return ret;
    }

    uint32_t nextWatcherId_ = 1;
    uint32_t addRemoteWatcherCount_ = 0;
    uint32_t addWatcherCount_ = 0;
    uint32_t refreshWatcherCount_ = 0;
    uint32_t addWatcherInImageCount_ = 0;
    std::queue<int32_t> addRemoteWatcherResults_ {};
    std::queue<uint32_t> addRemoteWatcherIds_ {};
    std::queue<int32_t> addWatcherResults_ {};
    std::queue<int32_t> refreshWatcherResults_ {};
    std::queue<int32_t> addWatcherInImageResults_ {};
};

// Inject a scriptable IWatcherManager stub into WatcherManagerKits so the
// AddWatcher/RefreshWatcher IPC results can be controlled per call.
// Caller is responsible for calling RestoreService when done.
static sptr<TestWatcherManagerStub> InjectWatcherManagerStub(void)
{
    WatcherManagerKits &instance = OHOS::init_param::WatcherManagerKits::GetInstance();
    // reset agent cache and installed watchers so each case starts clean
    instance.watcherManager_ = nullptr;
    instance.remoteWatcherId_ = 0;
    instance.remoteWatcher_ = nullptr;
    instance.watchers_.clear();
    sptr<TestWatcherManagerStub> stub = new TestWatcherManagerStub();
    instance.watcherManager_ = stub;
    return stub;
}

static void RestoreService(void)
{
    WatcherManagerKits &instance = OHOS::init_param::WatcherManagerKits::GetInstance();
    instance.watcherManager_ = nullptr;
    instance.remoteWatcherId_ = 0;
    instance.remoteWatcher_ = nullptr;
    instance.watchers_.clear();
}

class WatcherAgentUnitTest : public ::testing::Test {
public:
    WatcherAgentUnitTest() {}
    virtual ~WatcherAgentUnitTest() {}

    void SetUp()
    {
        if (GetParamSecurityLabel() != nullptr) {
            GetParamSecurityLabel()->cred.uid = 1000;  // 1000 test uid
            GetParamSecurityLabel()->cred.gid = 1000;  // 1000 test gid
        }
        SetTestPermissionResult(0);
        g_serviceCallbackCount = 0;
        g_serviceCallbackName.clear();
        g_serviceCallbackInfo = {};
    }
    void TearDown()
    {
        SetTestPermissionResult(0);
        if (g_serviceWatcherRegistered) {
            std::string prefix = std::string(STARTUP_SERVICE_CTL) + "." + TEST_SERVICE_NAME;
            RemoveParameterWatcher(prefix.c_str(), nullptr, nullptr);
            g_serviceWatcherRegistered = false;
        }
    }
    void TestBody() {}

    int TestAddWatcher0(size_t index)
    {
        int ret = 0;
        // has beed deleted
        ret = RemoveParameterWatcher("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_NE(ret, 0);

        // delete all
        ret = SystemWatchParameter("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        index++;
        ret = SystemWatchParameter("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        ret = RemoveParameterWatcher("test.permission.watcher.test1", nullptr, nullptr);
        EXPECT_EQ(ret, 0);
        // 非法
        ret = SystemWatchParameter("test.permission.watcher.tes^^^^t1*", TestParameterChange, nullptr);
        EXPECT_EQ(ret, PARAM_CODE_INVALID_NAME);
        ret = SystemWatchParameter("test.permission.read.test1*", TestParameterChange, nullptr);
        EXPECT_EQ(ret, DAC_RESULT_FORBIDED);
        return ret;
    }
    int TestAddWatcher()
    {
        size_t index = 1;
        int ret = SystemWatchParameter("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        ret = SystemWatchParameter("test.permission.watcher.test1*",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        // repeat add, return fail
        ret = SystemWatchParameter("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_NE(ret, 0);
        index++;
        ret = SystemWatchParameter("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        index++;
        ret = SystemWatchParameter("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);

        // delete
        ret = RemoveParameterWatcher("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        ret = RemoveParameterWatcher("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        index--;
        ret = RemoveParameterWatcher("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        index--;
        ret = RemoveParameterWatcher("test.permission.watcher.test1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        return TestAddWatcher0(index);
    }

    int TestDelWatcher()
    {
        size_t index = 1;
        int ret = SystemWatchParameter("test.permission.watcher.test3.1",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        ret = SystemWatchParameter("test.permission.watcher.test3.1*",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        ret = SystemWatchParameter("test.permission.watcher.test3.2",
            TestParameterChange, reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, 0);
        ret = SystemWatchParameter("test.permission.watcher.test3.2", TestParameterChange,
            reinterpret_cast<void *>(index));
        EXPECT_EQ(ret, PARAM_WATCHER_CALLBACK_EXIST);
        ret = SystemWatchParameter("test.permission.watcher.test3.1", nullptr, nullptr);
        EXPECT_EQ(ret, 0);
        ret = SystemWatchParameter("test.permission.watcher.test3.1*", nullptr, nullptr);
        EXPECT_EQ(ret, 0);
        ret = SystemWatchParameter("test.permission.watcher.test3.2", nullptr, nullptr);
        EXPECT_EQ(ret, 0);

        // 非法
        ret = SystemWatchParameter("test.permission.watcher.tes^^^^t1*", nullptr, nullptr);
        EXPECT_EQ(ret, PARAM_CODE_INVALID_NAME);
        ret = SystemWatchParameter("test.permission.read.test1*", nullptr, nullptr);
        EXPECT_EQ(ret, DAC_RESULT_FORBIDED);
        return 0;
    }

    int TestRecvMessage(const std::string &name)
    {
        MessageParcel data;
        MessageParcel reply;
        MessageOption option;
        data.WriteInterfaceToken(IWatcher::GetDescriptor());
        data.WriteString16(Str8ToStr16(name));
        data.WriteString16(Str8ToStr16(name));
        data.WriteString16(Str8ToStr16("watcherId"));
        g_callbackCount = 0;
        int ret = SystemWatchParameter(name.c_str(), TestParameterChange, nullptr);
        EXPECT_EQ(ret, 0);
        WatcherManagerKits &instance = OHOS::init_param::WatcherManagerKits::GetInstance();
        if (instance.remoteWatcher_ != nullptr) {
            instance.remoteWatcher_->OnRemoteRequest(static_cast<uint32_t>
                (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE), data, reply, option);
            instance.remoteWatcher_->OnRemoteRequest(static_cast<uint32_t>
                (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE) + 1, data, reply, option);
            instance.remoteWatcher_->OnParameterChange(name.c_str(), "testname", "testvalue");
            EXPECT_EQ(g_callbackCount, 2); // 2 is callback Count
            instance.remoteWatcher_->OnParameterChange(name.c_str(), "testname.2", "testvalue");
            EXPECT_EQ(g_callbackCount, 3); // 3 is callback Count
            instance.remoteWatcher_->OnParameterChange(name.c_str(), "testname.2", "testvalue");
            EXPECT_EQ(g_callbackCount, 3); // 3 is callback Count

            // prefix not exit
            instance.remoteWatcher_->OnParameterChange("44444444444444444444", "testname.2", "testvalue");
        }
        EXPECT_EQ(g_callbackCount, 3); // 3 is callback Count
        return 0;
    }

    int TestResetService()
    {
        sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
        WATCHER_CHECK(samgr != nullptr, return -1, "Get samgr failed");
        sptr<IRemoteObject> object = samgr->GetSystemAbility(PARAM_WATCHER_DISTRIBUTED_SERVICE_ID);
        WATCHER_CHECK(object != nullptr, return -1, "Get watcher manager object from samgr failed");
        OHOS::init_param::WatcherManagerKits &instance = OHOS::init_param::WatcherManagerKits::GetInstance();
        if (instance.GetDeathRecipient() != nullptr) {
            instance.GetDeathRecipient()->OnRemoteDied(object);
        }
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

    void TestWatcherProxy()
    {
        WatcherManagerPtr watcherManager = GetWatcherManager();
        ASSERT_NE(watcherManager, nullptr);

        WatcherManagerKits &instance = OHOS::init_param::WatcherManagerKits::GetInstance();
        sptr<Watcher> remoteWatcher = new OHOS::init_param::WatcherManagerKits::RemoteWatcher(&instance);
        ASSERT_NE(remoteWatcher, nullptr);

        MessageParcel data;
        MessageParcel reply;
        MessageOption option;
        data.WriteInterfaceToken(IWatcher::GetDescriptor());
        data.WriteString16(Str8ToStr16("name"));
        data.WriteString16(Str8ToStr16("name"));
        data.WriteString16(Str8ToStr16("watcherId"));
        remoteWatcher->OnRemoteRequest(static_cast<uint32_t>
            (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE), data, reply, option);

        // invalid parameter
        data.WriteInterfaceToken(IWatcher::GetDescriptor());
        data.WriteString16(Str8ToStr16("name"));
        data.WriteString16(Str8ToStr16("watcherId"));
        remoteWatcher->OnRemoteRequest(static_cast<uint32_t>
            (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE), data, reply, option);

        data.WriteInterfaceToken(IWatcher::GetDescriptor());
        data.WriteString16(Str8ToStr16("name"));
        remoteWatcher->OnRemoteRequest(static_cast<uint32_t>
            (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE), data, reply, option);

        data.WriteInterfaceToken(IWatcher::GetDescriptor());
        remoteWatcher->OnRemoteRequest(static_cast<uint32_t>
            (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE), data, reply, option);

        data.WriteInterfaceToken(IWatcher::GetDescriptor());
        data.WriteString16(Str8ToStr16("name"));
        data.WriteString16(Str8ToStr16("name"));
        data.WriteString16(Str8ToStr16("watcherId"));
        remoteWatcher->OnRemoteRequest(static_cast<uint32_t>
            (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE) + 1, data, reply, option);
        remoteWatcher->OnRemoteRequest(static_cast<uint32_t>
            (OHOS::init_param::IWatcherIpcCode::COMMAND_ON_PARAMETER_CHANGE) + 1, data, reply, option);

        uint32_t watcherId = 0;
        int32_t ret = watcherManager->AddRemoteWatcher(1000, watcherId, remoteWatcher);
        // add watcher
        ret = watcherManager->AddWatcher("test.watcher.proxy", watcherId);
        ASSERT_EQ(ret, 0);
        ret = watcherManager->DelWatcher("test.watcher.proxy", watcherId);
        ASSERT_EQ(ret, 0);
        ret = watcherManager->RefreshWatcher("test.watcher.proxy", watcherId);
        ASSERT_EQ(ret, 0);
        watcherManager->DelRemoteWatcher(watcherId);
    }
};

HWTEST_F(WatcherAgentUnitTest, Init_TestAddWatcher_001, TestSize.Level0)
{
    WatcherAgentUnitTest test;
    test.TestAddWatcher();
}

HWTEST_F(WatcherAgentUnitTest, Init_TestRecvMessage_001, TestSize.Level0)
{
    WatcherAgentUnitTest test;
    test.TestRecvMessage("test.permission.watcher.agent.test1");
}

HWTEST_F(WatcherAgentUnitTest, Init_TestDelWatcher_001, TestSize.Level0)
{
    WatcherAgentUnitTest test;
    test.TestDelWatcher();
}

HWTEST_F(WatcherAgentUnitTest, Init_TestResetService_001, TestSize.Level0)
{
    WatcherAgentUnitTest test;
    test.TestResetService();
    test.TestResetService();
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatcherService_001, TestSize.Level0)
{
    const char *errstr = "111111111111111111111111111111111111111111111111111111111111111111111111111111111111";
    ServiceWatchForStatus("param_watcher", TestWatcherCallBack);
    ServiceWaitForStatus("param_watcher", SERVICE_STARTED, 1);
    EXPECT_NE(ServiceWatchForStatus(errstr, TestWatcherCallBack), 0);
    EXPECT_NE(ServiceWatchForStatus(nullptr, TestWatcherCallBack), 0);
    WatchParameter("testParam", nullptr, nullptr);
    WatchParameter(nullptr, nullptr, nullptr);
}

HWTEST_F(WatcherAgentUnitTest, Init_TestInvalidWatcher_001, TestSize.Level0)
{
    int ret = SystemWatchParameter(nullptr, TestParameterChange, nullptr);
    ASSERT_NE(ret, 0);
    ret = RemoveParameterWatcher(nullptr, nullptr, nullptr);
    ASSERT_NE(ret, 0);
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatcherProxy_001, TestSize.Level0)
{
    WatcherAgentUnitTest test;
    test.TestWatcherProxy();
}

// AddWatcher failure must keep the existing agent and other subscriptions intact.
// The failure may be unrelated to the agent itself (eg. permission denied on the
// new keyPrefix); destroying the agent would silently clear the subscriptions of
// all other keyPrefixes held by this process and they would never be re-added.
HWTEST_F(WatcherAgentUnitTest, Init_TestAddWatcherFailKeepAgent_001, TestSize.Level0)
{
    sptr<TestWatcherManagerStub> stub = InjectWatcherManagerStub();
    ASSERT_NE(stub, nullptr);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    // subscribe A successfully
    int ret = SystemWatchParameter("test.permission.watcher.keeping.a", TestParameterChange,
        reinterpret_cast<void *>(1));
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(stub->addWatcherCount_, 1u);
    EXPECT_GT(instance.remoteWatcherId_, 0u);
    sptr<Watcher> agentBefore = instance.remoteWatcher_;
    uint32_t idBefore = instance.remoteWatcherId_;
    EXPECT_NE(agentBefore, nullptr);
    EXPECT_EQ(instance.watchers_.find("test.permission.watcher.keeping.a") != instance.watchers_.end(),
        true);

    // subscribe B but the server rejects it (eg. permission denied for B)
    stub->addWatcherResults_.push(-1);
    ret = SystemWatchParameter("test.permission.watcher.keeping.b", TestParameterChange,
        reinterpret_cast<void *>(2));
    EXPECT_EQ(ret, -1);
    // failure must NOT touch the agent: same agent, single AddWatcher attempt,
    // and B must not be cached locally
    EXPECT_EQ(stub->addWatcherCount_, 2u); // 2 means original for A + single attempt for B
    EXPECT_EQ(stub->addRemoteWatcherCount_, 1u); // 1 means agent was never re-registered
    EXPECT_EQ(instance.remoteWatcher_, agentBefore); // agent stub object kept alive
    EXPECT_EQ(instance.remoteWatcherId_, idBefore);
    EXPECT_EQ(instance.watchers_.find("test.permission.watcher.keeping.b") != instance.watchers_.end(),
        false);
    // A subscription is still cached locally and its agent still alive
    EXPECT_EQ(instance.watchers_.find("test.permission.watcher.keeping.a") != instance.watchers_.end(),
        true);
    RestoreService();
}

// RefreshWatcher failure (second registration of an existing keyPrefix) must also
// keep the agent: the agent may serve other subscriptions.
HWTEST_F(WatcherAgentUnitTest, Init_TestRefreshWatcherFailKeepAgent_001, TestSize.Level0)
{
    sptr<TestWatcherManagerStub> stub = InjectWatcherManagerStub();
    ASSERT_NE(stub, nullptr);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    // subscribe successfully
    int ret = SystemWatchParameter("test.permission.watcher.keeping.c", TestParameterChange,
        reinterpret_cast<void *>(1));
    EXPECT_EQ(ret, 0);
    sptr<Watcher> agentBefore = instance.remoteWatcher_;
    uint32_t idBefore = instance.remoteWatcherId_;
    EXPECT_NE(agentBefore, nullptr);
    // second registration of the same keyPrefix hits RefreshWatcher; make it fail
    stub->refreshWatcherResults_.push(-1);
    ret = SystemWatchParameter("test.permission.watcher.keeping.c", TestParameterChange,
        reinterpret_cast<void *>(2));
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(stub->refreshWatcherCount_, 1u); // 1 means single attempt, no retry
    EXPECT_EQ(stub->addRemoteWatcherCount_, 1u); // agent never re-registered
    EXPECT_EQ(instance.remoteWatcher_, agentBefore);
    EXPECT_EQ(instance.remoteWatcherId_, idBefore);
    RestoreService();
}

HWTEST_F(WatcherAgentUnitTest, Init_TestRefreshWatcherInImageFailKeepAgent_001, TestSize.Level0)
{
    sptr<TestWatcherManagerStub> stub = InjectWatcherManagerStub();
    ASSERT_NE(stub, nullptr);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    int ret = SystemWatchParameterInImage("test.permission.watcher.keeping.e", TestParameterChange,
        reinterpret_cast<void *>(1));
    EXPECT_EQ(ret, 0);
    sptr<Watcher> agentBefore = instance.remoteWatcher_;
    uint32_t idBefore = instance.remoteWatcherId_;
    EXPECT_NE(agentBefore, nullptr);
    stub->refreshWatcherResults_.push(-1);
    ret = SystemWatchParameterInImage("test.permission.watcher.keeping.e", TestParameterChange,
        reinterpret_cast<void *>(2));
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(stub->refreshWatcherCount_, 1u);
    EXPECT_EQ(stub->addRemoteWatcherCount_, 1u);
    EXPECT_EQ(instance.remoteWatcher_, agentBefore);
    EXPECT_EQ(instance.remoteWatcherId_, idBefore);
    EXPECT_EQ(instance.watchers_.find("test.permission.watcher.keeping.e") != instance.watchers_.end(),
        true);
    ret = SystemWatchParameterInImage("test.permission.watcher.keeping.e", TestParameterChange,
        reinterpret_cast<void *>(3));
    EXPECT_EQ(ret, 0);
    RestoreService();
}

HWTEST_F(WatcherAgentUnitTest, Init_TestRefreshWatcherFailRollbackListener_001, TestSize.Level0)
{
    sptr<TestWatcherManagerStub> stub = InjectWatcherManagerStub();
    ASSERT_NE(stub, nullptr);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    int ret = SystemWatchParameter("test.permission.watcher.keeping.f", TestParameterChange,
        reinterpret_cast<void *>(1));
    EXPECT_EQ(ret, 0);
    sptr<Watcher> agentBefore = instance.remoteWatcher_;
    uint32_t idBefore = instance.remoteWatcherId_;
    EXPECT_NE(agentBefore, nullptr);
    stub->refreshWatcherResults_.push(-1);
    ret = SystemWatchParameter("test.permission.watcher.keeping.f", TestParameterChange,
        reinterpret_cast<void *>(2));
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(stub->refreshWatcherCount_, 1u);
    EXPECT_EQ(stub->addRemoteWatcherCount_, 1u);
    EXPECT_EQ(instance.remoteWatcher_, agentBefore);
    EXPECT_EQ(instance.remoteWatcherId_, idBefore);
    ret = SystemWatchParameter("test.permission.watcher.keeping.f", TestParameterChange,
        reinterpret_cast<void *>(3));
    EXPECT_EQ(ret, 0);
    RestoreService();
}

// AddWatcherInImage failure must keep the agent and previously cached subscribers.
HWTEST_F(WatcherAgentUnitTest, Init_TestAddWatcherInImageFailKeepAgent_001, TestSize.Level0)
{
    sptr<TestWatcherManagerStub> stub = InjectWatcherManagerStub();
    ASSERT_NE(stub, nullptr);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    stub->addWatcherInImageResults_.push(-1);
    int ret = SystemWatchParameterInImage("test.permission.watcher.keeping.d", TestParameterChange,
        reinterpret_cast<void *>(1));
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(stub->addWatcherInImageCount_, 1u); // 1 means single attempt, no retry
    EXPECT_EQ(stub->addRemoteWatcherCount_, 1u); // agent registered once and never re-registered
    EXPECT_EQ(instance.watchers_.find("test.permission.watcher.keeping.d") != instance.watchers_.end(),
        false);
    EXPECT_NE(instance.remoteWatcher_, nullptr); // agent kept for other subscriptions
    RestoreService();
}

// GetRemoteWatcherLocked: repeated calls register the remote agent only once;
// AddRemoteWatcher failure returns 0 and recovery works after cache reset
HWTEST_F(WatcherAgentUnitTest, Init_TestGetRemoteWatcherLockedRepeat_001, TestSize.Level0)
{
    sptr<TestWatcherManagerStub> stub = InjectWatcherManagerStub();
    ASSERT_NE(stub, nullptr);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    instance.watchers_.clear();
    uint32_t id1 = instance.GetRemoteWatcher();
    EXPECT_GT(id1, 0u);
    // repeated calls hit the remoteWatcher_ cache, register the agent only once
    uint32_t id2 = instance.GetRemoteWatcher();
    uint32_t id3 = instance.GetRemoteWatcher();
    EXPECT_EQ(id1, id2);
    EXPECT_EQ(id1, id3);
    EXPECT_EQ(stub->addRemoteWatcherCount_, 1u); // 1 means agent registered once

    // AddRemoteWatcher failure makes GetRemoteWatcherLocked return 0 and,
    // as of the fix, clean the stale remoteWatcher_ itself, so a plain
    // retry (without manual cache reset) can re-register the agent
    instance.remoteWatcherId_ = 0;
    instance.remoteWatcher_ = nullptr;
    stub->addRemoteWatcherResults_.push(-1);
    uint32_t idFail = instance.GetRemoteWatcher();
    EXPECT_EQ(idFail, 0u);
    EXPECT_EQ(stub->addRemoteWatcherCount_, 2u); // 2 means 1 success + 1 fail
    // no manual cache reset here: verifies the failure branch cleaned the
    // stale remoteWatcher_ and the next call recovers transparently
    uint32_t idRecover = instance.GetRemoteWatcher();
    EXPECT_GT(idRecover, 0u);
    EXPECT_EQ(stub->addRemoteWatcherCount_, 3u); // 3 means 1 success + 1 fail + 1 recover
    RestoreService();
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatcherServiceInvalid_001, TestSize.Level0)
{
    EXPECT_EQ(ServiceWatchForStatus(nullptr, TestServiceStatusChange), EC_INVALID);
    EXPECT_EQ(ServiceWatchForStatus(TEST_SERVICE_NAME, nullptr), EC_INVALID);
    std::string longName(PARAM_NAME_LEN_MAX, 'a');
    EXPECT_EQ(ServiceWatchForStatus(longName.c_str(), TestServiceStatusChange), EC_SYSTEM_ERR);
    EXPECT_EQ(ServiceWatchForStatus("invalid^service", TestServiceStatusChange), EC_SYSTEM_ERR);
    EXPECT_EQ(g_serviceCallbackCount, 0);
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatcherServicePermission_001, TestSize.Level0)
{
    SetTestPermissionResult(DAC_RESULT_FORBIDED);
    EXPECT_EQ(ServiceWatchForStatus(TEST_SERVICE_NAME, TestServiceStatusChange), SYSPARAM_PERMISSION_DENIED);
    EXPECT_EQ(g_serviceCallbackCount, 0);
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatcherServiceCallback_001, TestSize.Level0)
{
    ASSERT_EQ(ServiceWatchForStatus(TEST_SERVICE_NAME, TestServiceStatusChange), 0);
    g_serviceWatcherRegistered = true;
    std::string prefix = std::string(STARTUP_SERVICE_CTL) + "." + TEST_SERVICE_NAME;
    std::string pidName = prefix + ".pid";
    const pid_t testPid = 1234;
    ASSERT_EQ(SystemWriteParam(pidName.c_str(), std::to_string(testPid).c_str()), 0);
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    ASSERT_NE(instance.remoteWatcher_, nullptr);
    EXPECT_EQ(instance.remoteWatcher_->OnParameterChange(prefix, prefix, std::to_string(SERVICE_STARTED)), 0);
    EXPECT_EQ(g_serviceCallbackCount, 1);
    EXPECT_EQ(g_serviceCallbackName, TEST_SERVICE_NAME);
    EXPECT_EQ(g_serviceCallbackInfo.status, SERVICE_STARTED);
    EXPECT_EQ(g_serviceCallbackInfo.pid, testPid);

    std::string missingPidName = prefix + ".child";
    EXPECT_EQ(instance.remoteWatcher_->OnParameterChange(prefix, missingPidName, std::to_string(SERVICE_STOPPED)), 0);
    EXPECT_EQ(g_serviceCallbackCount, 2); // 2 valid notifications
    EXPECT_EQ(g_serviceCallbackName, std::string(TEST_SERVICE_NAME) + ".child");
    EXPECT_EQ(g_serviceCallbackInfo.status, SERVICE_STOPPED);
    EXPECT_EQ(g_serviceCallbackInfo.pid, INVALID_PID);
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatcherServiceInvalidNotification_001, TestSize.Level0)
{
    ASSERT_EQ(ServiceWatchForStatus(TEST_SERVICE_NAME, TestServiceStatusChange), 0);
    g_serviceWatcherRegistered = true;
    std::string prefix = std::string(STARTUP_SERVICE_CTL) + "." + TEST_SERVICE_NAME;
    WatcherManagerKits &instance = WatcherManagerKits::GetInstance();
    ASSERT_NE(instance.remoteWatcher_, nullptr);
    EXPECT_EQ(instance.remoteWatcher_->OnParameterChange(prefix, prefix, "invalid"), 0);
    EXPECT_EQ(g_serviceCallbackCount, 0);
    std::string longKey(PARAM_NAME_LEN_MAX, 'a');
    EXPECT_EQ(instance.remoteWatcher_->OnParameterChange(prefix, longKey, "1"), 0);
    EXPECT_EQ(g_serviceCallbackCount, 0);
    EXPECT_EQ(instance.remoteWatcher_->OnParameterChange(prefix, "short", "1"), 0);
    EXPECT_EQ(g_serviceCallbackCount, 0);
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatchParameterResult_001, TestSize.Level0)
{
    EXPECT_EQ(WatchParameter(nullptr, TestParameterChange, nullptr), EC_INVALID);
#ifdef NO_PARAM_WATCHER
    const char *prefix = "test.permission.watcher.disabled.coverage";
    EXPECT_EQ(WatchParameter(prefix, TestParameterChange, nullptr), EC_INVALID);
#else
    EXPECT_EQ(WatchParameter("invalid^prefix", TestParameterChange, nullptr), PARAM_CODE_INVALID_NAME);
    const char *prefix = "test.permission.watcher.service.coverage";
    EXPECT_EQ(WatchParameter(prefix, TestParameterChange, nullptr), 0);
    EXPECT_EQ(WatchParameter(prefix, nullptr, nullptr), 0);
#endif
}

HWTEST_F(WatcherAgentUnitTest, Init_TestWatchParameterInImageResult_001, TestSize.Level0)
{
    EXPECT_EQ(WatchParameterInImage(nullptr, TestParameterChange, nullptr), EC_INVALID);
#ifdef NO_PARAM_WATCHER
    const char *prefix = "test.permission.watcher.disabled.coverage";
    EXPECT_EQ(WatchParameterInImage(prefix, TestParameterChange, nullptr), EC_INVALID);
#else
    EXPECT_EQ(WatchParameterInImage("invalid^prefix", TestParameterChange, nullptr), PARAM_CODE_INVALID_NAME);
    const char *prefix = "test.permission.watcher.image.coverage";
    EXPECT_EQ(WatchParameterInImage(prefix, TestParameterChange, nullptr), 0);
    EXPECT_EQ(WatchParameterInImage(prefix, nullptr, nullptr), 0);
#endif
}
