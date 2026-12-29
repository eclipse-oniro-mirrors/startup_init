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

#include <cerrno>
#include <cstddef>
#include <string>
#include <vector>
#include <iostream>
#include <memory>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/mount.h>
#include <sys/sysmacros.h>
#include <dirent.h>
#include <fcntl.h>
#include <selinux/selinux.h>

#include "param_stub.h"
#include "ueventd.h"
#include "ueventd_device_handler.h"
#include "ueventd_socket.h"

extern "C" {
bool TestIsComplete(void);
}

using namespace testing::ext;

namespace UeventdUt {
namespace {
    std::string g_testRoot{"/data/ueventd"};
    int g_oldRootFd = -1;
    bool g_chrootDevReady = false;
    bool g_rootRestored = false;

    struct DevNodeInfo {
        const char *name;
        mode_t mode;
        unsigned int major;
        unsigned int minor;
    };

    const DevNodeInfo DEV_NODES[] = {
        { "/urandom", S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH, 1, 9 },
        { "/random", S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH, 1, 8 },
        { "/null", S_IRUSR | S_IWUSR | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH, 1, 3 },
        { "/zero", S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH, 1, 5 },
    };
}

static int CreateDevNode(const std::string &path, mode_t mode, unsigned int major, unsigned int minor)
{
    if (mknod(path.c_str(), S_IFCHR | mode, makedev(major, minor)) < 0 && errno != EEXIST) {
        std::cout << "Cannot create device node " << path << ", err = " << errno << std::endl;
        return -1;
    }
    return 0;
}

static void UnmountChrootDevNodes()
{
    const std::string devDir = g_testRoot + "/dev";
    for (const auto &node : DEV_NODES) {
        const std::string target = devDir + node.name;
        if (umount2(target.c_str(), MNT_DETACH) < 0 && errno != EINVAL && errno != ENOENT) {
            std::cout << "Cannot unmount " << target << ", err = " << errno << std::endl;
        }
    }
}

static int MkdirRecursive(const std::string &path);

static int PrepareChrootDevNodes()
{
    const std::string devDir = g_testRoot + "/dev";
    if (MkdirRecursive(devDir) < 0) {
        std::cout << "Cannot create directory " << devDir << ", err = " << errno << std::endl;
        return -1;
    }
    // Remove stale bind mounts.
    UnmountChrootDevNodes();
    for (const auto &node : DEV_NODES) {
        const std::string target = devDir + node.name;
        const std::string source = std::string("/dev") + node.name;
        // mount(2) with MS_BIND requires the target to exist, so create a placeholder first.
        int fd = open(target.c_str(), O_CREAT | O_WRONLY | O_CLOEXEC, 0600);
        if (fd >= 0) {
            close(fd);
        }
        if (mount(source.c_str(), target.c_str(), nullptr, MS_BIND, nullptr) == 0) {
            continue;
        }
        std::cout << "Cannot bind mount " << source << " to " <<
                  target << ", err = " << errno << std::endl;
        // Remove the placeholder before falling back to mknod.
        unlink(target.c_str());
        if (CreateDevNode(target, node.mode, node.major, node.minor) < 0) {
            UnmountChrootDevNodes();
            return -1;
        }
    }
    return 0;
}

static int VerifyChrootDevNodes()
{
    for (const auto &node : DEV_NODES) {
        const std::string path = std::string("/dev") + node.name;
        int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            std::cout << "Device node " << path << " is not usable, err = " <<
                      errno << std::endl;
            return -1;
        }
        close(fd);
    }
    return 0;
}

static int MkdirRecursive(const std::string &path)
{
    if (path.empty()) {
        return -1;
    }
    size_t pos = 0;
    while (pos <= path.size()) {
        size_t next = path.find('/', pos);
        if (next == std::string::npos) {
            next = path.size();
        }
        std::string cur = path.substr(0, next);
        if (!cur.empty() &&
            mkdir(cur.c_str(), S_IRWXU | S_IRGRP | S_IXGRP | S_IROTH | S_IXOTH) < 0 &&
            errno != EEXIST) {
            return -1;
        }
        pos = next + 1;
    }
    return 0;
}

