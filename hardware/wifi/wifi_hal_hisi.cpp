//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#include <android/log.h>
#include <errno.h>
#include <linux/nl80211.h>
#include <net/if.h>
#include <poll.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <mutex>
#include <new>
#include <type_traits>
#include <vector>

#include "hardware_legacy/wifi_hal.h"
#include "hisi_nl.h"
#include "hisi_vendor.h"
#include "link_stats.h"

#define LOG_TAG "wifi_hal_hisi"
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

namespace {

constexpr const char* kIfaceNames[] = {"wlan0", "p2p0"};
constexpr size_t kNumIfaces = sizeof(kIfaceNames) / sizeof(kIfaceNames[0]);
constexpr int kCmdTimeoutMs = 3000;
constexpr int kDriverReadyPolls = 100;
constexpr useconds_t kDriverReadyStepUs = 100000;
constexpr uint16_t kEthPIp = 0x0800;

}  // namespace

struct wifi_info;

struct wifi_interface_info {
    wifi_info* hal;
    char name[IFNAMSIZ];
};

struct wifi_info {
    hisi::GenlSocket cmd;
    hisi::GenlSocket evt;
    int wake_fd = -1;
    uint16_t nl80211_id = 0;
    std::mutex ifaces_mu;
    wifi_interface_info ifaces[kNumIfaces] = {};
    wifi_interface_handle list[kNumIfaces] = {};
    std::mutex cleanup_mu;
    wifi_cleaned_up_handler cleaned_up_cb = nullptr;
    std::atomic<bool> cleanup_requested{false};
};

