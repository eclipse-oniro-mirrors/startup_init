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
#include "device_info_kits.h"

#include "beget_ext.h"
#include "device_info_proxy.h"
#include "device_info_load.h"
#include "idevice_info.h"
#include "if_system_ability_manager.h"
#include "iservice_registry.h"
#include "system_ability_definition.h"
#include "securec.h"
#include "sysparam_errno.h"

namespace OHOS {
namespace device_info {

static const int DEVINFO_SAID = 3902;
static const int DEVICEINFO_LOAD_SA_TIMEOUT_MS = 5000;
static const int NOT_FOUND_SERVICE_ERROR_NUMBER = 29189;

DeviceInfoKits::DeviceInfoKits() {}

DeviceInfoKits::~DeviceInfoKits() {}

DeviceInfoKits &DeviceInfoKits::GetInstance()
{
    return DelayedRefSingleton<DeviceInfoKits>::GetInstance();
}

void DeviceInfoKits::LoadDeviceInfoSa(std::unique_lock<std::mutex> &lock)
{
    DINFO_LOGV("deviceInfoService_ is %d", deviceInfoService_ == nullptr);
    if (deviceInfoService_ != nullptr) {
        return;
    }
    auto sam = SystemAbilityManagerClient::GetInstance().GetSystemAbilityManager();
    DINFO_CHECK(sam != nullptr, return, "GetSystemAbilityManager return null");

    auto remoteObject = sam->CheckSystemAbility(DEVINFO_SAID);
    if (remoteObject) {
        DINFO_LOGV("deviceinfo sa is already loaded");
        deviceInfoService_ = iface_cast<IDeviceInfo>(remoteObject);
        return;
    }
    sptr<DeviceInfoLoad> deviceInfoLoad = new (std::nothrow) DeviceInfoLoad();
    DINFO_CHECK(deviceInfoLoad != nullptr, return, "new deviceInfoLoad fail.");

    int32_t ret = sam->LoadSystemAbility(SYSPARAM_DEVICE_SERVICE_ID, deviceInfoLoad);
    DINFO_CHECK(ret == ERR_OK, return, "LoadSystemAbility deviceinfo sa failed");

    if (deathRecipient_ == nullptr) {
        deathRecipient_ = new DeathRecipient();
    }

    // wait_for release lock and block until time out(60s) or match the condition with notice
    auto waitStatus = deviceInfoLoadCon_.wait_for(lock, std::chrono::milliseconds(DEVICEINFO_LOAD_SA_TIMEOUT_MS),
        [this]() { return deviceInfoService_ != nullptr; });
    if (!waitStatus || deviceInfoService_ == nullptr) {
        // time out or loadcallback fail
        DINFO_LOGE("tokensync load sa timeout");
        return;
    }

    // for dead
    auto object = deviceInfoService_->AsObject();
    if ((object->IsProxyObject()) && (!object->AddDeathRecipient(deathRecipient_))) {
        DINFO_LOGE("Failed to add death recipient");
    }
}

sptr<IDeviceInfo> DeviceInfoKits::GetService(std::unique_lock<std::mutex> &lock)
{
    LoadDeviceInfoSa(lock);
    return deviceInfoService_;
}

void DeviceInfoKits::FinishStartSASuccess(const sptr<IRemoteObject> &remoteObject)
{
    DINFO_LOGI("get deviceinfo sa success.");
    // get lock which wait_for release and send a notice so that wait_for can out of block
    std::unique_lock<std::mutex> lock(lock_);
    deviceInfoService_ = iface_cast<IDeviceInfo>(remoteObject);
    deviceInfoLoadCon_.notify_one();
}

void DeviceInfoKits::FinishStartSAFailed()
{
    DINFO_LOGI("Get deviceinfo sa failed.");
    // get lock which wait_for release and send a notice
    std::unique_lock<std::mutex> lock(lock_);
    deviceInfoService_ = nullptr;
    deviceInfoLoadCon_.notify_one();
}

sptr<IDeviceInfo> DeviceInfoKits::RetryGetService(std::unique_lock<std::mutex> &lock)
{
    DINFO_LOGI("deviceService is dead, retry get service");
    if (deviceInfoService_ != nullptr) {
        sptr<IRemoteObject> object = deviceInfoService_->AsObject();
        if ((deathRecipient_ != nullptr)) {
            DINFO_CHECK(object != nullptr, return GetService(lock), "object is null");
            object->RemoveDeathRecipient(deathRecipient_);
        }
        if (object != nullptr) {
            deviceInfoService_ = nullptr;
        }
    }
    return GetService(lock);
}

int32_t DeviceInfoKits::GetUdid(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    auto &resultPair = udidCache_;
    if (resultPair.has_value()) {
        int32_t ret = resultPair->first;
        result = resultPair->second;
        DINFO_LOGV("GetUdid from resultPair ret = %d", ret);
        return ret;
    }
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "Failed to get deviceinfo manager");
    int ret = deviceService->GetUdid(result);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "Failed to get deviceinfo manager again");
        ret = newDeviceService->GetUdid(result);
    }
    DINFO_LOGI("GetUdid from remote ret = %d", ret);
    if (ret == 0 || ret == SYSPARAM_PERMISSION_DENIED) {
        resultPair = std::make_optional(std::make_pair(ret, result));
    }
    return ret;
}

