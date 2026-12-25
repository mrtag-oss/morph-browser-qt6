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

#ifndef __TABHOST_IPC_H__
#define __TABHOST_IPC_H__

#include <QByteArray>
#include <QString>
#include <QVariantMap>

#include <atomic>
#include <cstdint>
#include <sys/types.h>

namespace Morph
{
namespace TabHostIpc
{

constexpr uint32_t SHM_MAGIC = 0x4D425348U; // "MBSH"
constexpr uint32_t SHM_VERSION = 1U;
constexpr uint32_t SHM_BUFFER_COUNT = 3U;
constexpr size_t SHM_HEADER_SIZE = 4096U; // Page-aligned control header

/**
 * Triple-buffered shared-memory header placed at offset 0 of each RenderSlot's
 * memfd. The server writes into a buffer index not equal to latestSlot and not
 * equal to readingSlot, publishes it cleanly with release semantics, and notifies
 * the window client via FrameNotifyPacket.
 */
struct alignas(64) ShmControlHeader {
    uint32_t magic;
    uint32_t version;
    uint32_t generation;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint64_t slotSize;
    double dpr;
    std::atomic<int32_t> latestSlot;   // -1 until first frame published
    std::atomic<int32_t> readingSlot;  // -1 when client is idle
    std::atomic<uint64_t> frameSeq;
};

enum class PacketType : uint32_t {
    Invalid = 0,
    ClientHello = 1,
    MousePress = 2,
    MouseMove = 3,
    MouseRelease = 4,
    HoverEnter = 5,
    HoverMove = 6,
    HoverLeave = 7,
    Wheel = 8,
    KeyPress = 9,
    KeyRelease = 10,
    FocusIn = 11,
    FocusOut = 12,
    ViewportResize = 13,
    TouchBegin = 14,
    TouchUpdate = 15,
    TouchEnd = 16,
    TouchCancel = 17,
    MouseDoubleClick = 18,
    FrameNotify = 100,
};

/**
 * Fixed-size binary packet exchanged over AF_UNIX SOCK_SEQPACKET for low-latency
 * input delivery (Client -> Server) and memfd frame notifications (Server -> Client).
 */
struct ShmPacket {
    uint32_t type = 0;
    uint32_t generation = 0;
    uint64_t clientId = 0;
    uint64_t tabId = 0;
    uint64_t frameSeq = 0;
    double x = 0.0;
    double y = 0.0;
    double dx = 0.0;
    double dy = 0.0;
    double dpr = 1.0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t slotIndex = 0;
    uint32_t button = 0;
    uint32_t buttons = 0;
    uint32_t modifiers = 0;
    int32_t key = 0;
    uint32_t flags = 0;
    uint32_t textLen = 0;
    char text[40] = {};
};

static_assert(sizeof(ShmControlHeader) <= SHM_HEADER_SIZE, "ShmControlHeader must fit inside SHM_HEADER_SIZE");

/**
 * Computes the deterministic 16-hex profile key derived from XDG_DATA_HOME and
 * XDG_CONFIG_HOME so isolated test/user environments get dedicated tab hosts.
 */
QString profileHash();

/**
 * Returns the directory where tab-host lock and Unix domain sockets are placed
 * (XDG_RUNTIME_DIR when safe for sun_path length, falling back to /tmp).
 */
QString socketDirectory();

QString lockFilePath();
QString rpcSocketPath();
QString shmSocketPath();

/**
 * Creates a page-aligned memfd for SHM_BUFFER_COUNT RGBA frame buffers and initializes
 * its ShmControlHeader. Returns the open O_CLOEXEC fd, or -1 on error.
 */
int createFrameMemfd(uint32_t width, uint32_t height, double dpr, uint32_t generation, size_t *totalBytesOut = nullptr);

/**
 * Creates, binds, and listens on a SOCK_SEQPACKET AF_UNIX socket (with FD_CLOEXEC).
 */
int createSeqPacketServer(const QString &path, int backlog = 64);

/**
 * Connects to a SOCK_SEQPACKET AF_UNIX socket (non-blocking O_CLOEXEC once connected).
 */
int connectSeqPacketClient(const QString &path);

/**
 * Sends a ShmPacket over a SOCK_SEQPACKET socket with an optional SCM_RIGHTS fd.
 */
bool sendShmPacket(int sockFd, const ShmPacket &packet, int passFd = -1);

/**
 * Receives a ShmPacket from a SOCK_SEQPACKET socket along with any attached SCM_RIGHTS fd
 * (-1 if none attached). Sets againOut=true if non-blocking socket had no packet ready.
 */
bool recvShmPacket(int sockFd, ShmPacket &packetOut, int &fdOut, bool *againOut = nullptr, bool *eofOut = nullptr);

/**
 * Serializes a QVariantMap into a length-prefixed (uint32 big-endian) compact JSON frame.
 */
QByteArray encodeRpcFrame(const QVariantMap &map);

/**
 * Consumes one complete length-prefixed JSON frame from buffer if available.
 * Returns 1 if decoded, 0 if incomplete, -1 on corrupt framing.
 */
int tryDecodeRpcFrame(QByteArray &buffer, QVariantMap &outMap);

} // namespace TabHostIpc
} // namespace Morph

#endif // __TABHOST_IPC_H__
