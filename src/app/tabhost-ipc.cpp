/*
 * Copyright 2026 UBports Foundation
 *
 * This file is part of morph-browser.
 *
 * morph-browser is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * morph-browser is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "tabhost-ipc.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QtEndian>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstring>
#include <fcntl.h>
#include <new>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef MFD_CLOEXEC
#define MFD_CLOEXEC 0x0001U
#endif
#ifndef MSG_CMSG_CLOEXEC
#define MSG_CMSG_CLOEXEC 0x40000000
#endif

namespace Morph
{
namespace TabHostIpc
{

QString profileHash()
{
    QString dataHome = qEnvironmentVariable("XDG_DATA_HOME");
    if (dataHome.isEmpty()) {
        dataHome = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    }
    if (dataHome.isEmpty()) {
        dataHome = QDir::homePath() + QStringLiteral("/.local/share");
    }

    QString configHome = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (configHome.isEmpty()) {
        configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    }
    if (configHome.isEmpty()) {
        configHome = QDir::homePath() + QStringLiteral("/.config");
    }

    const QString key = QDir::cleanPath(dataHome) + QLatin1Char('|') + QDir::cleanPath(configHome);
    const QByteArray digest = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha256).toHex();
    return QString::fromLatin1(digest.left(16));
}

QString socketDirectory()
{
    QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    const QString h16 = profileHash();
    const QString suffix = QStringLiteral("/mb-th-%1-shm.sock").arg(h16);
    if (!dir.isEmpty()) {
        const QFileInfo fi(dir);
        // Ensure full socket path stays comfortably within UNIX_PATH_MAX (108 bytes).
        if (fi.isDir() && fi.isWritable() && (dir.toUtf8().size() + suffix.toUtf8().size()) < 96) {
            return QDir::cleanPath(dir);
        }
    }
    return QStringLiteral("/tmp");
}

QString lockFilePath()
{
    return socketDirectory() + QStringLiteral("/mb-th-%1.lock").arg(profileHash());
}

QString rpcSocketPath()
{
    return socketDirectory() + QStringLiteral("/mb-th-%1.sock").arg(profileHash());
}

QString shmSocketPath()
{
    return socketDirectory() + QStringLiteral("/mb-th-%1-shm.sock").arg(profileHash());
}

int createFrameMemfd(uint32_t width, uint32_t height, double dpr, uint32_t generation, size_t *totalBytesOut)
{
    const uint32_t safeW = std::max<uint32_t>(1U, width);
    const uint32_t safeH = std::max<uint32_t>(1U, height);
    const uint32_t stride = safeW * 4U;
    const size_t rawSlotBytes = static_cast<size_t>(stride) * static_cast<size_t>(safeH);
    const size_t alignedSlotSize = (rawSlotBytes + 4095U) & ~size_t(4095U);
    const size_t totalBytes = SHM_HEADER_SIZE + alignedSlotSize * SHM_BUFFER_COUNT;

    const int fd = ::memfd_create("morph-tab-frame", MFD_CLOEXEC);
    if (fd < 0) {
        return -1;
    }

    if (::ftruncate(fd, static_cast<off_t>(totalBytes)) != 0) {
        ::close(fd);
        return -1;
    }

    void *mapped = ::mmap(nullptr, SHM_HEADER_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        ::close(fd);
        return -1;
    }

    auto *hdr = new (mapped) ShmControlHeader();
    hdr->magic = SHM_MAGIC;
    hdr->version = SHM_VERSION;
    hdr->generation = generation;
    hdr->width = safeW;
    hdr->height = safeH;
    hdr->stride = stride;
    hdr->slotSize = alignedSlotSize;
    hdr->dpr = dpr > 0.0 ? dpr : 1.0;
    hdr->latestSlot.store(-1, std::memory_order_relaxed);
    hdr->readingSlot.store(-1, std::memory_order_relaxed);
    hdr->frameSeq.store(0, std::memory_order_relaxed);

    ::munmap(mapped, SHM_HEADER_SIZE);

    if (totalBytesOut) {
        *totalBytesOut = totalBytes;
    }
    return fd;
}

static bool fillSockAddrUn(const QString &path, struct sockaddr_un &addr, socklen_t &addrLen)
{
    const QByteArray utf8 = path.toUtf8();
    if (utf8.isEmpty() || static_cast<size_t>(utf8.size()) >= sizeof(addr.sun_path)) {
        return false;
    }
    std::memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, utf8.constData(), static_cast<size_t>(utf8.size()));
    addrLen = static_cast<socklen_t>(offsetof(struct sockaddr_un, sun_path) + utf8.size() + 1);
    return true;
}

int createSeqPacketServer(const QString &path, int backlog)
{
    struct sockaddr_un addr;
    socklen_t addrLen = 0;
    if (!fillSockAddrUn(path, addr, addrLen)) {
        return -1;
    }

    // Only unlink stale socket path if nothing is actively listening on it.
    int probeFd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (probeFd >= 0) {
        if (::connect(probeFd, reinterpret_cast<struct sockaddr *>(&addr), addrLen) == 0) {
            ::close(probeFd);
            errno = EADDRINUSE;
            return -1;
        }
        ::close(probeFd);
    }
    ::unlink(addr.sun_path);

    const int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return -1;
    }

    if (::bind(fd, reinterpret_cast<struct sockaddr *>(&addr), addrLen) != 0) {
        ::close(fd);
        return -1;
    }

    if (::listen(fd, backlog) != 0) {
        ::close(fd);
        ::unlink(addr.sun_path);
        return -1;
    }

    return fd;
}

int connectSeqPacketClient(const QString &path)
{
    struct sockaddr_un addr;
    socklen_t addrLen = 0;
    if (!fillSockAddrUn(path, addr, addrLen)) {
        return -1;
    }

    const int fd = ::socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return -1;
    }

    int rc = 0;
    do {
        rc = ::connect(fd, reinterpret_cast<struct sockaddr *>(&addr), addrLen);
    } while (rc != 0 && errno == EINTR);

    if (rc != 0) {
        ::close(fd);
        return -1;
    }

    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) {
        ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    }
    return fd;
}

bool sendShmPacket(int sockFd, const ShmPacket &packet, int passFd)
{
    if (sockFd < 0) {
        return false;
    }

    struct iovec iov;
    iov.iov_base = const_cast<ShmPacket *>(&packet);
    iov.iov_len = sizeof(ShmPacket);

    union {
        char buf[CMSG_SPACE(sizeof(int))];
        struct cmsghdr align;
    } ctrl;
    std::memset(&ctrl, 0, sizeof(ctrl));

    struct msghdr msg;
    std::memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;

    if (passFd >= 0) {
        msg.msg_control = ctrl.buf;
        msg.msg_controllen = sizeof(ctrl.buf);
        struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg);
        cmsg->cmsg_level = SOL_SOCKET;
        cmsg->cmsg_type = SCM_RIGHTS;
        cmsg->cmsg_len = CMSG_LEN(sizeof(int));
        std::memcpy(CMSG_DATA(cmsg), &passFd, sizeof(int));
    }

    ssize_t sent = 0;
    do {
        sent = ::sendmsg(sockFd, &msg, MSG_NOSIGNAL);
    } while (sent < 0 && errno == EINTR);

    return sent == static_cast<ssize_t>(sizeof(ShmPacket));
}

bool recvShmPacket(int sockFd, ShmPacket &packetOut, int &fdOut, bool *againOut, bool *eofOut)
{
    fdOut = -1;
    if (againOut) {
        *againOut = false;
    }
    if (eofOut) {
        *eofOut = false;
    }
    if (sockFd < 0) {
        if (eofOut) {
            *eofOut = true;
        }
        return false;
    }

    struct iovec iov;
    iov.iov_base = &packetOut;
    iov.iov_len = sizeof(ShmPacket);

    union {
        char buf[CMSG_SPACE(sizeof(int) * 2)];
        struct cmsghdr align;
    } ctrl;
    std::memset(&ctrl, 0, sizeof(ctrl));

    struct msghdr msg;
    std::memset(&msg, 0, sizeof(msg));
    msg.msg_iov = &iov;
    msg.msg_iovlen = 1;
    msg.msg_control = ctrl.buf;
    msg.msg_controllen = sizeof(ctrl.buf);

    ssize_t n = 0;
    do {
        n = ::recvmsg(sockFd, &msg, MSG_CMSG_CLOEXEC);
    } while (n < 0 && errno == EINTR);

    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (againOut) {
                *againOut = true;
            }
            return false;
        }
        if (eofOut) {
            *eofOut = true;
        }
        return false;
    }

    if (n == 0) {
        if (eofOut) {
            *eofOut = true;
        }
        return false;
    }

    for (struct cmsghdr *cmsg = CMSG_FIRSTHDR(&msg); cmsg != nullptr; cmsg = CMSG_NXTHDR(&msg, cmsg)) {
        if (cmsg->cmsg_level == SOL_SOCKET && cmsg->cmsg_type == SCM_RIGHTS &&
            cmsg->cmsg_len >= CMSG_LEN(sizeof(int))) {
            const int count = static_cast<int>((cmsg->cmsg_len - CMSG_LEN(0)) / sizeof(int));
            for (int i = 0; i < count; ++i) {
                int rfd = -1;
                std::memcpy(&rfd, CMSG_DATA(cmsg) + i * sizeof(int), sizeof(int));
                if (fdOut < 0) {
                    fdOut = rfd;
                } else if (rfd >= 0) {
                    ::close(rfd);
                }
            }
        }
    }

    if (n != static_cast<ssize_t>(sizeof(ShmPacket))) {
        if (fdOut >= 0) {
            ::close(fdOut);
            fdOut = -1;
        }
        return false;
    }

    return true;
}

QByteArray encodeRpcFrame(const QVariantMap &map)
{
    const QByteArray json = QJsonDocument(QJsonObject::fromVariantMap(map)).toJson(QJsonDocument::Compact);
    QByteArray frame;
    frame.resize(4 + json.size());
    qToBigEndian<quint32>(static_cast<quint32>(json.size()), reinterpret_cast<uchar *>(frame.data()));
    if (!json.isEmpty()) {
        std::memcpy(frame.data() + 4, json.constData(), static_cast<size_t>(json.size()));
    }
    return frame;
}

int tryDecodeRpcFrame(QByteArray &buffer, QVariantMap &outMap)
{
    if (buffer.size() < 4) {
        return 0;
    }
    const quint32 len = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(buffer.constData()));
    constexpr quint32 kMaxRpcFrameBytes = 32U * 1024U * 1024U;
    if (len > kMaxRpcFrameBytes) {
        return -1;
    }
    if (static_cast<quint32>(buffer.size() - 4) < len) {
        return 0;
    }
    const QByteArray payload = buffer.mid(4, static_cast<int>(len));
    buffer.remove(0, 4 + static_cast<int>(len));

    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(payload, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) {
        return -1;
    }
    outMap = doc.object().toVariantMap();
    return 1;
}

} // namespace TabHostIpc
} // namespace Morph
