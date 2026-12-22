/**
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

/**
 * @file begetctl_sandbox_test.cpp
 * @brief begetctl sandbox 命令单元测试
 *
 * 测试覆盖：
 * - sandbox -s -n -p -h - 沙箱多选项命令
 * - sandbox -b [bundleId] - 指定bundleId
 */

#include <getopt.h>
#include <string>
#include <map>
#include <vector>
#include <unistd.h>

#include "begetctl.h"
#include "mock/begetctl_test_hooks.h"
#include "control_fd.h"
#include "init_param.h"
#include "init/service_control_test.h"
#include "loop_event.h"
#include "param_stub.h"
#include "sandbox.h"
#include "sandbox_namespace.h"
#include "securec.h"
#include "shell.h"
#include "shell_bas.h"

using namespace std;
using namespace testing::ext;


extern "C" {
int RealSystemCheckParamExist(const char *name) asm("__real_SystemCheckParamExist");
int RealSystemReadParam(const char *name, char *value, uint32_t *len) asm("__real_SystemReadParam");
int RealSystemSaveParameters(void) asm("__real_SystemSaveParameters");
void RealInitDefaultNamespace(void) asm("__real_InitDefaultNamespace");
bool RealInitSandboxWithName(const char *name) asm("__real_InitSandboxWithName");
void RealDumpSandboxByName(const char *name) asm("__real_DumpSandboxByName");
int RealPrepareSandbox(const char *name) asm("__real_PrepareSandbox");
int RealEnterDefaultNamespace(void) asm("__real_EnterDefaultNamespace");
void RealCloseDefaultNamespace(void) asm("__real_CloseDefaultNamespace");
int RealEnterSandbox(const char *name) asm("__real_EnterSandbox");
void RealCmdClientInit(const char *socketPath, uint16_t type, const char *cmd,
    CallbackSendMsgProcess callback) asm("__real_CmdClientInit");
int RealInitPtyInterface(CmdAgent *agent, uint16_t type, const char *cmd,
    CallbackSendMsgProcess callback) asm("__real_InitPtyInterface");
LoopHandle RealLeGetDefaultLoop(void) asm("__real_LE_GetDefaultLoop");
void RealLeRunLoop(const LoopHandle handle) asm("__real_LE_RunLoop");
void RealLeCloseLoop(const LoopHandle handle) asm("__real_LE_CloseLoop");
int RealExecve(const char *path, char *const argv[], char *const envp[]) asm("__real_execve");
}

// stdout capture via pipe — replaces testing::internal::CaptureStdout() which
// creates temp files under /tmp (not always available on OHOS devices).
StdoutCaptureState &GetStdoutCaptureState()
{
    static StdoutCaptureState state;
    return state;
}

void StartStdoutCapture()
{
    StdoutCaptureState &s = GetStdoutCaptureState();
    if (pipe(s.pipeFd) == 0) {
        s.savedStdout = dup(STDOUT_FILENO);
        dup2(s.pipeFd[1], STDOUT_FILENO);
        close(s.pipeFd[1]);
    }
}

std::string StopStdoutCapture()
{
    StdoutCaptureState &s = GetStdoutCaptureState();
    fflush(stdout);
    if (s.savedStdout >= 0) {
        dup2(s.savedStdout, STDOUT_FILENO);
        close(s.savedStdout);
        s.savedStdout = -1;
    }
    std::string output;
    if (s.pipeFd[0] >= 0) {
        char buffer[4096];
        ssize_t n;
        while ((n = read(s.pipeFd[0], buffer, sizeof(buffer))) > 0) {
            output.append(buffer, static_cast<size_t>(n));
        }
        close(s.pipeFd[0]);
        s.pipeFd[0] = -1;
    }
    return output;
}