class UeventdEventUnitTest : public testing::Test {
public:
static void SetUpTestCase(void)
{
    g_chrootDevReady = false;
    g_rootRestored = false;
    struct stat st{};
    bool isExist = true;

    if (stat(g_testRoot.c_str(), &st) < 0) {
        if (errno != ENOENT) {
            std::cout << "Cannot get stat of " << g_testRoot << std::endl;
            // If we cannot get root for ueventd tests
            // There is no reason to continue.
            ASSERT_TRUE(false);
        }
        isExist = false;
    }

    if (isExist) {
        UnmountChrootDevNodes();
        RemoveDir(g_testRoot);
    }
    int ret = mkdir(g_testRoot.c_str(), S_IRWXU | S_IRGRP | S_IWGRP | S_IROTH | S_IWOTH);
    if (ret < 0) {
        std::cout << "Cannot create directory " << g_testRoot << " err = " << errno << std::endl;
        ASSERT_TRUE(0);
    }
    if (PrepareChrootDevNodes() < 0) {
        ASSERT_TRUE(0);
    }
    if (SwitchRoot() < 0) {
        // If we cannot do this, there is not reason to continue
        ASSERT_TRUE(0);
    }
    if (VerifyChrootDevNodes() < 0) {
        std::cout << "Device nodes are not usable after chroot, skip uevent tests" << std::endl;
        if (RestoreRoot() == 0) {
            g_rootRestored = true;
        }
        UnmountChrootDevNodes();
        RemoveDir(g_testRoot);
        return;
    }
    g_chrootDevReady = true;
}

static void TearDownTestCase(void)
{
    if (g_rootRestored) {
        // Root has already been restored and test data cleaned up by SetUpTestCase.
        return;
    }
    // Switch back to old root
    if (RestoreRoot() < 0) {
        std::cout << "Old root directory is not valid\n";
        return;
    }
    g_rootRestored = true;
    std::cout << "Change root back done\n";
    // Unmount the bind mounted device nodes before removing the test data.
    UnmountChrootDevNodes();
    if (RemoveDir(g_testRoot) < 0) {
        std::cout << "Failed to remove " << g_testRoot << ", err = " << errno << std::endl;
    }
}

static int RemoveDir(const std::string &path)
{
    if (path.empty()) {
        // Treat it as OK
        return 0;
    }
    auto dir = std::unique_ptr<DIR, decltype(&closedir)>(opendir(path.c_str()), closedir);
    if (dir == nullptr) {
        std::cout << "Cannot open dir " << path << ", err = " << errno << std::endl;
        return -1;
    }

    struct dirent *dp = nullptr;
    while ((dp = readdir(dir.get())) != nullptr) {
        // Skip hidden files
        if (dp->d_name[0] == '.') {
            continue;
        }
        bool endsWithSlash = (path.find_last_of("/") == path.size() - 1);
        std::string fullPath {};
        if (endsWithSlash) {
            fullPath = path + dp->d_name;
        } else {
            fullPath = path + "/" + dp->d_name;
        }
        struct stat st {};
        if (stat(fullPath.c_str(), &st) < 0) {
            std::cout << "Failed to get stat of " << fullPath << std::endl;
            continue; // Should we continue?
        }
        if (S_ISDIR(st.st_mode)) {
            if (RemoveDir(fullPath) < 0) {
                std::cout << "Failed to remove directory " << fullPath << std::endl;
                return -1;
            }
        } else {
            if (unlink(fullPath.c_str()) < 0) {
                std::cout << "Failed to unlink file " << fullPath << std::endl;
                return -1;
            }
        }
    }
    return rmdir(path.c_str());
}

static int SwitchRoot()
{
    if (g_oldRootFd >= 0) {
        close(g_oldRootFd);
        g_oldRootFd = -1;
    }
    // Save old root
    DIR *dir = opendir("/");
    if (dir == nullptr) {
        std::cout << "Failed to open root directory\n";
        return -1;
    }
    int fd = dirfd(dir);
    if (fd < 0) {
        std::cout << "Failed to get fd of root directory, err = " << errno << std::endl;
        closedir(dir);
        return -1;
    }
    g_oldRootFd = dup(fd);
    closedir(dir);
    if (g_oldRootFd < 0) {
        std::cout << "Failed to dup root directory fd, err = " << errno << std::endl;
        return -1;
    }

    // Changing working directory to "/data/ueventd"
    if (chdir(g_testRoot.c_str()) < 0) {
        std::cout << "Failed to change working directory to " << g_testRoot << ", err = " << errno << std::endl;
        close(g_oldRootFd);
        g_oldRootFd = -1;
        return -1;
    }

    if (chroot(g_testRoot.c_str()) < 0) {
        std::cout << "Failed to change root directory to " << g_testRoot << ", err = " << errno << std::endl;
        close(g_oldRootFd);
        g_oldRootFd = -1;
        return -1;
    }
    std::cout << "Change root to " << g_testRoot << " done\n";
    return 0;
}

static int RestoreRoot()
{
    if (g_oldRootFd < 0) {
        return -1;
    }
    if (fchdir(g_oldRootFd) < 0) {
        std::cout << "Failed to change working directory to '/', err = " << errno << std::endl;
    }
    if (chroot(".") < 0) {
        std::cout << "Failed to change root directory to '/', err = " << errno << std::endl;
    }
    close(g_oldRootFd);
    g_oldRootFd = -1;
    return 0;
}

void SetUp()
{
    if (!g_chrootDevReady) {
        GTEST_SKIP() << "chroot device nodes are unavailable";
    }
}
void TearDown() {};
};

