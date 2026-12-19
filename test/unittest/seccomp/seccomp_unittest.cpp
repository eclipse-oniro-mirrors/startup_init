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

#include <gtest/gtest.h>

#include <cstdlib>
#include <unistd.h>
#include <sys/wait.h>
#include <csignal>
#include <cerrno>
#include <cstring>
#include <sys/prctl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/syscall.h>
#include <asm/unistd.h>
#include <syscall.h>
#include <climits>
#include <sched.h>
#include <securec.h>

#include "process_uid_define.h"
#include "seccomp_policy.h"

/* Syscall numbers not yet defined in musl headers; keep in sync with the
 * @selfDefineSyscall section of app_custom.seccomp.policy. Each macro
 * falls back to the raw number until musl defines the __NR_ name, then
 * aliases it automatically. Remove the fallbacks once musl catches up. */
#ifndef __NR_futex_waitv
#define NR_FUTEX_WAITV 449
#else
#define NR_FUTEX_WAITV __NR_futex_waitv
#endif

#ifndef __NR_set_mempolicy_home_node
#define NR_SET_MEMPOLICY_HOME_NODE 450
#else
#define NR_SET_MEMPOLICY_HOME_NODE __NR_set_mempolicy_home_node
#endif

#ifndef __NR_cachestat
#define NR_CACHESTAT 451
#else
#define NR_CACHESTAT __NR_cachestat
#endif

#ifndef __NR_fchmodat2
#define NR_FCHMODAT2 452
#else
#define NR_FCHMODAT2 __NR_fchmodat2
#endif

#define USER100_UID_LOWER_BOUND (100 * BASE_USER_RANGE_FOR_NWEB + START_ID_FOR_RENDER_PROCESS_ISOLATION)
#define USER100_UID_UPPER_BOUND (100 * BASE_USER_RANGE_FOR_NWEB + END_ID_FOR_RENDER_PROCESS_ISOLATION)
#define USER101_UID_LOWER_BOUND (101 * BASE_USER_RANGE_FOR_NWEB + START_ID_FOR_RENDER_PROCESS_ISOLATION)
#define USER101_UID_UPPER_BOUND (101 * BASE_USER_RANGE_FOR_NWEB + END_ID_FOR_RENDER_PROCESS_ISOLATION)

using SyscallFunc = bool (*)(void);
constexpr int SLEEP_TIME_100MS = 100000; // 100ms
constexpr int SLEEP_TIME_1S = 1;

using namespace testing::ext;
using namespace std;

namespace init_ut {
class SeccompUnitTest : public testing::Test {
public:
    SeccompUnitTest() {};
    virtual ~SeccompUnitTest() {};
    static void SetUpTestCase() {};
    static void TearDownTestCase() {};

    void SetUp()
    {
        /*
         * Wait for 1 second to prevent the generated crash file
         * from being overwritten because the crash interval is too short
         * and the crash file's name is constructed by time stamp.
         */
        sleep(SLEEP_TIME_1S);
    };

    void TearDown() {};
    void TestBody(void) {};

#ifdef NORMAL_SANDBOX
const char* TARGET_FILTER_NAME = APP_NORMAL;
#else
const char* TARGET_FILTER_NAME = APP_NAME;
#endif

    static pid_t StartChild(SeccompFilterType type, const char *filterName, SyscallFunc func)
    {
        pid_t pid = fork();
        if (pid == 0) {
            if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
                std::cout << "PR_SET_NO_NEW_PRIVS set fail " << std::endl;
                exit(EXIT_FAILURE);
            }

            if (IsEnableSeccomp()) {
                std::cout << "Seccomp is enabled" << std::endl;
            }

            if (!SetSeccompPolicyWithName(type, filterName)) {
                std::cout << "SetSeccompPolicy set fail fiterName is " << filterName << std::endl;
                exit(EXIT_FAILURE);
            }

            if (!func()) {
                std::cout << "func excute fail" << std::endl;
                exit(EXIT_FAILURE);
            }

            std::cout << "func excute success" << std::endl;

            exit(EXIT_SUCCESS);
        }
        return pid;
    }

    static int CheckStatus(int status, bool isAllow)
    {
        if (WEXITSTATUS(status) == EXIT_FAILURE) {
            return -1;
        }

        if (WIFSIGNALED(status)) {
            if (WTERMSIG(status) == SIGSYS) {
                    std::cout << "child process exit with SIGSYS" << std::endl;
                    return isAllow ? -1 : 0;
            }
        } else {
            std::cout << "child process finished normally" << std::endl;
            return isAllow ? 0 : -1;
        }

        return -1;
    }

