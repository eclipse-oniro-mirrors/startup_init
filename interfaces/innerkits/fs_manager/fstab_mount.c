/*
 * Copyright (c) 2021 Huawei Device Co., Ltd.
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

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <signal.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <linux/limits.h>
#include "beget_ext.h"
#include "bootstage.h"
#include "fs_manager/fs_manager.h"
#include "hookmgr.h"
#include "list.h"
#include "init_modulemgr.h"
#include "init_utils.h"
#include "param/init_param.h"
#include "securec.h"
#include "switch_root.h"
#ifdef SUPPORT_HVB
#include "fs_dm.h"
#include "dm_verity.h"
#include "fs_hvb.h"
#endif
#include "init_filesystems.h"
#ifdef EROFS_OVERLAY
#include "erofs_mount_overlay.h"
#include "dm_merge_overlay.h"
#endif
#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

#define FS_MANAGER_BUFFER_SIZE 512
#define BLOCK_SIZE_BUFFER (64)
#define RESIZE_BUFFER_SIZE 1024
#define MAX_GC_ALLOWANCE 100
#define GCALLOWANCE_INCREASE 10
#define ME_STATE_SIZE_BUFFER 32
#define ME_BLOCK_NAME_SIZE_BUFFER 256
#define SLEEP_TIME_10MS (1000 * 10)
#define ME_STATE_OK 22873
#define ME_STATE_DISABLED 27242
#define BASE_DECIMAL 10
#define MAX_DEFAULT_BOOT_DEVICE_LEN 128

#ifdef SUPPORT_HVB
#define PARTITION_USERDATA_PATH "/dev/block/by-name/userdata"
#endif

const off_t PARTITION_ACTIVE_SLOT_OFFSET = 1024;
const off_t PARTITION_ACTIVE_SLOT_SIZE = 4;
int g_bootSlots = -1;
int g_currentSlot = -1;

__attribute__((weak)) void InitPostMount(int rc, struct FstabItem *fstabItem)
{
}

__attribute__((weak)) void InitTimerControl(bool isSuspend)
{
}

__attribute__((weak)) int NeedDoAllResize(const unsigned int fsManagerFlags)
{
    BEGET_LOGW("kdump: static");
    return RESIZE_NORMAL;
}

#ifdef SUPPORT_HVB
#ifdef SUPPORT_PATCH
__attribute__((weak)) int InitQuickfix(const Fstab *fstab, struct hvb_cert *cert, bool isDmVerityEnable)
{
    BEGET_LOGW("active virtual InitQuickfix");
    return 0;
}
#endif
#endif

__attribute__((weak)) char *GetExtraFsckOption(void)
{
    BEGET_LOGW("get extra fsck option: static");
    return NULL;
}

#define REPAIR_ANIM_BIN "/system/bin/fsck_animation"
#define FULL_FSCK_PATTERN "FULL_FSCK"
#define FSCK_PROGRESS_PREFIX "[FSCK] Check node"
#define FSCK_LINE_CAP 1024
#define FSCK_STOP_GRACE_MS 1000

static int ExecCommand(int argc, char **argv);
static void RedirectToStdFd(int fd);

typedef struct {
    pid_t animation;
    int animationInput;
    bool animChecked;
    bool animFailed;
    bool droppingLine;
    char line[FSCK_LINE_CAP];
    size_t used;
} FsckDisplay;

static void FsckClose(int *fd)
{
    if (fd != NULL && *fd >= 0) {
        (void)close(*fd);
        *fd = -1;
    }
}

static int FsckNonblock(int fd)
{
    int flags = fcntl(fd, F_GETFL);
    if (flags < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static int FsckTryWait(pid_t pid, int *status)
{
    pid_t rc;
    do {
        rc = waitpid(pid, status, WNOHANG);
    } while (rc < 0 && errno == EINTR);
    if (rc == pid) {
        return 1;
    }
    return rc == 0 ? 0 : -1;
}

static bool FsckWaitPid(pid_t pid, int durationMs)
{
    for (int i = 0; i <= durationMs / 10; ++i) {
        int status;
        if (FsckTryWait(pid, &status) != 0) {
            return true;
        }
        (void)poll(NULL, 0, 10);
    }
    return false;
}

INIT_STATIC int FsckAddAnimGroup(const char *groupName)
{
    struct group *groupInfo = getgrnam(groupName);
    BEGET_ERROR_CHECK(groupInfo != NULL, return -1,
        "fsck repair: getgrnam %s failed, errno: %d", groupName, errno);
    gid_t targetGid = groupInfo->gr_gid;

    int groupCount = getgroups(0, NULL);
    BEGET_ERROR_CHECK(groupCount >= 0, return -1,
        "fsck repair: getgroups count failed, errno: %d", errno);

    gid_t *groupList = (gid_t *)malloc((groupCount + 1) * sizeof(gid_t));
    BEGET_ERROR_CHECK(groupList != NULL, return -1,
        "fsck repair: malloc group list failed, errno: %d", errno);

    groupCount = getgroups(groupCount, groupList);
    if (groupCount < 0) {
        BEGET_LOGE("fsck repair: getgroups list failed, errno: %d", errno);
        free(groupList);
        return -1;
    }

    for (int i = 0; i < groupCount; i++) {
        if (groupList[i] == targetGid) {
            free(groupList);
            return 0;
        }
    }

    groupList[groupCount] = targetGid;
    if (setgroups(groupCount + 1, groupList) != 0) {
        BEGET_LOGE("fsck repair: setgroups failed, errno: %d", errno);
        free(groupList);
        return -1;
    }

    free(groupList);
    return 0;
}

INIT_STATIC void FsckStartAnimation(FsckDisplay *display)
{
    if (display->animChecked || display->animFailed) {
        return;
    }
    display->animChecked = true;
    if (access(REPAIR_ANIM_BIN, F_OK) != 0) {
        BEGET_LOGW("fsck repair: animation binary %s not exist, skip", REPAIR_ANIM_BIN);
        display->animFailed = true;
        return;
    }
    int input[2] = { -1, -1 };
    if (pipe(input) < 0 || FsckNonblock(input[1]) < 0) {
        FsckClose(&input[0]);
        FsckClose(&input[1]);
        BEGET_LOGE("fsck repair: animation pipe failed, errno: %d", errno);
        display->animFailed = true;
        return;
    }
    pid_t pid = fork();
    if (pid == 0) {
        (void)close(input[1]);
        if (dup2(input[0], STDIN_FILENO) < 0) {
            _exit(126);
        }
        FsckClose(&input[0]);
        if (FsckAddAnimGroup("graphics") != 0) {
            BEGET_LOGE("fsck repair: add graphics group failed");
        }
        if (FsckAddAnimGroup("composer_host") != 0) {
            BEGET_LOGE("fsck repair: add composer_host group failed");
        }
        BEGET_LOGI("fsck repair: execl %s", REPAIR_ANIM_BIN);
        execl(REPAIR_ANIM_BIN, REPAIR_ANIM_BIN, (char *)NULL);
        BEGET_LOGE("fsck repair: execl %s failed, errno: %d", REPAIR_ANIM_BIN, errno);
        _exit(127);
    }
    FsckClose(&input[0]);
    if (pid < 0) {
        FsckClose(&input[1]);
        BEGET_LOGE("fsck repair: fork animation failed, errno: %d", errno);
        display->animFailed = true;
        return;
    }
    display->animation = pid;
    display->animationInput = input[1];
    BEGET_LOGI("fsck repair: animation forked, pid: %d", pid);
}

INIT_STATIC void FsckSendProgress(FsckDisplay *display)
{
    if (display->animationInput < 0 || display->used == 0) {
        return;
    }
    if (strncmp(display->line, FSCK_PROGRESS_PREFIX, strlen(FSCK_PROGRESS_PREFIX)) != 0) {
        return;
    }
    display->line[display->used] = '\n';
    ssize_t rc;
    do {
        rc = write(display->animationInput, display->line, display->used + 1);
    } while (rc < 0 && errno == EINTR);
    if (rc < 0 && errno != EAGAIN && errno != EWOULDBLOCK) {
        BEGET_LOGW("fsck repair: animation input write failed, errno: %d", errno);
        FsckClose(&display->animationInput);
    }
}

INIT_STATIC void FsckHandleLine(FsckDisplay *display)
{
    display->line[display->used] = '\0';
    BEGET_LOGI("fsck: %s", display->line);
    if (!display->animChecked && !display->animFailed) {
        if (strstr(display->line, FULL_FSCK_PATTERN) != NULL) {
            FsckStartAnimation(display);
        }
    }
    if (display->animationInput >= 0) {
        FsckSendProgress(display);
    }
    display->used = 0;
}

INIT_STATIC void FsckConsumeByte(FsckDisplay *display, char byte)
{
    if (byte == '\n' || byte == '\r') {
        if (!display->droppingLine && display->used > 0) {
            FsckHandleLine(display);
        }
        display->droppingLine = false;
        display->used = 0;
    } else if (!display->droppingLine) {
        if (display->used + 1 < sizeof(display->line)) {
            display->line[display->used++] = byte;
        } else {
            display->line[display->used] = '\0';
            BEGET_LOGI("fsck: %s", display->line);
            display->droppingLine = true;
            display->used = 0;
            BEGET_LOGW("fsck line too long; skip to newline");
        }
    }
}

INIT_STATIC void FsckStopAnimation(FsckDisplay *display)
{
    FsckClose(&display->animationInput);
    if (display->animation <= 0) {
        return;
    }
    pid_t pid = display->animation;
    if (!FsckWaitPid(pid, FSCK_STOP_GRACE_MS)) {
        (void)kill(pid, SIGTERM);
        BEGET_LOGW("fsck repair: animation pid %d not exited in 1s, SIGTERM sent", (int)pid);
    }
    display->animation = -1;
}

static int FsckDecodeStatus(int status)
{
    if (WIFEXITED(status)) {
        BEGET_LOGI("fsck exit code %d", WEXITSTATUS(status));
        return WEXITSTATUS(status);
    }
    if (WIFSIGNALED(status)) {
        BEGET_LOGE("fsck terminated by signal %d; continue boot", WTERMSIG(status));
    }
    return -1;
}

INIT_STATIC void FsckReadOutput(int fd, FsckDisplay *display)
{
    char buffer[FSCK_LINE_CAP];
    do {
        ssize_t n = read(fd, buffer, sizeof(buffer));
        if (n <= 0) {
            if (n < 0 && errno == EINTR) {
                continue;
            }
            break;
        }
        for (ssize_t i = 0; i < n; ++i) {
            FsckConsumeByte(display, buffer[i]);
        }
    } while (1);
    if (!display->droppingLine && display->used > 0) {
        FsckHandleLine(display);
    }
}

INIT_STATIC int RunFsckWithAnimation(int argc, char **argv)
{
    BEGET_CHECK(!(argc <= 0 || argv == NULL || argv[0] == NULL), return -1);

    int pipeFds[2] = { -1, -1 };
    if (pipe2(pipeFds, O_CLOEXEC) < 0) {
        BEGET_LOGE("fsck repair: pipe2 failed, errno: %d, fallback to ExecCommand", errno);
        return ExecCommand(argc, argv);
    }

    BEGET_LOGI("Execute %s begin", argv[0]);
    pid_t pid = fork();
    if (pid < 0) {
        BEGET_LOGE("Fork new process to fsck failed: %d", errno);
        FsckClose(&pipeFds[0]);
        FsckClose(&pipeFds[1]);
        return -1;
    }
    if (pid == 0) {
        (void)close(pipeFds[0]);
        RedirectToStdFd(pipeFds[1]);
        BEGET_LOGI("fsck repair: execv %s", argv[0]);
        execv(argv[0], argv);
        BEGET_LOGE("fsck repair: execv %s failed, errno: %d", argv[0], errno);
        _exit(1);
    }
    (void)close(pipeFds[1]);

    FsckDisplay display = {0};
    display.animation = -1;
    display.animationInput = -1;

    FsckReadOutput(pipeFds[0], &display);
    (void)close(pipeFds[0]);

    int status = 0;
    waitpid(pid, &status, 0);
    int result = FsckDecodeStatus(status);

    FsckStopAnimation(&display);
    return result;
}

static const SUPPORTED_FILE_SYSTEM supportedFileSystems[] = {
    { "ext4", 0 },
    { "f2fs", 1 },
    { "overlay", 0 },
    { NULL, 0 }
};

static void **extendedFileSystems_ = NULL;

void InitSetExtendedFileSystems(const SUPPORTED_FILE_SYSTEM *extendedFileSystems[])
{
    extendedFileSystems_ = (void **)extendedFileSystems;
}

static const SUPPORTED_FILE_SYSTEM *GetSupportedFileSystemInfo(const char *fsType)
{
    return (const SUPPORTED_FILE_SYSTEM *)OH_ExtendableStrDictGet((void **)supportedFileSystems,
           sizeof(SUPPORTED_FILE_SYSTEM), fsType, 0, extendedFileSystems_);
}

static bool IsSupportedDataType(const char *fsType)
{
    const SUPPORTED_FILE_SYSTEM *item = GetSupportedFileSystemInfo(fsType);
    if (item == NULL) {
        return false;
    }
    if (item->for_userdata) {
        return true;
    }
    return false;
}

bool IsSupportedFilesystem(const char *fsType)
{
    const SUPPORTED_FILE_SYSTEM *item = GetSupportedFileSystemInfo(fsType);
    if (item == NULL) {
        return false;
    }
    return true;
}

/* 1024(stdout buffer size) - 256(log tag max size approximately) */
#define LOG_LINE_SZ 768
#define PIPE_FDS 2

