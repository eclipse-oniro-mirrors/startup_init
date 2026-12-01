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

#include "getcontrolfile_fuzzer.h"
#include <string>
#include <climits>
#include <cstdlib>
#include <fcntl.h>
#include <unistd.h>
#include "init_file.h"

namespace OHOS {
    static void CallGetControlFile(const std::string &pathName)
    {
        (void)GetControlFile(pathName.c_str());
    }

    bool FuzzGetControlFile(const uint8_t* data, size_t size)
    {
        if (size > PATH_MAX) {
            return false;
        }
        std::string raw(reinterpret_cast<const char*>(data), size);
        std::string pathName(raw.c_str());

        // Environment is not set: exercises the getenv failure branch.
        CallGetControlFile(pathName);

        // Build the same environment key as GetControlFile does.
        std::string key = OHOS_FILE_ENV_PREFIX + pathName;
        for (char &ch : key) {
            if (ch == '/') {
                ch = '_';
            }
        }

        int fd = open("/dev/null", O_RDONLY);
        if (fd < 0) {
            return false;
        }
        std::string fdValue = std::to_string(fd);
        if (setenv(key.c_str(), fdValue.c_str(), 1) == 0) {
            CallGetControlFile(pathName);
            (void)setenv(key.c_str(), "invalid", 1);
            CallGetControlFile(pathName);
            unsetenv(key.c_str());
        }
        close(fd);
        return true;
    }
}

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzGetControlFile(data, size);
    return 0;
}