    static int CheckSyscall(SeccompFilterType type, const char *filterName, SyscallFunc func, bool isAllow)
    {
        sigset_t set;
        int status;
        pid_t pid;
        int flag = 0;
        struct timespec waitTime = {5, 0};

        sigemptyset(&set);
        sigaddset(&set, SIGCHLD);
        sigprocmask(SIG_BLOCK, &set, nullptr);
        sigaddset(&set, SIGSYS);
        if (signal(SIGCHLD, SIG_DFL) == nullptr) {
            std::cout << "signal failed:" << strerror(errno) << std::endl;
        }
        if (signal(SIGSYS, SIG_DFL) == nullptr) {
            std::cout << "signal failed:" << strerror(errno) << std::endl;
        }

        /* Sleeping for avoiding influencing child proccess wait for other threads
         * which were created by other unittests to release global rwlock. The global
         * rwlock will be used by function dlopen in child process */
        usleep(SLEEP_TIME_100MS);

        pid = StartChild(type, filterName, func);
        if (pid == -1) {
            std::cout << "fork failed:" << strerror(errno) << std::endl;
            return -1;
        }
        if (sigtimedwait(&set, nullptr, &waitTime) == -1) { /* Wait for 5 seconds */
            if (errno == EAGAIN) {
                flag = 1;
            } else {
                std::cout << "sigtimedwait failed:" << strerror(errno) << std::endl;
            }

            if (kill(pid, SIGKILL) == -1) {
                std::cout << "kill failed::" << strerror(errno) << std::endl;
            }
        }

        if (waitpid(pid, &status, 0) != pid) {
            std::cout << "waitpid failed:" << strerror(errno) << std::endl;
            return -1;
        }

        if (flag != 0) {
            std::cout << "Child process time out" << std::endl;
        }

        return CheckStatus(status, isAllow);
    }

    static bool CheckUnshare()
    {
        int ret = unshare(CLONE_NEWPID);
        if (ret) {
            return false;
        }
        return true;
    }

    static bool CheckSetns()
    {
        int fd = open("/proc/1/ns/mnt", O_RDONLY | O_CLOEXEC);
        if (fd < 0) {
            return false;
        }

        if (setns(fd, CLONE_NEWNS) != 0) {
            close(fd);
            return false;
        }

        close(fd);
        return true;
    }

    static int ChildFunc(void *arg)
    {
        exit(0);
    }

    static bool CheckCloneNs(int flag)
    {
        const int stackSize = 65536;

        char *stack = static_cast<char *>(malloc(stackSize));
        if (stack == nullptr) {
            return false;
        }
        char *stackTop = stack + stackSize;
        pid_t pid = clone(ChildFunc, stackTop, flag | SIGCHLD, nullptr);
        if (pid == -1) {
            free(stack);
            return false;
        }
        return true;
    }

    static bool CheckClonePidNs(void)
    {
        return CheckCloneNs(CLONE_NEWPID);
    }

    static bool CheckCloneMntNs(void)
    {
        return CheckCloneNs(CLONE_NEWNS);
    }

    static bool CheckCloneNetNs(void)
    {
        return CheckCloneNs(CLONE_NEWNET);
    }

    static bool CheckCloneCgroupNs(void)
    {
        return CheckCloneNs(CLONE_NEWCGROUP);
    }

    static bool CheckCloneUtsNs(void)
    {
        return CheckCloneNs(CLONE_NEWUTS);
    }

    static bool CheckCloneIpcNs(void)
    {
        return CheckCloneNs(CLONE_NEWIPC);
    }

    static bool CheckCloneUserNs(void)
    {
        return CheckCloneNs(CLONE_NEWUSER);
    }

    static bool CheckIoctlFlag1()
    {
        (void)syscall(__NR_ioctl, 0, 0x4000);
        return true;
    }
 
    static bool CheckIoctlFlag2()
    {
        (void)syscall(__NR_ioctl, 0, 0x5003);
        return true;
    }
 
    static bool CheckIoctlFlag3()
    {
        (void)syscall(__NR_ioctl, 0, 0x5006);
        return true;
    }
 
    static bool CheckIoctlFlag4()
    {
        (void)syscall(__NR_ioctl, 0, 0x5007);
        return true;
    }
 
    static bool CheckIoctlFlag5()
    {
        (void)syscall(__NR_ioctl, 0, 0x5090);
        return true;
    }
 
    static bool CheckIoctlFlag6()
    {
        (void)syscall(__NR_ioctl, 0, 0x5100);
        return true;
    }
 
    static bool CheckIoctlFlag7()
    {
        (void)syscall(__NR_ioctl, 0, 0x5104);
        return true;
    }
 
    static bool CheckIoctlFlag8()
    {
        (void)syscall(__NR_ioctl, 0, 0x5105);
        return true;
    }
 
    static bool CheckIoctlFlag9()
    {
        (void)syscall(__NR_ioctl, 0, 0x5107);
        return true;
    }
 
    static bool CheckIoctlFlag10()
    {
        (void)syscall(__NR_ioctl, 0, 0x510a);
        return true;
    }
 
    static bool CheckIoctlFlag11()
    {
        (void)syscall(__NR_ioctl, 0, 0x5110);
        return true;
    }
 
    static bool CheckIoctlFlag12()
    {
        (void)syscall(__NR_ioctl, 0, 0x5300);
        return true;
    }
 
    static bool CheckIoctlFlag13()
    {
        (void)syscall(__NR_ioctl, 0, 0x5310);
        return true;
    }
 
    static bool CheckIoctlFlag14()
    {
        (void)syscall(__NR_ioctl, 0, 0x5400);
        return true;
    }
 
    static bool CheckIoctlFlag15()
    {
        (void)syscall(__NR_ioctl, 0, 0x5480);
        return true;
    }
 
    static bool CheckIoctlFlag16()
    {
        (void)syscall(__NR_ioctl, 0, 0x5482);
        return true;
    }
 
    static bool CheckIoctlFlag17()
    {
        (void)syscall(__NR_ioctl, 0, 0x5500);
        return true;
    }
 
