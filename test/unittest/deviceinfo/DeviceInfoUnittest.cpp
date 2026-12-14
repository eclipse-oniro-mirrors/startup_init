/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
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
#include <chrono>
#include <thread>
#include <string>
#include <cstring>
#include <vector>
#include <iostream>
#include <gtest/gtest.h>

#include "accesstoken_kit.h"
#include "parameter.h"
#include "system_ability_definition.h"
#include "if_system_ability_manager.h"
#include "iservice_registry.h"
#include "parcel.h"
#include "string_ex.h"
#include "device_info_kits.h"
#include "device_info_load.h"
#include "device_info_proxy.h"
#include "idevice_info.h"
#include "device_info_stub.h"
#include "device_info_service.h"
#include "sysparam_errno.h"
#include "boardinfo.h"

using namespace testing::ext;
using namespace std;
using namespace OHOS;

int g_tokenType = OHOS::Security::AccessToken::TOKEN_HAP;
int g_tokenVerifyResult = 0;
namespace OHOS {
namespace Security {
namespace AccessToken {
ATokenTypeEnum AccessTokenKit::GetTokenTypeFlag(AccessTokenID tokenID)
{
    return static_cast<ATokenTypeEnum>(g_tokenType);
}
int AccessTokenKit::VerifyAccessToken(AccessTokenID tokenID, const std::string& permissionName)
{
    return g_tokenVerifyResult;
}
} // namespace AccessToken
} // namespace Security
} // namespace OHOS

