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
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include "init_param.h"
#include "param_comm.h"
#include "sysparam_errno.h"

namespace OHOS {
static constexpr int DISK_SN_LEN_VALUE = 65;
static constexpr const char *DISK_SN_FILEPATH_PARAM = "const.disk.sn.filepath";
static constexpr const char *TMP_DIR = "/data/local/tmp";

static void WriteTmpFile(const char *path, const uint8_t *content, size_t len)
{
    FILE *f = fopen(path, "w");
    if (f == nullptr) {
        return;
    }
    if (len > 0 && content != nullptr) {
        fwrite(content, 1, len, f);
    }
    fclose(f);
}

bool FuzzGetDiskSN(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0) {
        return false;
    }
    uint8_t mode = data[0] % 7;
    const uint8_t *rest = data + 1;
    size_t restLen = size - 1;

    char diskSN[DISK_SN_LEN_VALUE] = {0};
    char filePath[256] = {0};

    switch (mode) {
        case 0:
            (void)GetDiskSN_(nullptr, DISK_SN_LEN_VALUE);
            break;
        case 1:
            (void)GetDiskSN_(diskSN, 2);
            break;
        case 2: {
            char longValue[80];
            memset(longValue, 'A', sizeof(longValue) - 1);
            longValue[sizeof(longValue) - 1] = '\0';
            (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, longValue);
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            break;
        }
        case 3:
            (void)snprintf(filePath, sizeof(filePath), "%s/fuzz_disksn_nonexist", TMP_DIR);
            remove(filePath);
            (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath);
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            break;
        case 4:
            (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, TMP_DIR);
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            break;
        case 5:
            (void)snprintf(filePath, sizeof(filePath), "%s/fuzz_disksn_empty", TMP_DIR);
            WriteTmpFile(filePath, nullptr, 0);
            (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath);
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            remove(filePath);
            break;
        case 6:
            (void)snprintf(filePath, sizeof(filePath), "%s/fuzz_disksn_ok", TMP_DIR);
            WriteTmpFile(filePath, rest, restLen);
            (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath);
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            remove(filePath);
            break;
        default:
            break;
    }
    return true;
}
}

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzGetDiskSN(data, size);
    return 0;
}
