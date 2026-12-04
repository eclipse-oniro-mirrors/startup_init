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

#include "checkapiversiongreaterorequal_fuzzer.h"
#include "securec.h"
#include "systemcapability.h"

namespace OHOS {
    constexpr int API_VERSION_LIMIT = 1000;
    constexpr int API_VERSION_BOUNDARY = 999;
    enum VersionIndex { VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH, VERSION_COUNT };
    constexpr size_t VERSION_BYTES = sizeof(int) * VERSION_COUNT;

    bool FuzzCheckApiVersionGreaterOrEqual(const uint8_t* data, size_t size)
    {
        if (size < VERSION_BYTES) {
            return false;
        }

        int versions[VERSION_COUNT] = {0};
        for (size_t i = 0; i < VERSION_COUNT; ++i) {
            if (memcpy_s(&versions[i], sizeof(int), data + i * sizeof(int), sizeof(int)) != 0) {
                return false;
            }
        }

        // Raw values cover the out-of-range branches.
        bool result = CheckApiVersionGreaterOrEqual(versions[VERSION_MAJOR], versions[VERSION_MINOR],
            versions[VERSION_PATCH]);

        // Masked values cover the valid version range and comparison branches.
        int majorVersion = (versions[VERSION_MAJOR] & 0x7fffffff) % API_VERSION_LIMIT + 1;
        int minorVersion = (versions[VERSION_MINOR] & 0x7fffffff) % API_VERSION_LIMIT;
        int patchVersion = (versions[VERSION_PATCH] & 0x7fffffff) % API_VERSION_LIMIT;
        result = CheckApiVersionGreaterOrEqual(majorVersion, minorVersion, patchVersion) || result;

        // Boundary values cover the range checks.
        result = CheckApiVersionGreaterOrEqual(0, 0, 0) || result;
        result = CheckApiVersionGreaterOrEqual(1, 0, 0) || result;
        result = CheckApiVersionGreaterOrEqual(API_VERSION_BOUNDARY, API_VERSION_BOUNDARY,
            API_VERSION_BOUNDARY) || result;
        result = CheckApiVersionGreaterOrEqual(API_VERSION_LIMIT, 0, 0) || result;
        return result;
    }
}

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzCheckApiVersionGreaterOrEqual(data, size);
    return 0;
}