const int UDID_LEN = 65;
constexpr int DISK_SN_LEN = 65;
namespace init_ut {
using DeviceInfoServicePtr = OHOS::device_info::DeviceInfoService *;
class DeviceInfoUnittest : public testing::Test {
public:
    DeviceInfoUnittest() {};
    virtual ~DeviceInfoUnittest() {};
    static void SetUpTestCase(void) {};
    static void TearDownTestCase(void) {};
    void SetUp() {};
    void TearDown() {};
    void TestBody(void) {};
    DeviceInfoServicePtr GetDeviceInfoService()
    {
        static DeviceInfoServicePtr deviceInfoServicePtr = nullptr;
        if (deviceInfoServicePtr == nullptr) {
            deviceInfoServicePtr = new OHOS::device_info::DeviceInfoService(0, true);
            if (deviceInfoServicePtr == nullptr) {
                return nullptr;
            }
            deviceInfoServicePtr->OnStart();
        }
        return deviceInfoServicePtr;
    }
};

HWTEST_F(DeviceInfoUnittest, Init_DevInfoAgentTest_001, TestSize.Level1)
{
    OHOS::device_info::DeviceInfoKits &kits = OHOS::device_info::DeviceInfoKits::GetInstance();
    std::string serial = {};
    int ret = kits.GetSerialID(serial);
    EXPECT_EQ(ret, SYSPARAM_PERMISSION_DENIED);
    ret = kits.GetUdid(serial);
    EXPECT_EQ(ret, SYSPARAM_PERMISSION_DENIED);
    ret = kits.GetDiskSN(serial);
    EXPECT_EQ(ret, SYSPARAM_PERMISSION_DENIED);
    ret = kits.GetCpuId(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetCpuArchitecture(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetCpuVendor(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetBoardSerial(serial);
    EXPECT_EQ(ret, SYSPARAM_PERMISSION_DENIED);
    ret = kits.GetBoardVendor(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetBoardProductName(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetBiosVendor(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetBiosVersion(serial);
    EXPECT_EQ(ret, 0);
    ret = kits.GetBiosReleaseDate(serial);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(DeviceInfoUnittest, Init_DevInfoDiedTest_001, TestSize.Level1)
{
    sptr<ISystemAbilityManager> samgr = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    DINFO_CHECK(samgr != nullptr, return, "Get samgr failed");
    sptr<IRemoteObject> object = samgr->GetSystemAbility(SYSPARAM_DEVICE_SERVICE_ID);
    DINFO_CHECK(object != nullptr, return, "Get deviceinfo manager object from samgr failed");
    OHOS::device_info::DeviceInfoKits &kits = OHOS::device_info::DeviceInfoKits::GetInstance();
    if (kits.GetDeathRecipient() != nullptr) {
        kits.GetDeathRecipient()->OnRemoteDied(object);
    }
    std::string serial = {};
    int ret = kits.GetSerialID(serial);
    EXPECT_EQ(ret, SYSPARAM_PERMISSION_DENIED);
}

HWTEST_F(DeviceInfoUnittest, Init_DevInfoAgentFail_001, TestSize.Level1)
{
    sptr<OHOS::device_info::DeviceInfoLoad> deviceInfoLoad = new (std::nothrow) OHOS::device_info::DeviceInfoLoad();
    ASSERT_NE(deviceInfoLoad, nullptr);
    deviceInfoLoad->OnLoadSystemAbilityFail(SYSPARAM_DEVICE_SERVICE_ID);
    deviceInfoLoad->OnLoadSystemAbilityFail(SYSPARAM_DEVICE_SERVICE_ID + 1);

    OHOS::device_info::DeviceInfoKits &kits = OHOS::device_info::DeviceInfoKits::GetInstance();
    kits.FinishStartSAFailed();
}

HWTEST_F(DeviceInfoUnittest, Init_DeviceInfoServiceInvalidTokenTest_001, TestSize.Level1)
{
    string result;
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    g_tokenType = OHOS::Security::AccessToken::TOKEN_INVALID;
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_UDID), data, reply, option);
}

HWTEST_F(DeviceInfoUnittest, Init_DeviceInfoServiceFailTest_001, TestSize.Level1)
{
    string result;
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    g_tokenType = OHOS::Security::AccessToken::TOKEN_HAP;
    g_tokenVerifyResult = OHOS::Security::AccessToken::TypePermissionState::PERMISSION_DENIED;

    // udid
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_UDID),
        data, reply, option);
    // serial
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_SERIAL_I_D),
        data, reply, option);
}

HWTEST_F(DeviceInfoUnittest, Init_DeviceInfoServiceTest_001, TestSize.Level1)
{
    string result;
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);
    MessageParcel data;
    MessageParcel reply;
    MessageOption option;
    g_tokenType = OHOS::Security::AccessToken::TOKEN_HAP;
    g_tokenVerifyResult = OHOS::Security::AccessToken::TypePermissionState::PERMISSION_GRANTED;
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_UDID),
        data, reply, option);
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_SERIAL_I_D),
        data, reply, option);
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t>(OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_DISK_S_N),
        data, reply, option);
    data.WriteInterfaceToken(OHOS::device_info::DeviceInfoStub::GetDescriptor());
    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_DISK_S_N) + 1,
        data, reply, option);

    deviceInfoService->OnRemoteRequest
        (static_cast<uint32_t> (OHOS::device_info::IDeviceInfoIpcCode::COMMAND_GET_DISK_S_N) + 1,
        data, reply, option);
    std::this_thread::sleep_for(std::chrono::seconds(3)); // wait sa unload 3s
    deviceInfoService->GetUdid(result);
    deviceInfoService->GetSerialID(result);
    deviceInfoService->GetDiskSN(result);
    deviceInfoService->OnStop();
    std::vector<std::u16string> args = {};
    deviceInfoService->Dump(STDOUT_FILENO, args);
    deviceInfoService->Dump(-1, args);
}

HWTEST_F(DeviceInfoUnittest, Init_TestInterface_001, TestSize.Level1)
{
    char localDeviceId[UDID_LEN] = {0};
    int ret = AclGetDevUdid(nullptr, UDID_LEN);
    ASSERT_NE(ret, 0);
    ret = AclGetDevUdid(localDeviceId, 2); // 2 test
    ASSERT_NE(ret, 0);

    ret = AclGetDevUdid(localDeviceId, UDID_LEN);
    const char *serialNumber = AclGetSerial();
    EXPECT_NE(nullptr, serialNumber);
}

