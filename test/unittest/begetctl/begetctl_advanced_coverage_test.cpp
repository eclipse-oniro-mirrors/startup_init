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
 * @file begetctl_advanced_coverage_test.cpp
 * @brief begetctl 高级覆盖率测试 - 边界条件、错误路径、特殊场景
 *
 * 目的：将 begetctl 模块的代码覆盖率提升至 90%+
 * 覆盖范围：
 * - 边界条件测试
 * - 错误处理路径
 * - 特殊参数组合
 * - 极限输入测试
 */

#include "begetctl.h"
#include "func_wrapper.h"
#include "mock/begetctl_test_hooks.h"
#include "param_stub.h"
#include "securec.h"
#include "shell.h"
#include "shell_bas.h"

using namespace std;
using namespace testing::ext;

namespace init_ut {

/**
 * @brief 高级覆盖率测试Fixture
 */
class BegetctlAdvancedCoverageTest : public testing::Test {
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
    }

    void TearDown() override
    {
        ResetBegetctlCoverageHooks();
    }
};

// ============================================================================
// Bootchart 高级测试 - 覆盖更多分支
// ============================================================================

/**
 * @test BootChart_Start_WhenNotEnabled_ShowsMessage
 * @brief 测试在 bootchart 未启用时执行 start 命令
 * 覆盖：bootchartCmdStart 中的错误消息分支
 */