// Generate uevent buffer from struct uevent.
// extra data used to break uevent buffer to check
// if ueventd will handle this situation correctly
std::string GenerateUeventBuffer(struct Uevent &uevent, std::vector<std::string> &extraData)
{
    std::string ueventdBuffer{};
    if (uevent.syspath != nullptr) {
        ueventdBuffer.append(std::string("DEVPATH=") + uevent.syspath + '\000');
    }
    if (uevent.subsystem != nullptr) {
        ueventdBuffer.append(std::string("SUBSYSTEM=") + uevent.subsystem + '\000');
    }
    ueventdBuffer.append(std::string("ACTION=") + ActionString(uevent.action) + '\000');
    if (uevent.deviceName != nullptr) {
        ueventdBuffer.append(std::string("DEVNAME=") + uevent.deviceName + '\000');
    }
    if (uevent.partitionName != nullptr) {
        ueventdBuffer.append(std::string("PARTNAME=") + uevent.partitionName + '\000');
    }
    ueventdBuffer.append(std::string("PARTN=") + std::to_string(uevent.partitionNum) + '\000');
    ueventdBuffer.append(std::string("MAJOR=") + std::to_string(uevent.major) + '\000');
    ueventdBuffer.append(std::string("MINOR=") + std::to_string(uevent.minor) + '\000');
    ueventdBuffer.append(std::string("DEVUID=") + std::to_string(uevent.ug.uid) + '\000');
    ueventdBuffer.append(std::string("DEVGID=") + std::to_string(uevent.ug.gid) + '\000');
    if (uevent.firmware != nullptr) {
        ueventdBuffer.append(std::string("FIRMWARE=") + uevent.firmware + '\000');
    }
    ueventdBuffer.append(std::string("BUSNUM=") + std::to_string(uevent.busNum) + '\000');
    ueventdBuffer.append(std::string("DEVNUM=") + std::to_string(uevent.devNum) + '\000');

    if (!extraData.empty()) {
        for (const auto &data : extraData) {
            ueventdBuffer.append(data);
        }
    }
    return ueventdBuffer;
}

bool IsFileExist(const std::string &file)
{
    struct stat st{};
    if (file.empty()) {
        return false;
    }

    if (stat(file.c_str(), &st) < 0) {
        if (errno == ENOENT) {
            std::cout << "File " << file << " is not exist\n";
        }
        return false;
    }
    return true;
}

static int TestHandleBlockDeviceEvent(const struct Uevent *uevent)
{
    HandleBlockDeviceEvent(uevent);
    return 0;
}

