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

#include "getdisksn_fuzzer.h"
#include <cstring>
#include "init_param.h"
#include "param_comm.h"
#include "securec.h"
#include "sysparam_errno.h"

namespace OHOS {
static constexpr int DISK_SN_LEN_VALUE = 65;
static constexpr int SMALL_SIZE_TEST = 2;
static constexpr size_t SELECTOR_BYTE_SIZE = 1;
static constexpr uint8_t SCENARIO_COUNT = 3;

enum GdsScn : uint8_t {
    GDS_SCN_NULL_PTR = 0,
    GDS_SCN_SMALL_SIZE = 1,
    GDS_SCN_PARAM_NOT_SET = 2,
};

bool FuzzGetDiskSN(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0) {
        return false;
    }
    uint8_t mode = data[0] % SCENARIO_COUNT;
    char diskSN[DISK_SN_LEN_VALUE] = {0};

    switch (mode) {
        case GDS_SCN_NULL_PTR:
            (void)GetDiskSN_(nullptr, DISK_SN_LEN_VALUE);
            break;
        case GDS_SCN_SMALL_SIZE:
            (void)GetDiskSN_(diskSN, SMALL_SIZE_TEST);
            break;
        case GDS_SCN_PARAM_NOT_SET:
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            break;
        default:
            break;
    }
    return true;
}
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    OHOS::FuzzGetDiskSN(data, size);
    return 0;
}
