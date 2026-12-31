/*
 * Copyright (c) 2021 Huawei Device Co., Ltd.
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

#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <sched.h>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include "init.h"
#include "init_cmds.h"
#include "init_service.h"
#include "init_service_manager.h"
#include "init_service_socket.h"
#include "param_stub.h"
#include "init_utils.h"
#include "securec.h"
#include "init_group_manager.h"
#include "trigger_manager.h"
#include "bootstage.h"
#include "init_hook.h"
#include "plugin_adapter.h"
#include "func_wrapper.h"
#include "init_module_engine.h"
#include "service_control_test.h"

const char *SERVICE_INFO_JSONSTR = "{"
    "\"services\":{"
    "   \"name\":\"test_service\","
    "   \"path\":[\"/data/init_ut/test_service\"],"
    "   \"importance\":-20,"
    "   \"uid\":\"system\","
    "   \"writepid\":[\"/dev/test_service\"],"
    "   \"console\":1,"
    "   \"caps\":[\"TEST_ERR\"],"
    "   \"gid\":[\"system\"],"
    "   \"period\":2,"
    "   \"env\":[{ "
    "      \"name\":\"test\","
    "      \"value\":\"xxxx\""
    "    }],"
    "   \"critical\":1,"
    "   \"jobs\" : {"
    "       \"pre-start\":\"test_service:pre-start\""
    "   }"
    "}"
"}";
const char *JOB_INFO_JSONSTR = "{"
    "\"jobs\": ["
    "   {"
    "       \"name\" : \"test_service:pre-start\","
    "       \"cmds\" : ["
    "           \"setparam test.test.prestartKey 1\""
    "       ]"
    "   }"
    "]"
"}";
const char *PRE_START_KEY = "test.test.prestartKey";
static void DoCmdByName(const char *name, const char *cmdContent)
{
    int cmdIndex = 0;
    (void)GetMatchCmd(name, &cmdIndex);
    DoCmdByIndex(cmdIndex, cmdContent, nullptr);
}

static void LoadJobs()
{
    cJSON *jobJson = cJSON_Parse(JOB_INFO_JSONSTR);
    INIT_ERROR_CHECK(jobJson != NULL, return, "Failed to loadJobs");
    ParseTriggerConfig(jobJson, nullptr, nullptr);
    cJSON_Delete(jobJson);
}

static int ServiceTestTriggerExe(const TriggerNode *trigger, const char *content, uint32_t size)
{
    INIT_ERROR_CHECK(trigger != NULL, return -1, "ParamWriteTriggerExe trigger is NULL");
    CommandNode *cmd = GetNextCmdNode((JobNode *)trigger, NULL);
    while (cmd != NULL) {
        DoCmdByIndex(cmd->cmdKeyIndex, cmd->content, &cmd->cfgContext);
        cmd = GetNextCmdNode((JobNode *)trigger, cmd);
    }
    return 0;
}

using namespace testing::ext;
using namespace std;

extern "C" {
    INIT_STATIC int GetCgroupPath(Service *service, char *buffer, uint32_t buffLen);
    INIT_STATIC void StartPrelinker(void);
    INIT_STATIC void PrelinkReady(void);
    void PrelinkService(const char *name);
    extern INIT_STATIC int g_prelinkMemfd;
    extern INIT_STATIC int g_prelinkerPid;
    extern int g_prelinkPrctlRet;
}

namespace init_ut {
namespace {
    constexpr int UT_CPU_PROBE_COUNT = 8;
}
class ServiceUnitTest : public testing::Test {
public:
    static void SetUpTestCase(void)
    {
        string svcPath = "/data/init_ut/test_service";
        auto fp = std::unique_ptr<FILE, decltype(&fclose)>(fopen(svcPath.c_str(), "wb"), fclose);
        if (fp == nullptr) {
            cout << "ServiceUnitTest open : " << svcPath << " failed." << errno << endl;
        }
        sync();
    }

    static void TearDownTestCase(void) {};
    void SetUp() {};
    void TearDown()
    {
        // Safety net: fork/waitpid fakes are set inside cases between ASSERTs;
        // a failed ASSERT would otherwise leak them to every later fixture.
        UpdateForkFunc(nullptr);
        UpdateWaitpidFunc(nullptr);
    };
};

HWTEST_F(ServiceUnitTest, case01, TestSize.Level1)
{
    cJSON* jobItem = cJSON_Parse(SERVICE_INFO_JSONSTR);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    Service *service = AddService("test_service");
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);

    LoadJobs();
    RegisterTriggerExec(TRIGGER_UNKNOW, ServiceTestTriggerExe);

    ret = ServiceStart(service, &service->pathArgs);
    EXPECT_EQ(ret, 0);

    char value[PARAM_VALUE_LEN_MAX] = {0};
    u_int32_t len = sizeof(value);
    ret = SystemGetParameter(PRE_START_KEY, value, &len);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(0, strcmp("1", value));

    ret = ServiceStop(service);
    EXPECT_EQ(ret, 0);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, case02, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service8\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\", \"shell\", \"root\"],\"caps\":[10, 4294967295, 10000],\"cpucore\":[1]}}";
    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    Service *service = AddService("test_service8");
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);

    int fds[1] = {-1}; // ServiceStop will release fds
    UpdaterServiceFds(service, fds, 1);
    service->attribute = SERVICE_ATTR_ONDEMAND;
    ret = ServiceStart(service, &service->pathArgs);
    EXPECT_EQ(ret, 0);
    CmdLines *cmdline = (CmdLines *)malloc(sizeof(CmdLines) + sizeof(CmdLine));
    ASSERT_NE(nullptr, cmdline);
    cmdline->cmdNum = 1;
    cmdline->cmds[0].cmdIndex = 0;
    service->restartArg = cmdline;
    ServiceSocket tmpSock = { .next = nullptr, .sockFd = 0 };
    ServiceSocket tmpSock1 = { .next = &tmpSock, .sockFd = 0 };
    service->socketCfg = &tmpSock1;
    ServiceReap(service);
    service->socketCfg = nullptr;
    service->attribute &= SERVICE_ATTR_NEED_RESTART;
    service->firstCrashTime = 0;
    ServiceReap(service);
    DoCmdByName("reset ", "test_service8");
    // reset again
    DoCmdByName("reset ", "test_service8");
    service->pid = 0xfffffff; // 0xfffffff is not exist pid
    service->attribute = SERVICE_ATTR_TIMERSTART;
    ret = ServiceStop(service);
    EXPECT_EQ(ret, 0);
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestServiceStartAbnormal, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"]}}";
    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    Service *service = AddService("test_service1");
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);

    ret = ServiceStart(service, &service->pathArgs);
    EXPECT_EQ(ret, 0);

    service->attribute &= SERVICE_ATTR_INVALID;
    ret = ServiceStart(service, &service->pathArgs);
    EXPECT_EQ(ret, 0);

    service->pid = -1;
    ret = ServiceStop(service);
    EXPECT_EQ(ret, 0);
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestServiceReap, TestSize.Level1)
{
    Service *service = AddService("test_service2");
    ASSERT_NE(nullptr, service);
    EXPECT_EQ(service->attribute, 0);
    service->attribute = SERVICE_ATTR_ONDEMAND;
    ServiceReap(service);
    service->attribute = 0;

    service->restartArg = (CmdLines *)calloc(1, sizeof(CmdLines));
    ASSERT_NE(nullptr, service->restartArg);
    ServiceReap(service);
    EXPECT_EQ(service->attribute, SERVICE_ATTR_TIMERSTART);

    const int crashCount = 241;
    service->crashCnt = crashCount;
    ServiceReap(service);
    EXPECT_EQ(service->attribute, SERVICE_ATTR_TIMERSTART);

    service->attribute |= SERVICE_ATTR_ONCE;
    ServiceReap(service);
    EXPECT_EQ(service->attribute, (SERVICE_ATTR_ONCE | SERVICE_ATTR_TIMERSTART));
    service->attribute = SERVICE_ATTR_CRITICAL;
    service->crashCount = 1;
    ServiceReap(service);
    ReleaseService(service);
}

HWTEST_F(ServiceUnitTest, TestServiceReapOther, TestSize.Level1)
{
    const char *serviceStr = "{\"services\":{\"name\":\"test_service4\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"onrestart\":[\"sleep 1\"],\"console\":1,\"writepid\":[\"/dev/test_service\"]}}";

    cJSON* jobItem = cJSON_Parse(serviceStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    Service *service = AddService("test_service4");
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);

    ServiceReap(service);
    EXPECT_NE(service->attribute, 0);

    service->attribute |= SERVICE_ATTR_CRITICAL;
    ServiceReap(service);
    EXPECT_NE(service->attribute, 0);

    service->attribute |= SERVICE_ATTR_NEED_STOP;
    ServiceReap(service);
    EXPECT_NE(service->attribute, 0);

    service->attribute |= SERVICE_ATTR_INVALID;
    ServiceReap(service);
    EXPECT_NE(service->attribute, 0);

    ret = ServiceStop(service);
    EXPECT_EQ(ret, 0);
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestServiceManagerRelease, TestSize.Level1)
{
    Service *service = nullptr;
    ReleaseService(service);
    EXPECT_TRUE(service == nullptr);
    service = AddService("test_service5");
    ASSERT_NE(nullptr, service);
    service->pathArgs.argv = (char **)malloc(sizeof(char *));
    ASSERT_NE(nullptr, service->pathArgs.argv);
    service->pathArgs.count = 1;
    const char *path = "/data/init_ut/test_service_release";
    service->pathArgs.argv[0] = strdup(path);

    service->writePidArgs.argv = (char **)malloc(sizeof(char *));
    ASSERT_NE(nullptr, service->writePidArgs.argv);
    service->writePidArgs.count = 1;
    service->writePidArgs.argv[0] = strdup(path);

    service->servPerm.caps = (unsigned int *)malloc(sizeof(unsigned int));
    ASSERT_NE(nullptr, service->servPerm.caps);
    service->servPerm.gIDArray = (gid_t *)malloc(sizeof(gid_t));
    ASSERT_NE(nullptr, service->servPerm.gIDArray);
    service->socketCfg = (ServiceSocket *)malloc(sizeof(ServiceSocket));
    ASSERT_NE(nullptr, service->socketCfg);
    service->socketCfg->sockFd = 0;
    service->socketCfg->next = nullptr;
    service->fileCfg = (ServiceFile *)malloc(sizeof(ServiceFile));
    ASSERT_NE(nullptr, service->fileCfg);
    service->fileCfg->fd = 0;
    service->fileCfg->next = nullptr;
    service->env = (ServiceEnv*)malloc(sizeof(ServiceEnv));
    ASSERT_NE(nullptr, service->env);
    int ret = strcpy_s(service->env->name, MAX_ENV_NAME, "test5");
    EXPECT_EQ(ret, EOK);
    ret = strcpy_s(service->env->value, MAX_ENV_VALUE, "xxxxx");
    EXPECT_EQ(ret, EOK);
    ReleaseService(service);
    service = nullptr;
}

HWTEST_F(ServiceUnitTest, TestServiceManagerGetService, TestSize.Level1)
{
    Service *service = GetServiceByPid(1);
    StopAllServices(1, nullptr, 0, nullptr);
    EXPECT_TRUE(service == nullptr);
    const char *jsonStr = "{\"services\":{\"name\":\"test_service2\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"], \"critical\":[1,2]}}";
    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    service = AddService("test_service2");
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_NE(ret, 0);
    cJSON_Delete(jobItem);
    const char *jsonStr1 = "{\"services\":{\"name\":\"test_service3\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"], \"critical\":[\"on\"]}}";
    jobItem = cJSON_Parse(jsonStr1);
    ASSERT_NE(nullptr, jobItem);
    serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    service = AddService("test_service3");
    ASSERT_NE(nullptr, service);
    ret = ParseOneService(serviceItem, service);
    EXPECT_NE(ret, 0);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestServiceRejectsCriticalAndOnDemand, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_critical_ondemand\","
        "\"path\":[\"/data/init_ut/test_service\"],\"uid\":\"root\",\"gid\":[\"system\"],"
        "\"critical\":[1,4,240],\"ondemand\":true}}";
    cJSON *jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    Service *service = AddService("test_critical_ondemand");
    ASSERT_NE(nullptr, service);

    EXPECT_NE(ParseOneService(serviceItem, service), 0);
    EXPECT_NE(service->attribute & SERVICE_ATTR_CRITICAL, 0);
    EXPECT_EQ(service->attribute & SERVICE_ATTR_ONDEMAND, 0);
    EXPECT_EQ(service->crashCount, 4);
    EXPECT_EQ(service->crashTime, 240);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

/**
* @tc.name: TestServiceBootEventHook
* @tc.desc: test bootevent module exec correct
* @tc.type: FUNC
* @tc.require: issueI5NTX4
* @tc.author:
*/
HWTEST_F(ServiceUnitTest, TestServiceBootEventHook, TestSize.Level1)
{
    const char *serviceStr = "{"
	    "\"services\": [{"
            "\"name\" : \"test-service\","
            "\"path\" : [\"/dev/test_service\"],"
            "\"start-mode\" : \"condition\","
            "\"writepid\":[\"/dev/test_service\"],"
            "\"bootevents\" : \"bootevent2\""
        "},{"
            "\"name\" : \"test-service\","
            "\"path\" : [\"/dev/test_service\"],"
            "\"start-mode\" : \"condition\","
            "\"writepid\":[\"/dev/test_service\"],"
            "\"bootevents\" : \"bootevent.bootevent2\""
        "},{"
            "\"name\" : \"test-service2\","
            "\"path\" : [\"/dev/test_service\"],"
            "\"console\":1,"
            "\"start-mode\" : \"boot\","
            "\"writepid\":[\"/dev/test_service\"],"
            "\"bootevents\" : [\"bootevent.bootevent1\", \"bootevent.bootevent2\"]"
        "}]"
    "}";

    SERVICE_INFO_CTX serviceInfoContext;
    serviceInfoContext.serviceName = "test-service2";
    serviceInfoContext.reserved = "bootevent";
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, nullptr, nullptr);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_DUMP, (void *)(&serviceInfoContext), nullptr);
    cJSON *fileRoot = cJSON_Parse(serviceStr);
    ASSERT_NE(nullptr, fileRoot);
    ConfigContext context = { INIT_CONTEXT_MAIN };
    ParseAllServices(fileRoot, &context);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_FORK_BEFORE, (void *)(&serviceInfoContext), nullptr);
    serviceInfoContext.reserved = nullptr;
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_FORK_BEFORE, (void *)(&serviceInfoContext), nullptr);
    const char *initBootevent[] = {"init", "test"};
    PluginExecCmd("bootevent", ARRAY_LENGTH(initBootevent), initBootevent);
    const char *initBooteventDup[] = {"init", "test"};
    PluginExecCmd("bootevent", ARRAY_LENGTH(initBooteventDup), initBooteventDup);
    const char *initBooteventErr[] = {"init"};
    PluginExecCmd("bootevent", ARRAY_LENGTH(initBooteventErr), initBooteventErr);
    SystemWriteParam("bootevent.bootevent1", "true");
    SystemWriteParam("bootevent.bootevent2", "true");
    SystemWriteParam("bootevent.bootevent2", "true");
    SystemWriteParam("persist.init.bootevent.enable", "false");
    HookMgrExecute(GetBootStageHookMgr(), INIT_POST_PERSIST_PARAM_LOAD, nullptr, nullptr);
    cJSON_Delete(fileRoot);
}