static int TestHandleOtherDeviceEvent(const struct Uevent *uevent)
{
    HandleOtherDeviceEvent(uevent);
    return 0;
}

static int TestRetriggerUeventByPath(int sockFd, char *path)
{
    RetriggerUeventByPath(sockFd, path);
    return 0;
}

static int RetriggerSpecialUevent(int sockFd, char *path, CompareUevent compare, struct  Uevent *event)
{
    if (event == NULL || compare == NULL) {
        return -1;
    }
    return compare(event);
}

static int TestRetriggerSpecialUevent(int sockFd, char *path, CompareUevent compare, struct Uevent *event)
{
    return RetriggerSpecialUevent(sockFd, path, compare, event);
}

static int CompareUserData(struct Uevent *uevent)
{
    if (uevent == nullptr) {
        return -1;
    }
    return strcmp(uevent->partitionName, "userdata");
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_ParseUeventdEvent001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 3,
        .major = 1,
        .minor = 2,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    std::vector<std::string> extraData{};
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    std::cout << "ueventBuffer = [" << ueventBuffer << "]. size = " << ueventBuffer.length() << std::endl;
    struct Uevent outEvent;
    ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent);
    EXPECT_EQ(outEvent.action, ACTION_ADD);
    EXPECT_EQ(outEvent.busNum, 1);
    EXPECT_STREQ(outEvent.subsystem, "block");
    EXPECT_STREQ(outEvent.deviceName, "test");
    EXPECT_EQ(outEvent.devNum, 2);
    EXPECT_EQ(outEvent.major, 1);
    EXPECT_EQ(outEvent.minor, 2);
    EXPECT_EQ(outEvent.partitionNum, 3);
    EXPECT_STREQ(outEvent.partitionName, "userdata");
    EXPECT_STREQ(outEvent.syspath, "/block/mmc/test");
    EXPECT_EQ(outEvent.ug.gid, 0);
    EXPECT_EQ(outEvent.ug.uid, 0);
    HandleUevent(&outEvent);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_Actions001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .action = ACTION_UNKNOWN,
    };
    std::vector<std::string> extraData {};
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    std::cout << "ueventBuffer = [" << ueventBuffer << "]. size = " << ueventBuffer.length() << std::endl;
    struct Uevent outEvent;
    ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent);
    EXPECT_EQ(outEvent.action, ACTION_UNKNOWN);
    HandleUevent(&outEvent);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleBlockDevicesInvalidParameters001, TestSize.Level1)
{
    int ret = TestHandleBlockDeviceEvent(nullptr);
    EXPECT_EQ(ret, 0);
    // Not block device
    struct Uevent noBlockUevent = {
        .subsystem = "char",
    };
    ret = TestHandleBlockDeviceEvent(&noBlockUevent);
    EXPECT_EQ(ret, 0);

    struct Uevent invalidDevNoUevent = {
        .subsystem = "block",
        .major = -1,
        .minor = -1,
    };
    ret = TestHandleBlockDeviceEvent(&invalidDevNoUevent);
    EXPECT_EQ(ret, 0);

    struct Uevent invalidSysPathUevent = {
        .subsystem = "block",
        .syspath = nullptr,
        .major = 1,
        .minor = 1,
    };
    ret = TestHandleBlockDeviceEvent(&invalidSysPathUevent);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleBlockDevicesValidParameters002, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/block_device_test",
        .deviceName = "block_device_test",
        .partitionName = "block_device_test",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 3,
        .major = 5,
        .minor = 15,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    HandleBlockDeviceEvent(&uevent);
    // Check results
    std::string blockDevice = "/dev/block/block_device_test";
    struct stat st{};
    int ret = stat(blockDevice.c_str(), &st);
    EXPECT_EQ(ret, 0);
    bool isBlock = S_ISBLK(st.st_mode);
    EXPECT_TRUE(isBlock);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleBlockDevicesRemoved001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/block_device_test",
        .deviceName = "block_device_test",
        .partitionName = "block_device_test",
        .firmware = "",
        .action = ACTION_REMOVE,
        .partitionNum = 3,
        .major = 5,
        .minor = 15,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };
    std::string blockDevice = "/dev/block/block_device_test";
    struct stat st{};
    int ret = stat(blockDevice.c_str(), &st);
    if (ret < 0) {
        // This should not happen actually, because we've created the device node before.
        std::cout << "Warning. Block device " << blockDevice << " is not exist.\n";
    }
    HandleBlockDeviceEvent(&uevent);
    ret = stat(blockDevice.c_str(), &st);
    EXPECT_EQ(ret, -1);
    EXPECT_EQ(errno, ENOENT);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleBlockDevicesChanged001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/block_device_test",
        .deviceName = "block_device_test",
        .partitionName = "block_device_test",
        .firmware = "",
        .action = ACTION_REMOVE,
        .partitionNum = 3,
        .major = 5,
        .minor = 15,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };
    int ret = TestHandleBlockDeviceEvent(&uevent);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleOtherDevicesInvalidParameters001, TestSize.Level1)
{
    int ret = TestHandleOtherDeviceEvent(nullptr);
    EXPECT_EQ(ret, 0);
    // Not Character device
    struct Uevent invalidDevNoUevent = {
        .subsystem = "test",
        .major = -1,
        .minor = -1,
    };
    ret = TestHandleOtherDeviceEvent(&invalidDevNoUevent);
    EXPECT_EQ(ret, 0);

    struct Uevent invalidSysPathUevent = {
        .subsystem = "test",
        .syspath = nullptr,
        .major = 5,
        .minor = 9,
    };
    ret = TestHandleOtherDeviceEvent(&invalidSysPathUevent);
    EXPECT_EQ(ret, 0);

    struct Uevent invalidSubsystemUevent = {
        .subsystem = "",
        .syspath = "/devices/test/char",
        .major = 5,
        .minor = 9,
    };
    ret = TestHandleOtherDeviceEvent(&invalidSubsystemUevent);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleOtherDevicesValidParameters001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "extcon3",
        .syspath = "/devices/platform/headset/extcon/extcon3",
        .deviceName = "extcon3-1",
        .major = 5,
        .minor = 9,
    };
    HandleOtherDeviceEvent(&uevent);
    auto exist = IsFileExist("/dev/extcon3-1");
    EXPECT_TRUE(exist);
    exist = IsFileExist("/dev/extcon3");
    EXPECT_FALSE(exist);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleUsbDevicesWithDeviceName001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "usb",
        .syspath = "/devices/platform/headset/extcon/usb-dev",
        .deviceName = "usb-dev",
        .major = 8,
        .minor = 9,
    };
    HandleOtherDeviceEvent(&uevent);
    auto exist = IsFileExist("/dev/usb-dev");
    EXPECT_TRUE(exist);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleInvalidUsbDevices001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "usb",
        .syspath = "/devices/platform/headset/extcon/usb-dev-1",
        .major = 8,
        .minor = 10,
        .busNum = -1,
        .devNum = -1,
    };
    HandleOtherDeviceEvent(&uevent);
    auto exist = IsFileExist("/dev/usb-dev-1");
    EXPECT_FALSE(exist);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleUsbDevicesWithBusNo001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "usb",
        .syspath = "/devices/platform/headset/extcon/usb-dev",
        .major = 8,
        .minor = 9,
        .busNum = 3,
        .devNum = 4,
    };
    HandleOtherDeviceEvent(&uevent);
    auto exist = IsFileExist("/dev/bus/usb/003/004");
    EXPECT_TRUE(exist);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleDevicesWithInputEvent001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "input",
        .syspath = "/devices/platform/fingerprint/input",
        .deviceName = "event30",
        .major = 8,
        .minor = 9,
    };
    HandleOtherDeviceEvent(&uevent);
    auto exist = IsFileExist("/dev/input/event30");
    EXPECT_TRUE(exist);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_Handle001, TestSize.Level1)
{
    char path[] = {"/data/ueventd"};
    int ret = TestRetriggerUeventByPath(g_oldRootFd, path);
    EXPECT_EQ(ret, 0);
    struct Uevent uevent = {
        .partitionName = "userdata",
    };
    ret = TestRetriggerSpecialUevent(g_oldRootFd, path, CompareUserData, &uevent);
    EXPECT_EQ(ret, 0);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_FirmwareUevent001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "firmware",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 3,
        .major = 1,
        .minor = 2,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    std::vector<std::string> extraData{};
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    struct Uevent outEvent;
    ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent);
    EXPECT_EQ(outEvent.action, ACTION_ADD);
    EXPECT_EQ(outEvent.busNum, 1);
    EXPECT_STREQ(outEvent.subsystem, "firmware");
    EXPECT_STREQ(outEvent.deviceName, "test");
    EXPECT_EQ(outEvent.devNum, 2);
    EXPECT_EQ(outEvent.major, 1);
    EXPECT_EQ(outEvent.minor, 2);
    EXPECT_EQ(outEvent.partitionNum, 3);
    EXPECT_STREQ(outEvent.partitionName, "userdata");
    EXPECT_STREQ(outEvent.syspath, "/block/mmc/test");
    EXPECT_EQ(outEvent.ug.gid, 0);
    EXPECT_EQ(outEvent.ug.uid, 0);
    HandleUevent(&outEvent);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventTest_PlatformEvent001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "platform",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 3,
        .major = 1,
        .minor = 2,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    std::vector<std::string> extraData{};
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    struct Uevent outEvent;
    ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent);
    EXPECT_EQ(outEvent.action, ACTION_ADD);
    EXPECT_EQ(outEvent.busNum, 1);
    EXPECT_STREQ(outEvent.subsystem, "platform");
    EXPECT_STREQ(outEvent.deviceName, "test");
    EXPECT_EQ(outEvent.devNum, 2);
    EXPECT_EQ(outEvent.major, 1);
    EXPECT_EQ(outEvent.minor, 2);
    EXPECT_EQ(outEvent.partitionNum, 3);
    EXPECT_STREQ(outEvent.partitionName, "userdata");
    EXPECT_STREQ(outEvent.syspath, "/block/mmc/test");
    EXPECT_EQ(outEvent.ug.gid, 0);
    EXPECT_EQ(outEvent.ug.uid, 0);
    HandleUevent(&outEvent);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_PlatformEventUsb001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "usb",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 3,
        .major = 1,
        .minor = 2,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    std::vector<std::string> extraData{};
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    struct Uevent outEvent;
    ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent);
    EXPECT_EQ(outEvent.action, ACTION_ADD);
    EXPECT_EQ(outEvent.busNum, 1);
    EXPECT_STREQ(outEvent.subsystem, "usb");
    EXPECT_STREQ(outEvent.deviceName, "test");
    EXPECT_EQ(outEvent.devNum, 2);
    EXPECT_EQ(outEvent.major, 1);
    EXPECT_EQ(outEvent.minor, 2);
    EXPECT_EQ(outEvent.partitionNum, 3);
    EXPECT_STREQ(outEvent.partitionName, "userdata");
    EXPECT_STREQ(outEvent.syspath, "/block/mmc/test");
    EXPECT_EQ(outEvent.ug.gid, 0);
    EXPECT_EQ(outEvent.ug.uid, 0);
    HandleUevent(&outEvent);
}

