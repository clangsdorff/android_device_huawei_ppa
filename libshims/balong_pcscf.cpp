/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 *
 * libbalong-ril never fills RIL_Data_Call_Response_v11::pcscf because Balong keeps
 * the P-CSCF for its own IMS stack. The patched setup and data call list paths call
 * the function stored in kHookSlot for every response entry; report the P-CSCF list
 * of IMS contexts so an AP-side IMS stack can register.
 */

#include <android/log.h>
#include <arpa/inet.h>
#include <dlfcn.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define LOG_TAG "balong_pcscf"
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

struct ATLine {
    ATLine* next;
    char* line;
};

struct ATResponse {
    int success;
    char* final_response;
    ATLine* intermediates;
};

struct DataCall {
    int status;
    int retry;
    int cid;
    int active;
    char* type;
    char* ifname;
    char* addresses;
    char* dnses;
    char* gateways;
    char* pcscf;
    int mtu;
};

constexpr const char* kLibName = "/libbalong-ril.so";
constexpr uintptr_t kHookSlot = 0x12ab08;
constexpr uint8_t kBuildId[] = {0xb9, 0xcd, 0xb1, 0xdd, 0xb3, 0x1d, 0x57, 0x03,
                                0x75, 0x9e, 0x84, 0x24, 0xb5, 0xa6, 0xc2, 0xa4};
constexpr size_t kFieldCount = 10;
constexpr size_t kApnField = 2;
constexpr size_t kAddrField = 3;
constexpr size_t kPcscfFirst = 7;
// rild allocates data cids from 1 and the modem reserves 21-31.
constexpr int kProbeCid = 20;

using SendAtFn = int (*)(const char*, ATResponse**);
using SendSingleLineFn = int (*)(const char*, const char*, ATResponse**);
using FreeAtResponseFn = void (*)(ATResponse*);

SendAtFn send_at;
SendSingleLineFn send_single_line;
FreeAtResponseFn free_at_response;

struct ContextInfo {
    char apn[64];
    char addr[160];
    char pcscf[2 * INET6_ADDRSTRLEN + 2];
};

ContextInfo cache;

size_t SplitFields(char* line, char* fields[], size_t max) {
    size_t n = 0;
    char* p = line;
    while (n < max) {
        while (*p == ' ') p++;
        bool quoted = *p == '"';
        if (quoted) p++;
        fields[n++] = p;
        char* end = quoted ? strchr(p, '"') : strchr(p, ',');
        if (end == nullptr) break;
        *end = '\0';
        p = end + 1;
        if (quoted) {
            p = strchr(p, ',');
            if (p == nullptr) break;
            p++;
        }
    }
    return n;
}

// 3GPP 27.007 reports IPv6 as 16 dot-separated decimal octets.
bool FormatAddress(const char* in, char* out, size_t out_len) {
    if (*in == '\0') return false;
    if (strchr(in, ':') != nullptr) {
        snprintf(out, out_len, "%s", in);
        return true;
    }
    uint8_t bytes[16];
    size_t count = 0;
    const char* p = in;
    while (count < sizeof(bytes)) {
        char* end;
        long v = strtol(p, &end, 10);
        if (end == p || v < 0 || v > 255) return false;
        bytes[count++] = static_cast<uint8_t>(v);
        if (*end == '\0') break;
        if (*end != '.') return false;
        p = end + 1;
    }
    if (count == 4) return inet_ntop(AF_INET, bytes, out, out_len) != nullptr;
    if (count == 16) return inet_ntop(AF_INET6, bytes, out, out_len) != nullptr;
    return false;
}

bool ResolveAtApi() {
    if (send_at != nullptr && send_single_line != nullptr && free_at_response != nullptr) {
        return true;
    }
    void* handle = dlopen("libbalong-ril.so", RTLD_NOW | RTLD_NOLOAD);
    if (handle == nullptr) return false;
    send_at = reinterpret_cast<SendAtFn>(dlsym(handle, "SendAtCommand"));
    send_single_line =
            reinterpret_cast<SendSingleLineFn>(dlsym(handle, "SendSingleLineAtCommand"));
    free_at_response = reinterpret_cast<FreeAtResponseFn>(dlsym(handle, "FreeAtResponse"));
    return send_at != nullptr && send_single_line != nullptr && free_at_response != nullptr;
}

bool RunAt(const char* cmd) {
    ATResponse* response = nullptr;
    bool ok = send_at(cmd, &response) >= 0 && response != nullptr && response->success != 0;
    if (response != nullptr) free_at_response(response);
    return ok;
}

