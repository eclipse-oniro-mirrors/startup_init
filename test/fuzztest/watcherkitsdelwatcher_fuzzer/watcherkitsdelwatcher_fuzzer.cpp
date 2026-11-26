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

#include "watcherkitsdelwatcher_fuzzer.h"

#include <cctype>
#include <string>

#include "fuzz_utils.h"
#include "init_param.h"
#include "parameter.h"

namespace {
constexpr size_t MAX_KEY_LEN = 80;

std::string MakeValidKey(const uint8_t *data, size_t size)
{
    std::string key = "test.watcher.fuzz";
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
    return key;
}

void HandleParamChange1(const char *key, const char *value, void *context)
{
    (void)key;
    (void)value;
    (void)context;
}

void HandleParamChange2(const char *key, const char *value, void *context)
{
    (void)key;
    (void)value;
    (void)context;
}
} // namespace

namespace OHOS {
bool FuzzWatcherKitsDelWatcher(const uint8_t *data, size_t size)
{
    std::string key = MakeValidKey(data, size);
    CloseStdout();
    // first watcher: create listener for key
    SystemWatchParameter(key.c_str(), HandleParamChange1, nullptr);
    // duplicate callback: hits callback-exist branch and returns early
    SystemWatchParameter(key.c_str(), HandleParamChange1, nullptr);
    // second watcher with different callback/context: trigger refresh branch
    SystemWatchParameter(key.c_str(), HandleParamChange2, reinterpret_cast<void *>(1));
    // delete first watcher
    RemoveParameterWatcher(key.c_str(), HandleParamChange1, nullptr);
    // delete second watcher, listener removed when all watchers are gone
    RemoveParameterWatcher(key.c_str(), HandleParamChange2, reinterpret_cast<void *>(1));
    // callback == nullptr: clear all listeners and delete watcher
    SystemWatchParameter(key.c_str(), nullptr, nullptr);
    return true;
}
} // namespace OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzWatcherKitsDelWatcher(data, size);
    return 0;
}
