/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 *
 * AOSP gralloc1 passthrough mapper with a per-import cpu mapping.
 *
 * gralloc.kirin710.so keeps the cpu mapping address in the handle (base at
 * 0x38) next to the pid that mapped it (0x4c) and a refcount (0x50) that lives
 * in each handle copy. A handle cloned inside the process that already mapped
 * it matches the pid, skips mmap and reuses the base of the other copy, so the
 * mapping is unmapped under it when the other copy is released. Marking the
 * copy as not mapped makes the blob mmap the clone on its own.
 */

#define LOG_TAG "android.hardware.graphics.mapper@2.0-impl.ppa"

#include <android/hardware/graphics/mapper/2.1/IMapper.h>
#include <cutils/native_handle.h>
#include <mapper-passthrough/2.1/GrallocLoader.h>
#include <unistd.h>

#include <cstdint>
#include <memory>

namespace {

using android::hardware::graphics::mapper::V2_0::Error;
using android::hardware::graphics::mapper::V2_1::IMapper;
using android::hardware::graphics::mapper::V2_1::passthrough::Gralloc1Hal;
using android::hardware::graphics::mapper::V2_1::passthrough::GrallocLoader;

// private_handle_t of gralloc.kirin710.so, same for arm and aarch64
constexpr uint32_t kMagic = 0x03141592;
constexpr int kTotalInts = 0x53;
constexpr size_t kDataOffset = sizeof(native_handle_t);
constexpr size_t kMagicOffset = 0x14;
constexpr size_t kAllocPidOffset = 0x48;
constexpr size_t kMapPidOffset = 0x4c;

inline int32_t* field(native_handle_t* h, size_t offset) {
    return &h->data[(offset - kDataOffset) / sizeof(int32_t)];
}

void markUnmapped(native_handle_t* h) {
    if (h->version != static_cast<int>(sizeof(native_handle_t)) || h->numFds < 1 ||
        h->numFds > 2 || h->numFds + h->numInts != kTotalInts ||
        static_cast<uint32_t>(*field(h, kMagicOffset)) != kMagic) {
        return;
    }
    if (*field(h, kAllocPidOffset) == getpid()) {
        return;
    }
    *field(h, kMapPidOffset) = -1;
}

class PpaGralloc1Hal : public Gralloc1Hal {
   public:
    Error importBuffer(const native_handle_t* rawHandle,
                       native_handle_t** outBufferHandle) override {
        native_handle_t* copy = native_handle_clone(rawHandle);
        if (!copy) {
            return Error::NO_RESOURCES;
        }
        markUnmapped(copy);
        Error error = Gralloc1Hal::importBuffer(copy, outBufferHandle);
        native_handle_close(copy);
        native_handle_delete(copy);
        return error;
    }
};

}  // namespace

extern "C" IMapper* HIDL_FETCH_IMapper(const char* /*name*/) {
    const hw_module_t* module = GrallocLoader::loadModule();
    if (!module) {
        return nullptr;
    }
    std::unique_ptr<android::hardware::graphics::mapper::V2_1::hal::MapperHal> hal;
    if (GrallocLoader::getModuleMajorApiVersion(module) == 1) {
        auto ppa = std::make_unique<PpaGralloc1Hal>();
        if (ppa->initWithModule(module)) {
            hal = std::move(ppa);
        }
    } else {
        hal = GrallocLoader::createHal(module);
    }
    if (!hal) {
        return nullptr;
    }
    return GrallocLoader::createMapper(std::move(hal));
}