int32_t DeviceInfoKits::GetSerialID(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    auto &resultPair = serialCache_;
    if (resultPair.has_value()) {
        int32_t ret = resultPair->first;
        result = resultPair->second;
        DINFO_LOGV("GetSerialID from resultPair ret = %d", ret);
        return ret;
    }
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "Failed to get deviceinfo manager");
    int ret = deviceService->GetSerialID(result);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "Failed to get deviceinfo manager again");
        ret = newDeviceService->GetSerialID(result);
    }
    DINFO_LOGI("GetSerialID from remote ret = %d", ret);
    if (ret == 0 || ret == SYSPARAM_PERMISSION_DENIED) {
        resultPair = std::make_optional(std::make_pair(ret, result));
    }
    return ret;
}

int32_t DeviceInfoKits::GetDiskSN(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    auto &resultPair = diskSnCache_;
    if (resultPair.has_value()) {
        int32_t ret = resultPair->first;
        result = resultPair->second;
        DINFO_LOGV("GetDiskSN from resultPair ret = %d", ret);
        return ret;
    }
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "Failed to get deviceinfo manager");
    int ret = deviceService->GetDiskSN(result);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "Failed to get deviceinfo manager again");
        ret = newDeviceService->GetDiskSN(result);
    }
    DINFO_LOGI("GetDiskSN from remote ret = %d", ret);
    if (ret == 0 || ret == SYSPARAM_PERMISSION_DENIED) {
        resultPair = std::make_optional(std::make_pair(ret, result));
    }
    return ret;
}

#ifdef CUSTOM_SANDBOX
int32_t DeviceInfoKits::SetEnvConfig(const std::string& key, const std::string& value, int32_t userId)
{
    std::unique_lock<std::mutex> lock(lock_);
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "failed get deviceinfo manager");
    int ret = deviceService->SetEnvConfig(key, value, userId);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "failed get deviceinfo manager again");
        ret = newDeviceService->SetEnvConfig(key, value, userId);
    }
    DINFO_LOGI("SetEnvConfig key=%s userId=%d ret = %d", key.c_str(), userId, ret);
    return ret;
}

int32_t DeviceInfoKits::GetEnvConfig(const std::string& key, std::string& value, int32_t userId)
{
    std::unique_lock<std::mutex> lock(lock_);
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "failed get deviceinfo manager");
    int ret = deviceService->GetEnvConfig(key, value, userId);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "failed get deviceinfo manager again");
        ret = newDeviceService->GetEnvConfig(key, value, userId);
    }
    DINFO_LOGI("GetEnvConfig key=%s userId=%d ret = %d", key.c_str(), userId, ret);
    return ret;
}

int32_t DeviceInfoKits::RemoveEnvConfig(const std::string& key, int32_t userId)
{
    std::unique_lock<std::mutex> lock(lock_);
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "failed get deviceinfo manager");
    int ret = deviceService->RemoveEnvConfig(key, userId);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "failed get deviceinfo manager again");
        ret = newDeviceService->RemoveEnvConfig(key, userId);
    }
    DINFO_LOGI("RemoveEnvConfig key=%s userId=%d ret = %d", key.c_str(), userId, ret);
    return ret;
}
#endif // CUSTOM_SANDBOX