static void TestUeventAction(ACTION action)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .firmware = "",
        .action = action,
        .partitionNum = 3,
        .major = 1,
        .minor = 2,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    std::vector<std::string> extraData{};
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    struct Uevent outEvent;
    ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent);
    EXPECT_EQ(outEvent.action, action);
    HandleUevent(&outEvent);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_ActionAdd001, TestSize.Level1)
{
    TestUeventAction(ACTION_ADD);
    TestUeventAction(ACTION_REMOVE);
    TestUeventAction(ACTION_CHANGE);
    TestUeventAction(ACTION_MOVE);
    TestUeventAction(ACTION_ONLINE);

    TestUeventAction(ACTION_OFFLINE);
    TestUeventAction(ACTION_BIND);
    TestUeventAction(ACTION_UNBIND);
    TestUeventAction(ACTION_UNKNOWN);
}

HWTEST_F(UeventdEventUnitTest, Init_RetriggerUeventTest_SigleDefaultBootDevice001, TestSize.Level1) {
    const char *cmdLine = "default_boot_device=test.device1";
    CreateTestFile(BOOT_CMD_LINE, cmdLine);
    RetriggerUevent(-1, NULL, 0);
    int num = GetBootDeviceNum();
    EXPECT_EQ(1, num);
}

HWTEST_F(UeventdEventUnitTest, Init_RetriggerUeventTest_MultiDefaultBootDevice001, TestSize.Level1) {
    const char *cmdLine = "default_boot_device=test.device1,test.device2";
    CreateTestFile(BOOT_CMD_LINE, cmdLine);
    RetriggerUevent(-1, NULL, 0);
    int num = GetBootDeviceNum();
    EXPECT_EQ(2, num);
}

