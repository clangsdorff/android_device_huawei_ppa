#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

struct UserMeta {
    uint64_t authenticatorId = 0;
    int32_t failedAttempts = 0;
    int64_t lockoutUntilBootMs = 0;
    bool permanentLockout = false;
};

/**
 * Atomic per-user filesystem storage under /data/vendor/silead/fp/u<userId>/.
 * Uses write(.tmp) + fsync + rename for crash-safe persistence.
 */
class SileadStorage {
  public:
    static constexpr const char* kBaseDir = "/data/vendor/silead";
    static constexpr const char* kFpDir = "/data/vendor/silead/fp";

    explicit SileadStorage(int32_t userId);

    bool ensureDirs() const;

    std::vector<std::pair<int32_t, std::vector<uint8_t>>> loadAllTemplates() const;
    bool saveTemplate(int32_t fid, const std::vector<uint8_t>& data) const;
    bool removeTemplate(int32_t fid) const;
    int32_t allocateNextFid(const std::vector<int32_t>& existingFids) const;

    bool loadMeta(UserMeta* outMeta) const;
    bool saveMeta(const UserMeta& meta) const;

  private:
    std::string userDir() const;
    std::string templatePath(int32_t fid) const;
    std::string metaPath() const;

    static bool atomicWriteFile(const std::string& path, const void* data, size_t len);
    static bool readFileBytes(const std::string& path, std::vector<uint8_t>* out);

    int32_t mUserId;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