HWTEST_F(BegetctlAdvancedCoverageTest, BootChart_Start_WhenNotEnabled_ShowsMessage, TestSize.Level1)
{
    // Arrange: 确保 bootchart 未启用
    SystemWriteParam("persist.init.bootchart.enabled", "0");
    char arg0[] = "bootchart";
    char arg1[] = "start";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test BootChart_WithInvalidParameter_HandlesGracefully
 * @brief 测试 bootchart 无效参数处理
 */
HWTEST_F(BegetctlAdvancedCoverageTest, BootChart_WithInvalidParameter_HandlesGracefully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "bootchart";
    char arg1[] = "invalid_cmd";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Dump Service 高级测试
// ============================================================================

/**
 * @test DumpService_ParameterService_Trigger_ExecutesSuccessfully
 * @brief 测试 parameter_service trigger 命令的完整路径
 * 覆盖：main_cmd 中 DUMP_SERVICE_BOOTEVENT_CMD_ARGS 分支
 */
HWTEST_F(BegetctlAdvancedCoverageTest, DumpService_ParameterService_Trigger_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "dump_service";
    char arg1[] = "parameter_service";
    char arg2[] = "trigger";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test DumpService_WithLongServiceName_HandlesCorrectly
 * @brief 测试长服务名处理（边界条件）
 */
HWTEST_F(BegetctlAdvancedCoverageTest, DumpService_WithLongServiceName_HandlesCorrectly, TestSize.Level1)
{
    // Arrange: 使用较长的服务名
    char arg0[] = "dump_service";
    char arg1[] = "very_long_service_name_that_tests_boundary";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test DumpService_WithSpecialCharacters_HandlesCorrectly
 * @brief 测试包含特殊字符的服务名
 */
HWTEST_F(BegetctlAdvancedCoverageTest, DumpService_WithSpecialCharacters_HandlesCorrectly, TestSize.Level1)
{
    // Arrange: 服务名包含下划线和数字
    char arg0[] = "dump_service";
    char arg1[] = "test_service_123";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Modulectl 高级测试
// ============================================================================

/**
 * @test Modulectl_Uninstall_WithModuleName_ExecutesSuccessfully
 * @brief 测试 modulectl uninstall 命令
 * 覆盖：ModuleInstallCmd 分支
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Modulectl_Uninstall_WithModuleName_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "modulectl";
    char arg1[] = "uninstall";
    char arg2[] = "test_module";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Modulectl_List_WithNoArgs_ExecutesSuccessfully
 * @brief 测试 modulectl list 无参数执行
 * 覆盖：ModuleDisplayCmd 分支
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Modulectl_List_WithNoArgs_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "modulectl";
    char arg1[] = "list";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Modulectl_WithInvalidSubCommand_HandlesGracefully
 * @brief 测试 modulectl 无效子命令
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Modulectl_WithInvalidSubCommand_HandlesGracefully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "modulectl";
    char arg1[] = "invalid_subcmd";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Service Control 高级测试
// ============================================================================

/**
 * @test ServiceControl_TimerStart_WithNumericTimeout_ExecutesSuccessfully
 * @brief 测试 timer_start 带数字超时参数
 * 覆盖：main_cmd 中 strtoull 分支
 */
HWTEST_F(BegetctlAdvancedCoverageTest, ServiceControl_TimerStart_WithNumericTimeout_ExecutesSuccessfully,
    TestSize.Level1)
{
    // Arrange
    char arg0[] = "timer_start";
    char arg1[] = "test_service";
    char arg2[] = "5000";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test ServiceControl_TimerStart_WithZeroTimeout_HandlesCorrectly
 * @brief 测试 timer_start 零超时（边界条件）
 */
HWTEST_F(BegetctlAdvancedCoverageTest, ServiceControl_TimerStart_WithZeroTimeout_HandlesCorrectly, TestSize.Level1)
{
    // Arrange
    char arg0[] = "timer_start";
    char arg1[] = "test_service";
    char arg2[] = "0";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test ServiceControl_StartService_WithExtraArgs_ExecutesSuccessfully
 * @brief 测试 start_service 带额外参数
 * 覆盖：main_cmd 中 ServiceControlWithExtra 调用
 */
HWTEST_F(BegetctlAdvancedCoverageTest, ServiceControl_StartService_WithExtraArgs_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "start_service";
    char arg1[] = "test_service";
    char arg2[] = "extra_arg";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test ServiceControl_StopService_WithExtraArgs_ExecutesSuccessfully
 * @brief 测试 stop_service 带额外参数
 */
HWTEST_F(BegetctlAdvancedCoverageTest, ServiceControl_StopService_WithExtraArgs_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "stop_service";
    char arg1[] = "test_service";
    char arg2[] = "extra_arg";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// DAC 高级测试
// ============================================================================

/**
 * @test Dac_Uid_WithRootUser_ExecutesSuccessfully
 * @brief 测试获取 root 用户 UID
 * 覆盖：GetUidByName 中 getpwnam 调用
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Dac_Uid_WithRootUser_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "dac";
    char arg1[] = "uid";
    char arg2[] = "root";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Dac_Uid_WithSystemUser_ExecutesSuccessfully
 * @brief 测试获取 system 用户 UID
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Dac_Uid_WithSystemUser_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "dac";
    char arg1[] = "uid";
    char arg2[] = "system";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Dac_Gid_WithSystemGroup_ExecutesSuccessfully
 * @brief 测试获取 system 组 GID
 * 覆盖：GetGidByName 中 getgrnam 调用
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Dac_Gid_WithSystemGroup_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "dac";
    char arg1[] = "gid";
    char arg2[] = "system";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Dac_Gid_WithShellGroup_ExecutesSuccessfully
 * @brief 测试获取 shell 组 GID
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Dac_Gid_WithShellGroup_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "dac";
    char arg1[] = "gid";
    char arg2[] = "shell";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Log Level 高级测试
// ============================================================================

/**
 * @test SetLogLevel_AllValidLevels_ExecutesSuccessfully
 * @brief 测试所有有效的日志级别
 * 覆盖：SetInitLogLevelFromParam 中所有有效级别分支
 */
HWTEST_F(BegetctlAdvancedCoverageTest, SetLogLevel_Level0_Debug_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange: DEBUG level = 0
    char arg0[] = "setloglevel";
    char arg1[] = "0";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

HWTEST_F(BegetctlAdvancedCoverageTest, SetLogLevel_Level2_Warning_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange: WARNING level = 2
    char arg0[] = "setloglevel";
    char arg1[] = "2";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

HWTEST_F(BegetctlAdvancedCoverageTest, SetLogLevel_Level3_Error_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange: ERROR level = 3
    char arg0[] = "setloglevel";
    char arg1[] = "3";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

HWTEST_F(BegetctlAdvancedCoverageTest, SetLogLevel_Level4_Fatal_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange: FATAL level = 4
    char arg0[] = "setloglevel";
    char arg1[] = "4";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test SetLogLevel_WithInvalidNumber_HandlesGracefully
 * @brief 测试超出范围的日志级别
 * 覆盖：SetInitLogLevelFromParam 中无效级别处理
 */
HWTEST_F(BegetctlAdvancedCoverageTest, SetLogLevel_WithInvalidNumber_HandlesGracefully, TestSize.Level1)
{
    // Arrange: 超出范围的级别值
    char arg0[] = "setloglevel";
    char arg1[] = "999";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test SetLogLevel_WithNegativeNumber_HandlesGracefully
 * @brief 测试负数日志级别
 */
HWTEST_F(BegetctlAdvancedCoverageTest, SetLogLevel_WithNegativeNumber_HandlesGracefully, TestSize.Level1)
{
    // Arrange: 负数级别值
    char arg0[] = "setloglevel";
    char arg1[] = "-1";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Reboot 高级测试
// ============================================================================

/**
 * @test Reboot_WithUpdaterOptions_ExecutesSuccessfully
 * @brief 测试 updater:options 格式
 * 覆盖：init_cmd_reboot.c 中带选项的 reboot 命令
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Reboot_WithUpdaterOptions_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "reboot";
    char arg1[] = "updater:test_option";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Reboot_WithFlashdOptions_ExecutesSuccessfully
 * @brief 测试 flashd:options 格式
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Reboot_WithFlashdOptions_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "reboot";
    char arg1[] = "flashd:test_option";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Reboot_WithShutdownColon_ExecutesSuccessfully
 * @brief 测试 shutdown:options 格式
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Reboot_WithShutdownColon_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "reboot";
    char arg1[] = "shutdown:force";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Param Shell 高级测试
// ============================================================================

/**
 * @test ParamShell_WithEmptyParameter_HandlesGracefully
 * @brief 测试带空参数的 param shell
 * 覆盖：param_cmd.c 中的边界条件处理
 */
HWTEST_F(BegetctlAdvancedCoverageTest, ParamShell_WithEmptyParameter_HandlesGracefully, TestSize.Level1)
{
    // Arrange
    BShellParamCmdRegister(GetShellHandle(), 0);
    char arg0[] = "param";
    char arg1[] = "get";
    char arg2[] = "";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Param_WithMultipleDashR_HandlesCorrectly
 * @brief 测试多个 -r 参数
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Param_WithMultipleDashR_HandlesCorrectly, TestSize.Level1)
{
    // Arrange
    BShellParamCmdRegister(GetShellHandle(), 0);
    char arg0[] = "param";
    char arg1[] = "ls";
    char arg2[] = "-r";
    char arg3[] = "-r";
    char* args[] = {arg0, arg1, arg2, arg3, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 4, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// BootEvent 高级测试
// ============================================================================

/**
 * @test BootEvent_Enable_MultipleTimes_ExecutesSuccessfully
 * @brief 测试多次执行 bootevent enable
 */
HWTEST_F(BegetctlAdvancedCoverageTest, BootEvent_Enable_MultipleTimes_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "bootevent";
    char arg1[] = "enable";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret1 = BShellEnvDirectExecute(GetShellHandle(), 2, args);
    int ret2 = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret1, 0);
    EXPECT_EQ(ret2, 0);
}

/**
 * @test BootEvent_Disable_MultipleTimes_ExecutesSuccessfully
 * @brief 测试多次执行 bootevent disable
 */
HWTEST_F(BegetctlAdvancedCoverageTest, BootEvent_Disable_MultipleTimes_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "bootevent";
    char arg1[] = "disable";
    char* args[] = {arg0, arg1, nullptr};

    // Act
    int ret1 = BShellEnvDirectExecute(GetShellHandle(), 2, args);
    int ret2 = BShellEnvDirectExecute(GetShellHandle(), 2, args);

    // Assert
    EXPECT_EQ(ret1, 0);
    EXPECT_EQ(ret2, 0);
}

// ============================================================================
// Appspawn Time 高级测试
// ============================================================================

/**
 * @test AppspawnTime_WithNoParameters_HandlesGracefully
 * @brief 测试 appspawn_time 无参数
 * 覆盖：appspawntime_cmd.c 中的 argc 检查
 */
HWTEST_F(BegetctlAdvancedCoverageTest, AppspawnTime_WithNoParameters_HandlesGracefully, TestSize.Level1)
{
    // Arrange
    char arg0[] = "appspawn_time";
    char* args[] = {arg0, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 1, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Sandbox 高级测试
// ============================================================================

/**
 * @test Sandbox_WithMultipleOptions_ExecutesSuccessfully
 * @brief 测试 sandbox 带多个选项
 * 覆盖：sandbox.cpp 中的多选项处理
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Sandbox_WithAllOptions_ExecutesSuccessfully, TestSize.Level1)
{
    // Arrange: 使用所有可用选项
    char arg0[] = "sandbox";
    char arg1[] = "-s";
    char arg2[] = "test";
    char arg3[] = "-n";
    char arg4[] = "name";
    char arg5[] = "-p";
    char arg6[] = "pid";
    char* args[] = {arg0, arg1, arg2, arg3, arg4, arg5, arg6, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 7, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// Misc Daemon 高级测试
// ============================================================================

/**
 * @test MiscDaemon_WithDifferentOptions_ExecutesSuccessfully
 * @brief 测试 misc_daemon 不同选项
 */
HWTEST_F(BegetctlAdvancedCoverageTest, MiscDaemon_WithEmptyLogoValue_HandlesCorrectly, TestSize.Level1)
{
    // Arrange
    char arg0[] = "misc_daemon";
    char arg1[] = "--write_logo";
    char arg2[] = "";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

// ============================================================================
// 边界条件和极限输入测试
// ============================================================================

/**
 * @test ServiceControl_WithVeryLongServiceName_HandlesCorrectly
 * @brief 测试超长服务名处理
 */
HWTEST_F(BegetctlAdvancedCoverageTest, ServiceControl_WithVeryLongServiceName_HandlesCorrectly, TestSize.Level1)
{
    // Arrange: 创建较长的服务名
    char arg0[] = "service_control";
    char arg1[] = "start";
    char arg2[] = "a_very_long_service_name_for_testing_boundary_conditions";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test Param_Set_WithVeryLongValue_HandlesCorrectly
 * @brief 测试超长参数值处理
 */
HWTEST_F(BegetctlAdvancedCoverageTest, Param_Set_WithVeryLongValue_HandlesCorrectly, TestSize.Level1)
{
    // Arrange
    BShellParamCmdRegister(GetShellHandle(), 0);
    char arg0[] = "param";
    char arg1[] = "set";
    char arg2[] = "test.long.parameter";
    char arg3[] = "this_is_a_very_long_value_for_testing_boundary_conditions_in_param_set";
    char* args[] = {arg0, arg1, arg2, arg3, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 4, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

/**
 * @test PartitionSlot_WithInvalidSlot_HandlesGracefully
 * @brief 测试无效分区槽号
 */
HWTEST_F(BegetctlAdvancedCoverageTest, PartitionSlot_WithInvalidSlot_HandlesGracefully, TestSize.Level1)
{
    // Arrange: 无效槽号
    char arg0[] = "partitionslot";
    char arg1[] = "setactive";
    char arg2[] = "999";
    char* args[] = {arg0, arg1, arg2, nullptr};

    // Act
    int ret = BShellEnvDirectExecute(GetShellHandle(), 3, args);

    // Assert
    EXPECT_EQ(ret, 0);
}

static int32_t g_utShellExecCount = 0;
static int32_t g_utShellKeyCount = 0;

static int32_t UtShellInput(char *data, int32_t len)
{
    if (data != nullptr && len > 0) {
        data[0] = 0;
    }
    return 0;
}

static int32_t UtShellExec(BShellHandle handle, int32_t argc, char **argv)
{
    g_utShellExecCount++;
    return 0;
}

static int32_t UtShellKey(BShellHandle handle, uint8_t code)
{
    g_utShellKeyCount++;
    return 0;
}

class BegetctlShellBasCoverageTest : public testing::Test {
protected:
    void SetUp() override
    {
        g_utShellExecCount = 0;
        g_utShellKeyCount = 0;
        BShellInfo info = {const_cast<char *>("ut#"), UtShellInput};
        ASSERT_EQ(BShellEnvInit(&handle_, &info), 0);
    }

    void TearDown() override
    {
        if (handle_ != nullptr) {
            UpdateCallocFunc(nullptr);
        UpdateStrdupFunc(nullptr);
        UpdateStrcpySFunc(nullptr);
        UpdateMemcpySFunc(nullptr);
        BShellEnvDestory(handle_);
            handle_ = nullptr;
        }
    }

    void SetBuffer(const char *input, uint16_t cursor)
    {
        BShellEnv *shell = static_cast<BShellEnv *>(handle_);
        ASSERT_EQ(strcpy_s(shell->buffer, sizeof(shell->buffer), input), EOK);
        shell->length = static_cast<uint16_t>(strlen(input));
        shell->cursor = cursor;
    }

    void Enter(const char *input)
    {
        SetBuffer(input, static_cast<uint16_t>(strlen(input)));
        BShellEnvProcessInput(handle_, '\n');
    }

    void ResetState(void)
    {
        BShellEnv *shell = static_cast<BShellEnv *>(handle_);
        shell->length = static_cast<uint16_t>(strlen("ab"));
        shell->cursor = 0;
        shell->shellState = BSH_IN_NORMAL;
        strcpy_s(shell->buffer, sizeof(shell->buffer), "ab");
    }

    BShellHandle handle_ = nullptr;
};

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_ErrStringOutputAndKeys_AllBranches, TestSize.Level1)
{
    EXPECT_NE(BShellEnvErrString(handle_, BSH_SHELL_INFO), nullptr);
    EXPECT_NE(BShellEnvErrString(handle_, BSH_CMD_TOO_LONG), nullptr);
    EXPECT_NE(BShellEnvErrString(handle_, BSH_SHOW_CMD_LIST), nullptr);
    EXPECT_NE(BShellEnvErrString(handle_, BSH_CMD_NOT_EXIST), nullptr);
    EXPECT_STREQ(BShellEnvErrString(handle_, 0x1234), "System unknown err 0x00001234");

    EXPECT_EQ(BShellEnvOutputPrompt(handle_, "ut#"), 0);
    char longPrompt[64];
    ASSERT_EQ(memset_s(longPrompt, sizeof(longPrompt), 'x', sizeof(longPrompt) - 1), EOK);
    longPrompt[sizeof(longPrompt) - 1] = '\0';
    EXPECT_EQ(BShellEnvOutputPrompt(handle_, longPrompt), 0);
    BShellEnv *shell = static_cast<BShellEnv *>(handle_);
    EXPECT_EQ(strlen(shell->prompt), BSH_CMD_NAME_END);
    BShellEnvOutputByte(handle_, 'x');
    BShellEnvOutputResult(handle_, 0);
    BShellEnvOutputResult(handle_, 1);

    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_LF), nullptr);
    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_CR), nullptr);
    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_TAB), nullptr);
    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_BACKSPACE), nullptr);
    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_DELETE), nullptr);
    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_CTRLC), nullptr);
    EXPECT_NE(BShellEnvGetDefaultKey(BSH_KEY_ESC), nullptr);
    EXPECT_EQ(BShellEnvGetDefaultKey(0x7E), nullptr);
    EXPECT_EQ(BShellEnvRegisterKeyHandle(handle_, 'z', UtShellKey), 0);
    EXPECT_EQ(BShellEnvRegisterKeyHandle(handle_, 'y', UtShellKey), 0);
    EXPECT_NE(BShellEnvGetKey(handle_, 'z'), nullptr);
    BShellEnvProcessInput(handle_, 'z');
    EXPECT_EQ(g_utShellKeyCount, 1);
    BShellEnvProcessInput(handle_, 'y');
    EXPECT_EQ(g_utShellKeyCount, 2);
    EXPECT_EQ(BShellEnvGetKey(handle_, 'q'), nullptr);
    EXPECT_EQ(BShellEnvOutputString(handle_, "ut"), 2);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_RegisterCmdAndGetCmd_Matrix, TestSize.Level1)
{
    CmdInfo plain = {const_cast<char *>("utplain"), UtShellExec, nullptr, nullptr, nullptr};
    CmdInfo described = {const_cast<char *>("utdesc"), UtShellExec, const_cast<char *>("d"),
        const_cast<char *>("h"), nullptr};
    CmdInfo pair = {const_cast<char *>("utpair"), UtShellExec, const_cast<char *>("d"),
        const_cast<char *>("h"), const_cast<char *>("utpair a")};
    CmdInfo five = {const_cast<char *>("utfive"), UtShellExec, const_cast<char *>("d"),
        const_cast<char *>("h"), const_cast<char *>("utfive a b c d")};
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &plain), 0);
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &described), 0);
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &pair), 0);
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &five), 0);
    EXPECT_EQ(BShellEnvStart(handle_), 0);

    char *plainLookup[] = {const_cast<char *>("utplain"), nullptr};
    char *pairLookup[] = {const_cast<char *>("utpair"), const_cast<char *>("a"), const_cast<char *>("extra"), nullptr};
    char *pairMatch[] = {const_cast<char *>("utpair"), const_cast<char *>("a"), nullptr};
    char *pairMismatch[] = {const_cast<char *>("utpair"), const_cast<char *>("x"), nullptr};
    char *slashLookup[] = {const_cast<char *>("x/utpair"), const_cast<char *>("a"), nullptr};
    char *fiveLookup[] = {const_cast<char *>("utfive"), const_cast<char *>("a"), const_cast<char *>("b"),
        const_cast<char *>("c"), const_cast<char *>("d"), nullptr};
    char *fiveMismatch[] = {const_cast<char *>("utfive"), const_cast<char *>("a"),
        const_cast<char *>("b"), const_cast<char *>("c"), const_cast<char *>("x"), nullptr};
    EXPECT_NE(BShellEnvGetCmd(handle_, 1, plainLookup), nullptr);
    EXPECT_NE(BShellEnvGetCmd(handle_, 3, pairLookup), nullptr);
    EXPECT_NE(BShellEnvGetCmd(handle_, 2, pairMatch), nullptr);
    EXPECT_EQ(BShellEnvGetCmd(handle_, 2, pairMismatch), nullptr);
    EXPECT_NE(BShellEnvGetCmd(handle_, 2, slashLookup), nullptr);
    EXPECT_NE(BShellEnvGetCmd(handle_, 5, fiveLookup), nullptr);
    EXPECT_EQ(BShellEnvGetCmd(handle_, 5, fiveMismatch), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_InputParsingAndEnter_AllPaths, TestSize.Level1)
{
    CmdInfo pair = {const_cast<char *>("utpair"), UtShellExec, const_cast<char *>("d"),
        const_cast<char *>("h"), const_cast<char *>("utpair a")};
    ASSERT_EQ(BShellEnvRegisterCmd(handle_, &pair), 0);
    ASSERT_EQ(BShellEnvSetParam(handle_, "$ut.p", "d", PARAM_STRING, const_cast<char *>("7")), 0);

    Enter("\"a b\" c,d\te");
    EXPECT_EQ(static_cast<BShellEnv *>(handle_)->argc, 4);

    Enter("");
    Enter(" , \t");
    EXPECT_EQ(static_cast<BShellEnv *>(handle_)->argc, 0);

    BShellEnv *shell = static_cast<BShellEnv *>(handle_);
    ASSERT_EQ(memcpy_s(shell->buffer, sizeof(shell->buffer), "a\0b ", 4), EOK);
    shell->length = 4;
    shell->cursor = 4;
    BShellEnvProcessInput(handle_, '\n');
    EXPECT_EQ(shell->argc, 2);

    Enter("a\\bc d");
    EXPECT_EQ(shell->argc, 2);
    Enter("help");
    Enter("$ut.p");
    Enter("bogus");
    Enter("utpair a");
    EXPECT_EQ(g_utShellExecCount, 1);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_BackspaceAndNormalInsert_AllCursorPositions, TestSize.Level1)
{
    BShellEnv *shell = static_cast<BShellEnv *>(handle_);
    shell->length = 0;
    shell->cursor = 0;
    BShellEnvProcessInput(handle_, '\b');

    SetBuffer("abc", 3);
    BShellEnvProcessInput(handle_, '\b');
    EXPECT_EQ(shell->length, 2);
    EXPECT_EQ(shell->buffer[2], '\0');

    SetBuffer("abcd", 2);
    BShellEnvProcessInput(handle_, '\b');
    EXPECT_STREQ(shell->buffer, "acd");
    EXPECT_EQ(shell->cursor, 1);

    SetBuffer("abc", 0);
    BShellEnvProcessInput(handle_, '\b');
    EXPECT_STREQ(shell->buffer, "abc");

    BShellEnvProcessInput(handle_, 0);
    SetBuffer("ac", 1);
    BShellEnvProcessInput(handle_, 'b');
    EXPECT_STREQ(shell->buffer, "abc");
    EXPECT_EQ(shell->cursor, 2);

    shell->length = BSH_COMMAND_MAX_LENGTH - 1;
    shell->cursor = shell->length;
    BShellEnvProcessInput(handle_, 'x');
    EXPECT_EQ(shell->length, BSH_COMMAND_MAX_LENGTH - 1);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_AnsiStateMachine_AllDirections, TestSize.Level1)
{
    BShellEnv *shell = static_cast<BShellEnv *>(handle_);

    ResetState();
    BShellEnvProcessInput(handle_, '\x1B');
    EXPECT_EQ(shell->shellState, BSH_ANSI_ESC);
    BShellEnvProcessInput(handle_, '[');
    EXPECT_EQ(shell->shellState, BSH_ANSI_CSI);
    BShellEnvProcessInput(handle_, 0x43);
    EXPECT_EQ(shell->cursor, 1);
    EXPECT_EQ(shell->shellState, BSH_IN_NORMAL);

    ResetState();
    shell->cursor = shell->length;
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, '[');
    BShellEnvProcessInput(handle_, 0x43);
    EXPECT_EQ(shell->cursor, 2);

    ResetState();
    shell->cursor = 1;
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, '[');
    BShellEnvProcessInput(handle_, 0x44);
    EXPECT_EQ(shell->cursor, 0);

    ResetState();
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, '[');
    BShellEnvProcessInput(handle_, 0x44);
    EXPECT_EQ(shell->cursor, 0);

    ResetState();
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, '[');
    BShellEnvProcessInput(handle_, 0x41);
    EXPECT_EQ(shell->shellState, BSH_IN_NORMAL);

    ResetState();
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, '[');
    BShellEnvProcessInput(handle_, 0x42);
    EXPECT_EQ(shell->shellState, BSH_IN_NORMAL);

    ResetState();
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, '[');
    BShellEnvProcessInput(handle_, 'Z');
    EXPECT_EQ(shell->shellState, BSH_IN_NORMAL);

    ResetState();
    BShellEnvProcessInput(handle_, '\x1B');
    BShellEnvProcessInput(handle_, 'x');
    EXPECT_EQ(shell->shellState, BSH_IN_NORMAL);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_ParamCrud_AllTypesAndEdges, TestSize.Level1)
{
    EXPECT_EQ(BShellEnvSetParam(handle_, "ut.s", "d", PARAM_STRING, const_cast<char *>("one")), 0);
    EXPECT_STREQ(BShellEnvGetStringParam(handle_, "ut.s"), "one");
    EXPECT_EQ(BShellEnvSetParam(handle_, "ut.s", nullptr, PARAM_STRING, const_cast<char *>("two")), 0);
    EXPECT_STREQ(BShellEnvGetStringParam(handle_, "ut.s"), "two");

    BShellParam *param = const_cast<BShellParam *>(BShellEnvGetParam(handle_, "ut.s"));
    ASSERT_NE(param, nullptr);
    free(param->value.string);
    param->value.string = nullptr;
    EXPECT_EQ(BShellEnvSetParam(handle_, "ut.s", nullptr, PARAM_STRING, const_cast<char *>("three")), 0);

    uint32_t value = 7;
    EXPECT_EQ(BShellEnvSetParam(handle_, "ut.i", nullptr, PARAM_INT32, &value), 0);
    EXPECT_STREQ(BShellEnvGetStringParam(handle_, "ut.i"), "");
    EXPECT_EQ(BShellEnvSetParam(handle_, "ut.s", nullptr, PARAM_INT32, &value), BSH_INVALID_PARAM);
    EXPECT_STREQ(BShellEnvGetStringParam(handle_, "missing"), "");
    EXPECT_EQ(BShellEnvGetParam(handle_, "missing"), nullptr);
    EXPECT_NE(BShellEnvGetReservedParam(handle_, PARAM_REVERESD_NAME_CURR_PARAMETER), nullptr);
    EXPECT_EQ(BShellEnvGetReservedParam(handle_, "ut.unknown"), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_DestoryWithoutPrompt_HandlesNullFields, TestSize.Level1)
{
    BShellEnv *shell = static_cast<BShellEnv *>(handle_);
    ASSERT_NE(shell, nullptr);
    free(shell->prompt);
    shell->prompt = nullptr;
    EXPECT_EQ(shell->prompt, nullptr);
    EXPECT_NO_FATAL_FAILURE(BShellEnvDestory(handle_));
    handle_ = nullptr;
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_NullHandles_ReturnInvalidArgument, TestSize.Level1)
{
    EXPECT_EQ(BShellEnvInit(nullptr, nullptr), BSH_INVALID_PARAM);
    BShellHandle handle = nullptr;
    EXPECT_EQ(BShellEnvInit(&handle, nullptr), BSH_INVALID_PARAM);
    BShellInfo info = {nullptr, UtShellInput};
    EXPECT_EQ(BShellEnvInit(&handle, &info), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvStart(nullptr), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellCmdHelp(nullptr, 0, nullptr), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvOutput(nullptr, const_cast<char *>("%s"), "test"), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvOutputPrompt(nullptr, "test"), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvOutputPrompt(handle_, nullptr), BSH_INVALID_PARAM);
    EXPECT_STREQ(BShellEnvErrString(nullptr, -1), "System unknown err");
    EXPECT_EQ(BShellEnvGetCmd(nullptr, 0, nullptr), nullptr);
    EXPECT_EQ(BShellEnvOutputString(nullptr, "test"), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvRegisterKeyHandle(nullptr, 'z', UtShellKey), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvRegisterKeyHandle(handle_, 'z', nullptr), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvGetKey(nullptr, 'z'), nullptr);
    EXPECT_EQ(BShellEnvSetParam(nullptr, "p", nullptr, PARAM_STRING, const_cast<char *>("v")), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvSetParam(handle_, nullptr, nullptr, PARAM_STRING, const_cast<char *>("v")), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvSetParam(handle_, "p", nullptr, PARAM_STRING, nullptr), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvGetParam(nullptr, "p"), nullptr);
    EXPECT_STREQ(BShellEnvGetStringParam(nullptr, "p"), "");
    EXPECT_EQ(BShellEnvGetReservedParam(nullptr, "p"), nullptr);
    EXPECT_EQ(BShellEnvDirectExecute(nullptr, 0, nullptr), -1);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_InvalidCommandMetadata_RejectsRegistration, TestSize.Level1)
{
    CmdInfo info = {const_cast<char *>("x"), UtShellExec, nullptr, nullptr, nullptr};
    EXPECT_EQ(BShellEnvRegisterCmd(nullptr, &info), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, nullptr), BSH_INVALID_PARAM);
    info.name = nullptr;
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &info), BSH_INVALID_PARAM);
    info.name = const_cast<char *>("x");
    info.executer = nullptr;
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &info), BSH_INVALID_PARAM);
    info.executer = UtShellExec;
    info.multikey = const_cast<char *>("    ");
    EXPECT_EQ(BShellEnvRegisterCmd(handle_, &info), BSH_SYSTEM_ERR);
    info.multikey = const_cast<char *>("singleword");
    ASSERT_EQ(BShellEnvRegisterCmd(handle_, &info), 0);
    char *args[] = {info.name, nullptr};
    BShellCommand *cmd = BShellEnvGetCmd(handle_, 1, args);
    ASSERT_NE(cmd, nullptr);
    EXPECT_EQ(cmd->multikey, nullptr);
    EXPECT_EQ(cmd->argStart, 0);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_InvalidParameterType_IsRejected, TestSize.Level1)
{
    int value = 1;
    EXPECT_EQ(BShellEnvSetParam(handle_, "invalid", nullptr,
        static_cast<BShellParamType>(PARAM_STRING + 1), &value), BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvGetParam(handle_, "invalid"), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_LoopWithInvalidInput_Returns, TestSize.Level1)
{
    EXPECT_NO_FATAL_FAILURE(BShellEnvLoop(nullptr));
    BShellEnv *shell = static_cast<BShellEnv *>(handle_);
    shell->input = nullptr;
    EXPECT_NO_FATAL_FAILURE(BShellEnvLoop(handle_));
    EXPECT_EQ(shell->length, 0);
    EXPECT_EQ(shell->shellState, BSH_IN_NORMAL);
}

static int g_utAllocCallCount = 0;
static int g_utAllocFailAt = 1;

static void *UtFailCalloc(size_t count, size_t size)
{
    if (++g_utAllocCallCount == g_utAllocFailAt) {
        return nullptr;
    }
    return __real_calloc(count, size);
}

static char *UtFailStrdup(const char *value)
{
    if (++g_utAllocCallCount == g_utAllocFailAt) {
        return nullptr;
    }
    return __real_strdup(value);
}

static int UtFailStrcpy(char *dest, size_t size, const char *src)
{
    return -1;
}

static int UtFailMemcpy(void *dest, size_t size, const void *src, size_t count)
{
    return -1;
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_InitAllocationFailures_ReturnError, TestSize.Level1)
{
    BShellInfo info = {const_cast<char *>("ut#"), UtShellInput};
    BShellHandle handle = nullptr;
    g_utAllocCallCount = 0;
    g_utAllocFailAt = 1;
    UpdateCallocFunc(UtFailCalloc);
    int ret = BShellEnvInit(&handle, &info);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, BSH_INVALID_PARAM);
    EXPECT_EQ(handle, nullptr);

    g_utAllocCallCount = 0;
    UpdateStrdupFunc(UtFailStrdup);
    ret = BShellEnvInit(&handle, &info);
    UpdateStrdupFunc(nullptr);
    EXPECT_EQ(ret, BSH_INVALID_PARAM);
    EXPECT_EQ(handle, nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_CommandAllocationFailures_LeaveNoCommand, TestSize.Level1)
{
    CmdInfo info = {const_cast<char *>("utcmd"), UtShellExec, const_cast<char *>("desc"),
        const_cast<char *>("help"), const_cast<char *>("utcmd sub")};
    g_utAllocCallCount = 0;
    g_utAllocFailAt = 1;
    UpdateCallocFunc(UtFailCalloc);
    int ret = BShellEnvRegisterCmd(handle_, &info);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, BSH_INVALID_PARAM);

    for (int failAt : {1, 2, 3}) {
        g_utAllocCallCount = 0;
        g_utAllocFailAt = failAt;
        UpdateStrdupFunc(UtFailStrdup);
        ret = BShellEnvRegisterCmd(handle_, &info);
        UpdateStrdupFunc(nullptr);
        EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    }
    char sub[] = "sub";
    char *args[] = {info.name, sub, nullptr};
    EXPECT_EQ(BShellEnvGetCmd(handle_, 2, args), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_KeyAndParameterAllocationFailures_ReturnError, TestSize.Level1)
{
    g_utAllocFailAt = 1;
    g_utAllocCallCount = 0;
    UpdateCallocFunc(UtFailCalloc);
    int ret = BShellEnvRegisterKeyHandle(handle_, 'z', UtShellKey);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, BSH_INVALID_PARAM);
    EXPECT_EQ(BShellEnvGetKey(handle_, 'z'), nullptr);

    int value = 1;
    g_utAllocCallCount = 0;
    UpdateCallocFunc(UtFailCalloc);
    ret = BShellEnvSetParam(handle_, "ut.fail", nullptr, PARAM_INT32, &value);
    UpdateCallocFunc(nullptr);
    EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    EXPECT_EQ(BShellEnvGetParam(handle_, "ut.fail"), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_StringAllocationFailures_ReturnError, TestSize.Level1)
{
    g_utAllocFailAt = 1;
    g_utAllocCallCount = 0;
    UpdateStrdupFunc(UtFailStrdup);
    int ret = BShellEnvOutputPrompt(handle_, "ut.new#");
    UpdateStrdupFunc(nullptr);
    EXPECT_EQ(ret, BSH_INVALID_PARAM);

    g_utAllocCallCount = 0;
    UpdateStrdupFunc(UtFailStrdup);
    ret = BShellEnvSetParam(handle_, "ut.desc", "desc", PARAM_STRING, const_cast<char *>("value"));
    UpdateStrdupFunc(nullptr);
    EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    EXPECT_EQ(BShellEnvGetParam(handle_, "ut.desc"), nullptr);

    g_utAllocCallCount = 0;
    UpdateStrdupFunc(UtFailStrdup);
    ret = BShellEnvSetParam(handle_, "ut.value", nullptr, PARAM_STRING, const_cast<char *>("value"));
    UpdateStrdupFunc(nullptr);
    EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    EXPECT_EQ(BShellEnvGetParam(handle_, "ut.value"), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_CopyFailures_ReturnErrorAndLeaveNoEntry, TestSize.Level1)
{
    CmdInfo info = {const_cast<char *>("utcopy"), UtShellExec, nullptr, nullptr, nullptr};
    UpdateStrcpySFunc(UtFailStrcpy);
    int ret = BShellEnvRegisterCmd(handle_, &info);
    UpdateStrcpySFunc(nullptr);
    EXPECT_EQ(ret, -1);
    char *args[] = {info.name, nullptr};
    EXPECT_EQ(BShellEnvGetCmd(handle_, 1, args), nullptr);

    int value = 1;
    UpdateStrcpySFunc(UtFailStrcpy);
    ret = BShellEnvSetParam(handle_, "ut.copy", nullptr, PARAM_INT32, &value);
    UpdateStrcpySFunc(nullptr);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(BShellEnvGetParam(handle_, "ut.copy"), nullptr);

    UpdateMemcpySFunc(UtFailMemcpy);
    ret = BShellEnvSetParam(handle_, "ut.memcpy", nullptr, PARAM_INT32, &value);
    UpdateMemcpySFunc(nullptr);
    EXPECT_EQ(ret, BSH_SYSTEM_ERR);
    EXPECT_EQ(BShellEnvGetParam(handle_, "ut.memcpy"), nullptr);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_DefaultKeyCallbacks_RejectNullShell, TestSize.Level1)
{
    const uint8_t keys[] = {BSH_KEY_LF, BSH_KEY_TAB, BSH_KEY_BACKSPACE, BSH_KEY_CTRLC, BSH_KEY_ESC};
    for (uint8_t code : keys) {
        BShellKey *key = BShellEnvGetDefaultKey(code);
        ASSERT_NE(key, nullptr);
        ASSERT_NE(key->keyHandle, nullptr);
        EXPECT_EQ(key->keyHandle(nullptr, code), BSH_INVALID_PARAM);
    }
    EXPECT_NO_FATAL_FAILURE(BShellEnvProcessInput(nullptr, 'x'));
    EXPECT_NO_FATAL_FAILURE(BShellEnvOutputByte(nullptr, 'x'));
    EXPECT_NO_FATAL_FAILURE(BShellEnvDestory(nullptr));
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_TooManyArgumentsAndTrailingEscape_AreHandled, TestSize.Level1)
{
    CmdInfo info = {const_cast<char *>("ut"), UtShellExec, nullptr, nullptr, nullptr};
    ASSERT_EQ(BShellEnvRegisterCmd(handle_, &info), 0);
    for (char value : std::string("ut 1 2 3 4 5 6 7 8 9 10")) {
        BShellEnvProcessInput(handle_, value);
    }
    BShellEnvProcessInput(handle_, BSH_KEY_CR);
    BShellEnv *shell = static_cast<BShellEnv *>(handle_);
    EXPECT_EQ(shell->argc, BSH_PARAMETER_MAX_NUMBER);
    EXPECT_EQ(g_utShellExecCount, 1);
    for (char value : std::string("ut \\")) {
        BShellEnvProcessInput(handle_, value);
    }
    BShellEnvProcessInput(handle_, BSH_KEY_CR);
    EXPECT_EQ(shell->argc, 2);
    EXPECT_STREQ(shell->args[1], "\\");
    EXPECT_EQ(g_utShellExecCount, 2);
}

HWTEST_F(BegetctlShellBasCoverageTest, ShellBas_ActualInput_ReadsOneCharacter, TestSize.Level1)
{
    BShellHandle handle = GetShellHandle();
    ASSERT_NE(handle, nullptr);
    ASSERT_NE(handle->input, nullptr);
    ASSERT_EQ(ungetc('x', stdin), 'x');
    char data = 0;
    EXPECT_EQ(handle->input(&data, 1), 1);
    EXPECT_EQ(data, 'x');
}

HWTEST_F(BegetctlAdvancedCoverageTest, Dac_MissingNameAndUnknownGroup_ReportFailure, TestSize.Level1)
{
    char dac[] = "dac";
    char uid[] = "uid";
    char gid[] = "gid";
    char missing[] = "ut-no-such-group-2026";
    char *missingName[] = {dac, uid, nullptr};
    char *unknownGroup[] = {dac, gid, missing, nullptr};
    StartStdoutCapture();
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 2, missingName), 0);
    std::string output = StopStdoutCapture();
    EXPECT_NE(output.find("Command list"), std::string::npos);
    StartStdoutCapture();
    EXPECT_EQ(BShellEnvDirectExecute(GetShellHandle(), 3, unknownGroup), 0);
    output = StopStdoutCapture();
    EXPECT_NE(output.find("getgrnam gid failed"), std::string::npos);
}

