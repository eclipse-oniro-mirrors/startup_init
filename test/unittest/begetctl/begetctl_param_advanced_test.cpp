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
 * @file begetctl_param_advanced_test.cpp
 * @brief begetctl param 高级命令单元测试
 *
 * 测试覆盖：
 * - param dump [verbose|index] - 转储参数信息
 * - param save - 保存参数
 * - param cd [path] - 切换参数目录
 * - param pwd - 打印当前参数目录
 * - param cat [name] - 查看参数值
 *
 * 改进点：
 * - 使用 AAA 模式（Arrange-Act-Assert）
 * - 描述性测试命名
 * - 测试隔离
 * - 边界条件覆盖
 */

#include <sys/stat.h>

#include "begetctl.h"
#include "func_wrapper.h"
#include "param_stub.h"
#include "securec.h"
#include "shell.h"
#include "shell_bas.h"
#include "mock/begetctl_test_hooks.h"

using namespace std;
using namespace testing::ext;

namespace init_ut {

static constexpr uint32_t TEST_PARAM_PERMISSION = S_IRWXU | S_IRWXG | S_IRWXO;

static int32_t UtParamShellInput(char *data, int32_t len)
{
    if (data != nullptr && len > 0) {
        data[0] = 0;
    }
    return 0;
}

/**
 * @brief param 高级命令测试Fixture
 *
 * 测试 param 命令的高级功能：
 * 1. param dump [verbose|index] - 转储参数信息
 * 2. param save - 保存参数
 * 3. param cd [path] - 切换参数目录
 * 4. param pwd - 打印当前参数目录
 * 5. param cat [name] - 查看参数值
 */
class BegetctlParamAdvancedTest : public testing::Test {
protected:
    void SetUp() override
    {
        // Arrange: 每个测试前初始化Shell环境
        BShellParamCmdRegister(GetShellHandle(), 0);
    }

    void TearDown() override
    {
        ResetBegetctlCoverageHooks();
        TestSetParamCheckResult("ut.begetctl.deny.", TEST_PARAM_PERMISSION, DAC_RESULT_PERMISSION);
        BShellEnvSetParam(GetShellHandle(), PARAM_REVERESD_NAME_CURR_PARAMETER, "", PARAM_STRING,
            const_cast<char *>(""));
        BShellParamCmdRegister(GetShellHandle(), 0);
    }