HWTEST_F(DeviceInfoUnittest, Init_TestInterface_002, TestSize.Level1)
{
    char diskSN[DISK_SN_LEN] = {0};
    int ret = AclGetDiskSN(nullptr, DISK_SN_LEN);
    ASSERT_NE(ret, 0);
    ret = AclGetDiskSN(diskSN, 2); // 2 test
    ASSERT_NE(ret, 0);
}

HWTEST_F(DeviceInfoUnittest, Init_TestDeviceInfoProxy_001, TestSize.Level1)
{
    sptr<device_info::DeviceInfoProxy> proxy;
    {
        OHOS::device_info::DeviceInfoKits &kits = device_info::DeviceInfoKits::GetInstance();
        std::unique_lock<std::mutex> lock(kits.lock_);
        auto remotePtr = device_info::DeviceInfoKits::GetInstance().GetService(lock);
        ASSERT_NE(remotePtr, nullptr);
        auto remote = remotePtr->AsObject();
        proxy = new(std::nothrow) device_info::DeviceInfoProxy(remote);
        ASSERT_NE(proxy, nullptr);
    }
    device_info::DeviceInfoKits::GetInstance().FinishStartSASuccess(proxy->AsObject());
    std::string udid;
    std::string serialId;
    proxy->GetUdid(udid);
    proxy->GetSerialID(serialId);
    std::string diskSNResult;
    proxy->GetDiskSN(diskSNResult);

    char localDeviceId[UDID_LEN] = {0};
    (void)AclGetDevUdid(localDeviceId, UDID_LEN);
    const char *serialNumber = AclGetSerial();
    EXPECT_NE(nullptr, serialNumber);

    serialNumber = AclGetCpuId();
    EXPECT_NE(nullptr, serialNumber);
    serialNumber = AclGetCpuArchitecture();
    EXPECT_NE(nullptr, serialNumber);
    serialNumber = AclGetCpuVendor();
    EXPECT_NE(nullptr, serialNumber);
    char boardSn[17] = {0};
    int ret = AclGetBoardSerial(boardSn, sizeof(boardSn));
    EXPECT_GE(ret, SYSPARAM_PERMISSION_DENIED);
    serialNumber = AclGetBoardVendor();
    EXPECT_NE(nullptr, serialNumber);
    serialNumber = AclGetBoardProductName();
    EXPECT_NE(nullptr, serialNumber);
    serialNumber = AclGetBiosVendor();
    EXPECT_NE(nullptr, serialNumber);
    serialNumber = AclGetBiosVersion();
    EXPECT_NE(nullptr, serialNumber);
    serialNumber = AclGetBiosReleaseDate();
    EXPECT_NE(nullptr, serialNumber);
    
    char diskSN[DISK_SN_LEN] = {0};
    AclGetDevUdid(diskSN, DISK_SN_LEN);
}

HWTEST_F(DeviceInfoUnittest, Init_TestDeviceInfoProxy_002, TestSize.Level1)
{
    sptr<device_info::DeviceInfoProxy> proxy = new(std::nothrow) device_info::DeviceInfoProxy(nullptr);
    ASSERT_NE(proxy, nullptr);

    std::string udid;
    std::string serialId;
    proxy->GetUdid(udid);
    proxy->GetSerialID(serialId);
    std::string diskSN;
    proxy->GetDiskSN(diskSN);
}

HWTEST_F(DeviceInfoUnittest, Init_TestDevicekits_001, TestSize.Level1)
{
    OHOS::device_info::DeviceInfoKits &instance = OHOS::device_info::DeviceInfoKits::GetInstance();
    std::unique_lock<std::mutex> lock(instance.lock_);
    EXPECT_NE(nullptr, instance.RetryGetService(lock));
}

HWTEST_F(DeviceInfoUnittest, Init_TestDevicekits_002, TestSize.Level1)
{
    OHOS::device_info::DeviceInfoKits &instance = OHOS::device_info::DeviceInfoKits::GetInstance();
    instance.deviceInfoService_ = nullptr;
    std::unique_lock<std::mutex> lock(instance.lock_);
    EXPECT_NE(nullptr, instance.RetryGetService(lock));
}