static void LogToKmsg(int fd)
{
    char buffer[LOG_LINE_SZ] = {0};
    int lineMaxSize = LOG_LINE_SZ - 1;
    int pos = 0;

    do {
        ssize_t lineSize = read(fd, buffer, lineMaxSize);
        if (lineSize < 0) {
            BEGET_LOGE("failed read, errno: %d", errno);
            break;
        }
        if (!lineSize) {
            /* No more lines, just break */
            break;
        }
        if (lineSize > lineMaxSize) {
            BEGET_LOGE("Invalid read size, ret: %d is larger than buffer size: %d", lineSize, lineMaxSize);
            lineSize = lineMaxSize;
        }
        /* Make sure that each line terminates with '\0' */
        buffer[lineSize] = '\0';
        int posStart = 0;
        for (pos = posStart; pos < lineSize; pos++) {
            if (buffer[pos] == '\n') {
                buffer[pos] = '\0';
                BEGET_LOGI("%s", &buffer[posStart]);
                posStart = pos + 1;
            }
        }
        if (posStart < pos) {
            BEGET_LOGI("%s", &buffer[posStart]);
        }
    } while (1);
    (void)close(fd);
}

static void RedirectToStdFd(int fd)
{
    if (dup2(fd, STDOUT_FILENO) < 0) {
        BEGET_LOGE("failed dup2 stdout, errno: %d, just continue", errno);
    }
    if (dup2(fd, STDERR_FILENO) < 0) {
        BEGET_LOGE("failed dup2 stderr, errno: %d, just continue", errno);
    }
    (void)close(fd);
}

