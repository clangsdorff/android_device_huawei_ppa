/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

struct UserMeta {
    uint64_t authenticatorId = 0;
    int64_t secureUserId = 0;
    int32_t failedAttempts = 0;
    bool permanentLockout = false;
    int64_t lockoutUntilBootMs = 0;
};

struct StoredTemplate {
    int32_t fid = 0;
    std::vector<uint8_t> data;
};

class UserStore {
  public:
    static constexpr const char* kBaseDir = "/data/vendor/silead";
    static constexpr const char* kFpDir = "/data/vendor/silead/fp";

    explicit UserStore(int32_t userId, std::string fpRootDir = kFpDir);

    bool ensureDirs() const;

    std::vector<StoredTemplate> loadAllTemplates() const;
    bool saveTemplate(int32_t fid, const std::vector<uint8_t>& data) const;
    bool removeTemplate(int32_t fid) const;

    bool loadMeta(UserMeta* outMeta) const;
    bool saveMeta(const UserMeta& meta) const;

    static int32_t allocateNextFid(const std::vector<int32_t>& existingFids);

  private:
    std::string userDir() const;
    std::string templatePath(int32_t fid) const;
    std::string metaPath() const;

    static bool atomicWriteFile(const std::string& path, const void* data, size_t len);
    static bool readFileBytes(const std::string& path, std::vector<uint8_t>* out);
    static void fsyncParentDir(const std::string& path);

    int32_t mUserId;
    std::string mFpRootDir;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