HWTEST_F(ServiceUnitTest, TestSetServiceContent, TestSize.Level1)
{
    int ret = WatchConsoleDevice(nullptr);
    EXPECT_EQ(ret, -1);
    Service service;
    (void)WatchConsoleDevice(&service);
    int fd = open("/dev/console", O_RDWR);
    if (fd >= 0) {
        (void)write(fd, "0", 1);
        (void)close(fd);
    }
    PluginExecCmdByName("setServiceContent", "netmanager");
    StopServiceByName("netmanager");
}

HWTEST_F(ServiceUnitTest, TestServiceExec, TestSize.Level1)
{
    Service *service = AddService("test_service7");
    ASSERT_NE(nullptr, service);

    service->pathArgs.argv = (char **)malloc(sizeof(char *));
    ASSERT_NE(service->pathArgs.argv, nullptr);
    service->pathArgs.count = 1;
    const char *path = "/data/init_ut/test_service_release";
    service->pathArgs.argv[0] = strdup(path);
    service->importance = 20;
    service->servPerm.gIDCnt = -1;
    service->servPerm.uID = 0;
    unsigned int *caps = (unsigned int *)calloc(1, sizeof(unsigned int) * 1);
    ASSERT_NE(nullptr, caps);
    caps[0] = FULL_CAP;
    service->servPerm.caps = caps;
    service->servPerm.capsCnt = 1;
    IsEnableSandbox();
    EnterServiceSandbox(service);
    int ret = ServiceExec(service, &service->pathArgs);
    EXPECT_EQ(ret, 0);

    const int invalidImportantValue = 20;
    ret = SetImportantValue(service, "", invalidImportantValue, 1);
    EXPECT_EQ(ret, -1);
    ReleaseService(service);
}

/**
 * @brief PrelinkService 分支覆盖
 *
 */
HWTEST_F(ServiceUnitTest, TestPrelinkService_001, TestSize.Level1)
{
    /* Arrangement */
    int bakPrelinkMemfd = g_prelinkMemfd;
    g_prelinkMemfd = -1;
    PrelinkService("foundation");

    g_prelinkMemfd = 1;
    PrelinkService("foundation");

    GetenvFunc getenvFunc = [](const char *name) -> char * { return NULL; };
    GetuidFunc getuidFunc = []() -> uid_t {
        return -1;
    };
    UpdateGetenvFunc(getenvFunc);
    UpdateGetuidFunc(getuidFunc);
    FcntlFunc fcntlFunc = [](int fd, int flag, unsigned long arg) -> int {
        return -1;
    };
    UpdateFcntlFunc(fcntlFunc, -1);
    PrelinkService("test_service");

    FcntlFunc fcntlFunc2 = [](int fd, int flag, unsigned long arg) -> int {
        return 0;
    };

    g_prelinkPrctlRet = -1;
    UpdateFcntlFunc(fcntlFunc2, -1);
    PrelinkService("test_service");

    g_prelinkPrctlRet = 0;
    PrelinkService("test_service");

    UpdateFcntlFunc(NULL, -1);
    UpdateGetuidFunc(NULL);
    UpdateGetenvFunc(NULL);
    EXPECT_NE(g_prelinkMemfd, 0);

    g_prelinkMemfd = bakPrelinkMemfd;
}

/**
 * @brief StartPrelinker 分支覆盖
 *
 */
