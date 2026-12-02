/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
#define FUZZ_GID_MAX 16
#include "getservicegroupidbypid_fuzzer.h"
#include "init_utils.h"

namespace OHOS {
    bool FuzzGetServiceGroupIdByPid(const uint8_t* data, size_t size)
    {
        if (size < sizeof(pid_t)) {
            return false;
        }
        pid_t pid = *(pid_t*)data;
        gid_t gids[FUZZ_GID_MAX] = {0};
        GetServiceGroupIdByPid(pid, gids, FUZZ_GID_MAX);
        return true;
    }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    OHOS::FuzzGetServiceGroupIdByPid(data, size);
    return 0;
}
