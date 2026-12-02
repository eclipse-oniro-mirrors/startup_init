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
#include "fsadjustpartitionnamebyslot_fuzzer.h"
#include "securec.h"
#include "fs_manager/fs_manager.h"

namespace OHOS {
    bool FuzzFsAdjustPartitionNameBySlot(const uint8_t* data, size_t size)
    {
        if (size < sizeof(FstabItem)) {
            return false;
        }
        FstabItem item = {};
        char devPath[256] = {0};
        size_t copyLen = size > sizeof(devPath) - 1 ? sizeof(devPath) - 1 : size;
        if (memcpy_s(devPath, sizeof(devPath), data, copyLen) != EOK) {
            return false;
        }
        item.deviceName = static_cast<char*>(malloc(copyLen + 1));
        if (item.deviceName != nullptr) {
            if (memcpy_s(item.deviceName, copyLen + 1, devPath, copyLen) != EOK) {
                free(item.deviceName);
                return false;
            }
            item.deviceName[copyLen] = '\0';
        }
        item.mountPoint = const_cast<char*>("/data");
        item.fsType = const_cast<char*>("ext4");
        FsAdjustPartitionNameBySlot(&item);
        free(item.deviceName);
        return true;
    }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    OHOS::FuzzFsAdjustPartitionNameBySlot(data, size);
    return 0;
}
