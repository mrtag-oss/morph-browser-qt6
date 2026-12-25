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

#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>

#include <atomic>
#include <cstring>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>

#include "tabhost-ipc.h"
#include "tabhost-client.h"
#include "remote-tab-viewport.h"

class TabHostIpcTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testProfileHashAndPaths()
    {
        QTemporaryDir tempA;
        QTemporaryDir tempB;
        QVERIFY(tempA.isValid() && tempB.isValid());

        const QByteArray prevData = qgetenv("XDG_DATA_HOME");
        const QByteArray prevCfg = qgetenv("XDG_CONFIG_HOME");

        qputenv("XDG_DATA_HOME", (tempA.path() + "/data").toUtf8());
        qputenv("XDG_CONFIG_HOME", (tempA.path() + "/cfg").toUtf8());
        const QString hashA1 = Morph::TabHostIpc::profileHash();
        const QString hashA2 = Morph::TabHostIpc::profileHash();
        QCOMPARE(hashA1.size(), 16);
        QCOMPARE(hashA1, hashA2);
        QVERIFY(Morph::TabHostIpc::rpcSocketPath().contains(hashA1));
        QVERIFY(Morph::TabHostIpc::shmSocketPath().contains(hashA1));
        QVERIFY(Morph::TabHostIpc::lockFilePath().contains(hashA1));

        qputenv("XDG_DATA_HOME", (tempB.path() + "/data").toUtf8());
        const QString hashB = Morph::TabHostIpc::profileHash();
        QVERIFY(hashA1 != hashB);

        if (!prevData.isEmpty()) qputenv("XDG_DATA_HOME", prevData); else qunsetenv("XDG_DATA_HOME");
        if (!prevCfg.isEmpty()) qputenv("XDG_CONFIG_HOME", prevCfg); else qunsetenv("XDG_CONFIG_HOME");
    }

    void testRpcFrameEncodeDecode()
    {
        QVariantMap m1{{QStringLiteral("type"), QStringLiteral("createTab")},
                       {QStringLiteral("tabId"), static_cast<qulonglong>(42)},
                       {QStringLiteral("incognito"), true}};
        QVariantMap m2{{QStringLiteral("type"), QStringLiteral("attachTab")},
                       {QStringLiteral("url"), QStringLiteral("https://example.org")}};

        const QByteArray f1 = Morph::TabHostIpc::encodeRpcFrame(m1);
        const QByteArray f2 = Morph::TabHostIpc::encodeRpcFrame(m2);
        QVERIFY(f1.size() > 4);

        // Partial frame must yield 0 without mutating incomplete prefix
        QByteArray partial = f1.left(6);
        QVariantMap out;
        QCOMPARE(Morph::TabHostIpc::tryDecodeRpcFrame(partial, out), 0);
        partial.append(f1.mid(6));
        partial.append(f2);

        QCOMPARE(Morph::TabHostIpc::tryDecodeRpcFrame(partial, out), 1);
        QCOMPARE(out.value(QStringLiteral("type")).toString(), QStringLiteral("createTab"));
        QCOMPARE(out.value(QStringLiteral("tabId")).toULongLong(), static_cast<qulonglong>(42));
        QCOMPARE(out.value(QStringLiteral("incognito")).toBool(), true);

        QCOMPARE(Morph::TabHostIpc::tryDecodeRpcFrame(partial, out), 1);
        QCOMPARE(out.value(QStringLiteral("type")).toString(), QStringLiteral("attachTab"));
        QCOMPARE(out.value(QStringLiteral("url")).toString(), QStringLiteral("https://example.org"));
        QVERIFY(partial.isEmpty());

        // Oversized frame header must fail (-1)
        QByteArray corrupt("\x7f\xff\xff\xff" "abc", 7);
        QCOMPARE(Morph::TabHostIpc::tryDecodeRpcFrame(corrupt, out), -1);
    }

    void testMemfdAndSeqPacketScmRights()
    {
        QTemporaryDir temp;
        QVERIFY(temp.isValid());
        const QString sockPath = temp.filePath(QStringLiteral("test-shm.sock"));

        size_t totalBytes = 0;
        const int memfd = Morph::TabHostIpc::createFrameMemfd(64, 32, 2.0, 5, &totalBytes);
        QVERIFY(memfd >= 0);
        QVERIFY(totalBytes > Morph::TabHostIpc::SHM_HEADER_SIZE);

        void *mapped = ::mmap(nullptr, totalBytes, PROT_READ | PROT_WRITE, MAP_SHARED, memfd, 0);
        QVERIFY(mapped != MAP_FAILED);
        auto *hdr = reinterpret_cast<Morph::TabHostIpc::ShmControlHeader *>(mapped);
        QCOMPARE(hdr->magic, Morph::TabHostIpc::SHM_MAGIC);
        QCOMPARE(hdr->version, Morph::TabHostIpc::SHM_VERSION);
        QCOMPARE(hdr->generation, 5U);
        QCOMPARE(hdr->width, 64U);
        QCOMPARE(hdr->height, 32U);
        QCOMPARE(hdr->dpr, 2.0);
        uint8_t *slot1 = reinterpret_cast<uint8_t *>(mapped) + Morph::TabHostIpc::SHM_HEADER_SIZE + hdr->slotSize;
        std::memset(slot1, 0xAB, 256);

        const int srvFd = Morph::TabHostIpc::createSeqPacketServer(sockPath);
        QVERIFY(srvFd >= 0);
        const int cliFd = Morph::TabHostIpc::connectSeqPacketClient(sockPath);
        QVERIFY(cliFd >= 0);
        const int accFd = ::accept4(srvFd, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
        QVERIFY(accFd >= 0);

        Morph::TabHostIpc::ShmPacket pktOut;
        pktOut.type = static_cast<uint32_t>(Morph::TabHostIpc::PacketType::FrameNotify);
        pktOut.generation = 5U;
        pktOut.clientId = 9ULL;
        pktOut.tabId = 12ULL;
        pktOut.slotIndex = 1U;
        pktOut.width = 64U;
        pktOut.height = 32U;
        QVERIFY(Morph::TabHostIpc::sendShmPacket(accFd, pktOut, memfd));

        Morph::TabHostIpc::ShmPacket pktIn;
        int recvFd = -1;
        bool again = false;
        bool eof = false;
        QVERIFY(Morph::TabHostIpc::recvShmPacket(cliFd, pktIn, recvFd, &again, &eof));
        QCOMPARE(pktIn.type, static_cast<uint32_t>(Morph::TabHostIpc::PacketType::FrameNotify));
        QCOMPARE(pktIn.clientId, 9ULL);
        QCOMPARE(pktIn.tabId, 12ULL);
        QCOMPARE(pktIn.slotIndex, 1U);
        QVERIFY(recvFd >= 0);

        void *mapped2 = ::mmap(nullptr, totalBytes, PROT_READ, MAP_SHARED, recvFd, 0);
        QVERIFY(mapped2 != MAP_FAILED);
        const uint8_t *slot1Read = reinterpret_cast<const uint8_t *>(mapped2) + Morph::TabHostIpc::SHM_HEADER_SIZE + hdr->slotSize;
        QCOMPARE(slot1Read[0], static_cast<uint8_t>(0xAB));
        QCOMPARE(slot1Read[255], static_cast<uint8_t>(0xAB));

        // Non-blocking second read yields false with again == true
        int dummyFd = -1;
        QVERIFY(!Morph::TabHostIpc::recvShmPacket(cliFd, pktIn, dummyFd, &again, &eof));
        QVERIFY(again);
        QVERIFY(!eof);

        ::munmap(mapped2, totalBytes);
        ::close(recvFd);
        ::munmap(mapped, totalBytes);
        ::close(memfd);
        ::close(cliFd);
        ::close(accFd);
        ::close(srvFd);
    }

    void testRemoteTabViewportAndFaviconProvider()
    {
        RemoteTabViewport vp;
        QSignalSpy loadingSpy(&vp, &RemoteTabViewport::loadingStateChanged);
        QVERIFY(!vp.loading());
        vp.setLoading(true);
        QVERIFY(vp.loading());
        QCOMPARE(loadingSpy.count(), 1);

        RemoteFaviconProvider provider;
        QImage img(16, 16, QImage::Format_RGBA8888_Premultiplied);
        img.fill(Qt::red);
        provider.storeImage(QStringLiteral("image://favicon/example#1"), img);
        QSize outSize;
        const QImage got = provider.requestImage(QStringLiteral("example#2"), &outSize, QSize(16, 16));
        QCOMPARE(outSize, QSize(16, 16));
        QCOMPARE(got.pixelColor(0, 0), QColor(Qt::red));
    }
};

QTEST_MAIN(TabHostIpcTests)
#include "tst_TabHostIpcTests.moc"