int32_t DeviceInfoKits::CallRemoteBoardInfo(const char* name,
    int32_t (IDeviceInfo::*method)(std::string&),
    std::string& result,
    std::unique_lock<std::mutex> &lock,
    std::optional<std::pair<int32_t, std::string>> &resultPair)
{
    if (resultPair.has_value()) {
        int32_t ret = resultPair->first;
        result = resultPair->second;
        DINFO_LOGV("%s from resultPair ret = %d", name, ret);
        return ret;
    }
    auto deviceService = GetService(lock);
    DINFO_CHECK(deviceService != nullptr, return -1, "Failed to get deviceinfo manager");
    int ret = (deviceService->*method)(result);
    if (ret == NOT_FOUND_SERVICE_ERROR_NUMBER) {
        auto newDeviceService = RetryGetService(lock);
        DINFO_CHECK(newDeviceService != nullptr, return -1, "Failed to get deviceinfo manager again");
        ret = (newDeviceService->*method)(result);
    }
    DINFO_LOGI("%s from remote ret = %d", name, ret);
    if (ret == 0 || ret == SYSPARAM_PERMISSION_DENIED) {
        resultPair = std::make_optional(std::make_pair(ret, result));
    }
    return ret;
}

int32_t DeviceInfoKits::GetBoardSerial(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetBoardSerial", &IDeviceInfo::GetBoardSerial, result, lock, boardSerialCache_);
}

int32_t DeviceInfoKits::GetCpuId(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetCpuId", &IDeviceInfo::GetCpuId, result, lock, cpuIdCache_);
}

int32_t DeviceInfoKits::GetCpuArchitecture(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetCpuArchitecture", &IDeviceInfo::GetCpuArchitecture, result, lock, cpuArchCache_);
}

int32_t DeviceInfoKits::GetCpuVendor(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetCpuVendor", &IDeviceInfo::GetCpuVendor, result, lock, cpuVendorCache_);
}

int32_t DeviceInfoKits::GetBoardVendor(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetBoardVendor", &IDeviceInfo::GetBoardVendor, result, lock, boardVendorCache_);
}

int32_t DeviceInfoKits::GetBoardProductName(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetBoardProductName", &IDeviceInfo::GetBoardProductName, result, lock,
        boardProductNameCache_);
}

int32_t DeviceInfoKits::GetBiosVendor(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetBiosVendor", &IDeviceInfo::GetBiosVendor, result, lock, biosVendorCache_);
}

int32_t DeviceInfoKits::GetBiosVersion(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetBiosVersion", &IDeviceInfo::GetBiosVersion, result, lock, biosVersionCache_);
}

int32_t DeviceInfoKits::GetBiosReleaseDate(std::string& result)
{
    std::unique_lock<std::mutex> lock(lock_);
    return CallRemoteBoardInfo("GetBiosReleaseDate", &IDeviceInfo::GetBiosReleaseDate, result, lock,
        biosReleaseDateCache_);
}

void DeviceInfoKits::DeathRecipient::OnRemoteDied(const wptr<IRemoteObject> &remote)
{
    DelayedRefSingleton<DeviceInfoKits>::GetInstance().ResetService(remote);
}

void DeviceInfoKits::ClearAllCache()
{
    udidCache_.reset();
    serialCache_.reset();
    diskSnCache_.reset();
    boardSerialCache_.reset();
    cpuIdCache_.reset();
    cpuArchCache_.reset();
    cpuVendorCache_.reset();
    boardVendorCache_.reset();
    boardProductNameCache_.reset();
    biosVendorCache_.reset();
    biosVersionCache_.reset();
    biosReleaseDateCache_.reset();
}

void DeviceInfoKits::ResetService(const wptr<IRemoteObject> &remote)
{
    DINFO_LOGI("Remote is dead, reset service instance");
    std::lock_guard<std::mutex> lock(lock_);
    if (deviceInfoService_ != nullptr) {
        sptr<IRemoteObject> object = deviceInfoService_->AsObject();
        if ((object != nullptr) && (remote == object)) {
            object->RemoveDeathRecipient(deathRecipient_);
            deviceInfoService_ = nullptr;
            ClearAllCache();
        }
    }
}
} // namespace device_info
} // namespace OHOS
