#pragma once

#include "SileadUapi.h"

#include <atomic>
#include <cstdint>
#include <mutex>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

enum class IrqWaitResult {
    Timeout = 0,
    Irq = 1,
    Canceled = 2,
    Error = -1,
};

/**
 * Thin RAII wrapper over /dev/fingerprint and its fast-path kernel ioctls.
 */
class SileadDevice {
  public:
    SileadDevice() = default;
    ~SileadDevice();

    SileadDevice(const SileadDevice&) = delete;
    SileadDevice& operator=(const SileadDevice&) = delete;

    bool openAndInit();
    void closeDevice();
    bool isOpen() const { return mFd >= 0; }

    bool hwReset(uint8_t delayMs = 5);
    bool enableIrq();
    bool disableIrq();
    bool clearIrq();
    bool getIrqStatus(bool* high);
    bool setWakelock(bool hold);

    bool execRegs(const sil_reg_pair* regs, uint32_t count, uint32_t flags = 0);
    bool captureFrame(uint32_t mode, uint32_t gainV0c, uint32_t gainV20, uint32_t flags,
                      uint8_t* outBuf, uint32_t bufLen, uint32_t* outStatus,
                      uint32_t pollUs = 1500, uint32_t timeoutMs = 500);

    IrqWaitResult waitIrq(uint32_t timeoutMs, uint32_t flags = 0);
    void cancelWait();

  private:
    std::atomic<int> mFd{-1};
    std::mutex mStateMutex;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
