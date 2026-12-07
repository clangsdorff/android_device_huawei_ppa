//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#include "link_stats.h"

#include <string.h>

namespace hisi {

namespace {

// Driver structs are copied out of a 4 byte aligned blob, so they are declared packed with
// explicit padding. Layout checked against the kernel headers by check/layout_check.sh.
#pragma pack(push, 1)
struct DrvRadio {
    int32_t radio;
    uint32_t on_time;
    uint32_t tx_time;
    uint32_t rx_time;
    uint32_t on_time_scan;
    uint32_t on_time_nbd;
    uint32_t on_time_gscan;
    uint32_t on_time_roam_scan;
    uint32_t on_time_pno_scan;
    uint32_t on_time_hs20;
    uint32_t num_channels;
    uint8_t channels[11 * 24];
};

struct DrvIfaceInfo {
    int32_t mode;
    uint8_t mac[6];
    uint8_t pad0[2];
    int32_t state;
    int32_t roaming;
    uint32_t capabilities;
    uint8_t ssid[33];
    uint8_t bssid[6];
    uint8_t ap_country[3];
    uint8_t country[3];
    uint8_t pad1[3];
};

struct DrvAc {
    int32_t ac;
    uint32_t tx_mpdu;
    uint32_t rx_mpdu;
    uint32_t tx_mcast;
    uint32_t rx_mcast;
    uint32_t rx_ampdu;
    uint32_t tx_ampdu;
    uint32_t mpdu_lost;
    uint32_t retries;
    uint32_t retries_short;
    uint32_t retries_long;
    uint32_t contention_min;
    uint32_t contention_max;
    uint32_t contention_avg;
    uint32_t contention_samples;
};

struct DrvIface {
    uint64_t iface_ptr;
    DrvIfaceInfo info;
    uint32_t beacon_rx;
    uint8_t pad0[4];
    uint64_t average_tsf_offset;
    uint32_t leaky_ap_detected;
    uint32_t leaky_avg_frames;
    uint32_t leaky_guard_time;
    uint32_t mgmt_rx;
    uint32_t mgmt_action_rx;
    uint32_t mgmt_action_tx;
    int32_t rssi_mgmt;
    int32_t rssi_data;
    int32_t rssi_ack;
    DrvAc ac[4];
    uint32_t num_peers;
    uint8_t peer[1044];
    uint8_t pad1[4];
};
#pragma pack(pop)

static_assert(sizeof(DrvRadio) == 308);
static_assert(sizeof(DrvIfaceInfo) == 72);
static_assert(sizeof(DrvAc) == 60);
static_assert(sizeof(DrvIface) == 1424);
static_assert(offsetof(DrvIface, info) == 8);
static_assert(offsetof(DrvIface, beacon_rx) == 80);
static_assert(offsetof(DrvIface, average_tsf_offset) == 88);
static_assert(offsetof(DrvIface, mgmt_rx) == 108);
static_assert(offsetof(DrvIface, rssi_mgmt) == 120);
static_assert(offsetof(DrvIface, ac) == 132);
static_assert(offsetof(DrvIface, num_peers) == 372);
static_assert(offsetof(DrvIface, peer) == 376);
static_assert(sizeof(DrvRadio) + sizeof(DrvIface) == kDriverLinkStatsSize);

}  // namespace

bool convertLinkStats(const uint8_t* blob, size_t len, wifi_interface_handle handle,
                      LinkStats* out) {
    if (!blob || !out || len != kDriverLinkStatsSize) return false;

    DrvRadio dr;
    DrvIface di;
    memcpy(&dr, blob, sizeof(dr));
    memcpy(&di, blob + sizeof(dr), sizeof(di));

    out->iface_mem.assign((sizeof(wifi_iface_stat) + 7) / 8, 0);
    out->radio_mem.assign((sizeof(wifi_radio_stat) + 7) / 8, 0);
    out->iface = reinterpret_cast<wifi_iface_stat*>(out->iface_mem.data());
    out->radio = reinterpret_cast<wifi_radio_stat*>(out->radio_mem.data());

    wifi_iface_stat* is = out->iface;
    is->iface = handle;
    is->info.mode = static_cast<wifi_interface_mode>(di.info.mode);
    memcpy(is->info.mac_addr, di.info.mac, sizeof(is->info.mac_addr));
    is->info.state = static_cast<wifi_connection_state>(di.info.state);
    is->info.roaming = static_cast<wifi_roam_state>(di.info.roaming);
    is->info.capabilities = di.info.capabilities;
    memcpy(is->info.ssid, di.info.ssid, sizeof(is->info.ssid));
    is->info.ssid[sizeof(is->info.ssid) - 1] = '\0';
    memcpy(is->info.bssid, di.info.bssid, sizeof(is->info.bssid));
    memcpy(is->info.ap_country_str, di.info.ap_country, sizeof(is->info.ap_country_str));
    memcpy(is->info.country_str, di.info.country, sizeof(is->info.country_str));
    is->beacon_rx = di.beacon_rx;
    is->average_tsf_offset = di.average_tsf_offset;
    is->leaky_ap_detected = di.leaky_ap_detected;
    is->leaky_ap_avg_num_frames_leaked = di.leaky_avg_frames;
    is->leaky_ap_guard_time = di.leaky_guard_time;
    is->mgmt_rx = di.mgmt_rx;
    is->mgmt_action_rx = di.mgmt_action_rx;
    is->mgmt_action_tx = di.mgmt_action_tx;
    is->rssi_mgmt = di.rssi_mgmt;
    is->rssi_data = di.rssi_data;
    is->rssi_ack = di.rssi_ack;

    // The driver only fills slot 0 with the station totals; they are not per access category.
    wifi_wmm_ac_stat& be = is->ac[WIFI_AC_BE];
    be.ac = WIFI_AC_BE;
    be.tx_mpdu = di.ac[0].tx_mpdu;
    be.rx_mpdu = di.ac[0].rx_mpdu;
    be.mpdu_lost = di.ac[0].mpdu_lost;
    be.retries = di.ac[0].retries;
    is->ac[WIFI_AC_VO].ac = WIFI_AC_VO;
    is->ac[WIFI_AC_VI].ac = WIFI_AC_VI;
    is->ac[WIFI_AC_BK].ac = WIFI_AC_BK;

    // Driver peer data is zeroed, so no peer is reported.
    is->num_peers = 0;

    wifi_radio_stat* rs = out->radio;
    rs->radio = dr.radio;
    rs->on_time = dr.on_time;
    rs->tx_time = dr.tx_time;
    rs->rx_time = dr.rx_time;
    rs->num_tx_levels = 0;
    rs->tx_time_per_levels = nullptr;
    rs->on_time_scan = dr.on_time_scan;
    rs->on_time_nbd = dr.on_time_nbd;
    rs->on_time_gscan = dr.on_time_gscan;
    rs->on_time_roam_scan = dr.on_time_roam_scan;
    rs->on_time_pno_scan = dr.on_time_pno_scan;
    rs->on_time_hs20 = dr.on_time_hs20;
    rs->num_channels = 0;
    return true;
}

}  // namespace hisi