namespace {

wifi_error mapErrno(int err) {
    switch (-err) {
        case 0:
            return WIFI_SUCCESS;
        case EOPNOTSUPP:
            return WIFI_ERROR_NOT_SUPPORTED;
        case EINVAL:
            return WIFI_ERROR_INVALID_ARGS;
        case ENOMEM:
            return WIFI_ERROR_OUT_OF_MEMORY;
        case EBUSY:
            return WIFI_ERROR_BUSY;
        case ETIMEDOUT:
            return WIFI_ERROR_TIMED_OUT;
        case ENODEV:
        case ENOENT:
        case ENETDOWN:
        case ENODATA:
            return WIFI_ERROR_NOT_AVAILABLE;
        default:
            return WIFI_ERROR_UNKNOWN;
    }
}

bool validIface(wifi_interface_handle iface) {
    return iface && iface->hal && iface->name[0] != '\0';
}

// Sends a vendor command on the interface. reply, when given, receives the VENDOR_DATA payload.
int vendorCall(wifi_interface_handle iface, uint32_t subcmd, const hisi::AttrBuf* data,
               std::vector<uint8_t>* reply) {
    if (!validIface(iface)) return -EINVAL;
    const unsigned idx = if_nametoindex(iface->name);
    if (idx == 0) return -ENODEV;

    hisi::AttrBuf req;
    req.putU32(NL80211_ATTR_IFINDEX, idx);
    req.putU32(NL80211_ATTR_VENDOR_ID, hisi::kVendorOui);
    req.putU32(NL80211_ATTR_VENDOR_SUBCMD, subcmd);
    if (data && data->size()) req.put(NL80211_ATTR_VENDOR_DATA, data->bytes().data(), data->size());

    std::vector<uint8_t> payload;
    const int r = iface->hal->cmd.transact(iface->hal->nl80211_id, NL80211_CMD_VENDOR, req,
                                           reply ? &payload : nullptr);
    if (r < 0) return r;
    if (!reply) return 0;

    const uint8_t* d = nullptr;
    size_t n = 0;
    const int f = hisi::findAttr(payload.data(), payload.size(), NL80211_ATTR_VENDOR_DATA, &d, &n);
    if (f < 0) return -EBADMSG;
    if (f == 0) return -ENODATA;
    reply->assign(d, d + n);
    return 0;
}

bool readU32(const uint8_t* p, size_t n, uint32_t* v) {
    if (n != sizeof(*v)) return false;
    memcpy(v, p, sizeof(*v));
    return true;
}

template <typename T>
struct Stub;

template <typename R, typename... A>
struct Stub<R (*)(A...)> {
    static R call(A...) {
        if constexpr (std::is_void_v<R>) {
            return;
        } else {
            return static_cast<R>(WIFI_ERROR_NOT_SUPPORTED);
        }
    }
};

wifi_error hisi_wait_for_driver_ready() {
    struct stat st;
    for (int i = 0; i < kDriverReadyPolls; i++) {
        if (stat("/sys/class/net/wlan0", &st) == 0) return WIFI_SUCCESS;
        usleep(kDriverReadyStepUs);
    }
    return WIFI_ERROR_TIMED_OUT;
}

wifi_error hisi_initialize(wifi_handle* out) {
    if (!out) return WIFI_ERROR_INVALID_ARGS;
    *out = nullptr;
    wifi_info* info = new (std::nothrow) wifi_info();
    if (!info) return WIFI_ERROR_OUT_OF_MEMORY;

    wifi_error err = WIFI_ERROR_UNKNOWN;
    std::vector<hisi::McastGroup> groups;
    int r = info->cmd.open(kCmdTimeoutMs);
    if (r < 0) {
        LOGE("command socket: %s", strerror(-r));
        goto fail;
    }
    r = info->cmd.resolveFamily("nl80211", &info->nl80211_id, &groups);
    if (r < 0) {
        LOGE("nl80211 family lookup: %s", strerror(-r));
        err = mapErrno(r);
        goto fail;
    }
    info->wake_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (info->wake_fd < 0) {
        LOGE("eventfd: %s", strerror(errno));
        goto fail;
    }
    if (info->evt.open(kCmdTimeoutMs) == 0) {
        bool joined = false;
        for (const auto& g : groups) {
            if (g.name == "vendor" && info->evt.joinGroup(g.id) == 0) joined = true;
        }
        if (!joined) {
            LOGW("vendor multicast group not joined, no event socket");
            info->evt.close();
        }
    }
    for (size_t i = 0; i < kNumIfaces; i++) {
        info->ifaces[i].hal = info;
        strlcpy(info->ifaces[i].name, kIfaceNames[i], sizeof(info->ifaces[i].name));
    }
    *out = info;
    return WIFI_SUCCESS;

fail:
    if (info->wake_fd >= 0) close(info->wake_fd);
    delete info;
    return err;
}

void hisi_cleanup(wifi_handle handle, wifi_cleaned_up_handler cb) {
    if (!handle) return;
    std::lock_guard<std::mutex> lock(handle->cleanup_mu);
    if (handle->cleanup_requested.load(std::memory_order_relaxed)) return;
    handle->cleaned_up_cb = cb;
    handle->cleanup_requested.store(true, std::memory_order_release);
    const uint64_t one = 1;
    if (write(handle->wake_fd, &one, sizeof(one)) < 0 && errno != EAGAIN) {
        LOGE("wake write: %s", strerror(errno));
    }
}

void drainEvents(int fd) {
    char buf[4096];
    while (recv(fd, buf, sizeof(buf), MSG_DONTWAIT) > 0) {
    }
}

void hisi_event_loop(wifi_handle handle) {
    if (!handle) return;
    while (!handle->cleanup_requested.load(std::memory_order_acquire)) {
        pollfd fds[2] = {{handle->wake_fd, POLLIN, 0}, {handle->evt.fd(), POLLIN, 0}};
        const nfds_t n = handle->evt.fd() >= 0 ? 2 : 1;
        const int r = poll(fds, n, -1);
        if (r < 0) {
            if (errno == EINTR) continue;
            LOGE("poll: %s", strerror(errno));
            usleep(10000);
            continue;
        }
        if (fds[0].revents & POLLIN) {
            uint64_t v;
            if (read(handle->wake_fd, &v, sizeof(v)) < 0 && errno != EAGAIN) {
                LOGE("wake read: %s", strerror(errno));
            }
        }
        // No supported function consumes vendor events, so they are only drained.
        if (n == 2 && (fds[1].revents & POLLIN)) drainEvents(handle->evt.fd());
        if (n == 2 && (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL))) handle->evt.close();
    }
    // Wait for hisi_cleanup to finish wake_fd write before invoking cb or freeing handle.
    wifi_cleaned_up_handler cb = nullptr;
    {
        std::lock_guard<std::mutex> lock(handle->cleanup_mu);
        cb = handle->cleaned_up_cb;
    }
    if (cb) cb(handle);
    if (handle->wake_fd >= 0) close(handle->wake_fd);
    delete handle;
}

void hisi_get_error_info(wifi_error, const char** msg) {
    if (msg) *msg = nullptr;
}