    BShellHandle InitLocalShell(void)
    {
        BShellHandle handle = nullptr;
        BShellInfo info = {const_cast<char *>("ut#"), UtParamShellInput};
        EXPECT_EQ(BShellEnvInit(&handle, &info), 0);
        EXPECT_EQ(BShellParamCmdRegister(handle, 1), 0);
        return handle;
    }
};

// ============================================================================
// param dump 命令测试
// ============================================================================

/**
 * @test ParamDump_Verbose_ExecutesSuccessfully
 * @brief 测试转储详细参数信息
 *
 * 预期：命令成功执行，返回0
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamDump_Verbose_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "param";
    char arg1[] = "dump";
    char arg2[] = "verbose";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param dump verbose 命令应该成功执行";
}

/**
 * @test ParamDump_ByIndex_ExecutesSuccessfully
 * @brief 测试按索引转储参数信息
 *
 * 预期：命令成功执行，返回0
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamDump_ByIndex_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "param";
    char arg1[] = "dump";
    char arg2[] = "1";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param dump [索引] 命令应该成功执行";
}

// ============================================================================
// param save 命令测试
// ============================================================================

/**
 * @test ParamSave_ExecutesSuccessfully
 * @brief 测试保存参数
 *
 * 预期：命令成功执行，返回0
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamSave_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "param";
    char arg1[] = "save";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param save 命令应该成功执行";
}

// ============================================================================
// param cd 命令测试
// ============================================================================

/**
 * @test ParamCd_WithValidPath_ExecutesSuccessfully
 * @brief 测试切换参数目录
 *
 * 预期：命令成功执行，返回0
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamCd_WithValidPath_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    BShellEnvSetParam(GetShellHandle(), PARAM_REVERESD_NAME_CURR_PARAMETER, "", PARAM_STRING, const_cast<char *>(""));
    char arg0[] = "param";
    char arg1[] = "cd";
    char arg2[] = "ohos.";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param cd [路径] 命令应该成功执行";
}

/**
 * @test ParamCd_WithEmptyPath_HandlesGracefully
 * @brief 测试切换到空路径
 *
 * 预期：命令执行完成，不崩溃
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamCd_WithEmptyPath_HandlesGracefully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "param";
    char arg1[] = "cd";
    char arg2[] = "";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param cd 空路径应该被优雅处理";
}

// ============================================================================
// param pwd 命令测试
// ============================================================================

/**
 * @test ParamPwd_ExecutesSuccessfully
 * @brief 测试打印当前参数目录
 *
 * 预期：命令成功执行，返回0
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamPwd_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "param";
    char arg1[] = "pwd";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param pwd 命令应该成功执行";
}

// ============================================================================
// param cat 命令测试
// ============================================================================

/**
 * @test ParamCat_WithValidParam_ExecutesSuccessfully
 * @brief 测试查看参数值
 *
 * 预期：命令成功执行，返回0
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamCat_WithValidParam_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    SystemWriteParam("test.param.cat", "test_value");
    char arg0[] = "param";
    char arg1[] = "cat";
    char arg2[] = "test.param.cat";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0) << "param cat [参数名] 命令应该成功执行";
}

/**
 * @test ParamCat_WithInvalidParam_HandlesGracefully
 * @brief 测试查看不存在的参数
 *
 * 预期：命令执行完成，不崩溃
 */
HWTEST_F(BegetctlParamAdvancedTest, ParamCat_WithInvalidParam_HandlesGracefully, TestSize.Level1)
{
    BShellHandle shell = InitLocalShell();
    char arg0[] = "cat";
    char arg1[] = "non.exist.param";
    char* args[] = {arg0, arg1, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(shell, 2, args), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCd_MissingParameter_HandlesFailure, TestSize.Level1)
{
    BShellHandle shell = InitLocalShell();
    char arg0[] = "cd";
    char arg1[] = "ut.begetctl.missing";
    char* args[] = {arg0, arg1, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(shell, 2, args), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCd_ParentRelativeWithoutDot_ResetsRoot, TestSize.Level1)
{
    BShellHandle shell = InitLocalShell();
    BShellEnvSetParam(shell, PARAM_REVERESD_NAME_CURR_PARAMETER, "", PARAM_STRING, const_cast<char *>("plain"));
    HookCheckParam("#", 0);
    char arg0[] = "cd";
    char arg1[] = "..";
    char* args[] = {arg0, arg1, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(shell, 2, args), 0);
    EXPECT_STREQ(BShellEnvGetStringParam(shell, PARAM_REVERESD_NAME_CURR_PARAMETER), "");
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCd_DotRelativeChild_AppendsChild, TestSize.Level1)
{
    BShellHandle shell = InitLocalShell();
    BShellEnvSetParam(shell, PARAM_REVERESD_NAME_CURR_PARAMETER, "", PARAM_STRING,
        const_cast<char *>("ut.begetctl.rel"));
    HookCheckParam("ut.begetctl.rel.child", 0);
    char arg0[] = "cd";
    char arg1[] = ".child";
    char* args[] = {arg0, arg1, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(shell, 2, args), 0);
    EXPECT_STREQ(BShellEnvGetStringParam(shell, PARAM_REVERESD_NAME_CURR_PARAMETER),
        "ut.begetctl.rel.child");
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamGet_WithRootMarker_TraversesParameters, TestSize.Level1)
{
    char arg0[] = "param";
    char arg1[] = "get";
    char arg2[] = "#";
    char* args[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, args), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamGet_ExistingAndMissingKey_HandlesBoth, TestSize.Level1)
{
    SystemWriteParam("ut.begetctl.get.ok", "1");
    char arg0[] = "param";
    char arg1[] = "get";
    char arg2[] = "ut.begetctl.get.ok";
    char arg3[] = "ut.begetctl.get.missing";
    char* existingArgs[] = {arg0, arg1, arg2, nullptr};
    char* missingArgs[] = {arg0, arg1, arg3, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, existingArgs), 0);
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, missingArgs), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamSet_WithInvalidRealParameter_HandlesFailure, TestSize.Level1)
{
    char arg0[] = "param";
    char arg1[] = "set";
    char arg2[] = "";
    char arg3[] = "#";
    char arg4[] = "v";
    char* emptyArgs[] = {arg0, arg1, arg2, arg4, nullptr};
    char* rootArgs[] = {arg0, arg1, arg3, arg4, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 4, emptyArgs), 0);
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 4, rootArgs), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamSet_WhenSystemSetFails_HandlesFailure, TestSize.Level1)
{
    HookSetParamFailure("ut.begetctl.set.fail", -1);
    char arg0[] = "param";
    char arg1[] = "set";
    char arg2[] = "ut.begetctl.set.fail";
    char arg3[] = "1";
    char* args[] = {arg0, arg1, arg2, arg3, nullptr};
    StartStdoutCapture();
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 4, args), 0);
    const std::string output = StopStdoutCapture();
    EXPECT_NE(output.find("fail!"), std::string::npos);
    EXPECT_EQ(GetBegetctlHookCalls().setParam, 1);
    EXPECT_EQ(GetBegetctlHookCalls().name, "ut.begetctl.set.fail");
    EXPECT_EQ(GetBegetctlHookCalls().value, "1");
}