namespace init_ut {
static BegetctlHookCalls g_hookCalls;
static std::map<std::string, int> g_checkResults;

const BegetctlHookCalls &GetBegetctlHookCalls()
{
    return g_hookCalls;
}

bool g_wrapCheckParam = false;
bool g_wrapGetParam = false;
bool g_wrapSaveParams = false;
bool g_wrapSandbox = false;
bool g_wrapCmdClient = false;
bool g_wrapPty = false;
bool g_wrapLoop = false;
bool g_wrapExecve = false;
string g_checkParamName;
string g_getParamName;
string g_getParamValue;
int g_checkParamRet = 0;
int g_getParamRet = -1;
int g_saveParamsRet = 0;
bool g_sandboxInitRet = true;
int g_sandboxPrepareRet = 0;
int g_ptyRet = 0;
int g_execveRet = 0;
string g_setParamFailName;
int g_setParamFailRet = 0;
static int g_waitParamRet = 0;
static int UtWaitParamFunc(const char *name, const char *value, int32_t timeout)
{
    ++g_hookCalls.waitParam;
    g_hookCalls.name = name == nullptr ? "" : name;
    g_hookCalls.value = value == nullptr ? "" : value;
    g_hookCalls.timeout = timeout;
    return g_waitParamRet;
}
void HookWaitParameter(int ret)
{
    g_waitParamRet = ret;
    TestSetServiceControlWaitParamFunc(UtWaitParamFunc);
}

int UtSetParamFunc(const char *name, const char *value)
{
    ++g_hookCalls.setParam;
    g_hookCalls.name = name == nullptr ? "" : name;
    g_hookCalls.value = value == nullptr ? "" : value;
    if (value != nullptr && name != nullptr && g_setParamFailName == name) {
        return g_setParamFailRet;
    }
    return 0;
}

void ResetBegetctlCoverageHooks(void)
{
    g_hookCalls = {};
    g_checkResults.clear();
    g_wrapCheckParam = false;
    g_wrapGetParam = false;
    g_wrapSaveParams = false;
    g_wrapSandbox = false;
    g_wrapCmdClient = false;
    g_wrapPty = false;
    g_wrapLoop = false;
    g_wrapExecve = false;
    g_checkParamName.clear();
    g_getParamName.clear();
    g_getParamValue.clear();
    g_checkParamRet = 0;
    g_getParamRet = -1;
    g_saveParamsRet = 0;
    g_sandboxInitRet = true;
    g_sandboxPrepareRet = 0;
    g_ptyRet = 0;
    g_execveRet = 0;
    g_setParamFailName.clear();
    g_setParamFailRet = 0;
    TestSetServiceControlParamFunc(nullptr);
    TestSetServiceControlWaitParamFunc(nullptr);
}

void HookCheckParam(const char *name, int ret)
{
    g_wrapCheckParam = true;
    g_checkParamName = (name == nullptr) ? "" : name;
    g_checkResults[g_checkParamName] = ret;
    g_checkParamRet = ret;
}

void HookGetParameter(const char *name, int ret, const char *value)
{
    g_wrapGetParam = true;
    g_getParamName = (name == nullptr) ? "" : name;
    g_getParamRet = ret;
    g_getParamValue = (value == nullptr) ? "" : value;
}

void HookSaveParameters(int ret)
{
    g_wrapSaveParams = true;
    g_saveParamsRet = ret;
}

void HookSandbox(bool initRet, int prepareRet)
{
    g_wrapSandbox = true;
    g_sandboxInitRet = initRet;
    g_sandboxPrepareRet = prepareRet;
}

void HookCmdClient(void)
{
    g_wrapCmdClient = true;
}

void HookPty(int ret)
{
    g_wrapPty = true;
    g_ptyRet = ret;
}

void HookLoop(void)
{
    g_wrapLoop = true;
}

void HookExecve(int ret)
{
    g_wrapExecve = true;
    g_execveRet = ret;
}

void HookSetParamFailure(const char *name, int ret)
{
    g_setParamFailName = (name == nullptr) ? "" : name;
    g_setParamFailRet = ret;
    TestSetServiceControlParamFunc(UtSetParamFunc);
}
}

extern "C" int WrapSystemCheckParamExist(const char *name) asm("__wrap_SystemCheckParamExist");

extern "C" int WrapSystemCheckParamExist(const char *name)
{
    if (init_ut::g_wrapCheckParam && name != nullptr && init_ut::g_checkResults.count(name) != 0) {
        return init_ut::g_checkResults.at(name);
    }
    return RealSystemCheckParamExist(name);
}

extern "C" int WrapSystemReadParam(const char *name, char *value, uint32_t *len) asm("__wrap_SystemReadParam");

