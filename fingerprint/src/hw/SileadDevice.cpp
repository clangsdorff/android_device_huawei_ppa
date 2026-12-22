/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SileadDevice"

#include "hw/SileadDevice.h"

#include <android-base/logging.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

SileadDevice::ScopedWakelock::ScopedWakelock(SileadDevice* device) : mDevice(device) {
    hold();
}

SileadDevice::ScopedWakelock::~ScopedWakelock() {
    release();
}

void SileadDevice::ScopedWakelock::hold() {
    mHeld = mDevice && mDevice->setWakelock(true);
}

void SileadDevice::ScopedWakelock::release() {
    if (mHeld) {
        mDevice->setWakelock(false);
        mHeld = false;
    }
}

SileadDevice::~SileadDevice() {
    closeDevice();
}

bool SileadDevice::openAndInit() {
    std::lock_guard<std::mutex> lock(mLifecycleMutex);
    if (mFd.load(std::memory_order_acquire) >= 0) {
        return true;
    }

    const int fd = TEMP_FAILURE_RETRY(open(SIFP_DEV_PATH, O_RDWR | O_CLOEXEC));
    if (fd < 0) {
        LOG(ERROR) << "open(" << SIFP_DEV_PATH << ") failed: " << strerror(errno);
        return false;
    }

    struct fp_dev_conf_t conf {};
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_INIT, &conf)) < 0) {
        LOG(ERROR) << "SIFP_IOC_INIT failed: " << strerror(errno);
        close(fd);
        return false;
    }

    mFd.store(fd, std::memory_order_release);
    LOG(INFO) << "Opened " << SIFP_DEV_PATH << " (spi=" << conf.dev << " speed=" << conf.speed
              << ")";
    return true;
}

void SileadDevice::closeDevice() {
    std::lock_guard<std::mutex> lock(mLifecycleMutex);
    const int fd = mFd.exchange(-1, std::memory_order_acq_rel);
    if (fd >= 0) {
        TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_DISABLE_IRQ));
        TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_DEINIT));
        close(fd);
    }
}

bool SileadDevice::ioctlNoArg(unsigned long request, const char* name) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return false;
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, request)) < 0) {
        LOG(ERROR) << name << " failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::hwReset(uint8_t delayMs) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return false;
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_RESET, &delayMs)) < 0) {
        LOG(ERROR) << "SIFP_IOC_RESET failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::powerCycle() {
    std::lock_guard<std::mutex> lock(mLifecycleMutex);
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return false;
    }
    TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_DEINIT));
    struct fp_dev_conf_t conf {};
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_INIT, &conf)) < 0) {
        LOG(ERROR) << "SIFP_IOC_INIT failed: " << strerror(errno);
        return false;
    }
    // DEINIT relaxes the wakeup source.
    if (mWakelockHeld.load(std::memory_order_acquire)) {
        setWakelock(true);
    }
    return true;
}

bool SileadDevice::enableIrq() {
    return ioctlNoArg(SIFP_IOC_ENABLE_IRQ, "SIFP_IOC_ENABLE_IRQ");
}

bool SileadDevice::disableIrq() {
    return ioctlNoArg(SIFP_IOC_DISABLE_IRQ, "SIFP_IOC_DISABLE_IRQ");
}

bool SileadDevice::clearIrq() {
    return ioctlNoArg(SIFP_IOC_CLR_IRQ, "SIFP_IOC_CLR_IRQ");
}

bool SileadDevice::getIrqStatus(bool* high) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0 || !high) {
        return false;
    }
    uint8_t level = 0;
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_IRQ_STATUS, &level)) < 0) {
        LOG(ERROR) << "SIFP_IOC_IRQ_STATUS failed: " << strerror(errno);
        return false;
    }
    *high = (level != 0);
    return true;
}