HWTEST_F(BegetctlParamAdvancedTest, ParamSave_WhenSaveFails_HandlesFailure, TestSize.Level1)
{
    HookSaveParameters(-1);
    char arg0[] = "param";
    char arg1[] = "save";
    char* args[] = {arg0, arg1, nullptr};
    StartStdoutCapture();
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, args), 0);
    const std::string output = StopStdoutCapture();
    EXPECT_NE(output.find("Save persist parameters fail!"), std::string::npos);
    EXPECT_EQ(GetBegetctlHookCalls().saveParams, 1);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamWait_WithInvalidRealParameter_HandlesFailure, TestSize.Level1)
{
    char arg0[] = "param";
    char arg1[] = "wait";
    char arg2[] = "";
    char arg3[] = "#";
    char arg4[] = "*";
    char arg5[] = "0";
    char* emptyArgs[] = {arg0, arg1, arg2, arg4, arg5, nullptr};
    char* rootArgs[] = {arg0, arg1, arg3, arg4, arg5, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, emptyArgs), 0);
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, rootArgs), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamWait_ExistingAndMissingValue_HandlesBoth, TestSize.Level1)
{
    SystemWriteParam("ut.begetctl.wait.ok", "5");
    char arg0[] = "param";
    char arg1[] = "wait";
    char arg2[] = "ut.begetctl.wait.ok";
    char arg3[] = "ut.begetctl.wait.missing";
    char arg4[] = "5";
    char arg5[] = "0";
    char* existingArgs[] = {arg0, arg1, arg2, arg4, arg5, nullptr};
    char* missingArgs[] = {arg0, arg1, arg3, arg4, arg5, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, existingArgs), 0);
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, missingArgs), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamLs_RootAndNode_ShowsInformation, TestSize.Level1)
{
    HookCheckParam("#", PARAM_CODE_NODE_EXIST);
    HookCheckParam("ut.begetctl.node", PARAM_CODE_NODE_EXIST);
    char arg0[] = "param";
    char arg1[] = "ls";
    char arg2[] = "ut.begetctl.node";
    char* rootArgs[] = {arg0, arg1, nullptr};
    char* nodeArgs[] = {arg0, arg1, arg2, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, rootArgs), 0);
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, nodeArgs), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamLs_RecursiveTraversalDenied_HandlesFailure, TestSize.Level1)
{
    TestSetParamCheckResult("ut.begetctl.deny.", TEST_PARAM_PERMISSION, DAC_RESULT_FORBIDED);
    char arg0[] = "param";
    char arg1[] = "ls";
    char arg2[] = "-r";
    char arg3[] = "ut.begetctl.deny.";
    char* args[] = {arg0, arg1, arg2, arg3, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 4, args), 0);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamDump_NoArgumentInShellMode_UsesFullDump, TestSize.Level1)
{
    BShellHandle shell = InitLocalShell();
    char arg0[] = "dump";
    char* args[] = {arg0, nullptr};
    EXPECT_EQ(BShellEnvDirectExecute(shell, 1, args), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamRegister_UserModeSkipsDebugCommands, TestSize.Level1)
{
    HookGetParameter("const.debuggable", 0, "0");
    BShellHandle handle = nullptr;
    BShellInfo info = {const_cast<char *>("ut#"), UtParamShellInput};
    ASSERT_EQ(BShellEnvInit(&handle, &info), 0);
    EXPECT_EQ(BShellParamCmdRegister(handle, 0), 0);
    char param[] = "param";
    char dump[] = "dump";
    char ls[] = "ls";
    char *dumpArgs[] = {param, dump, nullptr};
    char *lsArgs[] = {param, ls, nullptr};
    EXPECT_EQ(BShellEnvGetCmd(handle, 2, dumpArgs), nullptr);
    EXPECT_NE(BShellEnvGetCmd(handle, 2, lsArgs), nullptr);
    BShellEnvDestory(handle);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamGet_ExplicitRootMarker_TraversesParameters, TestSize.Level1)
{
    char arg0[] = "get";
    char arg1[] = "#";
    char* args[] = {arg0, arg1, nullptr};
    BShellHandle shell = InitLocalShell();
    EXPECT_EQ(BShellEnvDirectExecute(shell, 2, args), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamLs_UnexpectedCheckCode_HandlesFailure, TestSize.Level1)
{
    HookCheckParam("ut.begetctl.unexpected", -1);
    char arg0[] = "ls";
    char arg1[] = "ut.begetctl.unexpected";
    char* args[] = {arg0, arg1, nullptr};
    BShellHandle shell = InitLocalShell();
    EXPECT_EQ(BShellEnvDirectExecute(shell, 2, args), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, SetParamShellPrompt_ForbiddenParameter_ReturnsFailure, TestSize.Level1)
{
    HookCheckParam("ut.begetctl.forbidden", -1);
    BShellHandle shell = InitLocalShell();
    EXPECT_EQ(SetParamShellPrompt(shell, "ut.begetctl.forbidden"), -1);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamRegister_WhenDebuggableUnavailable_UsesUserMode, TestSize.Level1)
{
    HookGetParameter("const.debuggable", -1, "");
    BShellHandle shell = InitLocalShell();
    EXPECT_EQ(BShellParamCmdRegister(shell, 0), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamRegister_InvalidLogLevel_UsesDefaultLevel, TestSize.Level1)
{
    HookGetParameter(INIT_DEBUG_LEVEL, 0, "x");
    BShellHandle shell = InitLocalShell();
    EXPECT_EQ(BShellParamCmdRegister(shell, 0), 0);
    BShellEnvDestory(shell);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCallbacks_NullShell_ReturnInvalidArgument, TestSize.Level1)
{
    BShellHandle handle = InitLocalShell();
    ASSERT_NE(handle, nullptr);
    const char *names[] = {"ls", "get", "set", "wait", "dump", "cd", "cat", "save"};
    for (const char *name : names) {
        SCOPED_TRACE(name);
        char *args[] = {const_cast<char *>(name), nullptr};
        BShellCommand *cmd = BShellEnvGetCmd(handle, 1, args);
        EXPECT_NE(cmd, nullptr);
        if (cmd != nullptr) {
            EXPECT_EQ(cmd->executer(nullptr, 1, args), BSH_INVALID_PARAM);
        }
    }
    BShellEnvDestory(handle);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCallbacks_InvalidArgc_ReturnInvalidArgument, TestSize.Level1)
{
    BShellHandle handle = InitLocalShell();
    ASSERT_NE(handle, nullptr);
    const char *names[] = {"get", "cd", "cat", "save"};
    for (const char *name : names) {
        SCOPED_TRACE(name);
        char *args[] = {const_cast<char *>(name), nullptr};
        BShellCommand *cmd = BShellEnvGetCmd(handle, 1, args);
        EXPECT_NE(cmd, nullptr);
        if (cmd != nullptr) {
            EXPECT_EQ(cmd->executer(handle, 0, args), BSH_CMD_PARAM_INVALID);
        }
    }
    BShellEnvDestory(handle);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamRegister_UserMode_HidesDebugCommands, TestSize.Level1)
{
    for (int ret : {0, -1}) {
        HookGetParameter("const.debuggable", ret, "0");
        BShellHandle handle = nullptr;
        BShellInfo info = {const_cast<char *>("ut#"), UtParamShellInput};
        ASSERT_EQ(BShellEnvInit(&handle, &info), 0);
        EXPECT_EQ(BShellParamCmdRegister(handle, 0), 0);
        char param[] = "param";
        char dump[] = "dump";
        char shell[] = "shell";
        char save[] = "save";
        char *dumpArgs[] = {param, dump, nullptr};
        char *shellArgs[] = {param, shell, nullptr};
        char *saveArgs[] = {param, save, nullptr};
        EXPECT_EQ(BShellEnvGetCmd(handle, 2, dumpArgs), nullptr);
        EXPECT_EQ(BShellEnvGetCmd(handle, 2, shellArgs), nullptr);
        EXPECT_NE(BShellEnvGetCmd(handle, 2, saveArgs), nullptr);
        BShellEnvDestory(handle);
    }
}

static char *UtParamStrdupFailure(const char *value)
{
    return nullptr;
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCallbacks_AllocationFailure_ReturnsError, TestSize.Level1)
{
    BShellHandle handle = InitLocalShell();
    ASSERT_NE(handle, nullptr);
    for (const char *name : {"ls", "get"}) {
        char key[] = "ut.begetctl.key";
        char *args[] = {const_cast<char *>(name), key, nullptr};
        BShellCommand *cmd = BShellEnvGetCmd(handle, 1, args);
        ASSERT_NE(cmd, nullptr);
        UpdateStrdupFunc(UtParamStrdupFailure);
        int ret = cmd->executer(handle, 2, args);
        UpdateStrdupFunc(nullptr);
        EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    }
    HookCheckParam("#", PARAM_CODE_NODE_EXIST);
    HookCheckParam("ut.begetctl.node", PARAM_CODE_NODE_EXIST);
    for (const char *name : {"#", "ut.begetctl.node"}) {
        UpdateStrdupFunc(UtParamStrdupFailure);
        int ret = SetParamShellPrompt(handle, name);
        UpdateStrdupFunc(nullptr);
        EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    }
    BShellEnvDestory(handle);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamCallbacks_OversizedName_RejectsFormattingFailure, TestSize.Level1)
{
    BShellHandle handle = InitLocalShell();
    ASSERT_NE(handle, nullptr);
    std::string name(BSH_COMMAND_MAX_LENGTH, 'a');
    struct Case { const char *command; int expected; };
    const Case cases[] = {{"ls", BSH_INVALID_PARAM}, {"get", 0}, {"set", 0},
        {"wait", 0}, {"cat", BSH_INVALID_PARAM}};
    for (const Case &test : cases) {
        SCOPED_TRACE(test.command);
        char value[] = "value";
        char *args[] = {const_cast<char *>(test.command), const_cast<char *>(name.c_str()), value, nullptr};
        BShellCommand *cmd = BShellEnvGetCmd(handle, 1, args);
        ASSERT_NE(cmd, nullptr);
        EXPECT_EQ(cmd->executer(handle, 3, args), test.expected);
    }
    EXPECT_EQ(SetParamShellPrompt(handle, nullptr), BSH_INVALID_PARAM);
    BShellEnvDestory(handle);
}

HWTEST_F(BegetctlParamAdvancedTest, ParamWait_HookResult_PreservesArgumentsAndReportsResult, TestSize.Level1)
{
    char param[] = "param";
    char wait[] = "wait";
    char name[] = "ut.begetctl.wait.mock";
    char value[] = "5";
    char timeout[] = "0";
    char *args[] = {param, wait, name, value, timeout, nullptr};
    for (int ret : {0, -1}) {
        HookWaitParameter(ret);
        StartStdoutCapture();
        EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 5, args), 0);
        std::string output = StopStdoutCapture();
        EXPECT_NE(output.find(ret == 0 ? "success" : "fail!"), std::string::npos);
        EXPECT_EQ(GetBegetctlHookCalls().name, name);
        EXPECT_EQ(GetBegetctlHookCalls().value, value);
        EXPECT_EQ(GetBegetctlHookCalls().timeout, 0);
    }
    EXPECT_EQ(GetBegetctlHookCalls().waitParam, 2);
}

} // namespace init_ut