HWTEST_F(DeviceInfoUnittest, Init_GetCpuIdBasic_001, TestSize.Level1)
{
    const char *cpuId = OH_BoardInfo_GetCpuId();
    EXPECT_NE(nullptr, cpuId);
}
 
HWTEST_F(DeviceInfoUnittest, Init_GetCpuIdEmpty_001, TestSize.Level1)
{
    const char *cpuId = OH_BoardInfo_GetCpuId();
    EXPECT_NE(nullptr, cpuId);
    EXPECT_GE(strlen(cpuId), 0);
}
 
HWTEST_F(DeviceInfoUnittest, Init_GetBoardSerialBasic_001, TestSize.Level1)
{
    char boardSn[17] = { 0 };
    int32_t ret = OH_BoardInfo_GetBoardSn(boardSn);
    EXPECT_TRUE(ret == 0 || ret == BOARD_INFO_PERMISSION_DENIED_CODE);
}
 
HWTEST_F(DeviceInfoUnittest, Init_GetBoardSerialPermissionDenied_001, TestSize.Level1)
{
    g_tokenType = OHOS::Security::AccessToken::TOKEN_HAP;
    g_tokenVerifyResult = OHOS::Security::AccessToken::TypePermissionState::PERMISSION_DENIED;
    char boardSn[17] = { 0 };
    int32_t ret = OH_BoardInfo_GetBoardSn(boardSn);
    EXPECT_EQ(ret, BOARD_INFO_PERMISSION_DENIED_CODE);
    g_tokenVerifyResult = 0;
}
 
HWTEST_F(DeviceInfoUnittest, Init_GetBoardSerialHdiUnavailable_001, TestSize.Level1)
{
    char boardSn[17] = { 0 };
    int32_t ret = OH_BoardInfo_GetBoardSn(boardSn);
    EXPECT_TRUE(ret == 0 || ret == BOARD_INFO_PERMISSION_DENIED_CODE);
}
 
HWTEST_F(DeviceInfoUnittest, Init_AclApiRegression_001, TestSize.Level1)
{
    const char *aclCpuId = AclGetCpuId();
    const char *cpuId = OH_BoardInfo_GetCpuId();
    EXPECT_NE(nullptr, aclCpuId);
    EXPECT_NE(nullptr, cpuId);
 
    int32_t ret = OH_BoardInfo_GetBoardSn(nullptr);
    EXPECT_EQ(ret, 401);
 
    char aclBoardSn[17] = { 0 };
    char boardSn[17] = { 0 };
    int aclRet = AclGetBoardSerial(aclBoardSn, sizeof(aclBoardSn));
    EXPECT_TRUE(aclRet == 0 || aclRet == SYSPARAM_PERMISSION_DENIED);
    ret = OH_BoardInfo_GetBoardSn(boardSn);
    EXPECT_TRUE(ret == 0 || ret == BOARD_INFO_PERMISSION_DENIED_CODE);
}

// 验证多线程并发调用 AclGetDiskSN/AclGetDevUdid 时不会因线程间共享缓冲区
HWTEST_F(DeviceInfoUnittest, Init_TestAclInterfaceMultithread_001, TestSize.Level1)
{
    constexpr int threadNum = 8;
    std::vector<std::string> results(threadNum);
    std::vector<int> rets(threadNum, -1);
    std::vector<std::thread> threads;
    threads.reserve(threadNum);
    for (int i = 0; i < threadNum; ++i) {
        threads.emplace_back([&results, &rets, i]() {
            char diskSN[DISK_SN_LEN] = {0};
            rets[i] = AclGetDiskSN(diskSN, DISK_SN_LEN);
            results[i] = std::string(diskSN);

            char udid[UDID_LEN] = {0};
            (void)AclGetDevUdid(udid, UDID_LEN);
        });
    }
    for (auto &t : threads) {
        t.join();
    }
    for (int i = 0; i < threadNum; ++i) {
        EXPECT_NE(rets[i], -1);
    }
}