bool SileadDevice::setWakelock(bool hold) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return false;
    }
    uint8_t val = hold ? 1 : 0;
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_WAKELOCK, &val)) < 0) {
        LOG(WARNING) << "SIFP_IOC_WAKELOCK(" << static_cast<int>(val)
                     << ") failed: " << strerror(errno);
        return false;
    }
    mWakelockHeld.store(hold, std::memory_order_release);
    return true;
}

bool SileadDevice::execRegs(const sil_reg_pair* regs, uint32_t count, uint32_t flags) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0 || (!regs && count > 0) || count > SIL_EXEC_MAX_REGS) {
        return false;
    }
    struct sil_exec_regs req {};
    req.count = count;
    req.flags = flags;
    if (count > 0) {
        std::memcpy(req.regs, regs, count * sizeof(sil_reg_pair));
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIL_IOC_EXEC_REGS, &req)) < 0) {
        LOG(ERROR) << "SIL_IOC_EXEC_REGS(count=" << count << ") failed: " << strerror(errno);
        return false;
    }
    return true;
}

FrameIoStatus SileadDevice::captureFrame(uint32_t mode, uint32_t gainV0c, uint32_t gainV20,
                                         uint32_t flags, uint8_t* outBuf, uint32_t bufLen,
                                         uint32_t pollUs, uint32_t timeoutMs) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return FrameIoStatus::Closed;
    }
    if (!outBuf || bufLen == 0) {
        return FrameIoStatus::SpiError;
    }

    struct sil_capture_frame req {};
    req.mode = mode;
    req.gain_v0c = gainV0c;
    req.gain_v20 = gainV20;
    req.poll_us = pollUs;
    req.timeout_ms = timeoutMs;
    req.flags = flags;
    req.buf_ptr = static_cast<__u64>(reinterpret_cast<uintptr_t>(outBuf));
    req.buf_len = bufLen;
    req.out_status = SIL_CAP_STATUS_SPI_ERR;

    const int rc = TEMP_FAILURE_RETRY(ioctl(fd, SIL_IOC_CAPTURE_FRAME, &req));
    if (rc < 0) {
        if (errno == ETIMEDOUT || req.out_status == SIL_CAP_STATUS_TIMEOUT) {
            return FrameIoStatus::Timeout;
        }
        LOG(ERROR) << "SIL_IOC_CAPTURE_FRAME(mode=" << mode << ") failed: " << strerror(errno);
        return FrameIoStatus::SpiError;
    }
    if (req.out_status == SIL_CAP_STATUS_OK) {
        return FrameIoStatus::Ok;
    }
    if (req.out_status == SIL_CAP_STATUS_TIMEOUT) {
        return FrameIoStatus::Timeout;
    }
    return FrameIoStatus::SpiError;
}

IrqWaitResult SileadDevice::waitIrq(uint32_t timeoutMs, uint32_t flags) {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd < 0) {
        return IrqWaitResult::Error;
    }

    struct sil_wait_irq_arg req {};
    req.timeout_ms = timeoutMs;
    req.flags = flags;
    req.out_event = SIL_WAIT_EVENT_TIMEOUT;

    const int rc = TEMP_FAILURE_RETRY(ioctl(fd, SIL_IOC_WAIT_IRQ, &req));
    if (rc < 0) {
        LOG(ERROR) << "SIL_IOC_WAIT_IRQ failed: " << strerror(errno);
        return IrqWaitResult::Error;
    }

    switch (req.out_event) {
        case SIL_WAIT_EVENT_IRQ:
            return IrqWaitResult::Irq;
        case SIL_WAIT_EVENT_CANCEL:
            return IrqWaitResult::Canceled;
        case SIL_WAIT_EVENT_TIMEOUT:
        default:
            return IrqWaitResult::Timeout;
    }
}

void SileadDevice::cancelWait() {
    const int fd = mFd.load(std::memory_order_acquire);
    if (fd >= 0) {
        TEMP_FAILURE_RETRY(ioctl(fd, SIL_IOC_CANCEL_WAIT));
    }
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