HWTEST_F(ServiceUnitTest, TestStartPrelinker_001, TestSize.Level1)
{
    CloseFunc closeFunc = [](int fd) -> int { return 0; };
    UpdateCloseFunc(closeFunc);

    MemfdCreateFunc memfdCreateFunc = [](const char *name, unsigned flags) -> int {
        return -1;
    };
    UpdateMemfdCreateFunc(memfdCreateFunc);
    StartPrelinker();

    MemfdCreateFunc memfdCreateFunc2 = [](const char *name, unsigned flags) -> int {
        return 1;
    };
    UpdateMemfdCreateFunc(memfdCreateFunc2);
    ForkFunc forkFunc = []() -> pid_t {
        return -1;
    };
    UpdateForkFunc(forkFunc);
    StartPrelinker();

    UpdateForkFunc(NULL);
    g_prelinkPrctlRet = -1;
    StartPrelinker();

    g_prelinkPrctlRet = 0;
    FcntlFunc fcntlFunc = [](int fd, int flag, unsigned long arg) -> int {
        return -1;
    };
    UpdateFcntlFunc(fcntlFunc, -1);
    StartPrelinker();

    FcntlFunc fcntlFunc2 = [](int fd, int flag, unsigned long arg) -> int {
        return 0;
    };
    UpdateFcntlFunc(fcntlFunc2, -1);
    StartPrelinker();

    UpdateCloseFunc(NULL);
    UpdateForkFunc(NULL);
    UpdateMemfdCreateFunc(NULL);
    UpdateFcntlFunc(NULL, -1);
    EXPECT_NE(g_prelinkerPid, 0);
}

/**
 * @brief PrelinkReady 分支覆盖
 *
 */
HWTEST_F(ServiceUnitTest, TestPrelinkReady_001, TestSize.Level1)
{
    CloseFunc closeFunc = [](int fd) -> int { return 0; };
    UpdateCloseFunc(closeFunc);

    int bakPrelinkerPid = g_prelinkerPid;
    int bakPrelinkMemfd = g_prelinkMemfd;
    g_prelinkMemfd = -1;
    PrelinkReady();
    g_prelinkMemfd = 1;
    g_prelinkerPid = -1;
    PrelinkReady();

    g_prelinkerPid = 1;
    WaitpidFunc waitpidFunc = [](pid_t pid, int *status, int options) -> pid_t {
        return -1;
    };
    UpdateWaitpidFunc(waitpidFunc);
    g_prelinkMemfd = 1;
    PrelinkReady();

    WaitpidFunc waitpidFunc2 = [](pid_t pid, int *status, int options) -> pid_t {
        *status = 0xff00;
        return 0;
    };
    UpdateWaitpidFunc(waitpidFunc2);
    g_prelinkMemfd = 1;
    g_prelinkerPid = 1;
    PrelinkReady();

    WaitpidFunc waitpidFunc3 = [](pid_t pid, int *status, int options) -> pid_t {
        *status = 0;
        return 0;
    };
    UpdateWaitpidFunc(waitpidFunc3);
    g_prelinkMemfd = 1;
    g_prelinkerPid = 1;
    PrelinkReady();

    WriteParam("const.startup.prelink.enable", "true", NULL, LOAD_PARAM_NORMAL);
    FcntlFunc fcntlFunc = [](int fd, int flag, unsigned long arg) -> int {
        return -1;
    };
    UpdateFcntlFunc(fcntlFunc, -1);
    g_prelinkMemfd = 1;
    g_prelinkerPid = 1;
    PrelinkReady();

    FcntlFunc fcntlFunc2 = [](int fd, int flag, unsigned long arg) -> int {
        return 0;
    };
    UpdateFcntlFunc(fcntlFunc2, -1);
    PreadFunc preadFunc = [](int fd, void* const buf, size_t count, off_t offset) -> ssize_t {
        return -1;
    };
    UpdatePreadFunc(preadFunc);
    g_prelinkMemfd = 1;
    g_prelinkerPid = 1;
    PrelinkReady();

    PreadFunc preadFunc2 = [](int fd, void* const buf, size_t count, off_t offset) -> ssize_t {
        return 0;
    };
    UpdatePreadFunc(preadFunc2);
    g_prelinkMemfd = 1;
    g_prelinkerPid = 1;
    PrelinkReady();
    EXPECT_EQ(g_prelinkMemfd, 1);

    UpdateCloseFunc(NULL);
    UpdateFcntlFunc(NULL, -1);
    UpdatePreadFunc(NULL);
    UpdateWaitpidFunc(NULL);
    g_prelinkerPid = bakPrelinkerPid;
    g_prelinkMemfd = bakPrelinkMemfd;
}

HWTEST_F(ServiceUnitTest, TestServiceCGroup1, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"]}}";
    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(service->isCgroupEnabled, false);
    EXPECT_EQ(ret, 0);

    char path[PATH_MAX] = {};
    ret = GetCgroupPath(service, path, sizeof(path));
    ASSERT_EQ(ret, 0);
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestServiceCGroup2, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/data/init_ut/test_service\"],"
    "\"importance\":-20,\"uid\":\"system\",\"cgroup\":true,\"writepid\":[\"/dev/test_service\"],\"console\":1,"
    "\"gid\":[\"system\"],\"caps\":[\"\"]}}";
    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(service->isCgroupEnabled, true);
    EXPECT_EQ(ret, 0);

    ret = ServiceStart(service, &service->pathArgs);
    EXPECT_EQ(ret, 0);

    char path[PATH_MAX] = {};
    ret = GetCgroupPath(service, path, sizeof(path));
    ASSERT_EQ(ret, 0);
    ret = strcat_s(path, sizeof(path), "cgroup.procs");
    EXPECT_EQ(ret, 0);

    ret = ServiceStop(service);
    EXPECT_EQ(ret, 0);
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestKernelPermAllRight, TestSize.Level0)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/system/bin/sa_main\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"],\"kernel_permission\":{\"ohos.filesystem.dfs\":345,"
        "\"ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY\":true}}}";
    const char *kernelPermStr = "{\"encaps\":{\"ohos.encaps.count\":2,\"ohos.filesystem.dfs\":345,"
                            "\"ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY\":true}}";
    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    if (ret != 0) {
        ReleaseService(service);
        cJSON_Delete(jobItem);
        return;
    }
    ret = strcmp(service->kernelPerms, kernelPermStr);
    EXPECT_EQ(ret, 0);

    SERVICE_INFO_CTX context;
    context.serviceName = service->name;
    context.reserved = (const char*)service->pathArgs.argv[0];
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, nullptr, nullptr);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_SET_PERMS_BEFORE, (void *)(&context), NULL);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestKernelPermValueNotSupport, TestSize.Level0)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/system/bin/sa_main\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"],\"kernel_permission\":{\"ohos.filesystem.dfs\":[345,678],"
        "\"ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY\":true}}}";

    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    EXPECT_TRUE(service->kernelPerms == nullptr);

    SERVICE_INFO_CTX context;
    context.serviceName = service->name;
    context.reserved = (const char*)service->pathArgs.argv[0];
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, nullptr, nullptr);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_SET_PERMS_BEFORE, (void *)(&context), NULL);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestKernelPermNotSa, TestSize.Level0)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/system/bin\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"],\"kernel_permission\":{\"ohos.filesystem.dfs\":[345,678],"
        "\"ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY\":true}}}";

    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    EXPECT_TRUE(service->kernelPerms == nullptr);

    SERVICE_INFO_CTX context;
    context.serviceName = service->name;
    context.reserved = (const char*)service->pathArgs.argv[0];
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, nullptr, nullptr);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_SET_PERMS_BEFORE, (void *)(&context), NULL);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestKernelPermPermissionError, TestSize.Level0)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/system/bin/sa_main\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"],\"kernel_permission\":{\"ohos.filesystem.dfsxxx\":1,"
        "\"ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY\":true}}}";

    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    EXPECT_TRUE(service->kernelPerms != nullptr);

    SERVICE_INFO_CTX context;
    context.serviceName = service->name;
    context.reserved = (const char*)service->pathArgs.argv[0];
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, nullptr, nullptr);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_SET_PERMS_BEFORE, (void *)(&context), NULL);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestKernelPermServiceNameError, TestSize.Level0)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_service1\",\"path\":[\"/system/bin/sa_main\"],"
        "\"importance\":-20,\"uid\":\"system\",\"writepid\":[\"/dev/test_service\"],\"console\":1,"
        "\"gid\":[\"system\"],\"caps\":[\"\"],\"kernel_permission\":{\"ohos.filesystem.dfs\":1,"
        "\"ohos.permission.kernel.ALLOW_WRITABLE_CODE_MEMORY\":true}}}";

    cJSON* jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(nullptr, jobItem);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(nullptr, serviceItem);
    const char serviceName[] = "test_service1";
    Service *service = AddService(serviceName);
    ASSERT_NE(nullptr, service);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    EXPECT_TRUE(service->kernelPerms != nullptr);

    SERVICE_INFO_CTX context;
    context.serviceName = "wrongServiceName";
    context.reserved = (const char*)service->pathArgs.argv[0];
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, nullptr, nullptr);
    (void)HookMgrExecute(GetBootStageHookMgr(), INIT_SERVICE_SET_PERMS_BEFORE, (void *)(&context), NULL);

    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestGetKillServiceSig, TestSize.Level0)
{
    int sig = GetKillServiceSig("appspawn");
    EXPECT_EQ(sig, SIGTERM);

    sig = GetKillServiceSig("nwebspawn");
    EXPECT_EQ(sig, SIGTERM);

    sig = GetKillServiceSig("appspawndf");
    EXPECT_EQ(sig, SIGTERM);

    sig = GetKillServiceSig("normal_service");
    EXPECT_EQ(sig, SIGKILL);
}

