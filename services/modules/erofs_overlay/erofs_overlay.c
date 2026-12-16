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

/*
 * EROFS overlay backing store and three-target mount transaction:
 *   F2FS /data/overlay/store -> per-partition upper and work directories
 */

#include <errno.h>
#include <fcntl.h>
#include <mntent.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <sys/types.h>
#include <linux/magic.h>

#ifdef WITH_SELINUX
#include <selinux/selinux.h>
#endif

#include "init_module_engine.h"
#include "plugin_adapter.h"
#include "parameter.h"
#include "erofs_overlay.h"

#define DATA_MNT       "/data"
#define OVERLAY_DIR    DATA_MNT "/overlay"
#define STORE_DIR      OVERLAY_DIR "/store"
#define MAX_PATH_LEN   256

/* Buffer sizes preserve the existing diagnostic and probe limits. */
#define ERROR_STAGE_SIZE 64
#define ERROR_DETAIL_SIZE 80
#define REQUEST_VALUE_SIZE 32
#define OVERLAY_OPTIONS_SIZE 1024
#define SUB_MOUNT_SOURCE_SIZE 64
#define FILE_READ_PROBE_SIZE 64

#define OVERLAY_DIRECTORY_MODE 0755
#define FILE_MODE_MASK 07777
#define GROUP_OTHER_WRITE_MASK (S_IWGRP | S_IWOTH)
#define OVERLAY_ROOT_UID 0
#define MAX_TARGET_OVERLAYS 1
#define OVERLAY_INVALID_FD (-1)

#define OVERLAY_STAGE_PREFIX "overlay-"

/* F2FS ioctl ABI and on-disk feature bit from the kernel's f2fs headers. */
#define F2FS_GET_FEATURES _IOR(0xf5, 12, uint32_t)
#define F2FS_CASEFOLD_FEATURE 0x00001000U

#define OVERLAY_SELINUX_CTX "u:object_r:data_overlay_file:s0"

/* Some musl/kernel header combinations do not provide this constant. */
#ifndef EROFS_SUPER_MAGIC
#define EROFS_SUPER_MAGIC 0xE0F5E1E2
#endif

#define KEY_REQUEST "persist.overlay.mount.request"
#define KEY_LEGACY  "persist.overlay.mount.enable"
#define KEY_STATE   "sys.overlay.mount.store"
#define KEY_ERROR   "persist.overlay.mount.last_error"

/* These results are separate from errors while parsing the mount table. */
enum {
    OVERLAY_STORE_ONLY = 1,
};

enum {
    OVERLAY_STATE_TABLE_ERROR = -2,
    OVERLAY_STATE_CONFLICT = -1,
    OVERLAY_STATE_NONE = 0,
    OVERLAY_STATE_MATCH = 1,
};

/* Writable parameter values must fit in 96 bytes, including the terminator. */
static char g_lastErr[PARAM_VALUE_LEN_MAX] = {0};
static char g_lastStage[ERROR_STAGE_SIZE] = {0};
static int g_lastErrno = 0;
static bool g_errorRecorded = false;

static void WriteStatusParam(const char *key, const char *value)
{
    int savedErrno = errno;
    int result = SystemWriteParam(key, value);
    if (result != OVERLAY_OK) {
        PLUGIN_LOGE("overlay status write failed: key=%s result=%d", key, result);
    }
    errno = savedErrno;
}

static void ClearError(void)
{
    g_lastErrno = 0;
    g_lastErr[0] = '\0';
    g_lastStage[0] = '\0';
    g_errorRecorded = true;
    WriteStatusParam(KEY_ERROR, "");
}

static void SetError(const char *stage, int err)
{
    g_lastErrno = (err != 0) ? err : EIO;
    (void)snprintf(g_lastStage, sizeof(g_lastStage), "%s", stage);
    (void)snprintf(g_lastErr, sizeof(g_lastErr), "%s:%s", stage, strerror(g_lastErrno));
    g_errorRecorded = true;
    PLUGIN_LOGE("%s", g_lastErr);
    WriteStatusParam(KEY_ERROR, g_lastErr);
}

void ErofsOverlayPublishLastError(void)
{
    /* The later full private-parameter load can overwrite the early result.
     * Republish only our cached result, without retrying any filesystem work. */
    if (g_errorRecorded) {
        WriteStatusParam(KEY_ERROR, g_lastErr);
    }
}

/* Keep D2's stage/target even when the persistent error cannot be written. */
static void SetRunState(const char *prefix)
{
    char state[PARAM_VALUE_LEN_MAX] = {0};
    if (g_lastErrno != 0 &&
        strncmp(g_lastStage, OVERLAY_STAGE_PREFIX, sizeof(OVERLAY_STAGE_PREFIX) - 1) == 0) {
        (void)snprintf(state, sizeof(state), "%s:%d:%s", prefix, g_lastErrno, g_lastStage);
    } else if (g_lastErrno != 0) {
        (void)snprintf(state, sizeof(state), "%s:%d", prefix, g_lastErrno);
    } else {
        (void)snprintf(state, sizeof(state), "%s", prefix);
    }
    WriteStatusParam(KEY_STATE, state);
}

