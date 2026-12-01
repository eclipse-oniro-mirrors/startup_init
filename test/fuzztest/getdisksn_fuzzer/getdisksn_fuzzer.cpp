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

enum GdsScn : uint8_t {
    GDS_SCN_NULL_PTR = 0,
    GDS_SCN_SMALL_SIZE = 1,
    GDS_SCN_LONG_PARAM = 2,
    GDS_SCN_NONEXIST_PATH = 3,
    GDS_SCN_DIRECTORY = 4,
    GDS_SCN_EMPTY_FILE = 5,
    GDS_SCN_OK_FILE = 6,
};

static void WriteTmpFile(const char *path, const uint8_t *content, size_t len)
{
    FILE *f = fopen(path, "w");
    if (f == nullptr) {
        return;
    }
    if (len > 0 && content != nullptr) {
        if (fwrite(content, 1, len, f) != len) {
            if (fclose(f) != 0) {
                return;
            }
            return;
        }
    }
    if (fclose(f) != 0) {
        return;
    }
}

static void GdsCaseLongParam(char *diskSN)
{
    char longValue[LONG_VALUE_BUF_SIZE];
    if (memset_s(longValue, sizeof(longValue), 'A', sizeof(longValue) - 1) != EOK) {
        return;
    }
    longValue[sizeof(longValue) - 1] = '\0';
    if (SystemSetParameter(DISK_SN_FILEPATH_PARAM, longValue) != 0) {
        return;
    }
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
}

static void GdsCaseNonExistPath(char *diskSN, char *filePath)
{
    if (snprintf_s(filePath, FILE_PATH_BUF_SIZE, FILE_PATH_BUF_SIZE - 1,
        "%s/fuzz_disksn_nonexist", TMP_DIR) < 0) {
        return;
    }
    if (remove(filePath) != 0 && errno != ENOENT) {
        return;
    }
    if (SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath) != 0) {
        return;
    }
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
}

static void GdsCaseEmptyFile(char *diskSN, char *filePath)
{
    if (snprintf_s(filePath, FILE_PATH_BUF_SIZE, FILE_PATH_BUF_SIZE - 1,
        "%s/fuzz_disksn_empty", TMP_DIR) < 0) {
        return;
    }
    WriteTmpFile(filePath, nullptr, 0);
    if (SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath) != 0) {
        return;
    }
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
    if (remove(filePath) != 0) {
        return;
    }
}

static void GdsCaseOkFile(char *diskSN, char *filePath, const uint8_t *rest, size_t restLen)
{
    if (snprintf_s(filePath, FILE_PATH_BUF_SIZE, FILE_PATH_BUF_SIZE - 1,
        "%s/fuzz_disksn_ok", TMP_DIR) < 0) {
        return;
    }
    WriteTmpFile(filePath, rest, restLen);
    if (SystemSetParameter(DISK_SN_FILEPATH_PARAM, filePath) != 0) {
        return;
    }
    (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
    if (remove(filePath) != 0) {
        return;
    }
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
        case GDS_SCN_NULL_PTR:
            (void)GetDiskSN_(nullptr, DISK_SN_LEN_VALUE);
            break;
        case GDS_SCN_SMALL_SIZE:
            (void)GetDiskSN_(diskSN, SMALL_SIZE_TEST);
            break;
        case GDS_SCN_LONG_PARAM:
            GdsCaseLongParam(diskSN);
            break;
        case GDS_SCN_NONEXIST_PATH:
            GdsCaseNonExistPath(diskSN, filePath);
            break;
        case GDS_SCN_DIRECTORY:
            if (SystemSetParameter(DISK_SN_FILEPATH_PARAM, TMP_DIR) != 0) {
                return false;
            }
            (void)GetDiskSN_(diskSN, DISK_SN_LEN_VALUE);
            break;
        case GDS_SCN_EMPTY_FILE:
            GdsCaseEmptyFile(diskSN, filePath);
            break;
        case GDS_SCN_OK_FILE:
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
