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
#include "getmountflags_fuzzer.h"
#include "securec.h"
#include "fs_manager/fs_manager.h"

namespace OHOS {
    bool FuzzGetMountFlags(const uint8_t* data, size_t size)
    {
        if (size == 0) {
            return false;
        }
        char mountFlag[256] = {0};
        char fsSpecificFlags[256] = {0};
        size_t copyLen = size > sizeof(mountFlag) - 1 ? sizeof(mountFlag) - 1 : size;
        if (memcpy_s(mountFlag, sizeof(mountFlag), data, copyLen) != EOK) {
            return false;
        }
        GetMountFlags(mountFlag, fsSpecificFlags, sizeof(fsSpecificFlags), "/data");
        return true;
    }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    OHOS::FuzzGetMountFlags(data, size);
    return 0;
}
