#define LOG_TAG "SileadStorage"

#include "SileadStorage.h"

#include <android-base/logging.h>
#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

constexpr uint32_t kMetaMagic = 0x534c4d31u;  // "SLM1"
constexpr uint32_t kMetaVersion = 1;

struct PersistedMeta {
    uint32_t magic;
    uint32_t version;
    uint64_t authenticatorId;
    int32_t failedAttempts;
    int32_t permanentLockout;
    int64_t lockoutUntilBootMs;
    uint32_t checksum;
};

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

}  // namespace

SileadStorage::SileadStorage(int32_t userId) : mUserId(userId) {}

std::string SileadStorage::userDir() const {
    return std::string(kFpDir) + "/u" + std::to_string(mUserId);
}

std::string SileadStorage::templatePath(int32_t fid) const {
    return userDir() + "/f" + std::to_string(fid) + ".dat";
}

std::string SileadStorage::metaPath() const {
    return userDir() + "/meta.dat";
}

bool SileadStorage::ensureDirs() const {
    return mkdirIfMissing(kBaseDir, 0770) && mkdirIfMissing(kFpDir, 0770) &&
           mkdirIfMissing(userDir(), 0770);
}

bool SileadStorage::atomicWriteFile(const std::string& path, const void* data, size_t len) {
    const std::string tmp = path + ".tmp." + std::to_string(getpid());
    const int fd = TEMP_FAILURE_RETRY(open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC,
                                           0600));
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

    const size_t slash = path.find_last_of('/');
    if (slash != std::string::npos) {
        const std::string dir = path.substr(0, slash);
        const int dfd = TEMP_FAILURE_RETRY(open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
        if (dfd >= 0) {
            TEMP_FAILURE_RETRY(fsync(dfd));
            close(dfd);
        }
    }
    return true;
}

bool SileadStorage::readFileBytes(const std::string& path, std::vector<uint8_t>* out) {
    out->clear();
    const int fd = TEMP_FAILURE_RETRY(open(path.c_str(), O_RDONLY | O_CLOEXEC));
    if (fd < 0) {
        return false;
    }

    struct stat st {};
    if (fstat(fd, &st) < 0 || st.st_size <= 0 || st.st_size > 2 * 1024 * 1024) {
        close(fd);
        return false;
    }

    out->resize(static_cast<size_t>(st.st_size));
    size_t readTotal = 0;
    while (readTotal < out->size()) {
        const ssize_t n =
                TEMP_FAILURE_RETRY(read(fd, out->data() + readTotal, out->size() - readTotal));
        if (n <= 0) {
            close(fd);
            out->clear();
            return false;
        }
        readTotal += static_cast<size_t>(n);
    }
    close(fd);
    return true;
}

std::vector<std::pair<int32_t, std::vector<uint8_t>>> SileadStorage::loadAllTemplates() const {
    std::vector<std::pair<int32_t, std::vector<uint8_t>>> result;
    if (!ensureDirs()) {
        return result;
    }

    DIR* dir = opendir(userDir().c_str());
    if (!dir) {
        return result;
    }

    struct dirent* ent = nullptr;
    while ((ent = readdir(dir)) != nullptr) {
        const char* name = ent->d_name;
        if (name[0] != 'f') {
            continue;
        }
        char* endPtr = nullptr;
        const long fid = std::strtol(name + 1, &endPtr, 10);
        if (fid <= 0 || !endPtr || std::strcmp(endPtr, ".dat") != 0) {
            continue;
        }

        std::vector<uint8_t> bytes;
        if (readFileBytes(userDir() + "/" + name, &bytes) && !bytes.empty()) {
            result.emplace_back(static_cast<int32_t>(fid), std::move(bytes));
        }
    }
    closedir(dir);

    std::sort(result.begin(), result.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });
    return result;
}

bool SileadStorage::saveTemplate(int32_t fid, const std::vector<uint8_t>& data) const {
    if (fid <= 0 || data.empty() || !ensureDirs()) {
        return false;
    }
    return atomicWriteFile(templatePath(fid), data.data(), data.size());
}

bool SileadStorage::removeTemplate(int32_t fid) const {
    if (fid <= 0) {
        return false;
    }
    const std::string p = templatePath(fid);
    if (unlink(p.c_str()) < 0 && errno != ENOENT) {
        LOG(ERROR) << "unlink(" << p << ") failed: " << strerror(errno);
        return false;
    }
    return true;
}

int32_t SileadStorage::allocateNextFid(const std::vector<int32_t>& existingFids) const {
    int32_t candidate = 1;
    while (std::find(existingFids.begin(), existingFids.end(), candidate) != existingFids.end()) {
        ++candidate;
    }
    return candidate;
}

bool SileadStorage::loadMeta(UserMeta* outMeta) const {
    if (!outMeta) {
        return false;
    }
    *outMeta = UserMeta{};

    std::vector<uint8_t> raw;
    if (!readFileBytes(metaPath(), &raw) || raw.size() != sizeof(PersistedMeta)) {
        return false;
    }

    PersistedMeta disk{};
    std::memcpy(&disk, raw.data(), sizeof(disk));
    const uint32_t expect = fnv1a(&disk, offsetof(PersistedMeta, checksum));
    if (disk.magic != kMetaMagic || disk.version != kMetaVersion || disk.checksum != expect) {
        LOG(WARNING) << "Corrupt meta.dat for user " << mUserId << ", resetting";
        return false;
    }

    outMeta->authenticatorId = disk.authenticatorId;
    outMeta->failedAttempts = disk.failedAttempts;
    outMeta->permanentLockout = (disk.permanentLockout != 0);
    // CLOCK_BOOTTIME resets on reboot; keep timed lockout in-memory only.
    outMeta->lockoutUntilBootMs = 0;
    return true;
}

bool SileadStorage::saveMeta(const UserMeta& meta) const {
    if (!ensureDirs()) {
        return false;
    }
    PersistedMeta disk{};
    disk.magic = kMetaMagic;
    disk.version = kMetaVersion;
    disk.authenticatorId = meta.authenticatorId;
    disk.failedAttempts = meta.failedAttempts;
    disk.permanentLockout = meta.permanentLockout ? 1 : 0;
    disk.lockoutUntilBootMs = 0;
    disk.checksum = fnv1a(&disk, offsetof(PersistedMeta, checksum));
    return atomicWriteFile(metaPath(), &disk, sizeof(disk));
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