extern "C" int WrapSystemReadParam(const char *name, char *value, uint32_t *len)
{
    if (init_ut::g_wrapGetParam && name != nullptr && init_ut::g_getParamName == name) {
        if (init_ut::g_getParamRet != 0) {
            return init_ut::g_getParamRet;
        }
        if (value != nullptr && len != nullptr) {
            uint32_t copyLen = static_cast<uint32_t>(init_ut::g_getParamValue.size());
            if (copyLen >= *len) {
                copyLen = (*len == 0) ? 0 : *len - 1;
            }
            if (copyLen > 0) {
                (void)memcpy_s(value, *len, init_ut::g_getParamValue.c_str(), copyLen);
            }
            value[copyLen] = '\0';
            *len = copyLen;
        }
        return 0;
    }
    return RealSystemReadParam(name, value, len);
}

extern "C" int WrapSystemSaveParameters(void) asm("__wrap_SystemSaveParameters");

extern "C" int WrapSystemSaveParameters(void)
{
    if (init_ut::g_wrapSaveParams) {
        ++init_ut::g_hookCalls.saveParams;
        return init_ut::g_saveParamsRet;
    }
    return RealSystemSaveParameters();
}

extern "C" void WrapInitDefaultNamespace(void) asm("__wrap_InitDefaultNamespace");

extern "C" void WrapInitDefaultNamespace(void)
{
    if (!init_ut::g_wrapSandbox) {
        RealInitDefaultNamespace();
    }
}

extern "C" bool WrapInitSandboxWithName(const char *name) asm("__wrap_InitSandboxWithName");

extern "C" bool WrapInitSandboxWithName(const char *name)
{
    if (init_ut::g_wrapSandbox) {
        ++init_ut::g_hookCalls.initSandbox;
        init_ut::g_hookCalls.sandbox = name;
        return init_ut::g_sandboxInitRet;
    }
    return RealInitSandboxWithName(name);
}

extern "C" void WrapDumpSandboxByName(const char *name) asm("__wrap_DumpSandboxByName");

extern "C" void WrapDumpSandboxByName(const char *name)
{
    if (!init_ut::g_wrapSandbox) {
        RealDumpSandboxByName(name);
    }
}

extern "C" int WrapPrepareSandbox(const char *name) asm("__wrap_PrepareSandbox");

extern "C" int WrapPrepareSandbox(const char *name)
{
    if (init_ut::g_wrapSandbox) {
        ++init_ut::g_hookCalls.prepareSandbox;
        return init_ut::g_sandboxPrepareRet;
    }
    return RealPrepareSandbox(name);
}

extern "C" int WrapEnterDefaultNamespace(void) asm("__wrap_EnterDefaultNamespace");

extern "C" int WrapEnterDefaultNamespace(void)
{
    if (init_ut::g_wrapSandbox) {
        return 0;
    }
    return RealEnterDefaultNamespace();
}

extern "C" void WrapCloseDefaultNamespace(void) asm("__wrap_CloseDefaultNamespace");

extern "C" void WrapCloseDefaultNamespace(void)
{
    if (!init_ut::g_wrapSandbox) {
        RealCloseDefaultNamespace();
    }
}

extern "C" int WrapEnterSandbox(const char *name) asm("__wrap_EnterSandbox");

extern "C" int WrapEnterSandbox(const char *name)
{
    if (init_ut::g_wrapSandbox) {
        ++init_ut::g_hookCalls.enterSandbox;
        return 0;
    }
    return RealEnterSandbox(name);
}

extern "C" void WrapCmdClientInit(const char *socketPath, uint16_t type, const char *cmd,
    CallbackSendMsgProcess callback) asm("__wrap_CmdClientInit");

extern "C" void WrapCmdClientInit(const char *socketPath, uint16_t type, const char *cmd,
    CallbackSendMsgProcess callback)
{
    if (init_ut::g_wrapCmdClient) {
        ++init_ut::g_hookCalls.cmdClient;
        init_ut::g_hookCalls.name = cmd;
        return;
    }
    RealCmdClientInit(socketPath, type, cmd, callback);
}

extern "C" int WrapInitPtyInterface(CmdAgent *agent, uint16_t type, const char *cmd,
    CallbackSendMsgProcess callback) asm("__wrap_InitPtyInterface");