/* Do not depend on the return value of SystemReadParam; check the buffer instead. */
static void ReadParam(const char *key, char *buf, unsigned int len)
{
    unsigned int size = 0;
    if (len == 0) {
        return;
    }
    buf[0] = '\0';
    size = len - 1;
    (void)SystemReadParam(key, buf, &size);
    buf[len - 1] = '\0';
}

static int EnsureDir(const char *path, mode_t mode)
{
    char tmp[MAX_PATH_LEN] = {0};
    size_t len = strlen(path);
    if (len == 0 || len >= sizeof(tmp)) {
        errno = ENAMETOOLONG;
        return OVERLAY_ERROR;
    }
    (void)memcpy(tmp, path, len + 1);
    for (char *p = tmp + 1; *p != '\0'; p++) {
        if (*p != '/') {
            continue;
        }
        *p = '\0';
        if ((mkdir(tmp, mode) != 0) && (errno != EEXIST)) {
            return OVERLAY_ERROR;
        }
        struct stat st;
        if (lstat(tmp, &st) != 0) {
            return OVERLAY_ERROR;
        }
        if (!S_ISDIR(st.st_mode)) {
            errno = ENOTDIR;
            return OVERLAY_ERROR;
        }
        *p = '/';
    }
    if ((mkdir(tmp, mode) != 0) && (errno != EEXIST)) {
        return OVERLAY_ERROR;
    }
    struct stat st;
    if (lstat(tmp, &st) != 0) {
        return OVERLAY_ERROR;
    }
    if (!S_ISDIR(st.st_mode)) {
        errno = ENOTDIR;
        return OVERLAY_ERROR;
    }
    return OVERLAY_OK;
}

/* Refuse an old loop mount, a bind mount, or any other mount in the private tree. */
static int CheckStoreMounts(void)
{
    FILE *fp = fopen("/proc/mounts", "r");
    if (fp == NULL) {
        return OVERLAY_ERROR;
    }
    const size_t prefixLen = sizeof(OVERLAY_DIR) - 1;
    struct mntent *entry;
    int result = OVERLAY_OK;
    while ((entry = getmntent(fp)) != NULL) {
        const char *name = entry->mnt_dir;
        if (strncmp(name, OVERLAY_DIR, prefixLen) == 0 &&
            (name[prefixLen] == '\0' || name[prefixLen] == '/')) {
            result = OVERLAY_ERROR;
            errno = EBUSY;
            break;
        }
    }
    if (ferror(fp)) {
        result = OVERLAY_ERROR;
        errno = EIO;
    }
    int savedErrno = errno;
    (void)fclose(fp);
    errno = savedErrno;
    return result;
}

static int TagPath(const char *path, const char *expected)
{
#ifdef WITH_SELINUX
    int enabled = is_selinux_enabled();
    if (enabled <= 0) {
        return enabled;
    }
    char *context = NULL;
    int result = lgetfilecon(path, &context);
    if (result >= 0 && context != NULL && strcmp(context, expected) == 0) {
        freecon(context);
        return OVERLAY_OK;
    }
    int savedErrno = errno;
    freecon(context);
    if (result < 0 && savedErrno != ENODATA) {
        errno = savedErrno;
        return OVERLAY_ERROR;
    }
    if (lsetfilecon(path, expected) != 0) {
        return OVERLAY_ERROR;
    }
    context = NULL;
    result = lgetfilecon(path, &context);
    bool matches = result >= 0 && context != NULL && strcmp(context, expected) == 0;
    savedErrno = result < 0 ? errno : EACCES;
    freecon(context);
    if (!matches) {
        errno = savedErrno;
        return OVERLAY_ERROR;
    }
#else
    (void)path;
    (void)expected;
#endif
    return OVERLAY_OK;
}

static int TagOverlayPath(const char *path)
{
    return TagPath(path, OVERLAY_SELINUX_CTX);
}

static int CheckProbeLabel(int fd);

/* The parent is labeled first; let new inodes inherit it. Do not change init's
 * process-wide fscreate context, or hide an incompatible active override. */
static int CreateProbeFile(char *path)
{
#ifdef WITH_SELINUX
    char *context = NULL;
    int enabled = is_selinux_enabled();
    if (enabled < 0 || (enabled && getfscreatecon(&context) != 0)) {
        return OVERLAY_ERROR;
    }
    bool compatible = context == NULL || strcmp(context, OVERLAY_SELINUX_CTX) == 0;
    freecon(context);
    if (!compatible) {
        errno = EACCES;
        return OVERLAY_ERROR;
    }
#endif
    return mkostemp(path, O_CLOEXEC);
}

static int CheckProbeLabel(int fd)
{
#ifdef WITH_SELINUX
    int enabled = is_selinux_enabled();
    if (enabled <= 0) {
        return enabled;
    }
    char *context = NULL;
    int result = fgetfilecon(fd, &context);
    bool matches = result >= 0 && context != NULL && strcmp(context, OVERLAY_SELINUX_CTX) == 0;
    int savedErrno = result < 0 ? errno : EACCES;
    freecon(context);
    if (!matches) {
        errno = savedErrno;
        return OVERLAY_ERROR;
    }
#else
    (void)fd;
#endif
    return OVERLAY_OK;
}