wifi_error hisi_get_ifaces(wifi_handle handle, int* num, wifi_interface_handle** ifaces) {
    if (!handle || !num || !ifaces) return WIFI_ERROR_INVALID_ARGS;
    std::lock_guard<std::mutex> lock(handle->ifaces_mu);
    int count = 0;
    for (size_t i = 0; i < kNumIfaces; i++) {
        if (if_nametoindex(handle->ifaces[i].name) != 0) handle->list[count++] = &handle->ifaces[i];
    }
    for (size_t i = count; i < kNumIfaces; i++) handle->list[i] = nullptr;
    *num = count;
    *ifaces = handle->list;
    return count > 0 ? WIFI_SUCCESS : WIFI_ERROR_NOT_AVAILABLE;
}

wifi_error hisi_get_iface_name(wifi_interface_handle iface, char* name, size_t size) {
    if (!validIface(iface) || !name || size == 0) return WIFI_ERROR_INVALID_ARGS;
    if (strlcpy(name, iface->name, size) >= size) return WIFI_ERROR_INVALID_ARGS;
    return WIFI_SUCCESS;
}

wifi_error hisi_get_supported_feature_set(wifi_interface_handle iface, feature_set* set) {
    if (!validIface(iface) || !set) return WIFI_ERROR_INVALID_ARGS;
    std::vector<uint8_t> reply;
    const int r = vendorCall(iface, hisi::kSubcmdGetFeatureSet, nullptr, &reply);
    if (r < 0) return mapErrno(r);
    uint32_t v;
    if (!readU32(reply.data(), reply.size(), &v)) {
        LOGE("feature set reply length %zu", reply.size());
        return WIFI_ERROR_UNKNOWN;
    }
    // mkeep_alive is built into this driver (_PRE_WLAN_FEATURE_VOWIFI_NAT) but not in its reply.
    *set = static_cast<feature_set>(v) | WIFI_FEATURE_MKEEP_ALIVE;
    return WIFI_SUCCESS;
}

wifi_error hisi_get_valid_channels(wifi_interface_handle iface, int band, int max_channels,
                                   wifi_channel* channels, int* num_channels) {
    if (!num_channels) return WIFI_ERROR_INVALID_ARGS;
    *num_channels = 0;
    if (!validIface(iface) || !channels || max_channels <= 0) return WIFI_ERROR_INVALID_ARGS;

    // The driver always strips DFS channels, so A_DFS alone yields nothing.
    uint32_t mask = 0;
    if (band & WIFI_BAND_BG) mask |= hisi::kBandMask24;
    if (band & WIFI_BAND_A) mask |= hisi::kBandMask5;
    if (mask == 0) return WIFI_SUCCESS;

    hisi::AttrBuf data;
    data.putU32(hisi::kAttrGscanBand, mask);
    std::vector<uint8_t> reply;
    const int r = vendorCall(iface, hisi::kSubcmdGetChannelList, &data, &reply);
    // Driver returns -OAL_EFAIL (-EPERM) when the requested band has no channels.
    if (r == -EPERM) return WIFI_ERROR_NOT_AVAILABLE;
    if (r < 0) return mapErrno(r);

    const uint8_t* nd = nullptr;
    size_t nn = 0;
    const uint8_t* ld = nullptr;
    size_t ln = 0;
    uint32_t declared;
    if (hisi::findAttr(reply.data(), reply.size(), hisi::kAttrGscanNumChannels, &nd, &nn) != 1 ||
        hisi::findAttr(reply.data(), reply.size(), hisi::kAttrGscanChannelList, &ld, &ln) != 1 ||
        !readU32(nd, nn, &declared) || ln % sizeof(int32_t) != 0 ||
        declared != ln / sizeof(int32_t)) {
        LOGE("malformed channel list reply");
        return WIFI_ERROR_UNKNOWN;
    }
    int out = 0;
    for (uint32_t i = 0; i < declared && out < max_channels; i++) {
        int32_t f;
        memcpy(&f, ld + i * sizeof(f), sizeof(f));
        if (f <= 0) continue;
        channels[out++] = f;
    }
    *num_channels = out;
    return WIFI_SUCCESS;
}

wifi_error hisi_set_country_code(wifi_interface_handle iface, const char* code) {
    if (!validIface(iface) || !code || code[0] == '\0' || code[1] == '\0' || code[2] != '\0') {
        return WIFI_ERROR_INVALID_ARGS;
    }
    const char buf[3] = {code[0], code[1], '\0'};
    hisi::AttrBuf data;
    data.put(hisi::kAttrAndrCountry, buf, sizeof(buf));
    return mapErrno(vendorCall(iface, hisi::kSubcmdSetCountry, &data, nullptr));
}