namespace {
constexpr const char *ONDEMAND_TEST_NAME = "test_sa_ondemand";
constexpr const char *ONDEMAND_TEST_PATH = "/data/init_ut/ondemand_test_service";
constexpr int MOCK_FORK_BASE_PID = 31000;
constexpr int MOCK_HIGH_PRIORITY_FD = 7; // Fake fd returned by the open() mock.
constexpr mode_t TEST_DIR_MODE = 0755;
int g_onDemandForkCount = 0;
bool g_onDemandForkFailure = false;
int g_onDemandSendCount = 0;
std::string g_onDemandParamName;
std::string g_onDemandParamValue;

pid_t OnDemandFork()
{
    ++g_onDemandForkCount;
    return g_onDemandForkFailure ? -1 : MOCK_FORK_BASE_PID + g_onDemandForkCount;
}

int CaptureOnDemandParameter(const char *name, const char *value)
{
    ++g_onDemandSendCount;
    g_onDemandParamName = name;
    g_onDemandParamValue = value;
    return 0;
}
} // namespace

class OnDemandServiceTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
        ASSERT_TRUE(mkdir("/data/init_ut", TEST_DIR_MODE) == 0 || errno == EEXIST);
        FILE *file = fopen(ONDEMAND_TEST_PATH, "w");
        ASSERT_NE(file, nullptr);
        EXPECT_EQ(fclose(file), 0);
    }

    static void TearDownTestCase()
    {
        unlink(ONDEMAND_TEST_PATH);
    }

    void SetUp() override
    {
        g_onDemandForkCount = 0;
        g_onDemandForkFailure = false;
        g_onDemandSendCount = 0;
        g_onDemandParamName.clear();
        g_onDemandParamValue.clear();
        UpdateForkFunc(OnDemandFork);
        const char *json = "{\"name\":\"test_sa_ondemand\","
            "\"path\":[\"/data/init_ut/ondemand_test_service\",\"default\"],"
            "\"uid\":\"system\",\"gid\":[\"system\"]}";
        cJSON *item = cJSON_Parse(json);
        ASSERT_NE(item, nullptr);
        service_ = AddService(ONDEMAND_TEST_NAME);
        if (service_ == nullptr) {
            cJSON_Delete(item);
            FAIL() << "AddService failed";
        }
        int ret = ParseOneService(item, service_);
        cJSON_Delete(item);
        ASSERT_EQ(ret, 0);
        service_->attribute = SERVICE_ATTR_ONDEMAND;
        service_->pid = -1;
    }

    void TearDown() override
    {
        TestSetServiceControlParamFunc(nullptr);
        UpdateForkFunc(nullptr);
        // Fork is mocked: do not stop or reap a real process.
        ReleaseService(service_);
        service_ = nullptr;
    }

protected:
    Service *service_ = nullptr;
};

HWTEST_F(OnDemandServiceTest, RequestBeforeReap, TestSize.Level1)
{
    service_->pid = 1234; // Old PID still recorded; no real child is created.
    DoCmdByName("start_ondemand ", ONDEMAND_TEST_NAME);
    EXPECT_EQ(service_->pid, 1234);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_NE(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);

    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->pid, 31001);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
}

HWTEST_F(OnDemandServiceTest, RequestAfterReap, TestSize.Level1)
{
    service_->pid = 1234;
    ServiceReap(service_);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(g_onDemandForkCount, 0);

    DoCmdByName("start_ondemand ", ONDEMAND_TEST_NAME);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->pid, 31001);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
}

HWTEST_F(OnDemandServiceTest, ExtraArguments, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CaptureOnDemandParameter);
    const char *args[] = {"event", "payload"};
    EXPECT_EQ(ServiceControlWithExtra(ONDEMAND_TEST_NAME, START_ONDEMAND, args, 2), 0);
    EXPECT_EQ(g_onDemandParamName, "ohos.ctl.start_ondemand");
    EXPECT_EQ(g_onDemandParamValue, "test_sa_ondemand|event|payload");
    EXPECT_EQ(g_onDemandSendCount, 1);
    TestSetServiceControlParamFunc(nullptr);

    service_->pid = 1234;
    DoCmdByName("start_ondemand ", g_onDemandParamValue.c_str());
    EXPECT_NE(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    EXPECT_STREQ(service_->onDemandArgs.argv[0], ONDEMAND_TEST_PATH);
    EXPECT_STREQ(service_->onDemandArgs.argv[1], "default");
    EXPECT_STREQ(service_->onDemandArgs.argv[2], "event");
    EXPECT_STREQ(service_->onDemandArgs.argv[3], "payload");
    EXPECT_EQ(service_->onDemandArgs.argv[4], nullptr);
    EXPECT_STREQ(service_->pathArgs.argv[1], "default");
    EXPECT_EQ(g_onDemandForkCount, 0);
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_STREQ(service_->pathArgs.argv[1], "default");
}

HWTEST_F(OnDemandServiceTest, ImmediateExtraArguments, TestSize.Level1)
{
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event|payload");
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_STREQ(service_->pathArgs.argv[1], "default");
}

HWTEST_F(OnDemandServiceTest, DeferredArgumentsAreUsed, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    // An invalid executable in the pending vector must prevent fork. If Reap
    // incorrectly uses the valid configuration vector, the fork count becomes 1.
    char *invalidPath = strdup("/nonexistent/init_ondemand_test");
    ASSERT_NE(invalidPath, nullptr);
    free(service_->onDemandArgs.argv[0]);
    service_->onDemandArgs.argv[0] = invalidPath;
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->onDemandArgs.count, 0);
    EXPECT_STREQ(service_->pathArgs.argv[0], ONDEMAND_TEST_PATH);
}

HWTEST_F(OnDemandServiceTest, LatestRequestWins, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|first");
    DoCmdByName("start_ondemand ", "test_sa_ondemand|second");
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    EXPECT_STREQ(service_->onDemandArgs.argv[1], "default");
    EXPECT_STREQ(service_->onDemandArgs.argv[2], "second");
    EXPECT_EQ(service_->onDemandArgs.argv[3], nullptr);
    EXPECT_EQ(g_onDemandForkCount, 0);
    DoCmdByName("start_ondemand ", ONDEMAND_TEST_NAME);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->onDemandArgs.count, 0);
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_STREQ(service_->pathArgs.argv[1], "default");
}

HWTEST_F(OnDemandServiceTest, OrdinaryStartUnchanged, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CaptureOnDemandParameter);
    const char *args[] = {"event"};
    EXPECT_EQ(ServiceControlWithExtra(ONDEMAND_TEST_NAME, START, args, 1), 0);
    EXPECT_EQ(g_onDemandParamName, "ohos.ctl.start");
    EXPECT_EQ(g_onDemandParamValue, "test_sa_ondemand|event");
    EXPECT_EQ(ServiceControl(ONDEMAND_TEST_NAME, START_ONDEMAND), 0);
    EXPECT_EQ(g_onDemandParamName, "ohos.ctl.start_ondemand");
    EXPECT_EQ(g_onDemandParamValue, ONDEMAND_TEST_NAME);
    TestSetServiceControlParamFunc(nullptr);

    service_->pid = 1234;
    DoCmdByName("start ", ONDEMAND_TEST_NAME);
    EXPECT_EQ(service_->pid, 1234);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
}

HWTEST_F(OnDemandServiceTest, NoRequestNoRestart, TestSize.Level1)
{
    service_->pid = 1234;
    ServiceReap(service_);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
}

HWTEST_F(OnDemandServiceTest, StopCancelsRequest, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    service_->pid = -1; // Exercise cancellation without sending any process signal.
    EXPECT_EQ(ServiceStop(service_), 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 0);
}

HWTEST_F(OnDemandServiceTest, TermCancelsRequest, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    service_->pid = -1;
    EXPECT_EQ(ServiceTerm(service_), 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 0);
}

HWTEST_F(OnDemandServiceTest, InvalidClientArguments, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CaptureOnDemandParameter);
    const char *args[] = {nullptr};
    EXPECT_EQ(ServiceControl(nullptr, START_ONDEMAND), -1);
    EXPECT_EQ(ServiceControlWithExtra(ONDEMAND_TEST_NAME, START_ONDEMAND, args, 1), -1);
    EXPECT_EQ(g_onDemandSendCount, 0);
}

HWTEST_F(OnDemandServiceTest, OnceWithoutRequestDoesNotRestart, TestSize.Level1)
{
    service_->pid = MOCK_FORK_BASE_PID;
    service_->attribute |= SERVICE_ATTR_ONCE;

    ServiceReap(service_);

    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
}

HWTEST_F(OnDemandServiceTest, OnceWithPendingRequestRestarts, TestSize.Level1)
{
    service_->pid = MOCK_FORK_BASE_PID;
    service_->attribute |= SERVICE_ATTR_ONCE;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");

    ServiceReap(service_);

    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->pid, MOCK_FORK_BASE_PID + 1);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->onDemandArgs.count, 0);
}

HWTEST_F(OnDemandServiceTest, EarlyReturnReleasesArguments, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    service_->attribute |= SERVICE_ATTR_INVALID;
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->onDemandArgs.count, 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
}

HWTEST_F(OnDemandServiceTest, ImmediateInvalidServiceClearsRestart, TestSize.Level1)
{
    service_->attribute |= SERVICE_ATTR_INVALID | SERVICE_ATTR_NEED_RESTART;
    DoCmdByName("start_ondemand ", ONDEMAND_TEST_NAME);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
}

HWTEST_F(OnDemandServiceTest, ImmediateEmptyPathClearsRestart, TestSize.Level1)
{
    int savedCount = service_->pathArgs.count;
    service_->pathArgs.count = 0;
    service_->attribute |= SERVICE_ATTR_NEED_RESTART;
    DoCmdByName("start_ondemand ", ONDEMAND_TEST_NAME);
    service_->pathArgs.count = savedCount; // Restore ownership for TearDown.
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
}

HWTEST_F(OnDemandServiceTest, TimerReapClearsPendingRequest, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    service_->attribute |= SERVICE_ATTR_TIMERSTART;
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->onDemandArgs.count, 0);
    service_->attribute &= ~SERVICE_ATTR_TIMERSTART;
}