/* A unique probe exercises the labeled backing directory and is removed afterwards. */
static int ProbeStoreReadWrite(void)
{
    char path[] = STORE_DIR "/.erofs_store_probe_XXXXXX";
    int fd = CreateProbeFile(path);
    if (fd < 0) {
        return OVERLAY_ERROR;
    }
    const char content[] = "erofs-store-rw\n";
    char buffer[sizeof(content)] = {0};
    int result = OVERLAY_ERROR;
    if (CheckProbeLabel(fd) == OVERLAY_OK) {
        ssize_t n;
        do {
            n = write(fd, content, sizeof(content));
        } while (n < 0 && errno == EINTR);
        if (n == (ssize_t)sizeof(content) && fsync(fd) == 0) {
            do {
                n = pread(fd, buffer, sizeof(buffer), 0);
            } while (n < 0 && errno == EINTR);
            if (n == (ssize_t)sizeof(content) && memcmp(buffer, content, sizeof(content)) == 0) {
                result = OVERLAY_OK;
            } else if (n >= 0) {
                errno = EIO;
            }
        } else if (n >= 0 && n != (ssize_t)sizeof(content)) {
            errno = EIO;
        }
    }
    int savedErrno = errno;
    if (unlink(path) != 0 && result == OVERLAY_OK) {
        savedErrno = errno;
        result = OVERLAY_ERROR;
    }
    if (close(fd) != 0 && result == OVERLAY_OK) {
        savedErrno = errno;
        result = OVERLAY_ERROR;
    }
    errno = savedErrno;
    return result;
}

