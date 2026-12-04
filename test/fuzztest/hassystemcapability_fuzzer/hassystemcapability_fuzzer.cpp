/*
 * Copyright (c) 2022 Huawei Device Co., Ltd.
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

#include "hassystemcapability_fuzzer.h"
#include <string>
#include "systemcapability.h"

namespace OHOS {
    constexpr size_t MAX_INPUT_LEN = 200;

    bool FuzzHasSystemCapability(const uint8_t* data, size_t size)
    {
        if (size > MAX_INPUT_LEN) {
            return false;
        }
        std::string raw(reinterpret_cast<const char*>(data), size);
        std::string cap(raw.c_str());

        // NULL input branch.
        (void)HasSystemCapability(nullptr);
        // No prefix
        (void)HasSystemCapability(cap.c_str());
        // With prefix
        std::string prefixed = "SystemCapability" + cap;
        (void)HasSystemCapability(prefixed.c_str());
        return true;
    }
}

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzHasSystemCapability(data, size);
    return 0;
}