HWTEST_F(OnDemandServiceTest, StopFlagReapClearsPendingRequest, TestSize.Level1)
{
    service_->pid = 1234;
    service_->attribute |= SERVICE_ATTR_NEED_STOP;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
    EXPECT_EQ(service_->onDemandArgs.count, 0);
}

HWTEST_F(OnDemandServiceTest, ForkFailureClearsArguments, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    g_onDemandForkFailure = true;
    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);
}

HWTEST_F(OnDemandServiceTest, ParamToCommandChain, TestSize.Level1)
{
    ServiceCtrlInfo *ctrlInfo = nullptr;
    int ret = GetServiceCtrlInfo("ohos.ctl.start_ondemand", ONDEMAND_TEST_NAME, &ctrlInfo);
    ASSERT_EQ(ret, 0);
    ASSERT_NE(ctrlInfo, nullptr);
    EXPECT_STREQ(ctrlInfo->cmdName, "start_ondemand ");
    EXPECT_NE(ctrlInfo->ctrlParam, 0);

    int cmdIndex = -1;
    const char *matchName = GetMatchCmd(ctrlInfo->cmdName, &cmdIndex);
    EXPECT_NE(matchName, nullptr);
    EXPECT_STREQ(matchName, "start_ondemand ");
    EXPECT_GE(cmdIndex, 0);

    const char *serviceArg = ctrlInfo->realKey + ctrlInfo->valueOffset;
    EXPECT_STREQ(serviceArg, ONDEMAND_TEST_NAME);

    service_->pid = -1;
    DoCmdByIndex(cmdIndex, serviceArg, nullptr);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->pid, 31001);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);

    free(ctrlInfo);
}

HWTEST_F(OnDemandServiceTest, ParamChainRequestBeforeReap, TestSize.Level1)
{
    ServiceCtrlInfo *ctrlInfo = nullptr;
    int ret = GetServiceCtrlInfo("ohos.ctl.start_ondemand", ONDEMAND_TEST_NAME, &ctrlInfo);
    ASSERT_EQ(ret, 0);
    ASSERT_NE(ctrlInfo, nullptr);

    int cmdIndex = -1;
    (void)GetMatchCmd(ctrlInfo->cmdName, &cmdIndex);
    const char *serviceArg = ctrlInfo->realKey + ctrlInfo->valueOffset;

    service_->pid = 1234;
    DoCmdByIndex(cmdIndex, serviceArg, nullptr);
    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_NE(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);

    ServiceReap(service_);
    EXPECT_EQ(g_onDemandForkCount, 1);
    EXPECT_EQ(service_->pid, 31001);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_NEED_RESTART, 0);
    EXPECT_EQ(service_->onDemandArgs.argv, nullptr);

    free(ctrlInfo);
}

HWTEST_F(OnDemandServiceTest, NonOndemandServiceRejected, TestSize.Level1)
{
    service_->pid = 1234;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|event");
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    uint32_t savedAttr = service_->attribute;

    service_->attribute &= ~SERVICE_ATTR_ONDEMAND;
    DoCmdByName("start_ondemand ", "test_sa_ondemand|newarg");
    service_->attribute |= SERVICE_ATTR_ONDEMAND;

    EXPECT_EQ(g_onDemandForkCount, 0);
    EXPECT_EQ(service_->pid, 1234);
    EXPECT_EQ(service_->attribute, savedAttr);
    ASSERT_NE(service_->onDemandArgs.argv, nullptr);
    EXPECT_STREQ(service_->onDemandArgs.argv[0], ONDEMAND_TEST_PATH);
    EXPECT_STREQ(service_->onDemandArgs.argv[1], "default");
    EXPECT_STREQ(service_->onDemandArgs.argv[2], "event");
}


namespace {
constexpr const char *PERSISTENT_TEST_NAME = "test_persistent_service";
constexpr const char *PERSISTENT_TEST_PATH = "/data/init_ut/persistent_test_service";
int g_persistentForkCount = 0;
bool g_persistentForkFailure = false;
int g_persistentParamCount = 0;
int g_persistentParamResult = 0;
std::string g_persistentParamName;
std::string g_persistentParamValue;
int g_persistentStrdupCount = 0;
int g_persistentStrdupFailAt = 0;
bool g_persistentCallocFailure = false;

pid_t PersistentFork()
{
    ++g_persistentForkCount;
    return g_persistentForkFailure ? -1 : MOCK_FORK_BASE_PID + g_persistentForkCount;
}

int CapturePersistentParameter(const char *name, const char *value)
{
    ++g_persistentParamCount;
    g_persistentParamName = name;
    g_persistentParamValue = value;
    return g_persistentParamResult;
}

char *PersistentStrdup(const char *value)
{
    ++g_persistentStrdupCount;
    if (g_persistentStrdupFailAt > 0 && g_persistentStrdupCount == g_persistentStrdupFailAt) {
        errno = ENOMEM;
        return nullptr;
    }
    return __real_strdup(value);
}

void *PersistentCalloc(size_t count, size_t size)
{
    if (g_persistentCallocFailure) {
        errno = ENOMEM;
        return nullptr;
    }
    return __real_calloc(count, size);
}
} // namespace

class PersistentServiceTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
        ASSERT_TRUE(mkdir("/data/init_ut", TEST_DIR_MODE) == 0 || errno == EEXIST);
        FILE *file = fopen(PERSISTENT_TEST_PATH, "w");
        ASSERT_NE(file, nullptr);
        EXPECT_EQ(fclose(file), 0);
    }

    static void TearDownTestCase()
    {
        unlink(PERSISTENT_TEST_PATH);
    }

    void SetUp() override
    {
        g_persistentForkCount = 0;
        g_persistentForkFailure = false;
        g_persistentParamCount = 0;
        g_persistentParamResult = 0;
        g_persistentParamName.clear();
        g_persistentParamValue.clear();
        g_persistentStrdupCount = 0;
        g_persistentStrdupFailAt = 0;
        g_persistentCallocFailure = false;
        service_ = AddService(PERSISTENT_TEST_NAME);
        ASSERT_NE(service_, nullptr);
        ASSERT_EQ(ParseConfig("false"), 0);
        service_->pid = -1;
        UpdateForkFunc(PersistentFork);
    }

    void TearDown() override
    {
        UpdateForkFunc(nullptr);
        UpdateStrdupFunc(nullptr);
        UpdateCallocFunc(nullptr);
        TestSetServiceControlParamFunc(nullptr);
        ReleaseService(service_);
        service_ = nullptr;
    }

protected:
    int ParseConfig(const char *classification)
    {
        std::string json = std::string("{\"name\":\"") + PERSISTENT_TEST_NAME +
            "\",\"path\":[\"" + PERSISTENT_TEST_PATH + "\",\"default\"],"
            "\"uid\":\"system\",\"gid\":[\"system\"]";
        if (classification != nullptr) {
            json += std::string(",\"ondemand\":") + classification;
        }
        json += "}";
        cJSON *item = cJSON_Parse(json.c_str());
        if (item == nullptr) {
            return -1;
        }
        int ret = ParseOneService(item, service_);
        cJSON_Delete(item);
        if (ret == 0) {
            SavePathArgs();
        }
        return ret;
    }

    void ExpectSkipped(pid_t pid, uint32_t attributes)
    {
        EXPECT_EQ(g_persistentForkCount, 0);
        EXPECT_EQ(service_->pid, pid);
        EXPECT_EQ(service_->attribute, attributes);
    }

    void SavePathArgs()
    {
        originalPathArgv_ = service_->pathArgs.argv;
        originalPathArgCount_ = service_->pathArgs.count;
        originalPathArgs_.clear();
        ASSERT_NE(originalPathArgv_, nullptr);
        ASSERT_GT(originalPathArgCount_, 0);
        for (int i = 0; i < originalPathArgCount_ - 1; ++i) {
            ASSERT_NE(originalPathArgv_[i], nullptr);
            originalPathArgs_.emplace_back(originalPathArgv_[i]);
        }
        ASSERT_EQ(originalPathArgv_[originalPathArgCount_ - 1], nullptr);
    }

    void ExpectPathArgsUntouched()
    {
        ASSERT_NE(service_->pathArgs.argv, nullptr);
        ASSERT_EQ(service_->pathArgs.argv, originalPathArgv_);
        ASSERT_EQ(service_->pathArgs.count, originalPathArgCount_);
        for (size_t i = 0; i < originalPathArgs_.size(); ++i) {
            EXPECT_STREQ(service_->pathArgs.argv[i], originalPathArgs_[i].c_str());
        }
        EXPECT_EQ(service_->pathArgs.argv[originalPathArgCount_ - 1], nullptr);
    }

    Service *service_ = nullptr;
    char **originalPathArgv_ = nullptr;
    int originalPathArgCount_ = 0;
    std::vector<std::string> originalPathArgs_;
};

HWTEST_F(PersistentServiceTest, NonPersistentStoppedSkipped, TestSize.Level1)
{
    ASSERT_EQ(ParseConfig("true"), 0);
    uint32_t attributes = service_->attribute;
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    ExpectSkipped(-1, attributes);
}

HWTEST_F(PersistentServiceTest, NonPersistentRunningSkipped, TestSize.Level1)
{
    ASSERT_EQ(ParseConfig("true"), 0);
    service_->pid = MOCK_FORK_BASE_PID;
    uint32_t attributes = service_->attribute;
    DoCmdByName("start_persistent ", PERSISTENT_TEST_NAME);
    ExpectSkipped(MOCK_FORK_BASE_PID, attributes);
}