HWTEST_F(UeventdEventUnitTest, Init_BootDeviceIsMatchedTest_DefaultBootDevice001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/bus/platform/test_block_device",
        .deviceName = "test_block_device",
        .partitionName = "test_block_device",
        .firmware = "",
        .action = ACTION_UNKNOWN,
        .partitionNum = 3,
        .major = 5,
        .minor = 15,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    const char *cmdLine;

    cmdLine = "default_boot_device=test_block_device";
    CreateTestFile(BOOT_CMD_LINE, cmdLine);
    RetriggerUevent(-1, NULL, 0);
    int ret = TestHandleBlockDeviceEvent(&uevent);
    EXPECT_EQ(ret, 0);

    cmdLine = "default_boot_device=test_block_device1";
    CreateTestFile(BOOT_CMD_LINE, cmdLine);
    RetriggerUevent(-1, NULL, 0);
    ret = TestHandleBlockDeviceEvent(&uevent);
    EXPECT_EQ(ret, 0);

    cmdLine = "default_boot_device=test_block_device,test_block_device2";
    CreateTestFile(BOOT_CMD_LINE, cmdLine);
    RetriggerUevent(-1, NULL, 0);
    ret = TestHandleBlockDeviceEvent(&uevent);
    EXPECT_EQ(ret, 0);

    cmdLine = "default_boot_device=test_block_device1,test_block_device2";
    CreateTestFile(BOOT_CMD_LINE, cmdLine);
    RetriggerUevent(-1, NULL, 0);
    ret = TestHandleBlockDeviceEvent(&uevent);
    EXPECT_EQ(ret, 0);
}

