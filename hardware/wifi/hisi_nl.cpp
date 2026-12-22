//
// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0
//

#include "hisi_nl.h"

#include <errno.h>
#include <linux/genetlink.h>
#include <linux/netlink.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

namespace hisi {

namespace {

constexpr size_t kMaxMsg = 8192;
constexpr size_t kRxSize = 32768;
constexpr size_t kNlHdr = NLMSG_HDRLEN;
constexpr size_t kGenlHdr = GENL_HDRLEN;

bool readU16(const uint8_t* p, size_t n, uint16_t* v) {
    if (n != sizeof(*v)) return false;
    memcpy(v, p, sizeof(*v));
    return true;
}

bool readU32(const uint8_t* p, size_t n, uint32_t* v) {
    if (n != sizeof(*v)) return false;
    memcpy(v, p, sizeof(*v));
    return true;
}

}  // namespace

void AttrBuf::put(uint16_t type, const void* data, size_t len) {
    const size_t nla_len = 4 + len;
    const size_t at = buf_.size();
    buf_.resize(at + ((nla_len + 3) & ~static_cast<size_t>(3)), 0);
    const uint16_t l = static_cast<uint16_t>(nla_len);
    memcpy(&buf_[at], &l, 2);
    memcpy(&buf_[at + 2], &type, 2);
    if (len) memcpy(&buf_[at + 4], data, len);
}

int findAttr(const uint8_t* p, size_t len, uint16_t type, const uint8_t** data, size_t* data_len) {
    int found = 0;
    const bool ok = forEachAttr(p, len, [&](uint16_t t, const uint8_t* d, size_t n) {
        if (t == type && !found) {
            *data = d;
            *data_len = n;
            found = 1;
        }
    });
    return ok ? found : -1;
}

int GenlSocket::open(int recv_timeout_ms) {
    std::lock_guard<std::mutex> lock(mu_);
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_GENERIC);
    if (fd < 0) return -errno;
    sockaddr_nl local = {};
    local.nl_family = AF_NETLINK;
    if (bind(fd, reinterpret_cast<sockaddr*>(&local), sizeof(local)) < 0) {
        const int e = errno;
        ::close(fd);
        return -e;
    }
    timeval tv = {recv_timeout_ms / 1000, (recv_timeout_ms % 1000) * 1000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    fd_ = fd;
    rx_.assign(kRxSize, 0);
    return 0;
}

void GenlSocket::close() {
    std::lock_guard<std::mutex> lock(mu_);
    if (fd_ >= 0) ::close(fd_);
    fd_ = -1;
}

int GenlSocket::joinGroup(uint32_t group) {
    if (fd_ < 0) return -EBADF;
    if (setsockopt(fd_, 270 /* SOL_NETLINK */, NETLINK_ADD_MEMBERSHIP, &group, sizeof(group)) < 0) {
        return -errno;
    }
    return 0;
}

int GenlSocket::transact(uint16_t type, uint8_t cmd, const AttrBuf& attrs,
                         std::vector<uint8_t>* payload) {
    std::lock_guard<std::mutex> lock(mu_);
    if (fd_ < 0) return -EBADF;
    if (payload) payload->clear();

    const size_t total = kNlHdr + kGenlHdr + attrs.size();
    if (total > kMaxMsg) return -EMSGSIZE;

    const uint32_t seq = ++seq_;
    std::vector<uint8_t> msg(total, 0);
    nlmsghdr nh = {};
    nh.nlmsg_len = static_cast<uint32_t>(total);
    nh.nlmsg_type = type;
    nh.nlmsg_flags = NLM_F_REQUEST | NLM_F_ACK;
    nh.nlmsg_seq = seq;
    genlmsghdr gh = {};
    gh.cmd = cmd;
    gh.version = 1;
    memcpy(msg.data(), &nh, sizeof(nh));
    memcpy(msg.data() + kNlHdr, &gh, sizeof(gh));
    if (attrs.size()) memcpy(msg.data() + kNlHdr + kGenlHdr, attrs.bytes().data(), attrs.size());

    sockaddr_nl kernel = {};
    kernel.nl_family = AF_NETLINK;
    for (;;) {
        const ssize_t s = sendto(fd_, msg.data(), total, 0, reinterpret_cast<sockaddr*>(&kernel),
                                 sizeof(kernel));
        if (s == static_cast<ssize_t>(total)) break;
        if (s < 0 && errno == EINTR) continue;
        return s < 0 ? -errno : -EIO;
    }

    for (;;) {
        iovec iov = {rx_.data(), rx_.size()};
        sockaddr_nl from = {};
        msghdr mh = {};
        mh.msg_name = &from;
        mh.msg_namelen = sizeof(from);
        mh.msg_iov = &iov;
        mh.msg_iovlen = 1;
        const ssize_t n = recvmsg(fd_, &mh, 0);
        if (n < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) return -ETIMEDOUT;
            return -errno;
        }
        if (mh.msg_flags & MSG_TRUNC) return -EMSGSIZE;
        if (mh.msg_namelen != sizeof(from) || from.nl_pid != 0) continue;

        // NLMSG_NEXT subtracts the aligned length, an unaligned tail would wrap left.
        size_t left = NLMSG_ALIGN(static_cast<size_t>(n));
        const nlmsghdr* h = reinterpret_cast<const nlmsghdr*>(rx_.data());
        for (; NLMSG_OK(h, left); h = NLMSG_NEXT(h, left)) {
            if (h->nlmsg_seq != seq) continue;
            const uint8_t* base = reinterpret_cast<const uint8_t*>(h);
            if (h->nlmsg_type == NLMSG_ERROR) {
                if (h->nlmsg_len < kNlHdr + sizeof(nlmsgerr)) return -EBADMSG;
                nlmsgerr e;
                memcpy(&e, base + kNlHdr, sizeof(e));
                return e.error > 0 ? -e.error : e.error;
            }
            if (h->nlmsg_type == NLMSG_DONE) return 0;
            if (h->nlmsg_type != type) continue;
            if (h->nlmsg_len < kNlHdr + kGenlHdr) return -EBADMSG;
            if (payload && payload->empty()) {
                payload->assign(base + kNlHdr + kGenlHdr, base + h->nlmsg_len);
            }
        }
    }
}