static int PrepareStoreDirectory(const char *path)
{
    if (EnsureDir(path, OVERLAY_DIRECTORY_MODE) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    struct stat st;
    if (lstat(path, &st) != 0) {
        return OVERLAY_ERROR;
    }
    if (st.st_uid != OVERLAY_ROOT_UID || (st.st_mode & GROUP_OTHER_WRITE_MASK) != 0) {
        errno = EACCES;
        return OVERLAY_ERROR;
    }
    return TagOverlayPath(path);
}

static int ReadDataFeatures(uint32_t *features)
{
    int fd = open(DATA_MNT, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return OVERLAY_ERROR;
    }
    int result = ioctl(fd, F2FS_GET_FEATURES, features);
    int savedErrno = errno;
    (void)close(fd);
    errno = savedErrno;
    return result;
}

static int CheckDataFilesystem(void)
{
    struct statfs fs;
    if (statfs(DATA_MNT, &fs) != 0) {
        SetError("data-statfs", errno);
        return OVERLAY_ERROR;
    }
    if ((uint32_t)fs.f_type != F2FS_SUPER_MAGIC || (fs.f_flags & MS_RDONLY) != 0) {
        SetError("data-filesystem", EOPNOTSUPP);
        return OVERLAY_ERROR;
    }
    uint32_t features = 0;
    if (ReadDataFeatures(&features) != OVERLAY_OK) {
        SetError("data-features", errno);
        return OVERLAY_ERROR;
    }
    if ((features & F2FS_CASEFOLD_FEATURE) != 0) {
        SetError("data-casefold", EOPNOTSUPP);
        return OVERLAY_ERROR;
    }
    return OVERLAY_OK;
}

static int PrepareStore(void)
{
    if (CheckStoreMounts() != OVERLAY_OK) {
        SetError("store-mount-conflict", errno);
        return OVERLAY_ERROR;
    }
    if (PrepareStoreDirectory(OVERLAY_DIR) != OVERLAY_OK ||
        PrepareStoreDirectory(STORE_DIR) != OVERLAY_OK) {
        SetError("store-directory", errno);
        return OVERLAY_ERROR;
    }
    if (ProbeStoreReadWrite() != OVERLAY_OK) {
        SetError("store-read-write", errno);
        return OVERLAY_ERROR;
    }
    return OVERLAY_OK;
}

#define MAX_TARGET_PROBES 2

typedef struct {
    const char *name;
    const char *merged;
    const char *probes[MAX_TARGET_PROBES];
} OverlayTarget;

static const OverlayTarget g_overlays[] = {
    { "system", "/system", { "/system/bin/sdc",
        "/system/etc/selinux/targeted/contexts/hdf_service_contexts" } },
    { "vendor", "/vendor", { "/vendor/etc/selinux/targeted/contexts/hdf_service_contexts", NULL } },
    { "sys_prod", "/sys_prod", { NULL, NULL } },
};

#define OVERLAY_COUNT (sizeof(g_overlays) / sizeof(g_overlays[0]))
#define MAX_SUB_MOUNTS 8
#define MOUNTINFO_LINE_SIZE 4096

#ifndef OVERLAYFS_SUPER_MAGIC
#define OVERLAYFS_SUPER_MAGIC 0x794c7630
#endif

typedef struct {
    mode_t mode;
    uid_t uid;
    gid_t gid;
    char context[MAX_PATH_LEN];
    bool probePresent[MAX_TARGET_PROBES];
    char probeContext[MAX_TARGET_PROBES][MAX_PATH_LEN];
} LowerIdentity;

typedef struct {
    char point[MAX_PATH_LEN];
    int fd;                     /* O_PATH pins the original mount, even when hidden. */
    bool replayed;
} SubMount;

typedef struct {
    const OverlayTarget *target;
    LowerIdentity lower;
    bool mounted;
    size_t subCount;
    SubMount subs[MAX_SUB_MOUNTS];
} OverlayMount;

static LowerIdentity g_verifiedLower[OVERLAY_COUNT];
static bool g_overlaysVerified = false;
static bool g_overlayRollbackIncomplete = false;

static void SetOverlayError(const char *stage, const OverlayTarget *target, int error)
{
    char detail[ERROR_DETAIL_SIZE];
    (void)snprintf(detail, sizeof(detail), "%s:%s", stage, target->name);
    SetError(detail, error);
}

static int OverlayPaths(const OverlayTarget *target, char *upper, char *work)
{
    int a = snprintf(upper, MAX_PATH_LEN, STORE_DIR "/%s/upper", target->name);
    /* Older work directories can contain whiteouts with the store label. */
    int b = snprintf(work, MAX_PATH_LEN, STORE_DIR "/%s/workdir", target->name);
    if (a < 0 || a >= MAX_PATH_LEN || b < 0 || b >= MAX_PATH_LEN) {
        errno = ENAMETOOLONG;
        return OVERLAY_ERROR;
    }
    return OVERLAY_OK;
}

static int ReadPathContext(const char *path, char *out, size_t size)
{
    out[0] = '\0';
#ifdef WITH_SELINUX
    int enabled = is_selinux_enabled();
    if (enabled <= 0) {
        return enabled;
    }
    char *context = NULL;
    int result = lgetfilecon(path, &context);
    int savedErrno = errno;
    if (result >= 0) {
        if (context == NULL || strlen(context) >= size) {
            result = OVERLAY_ERROR;
            savedErrno = EOVERFLOW;
        } else {
            (void)strcpy(out, context);
        }
    }
    freecon(context);
    errno = savedErrno;
    return result < 0 ? OVERLAY_ERROR : OVERLAY_OK;
#else
    (void)path;
    (void)size;
    return OVERLAY_OK;
#endif
}

/* Read existing file data only; never execute or modify a probe target. */
static int ProbeOriginalFile(const char *path, char *context, size_t size)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        return OVERLAY_ERROR;
    }
    struct stat st;
    int result = fstat(fd, &st);
    if (result == OVERLAY_OK && !S_ISREG(st.st_mode)) {
        errno = EINVAL;
        result = OVERLAY_ERROR;
    }
    char bytes[FILE_READ_PROBE_SIZE];
    if (result == OVERLAY_OK) {
        ssize_t n;
        do {
            n = pread(fd, bytes, sizeof(bytes), 0);
        } while (n < 0 && errno == EINTR);
        if (n < 0) {
            result = OVERLAY_ERROR;
        }
    }
    if (result == OVERLAY_OK) {
        result = ReadPathContext(path, context, size);
    }
    int savedErrno = errno;
    if (close(fd) != 0 && result == OVERLAY_OK) {
        result = OVERLAY_ERROR;
        savedErrno = errno;
    }
    errno = savedErrno;
    return result;
}