static int ExecCommand(int argc, char **argv)
{
    BEGET_CHECK(!(argc == 0 || argv == NULL || argv[0] == NULL), return -1);

    bool logToKmsg = false;
    int pipeFds[PIPE_FDS];
    if (pipe2(pipeFds, O_CLOEXEC) < 0) {
        BEGET_LOGE("failed create pipe, errno: %d, just continue", errno);
    } else {
        logToKmsg = true;
    }

    BEGET_LOGI("Execute %s begin", argv[0]);
    pid_t pid = fork();
    BEGET_ERROR_CHECK(pid >= 0, return -1, "Fork new process to format failed: %d", errno);
    if (pid == 0) {
        if (logToKmsg) {
            (void)close(pipeFds[0]);
            RedirectToStdFd(pipeFds[1]);
        }
        execv(argv[0], argv);
        BEGET_LOGE("failed execv, errno: %d", errno);
        exit(-1);
    }
    if (logToKmsg) {
        (void)close(pipeFds[1]);
        LogToKmsg(pipeFds[0]);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    if (WIFEXITED(status)) {
        BEGET_LOGI("Execute success, status: %d, command: %s", WEXITSTATUS(status), argv[0]);
        return WEXITSTATUS(status);
    }
    BEGET_LOGE("failed execute %s", argv[0]);
    return -1;
}

int DoFormat(const char *devPath, const char *fsType)
{
    if (devPath == NULL || fsType == NULL) {
        return -1;
    }

    if (!IsSupportedFilesystem(fsType)) {
        BEGET_LOGE("Do not support filesystem \" %s \"", fsType);
        return -1;
    }
    int ret = 0;
    if (strcmp(fsType, "ext4") == 0) {
        char blockSizeBuffer[BLOCK_SIZE_BUFFER] = {0};
        const unsigned int blockSize = 4096;
        ret = snprintf_s(blockSizeBuffer, BLOCK_SIZE_BUFFER, BLOCK_SIZE_BUFFER - 1, "%u", blockSize);
        BEGET_ERROR_CHECK(ret != -1, return -1, "failed build block size buffer");

        char *formatCmds[] = {
            "/bin/mke2fs", "-F", "-t", (char *)fsType, "-b", blockSizeBuffer, (char *)devPath, NULL
        };
        int argc = ARRAY_LENGTH(formatCmds);
        char **argv = (char **)formatCmds;
        ret = ExecCommand(argc, argv);
    } else if (IsSupportedDataType(fsType)) {
#ifdef __MUSL__
        char *formatCmds[] = {
            "/bin/mkfs.f2fs", "-d1", "-O", "encrypt", "-O", "quota", "-O", "verity", "-O", "project_quota,extra_attr",
            "-O", "sb_checksum", (char *)devPath, NULL
        };
#else
        char *formatCmds[] = {
            "/bin/make_f2fs", "-d1", "-O", "encrypt", "-O", "quota", "-O", "verity",  "-O", "project_quota,extra_attr",
            "-O", "sb_checksum", (char *)devPath, NULL
        };
#endif
        int argc = ARRAY_LENGTH(formatCmds);
        char **argv = (char **)formatCmds;
        ret = ExecCommand(argc, argv);
    }
    return ret;
}

MountStatus GetMountStatusForMountPoint(const char *mp)
{
    if (mp == NULL) {
        return MOUNT_ERROR;
    }
    char buffer[FS_MANAGER_BUFFER_SIZE] = {0};
    const int expectedItems = 6;
    int count = 0;
    char **mountItems = NULL;
    MountStatus status = MOUNT_ERROR;
    bool found = false;

    FILE *fp = fopen("/proc/mounts", "r");
    BEGET_CHECK(fp != NULL, return status);

    while (fgets(buffer, sizeof(buffer) - 1, fp) != NULL) {
        size_t n = strlen(buffer);
        if (buffer[n - 1] == '\n') {
            buffer[n - 1] = '\0';
        }
        mountItems = SplitStringExt(buffer, " ", &count, expectedItems);
        if (mountItems != NULL && count == expectedItems) {
            // Second item in /proc/mounts is mount point
            if (strcmp(mountItems[1], mp) == 0) {
                FreeStringVector(mountItems, count);
                found = true;
                break;
            }
            FreeStringVector(mountItems, count);
        }
    }
    if (found) {
        status = MOUNT_MOUNTED;
    } else if (feof(fp) > 0) {
        status = MOUNT_UMOUNTED;
    }
    (void)fclose(fp);
    fp = NULL;
    return status;
}

#define MAX_RESIZE_PARAM_NUM 20
static int BuildResizeArgs(const FstabItem *item, const unsigned long long size, const int kdumpResult,
                           char *argv[], char *sizeStr)
{
    char *file = "/system/bin/resize.f2fs";
    int argc = 0;

    argv[argc++] = file;
    if (item->fsManagerFlags & FS_MANAGER_PROJQUOTA) {
        argv[argc++] = "-O";
        argv[argc++] = "extra_attr,project_quota";
    }
    if (item->fsManagerFlags & FS_MANAGER_CASEFOLD) {
        argv[argc++] = "-O";
        argv[argc++] = "casefold";
        argv[argc++] = "-C";
        argv[argc++] = "utf8";
    }
    if (item->fsManagerFlags & FS_MANAGER_COMPRESSION) {
        argv[argc++] = "-O";
        argv[argc++] = "extra_attr,compression";
    }
    if (item->fsManagerFlags & FS_MANAGER_DEDUP) {
        argv[argc++] = "-O";
        argv[argc++] = "extra_attr,dedup";
    }
    if (kdumpResult == RESIZE_META_NO_CHANGE) {
        BEGET_LOGI("add --meta-no-change para for resize");
        argv[argc++] = "--meta-no-change";
    }

    if (size != 0) {
        unsigned long long realSize = size *
            ((unsigned long long)RESIZE_BUFFER_SIZE * RESIZE_BUFFER_SIZE / FS_MANAGER_BUFFER_SIZE);
        int len = sprintf_s(sizeStr, RESIZE_BUFFER_SIZE, "%llu", realSize);
        if (len <= 0) {
            BEGET_LOGE("Write buffer size failed.");
        }
        argv[argc++] = "-t";
        argv[argc++] = sizeStr;
    }

    argv[argc++] = (char*)(item->deviceName);
    return argc;
}

static int DoResizeF2fs(FstabItem *item, const unsigned long long size)
{
    char *file = "/system/bin/resize.f2fs";
    char sizeStr[RESIZE_BUFFER_SIZE] = {0};
    char *argv[MAX_RESIZE_PARAM_NUM] = {NULL};

    int kdumpResult = NeedDoAllResize(item->fsManagerFlags);
    if (kdumpResult == NO_NEED_RESIZE) {
        BEGET_LOGI("no need do resize, because kdump has done");
        return -1;
    }

    BEGET_ERROR_CHECK(access(file, F_OK) == 0, return -1, "resize.f2fs is not exists.");

    int argc = BuildResizeArgs(item, size, kdumpResult, argv, sizeStr);

    BEGET_ERROR_CHECK(argc <= MAX_RESIZE_PARAM_NUM, return -1, "argc: %d is too big.", argc);
    int ret = ExecCommand(argc, argv);
    if (ret == 0) {
        BEGET_LOGI("resize success.");
        return ret;
    }
    (void)DoMountOneItem(item, NULL);
    int umountRet = umount(item->mountPoint);
    BEGET_LOGE("umount %s before retry resize, ret=%d, errno=%d", item->mountPoint, umountRet, errno);
    return ExecCommand(argc, argv);
}

#define MAX_FSCK_PARAM_NUM 20
int DoFsckF2fs(FstabItem *item)
{
    char *file = "/system/bin/fsck.f2fs";
    BEGET_ERROR_CHECK(access(file, F_OK) == 0, return -1, "fsck.f2fs is not exists.");
    char *argv[MAX_FSCK_PARAM_NUM] = {NULL};
    int argc = 0;
    char *extraOpt = NULL;

    argv[argc++] = file;
    argv[argc++] = "-p1";
    if (item->fsManagerFlags & FS_MANAGER_PROJQUOTA) {
        argv[argc++] = "-O";
        argv[argc++] = "extra_attr,project_quota";
    }
    if (item->fsManagerFlags & FS_MANAGER_CASEFOLD) {
        argv[argc++] = "-O";
        argv[argc++] = "casefold";
        argv[argc++] = "-C";
        argv[argc++] = "utf8";
    }
    if (item->fsManagerFlags & FS_MANAGER_COMPRESSION) {
        argv[argc++] = "-O";
        argv[argc++] = "extra_attr,compression";
    }
    if (item->fsManagerFlags & FS_MANAGER_DEDUP) {
        argv[argc++] = "-O";
        argv[argc++] = "extra_attr,dedup";
    }
    extraOpt = GetExtraFsckOption();
    if (extraOpt) {
        argv[argc++] = extraOpt;
    }
    argv[argc++] = (char*)(item->deviceName);
    BEGET_ERROR_CHECK(argc <= MAX_FSCK_PARAM_NUM, return -1, "argc: %d is too big.", argc);

    InitTimerControl(true);
    if (access(REPAIR_ANIM_BIN, F_OK) != 0) {
        int ret = ExecCommand(argc, argv);
        InitTimerControl(false);
        return ret;
    }
    int ret = RunFsckWithAnimation(argc, argv);
    InitTimerControl(false);
    return ret;
}

static int DoResizeExt(const char* device, const unsigned long long size)
{
    char *file = "/system/bin/resize2fs";
    BEGET_ERROR_CHECK(access(file, F_OK) == 0, return -1, "resize2fs is not exists.");

    int ret = 0;
    if (size == 0) {
        char *cmd[] = {
            file, "-f", (char *)device, NULL
        };
        int argc = ARRAY_LENGTH(cmd);
        char **argv = (char **)cmd;
        ret = ExecCommand(argc, argv);
    } else {
        char sizeStr[RESIZE_BUFFER_SIZE] = {0};
        int len = sprintf_s(sizeStr, RESIZE_BUFFER_SIZE, "%lluM", size);
        if (len <= 0) {
            BEGET_LOGE("Write buffer size failed.");
        }
        char *cmd[] = {
            file, "-f", (char *)device, sizeStr, NULL
        };
        int argc = ARRAY_LENGTH(cmd);
        char **argv = (char **)cmd;
        ret = ExecCommand(argc, argv);
    }
    return ret;
}

static int DoFsckExt(const char* device)
{
    char *file = "/system/bin/e2fsck";
    BEGET_ERROR_CHECK(access(file, F_OK) == 0, return -1, "e2fsck is not exists.");

    char *cmd[] = {
        file, "-y", (char *)device, NULL
    };
    int argc = ARRAY_LENGTH(cmd);
    char **argv = (char **)cmd;
    return ExecCommand(argc, argv);
}

static int Mount(const char *source, const char *target, const char *fsType,
    unsigned long flags, const char *data)
{
    struct stat st = {};
    int rc = 0;

    bool isTrue = source == NULL || target == NULL || fsType == NULL;
    BEGET_ERROR_CHECK(!isTrue, return -1, "Invalid argument for mount.");

    isTrue = stat(target, &st) != 0 && errno != ENOENT;
    BEGET_ERROR_CHECK(!isTrue, return -1, "Cannot get stat of \" %s \", err = %d", target, errno);

    BEGET_CHECK((st.st_mode & S_IFMT) != S_IFLNK, unlink(target)); // link, delete it.

    if (mkdir(target, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH) < 0) {
        BEGET_ERROR_CHECK(errno == EEXIST, return -1, "failed create dir \" %s \", err = %d", target, errno);
    }
    errno = 0;
    if (mount(source, target, fsType, flags, data) != 0) {
        rc = errno;
        BEGET_WARNING_CHECK(errno != EBUSY, rc = 0, "Mount %s to %s busy, ignore", source, target);
    }
    return rc;
}

INIT_STATIC MountResult MountWithCheckpoint(const char *source, const char *target, const char *fsType,
    unsigned long flags, const char *data)
{
    MountResult result = {.rc = -1, .checkpointMountCounter = 0};

    struct stat st = {};

    bool isTrue = source == NULL || target == NULL || fsType == NULL;
    BEGET_ERROR_CHECK(!isTrue, return result, "Invalid argument for mount.");

    isTrue = stat(target, &st) != 0 && errno != ENOENT;
    BEGET_ERROR_CHECK(!isTrue, return result, "Cannot get stat of \" %s \", err = %d", target, errno);

    BEGET_CHECK((st.st_mode & S_IFMT) != S_IFLNK, unlink(target)); // link, delete it.

    if (mkdir(target, S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH) < 0) {
        BEGET_ERROR_CHECK(errno == EEXIST, return result, "failed create dir \" %s \", err = %d", target, errno);
    }

    int gcAllowance = 0;
    int saveErrno = 0;
    do {
        char realData[FS_MANAGER_BUFFER_SIZE] = {0};
        int bytes = snprintf_s(realData, FS_MANAGER_BUFFER_SIZE, FS_MANAGER_BUFFER_SIZE - 1, "%s,%s:%d%%",
            data, "checkpoint=disable", gcAllowance);
        if (bytes <= 0) {
            BEGET_LOGE("build realData failed");
            break;
        }
        result.rc = mount(source, target, fsType, flags, realData);
        saveErrno = errno;
        BEGET_LOGI("MountWithCheckpoint rc:%d errno:%d %s", result.rc, saveErrno, realData);

        if (result.rc != 0 && saveErrno == EBUSY) {
            result.rc = 0;
        }
        result.checkpointMountCounter = (gcAllowance / GCALLOWANCE_INCREASE) + 1;
        gcAllowance += GCALLOWANCE_INCREASE;
    } while (result.rc != 0 && saveErrno == EAGAIN && gcAllowance <= MAX_GC_ALLOWANCE);

    return result;
}

static int GetSlotInfoFromCmdLine(const char *slotInfoName)
{
    char value[MAX_BUFFER_LEN] = {0};
    BEGET_INFO_CHECK(GetParameterFromCmdLine(slotInfoName, value, MAX_BUFFER_LEN) == 0,
        return -1, "Failed to get %s value from cmdline", slotInfoName);
    return atoi(value);
}

static int GetSlotInfoFromBootctrl(off_t offset, off_t size)
{
    char bootctrlDev[MAX_BUFFER_LEN] = {0};
    BEGET_ERROR_CHECK(GetBlockDevicePath("/bootctrl", bootctrlDev, MAX_BUFFER_LEN) == 0,
        return -1, "Failed to get bootctrl device");
    char *realPath = GetRealPath(bootctrlDev);
    BEGET_ERROR_CHECK(realPath != NULL, return -1, "failed get bootctrl device real path");
    int fd = open(realPath, O_RDWR | O_CLOEXEC, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    free(realPath);
    BEGET_ERROR_CHECK(fd >= 0, return -1, "failed open bootctrl device, errno %d", errno);
    BEGET_ERROR_CHECK(lseek(fd, offset, SEEK_SET) >= 0, close(fd); return -1,
        "Failed to lseek bootctrl device fd, errno %d", errno);
    int slotInfo = 0;
    BEGET_INFO_CHECK(read(fd, &slotInfo, sizeof(slotInfo)) == size, close(fd); return -1,
        "Failed to read current slot from bootctrl, errno %d", errno);
    close(fd);
    return slotInfo;
}

int GetBootSlots(void)
{
    if (g_bootSlots != -1) {
        return g_bootSlots;
    }
    g_bootSlots = GetSlotInfoFromCmdLine("bootslots");
    return g_bootSlots;
}

int GetCurrentSlot(void)
{
    if (g_currentSlot != -1) {
        return g_currentSlot;
    }
    // get current slot from cmdline
    int currentSlot = GetSlotInfoFromCmdLine("currentslot");
    BEGET_CHECK_RETURN_VALUE(currentSlot <= 0, currentSlot);
    BEGET_LOGI("No valid slot value found from cmdline, try to get it from bootctrl");

    // get current slot from bootctrl
    return GetSlotInfoFromBootctrl(PARTITION_ACTIVE_SLOT_OFFSET, PARTITION_ACTIVE_SLOT_SIZE);
}

static int GetSlotStatus(void)
{
    static int slotStatus = SLOTSTATUS_INIT;
    if (slotStatus != SLOTSTATUS_INIT) {
        return slotStatus;
    }
    slotStatus = SLOTSTATUS_OTHER;
    do {
        if (GetBootSlots() <= 1) {
            BEGET_LOGE("boot slot not need CheckVabMountInfo");
            break;
        }
        int slot = GetCurrentSlot();
        if (slot <= 0 || slot > MAX_SLOT) {
            BEGET_LOGE("slot value %d is invalid", slot);
            break;
        }
        slotStatus = SLOTSTATUS_VAB;
    } while (0);
    return slotStatus;
}

static int UpdataAndCheckVabMountInfo(FstabItem *item, MountResult *result)
{
    int slot = GetSlotStatus();
    int rc = result == NULL ? 0 : result->rc;
    int counter = result == NULL ? 0 : result->checkpointMountCounter;
    if (slot != SLOTSTATUS_VAB) {
        return 0;
    }
    VabMountInfo mountInfo = {
        .deviceName = item == NULL ? NULL : item->deviceName,
        .fsType = item == NULL ? NULL : item->fsType,
        .result = rc,
        .checkpointMountCounter = counter,
    };
    int ret = HookMgrExecute(GetBootStageHookMgr(), INIT_CHECK_VAB_MOUNTINFO,
        item == NULL ? NULL : (void*)&mountInfo, NULL);
    if (ret != 0) {
        BEGET_LOGE("CheckVabMountInfo failed ");
    }
    return ret;
}

INIT_STATIC int GetDataWithoutCheckpoint(char *fsSpecificData, size_t fsSpecificDataSize,
    char *checkpointData, size_t checkpointDataSize)
{
    if (fsSpecificData == NULL || strstr(fsSpecificData, "checkpoint=disable") == NULL) {
        BEGET_LOGI("Not checkpoint Mount info");
        return -1;
    }
    if (checkpointData == NULL) {
        BEGET_LOGE("invalid outData");
        return -1;
    }
    int flagCount = 0;
    const int maxCount = 15;
    char *splitStr = strdup(fsSpecificData);
    if (splitStr == NULL) {
        BEGET_LOGI("dump fsData failed");
        return -1;
    }
    char **flagsVector = SplitStringExt(splitStr, ",", &flagCount, maxCount);
    if (flagsVector == NULL || flagCount <= 0) {
        free(splitStr);
        BEGET_LOGE("split fsData failed");
        return -1;
    }
    const char *disableCheckpoint = "checkpoint=disable";
    int rc = 0;
    for (int i = 0; i < flagCount; i++) {
        char *p = flagsVector[i];
        if (strncmp(p, disableCheckpoint, strlen(disableCheckpoint)) == 0) {
            continue;
        }
        if (strcmp(checkpointData, "") != 0 &&
            strncat_s(checkpointData, checkpointDataSize, ",", 1) != EOK) {
            BEGET_LOGW("failed append comma.");
            rc = -1;
            break;
        }
        if (strncat_s(checkpointData, checkpointDataSize, p, strlen(p)) != EOK) {
            BEGET_LOGW("failed append mountflags \" %s \", ignore it.", p);
            rc = -1;
            break;
        }
    }
    FreeStringVector(flagsVector, flagCount);
    free(splitStr);
    BEGET_LOGI("removeCheckpoint with fsData %s", fsSpecificData);
    BEGET_LOGI("removeCheckpoint with resultData %s", checkpointData);
    return rc;
}

int DoMountOneItem(FstabItem *item, MountResult *result)
{
    BEGET_LOGI("Mount device %s to %s", item->deviceName, item->mountPoint);
    unsigned long mountFlags;
    char fsSpecificData[FS_MANAGER_BUFFER_SIZE] = {0};
    char checkpointData[FS_MANAGER_BUFFER_SIZE] = {0};
    bool isCheckpoint = false;
    mountFlags = GetMountFlags(item->mountOptions, fsSpecificData, sizeof(fsSpecificData), item->mountPoint);
    
    // 是否包含checkpoint + 文件系统类型
    if (strcmp(item->fsType, "hmfs") == 0 && strstr(fsSpecificData, "checkpoint=disable") != NULL &&
        GetDataWithoutCheckpoint(fsSpecificData, FS_MANAGER_BUFFER_SIZE,
            checkpointData, FS_MANAGER_BUFFER_SIZE) == 0) {
        isCheckpoint = true;
    }
    int retryCount = 3;
    int rc = 0;
    int totalCheckpointCounter = 0;
    while (retryCount-- > 0) {
        if (isCheckpoint) {
            MountResult currResult = MountWithCheckpoint(item->deviceName, item->mountPoint, item->fsType,
                mountFlags, checkpointData);
            rc = currResult.rc;
            totalCheckpointCounter += currResult.checkpointMountCounter;
        } else {
            rc = Mount(item->deviceName, item->mountPoint, item->fsType, mountFlags, fsSpecificData);
        }
        if (rc == 0) {
            break;
        }
        if (FM_MANAGER_FORMATTABLE_ENABLED(item->fsManagerFlags)) {
            BEGET_LOGI("Device is formattable");
            int ret = DoFormat(item->deviceName, item->fsType);
            BEGET_LOGI("End format image ret %d", ret);
            if (ret != 0) {
                continue;
            }
            rc = Mount(item->deviceName, item->mountPoint, item->fsType, mountFlags, fsSpecificData);
            if (rc == 0) {
                break;
            }
        }
        BEGET_LOGE("Mount device %s to %s failed, err = %d, retry", item->deviceName, item->mountPoint, errno);
    }
    if (result != NULL) {
        result->rc = rc;
        result->checkpointMountCounter = totalCheckpointCounter;
    }
    return rc;
}

#ifdef EROFS_OVERLAY
INIT_STATIC int MountErofsOverlayItem(FstabItem *item)
{
    if (!IsOverlayEnable()) {
        return -1;
    }
    if (IsDmMergeOverlayActive()) {
        return DoMountDmMergeErofsOnly(item);
    }
    return DoMountOverlayDevice(item);
}

INIT_STATIC int MountItemByFsType(FstabItem *item, MountResult *result)
{
    if (CheckIsErofs(item->deviceName)) {
        if (strcmp(item->fsType, "erofs") == 0) {
            int rc = MountErofsOverlayItem(item);
            if (rc >= 0) {
                return rc;
            }
            rc = DoMountOneItem(item, result);
            if (rc == 0 && strcmp(item->mountPoint, "/usr") == 0) {
                SwitchRoot("/usr");
            }
            return rc;
        } else {
            BEGET_LOGI("fsType not erofs system, device [%s] skip erofs mount process", item->deviceName);
            return 0;
        }
    }

    if (strcmp(item->fsType, "erofs") != 0) {
        int rc = DoMountOneItem(item, result);
        if (rc == 0 && strcmp(item->mountPoint, "/usr") == 0) {
            SwitchRoot("/usr");
        }
        return rc;
    }

    BEGET_LOGI("fsType is erofs system, device [%s] skip ext4 or hms mount process", item->deviceName);
    return 0;
}
#endif

static int ExecCheckpointHook(FstabItem *item)
{
    int ret = -1;
    do {
        int slot = GetSlotStatus();
        if (slot != SLOTSTATUS_VAB) {
            return 0;
        }

        ret = HookMgrExecute(GetBootStageHookMgr(), INIT_DISABLE_CHECKPOINT, (void*)item, NULL);
        BEGET_LOGI("ExecCheckpointHook ret %d", ret);
    } while (0);

    return ret;
}

bool static ReadMEState()
{
    const char *path = "/sys/kernel/metacrypt/status";
    if (access(path, F_OK) == 0) {
        BEGET_LOGI("Metacrypt status node exists");
        return true;
    }
    BEGET_LOGI("Metacrypt status node doesn't exist");
    return false;
}

static int RecordMEStage()
{
    const char *path = "/sys/kernel/metacrypt/stage";
    char buffer[ME_STATE_SIZE_BUFFER] = {0};
    int fd = open(path, O_RDONLY);
    BEGET_ERROR_CHECK(fd >= 0, return ME_ERROR, "failed open %s, errno %d", path, errno);
    ssize_t bytes = read(fd, buffer, sizeof(buffer) - 1);
    close(fd);
    BEGET_ERROR_CHECK(bytes > 0, return ME_ERROR, "read %s failed, bytes:%zd", path, bytes);
    char *endptr = NULL;
    long val = strtol(buffer, &endptr, BASE_DECIMAL);
    BEGET_ERROR_CHECK(endptr != buffer && *endptr == '\0' && val >= INT_MIN && val <= INT_MAX,
                     return ME_ERROR, "Invalid stage value: %s", buffer);
    BEGET_LOGE("ME error status %ld", val);
    return ME_ERROR;
}

static int WaitMEDriver()
{
    BEGET_LOGI("Wait for ME status");
    const char *path = "/sys/kernel/metacrypt/status";
    int state = 0;
    int fd = open(path, O_RDONLY);
    BEGET_ERROR_CHECK(fd >= 0, return ME_ERROR, "failed open %s, errno %d", path, errno);
    while (state != ME_STATE_OK) {
        char buffer[ME_STATE_SIZE_BUFFER] = {0};
        ssize_t bytes = read(fd, buffer, sizeof(buffer) - 1);
        BEGET_ERROR_CHECK(bytes > 0, close(fd);
            return ME_ERROR, "read %s failed, bytes:%zd", path, bytes);

        char *endptr = NULL;
        long val = strtol(buffer, &endptr, BASE_DECIMAL);
        BEGET_ERROR_CHECK(endptr != buffer && *endptr == '\0' && val >= INT_MIN && val <= INT_MAX, close(fd);
                    return ME_ERROR, "Invalid stage value: %s", buffer);
        state = (int)val;

        BEGET_ERROR_CHECK(state >= 0, close(fd);
            return RecordMEStage(), "ME Driver state: %d, panic", state);
        BEGET_WARNING_CHECK(state != ME_STATE_DISABLED, close(fd);
            return ME_DISABLE, "ME Driver state: %d, no Medate", state);
        usleep(SLEEP_TIME_10MS);
    }
    close(fd);
    BEGET_LOGI("WaitMEDriver ready");
    return ME_ENABLE;
}

#ifdef SUPPORT_HVB
static int SymlinkUtil(const char *source, const char *target)
{
    BEGET_LOGI("unlink %s", target);
    if (unlink(target) != 0) {
        BEGET_LOGE("failed unlink \" %s \", err = %d", target, errno);
    }
    BEGET_LOGI("unlink finish, symlink %s->%s", source, target);
    if (symlink(source, target) != 0) {
        BEGET_LOGE("failed link \" %s \" to \" %s \", err = %d", source, target, errno);
        return errno;
    }
    BEGET_LOGI("symlink %s->%s success", source, target);
    return 0;
}
#endif

int UpdateUserDataMEDevice(FstabItem *item)
{
    if (!ReadMEState()) {
        return 0;
    }
    int state = WaitMEDriver();
    BEGET_CHECK(state != 1, return 0);
    BEGET_ERROR_CHECK(state >= 0, return -1, "failed WaitMEDriver");
    BEGET_LOGI("update metadata encrypt device %s", item->deviceName);
    const char *path = "/sys/kernel/metacrypt/dm_path";
    BEGET_ERROR_CHECK(access(path, F_OK) == 0, return -1, "failed access path");

    char buffer[ME_BLOCK_NAME_SIZE_BUFFER] = {0};
    int fd = open(path, O_RDONLY);
    BEGET_ERROR_CHECK(fd >= 0, return -1, "failed open %s, errno %d", path, errno);
    ssize_t bytes = read(fd, buffer, sizeof(buffer) - 1);
    if (bytes <= 0) {
        BEGET_LOGE("read %s failed, bytes:%zd", path, bytes);
        close(fd);
        return -1;
    }
    BEGET_LOGI("read dm path %s", buffer);
    close(fd);

#ifdef SUPPORT_HVB
    fd = open(DEVICE_MAPPER_PATH, O_RDWR | O_CLOEXEC);
    BEGET_ERROR_CHECK(fd >= 0, return -1, "error 0x%x, open %s", errno, DEVICE_MAPPER_PATH);
    char *dmDevPath = NULL;
    int rc = GetDmDevPath(fd, &dmDevPath, buffer);
    if (rc != 0) {
        BEGET_LOGE("error 0x%x, get dm dev fail", rc);
        close(fd);
        return -1;
    }
    close(fd);
    BEGET_LOGI("get dm dev path %s", dmDevPath);
    WaitForFile(dmDevPath, WAIT_MAX_SECOND);
    (void)SymlinkUtil(dmDevPath, PARTITION_USERDATA_PATH);
    if (strcmp("/dev/block/by-name/userdata", item->deviceName) != 0) {
        (void)SymlinkUtil(dmDevPath, item->deviceName);
        return 0;
    }
    char defaultName[MAX_DEFAULT_BOOT_DEVICE_LEN] = {0};
    int ret = GetParameterFromCmdLine("default_boot_device", defaultName, MAX_DEFAULT_BOOT_DEVICE_LEN);
    BEGET_ERROR_CHECK(ret == 0, return 0, "Failed get default_boot_device value from cmdline err:%d", ret);
    char target[MAX_BUFFER_LEN] = {0};
    ret = snprintf_s(target, MAX_BUFFER_LEN, MAX_BUFFER_LEN - 1,
        "/dev/block/platform/%s/by-name/userdata", defaultName);
    BEGET_ERROR_CHECK(ret > 0, return 0, "Failed  snprintf_s  err:%d", ret);
    (void)SymlinkUtil(dmDevPath, target);
#endif
    return 0;
}

int MountOneItem(FstabItem *item)
{
    if (item == NULL) {
        return -1;
    }
    if (item->mountPoint != NULL && strcmp(item->mountPoint, "/preload") == 0) {
        int maintenance = InRepairMode();
        if (maintenance == MAINTENANCE_RECOVERY_TYPE || maintenance == MAINTENANCE_RECOVERY_COMPLETE_TYPE) {
            BEGET_LOGI("Skip mounting preload partition in maintenance mode.");
            return 0;
        }
    }
    if (!IsSupportedFilesystem(item->fsType)) {
        BEGET_LOGW("Unsupported file system \" %s \"", item->fsType);
        return 0;
    }
    if (FM_MANAGER_WAIT_ENABLED(item->fsManagerFlags)) {
        WaitForFile(item->deviceName, WAIT_MAX_SECOND);
    }

    int disableCheckpointRet = -1;
    if (item->mountPoint == NULL || item->fsType == NULL) {
        BEGET_LOGE("Invalid item");
        return -1;
    }

    if (strcmp(item->mountPoint, "/data") == 0 && IsSupportedDataType(item->fsType)) {
        BEGET_LOGI("INIT_PRE_MOUNT_DATA start");
        HookMgrExecute(GetBootStageHookMgr(), INIT_PRE_MOUNT_DATA, NULL, NULL);
        BEGET_ERROR_CHECK(UpdateUserDataMEDevice(item) == 0, return -1, "failed UpdateUserDataMEDevice");
        int ret = DoFsckF2fs(item);
        if (ret != 0) {
            BEGET_LOGE("failed fsck.f2fs dir %s , ret = %d", item->deviceName, ret);
        }
        ret = DoResizeF2fs(item, 0);
        if (ret != 0) {
            BEGET_LOGE("failed resize.f2fs dir %s , ret = %d", item->deviceName, ret);
        }
        disableCheckpointRet = ExecCheckpointHook(item);
    } else if (strcmp(item->fsType, "ext4") == 0 && strcmp(item->mountPoint, "/data") == 0) {
        int ret = DoResizeExt(item->deviceName, 0);
        if (ret != 0) {
            BEGET_LOGE("failed resize2fs dir %s , ret = %d", item->deviceName, ret);
        }
        ret = DoFsckExt(item->deviceName);
        if (ret != 0) {
            BEGET_LOGE("failed e2fsck dir %s , ret = %d", item->deviceName, ret);
        }
    }

    int rc = 0;
    MountResult result = {.rc = 0, .checkpointMountCounter = 0};
#ifdef EROFS_OVERLAY
    rc = MountItemByFsType(item, &result);
#else
    rc = DoMountOneItem(item, &result);
    if (rc == 0 && (strcmp(item->mountPoint, "/usr") == 0)) {
        SwitchRoot("/usr");
    }
#endif

    if (disableCheckpointRet == 0 && rc == 0) {
        BEGET_LOGI("start health check process");
        HookMgrExecute(GetBootStageHookMgr(), INIT_HEALTH_CHECK_ACTIVE, NULL, NULL);
    }
    UpdataAndCheckVabMountInfo(item, &result);
    InitPostMount(rc, item);
    if (rc != 0) {
        if (FM_MANAGER_NOFAIL_ENABLED(item->fsManagerFlags)) {
            BEGET_LOGE("Mount no fail device %s to %s failed, err = %d", item->deviceName, item->mountPoint, errno);
        } else {
            BEGET_LOGW("Mount %s to %s failed, err = %d. Ignore failure", item->deviceName, item->mountPoint, errno);
            rc = 0;
        }
    } else {
        BEGET_LOGI("Mount %s to %s successful", item->deviceName, item->mountPoint);
    }
    return rc;
}

#if defined EROFS_OVERLAY && defined SUPPORT_HVB
static bool NeedDmVerity(FstabItem *item)
{
    if (CheckIsErofs(item->deviceName)) {
        if (strcmp(item->fsType, "erofs") == 0) {
            return true;
        }
    } else {
        if (strcmp(item->fsType, "erofs") != 0) {
            return true;
        }
    }
    return false;
}
#endif

void FsAdjustPartitionNameBySlot(FstabItem *item)
{
    char buffer[MAX_BUFFER_LEN] = {0};
    g_currentSlot = GetCurrentSlot();
    BEGET_ERROR_CHECK(g_currentSlot > 0 && g_currentSlot <= MAX_SLOT, g_currentSlot = 1,
        "slot value %d is invalid, set default value", g_currentSlot);
    BEGET_ERROR_CHECK(sprintf_s(buffer, sizeof(buffer), "%s_%c", item->deviceName, 'a' + g_currentSlot - 1) > 0,
        return, "failed format partition name suffix, use default partition name");
    if (access(buffer, F_OK) != 0) {
        BEGET_LOGW("not support AB partition: %s", item->deviceName);
        return;
    }
    free(item->deviceName);
    item->deviceName = strdup(buffer);
    if (item->deviceName == NULL) {
        BEGET_LOGE("failed dup devicename");
        return;
    }
    BEGET_LOGI("partition name with slot suffix: %s", item->deviceName);
}

int CheckRequiredAndMount(FstabItem *item, bool required)
{
    int rc = 0;
    if (item == NULL) {
        return -1;
    }

    // Mount partition during second startup.
    if (!required) {
        if (!FM_MANAGER_REQUIRED_ENABLED(item->fsManagerFlags)) {
            BEGET_INFO_CHECK(GetBootSlots() <= 1, FsAdjustPartitionNameBySlot(item),
                "boot slots is %d, now adjust partition name according to current slot", GetBootSlots());
            rc = MountOneItem(item);
        }
        return rc;
    }

    // Mount partition during one startup.
    if (FM_MANAGER_REQUIRED_ENABLED(item->fsManagerFlags)) {
        BEGET_INFO_CHECK(GetBootSlots() <= 1, FsAdjustPartitionNameBySlot(item),
            "boot slots is %d, now adjust partition name according to current slot", GetBootSlots());
#ifdef SUPPORT_HVB
#ifdef EROFS_OVERLAY
        if (!NeedDmVerity(item)) {
            BEGET_LOGI("not need dm verity, do mount item %s", item->deviceName);
            return MountOneItem(item);
        }
#endif
        rc = HvbDmVeritySetUp(item);
        if (rc != 0) {
            BEGET_LOGE("set dm_verity err, ret = 0x%x", rc);
            if (!FM_MANAGER_NOFAIL_ENABLED(item->fsManagerFlags)) {
                rc = 0;
                BEGET_LOGW("DmVeritySetUp fail for %s, ignore error and do not mount", item->deviceName);
            } else {
                BEGET_LOGE("DmVeritySetUp fail for no fail devices %s, error!", item->deviceName);
            }
            return rc;
        }
#endif
        rc = MountOneItem(item);
    }
    return rc;
}

#ifdef SUPPORT_HVB
#ifdef SUPPORT_PATCH
static int ProcessQuickfix(const Fstab *fstab)
{
    struct hvb_cert cert = {0};
    bool ret = HvbDmVerityIsEnable();
    if (ret && FsHvbGetCertByDeviceName(&cert, "patch") != 0) {
        BEGET_LOGE("failed to get patch cert");
        return -1;
    }
    return InitQuickfix(fstab, &cert, ret);
}
#endif
#endif

int MountAllWithFstab(const Fstab *fstab, bool required)
{
    BEGET_CHECK(fstab != NULL, return -1);

    FstabItem *item = NULL;
    int rc = -1;

#ifdef SUPPORT_HVB
    if (required) {
        rc = HvbDmVerityinit(fstab);
        if (rc != 0) {
            BEGET_LOGE("set dm_verity init, ret = 0x%x", rc);
            return rc;
        }
    }
#ifdef SUPPORT_PATCH
    int quickfixRet = ProcessQuickfix(fstab);
    BEGET_LOGI("process quickfix ret = %d", quickfixRet);
#endif
#endif

    for (item = fstab->head; item != NULL; item = item->next) {
        rc = CheckRequiredAndMount(item, required);
        if (required && (rc < 0)) { // Init fail to mount in the first stage and exit directly.
            break;
        }
    }
    UpdataAndCheckVabMountInfo(NULL, NULL);
#ifdef SUPPORT_HVB
    if (required)
        HvbDmVerityFinal();
#endif

    return rc;
}

int MountAllWithFstabFile(const char *fstabFile, bool required)
{
    bool isFile = fstabFile == NULL || *fstabFile == '\0';
    BEGET_CHECK(!isFile, return -1);

    Fstab *fstab = NULL;
    if ((fstab = ReadFstabFromFile(fstabFile, false)) == NULL) {
        BEGET_LOGE("[fs_manager][error] Read fstab file \" %s \" failed\n", fstabFile);
        return -1;
    }

    int rc = MountAllWithFstab(fstab, required);
    if (rc != 0) {
        BEGET_LOGE("[startup_failed]MountAllWithFstab failed %s %d %d %d", fstabFile,
            FSTAB_MOUNT_FAILED, required, rc);
    }
    ReleaseFstab(fstab);
    fstab = NULL;
    return rc;
}

int UmountAllWithFstabFile(const char *fstabFile)
{
    bool isFile = fstabFile == NULL || *fstabFile == '\0';
    BEGET_CHECK(!isFile, return -1);

    Fstab *fstab = NULL;
    fstab = ReadFstabFromFile(fstabFile, false);
    BEGET_ERROR_CHECK(fstab != NULL, return -1, "Read fstab file \" %s \" failed.", fstabFile);

    FstabItem *item = NULL;
    int rc = -1;
    for (item = fstab->head; item != NULL; item = item->next) {
        BEGET_LOGI("Umount %s.", item->mountPoint);
        MountStatus status = GetMountStatusForMountPoint(item->mountPoint);
        if (status == MOUNT_ERROR) {
            BEGET_LOGW("Cannot get mount status of mount point \" %s \"", item->mountPoint);
            continue; // Cannot get mount status, just ignore it and try next one.
        } else if (status == MOUNT_UMOUNTED) {
            BEGET_LOGI("Mount point \" %s \" already unmounted. device path: %s, fs type: %s.",
                item->mountPoint, item->deviceName, item->fsType);
            continue;
        } else {
            rc = umount(item->mountPoint);
            if (rc == -1) {
                BEGET_LOGE("Umount %s failed, device path: %s, fs type: %s, err = %d.",
                    item->mountPoint, item->deviceName, item->fsType, errno);
            } else {
                BEGET_LOGE("Umount %s successfully.", item->mountPoint);
            }
        }
    }
    ReleaseFstab(fstab);
    fstab = NULL;
    return rc;
}

int FsManagerDmRemoveDevice(const char *devName)
{
#ifdef SUPPORT_HVB
    return FsDmRemoveDevice(devName);
#endif
    return 0;
}

int MountOneWithFstabFile(const char *fstabFile, const char *devName, bool required)
{
    bool isFile = fstabFile == NULL || *fstabFile == '\0';
    BEGET_CHECK(!isFile, return -1);

    Fstab *fstab = NULL;
    fstab = ReadFstabFromFile(fstabFile, false);
    BEGET_ERROR_CHECK(fstab != NULL, return -1, "Read fstab file \" %s \" failed.", fstabFile);

    FstabItem *item = NULL;
    int rc = -1;

#ifdef SUPPORT_HVB
    if (required) {
        rc = HvbDmVerityinit(fstab);
        if (rc != 0) {
            BEGET_LOGE("set dm_verity init, ret = 0x%x", rc);
			ReleaseFstab(fstab);
			fstab = NULL;
            return rc;
        }
    }
#endif

    for (item = fstab->head; item != NULL; item = item->next) {
        if (strcmp(item->mountPoint, devName) == 0) {
            rc = CheckRequiredAndMount(item, required);
            break;
        }
    }

#ifdef SUPPORT_HVB
    if (required) {
        HvbDmVerityFinal();
    }
#endif

    ReleaseFstab(fstab);
    fstab = NULL;
    return rc;
}

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
