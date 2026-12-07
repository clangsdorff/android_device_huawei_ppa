//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "hardware_legacy/wifi_hal.h"

namespace hisi {

constexpr size_t kDriverLinkStatsSize = 308 + 1424;

// Backing storage for the converted structs; keep alive while the handler runs.
struct LinkStats {
    std::vector<uint64_t> iface_mem;
    std::vector<uint64_t> radio_mem;
    wifi_iface_stat* iface = nullptr;
    wifi_radio_stat* radio = nullptr;
};

// blob is the raw LSTATS_SUBCMD_GET_INFO reply, size must be exactly kDriverLinkStatsSize.
bool convertLinkStats(const uint8_t* blob, size_t len, wifi_interface_handle handle, LinkStats* out);

}  // namespace hisi