// 验证 AclGetDiskSN 边界参数校验：nullptr / size 不足应返回 SYSPARAM_INVALID_INPUT。
HWTEST_F(DeviceInfoUnittest, Init_TestAclGetDiskSNBoundary_001, TestSize.Level1)
{
    EXPECT_EQ(AclGetDiskSN(nullptr, DISK_SN_LEN), SYSPARAM_INVALID_INPUT);
    char diskSN[DISK_SN_LEN] = {0};
    EXPECT_EQ(AclGetDiskSN(diskSN, DISK_SN_LEN - 1), SYSPARAM_INVALID_INPUT);
    // 合法入参应返回 0 或权限拒绝，但不能是参数校验失败
    int ret = AclGetDiskSN(diskSN, DISK_SN_LEN);
    EXPECT_NE(ret, SYSPARAM_INVALID_INPUT);
}

// 验证 boardInfo cache hit 分支：注入 cache 后 GetBiosReleaseDate 应返回注入值而非空
HWTEST_F(DeviceInfoUnittest, Init_BoardInfoCacheHitTest_001, TestSize.Level1)
{
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);

    const std::string testBiosReleaseDate = "test_bios_date_001";
    deviceInfoService->TestInjectBoardInfoCache("v1", "v2", "v3", "v4", "v5",
        "v6", "v7", "v8", testBiosReleaseDate);

    // GetBiosReleaseDate 的 cache 检查在 #ifdef INIT_SUPPORT_BOARDINFO_HDI 之前，
    // 无 HDI 支持时也能验证 cache hit 分支
    std::string result;
    EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
    EXPECT_EQ(result, testBiosReleaseDate);

    // OnStop 清理 cache 后应走 cache miss 分支，返回空字符串
    deviceInfoService->OnStop();
    EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
    EXPECT_EQ(result, "");
}

// 验证 boardInfo cache miss 分支：未注入 cache 时 GetBiosReleaseDate 应走 miss 路径返回空
HWTEST_F(DeviceInfoUnittest, Init_BoardInfoCacheMissTest_001, TestSize.Level1)
{
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);

    deviceInfoService->OnStop(); // 确保起始状态 cache 为空

    std::string result = "non_empty_initial";
    EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
    EXPECT_EQ(result, "");

    // 连续调用多次，验证 cache miss 分支稳定性
    for (int i = 0; i < 3; ++i) {
        result = "non_empty";
        EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
        EXPECT_EQ(result, "");
    }
}

// 验证 OnStop 后 cache 被清理：注入 -> 命中 -> OnStop -> miss
HWTEST_F(DeviceInfoUnittest, Init_BoardInfoCacheClearTest_001, TestSize.Level1)
{
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);

    deviceInfoService->TestInjectBoardInfoCache("a", "b", "c", "d", "e",
        "f", "g", "h", "inject_date");

    std::string result;
    EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
    EXPECT_EQ(result, "inject_date");

    deviceInfoService->OnStop();

    EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
    EXPECT_EQ(result, "");

    // 再次注入验证 OnStop 后 cache 可重新填充
    deviceInfoService->TestInjectBoardInfoCache("a", "b", "c", "d", "e",
        "f", "g", "h", "second_date");
    EXPECT_EQ(deviceInfoService->GetBiosReleaseDate(result), 0);
    EXPECT_EQ(result, "second_date");

    deviceInfoService->OnStop();
}

HWTEST_F(DeviceInfoUnittest, Init_DeviceInfoServiceMemMgrTest_001, TestSize.Level1)
{
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);
    deviceInfoService->OnAddSystemAbility(MEMORY_MANAGER_SA_ID, "");
    deviceInfoService->OnRemoveSystemAbility(MEMORY_MANAGER_SA_ID, "");
}

HWTEST_F(DeviceInfoUnittest, Init_DeviceInfoServiceMemMgrTest_002, TestSize.Level1)
{
    DeviceInfoServicePtr deviceInfoService = GetDeviceInfoService();
    ASSERT_NE(deviceInfoService, nullptr);
    deviceInfoService->OnAddSystemAbility(SYSPARAM_DEVICE_SERVICE_ID, "");
    deviceInfoService->OnRemoveSystemAbility(SYSPARAM_DEVICE_SERVICE_ID, "");
}
}  // namespace init_ut
