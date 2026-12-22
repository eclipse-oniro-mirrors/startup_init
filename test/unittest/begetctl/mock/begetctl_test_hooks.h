/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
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

#ifndef INIT_BEGETCTL_TEST_HOOKS_H
#define INIT_BEGETCTL_TEST_HOOKS_H

#include <string>
#include <cstdio>
#include <unistd.h>

// stdout capture via pipe — replaces testing::internal::CaptureStdout() which
// creates temp files under /tmp (not always available on OHOS devices).
// Definitions in mock/shell_mock.cpp to keep header inline functions short (G.FUD.06).
struct StdoutCaptureState {
    int pipeFd[2] = {-1, -1};
    int savedStdout = -1;
};

StdoutCaptureState &GetStdoutCaptureState();
void StartStdoutCapture();
std::string StopStdoutCapture();

namespace init_ut {
struct BegetctlHookCalls {
    int setParam = 0;
    int waitParam = 0;
    int timeout = 0;
    int saveParams = 0;
    int initSandbox = 0;
    int prepareSandbox = 0;
    int enterSandbox = 0;
    int cmdClient = 0;
    int pty = 0;
    int runLoop = 0;
    int closeLoop = 0;
    int exec = 0;
    std::string name;
    std::string value;
    std::string sandbox;
    std::string executable;
};
const BegetctlHookCalls &GetBegetctlHookCalls();
void ResetBegetctlCoverageHooks();
void HookCheckParam(const char *name, int ret);
void HookGetParameter(const char *name, int ret, const char *value);
void HookSaveParameters(int ret);
void HookWaitParameter(int ret);
void HookSandbox(bool initRet, int prepareRet);
void HookCmdClient();
void HookPty(int ret);
void HookLoop();
void HookExecve(int ret);
void HookSetParamFailure(const char *name, int ret);
} // namespace init_ut
#endif
