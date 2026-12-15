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

#include "watchermanagerlifecycle_fuzzer.h"

// include the standard headers used by watcher_manager.h before redefining
// private/protected, otherwise the access-specifier macros can break STL headers
#include <atomic>
#include <cctype>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

// include everything watcher_manager.h pulls in before redefining private/protected,
// so the access-specifier macros only affect watcher_manager.h itself
#include "iremote_stub.h"
#include "iwatcher.h"
#include "list.h"
#include "message_parcel.h"
#include "param_utils.h"
#include "parcel.h"
#include "param_message.h"
#include "system_ability.h"
#include "watcher_manager_stub.h"

#include "watcher.h"
#include "watcher_proxy.h"
#define private public
#define protected public
#include "watcher_manager.h"
#undef private
#undef protected

using namespace OHOS::init_param;

namespace {
constexpr size_t MAX_KEY_LEN = 80;

std::string MakeValidKey(const uint8_t *data, size_t size, const char *prefix, char suffix = '\0')
{
    std::string key = prefix;
    if (data != nullptr) {
        for (size_t i = 0; i < size && key.size() < MAX_KEY_LEN; i++) {
            char c = static_cast<char>(data[i]);
            if (isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '@' || c == ':') {
                key.push_back(c);
            } else if (c == '.' && key.back() != '.') {
                key.push_back(c);
            }
        }
    }
    while (!key.empty() && key.back() == '.') {
        key.pop_back();
    }
    if (suffix != '\0') {
        key.push_back(suffix);
    }
    return key;
}

class FuzzLifecycleWatcher final : public OHOS::init_param::Watcher {
public:
    FuzzLifecycleWatcher() {}
    ~FuzzLifecycleWatcher() = default;
    int32_t OnParameterChange(const std::string &prefix, const std::string &name,
        const std::string &value) override
    {
        (void)prefix;
        (void)name;
        (void)value;
        return 0;
    }
};
} // namespace

namespace OHOS {
bool FuzzWatcherManagerLifecycle(const uint8_t *data, size_t size)
{
    // keys derived from fuzz data: key1 ends with '*' to hit SendMessage strip branch
    std::string key1 = MakeValidKey(data, size, "test.watcher.fuzz.", '*');
    std::string key2 = MakeValidKey(data, size, "test.watcher.del.");
    std::string key3 = MakeValidKey(data, size, "test.watcher.died.");
    std::string key4 = MakeValidKey(data, size, "test.watcher.keep.");

    std::unique_ptr<WatcherManager> manager = std::make_unique<WatcherManager>(0, true);
    // pre-init lists: destructor Clear() dereferences them without null check
    manager->remoteWatchers_ = new ParamWatcherList();
    manager->watcherGroups_ = new ParamWatcherList();
    // inject death recipient directly instead of OnStart(): OnStart() publishes the
    // system ability id, which would conflict with the real param watcher service
    manager->deathRecipient_ = new WatcherManager::DeathRecipient(manager.get());

    // first agent: add/refresh/delete-watcher paths
    sptr<Watcher> watcher1 = new FuzzLifecycleWatcher();
    uint32_t watcherId1 = 0;
    int ret = manager->AddRemoteWatcher(0, watcherId1, watcher1);
    if (ret == 0) {
        manager->AddWatcher(key1, watcherId1);
        // register again on same prefix: hits existing group branch
        manager->AddWatcher(key1, watcherId1);
        manager->AddWatcherInImage(key1, watcherId1);
        manager->RefreshWatcher(key1, watcherId1);
    }

    // second agent from same pid: hits CleanupOldWatcher, then full delete path
    sptr<Watcher> watcher2 = new FuzzLifecycleWatcher();
    uint32_t watcherId2 = 0;
    ret = manager->AddRemoteWatcher(0, watcherId2, watcher2);
    if (ret == 0) {
        manager->AddWatcher(key2, watcherId2);
        manager->DelWatcher(key2, watcherId2);
        manager->DelRemoteWatcher(watcherId2);
    }

    // third agent: simulate agent death to cover OnRemoteDied(RemoteWatcherPtr) cleanup
    sptr<Watcher> watcher3 = new FuzzLifecycleWatcher();
    uint32_t watcherId3 = 0;
    ret = manager->AddRemoteWatcher(0, watcherId3, watcher3);
    if (ret == 0) {
        manager->AddWatcher(key3, watcherId3);
        RemoteWatcherPtr remote3 = manager->GetRemoteWatcher(watcherId3);
        if (remote3 != nullptr) {
            // lock as OnRemoteDied(RemoteWatcherPtr) itself does not lock; RunLoop may run concurrently
            std::lock_guard<std::mutex> lock(manager->watcherMutex_);
            manager->OnRemoteDied(remote3);
        }
    }

    // fourth agent kept alive: destructor Clear()/group teardown covered on exit
    sptr<Watcher> watcher4 = new FuzzLifecycleWatcher();
    uint32_t watcherId4 = 0;
    ret = manager->AddRemoteWatcher(0, watcherId4, watcher4);
    if (ret == 0) {
        manager->AddWatcher(key4, watcherId4);
    }

    // stop recv thread only: OnStop() would Clear() lists and crash in destructor
    manager->StopLoop();
    return ret == 0;
}
} // namespace OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzWatcherManagerLifecycle(data, size);
    return 0;
}
