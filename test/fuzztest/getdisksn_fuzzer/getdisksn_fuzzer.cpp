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
#include "securec.h"
#include "sysparam_errno.h"

namespace OHOS {
static constexpr int DISK_SN_LEN_VALUE = 65;
static constexpr const char *DISK_SN_FILEPATH_PARAM = "const.disk.sn.filepath";
static constexpr const char *TMP_DIR = "/data/local/tmp";
static constexpr uint8_t SCENARIO_COUNT = 7;
static constexpr int FILE_PATH_BUF_SIZE = 256;
static constexpr int LONG_VALUE_BUF_SIZE = 80;
static constexpr int SMALL_SIZE_TEST = 2;
static constexpr size_t SELECTOR_BYTE_SIZE = 1;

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

static void GdsCaseLongParam(char *diskSN)
{
    char longValue[LONG_VALUE_BUF_SIZE];
    if (memset_s(longValue, sizeof(longValue), 'A', sizeof(longValue) - 1) != EOK) {
        return;
    }
    longValue[sizeof(longValue) - 1] = '\0';
    (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, longValue);
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
}

static void GdsCaseNonExistPath(char *diskSN, char *filePath)
{
    (void)snprintf_s(filePath, FILE_PATH_BUF_SIZE, FILE_PATH_BUF_SIZE - 1, "%s/fuzz_disksn_nonexist", TMP_DIR);
    remove(filePath);
    (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath);
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
}

static void GdsCaseEmptyFile(char *diskSN, char *filePath)
{
    (void)snprintf_s(filePath, FILE_PATH_BUF_SIZE, FILE_PATH_BUF_SIZE - 1, "%s/fuzz_disksn_empty", TMP_DIR);
    WriteTmpFile(filePath, nullptr, 0);
    (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath);
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
    remove(filePath);
}

static void GdsCaseOkFile(char *diskSN, char *filePath, const uint8_t *rest, size_t restLen)
{
    (void)snprintf_s(filePath, FILE_PATH_BUF_SIZE, FILE_PATH_BUF_SIZE - 1, "%s/fuzz_disksn_ok", TMP_DIR);
    WriteTmpFile(filePath, rest, restLen);
    (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath);
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
    remove(filePath);
}

bool FuzzGetDiskSN(const uint8_t* data, size_t size)
{
    if (data == nullptr || size == 0) {
        return false;
    }
    uint8_t mode = data[0] % SCENARIO_COUNT;
    const uint8_t *rest = data + SELECTOR_BYTE_SIZE;
    size_t restLen = size - SELECTOR_BYTE_SIZE;

    char diskSN[DISK_SN_LEN_VALUE] = {0};
    char filePath[FILE_PATH_BUF_SIZE] = {0};

    switch (mode) {
        case 0:
            (void)GetDiskSN_(nullptr, DISK_SN_LEN_VALUE);
            break;
        case 1:
            (void)GetDiskSN_(diskSN, SMALL_SIZE_TEST);
            break;
        case 2:
            GdsCaseLongParam(diskSN);
            break;
        case 3:
            GdsCaseNonExistPath(diskSN, filePath);
            break;
        case 4:
            (void)SystemSetParameter(DISK_SN_FILEPATH_PARAM, TMP_DIR);
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            break;
        case 5:
            GdsCaseEmptyFile(diskSN, filePath);
            break;
        case 6:
            GdsCaseOkFile(diskSN, filePath, rest, restLen);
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
    OHOS::FuzzGetDiskSN(data, size);
    return 0;
}
