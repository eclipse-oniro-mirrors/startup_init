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
#include "domountoneitem_fuzzer.h"
#include "securec.h"
#include "fs_manager/fs_manager.h"

namespace OHOS {
    bool FuzzDoMountOneItem(const uint8_t* data, size_t size)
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
        item.deviceName = devPath;
        item.mountPoint = const_cast<char*>("/data");
        item.fsType = const_cast<char*>("f2fs");
        item.mountOptions = const_cast<char*>("rw");
        item.fsManagerFlags = 0;
        item.next = nullptr;
        MountResult result = {};
        DoMountOneItem(&item, &result);
        return true;
    }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    OHOS::FuzzDoMountOneItem(data, size);
    return 0;
}
