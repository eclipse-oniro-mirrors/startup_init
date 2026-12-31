/*
 * Copyright (c) 2025 Huawei Device Co., Ltd.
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
#ifndef TEST_WRAPPER_H
#define TEST_WRAPPER_H
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <grp.h>
#include <pwd.h>
#include <sys/prctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <linux/fs.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#ifdef __cplusplus
#if __cplusplus
extern "C" {
#endif
#endif

// for wrapper strdup;
char* __real_strdup(const char* string);
typedef char* (*StrdupFunc)(const char* string);
void UpdateStrdupFunc(StrdupFunc func);

// for wrapper malloc;
void* __real_malloc(size_t size);
typedef void* (*MallocFunc)(size_t size);
void UpdateMallocFunc(MallocFunc func);

// for wrapper strncat_s;
int __real_strncat_s(char *strDest, size_t destMax, const char *strSrc, size_t count);
typedef int (*StrncatSFunc)(char *strDest, size_t destMax, const char *strSrc, size_t count);
void UpdateStrncatSFunc(StrncatSFunc func);

// for wrapper mkdir;
int __real_mkdir(const char *path, mode_t mode);
typedef int (*MkdirFunc)(const char *path, mode_t mode);
void UpdateMkdirFunc(MkdirFunc func);

// for wrapper mount;
int __real_mount(const char *source, const char *target, const char *fsType, unsigned long flags, const void *data);
typedef int (*MountFunc)(const char *source, const char *target,
    const char *fsType, unsigned long flags, const void *data);
void UpdateMountFunc(MountFunc func);

// for wrapper stat;
int __real_stat(const char *pathname, struct stat *buf);
typedef int (*StatFunc)(const char *pathname, struct stat *buf);
void UpdateStatFunc(StatFunc func);

// for wrapper snprintf_s;
typedef size_t (*SnprintfSFunc)(char *strDest, size_t destMax, size_t count, const char *format, va_list args);
void UpdateSnprintfSFunc(SnprintfSFunc func);

// for wrapper open;
int RealOpen(const char *pathname, int flag, ...) __asm__("__real_open");
typedef int (*OpenFunc)(const char *pathname, int flag);
void UpdateOpenFunc(OpenFunc func);

// for wrapper close;
int __real_close(int fd);
typedef int (*CloseFunc)(int fd);
void UpdateCloseFunc(CloseFunc func);

// for wrapper recv;
ssize_t RealRecv(int fd, void *buf, size_t len, int flags) __asm__("__real_recv");
typedef ssize_t (*RecvFunc)(int fd, void *buf, size_t len, int flags);
void UpdateRecvFunc(RecvFunc func);

// for wrapper strcpy_s;
int __real_strcpy_s(char *dest, size_t destMax, const char *src);
typedef int (*StrcpySFunc)(char *dest, size_t destMax, const char *src);
void UpdateStrcpySFunc(StrcpySFunc func);

// for wrapper ioctl;
int RealIoctl(int fd, unsigned long req, ...) __asm__("__real_ioctl");
typedef int (*IoctlFunc)(int fd, int req, va_list args);
void UpdateIoctlFunc(IoctlFunc func);

// for wrapper calloc;
void* __real_calloc(size_t m, size_t n);
typedef void* (*CallocFunc)(size_t m, size_t n);
void UpdateCallocFunc(CallocFunc func);

// for wrapper minor;
int __real_minor(dev_t dev);
typedef int (*MinorFunc)(dev_t dev);
void UpdateMinorFunc(MinorFunc func);

// for wrapper memset_s;
int __real_memset_s(void *dest, size_t destMax, int c, size_t count);
typedef int (*MemsetSFunc)(void *dest, size_t destMax, int c, size_t count);
void UpdateMemsetSFunc(MemsetSFunc func);

// for wrapper memcpy_s;
int __real_memcpy_s(void *dest, size_t destMax, const void *src, size_t count);
typedef int (*MemcpySFunc)(void *dest, size_t destMax, const void *src, size_t count);
void UpdateMemcpySFunc(MemcpySFunc func);

// for wrapper read;
ssize_t __real_read(int fd, void *buf, size_t count);
typedef ssize_t (*ReadFunc)(int fd, void *buf, size_t count);
void UpdateReadFunc(ReadFunc func);

// for wrapper access;
int __real_access(const char *pathname, int mode);
typedef int (*AccessFunc)(const char *pathname, int mode);
void UpdateAccessFunc(AccessFunc func);

// for wrapper NeedDoAllResize;
int __real_NeedDoAllResize(const unsigned int fsManagerFlags);
typedef int (*NeedDoAllResizeFunc)(const unsigned int fsManagerFlags);
void UpdateNeedDoAllResizeFunc(NeedDoAllResizeFunc func);

// for wrapper fork;
pid_t __real_fork(void);
typedef pid_t (*ForkFunc)(void);
void UpdateForkFunc(ForkFunc func);

// for wrapper getenv;
char *__real_getenv(const char *name);
typedef char *(*GetenvFunc)(const char *name);
void UpdateGetenvFunc(GetenvFunc func);

// for wrapper memfd_create;
int __real_memfd_create(const char *name, unsigned flags);
typedef int (*MemfdCreateFunc)(const char *name, unsigned flags);
void UpdateMemfdCreateFunc(MemfdCreateFunc func);

// for wrapper fcntl;
int __real_fcntl(int fd, int flag, unsigned long arg);
typedef int (*FcntlFunc)(int fd, int flag, unsigned long arg);
void UpdateFcntlFunc(FcntlFunc func, int flagFilter);

// for wrapper unlinkat; asm labels keep the ld --wrap mandated link names;
int WrapUnlinkat(int dirfd, const char *pathname, int flags) __asm__("__wrap_unlinkat");
int WrapUnlinkatReal(int dirfd, const char *pathname, int flags) __asm__("__real_unlinkat");
typedef int (*UnlinkatFunc)(int dirfd, const char *pathname, int flags);
void UpdateUnlinkatFunc(UnlinkatFunc func);

// for wrapper waitpid;
pid_t __real_waitpid(pid_t pid, int *status, int options);
typedef pid_t (*WaitpidFunc)(pid_t pid, int *status, int options);
void UpdateWaitpidFunc(WaitpidFunc func);

// for wrapper pread;
ssize_t __real_pread(int fd, void* const buf, size_t count, off_t offset);
typedef ssize_t (*PreadFunc)(int fd, void* const buf, size_t count, off_t offset);
void UpdatePreadFunc(PreadFunc func);

// for wrapper setuid;
int __real_setuid(uid_t uid);
typedef int (*SetuidFunc)(uid_t uid);
void UpdateSetuidFunc(SetuidFunc func);

// for wrapper getuid;
uid_t __real_getuid(void);
typedef uid_t (*GetuidFunc)(void);
void UpdateGetuidFunc(GetuidFunc func);

// for wrapper pipe;
int __real_pipe(int fds[2]);
typedef int (*PipeFunc)(int fds[2]);
void UpdatePipeFunc(PipeFunc func);

// for wrapper write;
ssize_t __real_write(int fd, const void *buf, size_t count);
typedef ssize_t (*WriteFunc)(int fd, const void *buf, size_t count);
void UpdateWriteFunc(WriteFunc func);

// for wrapper usleep;
int __real_usleep(useconds_t usec);
typedef int (*UsleepFunc)(useconds_t usec);
void UpdateUsleepFunc(UsleepFunc func);

// for wrapper kill;
int __real_kill(pid_t pid, int sig);
typedef int (*KillFunc)(pid_t pid, int sig);
void UpdateKillFunc(KillFunc func);

// for wrapper pipe2;
int __real_pipe2(int fds[2], int flags);
typedef int (*Pipe2Func)(int fds[2], int flags);
void UpdatePipe2Func(Pipe2Func func);

// for wrapper poll;
int __real_poll(struct pollfd *fds, unsigned long nfds, int timeout);
typedef int (*PollFunc)(struct pollfd *fds, unsigned long nfds, int timeout);
void UpdatePollFunc(PollFunc func);

int RealLstat(const char *pathname,
    struct stat *buf) __asm__("__real_lstat");
int RealFchmodat(int dirfd, const char *pathname,
    mode_t mode, int flags) __asm__("__real_fchmodat");
int RealLchown(const char *pathname,
    uid_t owner, gid_t group) __asm__("__real_lchown");
int RealChown(const char *pathname,
    uid_t owner, gid_t group) __asm__("__real_chown");
struct passwd *RealGetpwnam(const char *name) __asm__("__real_getpwnam");
struct group *RealGetgrent(void) __asm__("__real_getgrent");
int RealFstatat(int dirfd, const char *pathname,
    struct stat *buf, int flags) __asm__("__real_fstatat");
void RealPluginExecCmdByName(const char *name,
    const char *cmdContent) __asm__("__real_PluginExecCmdByName");
int RealSetFileCryptPolicy(const char *dir) __asm__("__real_SetFileCryptPolicy");
#ifdef __arm__
int RealLstatTime64(const char *pathname,
    struct stat *buf) __asm__("__real___lstat_time64");
int RealStatTime64(const char *pathname,
    struct stat *buf) __asm__("__real___stat_time64");
int RealFstatatTime64(int dirfd, const char *pathname,
    struct stat *buf, int flags) __asm__("__real___fstatat_time64");
#endif

#ifdef __cplusplus
#if __cplusplus
}
#endif
#endif
#endif // TEST_WRAPPER_H