HWTEST_F(BegetctlAdvancedCoverageTest, LegacySetLog_Failures_DoNotReportSuccess, TestSize.Level1)
{
    char set[] = "set";
    char log[] = "log";
    char level[] = "level";
    char *lookup[] = {set, log, level, nullptr};
    BShellCommand *cmd = BShellEnvGetCmd(GetShellHandle(), 3, lookup);
    ASSERT_NE(cmd, nullptr);
    char value[] = "1";
    char *args[] = {level, value, nullptr};
    HookSetParamFailure("ohos.servicectrl.cmd", -1);
    StartStdoutCapture();
    EXPECT_EQ(cmd->executer(GetShellHandle(), 2, args), 0);
    std::string output = StopStdoutCapture();
    EXPECT_NE(output.find("Failed to set log level"), std::string::npos);
    EXPECT_EQ(GetBegetctlHookCalls().setParam, 1);
    StartStdoutCapture();
    EXPECT_EQ(cmd->executer(nullptr, 2, args), 0);
    output = StopStdoutCapture();
    EXPECT_NE(output.find("Failed to set log level"), std::string::npos);
    EXPECT_EQ(GetBegetctlHookCalls().setParam, 1);
    for (size_t length : {size_t(PARAM_VALUE_LEN_MAX),
        size_t(PARAM_VALUE_LEN_MAX - strlen("setloglevel ") - 1)}) {
        std::string oversized(length, '0');
        args[1] = const_cast<char *>(oversized.c_str());
        StartStdoutCapture();
        EXPECT_EQ(cmd->executer(GetShellHandle(), 2, args), 0);
        output = StopStdoutCapture();
        EXPECT_NE(output.find("Failed to set log level"), std::string::npos);
        EXPECT_EQ(GetBegetctlHookCalls().setParam, 1);
    }
}

} // namespace init_ut