HWTEST_F(PersistentServiceTest, PersistentStoppedStarted, TestSize.Level1)
{
    EXPECT_FALSE(IsOnDemandService(service_));
    DoCmdByName("start_persistent ", PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 1);
    EXPECT_EQ(service_->pid, MOCK_FORK_BASE_PID + 1);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, MissingClassificationUsesDefault, TestSize.Level1)
{
    ReleaseService(service_);
    service_ = AddService(PERSISTENT_TEST_NAME);
    ASSERT_NE(service_, nullptr);
    ASSERT_EQ(ParseConfig(nullptr), 0);
    service_->pid = -1;
    EXPECT_FALSE(IsOnDemandService(service_));
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 1);
    ExpectPathArgsUntouched();
    EXPECT_EQ(service_->pid, MOCK_FORK_BASE_PID + 1);
}

HWTEST_F(PersistentServiceTest, RepeatedRequestKeepsPid, TestSize.Level1)
{
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    pid_t pid = service_->pid;
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 1);
    EXPECT_EQ(service_->pid, pid);
}

HWTEST_F(PersistentServiceTest, ForkFailureThenRetry, TestSize.Level1)
{
    g_persistentForkFailure = true;
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(g_persistentForkCount, 1);
    g_persistentForkFailure = false;
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 2);
    EXPECT_EQ(service_->pid, MOCK_FORK_BASE_PID + 2);
}

HWTEST_F(PersistentServiceTest, InvalidServiceDoesNotStart, TestSize.Level1)
{
    StartPersistentServiceByName(nullptr);
    StartPersistentServiceByName("missing_persistent_service");
    StartPersistentServiceByName("missing_persistent_service|event");
    EXPECT_EQ(g_persistentForkCount, 0);
}

HWTEST_F(PersistentServiceTest, NonPersistentExtraArgumentsSkipped, TestSize.Level1)
{
    ASSERT_EQ(ParseConfig("true"), 0);
    uint32_t attributes = service_->attribute;
    StartPersistentServiceByName("test_persistent_service|event|payload");
    ExpectSkipped(-1, attributes);
    ExpectPathArgsUntouched();
    service_->pid = MOCK_FORK_BASE_PID;
    StartPersistentServiceByName("test_persistent_service|event|payload");
    ExpectSkipped(MOCK_FORK_BASE_PID, attributes);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, OrdinaryStartAfterSkip, TestSize.Level1)
{
    ASSERT_EQ(ParseConfig("true"), 0);
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 0);
    DoCmdByName("start ", PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 1);
    EXPECT_EQ(service_->pid, MOCK_FORK_BASE_PID + 1);
}

HWTEST_F(PersistentServiceTest, ParameterToCommandChainWithExtraArguments, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CapturePersistentParameter);
    const char *args[] = {"event", "payload"};
    ASSERT_EQ(ServiceControlWithExtra(PERSISTENT_TEST_NAME, START_PERSISTENT, args, 2), 0);
    EXPECT_EQ(g_persistentParamName, "ohos.ctl.start_persistent");
    EXPECT_EQ(g_persistentParamValue, "test_persistent_service|event|payload");
    ServiceCtrlInfo *info = nullptr;
    ASSERT_EQ(GetServiceCtrlInfo(g_persistentParamName.c_str(), g_persistentParamValue.c_str(), &info), 0);
    ASSERT_NE(info, nullptr);
    EXPECT_STREQ(info->cmdName, "start_persistent ");
    EXPECT_STREQ(info->realKey, "ohos.servicectrl.start_persistent.test_persistent_service|event|payload");
    int index = -1;
    EXPECT_NE(GetMatchCmd(info->cmdName, &index), nullptr);
    EXPECT_GE(index, 0);
    DoCmdByIndex(index, info->realKey + info->valueOffset, nullptr);
    free(info);
    EXPECT_EQ(g_persistentForkCount, 1);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, InvalidClientArgumentsDoNotWriteParameter, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CapturePersistentParameter);
    const char *args[] = {nullptr};
    EXPECT_EQ(ServiceControlWithExtra(nullptr, START_PERSISTENT, nullptr, 0), -1);
    EXPECT_EQ(ServiceControlWithExtra(PERSISTENT_TEST_NAME, START_PERSISTENT, args, 1), -1);
    EXPECT_EQ(ServiceControlWithExtra(PERSISTENT_TEST_NAME, SERVICE_ACTION_MAX, nullptr, 0), -1);
    EXPECT_EQ(g_persistentParamCount, 0);
}

HWTEST_F(PersistentServiceTest, ControlErrorReturnedUnchanged, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CapturePersistentParameter);
    g_persistentParamResult = -7;
    EXPECT_EQ(ServiceControl(PERSISTENT_TEST_NAME, START_PERSISTENT), -7);
    const char *args[] = {"event"};
    EXPECT_EQ(ServiceControlWithExtra(PERSISTENT_TEST_NAME, START_PERSISTENT, args, 1), -7);
    EXPECT_EQ(g_persistentParamCount, 2);
}

HWTEST_F(PersistentServiceTest, EmptyCommandDoesNotStart, TestSize.Level1)
{
    DoCmdByName("start_persistent ", "");
    EXPECT_EQ(g_persistentForkCount, 0);
}

HWTEST_F(PersistentServiceTest, ExtraServiceNameDuplicationFailure, TestSize.Level1)
{
    UpdateStrdupFunc(PersistentStrdup);
    g_persistentStrdupFailAt = 1;
    StartPersistentServiceByName("test_persistent_service|event");
    EXPECT_EQ(g_persistentStrdupCount, 1);
    EXPECT_EQ(g_persistentForkCount, 0);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, ExtraVectorAllocationFailure, TestSize.Level1)
{
    UpdateCallocFunc(PersistentCalloc);
    g_persistentCallocFailure = true;
    StartPersistentServiceByName("test_persistent_service|event");
    EXPECT_EQ(g_persistentForkCount, 0);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, ExtraPathDuplicationFailureDoesNotStart, TestSize.Level1)
{
    UpdateStrdupFunc(PersistentStrdup);
    g_persistentStrdupFailAt = 2;
    StartPersistentServiceByName("test_persistent_service|event");
    EXPECT_EQ(g_persistentStrdupCount, 2);
    EXPECT_EQ(g_persistentForkCount, 0);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, PartialExtraDuplicationFailureDoesNotStart, TestSize.Level1)
{
    UpdateStrdupFunc(PersistentStrdup);
    g_persistentStrdupFailAt = 5;
    StartPersistentServiceByName("test_persistent_service|event|payload");
    EXPECT_EQ(g_persistentStrdupCount, 5);
    EXPECT_EQ(g_persistentForkCount, 0);
    ExpectPathArgsUntouched();
}

HWTEST_F(PersistentServiceTest, ExtraArgumentsStartFailureAndRetry, TestSize.Level1)
{
    UpdateStrdupFunc(PersistentStrdup);
    g_persistentForkFailure = true;
    StartPersistentServiceByName("test_persistent_service|event");
    EXPECT_EQ(service_->pid, -1);
    EXPECT_EQ(g_persistentForkCount, 1);
    ExpectPathArgsUntouched();
    UpdateStrdupFunc(nullptr);
    g_persistentForkFailure = false;
    StartPersistentServiceByName(PERSISTENT_TEST_NAME);
    EXPECT_EQ(g_persistentForkCount, 2);
    ExpectPathArgsUntouched();
    EXPECT_EQ(service_->pid, MOCK_FORK_BASE_PID + 2);
}

HWTEST_F(PersistentServiceTest, ClientExtraBufferAllocationFailure, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CapturePersistentParameter);
    UpdateCallocFunc(PersistentCalloc);
    g_persistentCallocFailure = true;
    const char *args[] = {"event"};
    EXPECT_EQ(ServiceControlWithExtra(PERSISTENT_TEST_NAME, START_PERSISTENT, args, 1), -1);
    EXPECT_EQ(g_persistentParamCount, 0);
}

namespace {
constexpr const char *HIGH_PRIORITY_TEST_NAME = "test_sa_high_priority";
constexpr const char *HIGH_PRIORITY_TEST_PATH = "/data/init_ut/high_priority_test_service";
constexpr int MOCK_HIGH_PRIORITY_PID = 32001;
int g_highPriorityForkCount = 0;
bool g_highPriorityForkFailure = false;
int g_highPrioritySendCount = 0;
std::string g_highPriorityParamName;
std::string g_highPriorityParamValue;

// Qos ioctl capture state.
constexpr int SCHED_STATE_IOCTL_REQ = 0x40085301; // _IOW('S', 1, struct sched_state_event)
constexpr unsigned int SCHED_EVENT_INIT_SA = 2;
constexpr unsigned int SCHED_INIT_SA_ENTER = 1;
int g_highPriorityOpenCalled = 0;
std::string g_highPriorityOpenName;
int g_highPriorityIoctlCalled = 0;
unsigned long g_highPriorityIoctlReq = 0;
unsigned int g_highPriorityIoctlEvent = 0;
unsigned int g_highPriorityIoctlState = 0;
int g_highPriorityCloseCalled = 0;

pid_t HighPriorityFork()
{
    ++g_highPriorityForkCount;
    return g_highPriorityForkFailure ? -1 : MOCK_HIGH_PRIORITY_PID;
}

int CaptureHighPriorityParameter(const char *name, const char *value)
{
    ++g_highPrioritySendCount;
    g_highPriorityParamName = name;
    g_highPriorityParamValue = value;
    return 0;
}

int HighPriorityOpen(const char *pathname, int flag)
{
    ++g_highPriorityOpenCalled;
    g_highPriorityOpenName = pathname;
    (void)flag;
    // Only the Qos device node is simulated as opened; other paths fail so the
    // mock does not disturb unrelated open() call sites.
    return strcmp(pathname, "/dev/sched_state_report") == 0 ? MOCK_HIGH_PRIORITY_FD : -1;
}

int HighPriorityIoctl(int fd, int req, va_list args)
{
    (void)fd;
    ++g_highPriorityIoctlCalled;
    g_highPriorityIoctlReq = static_cast<unsigned long>(req);
    if (req == SCHED_STATE_IOCTL_REQ) {
        void *arg = va_arg(args, void *);
        if (arg != nullptr) {
            struct SchedStateEvent {
                unsigned int event;
                unsigned int state;
            } *ev = static_cast<struct SchedStateEvent *>(arg);
            g_highPriorityIoctlEvent = ev->event;
            g_highPriorityIoctlState = ev->state;
        }
    }
    return 0;
}

int HighPriorityClose(int fd)
{
    (void)fd;
    ++g_highPriorityCloseCalled;
    return 0;
}

} // namespace