wifi_error hisi_set_scanning_mac_oui(wifi_interface_handle iface, unsigned char* oui) {
    if (!validIface(iface) || !oui) return WIFI_ERROR_INVALID_ARGS;
    hisi::AttrBuf data;
    data.put(hisi::kAttrAndrRandomMacOui, oui, 3);
    return mapErrno(vendorCall(iface, hisi::kSubcmdRandomMacOui, &data, nullptr));
}

// Driver exposes only DEBUG_GET_VER with no separate firmware version command.
wifi_error hisi_get_version(wifi_interface_handle iface, char* buffer, int buffer_size) {
    if (!validIface(iface) || !buffer || buffer_size <= 0) return WIFI_ERROR_INVALID_ARGS;
    std::vector<uint8_t> reply;
    const int r = vendorCall(iface, hisi::kSubcmdDebugGetVer, nullptr, &reply);
    if (r < 0) return mapErrno(r);
    const size_t n = strnlen(reinterpret_cast<const char*>(reply.data()), reply.size());
    if (n == 0) return WIFI_ERROR_UNKNOWN;
    const size_t copy = n < static_cast<size_t>(buffer_size) - 1 ? n : static_cast<size_t>(buffer_size) - 1;
    memcpy(buffer, reply.data(), copy);
    buffer[copy] = '\0';
    return WIFI_SUCCESS;
}

wifi_error hisi_get_link_stats(wifi_request_id id, wifi_interface_handle iface,
                               wifi_stats_result_handler handler) {
    if (!validIface(iface) || !handler.on_link_stats_results) return WIFI_ERROR_INVALID_ARGS;
    std::vector<uint8_t> reply;
    const int r = vendorCall(iface, hisi::kSubcmdLstatsGetInfo, nullptr, &reply);
    // wal_cfgvendor_lstats_get_info maps unassociated/non-STA -EINVAL to -OAL_EFAIL (-EPERM).
    if (r == -EPERM || r == -EINVAL) return WIFI_ERROR_NOT_AVAILABLE;
    if (r < 0) return mapErrno(r);

    hisi::LinkStats stats;
    if (!hisi::convertLinkStats(reply.data(), reply.size(), iface, &stats)) {
        LOGE("link stats reply length %zu, expected %zu", reply.size(), hisi::kDriverLinkStatsSize);
        return WIFI_ERROR_UNKNOWN;
    }
    handler.on_link_stats_results(id, stats.iface, 1, stats.radio);
    return WIFI_SUCCESS;
}

// The driver counts continuously and has no per-session state, so there is nothing to start.
wifi_error hisi_set_link_stats(wifi_interface_handle iface, wifi_link_layer_params) {
    return validIface(iface) ? WIFI_SUCCESS : WIFI_ERROR_INVALID_ARGS;
}

// The driver cannot reset or stop counters: report that nothing was cleared or stopped.
wifi_error hisi_clear_link_stats(wifi_interface_handle iface, u32, u32* clear_rsp, u8,
                                 u8* stop_rsp) {
    if (!validIface(iface)) return WIFI_ERROR_INVALID_ARGS;
    if (clear_rsp) *clear_rsp = 0;
    if (stop_rsp) *stop_rsp = 0;
    return WIFI_SUCCESS;
}

wifi_error hisi_start_sending_offloaded_packet(wifi_request_id id, wifi_interface_handle iface,
                                               u16 ether_type, u8* ip_packet, u16 ip_packet_len,
                                               u8* src_mac_addr, u8* dst_mac_addr,
                                               u32 period_msec) {
    if (!validIface(iface) || !ip_packet || !src_mac_addr || !dst_mac_addr || id < 0 || id > 255 ||
        ip_packet_len == 0 || ip_packet_len > hisi::kMkeepMaxPktLen || period_msec == 0) {
        return WIFI_ERROR_INVALID_ARGS;
    }
    if (ether_type != kEthPIp) return WIFI_ERROR_NOT_SUPPORTED;

    // The driver needs the length before the packet and rejects unknown attributes.
    hisi::AttrBuf data;
    data.putU8(hisi::kAttrMkeepId, static_cast<uint8_t>(id));
    data.putU16(hisi::kAttrMkeepIpPktLen, ip_packet_len);
    data.put(hisi::kAttrMkeepIpPkt, ip_packet, ip_packet_len);
    data.put(hisi::kAttrMkeepSrcMac, src_mac_addr, 6);
    data.put(hisi::kAttrMkeepDstMac, dst_mac_addr, 6);
    data.putU32(hisi::kAttrMkeepPeriodMsec, period_msec);
    return mapErrno(vendorCall(iface, hisi::kSubcmdStartMkeepAlive, &data, nullptr));
}