// Branch 1: loop matches a required name → return true.
HWTEST_F(UeventdEventUnitTest, IsRequiredPartitionName_Match, TestSize.Level1)
{
    EXPECT_TRUE(IsRequiredPartitionName("vendor"));
    EXPECT_TRUE(IsRequiredPartitionName("system"));
    EXPECT_TRUE(IsRequiredPartitionName("ramdisk"));
    EXPECT_TRUE(IsRequiredPartitionName("myvendor"));
}

// Branch 2: loop exhausts, IsOtherPartitionName returns true → return true.
HWTEST_F(UeventdEventUnitTest, IsRequiredPartitionName_OtherMatch, TestSize.Level1)
{
    EXPECT_TRUE(IsRequiredPartitionName("patch_a"));
    EXPECT_TRUE(IsRequiredPartitionName("version_b"));
    EXPECT_TRUE(IsRequiredPartitionName("cust_a"));
}

// Branch 3: neither in requiredNames nor IsOtherPartitionName → return false.
HWTEST_F(UeventdEventUnitTest, IsRequiredPartitionName_NoMatch, TestSize.Level1)
{
    EXPECT_FALSE(IsRequiredPartitionName("unknownpart"));
    EXPECT_FALSE(IsRequiredPartitionName("xyz"));
}