bool QueryContext(int cid, ContextInfo* info) {
    char cmd[32];
    snprintf(cmd, sizeof(cmd), "AT+CGCONTRDP=%d", cid);
    ATResponse* response = nullptr;
    if (send_single_line(cmd, "+CGCONTRDP:", &response) < 0 || response == nullptr ||
        response->success == 0 || response->intermediates == nullptr ||
        response->intermediates->line == nullptr) {
        if (response != nullptr) free_at_response(response);
        return false;
    }
    char* line = strdup(response->intermediates->line);
    free_at_response(response);
    if (line == nullptr) return false;

    char* body = strchr(line, ':');
    char* fields[kFieldCount] = {};
    size_t n = body != nullptr ? SplitFields(body + 1, fields, kFieldCount) : 0;
    bool ok = n > kAddrField;
    if (ok) {
        memset(info, 0, sizeof(*info));
        snprintf(info->apn, sizeof(info->apn), "%s", fields[kApnField]);
        snprintf(info->addr, sizeof(info->addr), "%s", fields[kAddrField]);
        for (size_t i = kPcscfFirst; i < n && i < kPcscfFirst + 2; i++) {
            char addr[INET6_ADDRSTRLEN];
            if (!FormatAddress(fields[i], addr, sizeof(addr))) continue;
            if (info->pcscf[0] != '\0') strlcat(info->pcscf, " ", sizeof(info->pcscf));
            strlcat(info->pcscf, addr, sizeof(info->pcscf));
        }
    }
    free(line);
    return ok;
}

// ^NDISDUP builds its own PCO without the P-CSCF request, but +CGACT honours the
// CGDCONT P-CSCF discovery flag, so bring up a short-lived context on the same APN.
bool ProbePcscf(const char* network_apn, char* out, size_t out_len) {
    char apn[64];
    snprintf(apn, sizeof(apn), "%s", network_apn);
    char* oi = strcasestr(apn, ".MNC");
    if (oi != nullptr) *oi = '\0';

    char cmd[128];
    snprintf(cmd, sizeof(cmd), "AT+CGDCONT=%d,\"IPV4V6\",\"%s\",\"\",0,0,0,0,1,1", kProbeCid,
             apn);
    if (!RunAt(cmd)) return false;
    snprintf(cmd, sizeof(cmd), "AT+CGACT=1,%d", kProbeCid);
    bool active = RunAt(cmd);
    ContextInfo probe = {};
    bool ok = active && QueryContext(kProbeCid, &probe) && probe.pcscf[0] != '\0';
    if (active) {
        snprintf(cmd, sizeof(cmd), "AT+CGACT=0,%d", kProbeCid);
        RunAt(cmd);
    }
    snprintf(cmd, sizeof(cmd), "AT+CGDCONT=%d", kProbeCid);
    RunAt(cmd);
    if (ok) snprintf(out, out_len, "%s", probe.pcscf);
    return ok;
}

void FillPcscf(DataCall* call) {
    if (call == nullptr || call->pcscf != nullptr || call->active == 0 || call->cid <= 0 ||
        call->cid == kProbeCid) {
        return;
    }
    if (!ResolveAtApi()) return;

    ContextInfo info;
    if (!QueryContext(call->cid, &info) || strncasecmp(info.apn, "IMS", 3) != 0) return;

    if (info.pcscf[0] == '\0') {
        if (strcmp(cache.apn, info.apn) == 0 && strcmp(cache.addr, info.addr) == 0) {
            snprintf(info.pcscf, sizeof(info.pcscf), "%s", cache.pcscf);
        } else if (!ProbePcscf(info.apn, info.pcscf, sizeof(info.pcscf))) {
            ALOGE("cid %d: no P-CSCF from network", call->cid);
        }
    }
    cache = info;
    if (info.pcscf[0] == '\0') return;
    call->pcscf = strdup(info.pcscf);
    ALOGI("cid %d pcscf %s", call->cid, info.pcscf);
}

bool HasBuildId(const struct dl_phdr_info* info) {
    for (int i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr)& ph = info->dlpi_phdr[i];
        if (ph.p_type != PT_NOTE) continue;
        uintptr_t p = info->dlpi_addr + ph.p_vaddr;
        uintptr_t end = p + ph.p_memsz;
        while (p + sizeof(ElfW(Nhdr)) <= end) {
            const auto* note = reinterpret_cast<const ElfW(Nhdr)*>(p);
            uintptr_t desc = p + sizeof(*note) + ((note->n_namesz + 3) & ~3u);
            if (note->n_type == NT_GNU_BUILD_ID && note->n_descsz == sizeof(kBuildId) &&
                memcmp(reinterpret_cast<const void*>(desc), kBuildId, sizeof(kBuildId)) == 0) {
                return true;
            }
            p = desc + ((note->n_descsz + 3) & ~3u);
        }
    }
    return false;
}

int FindBalong(struct dl_phdr_info* info, size_t, void* data) {
    const char* name = info->dlpi_name;
    size_t len = name != nullptr ? strlen(name) : 0;
    size_t want = strlen(kLibName);
    if (len < want || strcmp(name + len - want, kLibName) != 0) return 0;
    *static_cast<uintptr_t*>(data) = HasBuildId(info) ? info->dlpi_addr : 1;
    return 1;
}

__attribute__((constructor)) void InstallHook() {
    uintptr_t base = 0;
    dl_iterate_phdr(FindBalong, &base);
    if (base == 0) {
        ALOGE("libbalong-ril.so not mapped");
        return;
    }
    if (base == 1) {
        ALOGE("unexpected libbalong-ril.so build");
        return;
    }
    *reinterpret_cast<void (**)(DataCall*)>(base + kHookSlot) = FillPcscf;
    ALOGI("hook installed");
}

}  // namespace