    void TestAppAtomicSyscallForIoctl()
    {
        int ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag1, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag2, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag3, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag4, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag5, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag6, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag7, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag8, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag9, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag10, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag11, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag12, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag13, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag14, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag15, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag16, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(APP, APP_ATOMIC, CheckIoctlFlag17, true);
        EXPECT_EQ(ret, 0);
    }

    static bool CheckIoUringFlag1()
    {
        (void)syscall(SYS_io_uring_setup, 0, nullptr);
        return true;
    }

    static bool CheckIoUringFlag2()
    {
        (void)syscall(SYS_io_uring_enter, 0, nullptr, 0, 0, nullptr);
        return true;
    }

    static bool CheckIoUringFlag3()
    {
        (void)syscall(SYS_io_uring_register, 0, "example", 0);
        return true;
    }

    void TestAppAllowIoUringSyscall()
    {
        int ret = CheckSyscall(APP, APP_ALLOW_IOURING, CheckIoUringFlag1, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckIoUringFlag1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_ALLOW_IOURING, CheckIoUringFlag2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckIoUringFlag2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_ALLOW_IOURING, CheckIoUringFlag3, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckIoUringFlag3, false);
        EXPECT_EQ(ret, 0);
    }

    static bool CheckMbind()
    {
        (void)syscall(SYS_mbind, nullptr, 0, 0, nullptr, 0, 0);
        return true;
    }

    static bool CheckShmget()
    {
        (void)syscall(SYS_shmget, 0, 0, 0);
        return true;
    }

#ifdef NORMAL_SANDBOX
    void TestAppNormalSyscall()
    {
        int ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckMbind, true);
        EXPECT_EQ(ret, 0);
    }
#endif