wifi_error hisi_stop_sending_offloaded_packet(wifi_request_id id, wifi_interface_handle iface) {
    if (!validIface(iface) || id < 0 || id > 255) return WIFI_ERROR_INVALID_ARGS;
    hisi::AttrBuf data;
    data.putU8(hisi::kAttrMkeepId, static_cast<uint8_t>(id));
    return mapErrno(vendorCall(iface, hisi::kSubcmdStopMkeepAlive, &data, nullptr));
}

wifi_error hisi_get_packet_filter_capabilities(wifi_interface_handle iface, u32* version,
                                               u32* max_len) {
    if (!validIface(iface) || !version || !max_len) return WIFI_ERROR_INVALID_ARGS;
    std::vector<uint8_t> reply;
    const int r = vendorCall(iface, hisi::kSubcmdApfGetCapabilities, nullptr, &reply);
    if (r < 0) return mapErrno(r);
    const uint8_t* vd = nullptr;
    size_t vn = 0;
    const uint8_t* md = nullptr;
    size_t mn = 0;
    uint32_t v;
    uint32_t m;
    if (hisi::findAttr(reply.data(), reply.size(), hisi::kAttrApfVersion, &vd, &vn) != 1 ||
        hisi::findAttr(reply.data(), reply.size(), hisi::kAttrApfMaxLen, &md, &mn) != 1 ||
        !readU32(vd, vn, &v) || !readU32(md, mn, &m)) {
        LOGE("malformed apf capabilities reply");
        return WIFI_ERROR_UNKNOWN;
    }
    *version = v;
    *max_len = m;
    return WIFI_SUCCESS;
}

wifi_error hisi_set_packet_filter(wifi_interface_handle iface, const u8* program, u32 len) {
    if (!validIface(iface) || !program || len == 0 || len > hisi::kApfMaxProgramLen) {
        return WIFI_ERROR_INVALID_ARGS;
    }
    // The driver reads the length first and ignores a program that precedes it.
    hisi::AttrBuf data;
    data.putU32(hisi::kAttrApfProgramLen, len);
    data.put(hisi::kAttrApfProgram, program, len);
    return mapErrno(vendorCall(iface, hisi::kSubcmdApfSetFilter, &data, nullptr));
}

constexpr size_t kMemberCount = 0
#define X(name) +1
#include "wifi_hal_members.inc"
#undef X
        ;

static_assert(sizeof(wifi_hal_fn) == kMemberCount * sizeof(void*),
              "wifi_hal_fn changed, regenerate wifi_hal_members.inc");

}  // namespace

extern "C" __attribute__((visibility("default"))) wifi_error init_wifi_vendor_hal_func_table(
        wifi_hal_fn* fn) {
    if (!fn) return WIFI_ERROR_INVALID_ARGS;
    memset(fn, 0, sizeof(*fn));
#define X(name) fn->name = Stub<decltype(fn->name)>::call;
#include "wifi_hal_members.inc"
#undef X

    fn->wifi_initialize = hisi_initialize;
    fn->wifi_wait_for_driver_ready = hisi_wait_for_driver_ready;
    fn->wifi_cleanup = hisi_cleanup;
    fn->wifi_event_loop = hisi_event_loop;
    fn->wifi_get_error_info = hisi_get_error_info;
    fn->wifi_get_ifaces = hisi_get_ifaces;
    fn->wifi_get_iface_name = hisi_get_iface_name;
    fn->wifi_get_supported_feature_set = hisi_get_supported_feature_set;
    fn->wifi_get_valid_channels = hisi_get_valid_channels;
    fn->wifi_set_country_code = hisi_set_country_code;
    fn->wifi_set_scanning_mac_oui = hisi_set_scanning_mac_oui;
    fn->wifi_get_firmware_version = hisi_get_version;
    fn->wifi_get_driver_version = hisi_get_version;
    fn->wifi_get_link_stats = hisi_get_link_stats;
    fn->wifi_set_link_stats = hisi_set_link_stats;
    fn->wifi_clear_link_stats = hisi_clear_link_stats;
    fn->wifi_start_sending_offloaded_packet = hisi_start_sending_offloaded_packet;
    fn->wifi_stop_sending_offloaded_packet = hisi_stop_sending_offloaded_packet;
    fn->wifi_get_packet_filter_capabilities = hisi_get_packet_filter_capabilities;
    fn->wifi_set_packet_filter = hisi_set_packet_filter;
    return WIFI_SUCCESS;
}
