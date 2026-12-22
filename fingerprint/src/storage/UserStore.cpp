/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SileadStorage"

#include "storage/UserStore.h"

#include <android-base/logging.h>
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

constexpr uint32_t kMetaMagic = 0x534c4d31u;  // "SLM1"
constexpr uint32_t kMetaVersionV1 = 1;
constexpr uint32_t kMetaVersionV2 = 2;
constexpr off_t kMaxFileBytes = 2 * 1024 * 1024;

// V1 binary layout kept for backward-compatible reads of existing meta.dat files.
struct PersistedMetaV1 {
    uint32_t magic;
    uint32_t version;
    uint64_t authenticatorId;
    int32_t failedAttempts;
    int32_t permanentLockout;
    int64_t lockoutUntilBootMs;
    uint32_t checksum;
};

struct PersistedMetaV2 {
    uint32_t magic;
    uint32_t version;
    uint64_t authenticatorId;
    int64_t secureUserId;
    int32_t failedAttempts;
    int32_t permanentLockout;
    int64_t lockoutUntilBootMs;
    uint32_t checksum;
};

static_assert(sizeof(PersistedMetaV1) == 40, "PersistedMetaV1 size mismatch");
static_assert(offsetof(PersistedMetaV1, checksum) == 32, "PersistedMetaV1 checksum offset mismatch");
static_assert(sizeof(PersistedMetaV2) == 48, "PersistedMetaV2 size mismatch");
static_assert(offsetof(PersistedMetaV2, checksum) == 40, "PersistedMetaV2 checksum offset mismatch");

constexpr const char* kTmpSuffix = ".tmp";

uint32_t fnv1a(const void* data, size_t len) {
    const auto* p = static_cast<const uint8_t*>(data);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; ++i) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

bool mkdirIfMissing(const std::string& path, mode_t mode) {
    if (mkdir(path.c_str(), mode) == 0 || errno == EEXIST) {
        return true;
    }
    LOG(ERROR) << "mkdir(" << path << ") failed: " << strerror(errno);
    return false;
}

bool parseNumberedName(const char* name, char prefix, const char* suffix, int32_t* outNumber) {
    if (name[0] != prefix || !std::isdigit(static_cast<unsigned char>(name[1]))) {
        return false;
    }
    int64_t val = 0;
    const char* p = name + 1;
    while (std::isdigit(static_cast<unsigned char>(*p))) {
        val = val * 10 + (*p - '0');
        if (val > std::numeric_limits<int32_t>::max()) {
            return false;
        }
        ++p;
    }
    if (val <= 0 || std::strcmp(p, suffix) != 0) {
        return false;
    }
    *outNumber = static_cast<int32_t>(val);
    return true;
}

}  // namespace

UserStore::UserStore(int32_t userId, std::string fpRootDir, std::string userDataDir)
    : mUserId(userId), mFpRootDir(std::move(fpRootDir)), mUserDataDir(std::move(userDataDir)) {}

std::string UserStore::userDir() const {
    return mFpRootDir + "/u" + std::to_string(mUserId);
}

std::string UserStore::templatePath(int32_t fid) const {
    return userDir() + "/f" + std::to_string(fid) + ".dat";
}

std::string UserStore::metaPath() const {
    return userDir() + "/meta.dat";
}

bool UserStore::ensureDirs() const {
    if (mFpRootDir == kFpDir && !mkdirIfMissing(kBaseDir, 0770)) {
        return false;
    }
    return mkdirIfMissing(mFpRootDir, 0770) && mkdirIfMissing(userDir(), 0770);
}