extern "C" int WrapInitPtyInterface(CmdAgent *agent, uint16_t type, const char *cmd,
    CallbackSendMsgProcess callback)
{
    if (init_ut::g_wrapPty) {
        ++init_ut::g_hookCalls.pty;
        init_ut::g_hookCalls.name = cmd;
        return init_ut::g_ptyRet;
    }
    return RealInitPtyInterface(agent, type, cmd, callback);
}

extern "C" LoopHandle WrapLeGetDefaultLoop(void) asm("__wrap_LE_GetDefaultLoop");

extern "C" LoopHandle WrapLeGetDefaultLoop(void)
{
    if (init_ut::g_wrapLoop) {
        return nullptr;
    }
    return RealLeGetDefaultLoop();
}

extern "C" void WrapLeRunLoop(const LoopHandle handle) asm("__wrap_LE_RunLoop");

extern "C" void WrapLeRunLoop(const LoopHandle handle)
{
    if (init_ut::g_wrapLoop) {
        ++init_ut::g_hookCalls.runLoop;
    }
    if (!init_ut::g_wrapLoop) {
        RealLeRunLoop(handle);
    }
}

extern "C" void WrapLeCloseLoop(const LoopHandle handle) asm("__wrap_LE_CloseLoop");

extern "C" void WrapLeCloseLoop(const LoopHandle handle)
{
    if (init_ut::g_wrapLoop) {
        ++init_ut::g_hookCalls.closeLoop;
    }
    if (!init_ut::g_wrapLoop) {
        RealLeCloseLoop(handle);
    }
}

extern "C" int WrapExecve(const char *path, char *const argv[], char *const envp[]) asm("__wrap_execve");

extern "C" int WrapExecve(const char *path, char *const argv[], char *const envp[])
{
    if (init_ut::g_wrapExecve) {
        ++init_ut::g_hookCalls.exec;
        init_ut::g_hookCalls.executable = path;
        return init_ut::g_execveRet;
    }
    return RealExecve(path, argv, envp);
}

namespace init_ut {

class BegetctlSandboxTest : public testing::Test {
protected:
    void SetUp() override
    {
        ResetBegetctlCoverageHooks();
        HookSandbox(true, 0);
        HookCmdClient();
        HookPty(0);
        HookLoop();
        HookExecve(0);
        BShellParamCmdRegister(GetShellHandle(), 0);
        optind = 0;
        opterr = 0;
    }

    void TearDown() override
    {
        ResetBegetctlCoverageHooks();
        optind = 0;
    }
};

HWTEST_F(BegetctlSandboxTest, Sandbox_WithMultipleOptions_ExecutesSuccessfully, TestSize.Level1)
{
    char arg0[] = "sandbox";
    char arg1[] = "-s";
    char arg2[] = "test";
    char arg3[] = "-n";
    char arg4[] = "test2";
    char arg5[] = "-p";
    char arg6[] = "test3";
    char arg7[] = "-h";
    char arg8[] = "?";
    char* args[] = {arg0, arg1, arg2, arg3, arg4, arg5, arg6, arg7, arg8, nullptr};
    int ret = BShellEnvDirectExecute(GetShellHandle(), 9, args);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_WithBundleId_ExecutesSuccessfully, TestSize.Level1)
{
    HookPty(-1);
    char arg0[] = "sandbox";
    char arg1[] = "-b";
    char arg2[] = "1008";
    char* args[] = {arg0, arg1, arg2, nullptr};
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_InvalidOption_HandlesGracefully, TestSize.Level1)
{
    char arg0[] = "sandbox";
    char arg1[] = "--invalid";
    char* args[] = {arg0, arg1, nullptr};
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_LongOptions_UsesServiceName, TestSize.Level1)
{
    HookCmdClient();
    char arg0[] = "sandbox";
    char arg1[] = "--service_name=test_svc";
    char* args[] = {arg0, arg1, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().cmdClient, 1);
    EXPECT_EQ(GetBegetctlHookCalls().name, "test_svc");
}

HWTEST_F(BegetctlSandboxTest, Sandbox_NamespaceOnly_InitFails_HandlesFailure, TestSize.Level1)
{
    HookSandbox(false, 0);
    HookExecve(-1);
    char arg0[] = "sandbox";
    char arg1[] = "-n";
    char arg2[] = "system";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().initSandbox, 1);
    EXPECT_EQ(GetBegetctlHookCalls().prepareSandbox, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_NamespaceOnly_PrepareFails_HandlesFailure, TestSize.Level1)
{
    HookSandbox(true, -1);
    HookExecve(0);
    char arg0[] = "sandbox";
    char arg1[] = "-n";
    char arg2[] = "system";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().prepareSandbox, 1);
    EXPECT_EQ(GetBegetctlHookCalls().enterSandbox, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_NamespaceOnly_ExecveSucceeds, TestSize.Level1)
{
    HookSandbox(true, 0);
    HookExecve(0);
    char arg0[] = "sandbox";
    char arg1[] = "-n";
    char arg2[] = "system";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().enterSandbox, 1);
    EXPECT_EQ(GetBegetctlHookCalls().executable, "/system/bin/sh");
}

