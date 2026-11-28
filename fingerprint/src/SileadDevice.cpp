#define LOG_TAG "SileadDevice"

#include "SileadDevice.h"

#include <android-base/logging.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

SileadDevice::~SileadDevice() {
    closeDevice();
}

bool SileadDevice::openAndInit() {
    std::lock_guard<std::mutex> lock(mStateMutex);
    if (mFd.load() >= 0) {
        return true;
    }

    int fd = TEMP_FAILURE_RETRY(open(SIFP_DEV_PATH, O_RDWR | O_CLOEXEC));
    if (fd < 0) {
        LOG(ERROR) << "Failed to open " << SIFP_DEV_PATH << ": " << strerror(errno);
        return false;
    }

    struct fp_dev_conf_t conf {};
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_INIT, &conf)) < 0) {
        LOG(ERROR) << "SIFP_IOC_INIT failed: " << strerror(errno);
        close(fd);
        return false;
    }

    mFd.store(fd);
    LOG(INFO) << "Opened " << SIFP_DEV_PATH << " (spi=" << conf.dev << " speed=" << conf.speed
              << ")";
    return true;
}

void SileadDevice::closeDevice() {
    std::lock_guard<std::mutex> lock(mStateMutex);
    int fd = mFd.exchange(-1);
    if (fd >= 0) {
        TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_DEINIT));
        close(fd);
    }
}

bool SileadDevice::hwReset(uint8_t delayMs) {
    int fd = mFd.load();
    if (fd < 0) {
        return false;
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_RESET, &delayMs)) < 0) {
        LOG(ERROR) << "SIFP_IOC_RESET failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::enableIrq() {
    int fd = mFd.load();
    if (fd < 0) {
        return false;
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_ENABLE_IRQ)) < 0) {
        LOG(ERROR) << "SIFP_IOC_ENABLE_IRQ failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::disableIrq() {
    int fd = mFd.load();
    if (fd < 0) {
        return false;
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_DISABLE_IRQ)) < 0) {
        LOG(ERROR) << "SIFP_IOC_DISABLE_IRQ failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::clearIrq() {
    int fd = mFd.load();
    if (fd < 0) {
        return false;
    }
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_CLR_IRQ)) < 0) {
        LOG(ERROR) << "SIFP_IOC_CLR_IRQ failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::getIrqStatus(bool* high) {
    int fd = mFd.load();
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
    int fd = mFd.load();
    if (fd < 0) {
        return false;
    }
    uint8_t val = hold ? 1 : 0;
    if (TEMP_FAILURE_RETRY(ioctl(fd, SIFP_IOC_WAKELOCK, &val)) < 0) {
        LOG(WARNING) << "SIFP_IOC_WAKELOCK(" << static_cast<int>(val)
                     << ") failed: " << strerror(errno);
        return false;
    }
    return true;
}

bool SileadDevice::execRegs(const sil_reg_pair* regs, uint32_t count, uint32_t flags) {
    int fd = mFd.load();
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

bool SileadDevice::captureFrame(uint32_t mode, uint32_t gainV0c, uint32_t gainV20, uint32_t flags,
                                uint8_t* outBuf, uint32_t bufLen, uint32_t* outStatus,
                                uint32_t pollUs, uint32_t timeoutMs) {
    int fd = mFd.load();
    if (fd < 0 || !outBuf) {
        return false;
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

    int rc = TEMP_FAILURE_RETRY(ioctl(fd, SIL_IOC_CAPTURE_FRAME, &req));
    if (outStatus) {
        *outStatus = req.out_status;
    }
    if (rc < 0) {
        if (errno != ETIMEDOUT) {
            LOG(ERROR) << "SIL_IOC_CAPTURE_FRAME(mode=" << mode << ") failed: " << strerror(errno);
        }
        return false;
    }
    return req.out_status == SIL_CAP_STATUS_OK;
}

IrqWaitResult SileadDevice::waitIrq(uint32_t timeoutMs, uint32_t flags) {
    int fd = mFd.load();
    if (fd < 0) {
        return IrqWaitResult::Error;
    }
    struct sil_wait_irq_arg req {};
    req.timeout_ms = timeoutMs;
    req.flags = flags;
    req.out_event = SIL_WAIT_EVENT_TIMEOUT;

    int rc;
    do {
        rc = ioctl(fd, SIL_IOC_WAIT_IRQ, &req);
    } while (rc < 0 && errno == EINTR);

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
    int fd = mFd.load();
    if (fd >= 0) {
        TEMP_FAILURE_RETRY(ioctl(fd, SIL_IOC_CANCEL_WAIT));
    }
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