void UserStore::fsyncParentDir(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    if (slash == std::string::npos) {
        return;
    }
    const std::string dir = path.substr(0, slash);
    const int dfd = TEMP_FAILURE_RETRY(open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (dfd >= 0) {
        TEMP_FAILURE_RETRY(fsync(dfd));
        close(dfd);
    }
}

bool UserStore::atomicWriteFile(const std::string& path, const void* data, size_t len) {
    const std::string tmp = path + kTmpSuffix;
    const int fd =
            TEMP_FAILURE_RETRY(open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600));
    if (fd < 0) {
        LOG(ERROR) << "open(" << tmp << ") failed: " << strerror(errno);
        return false;
    }

    const auto* ptr = static_cast<const uint8_t*>(data);
    size_t written = 0;
    bool ok = true;
    while (written < len) {
        const ssize_t n = TEMP_FAILURE_RETRY(write(fd, ptr + written, len - written));
        if (n <= 0) {
            LOG(ERROR) << "write(" << tmp << ") failed: " << strerror(errno);
            ok = false;
            break;
        }
        written += static_cast<size_t>(n);
    }

    if (ok && TEMP_FAILURE_RETRY(fsync(fd)) < 0) {
        LOG(ERROR) << "fsync(" << tmp << ") failed: " << strerror(errno);
        ok = false;
    }
    close(fd);

    if (!ok) {
        unlink(tmp.c_str());
        return false;
    }
    if (rename(tmp.c_str(), path.c_str()) < 0) {
        LOG(ERROR) << "rename(" << tmp << " -> " << path << ") failed: " << strerror(errno);
        unlink(tmp.c_str());
        return false;
    }

    fsyncParentDir(path);
    return true;
}

