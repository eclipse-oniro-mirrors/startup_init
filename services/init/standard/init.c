/*
 * Copyright (c) 2021-2022 Huawei Device Co., Ltd.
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
#include "init.h"

#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <stdarg.h>
#include <stdlib.h>
#include <signal.h>
#include <time.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/prctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <sys/sysmacros.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <linux/major.h>
#include <sched.h>
#include <sys/resource.h>

#include "config_policy_utils.h"
#include "device.h"
#include "fd_holder_service.h"
#include "key_control.h"
#include "init_control_fd_service.h"
#include "init_log.h"
#include "init_mount.h"
#include "init_group_manager.h"
#include "init_param.h"
#include "init_service.h"
#include "init_service_manager.h"
#include "init_utils.h"
#include "securec.h"
#include "fd_holder_internal.h"
#include "bootstage.h"
#include "init_hisysevent.h"

#ifdef INIT_FEATURE_SUPPORT_SASPAWN
static bool g_enableSaspawn = false;
static bool IsEnableSaspawn(void);
static int DlopenSoLibrary(const char *configFile);
#endif

#define PRELINK_ADDR_NR 2

INIT_STATIC int g_prelinkMemfd = -1;
INIT_STATIC int g_prelinkerPid;
static uint64_t g_prelinkAddr[PRELINK_ADDR_NR];

INIT_STATIC void StartPrelinker(void)
{
    const char *list = NULL;
    CfgFiles *files = GetCfgFiles("etc/init_prelinker_dso_list");
    if (files == NULL) {
        INIT_LOGE("prelink list not found");
        return;
    }
    for (int i = MAX_CFG_POLICY_DIRS_CNT - 1; i >= 0; --i) {
        if (files->paths[i] != NULL) {
            list = files->paths[i];
            break;
        }
    }
    if (list == NULL) {
        INIT_LOGE("prelink list not found");
        FreeCfgFiles(files);
        return;
    }
    INIT_LOGI("using prelink list: %s", list);

    g_prelinkMemfd = memfd_create("relro_cache", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (g_prelinkMemfd < 0) {
        INIT_LOGE("prelinker memfd_create failed, errno = %d", errno);
        FreeCfgFiles(files);
        return;
    }

    g_prelinkerPid = fork();
    if (g_prelinkerPid < 0) {
        INIT_LOGE("prelinker fork failed, errno = %d", errno);
        close(g_prelinkMemfd);
        g_prelinkMemfd = -1;
    } else if (g_prelinkerPid == 0) {
        if (prctl(HM_PR_PRELINK, HM_PRELINK_SET_PRELINKER) < 0) {
            INIT_LOGE("prelinker prctl failed, errno = %d", errno);
            _exit(1);
        }
        if (fcntl(g_prelinkMemfd, F_SETFD, 0) < 0) {
            INIT_LOGE("prelinker fcntl failed, errno = %d", errno);
            _exit(1);
        }
        execl("/system/lib/ld-musl-aarch64.so.1", "prelinker", list, (char *)NULL);
        INIT_LOGE("prelinker execl failed, errno = %d", errno);
        _exit(1);
    }

    FreeCfgFiles(files);
}

INIT_STATIC void PrelinkReady(void)
{
    if (g_prelinkMemfd < 0) {
        return;
    }
    if (g_prelinkerPid <= 0) {
        INIT_LOGE("no prelinker process");
        return;
    }

    int ws = -1;
    if (waitpid(g_prelinkerPid, &ws, 0) < 0) {
        g_prelinkerPid = 0;
        INIT_LOGE("prelinker waitpid failed, errno = %d", errno);
        close(g_prelinkMemfd);
        g_prelinkMemfd = -1;
        return;
    }
    g_prelinkerPid = 0;
    if (!WIFEXITED(ws) || WEXITSTATUS(ws) != 0) {
        INIT_LOGE("prelinker execution failed, ws = %d", ws);
        close(g_prelinkMemfd);
        g_prelinkMemfd = -1;
        return;
    }

    char val[MAX_BUFFER_LEN] = "";
    unsigned int len = MAX_BUFFER_LEN;
    if (SystemReadParam("const.startup.prelink.enable", val, &len) == 0 && strcmp(val, "false") == 0) {
        INIT_LOGI("prelink disabled");
        close(g_prelinkMemfd);
        g_prelinkMemfd = -1;
        return;
    }

    if (fcntl(g_prelinkMemfd, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_FUTURE_WRITE) < 0) {
        INIT_LOGE("g_prelinkMemfd fcntl failed, errno = %d", errno);
        close(g_prelinkMemfd);
        g_prelinkMemfd = -1;
        return;
    }

    if (pread(g_prelinkMemfd, g_prelinkAddr, sizeof(g_prelinkAddr), 0) < 0) {
        INIT_LOGE("g_prelinkMemfd pread failed, errno = %d", errno);
        close(g_prelinkMemfd);
        g_prelinkMemfd = -1;
        return;
    }

    INIT_LOGI("prelink ready");
}

void PrelinkService(const char *name)
{
    if (g_prelinkMemfd < 0) {
        return;
    }
    if (strcmp(name, "foundation") == 0 || getuid() == 0) {
        INIT_LOGI("start \"%s\" without prelink", name);
        return;
    }

    if (fcntl(g_prelinkMemfd, F_SETFD, 0) < 0) {
        INIT_LOGE("g_prelinkMemfd fcntl failed, errno = %d", errno);
        return;
    }
    if (prctl(HM_PR_PRELINK, HM_PRELINK_USE_PRELINKER, g_prelinkAddr) < 0) {
        INIT_LOGE("prelink prctl failed, errno = %d", errno);
        fcntl(g_prelinkMemfd, F_SETFD, FD_CLOEXEC);
    }
}

static int FdHolderSockInit(void)
{
    int sock = -1;
    int on = 1;
    int fdHolderBufferSize = FD_HOLDER_BUFFER_SIZE; // 4KiB
    sock = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (sock < 0) {
        INIT_LOGE("failed create fd holder socket, err = %d", errno);
        return -1;
    }

    setsockopt(sock, SOL_SOCKET, SO_RCVBUFFORCE, &fdHolderBufferSize, sizeof(fdHolderBufferSize));
    setsockopt(sock, SOL_SOCKET, SO_PASSCRED, &on, sizeof(on));

    if (access(INIT_HOLDER_SOCKET_PATH, F_OK) == 0) {
        INIT_LOGI("%s exist, remove it", INIT_HOLDER_SOCKET_PATH);
        unlink(INIT_HOLDER_SOCKET_PATH);
    }
    struct sockaddr_un addr;
    addr.sun_family = AF_UNIX;
    if (strncpy_s(addr.sun_path, sizeof(addr.sun_path),
        INIT_HOLDER_SOCKET_PATH, strlen(INIT_HOLDER_SOCKET_PATH)) != 0) {
        INIT_LOGE("failed copy fd hoder socket path");
        close(sock);
        return -1;
    }
    socklen_t len = (socklen_t)(offsetof(struct sockaddr_un, sun_path) + strlen(addr.sun_path) + 1);
    if (bind(sock, (struct sockaddr *)&addr, len) < 0) {
        INIT_LOGE("failed binder fd folder socket %d", errno);
        close(sock);
        return -1;
    }

    // Owned by root
    if (lchown(addr.sun_path, 0, 0)) {
        INIT_LOGW("failed change owner of fd holder socket, err = %d", errno);
    }
    mode_t mode = S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP;
    if (fchmodat(AT_FDCWD, addr.sun_path, mode, AT_SYMLINK_NOFOLLOW)) {
        INIT_LOGW("failed change mode of fd holder socket, err = %d", errno);
    }
    INIT_LOGI("Init fd holder socket done");
    return sock;
}

INIT_STATIC void SetRootUid(void)
{
    if (setuid(0) != 0) {
        INIT_LOGE("Set uid for init to root failed, err = %d", errno);
    }
}

void SystemInit(void)
{
    CloseStdio();
#ifndef STARTUP_INIT_TEST
    // Set up a session keyring that all processes will have access to.
    KeyCtrlGetKeyringId(KEY_SPEC_SESSION_KEYRING, 1);
#endif
    // umask call always succeeds and return the previous mask value which is not needed here
    (void)umask(DEFAULT_UMASK_INIT);
    MakeDirRecursive("/dev/unix/socket", S_IRWXU | S_IRGRP | S_IXGRP | S_IROTH | S_IXOTH);
    int sock = FdHolderSockInit();
    if (sock >= 0) {
        RegisterFdHoldWatcher(sock);
    }
    InitControlFd();

    // sysclktz 0
    struct timezone tz = { 0 };
    if (settimeofday(NULL, &tz) == -1) {
        INIT_LOGE("Set time of day failed, err = %d", errno);
    }

    StartPrelinker();
}

void LogInit(void)
{
    int ret = mknod("/dev/kmsg", S_IFCHR | S_IWUSR | S_IRUSR,
        makedev(MEM_MAJOR, DEV_KMSG_MINOR));
    if (ret == 0) {
        OpenLogDevice();
    }
}

static void WriteUptimeSysParam(const char *param, const char *uptime)
{
    char buf[64];

    if (uptime == NULL) {
        snprintf_s(buf, sizeof(buf), sizeof(buf) - 1,
                   "%lld", GetUptimeInMicroSeconds(NULL));
        uptime = buf;
    }
    SystemWriteParam(param, uptime);
}

INIT_TIMING_STAT g_bootJob = {{0}, {0}};

static void RecordInitBootEvent(const char *initBootEvent)
{
    const char *bootEventArgv[] = {"init", initBootEvent};
    PluginExecCmd("bootevent", ARRAY_LENGTH(bootEventArgv), bootEventArgv);
    return;
}

static void SetInitPriority()
{
    struct sched_param param = { 0 };
    param.sched_priority = 0;
    int ret = sched_setscheduler(0, SCHED_OTHER | SCHED_RESET_ON_FORK, &param);
    if (ret != 0) {
        INIT_LOGE("sched_setscheduler failed %d", errno);
    }
    if (setpriority(PRIO_PROCESS, 0, INIT_PRIORITY_NICE) != 0) {
        INIT_LOGE("setpriority failed %d", errno);
    }
}

INIT_STATIC void BootStateChange(int start, const char *content)
{
    if (start == 0) {
        clock_gettime(CLOCK_MONOTONIC, &(g_bootJob.startTime));
        RecordInitBootEvent(content);
        INIT_LOGI("boot job %s start.", content);
    } else {
        clock_gettime(CLOCK_MONOTONIC, &(g_bootJob.endTime));
        RecordInitBootEvent(content);
        long long diff = InitDiffTime(&g_bootJob);
        INIT_LOGI("boot job %s finish diff %lld us.", content, diff);
        if (strcmp(content, "boot") == 0) {
            HookMgrExecute(GetBootStageHookMgr(), INIT_BOOT_JOB_BOOT_FINISH, NULL, NULL);
            WriteUptimeSysParam("ohos.boot.time.init", NULL);
            ReportStartupInitReport(g_serviceSpace.serviceCount);
            SetInitPriority();
        }
    }
}

static void InitLoadParamFiles(void)
{
    if (InUpdaterMode() != 0) {
        LoadDefaultParams("/etc/param/ohos_const", LOAD_PARAM_NORMAL);
        LoadDefaultParams("/etc/param", LOAD_PARAM_ONLY_ADD);
        LoadDefaultParams("/vendor/etc/param", LOAD_PARAM_ONLY_ADD);
        return;
    }

    // Load developer mode param
    LoadDefaultParams("/proc/dsmm/developer", LOAD_PARAM_NORMAL);

    // Load const params, these can't be override!
    LoadDefaultParams("/system/etc/param/ohos_const", LOAD_PARAM_NORMAL);
    CfgFiles *files = GetCfgFiles("etc/param");
    for (int i = MAX_CFG_POLICY_DIRS_CNT - 1; files && i >= 0; i--) {
        if (files->paths[i]) {
            LoadDefaultParams(files->paths[i], LOAD_PARAM_ONLY_ADD);
        }
    }
    FreeCfgFiles(files);
}

INIT_STATIC void InitPreHook(const HOOK_INFO *hookInfo, void *executionContext)
{
    INIT_TIMING_STAT *stat = (INIT_TIMING_STAT *)executionContext;
    clock_gettime(CLOCK_MONOTONIC, &(stat->startTime));
}

INIT_STATIC void InitPostHook(const HOOK_INFO *hookInfo, void *executionContext, int executionRetVal)
{
    INIT_TIMING_STAT *stat = (INIT_TIMING_STAT *)executionContext;
    clock_gettime(CLOCK_MONOTONIC, &(stat->endTime));
    long long diff = InitDiffTime(stat);
    INIT_LOGI("Executing hook [%d:%d] cost [%lld]us, result %d.",
        hookInfo->stage, hookInfo->prio, diff, executionRetVal);
}

static void InitSysAdj(void)
{
    const char* path = "/proc/self/oom_score_adj";
    const char* content = "-1000";
    int fd = open(path, O_RDWR);
    if (fd == -1) {
        return;
    }
    if (write(fd, content, strlen(content)) < 0) {
        close(fd);
        return;
    }
    close(fd);
    return;
}

INIT_STATIC void TriggerServices(int startMode)
{
    int index = 0;
    int jobNum = 0;
    char jobName[64] = {0}; // 64 job name
    char cmd[64] = {0};  // 64 job name
    const int maxServiceInJob = 4; // 4 service in job
    InitGroupNode *node = GetNextGroupNode(NODE_TYPE_SERVICES, NULL);
    while (node != NULL) {
        Service *service = node->data.service;
        if (service == NULL || service->startMode != startMode) {
            node = GetNextGroupNode(NODE_TYPE_SERVICES, node);
            continue;
        }
        if (IsOnDemandService(service)) {
            if (CreateSocketForService(service) != 0) {
                INIT_LOGE("service %s exit! create socket failed!", service->name);
            }
            node = GetNextGroupNode(NODE_TYPE_SERVICES, node);
            continue;
        }
        if (sprintf_s(cmd, sizeof(cmd), "start %s", service->name) <= 0) {
            node = GetNextGroupNode(NODE_TYPE_SERVICES, node);
            continue;
        }
        if (index == 0) {
            if (sprintf_s(jobName, sizeof(jobName), "boot-service:service-%d-%03d", startMode, jobNum) <= 0) {
                node = GetNextGroupNode(NODE_TYPE_SERVICES, node);
                continue;
            }
            jobNum++;
        }
        index++;
        AddCompleteJob(jobName, NULL, cmd);
        INIT_LOGV("Add %s to job %s", service->name, jobName);
        if (index == maxServiceInJob) {
            PostTrigger(EVENT_TRIGGER_BOOT, jobName, strlen(jobName));
            index = 0;
        }
        node = GetNextGroupNode(NODE_TYPE_SERVICES, node);
    }
    if (index > 0) {
        PostTrigger(EVENT_TRIGGER_BOOT, jobName, strlen(jobName));
    }
}

int ParseCfgByPriority(const char *filePath)
{
    if (filePath == NULL) {
        INIT_LOGE("cfg path is null");
        return -1;
    }
    CfgFiles *files = GetCfgFiles(filePath);
    if (files == NULL) {
        INIT_LOGE("get etc/init cfg failed");
        return -1;
    }

    INIT_ERROR_CHECK(files != NULL, return -1,
        "get etc/init cfg failed");
    INIT_ERROR_CHECK(files->paths[0] != NULL, FreeCfgFiles(files);
        return -1, "get etc/init cfg path failed");

    for (int i = 0; files && i < MAX_CFG_POLICY_DIRS_CNT; i++) {
        if (files->paths[i]) {
            if (ReadFileInDir(files->paths[i], ".cfg", ParseInitCfg, NULL) < 0) {
                break;
            }
        }
    }
    FreeCfgFiles(files);
    return 0;
}

static void PostInitTriggers(void)
{
    PostHookTrigger(INIT_PRE_PRE_INIT_TRIGGER);
    PostTrigger(EVENT_TRIGGER_BOOT, "pre-init", strlen("pre-init"));
    PostHookTrigger(INIT_POST_PRE_INIT_TRIGGER);
    PostTrigger(EVENT_TRIGGER_BOOT, "init", strlen("init"));
    PostHookTrigger(INIT_POST_INIT_TRIGGER);
    TriggerServices(START_MODE_BOOT);
    PostTrigger(EVENT_TRIGGER_BOOT, "post-init", strlen("post-init"));
    TriggerServices(START_MODE_NORMAL);
}

void SystemConfig(const char *uptime)
{
    INIT_TIMING_STAT timingStat;

    InitSysAdj();

    HOOK_EXEC_OPTIONS options;

    options.flags = 0;
    options.preHook = InitPreHook;
    options.postHook = InitPostHook;
    InitServiceSpace();
    HookMgrExecute(GetBootStageHookMgr(), INIT_GLOBAL_INIT, (void *)&timingStat, (void *)&options);
    RecordInitBootEvent("init.prepare");

    HookMgrExecute(GetBootStageHookMgr(), INIT_PRE_PARAM_SERVICE, (void *)&timingStat, (void *)&options);
    if (InitParamService() != 0) {
        INIT_LOGE("[startup_failed]Init param service failed %d", SYS_PARAM_INIT_FAILED);
        ExecReboot("panic");
    }
    InitParseGroupCfg();
    RegisterBootStateChange(BootStateChange);

    INIT_LOGI("boot stage: init finish.");

    // The cgroupv1 hierarchy may be created asynchronously in the early stage,
    // so make sure it has been done before loading SELinux.
    struct stat sourceInfo = {0};
    if (stat("/dev/cgroup", &sourceInfo) == 0) {
        WaitForFile("/dev/memcg/procs", WAIT_MAX_SECOND);
    }

    // load SELinux context and policy
    // Do not move position!
    PluginExecCmdByName("preLoadSelinuxPolicy", "");
    PluginExecCmdByName("loadSelinuxPolicy", "");
    RecordInitBootEvent("init.prepare");

    // after selinux loaded
    SignalInit();

    RecordInitBootEvent("init.ParseCfg");
    LoadSpecialParam();

    // parse parameters
    HookMgrExecute(GetBootStageHookMgr(), INIT_PRE_PARAM_LOAD, (void *)&timingStat, (void *)&options);
    InitLoadParamFiles();

    // Write kernel uptime into system parameter
    WriteUptimeSysParam("ohos.boot.time.kernel", uptime);

#ifdef INIT_FEATURE_SUPPORT_SASPAWN
    if (IsEnableSaspawn()) {
        DlopenSoLibrary(INIT_LOAD_OS_LIBRARY_PATH);
    }
#endif
    // read config
    HookMgrExecute(GetBootStageHookMgr(), INIT_PRE_CFG_LOAD, (void *)&timingStat, (void *)&options);
    ReadConfig();
    RecordInitBootEvent("init.ParseCfg");
    INIT_LOGI("boot stage: parse config file finish.cfg count %d", g_serviceSpace.serviceCount);
    HookMgrExecute(GetBootStageHookMgr(), INIT_POST_CFG_LOAD, (void *)&timingStat, (void *)&options);

    IsEnableSandbox();

    PrelinkReady();
    SetRootUid();

    // execute init
    PostInitTriggers();
    clock_gettime(CLOCK_MONOTONIC, &(g_bootJob.startTime));
}

void SystemRun(void)
{
    StartParamService();
}

#ifdef INIT_FEATURE_SUPPORT_SASPAWN
static bool IsEnableSaspawn(void)
{
    char value [MAX_BUFFER_LEN] = {0};
    unsigned int len = MAX_BUFFER_LEN;
    if (SystemReadParam("const.startup.saspawn_enable", value, &len) == 0) {
        if (strcmp(value, "true") == 0) {
            g_enableSaspawn = true;
        }
    }
    INIT_LOGI("IsEnableSaspawn = %d", g_enableSaspawn);
    return g_enableSaspawn;
}

bool GetEnableSaspawn(void)
{
    return g_enableSaspawn;
}

static void ParseAllSoLibrary(const cJSON *root)
{
    cJSON *importAttr = cJSON_GetObjectItemCaseSensitive(root, "preload");
    if (!cJSON_IsArray(importAttr)) {
        free(tmpParamValue);
        return;
    }

    int importAttrSize = cJSON_GetArraySize(importAttr);
    for (int i = 0; i < importAttrSize; i++) {
        cJSON *importItem = cJSON_GetArrayItem(importAttr, i);
        if (!cJSON_IsString(importItem)) {
            INIT_LOGE("Invalid ytpe of import item. should be string");
            break;
        }
        char *importContent = cJSON_GetStringValue(importItem);
        if (importContent == NULL) {
            INIT_LOGE("Cannot get import config file");
            break;
        }

        INIT_LOGI("Import %s ...", importContent);
        void* handle = dlopen(importContent, RTLD_LAZY);
        INIT_ERROR_CHECK(handle != NULL, continue, "failed dlopen load library errno:%{public}s", dlerror());
    }
}

int DlopenSoLibrary(const char *configFile)
{
    INIT_LOGV("Parse init configs form %s", configFile);
    char *fileBuf = ReadFileToBuf(configFile);
    INIT_ERROR_CHECK(fileBuf != NULL, return -1, "Cfg error, %s not found", configFile);

    cJSON *fileRoot = cJSON_Parse(fileBuf);
    INIT_ERROR_CHECK(fileRoot != NULL, free(fileBuf);
        return -1, "Cfg error, failed to parse json %s", configFile);
    
    ParseAllSoLibrary(fileRoot);

    cJSON_Delete(fileRoot);
    free(fileBuf);
    return 0;
}
#endif