HWTEST_F(BegetctlSandboxTest, Sandbox_NamespaceAndProcess_EntersProcess, TestSize.Level1)
{
    HookSandbox(true, 0);
    HookExecve(0);
    char arg0[] = "sandbox";
    char arg1[] = "-n";
    char arg2[] = "system";
    char arg3[] = "-p";
    char arg4[] = "sh";
    char* args[] = {arg0, arg1, arg2, arg3, arg4, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().enterSandbox, 1);
    EXPECT_EQ(GetBegetctlHookCalls().executable, "sh");
}

HWTEST_F(BegetctlSandboxTest, Sandbox_ProcessOnly_UsesSystemSandbox, TestSize.Level1)
{
    HookSandbox(true, 0);
    HookExecve(0);
    char arg0[] = "sandbox";
    char arg1[] = "-p";
    char arg2[] = "sh";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().sandbox, "system");
    EXPECT_EQ(GetBegetctlHookCalls().executable, "sh");
}

HWTEST_F(BegetctlSandboxTest, Sandbox_ProcessNameTooManyTokens_HandlesFailure, TestSize.Level1)
{
    HookSandbox(true, 0);
    HookExecve(0);
    char arg0[] = "sandbox";
    char arg1[] = "-n";
    char arg2[] = "system";
    char arg3[] = "-p";
    char arg4[] = "a b c d e f g h i";
    char* args[] = {arg0, arg1, arg2, arg3, arg4, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().exec, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_ServiceOnly_UsesCmdClient, TestSize.Level1)
{
    HookCmdClient();
    char arg0[] = "sandbox";
    char arg1[] = "-s";
    char arg2[] = "test_svc";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().cmdClient, 1);
    EXPECT_EQ(GetBegetctlHookCalls().name, "test_svc");
}

HWTEST_F(BegetctlSandboxTest, Sandbox_PidOnly_PtyInitFails_HandlesFailure, TestSize.Level1)
{
    HookPty(-1);
    char arg0[] = "sandbox";
    char arg1[] = "-b";
    char arg2[] = "1008";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().pty, 1);
    EXPECT_EQ(GetBegetctlHookCalls().runLoop, 0);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_PidOnly_PtyInitSucceeds_RunsLoop, TestSize.Level1)
{
    HookPty(0);
    HookLoop();
    char arg0[] = "sandbox";
    char arg1[] = "-b";
    char arg2[] = "1008";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().pty, 1);
    EXPECT_EQ(GetBegetctlHookCalls().runLoop, 1);
    EXPECT_EQ(GetBegetctlHookCalls().closeLoop, 1);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_NoOptions_ShowsUsage, TestSize.Level1)
{
    char arg0[] = "sandbox";
    char* args[] = {arg0, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 1, args), 0);
}

HWTEST_F(BegetctlSandboxTest, BootEvent_EnableAndDisable_WhenSetFails, TestSize.Level1)
{
    HookSetParamFailure("persist.init.bootevent.enable", -1);
    char arg0[] = "bootevent";
    char arg1[] = "enable";
    char arg2[] = "disable";
    char* enableArgs[] = {arg0, arg1, nullptr};
    char* disableArgs[] = {arg0, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, enableArgs), 0);
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, disableArgs), 0);
    EXPECT_EQ(GetBegetctlHookCalls().setParam, 2);
    EXPECT_EQ(GetBegetctlHookCalls().name, "persist.init.bootevent.enable");
}