#if defined __aarch64__
    static bool CheckMqOpen()
    {
        int ret = (int)syscall(__NR_mq_open, nullptr, 0);
        if (ret < 0) {
            return false;
        }

        return true;
    }

    static bool CheckGetpid()
    {
        pid_t pid = 1;
        pid = syscall(__NR_getpid);
        if (pid > 1) {
            return true;
        }
        return false;
    }

    static bool CheckGetuid()
    {
        uid_t uid = 0;
        uid = syscall(__NR_getuid);
        if (uid >= 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuidArgsInRange()
    {
        int ret = syscall(__NR_setresuid, 20000, 20000, 20000);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuidArgsOutOfRange()
    {
        int ret = syscall(__NR_setresuid, 800, 800, 800);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetuid()
    {
        int uid = syscall(__NR_setuid, 1);
        if (uid == 0) {
            return true;
        }

        return false;
    }

    static bool CheckEperrnoBpf()
    {
        int ret = syscall(__NR_bpf, 0, nullptr, 0);
        if (ret == -1 && errno == EPERM) {
            return true;
        }
        return false;
    }

    static bool CheckEperrnoMount()
    {
        int ret = syscall(__NR_mount, nullptr, nullptr, nullptr, 0, nullptr);
        if (ret == -1 && errno == EPERM) {
            return true;
        }
        return false;
    }

    static bool CheckEperrnoChroot()
    {
        int ret = syscall(__NR_chroot, "/tmp");
        if (ret == -1 && errno == EPERM) {
            return true;
        }
        return false;
    }

    static bool CheckEperrnoAdjtimex()
    {
        int ret = syscall(__NR_adjtimex, nullptr);
        if (ret == -1 && errno == EPERM) {
            return true;
        }
        return false;
    }

    static bool CheckEperrnoSwapon()
    {
        int ret = syscall(__NR_swapon, nullptr, 0);
        if (ret == -1 && errno == EPERM) {
            return true;
        }
        return false;
    }

    static bool CheckEperrnoIoUringSetup()
    {
        int ret = syscall(__NR_io_uring_setup, 0, nullptr);
        if (ret == -1 && errno == EPERM) {
            return true;
        }
        return false;
    }

    static bool CheckEnosysClone3()
    {
        int ret = syscall(__NR_clone3, nullptr, 0);
        if (ret == -1 && errno == ENOSYS) {
            return true;
        }
        return false;
    }

    static bool CheckEnosysKcmp()
    {
        int ret = syscall(__NR_kcmp, 0, 0, 0, 0, 0);
        if (ret == -1 && errno == ENOSYS) {
            return true;
        }
        return false;
    }

    static bool CheckEnosysFsopen()
    {
        int ret = syscall(__NR_fsopen, 0, 0);
        if (ret == -1 && errno == ENOSYS) {
            return true;
        }
        return false;
    }

    static bool CheckEnosysMoveMount()
    {
        int ret = syscall(__NR_move_mount, 0, nullptr, 0, nullptr, 0);
        if (ret == -1 && errno == ENOSYS) {
            return true;
        }
        return false;
    }

    static bool CheckEnosysMountSetattr()
    {
        int ret = syscall(__NR_mount_setattr, -1, nullptr, 0, nullptr, 0);
        if (ret == -1 && errno == ENOSYS) {
            return true;
        }
        return false;
    }

    static bool CheckRseq()
    {
        (void)syscall(__NR_rseq, nullptr, 0, 0, 0);
        return true;
    }

    static bool CheckCloseRange()
    {
        (void)syscall(__NR_close_range, 0, 0, 0);
        return true;
    }

    static bool CheckOpenat2()
    {
        (void)syscall(__NR_openat2, AT_FDCWD, ".", nullptr, 0);
        return true;
    }

    static bool CheckEpollPwait2()
    {
        int ret = syscall(__NR_epoll_pwait2, -1, nullptr, 0, nullptr, nullptr);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckLandlockCreateRuleset()
    {
        int ret = syscall(__NR_landlock_create_ruleset, nullptr, 0, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckLandlockAddRule()
    {
        int ret = syscall(__NR_landlock_add_rule, -1, 0, nullptr, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckLandlockRestrictSelf()
    {
        int ret = syscall(__NR_landlock_restrict_self, -1, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckFchmodat2()
    {
        int ret = syscall(NR_FCHMODAT2, -1, nullptr, 0600, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckFutexWaitv()
    {
        int ret = syscall(NR_FUTEX_WAITV, nullptr, 0, 0, nullptr, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckSetMempolicyHomeNode()
    {
        int ret = syscall(NR_SET_MEMPOLICY_HOME_NODE, 0, -1, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckCachestat()
    {
        int ret = syscall(NR_CACHESTAT, -1, nullptr, nullptr, 0);
        if (ret == -1 && errno == EPERM) {
            return false;
        }
        return true;
    }

    static bool CheckSetuid64ForUidFilter1()
    {
        int ret = syscall(__NR_setuid, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetuid64ForUidFilter2()
    {
        int ret = syscall(__NR_setuid, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid64ForUidFilter1()
    {
        int ret = syscall(__NR_setreuid, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid64ForUidFilter2()
    {
        int ret = syscall(__NR_setreuid, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid64ForUidFilter3()
    {
        int ret = syscall(__NR_setreuid, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid64ForUidFilter4()
    {
        int ret = syscall(__NR_setreuid, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetfsuid64ForUidFilter1()
    {
        int ret = syscall(__NR_setfsuid, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetfsuid64ForUidFilter2()
    {
        int ret = syscall(__NR_setfsuid, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter1()
    {
        int ret = syscall(__NR_setresuid, 0, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter2()
    {
        int ret = syscall(__NR_setresuid, 2, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter3()
    {
        int ret = syscall(__NR_setresuid, 0, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter4()
    {
        int ret = syscall(__NR_setresuid, 0, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter5()
    {
        int ret = syscall(__NR_setresuid, 0, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter6()
    {
        int ret = syscall(__NR_setresuid, 2, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter7()
    {
        int ret = syscall(__NR_setresuid, 2, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid64ForUidFilter8()
    {
        int ret = syscall(__NR_setresuid, 2, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuidArgsInRangeNwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER100_UID_LOWER_BOUND + 5000,
                          USER100_UID_LOWER_BOUND + 5000,
                          USER100_UID_LOWER_BOUND + 5000);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuidArgsOutOfRangeNwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER100_UID_UPPER_BOUND + 1,
                          USER100_UID_UPPER_BOUND + 1,
                          USER100_UID_UPPER_BOUND + 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetuidNwebspawn()
    {
        int uid = syscall(__NR_setuid, USER100_UID_LOWER_BOUND - 1);
        if (uid == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetuid64ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setuid, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetuid64ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setuid, USER100_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetreuid64ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setreuid, USER100_UID_LOWER_BOUND - 1, USER100_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetreuid64ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setreuid, USER100_UID_UPPER_BOUND, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetreuid64ForUidFilter3Nwebspawn()
    {
        int ret = syscall(__NR_setreuid, USER100_UID_LOWER_BOUND - 1, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetreuid64ForUidFilter4Nwebspawn()
    {
        int ret = syscall(__NR_setreuid, USER101_UID_UPPER_BOUND, USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetfsuid64ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setfsuid, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetfsuid64ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setfsuid, USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER100_UID_LOWER_BOUND - 1, 
                          USER100_UID_LOWER_BOUND - 1, 
                          USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER101_UID_UPPER_BOUND, 
                          USER100_UID_LOWER_BOUND - 1, 
                          USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter3Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER100_UID_LOWER_BOUND - 1, 
                          USER101_UID_UPPER_BOUND, 
                          USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter4Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER100_UID_LOWER_BOUND - 1, 
                          USER100_UID_LOWER_BOUND - 1, 
                          USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter5Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER100_UID_LOWER_BOUND - 1, 
                          USER101_UID_UPPER_BOUND, 
                          USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter6Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER101_UID_UPPER_BOUND, 
                          USER100_UID_LOWER_BOUND - 1, 
                          USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter7Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER101_UID_UPPER_BOUND, 
                          USER101_UID_UPPER_BOUND, 
                          USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    static bool CheckSetresuid64ForUidFilter8Nwebspawn()
    {
        int ret = syscall(__NR_setresuid, USER101_UID_UPPER_BOUND, 
                          USER101_UID_UPPER_BOUND, 
                          USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }
 
    void TestSetUidGidFilterNwebspawn()
    {
        int ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetuid64ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetuid64ForUidFilter2Nwebspawn, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid64ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid64ForUidFilter2Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid64ForUidFilter3Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid64ForUidFilter4Nwebspawn, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetfsuid64ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetfsuid64ForUidFilter2Nwebspawn, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter2Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter3Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter4Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter5Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter6Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter7Nwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid64ForUidFilter8Nwebspawn, true);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuidArgsOutOfRangeNwebspawn, false);
        EXPECT_EQ(ret, 0);
 
        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuidArgsInRangeNwebspawn, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSystemSycall()
    {
        // system blocklist
        int ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckMqOpen, false);
        EXPECT_EQ(ret, 0);

        // system allowlist
        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckGetpid, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSystemSyscallForUidFilter()
    {
        // system_uid_filter_64bit_test
        int ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetuid64ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetuid64ForUidFilter2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid64ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid64ForUidFilter2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid64ForUidFilter3, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid64ForUidFilter4, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetfsuid64ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetfsuid64ForUidFilter2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter3, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter4, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter5, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter6, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter7, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid64ForUidFilter8, true);
        EXPECT_EQ(ret, 0);
    }

    static bool CheckSetresuidArgsInRangeSubspawn()
    {
        int ret = syscall(__NR_setresuid, 10000, 10000, 10000);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuidArgsOutOfRangeSubspawn()
    {
        int ret = syscall(__NR_setresuid, 10000, 0, 10000);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetuidAllowedSubspawn()
    {
        int ret = syscall(__NR_setuid, 10000);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetuidBlockedSubspawn()
    {
        int ret = syscall(__NR_setuid, 0);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetuidBoundaryBelowSubspawn()
    {
        int ret = syscall(__NR_setuid, 9999);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckMountBlockedSubspawn()
    {
        (void)syscall(__NR_mount, nullptr, "/", nullptr, 0, nullptr);
        return true;
    }

    static bool CheckReadAllowedSubspawn()
    {
        int fd = open("/dev/null", O_RDONLY);
        if (fd < 0) {
            return false;
        }
        char buf[1];
        int ret = read(fd, buf, 0);
        close(fd);
        return ret >= 0;
    }

    void TestSubspawnFilterLoad()
    {
        int ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckGetpid, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSubspawnNormalAppAllowlist()
    {
        int ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckReadAllowedSubspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckGetpid, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSubspawnSetuidFilter()
    {
        int ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckSetuidAllowedSubspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckSetuidBlockedSubspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckSetuidBoundaryBelowSubspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckSetresuidArgsInRangeSubspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckSetresuidArgsOutOfRangeSubspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, SUBSPAWN_NAME, CheckMountBlockedSubspawn, false);
        EXPECT_EQ(ret, 0);
    }

    void TestSetUidGidFilter()
    {
        // system blocklist
        int ret = CheckSyscall(INDIVIDUAL, APPSPAWN_NAME, CheckSetresuidArgsOutOfRange, false);
        EXPECT_EQ(ret, 0);

        // system allowlist
        ret = CheckSyscall(INDIVIDUAL, APPSPAWN_NAME, CheckSetresuidArgsInRange, true);
        EXPECT_EQ(ret, 0);
    }

    void TestAppSycall()
    {
        // app blocklist
        int ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckSetuid, false);
        EXPECT_EQ(ret, 0);

        // app allowlist
        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckGetpid, true);
        EXPECT_EQ(ret, 0);
    }

#ifdef SECCOMP_PRIVILEGE
    void TestSeccompPrivilegeSyscall()
    {
        int ret = CheckSyscall(APP, APP_PRIVILEGE, CheckSetuid64ForUidFilter1, true);
        EXPECT_EQ(ret, 0);
    }
#endif

#ifdef CUSTOM_SANDBOX
    void TestSeccompCustomSyscall()
    {
        // app custom allowlist
        int ret = CheckSyscall(APP, APP_CUSTOM, CheckGetpid, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckShmget, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckSetuid, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSeccompCustomEperrnoSyscall()
    {
        // Part 4: EPERM soft-deny (not SIGSYS)
        // isAllow=true because process doesn't crash (exits normally), CheckStatus treats it as "allowed"
        int ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoBpf, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoMount, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoChroot, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoAdjtimex, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoSwapon, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoIoUringSetup, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSeccompCustomEnosysSyscall()
    {
        // Part 3: ENOSYS soft-deny (not SIGSYS)
        // isAllow=true because process doesn't crash (exits normally), CheckStatus treats it as "allowed"
        int ret = CheckSyscall(APP, APP_CUSTOM, CheckEnosysClone3, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEnosysKcmp, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEnosysFsopen, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEnosysMoveMount, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEnosysMountSetattr, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSeccompCustomAllowSyscall()
    {
        // Part 1+2: ALLOW
        int ret = CheckSyscall(APP, APP_CUSTOM, CheckRseq, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckCloseRange, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckOpenat2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEpollPwait2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckLandlockCreateRuleset, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckLandlockAddRule, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckLandlockRestrictSelf, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSeccompCustomSelfDefineSyscall()
    {
        // @selfDefineSyscall entries: allowed by number, names not yet in headers
        int ret = CheckSyscall(APP, APP_CUSTOM, CheckFchmodat2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckFutexWaitv, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckSetMempolicyHomeNode, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckCachestat, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSeccompCustomFilterLoaded()
    {
        // AC-3.1: filter loaded, basic behavior correct
        int ret = CheckSyscall(APP, APP_CUSTOM, CheckGetpid, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEperrnoBpf, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, APP_CUSTOM, CheckEnosysClone3, true);
        EXPECT_EQ(ret, 0);
    }
#endif

#elif defined __arm__
    static bool CheckGetuid32()
    {
        uid_t uid = syscall(__NR_getuid32);
        if (uid >= 0) {
            return true;
        }
        return false;
    }

    static bool CheckGetuid()
    {
        uid_t uid = syscall(__NR_getuid);
        if (uid >= 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetuid32()
    {
        int ret = syscall(__NR_setuid32, 1);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ArgsInRange()
    {
        int ret = syscall(__NR_setresuid32, 20000, 20000, 20000);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ArgsOutOfRange()
    {
        int ret = syscall(__NR_setresuid32, 800, 800, 800);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetuid32ForUidFilter1()
    {
        int ret = syscall(__NR_setuid32, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetuid32ForUidFilter2()
    {
        int ret = syscall(__NR_setuid32, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetuid16ForUidFilter1()
    {
        int ret = syscall(__NR_setuid, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetuid16ForUidFilter2()
    {
        int ret = syscall(__NR_setuid, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid32ForUidFilter1()
    {
        int ret = syscall(__NR_setreuid32, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid32ForUidFilter2()
    {
        int ret = syscall(__NR_setreuid32, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid32ForUidFilter3()
    {
        int ret = syscall(__NR_setreuid32, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid32ForUidFilter4()
    {
        int ret = syscall(__NR_setreuid32, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid16ForUidFilter1()
    {
        int ret = syscall(__NR_setreuid, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid16ForUidFilter2()
    {
        int ret = syscall(__NR_setreuid, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid16ForUidFilter3()
    {
        int ret = syscall(__NR_setreuid, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetreuid16ForUidFilter4()
    {
        int ret = syscall(__NR_setreuid, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetfsuid32ForUidFilter1()
    {
        int ret = syscall(__NR_setfsuid32, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetfsuid32ForUidFilter2()
    {
        int ret = syscall(__NR_setfsuid32, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetfsuid16ForUidFilter1()
    {
        int ret = syscall(__NR_setfsuid, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetfsuid16ForUidFilter2()
    {
        int ret = syscall(__NR_setfsuid, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter1()
    {
        int ret = syscall(__NR_setresuid32, 0, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter2()
    {
        int ret = syscall(__NR_setresuid32, 2, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter3()
    {
        int ret = syscall(__NR_setresuid32, 0, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter4()
    {
        int ret = syscall(__NR_setresuid32, 0, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter5()
    {
        int ret = syscall(__NR_setresuid32, 0, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter6()
    {
        int ret = syscall(__NR_setresuid32, 2, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter7()
    {
        int ret = syscall(__NR_setresuid32, 2, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ForUidFilter8()
    {
        int ret = syscall(__NR_setresuid32, 2, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter1()
    {
        int ret = syscall(__NR_setresuid, 0, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter2()
    {
        int ret = syscall(__NR_setresuid, 2, 0, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter3()
    {
        int ret = syscall(__NR_setresuid, 0, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter4()
    {
        int ret = syscall(__NR_setresuid, 0, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter5()
    {
        int ret = syscall(__NR_setresuid, 0, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter6()
    {
        int ret = syscall(__NR_setresuid, 2, 0, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter7()
    {
        int ret = syscall(__NR_setresuid, 2, 2, 0);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid16ForUidFilter8()
    {
        int ret = syscall(__NR_setresuid, 2, 2, 2);
        if (ret == 0) {
            return true;
        }

        return false;
    }

    static bool CheckSetresuid32ArgsInRangeNwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER100_UID_LOWER_BOUND + 5000, 
                        USER100_UID_LOWER_BOUND + 5000, 
                        USER100_UID_LOWER_BOUND + 5000);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ArgsOutOfRangeNwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER100_UID_UPPER_BOUND + 1, 
                        USER100_UID_UPPER_BOUND + 1, 
                        USER100_UID_UPPER_BOUND + 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetuid32ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setuid32, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetuid32ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setuid32, USER100_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetreuid32ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setreuid32, USER100_UID_LOWER_BOUND - 1, USER100_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetreuid32ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setreuid32, USER100_UID_UPPER_BOUND, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetreuid32ForUidFilter3Nwebspawn()
    {
        int ret = syscall(__NR_setreuid32, USER100_UID_LOWER_BOUND - 1, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetreuid32ForUidFilter4Nwebspawn()
    {
        int ret = syscall(__NR_setreuid32, USER101_UID_UPPER_BOUND, USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetfsuid32ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setfsuid32, USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetfsuid32ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setfsuid32, USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter1Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER100_UID_LOWER_BOUND - 1, 
                        USER100_UID_LOWER_BOUND - 1, 
                        USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter2Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER101_UID_UPPER_BOUND, 
                        USER100_UID_LOWER_BOUND - 1, 
                        USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter3Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER100_UID_LOWER_BOUND - 1, 
                        USER101_UID_UPPER_BOUND, 
                        USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter4Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER100_UID_LOWER_BOUND - 1, 
                        USER100_UID_LOWER_BOUND - 1, 
                        USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter5Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER100_UID_LOWER_BOUND - 1, 
                        USER101_UID_UPPER_BOUND, 
                        USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter6Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER101_UID_UPPER_BOUND, 
                        USER100_UID_LOWER_BOUND - 1, 
                        USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter7Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER101_UID_UPPER_BOUND, 
                        USER101_UID_UPPER_BOUND, 
                        USER100_UID_LOWER_BOUND - 1);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    static bool CheckSetresuid32ForUidFilter8Nwebspawn()
    {
        int ret = syscall(__NR_setresuid32, USER101_UID_UPPER_BOUND, 
                        USER101_UID_UPPER_BOUND, 
                        USER101_UID_UPPER_BOUND);
        if (ret == 0) {
            return true;
        }
        return false;
    }

    void TestSetUidGidFilterNwebspawn()
    {
        int ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetuid32ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetuid32ForUidFilter2Nwebspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid32ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid32ForUidFilter2Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid32ForUidFilter3Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetreuid32ForUidFilter4Nwebspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetfsuid32ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetfsuid32ForUidFilter2Nwebspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter1Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter2Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter3Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter4Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter5Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter6Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter7Nwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ForUidFilter8Nwebspawn, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ArgsOutOfRangeNwebspawn, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(INDIVIDUAL, NWEBSPAWN_NAME, CheckSetresuid32ArgsInRangeNwebspawn, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSystemSycall()
    {
        // system blocklist
        int ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckGetuid, false);
        EXPECT_EQ(ret, 0);

        // system allowlist
        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckGetuid32, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSystemSyscallForUidFilter32Bit()
    {
        // system_uid_filter_32bit_test
        int ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetuid32ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetuid32ForUidFilter2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid32ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid32ForUidFilter2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid32ForUidFilter3, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid32ForUidFilter4, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetfsuid32ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetfsuid32ForUidFilter2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter3, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter4, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter5, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter6, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter7, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid32ForUidFilter8, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSystemSyscallForUidFilter16Bit()
    {
        // system_uid_filter_16bit_test
        int ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetuid16ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetuid16ForUidFilter2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid16ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid16ForUidFilter2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid16ForUidFilter3, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetreuid16ForUidFilter4, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetfsuid16ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetfsuid16ForUidFilter2, true);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter1, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter2, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter3, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter4, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter5, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter6, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter7, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(SYSTEM_SA, SYSTEM_NAME, CheckSetresuid16ForUidFilter8, true);
        EXPECT_EQ(ret, 0);
    }

    void TestSystemSyscallForUidFilter()
    {
        TestSystemSyscallForUidFilter32Bit();
        TestSystemSyscallForUidFilter16Bit();
    }

    void TestSetUidGidFilter()
    {
        // system blocklist
        int ret = CheckSyscall(INDIVIDUAL, APPSPAWN_NAME, CheckSetresuid32ArgsOutOfRange, false);
        EXPECT_EQ(ret, 0);

        // system allowlist
        ret = CheckSyscall(INDIVIDUAL, APPSPAWN_NAME, CheckSetresuid32ArgsInRange, true);
        EXPECT_EQ(ret, 0);
    }

    void TestAppSycall()
    {
        // app blocklist
        int ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckSetuid32, false);
        EXPECT_EQ(ret, 0);

        // app allowlist
        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckGetuid32, true);
        EXPECT_EQ(ret, 0);
    }

#ifdef SECCOMP_PRIVILEGE
    void TestSeccompPrivilegeSyscall()
    {
        int ret = CheckSyscall(APP, APP_PRIVILEGE, CheckSetuid32ForUidFilter1, true);
        EXPECT_EQ(ret, 0);
    }
#endif
#endif
    void TestAppSycallNs()
    {
        int ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckUnshare, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckSetns, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckClonePidNs, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckCloneMntNs, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckCloneCgroupNs, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckCloneIpcNs, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckCloneUserNs, false);
        EXPECT_TRUE(ret == 0 || ret == -1);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckCloneNetNs, false);
        EXPECT_EQ(ret, 0);

        ret = CheckSyscall(APP, TARGET_FILTER_NAME, CheckCloneUtsNs, false);
        EXPECT_EQ(ret, 0);
    }
};

/**
 * @tc.name: TestSystemSycall
 * @tc.desc: Verify the system seccomp policy.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SystemSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSystemSycall();
}

/**
 * @tc.name: TestSetUidGidFilter
 * @tc.desc: Verify the uid gid seccomp policy.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SetUidGidFilter001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSetUidGidFilter();
}

/**
 * @tc.name: TestSetUidGidFilterNwebspawn
 * @tc.desc: Verify the uid gid seccomp policy.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SetUidGidFilter002, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSetUidGidFilterNwebspawn();
}

/**
 * @tc.name: TestAppSycall
 * @tc.desc: Verify the app seccomp policy.
 * @tc.type: FUNC
 * @tc.require: issueI5MUXD
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_AppSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestAppSycall();
}

/**
 * @tc.name: TestAppAtomicSycall
 * @tc.desc: Verify the atomic app seccomp policy.
 * @tc.type: FUNC
 * @tc.require: issueI5MUXD
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_AppSycall002, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestAppAtomicSyscallForIoctl();
}

/**
 * @tc.name: TestAppIoUringSycall
 * @tc.desc: Verify the app seccomp policy with io uring.
 * @tc.type: FUNC
 * @tc.require: issueI5MUXD
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_AppSycall003, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestAppAllowIoUringSyscall();
}

/**
 * @tc.name: TestSystemSyscallForUidFilter
 * @tc.desc: Verify the system seccomp policy.
 * @tc.type: FUNC
 * @tc.require: issueI7QET2
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SystemSyscallForUidFilter001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSystemSyscallForUidFilter();
}

/**
 * @tc.name: TestAppSycallNs
 * @tc.desc: Verify the app seccomp policy about namespace.
 * @tc.type: FUNC
 * @tc.require: issueI8LZTC
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_AppSycallNs001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestAppSycallNs();
}
#ifdef SECCOMP_PRIVILEGE
/**
 * @tc.name: TestSeccompPrivilegeSyscall
 * @tc.desc: Verify the privilege syscall of app and appspawn.
 * @tc.type: FUNC
 * @tc.require: issueIAVQ2P
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompPrivilegeSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompPrivilegeSyscall();
}
#endif

#ifdef CUSTOM_SANDBOX
/**
 * @tc.name: TestSeccompCustomSyscall
 * @tc.desc: Verify the custom syscall of app and appspawn.
 * @tc.type: FUNC
 * @tc.require: issueIBP64F
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompCustomSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompCustomSyscall();
}
#endif

#ifdef NORMAL_SANDBOX
/**
 * @tc.name: TestSeccompNormalSyscall
 * @tc.desc: Verify the normal syscall of app and appspawn.
 * @tc.type: FUNC
 * @tc.require: issueIBP64F
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompNormalSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestAppNormalSyscall();
}
#endif

#ifdef CUSTOM_SANDBOX
/**
 * @tc.name: TestSeccompCustomEperrnoSyscall
 * @tc.desc: Verify category-4 syscalls return EPERM instead of SIGSYS in app_custom.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompCustomEperrnoSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompCustomEperrnoSyscall();
}

/**
 * @tc.name: TestSeccompCustomEnosysSyscall
 * @tc.desc: Verify category-3 syscalls return ENOSYS instead of SIGSYS in app_custom.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompCustomEnosysSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompCustomEnosysSyscall();
}

/**
 * @tc.name: TestSeccompCustomAllowSyscall
 * @tc.desc: Verify category-1/2 syscalls are allowed in app_custom.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompCustomAllowSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompCustomAllowSyscall();
}

/**
 * @tc.name: TestSeccompCustomSelfDefineSyscall
 * @tc.desc: Verify @selfDefineSyscall number-allowed syscalls are not blocked in app_custom.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompCustomSelfDefineSycall001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompCustomSelfDefineSyscall();
}

/**
 * @tc.name: TestSeccompCustomFilterLoaded
 * @tc.desc: Verify filter libraries are loaded and behave correctly.
 * @tc.type: FUNC
 * @tc.require: issueI5IUWJ
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SeccompCustomFilterLoaded001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSeccompCustomFilterLoaded();
}
#endif

#if defined __aarch64__
/**
 * @tc.name: TestSubspawnFilterLoad
 * @tc.desc: Verify subspawn seccomp filter is loaded and BPF is active.
 * @tc.type: FUNC
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SubspawnFilterLoad001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSubspawnFilterLoad();
}

/**
 * @tc.name: TestSubspawnNormalAppAllowlist
 * @tc.desc: Verify subspawn allows normal_app whitelisted syscalls.
 * @tc.type: FUNC
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SubspawnNormalAppAllowlist001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSubspawnNormalAppAllowlist();
}

/**
 * @tc.name: TestSubspawnSetuidFilter
 * @tc.desc: Verify subspawn setuid/setresuid arg filtering and unauthorized syscall blocking.
 * @tc.type: FUNC
 */
HWTEST_F(SeccompUnitTest, Init_Seccomp_SubspawnSetuidFilter001, TestSize.Level0)
{
    SeccompUnitTest test;
    test.TestSubspawnSetuidFilter();
}
#endif

HWTEST_F(SeccompUnitTest, Init_Seccomp_SetPolicyNullName, TestSize.Level1)
{
    bool ret = SetSeccompPolicyWithName(SYSTEM_SA, nullptr);
    EXPECT_FALSE(ret);
}

HWTEST_F(SeccompUnitTest, Init_Seccomp_SetPolicySystemOthers, TestSize.Level1)
{
    bool ret = SetSeccompPolicyWithName(SYSTEM_OTHERS, "nonexistent_filter");
    EXPECT_TRUE(ret);
}

HWTEST_F(SeccompUnitTest, Init_Seccomp_IsEnableSeccomp, TestSize.Level1)
{
    bool ret = IsEnableSeccomp();
    EXPECT_TRUE(ret);
}

HWTEST_F(SeccompUnitTest, Init_Seccomp_SetPolicyInvalidName, TestSize.Level1)
{
    pid_t pid = fork();
    if (pid == 0) {
        bool ret = SetSeccompPolicyWithName(SYSTEM_SA, "nonexistent_filter_name");
        exit(ret ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    EXPECT_TRUE(WIFEXITED(status));
}

HWTEST_F(SeccompUnitTest, Init_Seccomp_SetPolicyLongName, TestSize.Level1)
{
    char longName[4096] = {0};
    memset_s(longName, sizeof(longName), 'a', sizeof(longName) - 1);
    pid_t pid = fork();
    if (pid == 0) {
        bool ret = SetSeccompPolicyWithName(SYSTEM_SA, longName);
        exit(ret ? EXIT_SUCCESS : EXIT_FAILURE);
    }
    int status = 0;
    waitpid(pid, &status, 0);
    EXPECT_TRUE(WIFEXITED(status));
}
}