class HighPriorityServiceTest : public testing::Test {
public:
    static void SetUpTestCase()
    {
        ASSERT_TRUE(mkdir("/data/init_ut", TEST_DIR_MODE) == 0 || errno == EEXIST);
        FILE *file = fopen(HIGH_PRIORITY_TEST_PATH, "w");
        ASSERT_NE(file, nullptr);
        EXPECT_EQ(fclose(file), 0);
    }

    static void TearDownTestCase()
    {
        unlink(HIGH_PRIORITY_TEST_PATH);
    }

    void SetUp() override
    {
        g_highPriorityForkCount = 0;
        g_highPriorityForkFailure = false;
        g_highPrioritySendCount = 0;
        g_highPriorityParamName.clear();
        g_highPriorityParamValue.clear();
        g_highPriorityOpenCalled = 0;
        g_highPriorityOpenName.clear();
        g_highPriorityIoctlCalled = 0;
        g_highPriorityIoctlReq = 0;
        g_highPriorityIoctlEvent = 0;
        g_highPriorityIoctlState = 0;
        g_highPriorityCloseCalled = 0;
        UpdateForkFunc(HighPriorityFork);
        const char *json = "{\"name\":\"test_sa_high_priority\","
            "\"path\":[\"/data/init_ut/high_priority_test_service\"],"
            "\"uid\":\"system\",\"gid\":[\"system\"]}";
        cJSON *item = cJSON_Parse(json);
        ASSERT_NE(item, nullptr);
        service_ = AddService(HIGH_PRIORITY_TEST_NAME);
        if (service_ == nullptr) {
            cJSON_Delete(item);
            FAIL() << "AddService failed";
        }
        int ret = ParseOneService(item, service_);
        cJSON_Delete(item);
        ASSERT_EQ(ret, 0);
        service_->pid = -1;
    }

    void TearDown() override
    {
        TestSetServiceControlParamFunc(nullptr);
        UpdateForkFunc(nullptr);
        UpdateOpenFunc(nullptr);
        UpdateIoctlFunc(nullptr);
        UpdateCloseFunc(nullptr);
        // Fork is mocked: do not stop or reap a real process.
        ReleaseService(service_);
        service_ = nullptr;
    }

protected:
    Service *service_ = nullptr;
};

// innerkit: ServiceControlWithExtra(name, START_HIGH_PRIORITY, ...) must return 0
// and set the ohos.ctl.start_priority parameter with the service name and args.
HWTEST_F(HighPriorityServiceTest, InnerkitControlWritesPriorityParameter, TestSize.Level1)
{
    TestSetServiceControlParamFunc(CaptureHighPriorityParameter);
    const char *args[] = {"event", "payload"};
    EXPECT_EQ(ServiceControlWithExtra(HIGH_PRIORITY_TEST_NAME, START_HIGH_PRIORITY, args, 2), 0);
    EXPECT_EQ(g_highPriorityParamName, "ohos.ctl.start_priority");
    EXPECT_EQ(g_highPriorityParamValue, "test_sa_high_priority|event|payload");
    EXPECT_EQ(g_highPrioritySendCount, 1);
    TestSetServiceControlParamFunc(nullptr);
}

// param -> command chain: ohos.ctl.start_priority maps to the start_priority cmd,
// whose handler marks the service as high priority and starts it.
HWTEST_F(HighPriorityServiceTest, InnerkitControlWritesPriorityCommandChain, TestSize.Level1)
{
    ServiceCtrlInfo *ctrlInfo = nullptr;
    int ret = GetServiceCtrlInfo("ohos.ctl.start_priority", HIGH_PRIORITY_TEST_NAME, &ctrlInfo);
    ASSERT_EQ(ret, 0);
    ASSERT_NE(ctrlInfo, nullptr);
    EXPECT_STREQ(ctrlInfo->cmdName, "start_priority ");

    int cmdIndex = -1;
    const char *matchName = GetMatchCmd(ctrlInfo->cmdName, &cmdIndex);
    EXPECT_NE(matchName, nullptr);
    EXPECT_STREQ(matchName, "start_priority ");
    EXPECT_GE(cmdIndex, 0);

    const char *serviceArg = ctrlInfo->realKey + ctrlInfo->valueOffset;
    EXPECT_STREQ(serviceArg, HIGH_PRIORITY_TEST_NAME);

    DoCmdByIndex(cmdIndex, serviceArg, nullptr);
    EXPECT_EQ(g_highPriorityForkCount, 1);
    EXPECT_EQ(service_->pid, MOCK_HIGH_PRIORITY_PID);
    EXPECT_NE(service_->attribute & SERVICE_ATTR_HIGH_PRIORITY, 0);

    free(ctrlInfo);
}

// Command path: start_priority marks SERVICE_ATTR_HIGH_PRIORITY before starting.
HWTEST_F(HighPriorityServiceTest, StartPriorityCommandMarksAttribute, TestSize.Level1)
{
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_HIGH_PRIORITY, 0);
    DoCmdByName("start_priority ", HIGH_PRIORITY_TEST_NAME);
    EXPECT_EQ(g_highPriorityForkCount, 1);
    EXPECT_EQ(service_->pid, MOCK_HIGH_PRIORITY_PID);
    EXPECT_NE(service_->attribute & SERVICE_ATTR_HIGH_PRIORITY, 0);
}

// ServiceStart on a high-priority service reaches the Qos ioctl branch with the
// encoded event/pid, and returns SERVICE_SUCCESS even though it is best-effort.
HWTEST_F(HighPriorityServiceTest, ServiceStartHighPriorityInvokesQosIoctl, TestSize.Level1)
{
    service_->attribute |= SERVICE_ATTR_HIGH_PRIORITY;
    UpdateOpenFunc(HighPriorityOpen);
    UpdateIoctlFunc(HighPriorityIoctl);
    UpdateCloseFunc(HighPriorityClose);

    int ret = ServiceStart(service_, &service_->pathArgs);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(service_->pid, MOCK_HIGH_PRIORITY_PID);
    // Best-effort Qos notify: open succeeded and ioctl was issued with the
    // SCHED_EVENT_INIT_SA event and encoded (state << 24 | pid).
    EXPECT_EQ(g_highPriorityOpenCalled, 1);
    EXPECT_EQ(g_highPriorityOpenName, "/dev/sched_state_report");
    EXPECT_EQ(g_highPriorityIoctlCalled, 1);
    EXPECT_EQ(g_highPriorityIoctlReq, SCHED_STATE_IOCTL_REQ);
    EXPECT_EQ(g_highPriorityIoctlEvent, SCHED_EVENT_INIT_SA);
    EXPECT_EQ(g_highPriorityIoctlState, (SCHED_INIT_SA_ENTER << 24) | MOCK_HIGH_PRIORITY_PID);
    EXPECT_EQ(g_highPriorityCloseCalled, 1);
}

// Ordinary (non-high-priority) start must NOT take the Qos ioctl path.
HWTEST_F(HighPriorityServiceTest, OrdinaryStartSkipQosIoctl, TestSize.Level1)
{
    UpdateOpenFunc(HighPriorityOpen);
    UpdateIoctlFunc(HighPriorityIoctl);
    UpdateCloseFunc(HighPriorityClose);

    int ret = ServiceStart(service_, &service_->pathArgs);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(g_highPriorityOpenCalled, 0);
    EXPECT_EQ(g_highPriorityIoctlCalled, 0);
}

// Explicit stop/term ends the high-priority boost: the attribute bit is cleared.
HWTEST_F(HighPriorityServiceTest, StopAndTermClearHighPriorithFlag, TestSize.Level1)
{
    service_->attribute |= SERVICE_ATTR_HIGH_PRIORITY;
    service_->pid = -1; // Exercise the clear without sending any process signal.
    EXPECT_EQ(ServiceStop(service_), 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_HIGH_PRIORITY, 0);

    service_->attribute |= SERVICE_ATTR_HIGH_PRIORITY;
    EXPECT_EQ(ServiceTerm(service_), 0);
    EXPECT_EQ(service_->attribute & SERVICE_ATTR_HIGH_PRIORITY, 0);
}

// ---------------------------------------------------------------------------
// HandleServiceExit() panic branch (services/init/init_common_service.c).
// A critical service that crashes within its crash window triggers panic:
// the reason "<name> exits <n> times" is the only argument passed to the
// registered "panic" command executor, and ExecReboot("panic") is used as
// fallback when the executor is missing or the reason cannot be formatted.
// ---------------------------------------------------------------------------
static constexpr int PANIC_CRASH_TIME_SEC = 240; // crash window upper bound, must be > 0
static int g_failPanicFormat = 0;    // 1=snprintf_s for the panic reason fails
static int g_panicExecCount = 0;     // how many times the panic executor ran
static int g_registeredCmdId = -1;   // id returned by AddCmdExecutor("panic", ...)
static int g_panicArgc = -1;         // argc seen by the panic executor
static std::string g_panicCmdName;   // command name seen by the panic executor
static std::string g_panicArg0;

