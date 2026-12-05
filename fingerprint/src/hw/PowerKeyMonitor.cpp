/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "PowerKeyMonitor"

#include "hw/PowerKeyMonitor.h"

#include "session/LockoutTracker.h"

#include <android-base/logging.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <string>
#include <sys/ioctl.h>
#include <unistd.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

// The finger slides off the key a little after the switch opens.
constexpr int64_t kReleaseGraceMs = 700;
constexpr int kMaxEventNodes = 16;

const char* const kBacklightPaths[] = {
        "/sys/devices/platform/hisi_fb.524289/leds/lcd_backlight0/brightness",
        "/sys/class/leds/lcd_backlight0/brightness",
};

bool testBit(const uint8_t* bits, int bit) {
    return (bits[bit / 8] & (1u << (bit % 8))) != 0;
}

}  // namespace

PowerKeyMonitor::~PowerKeyMonitor() {
    stop();
}

void PowerKeyMonitor::start() {
    if (mThread.joinable()) {
        return;
    }
    if (pipe2(mStopPipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        LOG(ERROR) << "pipe2 failed: " << strerror(errno);
        return;
    }
    mThread = std::thread(&PowerKeyMonitor::loop, this);
}

void PowerKeyMonitor::stop() {
    if (!mThread.joinable()) {
        return;
    }
    const char c = 1;
    TEMP_FAILURE_RETRY(write(mStopPipe[1], &c, 1));
    mThread.join();
    close(mStopPipe[0]);
    close(mStopPipe[1]);
    mStopPipe[0] = mStopPipe[1] = -1;
}

bool PowerKeyMonitor::isScreenOn() {
    for (const char* path : kBacklightPaths) {
        const int fd = TEMP_FAILURE_RETRY(open(path, O_RDONLY | O_CLOEXEC));
        if (fd < 0) {
            continue;
        }
        char buf[16] = {};
        const ssize_t n = TEMP_FAILURE_RETRY(read(fd, buf, sizeof(buf) - 1));
        close(fd);
        if (n > 0) {
            return std::strtol(buf, nullptr, 10) > 0;
        }
    }
    // Unknown screen state: assume on so a power press never unlocks by itself.
    return true;
}

int PowerKeyMonitor::openPowerKeyDevice() {
    for (int i = 0; i < kMaxEventNodes; ++i) {
        const std::string path = "/dev/input/event" + std::to_string(i);
        const int fd = TEMP_FAILURE_RETRY(open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK));
        if (fd < 0) {
            continue;
        }
        char name[64] = {};
        ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name);
        uint8_t keyBits[KEY_MAX / 8 + 1] = {};
        const bool hasPower = ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits) >= 0 &&
                              testBit(keyBits, KEY_POWER);
        // The fingerprint driver's own input node also advertises KEY_POWER.
        if (hasPower && std::strcmp(name, "fingerprint") != 0) {
            LOG(INFO) << "Watching power key on " << path << " (" << name << ")";
            return fd;
        }
        close(fd);
    }
    return -1;
}

void PowerKeyMonitor::loop() {
    const int fd = openPowerKeyDevice();
    if (fd < 0) {
        LOG(WARNING) << "No power key input device, screen-off press filter disabled";
        return;
    }

    pollfd fds[2] = {{fd, POLLIN, 0}, {mStopPipe[0], POLLIN, 0}};
    for (;;) {
        if (TEMP_FAILURE_RETRY(poll(fds, 2, -1)) < 0) {
            LOG(ERROR) << "poll failed: " << strerror(errno);
            break;
        }
        if (fds[1].revents) {
            break;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            LOG(ERROR) << "power key device went away";
            break;
        }
        input_event ev[16];
        const ssize_t n = TEMP_FAILURE_RETRY(read(fd, ev, sizeof(ev)));
        if (n <= 0) {
            continue;
        }
        for (size_t i = 0; i < static_cast<size_t>(n) / sizeof(input_event); ++i) {
            if (ev[i].type != EV_KEY || ev[i].code != KEY_POWER) {
                continue;
            }
            const int64_t now = LockoutTracker::bootTimeMs();
            if (ev[i].value == 1) {
                const bool screenOn = isScreenOn();
                mScreenOnAtDown.store(screenOn, std::memory_order_release);
                mLastDownMs.store(now, std::memory_order_release);
                mKeyHeld.store(true, std::memory_order_release);
                LOG(INFO) << "power down, screen " << (screenOn ? "on" : "off");
            } else if (ev[i].value == 0) {
                mLastUpMs.store(now, std::memory_order_release);
                mKeyHeld.store(false, std::memory_order_release);
            }
        }
    }
    close(fd);
}

bool PowerKeyMonitor::isScreenOffPressActive(int64_t nowMs) const {
    if (!mScreenOnAtDown.load(std::memory_order_acquire)) {
        return false;
    }
    if (mKeyHeld.load(std::memory_order_acquire)) {
        return true;
    }
    const int64_t up = mLastUpMs.load(std::memory_order_acquire);
    return up >= mLastDownMs.load(std::memory_order_acquire) && nowMs - up < kReleaseGraceMs;
}

bool PowerKeyMonitor::hadScreenOffPressWithin(int64_t nowMs, int64_t windowMs) const {
    if (!mScreenOnAtDown.load(std::memory_order_acquire)) {
        return false;
    }
    const int64_t down = mLastDownMs.load(std::memory_order_acquire);
    return down > 0 && nowMs - down < windowMs;
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