int GenlSocket::resolveFamily(const char* name, uint16_t* id, std::vector<McastGroup>* groups) {
    AttrBuf req;
    req.put(CTRL_ATTR_FAMILY_NAME, name, strlen(name) + 1);
    std::vector<uint8_t> reply;
    int r = transact(GENL_ID_CTRL, CTRL_CMD_GETFAMILY, req, &reply);
    if (r < 0) return r;

    const uint8_t* d = nullptr;
    size_t n = 0;
    if (findAttr(reply.data(), reply.size(), CTRL_ATTR_FAMILY_ID, &d, &n) != 1) return -EBADMSG;
    if (!readU16(d, n, id) || *id == 0) return -EBADMSG;

    if (groups) {
        groups->clear();
        const int g = findAttr(reply.data(), reply.size(), CTRL_ATTR_MCAST_GROUPS, &d, &n);
        if (g < 0) return -EBADMSG;
        if (g == 1) {
            const bool ok = forEachAttr(d, n, [&](uint16_t, const uint8_t* gd, size_t gn) {
                const uint8_t* nm = nullptr;
                size_t nml = 0;
                const uint8_t* gid = nullptr;
                size_t gidl = 0;
                uint32_t v;
                if (findAttr(gd, gn, CTRL_ATTR_MCAST_GRP_NAME, &nm, &nml) != 1 || nml == 0) return;
                if (findAttr(gd, gn, CTRL_ATTR_MCAST_GRP_ID, &gid, &gidl) != 1) return;
                if (!readU32(gid, gidl, &v)) return;
                groups->push_back({std::string(reinterpret_cast<const char*>(nm), strnlen(reinterpret_cast<const char*>(nm), nml)), v});
            });
            if (!ok) return -EBADMSG;
        }
    }
    return 0;
}

}  // namespace hisi