// Reuse the snprintf_s wrapper provided by test/mock/libs/src/func_wrapper.cpp.
// Match the panic reason format "<name> exits <n> times" by its stable head
// so the hook still triggers after the "panic: " prefix was dropped.
static size_t PanicFormatHook(char *strDest, size_t destMax, size_t count, const char *format, va_list args)
{
    if ((g_failPanicFormat != 0) && (format != nullptr) &&
        (strncmp(format, "%s exits", strlen("%s exits")) == 0)) {
        return static_cast<size_t>(-1);
    }
    return static_cast<size_t>(vsnprintf_s(strDest, destMax, count, format, args));
}

static int PanicExecSuccess(int id, const char *name, int argc, const char **argv)
{
    g_panicExecCount++;
    g_panicArgc = argc;
    if (name != nullptr) {
        g_panicCmdName = name;
    }
    if ((argv != nullptr) && (argc > 0) && (argv[0] != nullptr)) {
        g_panicArg0 = argv[0];
    }
    (void)id;
    return 0;
}

static int PanicExecFailure(int id, const char *name, int argc, const char **argv)
{
    g_panicExecCount++;
    (void)id;
    (void)name;
    (void)argc;
    (void)argv;
    return -1;
}

class PanicOnCriticalExitTest : public testing::Test {
public:
    static void SetUpTestCase() {}
    static void TearDownTestCase() {}

    void SetUp() override
    {
        // Idempotent: initializes the group workspace so that AddCmdExecutor()
        // registers the "panic" node into the hash map and GetGroupNode finds it.
        InitServiceSpace();
        // Keep the "panic" command unregistered so that a missing executor
        // exercises the ExecReboot fallback path.
        DelGroupNode(NODE_TYPE_CMDS, "panic");
        g_failPanicFormat = 0;
        g_panicExecCount = 0;
        g_registeredCmdId = -1;
        g_panicArgc = -1;
        g_panicCmdName.clear();
        g_panicArg0.clear();
        UpdateSnprintfSFunc(nullptr);
        service_ = nullptr;
    }

    void TearDown() override
    {
        g_failPanicFormat = 0;
        UpdateSnprintfSFunc(nullptr);
        if (g_registeredCmdId >= 0) {
            RemoveCmdExecutor("panic", g_registeredCmdId);
            g_registeredCmdId = -1;
        }
        if (service_ != nullptr) {
            ReleaseService(service_);
            service_ = nullptr;
        }
    }

protected:
    // crashTime must be > 0, otherwise CalculateCrashTime() rejects the input
    // before incrementing crashCnt. With crashCnt=0 and crashCount=1 the first
    // reap makes CalculateCrashTime() return false and enters the panic branch.
    Service *CreateCrashCriticalService(const char *name)
    {
        service_ = AddService(name);
        if (service_ == nullptr) {
            return nullptr;
        }
        service_->attribute = SERVICE_ATTR_CRITICAL;
        service_->crashCnt = 0;
        service_->crashCount = 1;
        service_->crashTime = PANIC_CRASH_TIME_SEC;
        service_->socketCfg = nullptr;
        service_->fileCfg = nullptr;
        return service_;
    }

    Service *service_ = nullptr;
};

// Executor runs once; the "panic" name and single-arg reason are locked.
HWTEST_F(PanicOnCriticalExitTest, Panic_RegisteredExecutor_ExecutesWithReason, TestSize.Level1)
{
    g_registeredCmdId = AddCmdExecutor("panic", PanicExecSuccess);
    ASSERT_GE(g_registeredCmdId, 0);
    Service *service = CreateCrashCriticalService("test_panic_registered");
    ASSERT_NE(service, nullptr);

    ServiceReap(service);

    EXPECT_EQ(g_panicExecCount, 1);
    EXPECT_EQ(g_panicCmdName, "panic");
    EXPECT_EQ(g_panicArgc, 1);
    // Keyword match survives reason wording tweaks while locking the crash count.
    EXPECT_NE(g_panicArg0.find("test_panic_registered"), std::string::npos) << "reason: " << g_panicArg0;
    EXPECT_NE(g_panicArg0.find("exits 1 times"), std::string::npos) << "reason: " << g_panicArg0;
}

// panic command is not registered: the executor is never called and the
// control flow takes the ExecReboot("panic") fallback branch (not directly
// observable here, asserted via the executor call count).
HWTEST_F(PanicOnCriticalExitTest, Panic_CmdNotRegistered_ExecutorNotCalled, TestSize.Level1)
{
    Service *service = CreateCrashCriticalService("test_panic_no_cmd");
    ASSERT_NE(service, nullptr);

    ServiceReap(service);

    EXPECT_EQ(g_panicExecCount, 0);
}

// Registered executor returns a failure: the executor ran once and the
// code falls back to ExecReboot (empty under STARTUP_INIT_TEST, so the
// executor call count is the observable here).
HWTEST_F(PanicOnCriticalExitTest, Panic_ExecutorFailed_ExecutorRanOnce, TestSize.Level1)
{
    g_registeredCmdId = AddCmdExecutor("panic", PanicExecFailure);
    ASSERT_GE(g_registeredCmdId, 0);
    Service *service = CreateCrashCriticalService("test_panic_exec_fail");
    ASSERT_NE(service, nullptr);

    ServiceReap(service);

    EXPECT_EQ(g_panicExecCount, 1);
}

// Reason formatting fails: the command path is skipped and the executor is
// never called (the code falls back to ExecReboot). The executor is
// registered on purpose so the assertion can tell a formatting failure from
// an unregistered command: if the format hook stopped working, the reason
// would be formatted and the executor would run (count == 1).
HWTEST_F(PanicOnCriticalExitTest, Panic_FormatFailed_ExecutorNotCalled, TestSize.Level1)
{
    g_registeredCmdId = AddCmdExecutor("panic", PanicExecSuccess);
    ASSERT_GE(g_registeredCmdId, 0);
    g_failPanicFormat = 1;
    UpdateSnprintfSFunc(PanicFormatHook);
    Service *service = CreateCrashCriticalService("test_panic_fmt_fail");
    ASSERT_NE(service, nullptr);

    ServiceReap(service);

    EXPECT_EQ(g_panicExecCount, 0);
}

HWTEST_F(ServiceUnitTest, TestCpuArgsInvalidElement, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_cpu_invalid\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"uid\":\"system\",\"gid\":[\"system\"],\"cpucore\":[\"not_a_number\"]}}";
    cJSON *jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(jobItem, nullptr);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(serviceItem, nullptr);
    Service *service = AddService("test_cpu_invalid");
    ASSERT_NE(service, nullptr);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    ASSERT_NE(service->cpuSet, nullptr);
    for (int i = 0; i < UT_CPU_PROBE_COUNT; i++) {
        EXPECT_FALSE(CPU_ISSET(i, service->cpuSet));
    }
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestCpuArgsValueOutOfRange, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_cpu_range\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"uid\":\"system\",\"gid\":[\"system\"],\"cpucore\":[-1, 999999, 1, 1]}}";
    cJSON *jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(jobItem, nullptr);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(serviceItem, nullptr);
    Service *service = AddService("test_cpu_range");
    ASSERT_NE(service, nullptr);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    ASSERT_NE(service->cpuSet, nullptr);
    EXPECT_TRUE(CPU_ISSET(1, service->cpuSet));
    EXPECT_FALSE(CPU_ISSET(0, service->cpuSet));
    EXPECT_FALSE(CPU_ISSET(2, service->cpuSet));
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestCpuArgsEmptyArray, TestSize.Level1)
{
    const char *jsonStr = "{\"services\":{\"name\":\"test_cpu_empty\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"uid\":\"system\",\"gid\":[\"system\"],\"cpucore\":[]}}";
    cJSON *jobItem = cJSON_Parse(jsonStr);
    ASSERT_NE(jobItem, nullptr);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(serviceItem, nullptr);
    Service *service = AddService("test_cpu_empty");
    ASSERT_NE(service, nullptr);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    EXPECT_EQ(service->cpuSet, nullptr);
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

HWTEST_F(ServiceUnitTest, TestCpuArgsReparseReusesCpuSet, TestSize.Level1)
{
    const char *jsonStr1 = "{\"services\":{\"name\":\"test_cpu_reparse\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"uid\":\"system\",\"gid\":[\"system\"],\"cpucore\":[1]}}";
    const char *jsonStr2 = "{\"services\":{\"name\":\"test_cpu_reparse\",\"path\":[\"/data/init_ut/test_service\"],"
        "\"uid\":\"system\",\"gid\":[\"system\"],\"cpucore\":[0]}}";
    Service *service = AddService("test_cpu_reparse");
    ASSERT_NE(service, nullptr);
    cJSON *jobItem = cJSON_Parse(jsonStr1);
    ASSERT_NE(jobItem, nullptr);
    cJSON *serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(serviceItem, nullptr);
    int ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    ASSERT_NE(service->cpuSet, nullptr);
    EXPECT_TRUE(CPU_ISSET(1, service->cpuSet));
    cJSON_Delete(jobItem);

    jobItem = cJSON_Parse(jsonStr2);
    ASSERT_NE(jobItem, nullptr);
    serviceItem = cJSON_GetObjectItem(jobItem, "services");
    ASSERT_NE(serviceItem, nullptr);
    ret = ParseOneService(serviceItem, service);
    EXPECT_EQ(ret, 0);
    ASSERT_NE(service->cpuSet, nullptr);
    EXPECT_FALSE(CPU_ISSET(1, service->cpuSet));
    EXPECT_TRUE(CPU_ISSET(0, service->cpuSet));
    ReleaseService(service);
    cJSON_Delete(jobItem);
}

} // namespace init_ut