HWTEST_F(BegetctlSandboxTest, DumpAppspawn_WithNullCommand_ReturnsEarly, TestSize.Level1)
{
    char arg0[] = "dump_appspawn";
    char* lookup[] = {arg0, nullptr};
    char* emptyArgs[] = {nullptr};
    BShellCommand *cmd = BShellEnvGetCmd(GetShellHandle(), 1, lookup);
    ASSERT_NE(cmd, nullptr);
    EXPECT_EQ(cmd->executer(GetShellHandle(), 1, emptyArgs), 0);
}

HWTEST_F(BegetctlSandboxTest, DumpAppspawn_PtyInitFails_HandlesFailure, TestSize.Level1)
{
    HookPty(-1);
    char arg0[] = "dump_appspawn";
    char* args[] = {arg0, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 1, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().pty, 1);
}

HWTEST_F(BegetctlSandboxTest, DumpAppspawn_PtyInitSucceeds_RunsLoop, TestSize.Level1)
{
    HookPty(0);
    HookLoop();
    char arg0[] = "dump_appspawn";
    char* args[] = {arg0, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 1, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().runLoop, 1);
    EXPECT_EQ(GetBegetctlHookCalls().closeLoop, 1);
}

HWTEST_F(BegetctlSandboxTest, AppspawnTime_WithExtraArg_ShowsHelp, TestSize.Level1)
{
    char arg0[] = "appspawn_time";
    char arg1[] = "extra";
    char* args[] = {arg0, arg1, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, args), 0);
}

HWTEST_F(BegetctlSandboxTest, AppspawnTime_PtyInitFails_HandlesFailure, TestSize.Level1)
{
    HookPty(-1);
    char arg0[] = "appspawn_time";
    char* args[] = {arg0, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 1, args), 0);
    EXPECT_EQ(GetBegetctlHookCalls().pty, 1);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_ProcessExecFails_ReportsError, TestSize.Level1)
{
    HookSandbox(true, 0);
    HookExecve(-1);
    char arg0[] = "sandbox";
    char arg1[] = "-p";
    char arg2[] = "missing-process";
    char* args[] = {arg0, arg1, arg2, nullptr};
    StartStdoutCapture();
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    const std::string output = StopStdoutCapture();
    EXPECT_EQ(GetBegetctlHookCalls().exec, 1);
    EXPECT_EQ(GetBegetctlHookCalls().executable, "missing-process");
    EXPECT_NE(output.find("failed!"), std::string::npos);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_WhitespaceProcess_ReportsExecFailure, TestSize.Level1)
{
    HookSandbox(true, 0);
    HookExecve(-1);
    char arg0[] = "sandbox";
    char arg1[] = "-p";
    char arg2[] = "   ";
    char* args[] = {arg0, arg1, arg2, nullptr};
    StartStdoutCapture();
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
    const std::string output = StopStdoutCapture();
    EXPECT_EQ(GetBegetctlHookCalls().exec, 1);
    EXPECT_EQ(GetBegetctlHookCalls().executable, "");
    EXPECT_NE(output.find("failed!"), std::string::npos);
}

HWTEST_F(BegetctlSandboxTest, Sandbox_ConflictingOptions_OnlyShowsUsage, TestSize.Level1)
{
    const char *options[] = {"-s", "-n", "-p", "-b"};
    const char *values[] = {"ut-service", "system", "/system/bin/true", "123"};
    for (unsigned mask = 0; mask < 16; ++mask) {
        if (mask == 1 || mask == 2 || mask == 4 || mask == 6 || mask == 8) {
            continue;
        }
        SCOPED_TRACE(mask);
        std::vector<char *> args = {const_cast<char *>("sandbox")};
        for (unsigned i = 0; i < 4; ++i) {
            if ((mask & (1U << i)) != 0) {
                args.push_back(const_cast<char *>(options[i]));
                args.push_back(const_cast<char *>(values[i]));
            }
        }
        int argc = static_cast<int>(args.size());
        args.push_back(nullptr);
        optind = 0;
        StartStdoutCapture();
        EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), argc, args.data()), 0);
        std::string output = StopStdoutCapture();
        EXPECT_NE(output.find("sandbox -s | -n"), std::string::npos);
        EXPECT_EQ(GetBegetctlHookCalls().exec, 0);
        EXPECT_EQ(GetBegetctlHookCalls().pty, 0);
        EXPECT_EQ(GetBegetctlHookCalls().cmdClient, 0);
        EXPECT_EQ(GetBegetctlHookCalls().initSandbox, 0);
    }
}

}
