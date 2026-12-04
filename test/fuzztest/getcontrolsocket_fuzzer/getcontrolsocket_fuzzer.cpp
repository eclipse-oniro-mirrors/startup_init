/*
 * Copyright (c) 2022 Huawei Device Co., Ltd.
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

#include "getcontrolsocket_fuzzer.h"
#include <cstdlib>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#include "init_socket.h"
#include "securec.h"

namespace OHOS {
    constexpr size_t MAX_INPUT_LEN = 200;
    constexpr size_t MAX_ENV_NAME_LEN = 51;
    constexpr mode_t SOCKET_DIR_MODE = 0755;

    static void CallGetControlSocket(const std::string &name)
    {
        (void)GetControlSocket(name.c_str());
    }

    static std::string MakeSafeName(const std::string &name)
    {
        std::string safeName;
        for (char ch : name) {
            if (ch == '/' || ch == '\0' || ch == '=') {
                safeName.push_back('_');
            } else {
                safeName.push_back(ch);
            }
        }
        if (safeName.size() > MAX_ENV_NAME_LEN) {
            safeName.resize(MAX_ENV_NAME_LEN);
        }
        return safeName;
    }

    static void CallWithFd(const std::string &key, const std::string &name, int fd)
    {
        std::string fdValue = std::to_string(fd);
        if (setenv(key.c_str(), fdValue.c_str(), 1) == 0) {
            CallGetControlSocket(name);
            unsetenv(key.c_str());
        }
    }

    bool FuzzGetControlSocket(const uint8_t* data, size_t size)
    {
        if (size > MAX_INPUT_LEN) {
            return false;
        }
        std::string raw(reinterpret_cast<const char*>(data), size);
        std::string name(raw.c_str());

        // Environment is not set: exercises the getenv failure branch.
        CallGetControlSocket(name);

        std::string safeName = MakeSafeName(name);
        std::string key = OHOS_SOCKET_ENV_PREFIX + safeName;

        // Invalid environment values: a non-numeric string makes strtol return
        // 0 (a non-socket fd, so getsockopt fails), an out-of-range number fails
        // strtol with ERANGE, and a valid but invalid fd number fails fcntl.
        if (setenv(key.c_str(), "invalid", 1) == 0) {
            CallGetControlSocket(safeName);
            (void)setenv(key.c_str(), "99999999999999999999999", 1);
            CallGetControlSocket(safeName);
            (void)setenv(key.c_str(), "-1", 1);
            CallGetControlSocket(safeName);
            unsetenv(key.c_str());
        }

        // Non AF_UNIX socket: exercises the early return for a non-local socket.
        int inetFd = socket(AF_INET, SOCK_STREAM, 0);
        if (inetFd >= 0) {
            CallWithFd(key, safeName, inetFd);
            close(inetFd);
        }

        // Unbound AF_UNIX socket: exercise getsockopt/getsockname branches.
        int unixFd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (unixFd >= 0) {
            CallWithFd(key, safeName, unixFd);
            close(unixFd);
        }

        // Bound AF_UNIX socket: exercises the sockDir comparison branches.
        (void)mkdir(OHOS_SOCKET_DIR, SOCKET_DIR_MODE);
        int boundFd = socket(AF_UNIX, SOCK_STREAM, 0);
        if (boundFd >= 0) {
            struct sockaddr_un addr = {};
            addr.sun_family = AF_UNIX;
            std::string path = std::string(OHOS_SOCKET_DIR) + "/" + safeName;
            if (path.size() < sizeof(addr.sun_path) &&
                memcpy_s(addr.sun_path, sizeof(addr.sun_path), path.c_str(), path.size()) == 0) {
                (void)unlink(path.c_str());
                if (bind(boundFd, reinterpret_cast<struct sockaddr *>(&addr), sizeof(addr)) == 0) {
                    CallWithFd(key, safeName, boundFd);
                    (void)unlink(path.c_str());
                }
            }
            close(boundFd);
        }
        return true;
    }
}

/* Fuzzer entry point */
extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    /* Run your code on data */
    OHOS::FuzzGetControlSocket(data, size);
    return 0;
}