bool UserStore::readFileBytes(const std::string& path, std::vector<uint8_t>* out) {
    out->clear();
    const int fd = TEMP_FAILURE_RETRY(open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if (fd < 0) {
        return false;
    }

    struct stat st {};
    if (fstat(fd, &st) < 0 || st.st_size <= 0 || st.st_size > kMaxFileBytes) {
        close(fd);
        return false;
    }

    out->resize(static_cast<size_t>(st.st_size));
    size_t total = 0;
    while (total < out->size()) {
        const ssize_t n = TEMP_FAILURE_RETRY(read(fd, out->data() + total, out->size() - total));
        if (n <= 0) {
            close(fd);
            out->clear();
            return false;
        }
        total += static_cast<size_t>(n);
    }
    close(fd);
    return true;
}

std::vector<StoredTemplate> UserStore::loadAllTemplates() const {
    std::vector<StoredTemplate> result;
    if (!ensureDirs()) {
        return result;
    }

    DIR* dir = opendir(userDir().c_str());
    if (!dir) {
        return result;
    }

    while (struct dirent* ent = readdir(dir)) {
        if (std::strstr(ent->d_name, kTmpSuffix)) {
            unlinkat(dirfd(dir), ent->d_name, 0);
            continue;
        }
        int32_t fid = 0;
        if (!parseNumberedName(ent->d_name, 'f', ".dat", &fid)) {
            continue;
        }
        std::vector<uint8_t> bytes;
        if (readFileBytes(userDir() + "/" + ent->d_name, &bytes) && !bytes.empty()) {
            result.push_back(StoredTemplate{fid, std::move(bytes)});
        }
    }
    closedir(dir);

    std::sort(result.begin(), result.end(),
              [](const StoredTemplate& a, const StoredTemplate& b) { return a.fid < b.fid; });
    return result;
}

void UserStore::purgeRemovedUsers() const {
    const auto isRemoved = [this](int32_t userId) {
        const std::string path = mUserDataDir + "/" + std::to_string(userId);
        return access(path.c_str(), F_OK) < 0 && errno == ENOENT;
    };
    DIR* root = isRemoved(mUserId) ? nullptr : opendir(mFpRootDir.c_str());
    if (!root) {
        return;
    }
    while (struct dirent* ent = readdir(root)) {
        int32_t userId = 0;
        if (!parseNumberedName(ent->d_name, 'u', "", &userId) || !isRemoved(userId)) {
            continue;
        }
        const std::string path = mFpRootDir + "/" + ent->d_name;
        if (DIR* dir = opendir(path.c_str())) {
            while (struct dirent* file = readdir(dir)) {
                unlinkat(dirfd(dir), file->d_name, 0);
            }
            closedir(dir);
        }
        LOG(INFO) << "Removing templates of deleted user " << userId;
        if (rmdir(path.c_str()) < 0) {
            LOG(ERROR) << "rmdir(" << path << ") failed: " << strerror(errno);
        }
    }
    closedir(root);
}

bool UserStore::saveTemplate(int32_t fid, const std::vector<uint8_t>& data) const {
    if (fid <= 0 || data.empty() || !ensureDirs()) {
        return false;
    }
    return atomicWriteFile(templatePath(fid), data.data(), data.size());
}

bool UserStore::removeTemplate(int32_t fid) const {
    if (fid <= 0) {
        return false;
    }
    const std::string path = templatePath(fid);
    if (unlink(path.c_str()) < 0) {
        if (errno == ENOENT) {
            return true;
        }
        LOG(ERROR) << "unlink(" << path << ") failed: " << strerror(errno);
        return false;
    }
    fsyncParentDir(path);
    return true;
}

int32_t UserStore::allocateNextFid(const std::vector<int32_t>& existingFids) {
    int32_t candidate = 1;
    while (std::find(existingFids.begin(), existingFids.end(), candidate) != existingFids.end()) {
        if (candidate == std::numeric_limits<int32_t>::max()) {
            return 0;
        }
        ++candidate;
    }
    return candidate;
}

bool UserStore::loadMeta(UserMeta* outMeta) const {
    if (!outMeta) {
        return false;
    }
    *outMeta = UserMeta{};

    std::vector<uint8_t> raw;
    if (!readFileBytes(metaPath(), &raw)) {
        return false;
    }

    if (raw.size() == sizeof(PersistedMetaV2)) {
        PersistedMetaV2 disk{};
        std::memcpy(&disk, raw.data(), sizeof(disk));
        const uint32_t expect = fnv1a(&disk, offsetof(PersistedMetaV2, checksum));
        if (disk.magic != kMetaMagic || disk.version != kMetaVersionV2 || disk.checksum != expect) {
            LOG(WARNING) << "Corrupt meta.dat for user " << mUserId << ", resetting";
            return false;
        }
        outMeta->authenticatorId = disk.authenticatorId;
        outMeta->secureUserId = disk.secureUserId;
        outMeta->failedAttempts = std::max(0, disk.failedAttempts);
        outMeta->permanentLockout = (disk.permanentLockout != 0);
        outMeta->lockoutUntilBootMs = std::max<int64_t>(0, disk.lockoutUntilBootMs);
        return true;
    }

    if (raw.size() == sizeof(PersistedMetaV1)) {
        PersistedMetaV1 disk{};
        std::memcpy(&disk, raw.data(), sizeof(disk));
        const uint32_t expect = fnv1a(&disk, offsetof(PersistedMetaV1, checksum));
        if (disk.magic != kMetaMagic || disk.version != kMetaVersionV1 || disk.checksum != expect) {
            LOG(WARNING) << "Corrupt meta.dat for user " << mUserId << ", resetting";
            return false;
        }
        outMeta->authenticatorId = disk.authenticatorId;
        outMeta->secureUserId = 0;
        outMeta->failedAttempts = std::max(0, disk.failedAttempts);
        outMeta->permanentLockout = (disk.permanentLockout != 0);
        outMeta->lockoutUntilBootMs = std::max<int64_t>(0, disk.lockoutUntilBootMs);
        return true;
    }

    return false;
}

bool UserStore::saveMeta(const UserMeta& meta) const {
    if (!ensureDirs()) {
        return false;
    }
    PersistedMetaV2 disk{};
    disk.magic = kMetaMagic;
    disk.version = kMetaVersionV2;
    disk.authenticatorId = meta.authenticatorId;
    disk.secureUserId = meta.secureUserId;
    disk.failedAttempts = std::max(0, meta.failedAttempts);
    disk.permanentLockout = meta.permanentLockout ? 1 : 0;
    disk.lockoutUntilBootMs = meta.lockoutUntilBootMs;
    disk.checksum = fnv1a(&disk, offsetof(PersistedMetaV2, checksum));
    return atomicWriteFile(metaPath(), &disk, sizeof(disk));
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