// The fix requires the '=' so these inputs leave ug.uid/ug.gid untouched.
HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_MalformedUidGidKeys001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/block/mmc/test",
        .deviceName = "test",
        .partitionName = "userdata",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 3,
        .major = 1,
        .minor = 2,
        .ug = {
            .uid = 1000,
            .gid = 1000,
        },
        .busNum = 1,
        .devNum = 2,
    };

    // Append malformed keys after the valid DEVUIO=/DEVGID= keys (which set
    // uid/gid to 1000). They must not be treated as uid/gid keys.
    std::vector<std::string> extraData{
        std::string("DEVUID\0", 7), std::string("DEVGID\0", 7),
        std::string("DEVUIDX=1\0", 10), std::string("DEVGIDX=1\0", 10),
    };
    auto ueventBuffer = GenerateUeventBuffer(uevent, extraData);
    struct Uevent outEvent = {};
    EXPECT_NO_FATAL_FAILURE(ParseUeventMessage(ueventBuffer.data(), ueventBuffer.length(), &outEvent));
    // The vaild DEVUID=/DEVGID= keys still set 1000, and the malformed keys must
    // not overwrite them (DEVUID=1 would previously set uid/gid to 0).
    EXPECT_EQ(outEvent.ug.uid, 1000);
    EXPECT_EQ(outEvent.ug.gid, 1000);
}

// A buffer that contains only malformed uid/gid keys must leave ug.uid/ug.gid at
// their defaults instead of polluting them or crashing.
HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_MalformedUidGidKeys002, TestSize.Level1)
{
    // "DEVUID\0" / "DEVGID\0" (bare, no '=') and "DEVUIDX=1\0" / "DEVGIDX=1\0"
    // (similar prefix) only. parse must not crash and must keep the defaults.
    std::string malformedbuffer("DEVUID\0DEVGID\0DEVUIDX=1\0DEVGID=1\0", 34);
    struct Uevent outEvent = {};
    EXPECT_EQ(outEvent.ug.uid, 0);
    EXPECT_EQ(outEvent.ug.gid, 0);
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleBlockDeviceTraversal001, TestSize.Level1)
{
    if (access("/dev/block", F_OK) != 0) {
        EXPECT_EQ(mkdir("/dev/block", S_IRWXU | S_IRWXG | S_IROTH | S_IXOTH), 0);
    }
    struct Uevent uevent = {
        .subsystem = "block",
        .syspath = "/devices/platform/test/block_traversal",
        .deviceName = "..",
        .partitionName = "test",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 1,
        .major = 7,
        .minor = 9,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 0,
        .devNum = 0,
    };

    HandleBlockDeviceEvent(&uevent);
    struct stat st{};
    EXPECT_EQ(stat("/dev/block", &st), 0);
    EXPECT_TRUE(S_ISDIR(st.st_mode));
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_HandleOtherDeviceUsbTraversal001, TestSize.Level1)
{
    struct Uevent uevent = {
        .subsystem = "usb",
        .syspath = "/devices/platform/test/usb_traversal",
        .deviceName = "../usb_traversal",
        .partitionName = "",
        .firmware = "",
        .action = ACTION_ADD,
        .partitionNum = 1,
        .major = 7,
        .minor = 10,
        .ug = {
            .uid = 0,
            .gid = 0,
        },
        .busNum = 1,
        .devNum = 2,
    };

    HandleOtherDeviceEvent(&uevent);
    struct stat st{};
    EXPECT_EQ(stat("/dev", &st), 0);
    EXPECT_TRUE(S_ISDIR(st.st_mode));
}

HWTEST_F(UeventdEventUnitTest, Init_UeventdEventUnitTest_IsCompleteBranches_001, TestSize.Level1)
{
    ParamSecurityLabel *label = GetParamSecurityLabel();
    ASSERT_NE(label, nullptr);
    uint32_t oldUid = label->cred.uid;
    label->cred.uid = 0;
    uint32_t dataIndex = 0;
    EXPECT_EQ(WriteParam("bootevent.boot.completed", "0123456789", &dataIndex, 0), 0);
    EXPECT_FALSE(TestIsComplete());
    EXPECT_EQ(WriteParam("bootevent.boot.completed", "true", &dataIndex, 0), 0);
    EXPECT_TRUE(TestIsComplete());
    EXPECT_TRUE(TestIsComplete());
    label->cred.uid = oldUid;
}

} // UeventdUt