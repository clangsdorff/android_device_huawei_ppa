/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "uapi/SileadUapi.h"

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

enum class FrameIoStatus {
    Ok,
    Timeout,
    SpiError,
    Closed,
};

class SileadDevice {
  public:
    class ScopedWakelock {
      public:
        explicit ScopedWakelock(SileadDevice* device);
        ~ScopedWakelock();

        ScopedWakelock(const ScopedWakelock&) = delete;
        ScopedWakelock& operator=(const ScopedWakelock&) = delete;

        // Also needed while held: a down IRQ puts a 1 s timeout on the same wakeup source.
        void hold();
        void release();

      private:
        SileadDevice* mDevice = nullptr;
        bool mHeld = false;
    };

    SileadDevice() = default;
    ~SileadDevice();

    SileadDevice(const SileadDevice&) = delete;
    SileadDevice& operator=(const SileadDevice&) = delete;

    bool openAndInit();
    void closeDevice();
    bool isOpen() const { return mFd.load(std::memory_order_acquire) >= 0; }

    bool hwReset(uint8_t delayMs = 5);
    // Repeats what a HAL restart does to the hardware: supply, reset line and SPI clock.
    bool powerCycle();
    bool enableIrq();
    bool disableIrq();
    bool clearIrq();
    bool getIrqStatus(bool* high);
    bool setWakelock(bool hold);
    ScopedWakelock acquireWakelock() { return ScopedWakelock(this); }

    bool execRegs(const sil_reg_pair* regs, uint32_t count, uint32_t flags = 0);
    FrameIoStatus captureFrame(uint32_t mode, uint32_t gainV0c, uint32_t gainV20, uint32_t flags,
                               uint8_t* outBuf, uint32_t bufLen, uint32_t pollUs = 1500,
                               uint32_t timeoutMs = 150);

    IrqWaitResult waitIrq(uint32_t timeoutMs, uint32_t flags = 0);
    void cancelWait();

  private:
    bool ioctlNoArg(unsigned long request, const char* name);

    std::atomic<int> mFd{-1};
    std::atomic<bool> mWakelockHeld{false};
    std::mutex mLifecycleMutex;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