static int CaptureLower(const OverlayTarget *target, LowerIdentity *lower)
{
    struct stat st;
    if (lstat(target->merged, &st) != 0) {
        return OVERLAY_ERROR;
    }
    if (!S_ISDIR(st.st_mode)) {
        errno = ENOTDIR;
        return OVERLAY_ERROR;
    }
    lower->mode = st.st_mode & FILE_MODE_MASK;
    lower->uid = st.st_uid;
    lower->gid = st.st_gid;
    if (ReadPathContext(target->merged, lower->context, sizeof(lower->context)) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    for (size_t i = 0; i < MAX_TARGET_PROBES; i++) {
        const char *probe = target->probes[i];
        if (probe == NULL) {
            continue;
        }
        if (lstat(probe, &st) != 0) {
            if (errno == ENOENT) {
                continue; /* Products may omit sdc or one HDF context file. */
            }
            int savedErrno = errno;
            PLUGIN_LOGE("overlay lower probe stat failed: path=%s errno=%d", probe, savedErrno);
            errno = savedErrno;
            return OVERLAY_ERROR;
        }
        lower->probePresent[i] = true;
        if (ProbeOriginalFile(probe, lower->probeContext[i], sizeof(lower->probeContext[i])) != OVERLAY_OK) {
            int savedErrno = errno;
            PLUGIN_LOGE("overlay lower probe read failed: path=%s errno=%d", probe, savedErrno);
            errno = savedErrno;
            return OVERLAY_ERROR;
        }
    }
    return OVERLAY_OK;
}

static int PrepareUpper(const OverlayTarget *target, const LowerIdentity *lower)
{
    char directory[MAX_PATH_LEN];
    char upper[MAX_PATH_LEN], work[MAX_PATH_LEN];
    int length = snprintf(directory, sizeof(directory), STORE_DIR "/%s", target->name);
    if (length < 0 || (size_t)length >= sizeof(directory)) {
        errno = ENAMETOOLONG;
        return OVERLAY_ERROR;
    }
    if (PrepareStoreDirectory(directory) != OVERLAY_OK ||
        OverlayPaths(target, upper, work) != OVERLAY_OK ||
        PrepareStoreDirectory(work) != OVERLAY_OK ||
        EnsureDir(upper, OVERLAY_DIRECTORY_MODE) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    struct stat st, store;
    if (lstat(upper, &st) != 0 || stat(STORE_DIR, &store) != 0) {
        return OVERLAY_ERROR;
    }
    if (st.st_dev != store.st_dev) {
        errno = EXDEV;
        return OVERLAY_ERROR;
    }
    bool ownerChanged = st.st_uid != lower->uid || st.st_gid != lower->gid;
    if (ownerChanged && lchown(upper, lower->uid, lower->gid) != 0) {
        return OVERLAY_ERROR;
    }
    /* Set ownership/mode before relabeling a fresh upper root. No recursion. */
    if ((ownerChanged || (st.st_mode & FILE_MODE_MASK) != lower->mode) && chmod(upper, lower->mode) != 0) {
        return OVERLAY_ERROR;
    }
    if (lower->context[0] != '\0' && TagPath(upper, lower->context) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    if (lstat(work, &st) != 0) {
        return OVERLAY_ERROR;
    }
    if (st.st_dev != store.st_dev) {
        errno = EXDEV;
        return OVERLAY_ERROR;
    }
    return OVERLAY_OK;
}

static int MergedCheckFailed(const OverlayTarget *target, const char *check, int error)
{
    char stage[ERROR_STAGE_SIZE];
    (void)snprintf(stage, sizeof(stage), "overlay-verify-%s", check);
    SetOverlayError(stage, target, error);
    errno = error;
    return OVERLAY_ERROR;
}

static int VerifyMergedRoot(const OverlayTarget *target, const LowerIdentity *lower)
{
    struct statfs fs;
    struct stat st;
    char context[MAX_PATH_LEN];
    if (statfs(target->merged, &fs) != 0) {
        return MergedCheckFailed(target, "statfs", errno);
    }
    if (lstat(target->merged, &st) != 0) {
        return MergedCheckFailed(target, "stat", errno);
    }
    PLUGIN_LOGI("overlay inspect %s: type=%#lx flags=%#lx mode=%#o uid=%u gid=%u; "
        "lower mode=%#o uid=%u gid=%u", target->merged, (unsigned long)fs.f_type,
        (unsigned long)fs.f_flags, (unsigned int)(st.st_mode & FILE_MODE_MASK),
        (unsigned int)st.st_uid, (unsigned int)st.st_gid, (unsigned int)lower->mode,
        (unsigned int)lower->uid, (unsigned int)lower->gid);
    if ((uint32_t)fs.f_type != (uint32_t)OVERLAYFS_SUPER_MAGIC) {
        return MergedCheckFailed(target, "fs-type", EINVAL);
    }
    if (fs.f_flags & MS_RDONLY) {
        return MergedCheckFailed(target, "readonly", EINVAL);
    }
    if (!S_ISDIR(st.st_mode)) {
        return MergedCheckFailed(target, "root-type", EINVAL);
    }
    if ((st.st_mode & FILE_MODE_MASK) != lower->mode) {
        return MergedCheckFailed(target, "root-mode", EINVAL);
    }
    if (st.st_uid != lower->uid || st.st_gid != lower->gid) {
        return MergedCheckFailed(target, "root-owner", EINVAL);
    }
    if (ReadPathContext(target->merged, context, sizeof(context)) != OVERLAY_OK) {
        return MergedCheckFailed(target, "root-context", errno);
    }
    if (strcmp(context, lower->context) != 0) {
        PLUGIN_LOGE("overlay root label mismatch on %s: actual=%s expected=%s",
            target->merged, context, lower->context);
        return MergedCheckFailed(target, "root-label", EACCES);
    }
    int fd = open(target->merged, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        return MergedCheckFailed(target, "root-open", errno);
    }
    if (close(fd) != 0) {
        return MergedCheckFailed(target, "root-close", errno);
    }
    return OVERLAY_OK;
}

static int VerifyMergedProbes(const OverlayTarget *target, const LowerIdentity *lower)
{
    char context[MAX_PATH_LEN];
    for (size_t i = 0; i < MAX_TARGET_PROBES; i++) {
        if (!lower->probePresent[i]) {
            continue;
        }
        const char *probe = target->probes[i];
        if (ProbeOriginalFile(probe, context, sizeof(context)) != OVERLAY_OK) {
            int savedErrno = errno;
            PLUGIN_LOGE("overlay merged probe read failed: path=%s errno=%d", probe, savedErrno);
            return MergedCheckFailed(target, "probe-read", savedErrno);
        }
        if (strcmp(context, lower->probeContext[i]) != 0) {
            PLUGIN_LOGE("overlay probe label mismatch on %s: actual=%s expected=%s",
                probe, context, lower->probeContext[i]);
            return MergedCheckFailed(target, "probe-label", EACCES);
        }
    }
    return OVERLAY_OK;
}

static int VerifyMerged(const OverlayTarget *target, const LowerIdentity *lower)
{
    if (VerifyMergedRoot(target, lower) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    return VerifyMergedProbes(target, lower);
}

static bool MountOptionEquals(const char *options, const char *key, const char *value)
{
    size_t keyLen = strlen(key), valueLen = strlen(value);
    while (*options != '\0') {
        size_t len = strcspn(options, ",\n");
        if (len == keyLen + 1 + valueLen && strncmp(options, key, keyLen) == 0 &&
            options[keyLen] == '=' && strncmp(options + keyLen + 1, value, valueLen) == 0) {
            return true;
        }
        options += len;
        if (*options != ',') {
            break;
        }
        options++;
    }
    return false;
}

/* 0: no overlay, 1: our exact target/options, -1: conflict, -2: table error. */
static int CheckOverlayMountLine(char *save, const OverlayTarget *target,
    const char *upper, const char *work, unsigned int *overlayCount)
{
    char *sep;
    do {
        sep = strtok_r(NULL, " ", &save);
    } while (sep != NULL && strcmp(sep, "-") != 0);
    char *type = strtok_r(NULL, " ", &save);
    char *source = strtok_r(NULL, " ", &save);
    char *options = strtok_r(NULL, " \n", &save);
    if (sep == NULL || type == NULL || source == NULL || options == NULL) {
        errno = EINVAL;
        return OVERLAY_STATE_TABLE_ERROR;
    }
    if (strcmp(type, "overlay") != 0) {
        return strcmp(type, "erofs") == 0 ? OVERLAY_STATE_NONE : OVERLAY_STATE_CONFLICT;
    }
    (*overlayCount)++;
    bool matches = MountOptionEquals(options, "lowerdir", target->merged) &&
        MountOptionEquals(options, "upperdir", upper) &&
        MountOptionEquals(options, "workdir", work);
    return matches ? OVERLAY_STATE_MATCH : OVERLAY_STATE_CONFLICT;
}

static int CheckOverlayState(const OverlayTarget *target)
{
    FILE *fp = fopen("/proc/self/mountinfo", "r");
    if (fp == NULL) {
        return OVERLAY_STATE_TABLE_ERROR;
    }
    char line[MOUNTINFO_LINE_SIZE], upper[MAX_PATH_LEN], work[MAX_PATH_LEN];
    int result = OverlayPaths(target, upper, work) == OVERLAY_OK ?
        OVERLAY_STATE_NONE : OVERLAY_STATE_TABLE_ERROR;
    unsigned int overlayCount = 0;
    while (result != OVERLAY_STATE_TABLE_ERROR && fgets(line, sizeof(line), fp) != NULL) {
        if (strchr(line, '\n') == NULL && !feof(fp)) {
            errno = EOVERFLOW;
            result = OVERLAY_STATE_TABLE_ERROR;
            break;
        }
        char *save = NULL;
        (void)strtok_r(line, " ", &save);
        (void)strtok_r(NULL, " ", &save);
        (void)strtok_r(NULL, " ", &save);
        (void)strtok_r(NULL, " ", &save);
        char *point = strtok_r(NULL, " ", &save);
        if (point == NULL || strcmp(point, target->merged) != 0) {
            continue;
        }
        result = CheckOverlayMountLine(save, target, upper, work, &overlayCount);
    }
    if (ferror(fp)) {
        errno = EIO;
        result = OVERLAY_STATE_TABLE_ERROR;
    }
    int savedErrno = errno;
    (void)fclose(fp);
    errno = savedErrno;
    return overlayCount > MAX_TARGET_OVERLAYS ? OVERLAY_STATE_CONFLICT : result;
}

/* Pin exact original submount roots; do not reconstruct paths from devices. */
static int PinSubMount(OverlayMount *item, const char *point)
{
    /* Escaped paths and duplicate/stacked submounts need a separate design. */
    if (strchr(point, '\\') != NULL || strlen(point) >= MAX_PATH_LEN || item->subCount == MAX_SUB_MOUNTS) {
        errno = EOVERFLOW;
        return OVERLAY_ERROR;
    }
    for (size_t i = 0; i < item->subCount; i++) {
        if (strcmp(point, item->subs[i].point) == 0) {
            errno = EBUSY;
            return OVERLAY_ERROR;
        }
    }
    SubMount *sub = &item->subs[item->subCount];
    sub->fd = open(point, O_PATH | O_CLOEXEC);
    if (sub->fd < 0) {
        return OVERLAY_ERROR;
    }
    (void)strcpy(sub->point, point);
    item->subCount++;
    return OVERLAY_OK;
}

static void SortSubMounts(OverlayMount *item)
{
    /* Parents must be replayed before children. */
    for (size_t i = 1; i < item->subCount; i++) {
        SubMount sub = item->subs[i];
        size_t j = i;
        while (j > 0 && strlen(item->subs[j - 1].point) > strlen(sub.point)) {
            item->subs[j] = item->subs[j - 1];
            j--;
        }
        item->subs[j] = sub;
    }
}

static int CollectSubMounts(OverlayMount *item)
{
    FILE *fp = fopen("/proc/self/mountinfo", "r");
    if (fp == NULL) {
        return OVERLAY_ERROR;
    }
    char line[MOUNTINFO_LINE_SIZE];
    size_t targetLen = strlen(item->target->merged);
    int result = OVERLAY_OK;
    while (fgets(line, sizeof(line), fp) != NULL) {
        if (strchr(line, '\n') == NULL && !feof(fp)) {
            errno = EOVERFLOW;
            result = OVERLAY_ERROR;
            break;
        }
        char *save = NULL;
        (void)strtok_r(line, " ", &save);
        (void)strtok_r(NULL, " ", &save);
        (void)strtok_r(NULL, " ", &save);
        (void)strtok_r(NULL, " ", &save);
        char *point = strtok_r(NULL, " ", &save);
        if (point == NULL || strncmp(point, item->target->merged, targetLen) != 0 || point[targetLen] != '/') {
            continue;
        }
        if (PinSubMount(item, point) != OVERLAY_OK) {
            result = OVERLAY_ERROR;
            break;
        }
    }
    if (ferror(fp)) {
        errno = EIO;
        result = OVERLAY_ERROR;
    }
    int savedErrno = errno;
    (void)fclose(fp);
    errno = savedErrno;
    SortSubMounts(item);
    return result;
}

static int ReplaySubMounts(OverlayMount *item)
{
    for (size_t i = 0; i < item->subCount; i++) {
        char from[SUB_MOUNT_SOURCE_SIZE];
        (void)snprintf(from, sizeof(from), "/proc/self/fd/%d", item->subs[i].fd);
        if (mount(from, item->subs[i].point, NULL, MS_BIND, NULL) != 0) {
            return OVERLAY_ERROR;
        }
        item->subs[i].replayed = true;
    }
    return OVERLAY_OK;
}

/* Keep the failed mount result unless resource cleanup is incomplete. */
static int RollbackOverlays(OverlayMount *items)
{
    int result = OVERLAY_ERROR;
    for (size_t n = OVERLAY_COUNT; n > 0; n--) {
        OverlayMount *item = &items[n - 1];
        bool busy = false;
        for (size_t j = item->subCount; j > 0; j--) {
            SubMount *sub = &item->subs[j - 1];
            if (sub->replayed && umount2(sub->point, 0) != 0) {
                SetOverlayError("overlay-rollback-sub", item->target, errno);
                busy = true;
                result = OVERLAY_CLEANUP_INCOMPLETE;
            }
        }
        if (item->mounted && !busy && umount2(item->target->merged, 0) != 0) {
            SetOverlayError("overlay-rollback", item->target, errno);
            result = OVERLAY_CLEANUP_INCOMPLETE;
        }
    }
    g_overlayRollbackIncomplete = result == OVERLAY_CLEANUP_INCOMPLETE;
    return result;
}

static void CloseSubMounts(OverlayMount *items)
{
    for (size_t i = 0; i < OVERLAY_COUNT; i++) {
        for (size_t j = 0; j < items[i].subCount; j++) {
            (void)close(items[i].subs[j].fd);
        }
    }
}

static int MountOneOverlay(OverlayMount *item)
{
    const OverlayTarget *target = item->target;
    char upper[MAX_PATH_LEN], work[MAX_PATH_LEN];
    char options[OVERLAY_OPTIONS_SIZE];
    if (PrepareUpper(target, &item->lower) != OVERLAY_OK ||
        OverlayPaths(target, upper, work) != OVERLAY_OK) {
        SetOverlayError("overlay-prepare", target, errno);
        return OVERLAY_ERROR;
    }
    if (CollectSubMounts(item) != OVERLAY_OK) {
        SetOverlayError("overlay-submounts", target, errno);
        return OVERLAY_ERROR;
    }
    int n = snprintf(options, sizeof(options), "lowerdir=%s,upperdir=%s,workdir=%s",
        target->merged, upper, work);
    if (n < 0 || (size_t)n >= sizeof(options)) {
        SetOverlayError("overlay-options", target, ENAMETOOLONG);
        return OVERLAY_ERROR;
    }
    if (mount("overlay", target->merged, "overlay", 0, options) != 0) {
        int savedErrno = errno;
        PLUGIN_LOGE("overlay mount failed: target=%s options=%s errno=%d",
            target->merged, options, savedErrno);
        SetOverlayError("overlay-mount", target, savedErrno);
        return OVERLAY_ERROR;
    }
    /* Record before any operation that can fail after mount succeeds. */
    item->mounted = true;
    PLUGIN_LOGI("overlay mount succeeded on %s; replaying submounts and verifying", target->merged);
    if (ReplaySubMounts(item) != OVERLAY_OK) {
        SetOverlayError("overlay-replay", target, errno);
        return OVERLAY_ERROR;
    }
    if (VerifyMerged(target, &item->lower) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    PLUGIN_LOGI("overlay verified on %s", target->merged);
    return OVERLAY_OK;
}

static int InspectOverlayTargets(OverlayMount *items, size_t *existing, size_t *erofs)
{
    for (size_t i = 0; i < OVERLAY_COUNT; i++) {
        items[i].target = &g_overlays[i];
        int state = CheckOverlayState(items[i].target);
        if (state < 0) {
            SetOverlayError("overlay-conflict", items[i].target,
                state == OVERLAY_STATE_TABLE_ERROR ? errno : EBUSY);
            return OVERLAY_ERROR;
        }
        *existing += state == OVERLAY_STATE_MATCH;
        struct statfs fs;
        if (statfs(items[i].target->merged, &fs) != 0) {
            SetOverlayError("overlay-lower", items[i].target, errno);
            return OVERLAY_ERROR;
        }
        *erofs += (uint32_t)fs.f_type == (uint32_t)EROFS_SUPER_MAGIC;
    }
    return OVERLAY_OK;
}

/* OVERLAY_STORE_ONLY: no EROFS; OVERLAY_ERROR: failure with complete cleanup. */
static int MountAllOverlays(void)
{
    if (g_overlayRollbackIncomplete) {
        SetError("overlay-rollback-pending", EBUSY);
        return OVERLAY_CLEANUP_INCOMPLETE;
    }
    OverlayMount items[OVERLAY_COUNT] = {0};
    size_t existing = 0, erofs = 0;
    if (InspectOverlayTargets(items, &existing, &erofs) != OVERLAY_OK) {
        return OVERLAY_ERROR;
    }
    if (existing != 0) {
        if (existing != OVERLAY_COUNT || !g_overlaysVerified) {
            SetError("overlay-existing-unverified", EBUSY);
            return OVERLAY_ERROR;
        }
        for (size_t i = 0; i < OVERLAY_COUNT; i++) {
            if (VerifyMerged(&g_overlays[i], &g_verifiedLower[i]) != OVERLAY_OK) {
                return OVERLAY_ERROR; /* Never remove mounts not created in this call. */
            }
        }
        return OVERLAY_OK;
    }
    if (erofs == 0) {
        return OVERLAY_STORE_ONLY;
    }
    if (erofs != OVERLAY_COUNT) {
        SetError("overlay-lower-incomplete", ENODEV);
        return OVERLAY_ERROR;
    }
    for (size_t i = 0; i < OVERLAY_COUNT; i++) {
        if (CaptureLower(items[i].target, &items[i].lower) != OVERLAY_OK) {
            SetOverlayError("overlay-lower-probe", items[i].target, errno);
            return OVERLAY_ERROR;
        }
    }
    for (size_t i = 0; i < OVERLAY_COUNT; i++) {
        if (MountOneOverlay(&items[i]) != OVERLAY_OK) {
            int result = RollbackOverlays(items);
            CloseSubMounts(items);
            return result;
        }
    }
    for (size_t i = 0; i < OVERLAY_COUNT; i++) {
        g_verifiedLower[i] = items[i].lower;
    }
    g_overlaysVerified = true;
    CloseSubMounts(items);
    return OVERLAY_OK;
}

static int FinishWithOverlays(void)
{
    int result = MountAllOverlays();
    if (result == OVERLAY_STORE_ONLY) {
        /* No erofs target on this build; the store itself is ready. */
        ClearError();
        WriteStatusParam(KEY_STATE, "store_only");
        return OVERLAY_OK;
    }
    if (result != OVERLAY_OK) {
        SetRunState(result == OVERLAY_CLEANUP_INCOMPLETE ? "failed:rollback" : "failed:overlay");
        return result;
    }
    ClearError();
    WriteStatusParam(KEY_STATE, "overlay_mounted");
    return OVERLAY_OK;
}

static bool RequestEnabled(void)
{
    char buf[REQUEST_VALUE_SIZE] = {0};

    ReadParam(KEY_REQUEST, buf, sizeof(buf));
    if (strcmp(buf, "enable") == 0) {
        return true;
    }
    if (buf[0] == '\0') {
        ReadParam(KEY_LEGACY, buf, sizeof(buf));
        if (strcmp(buf, "1") == 0) {
            PLUGIN_LOGI("legacy enable flag detected");
            return true;
        }
    }
    return false;
}

int ErofsOverlayBoot(void)
{
    g_lastErrno = 0;
    g_lastErr[0] = '\0';
    g_lastStage[0] = '\0';
    g_errorRecorded = false;
    if (!RequestEnabled()) {
        ClearError();
        WriteStatusParam(KEY_STATE, "disabled");
        PLUGIN_LOGI("overlay store disabled");
        return OVERLAY_OK;
    }
    if (CheckDataFilesystem() != OVERLAY_OK) {
        SetRunState("failed:data");
        return OVERLAY_ERROR;
    }
    if (PrepareStore() != OVERLAY_OK) {
        SetRunState("failed:store");
        return OVERLAY_ERROR;
    }
    return FinishWithOverlays();
}
