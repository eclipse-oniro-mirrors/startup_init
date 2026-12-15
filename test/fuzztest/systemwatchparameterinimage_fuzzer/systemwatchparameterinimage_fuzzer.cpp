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

#include "systemwatchparameterinimage_fuzzer.h"

#include <cctype>
#include <string>

#include "fuzz_utils.h"
#include "init_param.h"

namespace {
constexpr size_t MAX_KEY_LEN = 80;
constexpr uint8_t SUFFIX_MODE_COUNT = 3;

std::string MakeValidKey(const uint8_t *data, size_t size)
{
    std::string key = "test.watcher.fuzz";
    if (data == nullptr) {
        return key;
    }
    for (size_t i = 0; i < size && key.size() < MAX_KEY_LEN; i++) {
        char c = static_cast<char>(data[i]);
        if (isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '@' || c == ':') {
            key.push_back(c);
        } else if (c == '.' && key.back() != '.') {
            key.push_back(c);
        }
    }
    while (!key.empty() && key.back() == '.') {
        key.pop_back();
    }
    if (size > 0) {
        switch (data[0] % SUFFIX_MODE_COUNT) {
            case 0:
                key.push_back('*');
                break;
            case 1:
                key.append(".*");
                break;
            default:
                break;
        }
    }
    return key;
}

void HandleParamChange(const char *key, const char *value, void *context)
{
    (void)key;
    (void)value;
    (void)context;
}
} // namespace

namespace OHOS {
bool FuzzSystemWatchParameterInImage(const uint8_t *data, size_t size)
{
    std::string key = MakeValidKey(data, size);
    CloseStdout();
    // callback != nullptr: add watcher in image
    int ret = SystemWatchParameterInImage(key.c_str(), HandleParamChange, nullptr);
    // callback == nullptr: delete watcher
    SystemWatchParameterInImage(key.c_str(), nullptr, nullptr);
    return ret == 0;
}
} // namespace OHOS

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzSystemWatchParameterInImage(data, size);
    return 0;
}
