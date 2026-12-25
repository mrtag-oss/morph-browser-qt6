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

#include "autofill-store.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QRandomGenerator>
#include <QtCore/QStandardPaths>
#include <QtCore/QUuid>
#include <QtDBus/QDBusArgument>
#include <QtDBus/QDBusConnection>
#include <QtDBus/QDBusConnectionInterface>
#include <QtDBus/QDBusInterface>
#include <QtDBus/QDBusMetaType>
#include <QtDBus/QDBusObjectPath>
#include <QtDBus/QDBusReply>
#include <QtDBus/QDBusVariant>
#include <QtGui/QClipboard>
#include <QtGui/QGuiApplication>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// Freedesktop Secret Service struct: (oayays)
struct DbusSecretStruct {
    QDBusObjectPath session;
    QByteArray parameters;
    QByteArray value;
    QString contentType;
};

using StringMap = QMap<QString, QString>;
using SecretMap = QMap<QDBusObjectPath, DbusSecretStruct>;

} // namespace

Q_DECLARE_METATYPE(DbusSecretStruct)
Q_DECLARE_METATYPE(StringMap)
Q_DECLARE_METATYPE(SecretMap)

static QDBusArgument &operator<<(QDBusArgument &arg, const DbusSecretStruct &s)
{
    arg.beginStructure();
    arg << s.session << s.parameters << s.value << s.contentType;
    arg.endStructure();
    return arg;
}

static const QDBusArgument &operator>>(const QDBusArgument &arg, DbusSecretStruct &s)
{
    arg.beginStructure();
    arg >> s.session >> s.parameters >> s.value >> s.contentType;
    arg.endStructure();
    return arg;
}

namespace Morph {
namespace AutofillCrypto {

namespace {

inline uint32_t loadLe32(const uint8_t *p)
{
    return static_cast<uint32_t>(p[0])
           | (static_cast<uint32_t>(p[1]) << 8)
           | (static_cast<uint32_t>(p[2]) << 16)
           | (static_cast<uint32_t>(p[3]) << 24);
}

inline void storeLe32(uint8_t *p, uint32_t v)
{
    p[0] = static_cast<uint8_t>(v & 0xffU);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xffU);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xffU);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xffU);
}

inline void storeLe64(uint8_t *p, uint64_t v)
{
    for (int i = 0; i < 8; ++i) {
        p[i] = static_cast<uint8_t>((v >> (8 * i)) & 0xffU);
    }
}

inline uint32_t rotl32(uint32_t v, int n)
{
    return (v << n) | (v >> (32 - n));
}

inline void quarterRound(uint32_t &a, uint32_t &b, uint32_t &c, uint32_t &d)
{
    a += b; d ^= a; d = rotl32(d, 16);
    c += d; b ^= c; b = rotl32(b, 12);
    a += b; d ^= a; d = rotl32(d, 8);
    c += d; b ^= c; b = rotl32(b, 7);
}

void chacha20Block(const uint8_t key[32],
                   uint32_t counter,
                   const uint8_t nonce[12],
                   uint8_t out[64])
{
    uint32_t state[16];
    state[0] = 0x61707865U;
    state[1] = 0x3320646eU;
    state[2] = 0x79622d32U;
    state[3] = 0x6b206574U;
    for (int i = 0; i < 8; ++i) {
        state[4 + i] = loadLe32(key + i * 4);
    }
    state[12] = counter;
    state[13] = loadLe32(nonce);
    state[14] = loadLe32(nonce + 4);
    state[15] = loadLe32(nonce + 8);

    uint32_t w[16];
    std::memcpy(w, state, sizeof(w));

    for (int i = 0; i < 10; ++i) {
        quarterRound(w[0], w[4], w[8], w[12]);
        quarterRound(w[1], w[5], w[9], w[13]);
        quarterRound(w[2], w[6], w[10], w[14]);
        quarterRound(w[3], w[7], w[11], w[15]);

        quarterRound(w[0], w[5], w[10], w[15]);
        quarterRound(w[1], w[6], w[11], w[12]);
        quarterRound(w[2], w[7], w[8], w[13]);
        quarterRound(w[3], w[4], w[9], w[14]);
    }

    for (int i = 0; i < 16; ++i) {
        storeLe32(out + i * 4, w[i] + state[i]);
    }
}

void chacha20Xor(const uint8_t key[32],
                 uint32_t counter,
                 const uint8_t nonce[12],
                 const uint8_t *in,
                 uint8_t *out,
                 size_t len)
{
    uint8_t block[64];
    size_t offset = 0;
    while (offset < len) {
        chacha20Block(key, counter++, nonce, block);
        const size_t chunk = std::min<size_t>(64, len - offset);
        for (size_t i = 0; i < chunk; ++i) {
            out[offset + i] = static_cast<uint8_t>(in[offset + i] ^ block[i]);
        }
        offset += chunk;
    }
    std::memset(block, 0, sizeof(block));
}

// Poly1305 (RFC 8439 Section 2.5) using 5 x 26-bit limbs (Donna formulation)
struct Poly1305Ctx {
    uint32_t r[5] = {};
    uint32_t h[5] = {};
    uint32_t pad[4] = {};
    uint8_t buf[16] = {};
    size_t leftover = 0;

    void init(const uint8_t key32[32])
    {
        r[0] = (loadLe32(key32 + 0)) & 0x3ffffffU;
        r[1] = (loadLe32(key32 + 3) >> 2) & 0x3ffff03U;
        r[2] = (loadLe32(key32 + 6) >> 4) & 0x3ffc0ffU;
        r[3] = (loadLe32(key32 + 9) >> 6) & 0x3f03fffU;
        r[4] = (loadLe32(key32 + 12) >> 8) & 0x00fffffU;

        std::memset(h, 0, sizeof(h));
        pad[0] = loadLe32(key32 + 16);
        pad[1] = loadLe32(key32 + 20);
        pad[2] = loadLe32(key32 + 24);
        pad[3] = loadLe32(key32 + 28);
        leftover = 0;
    }

    void blocks(const uint8_t *m, size_t bytes, bool isFinal)
    {
        const uint32_t hibit = isFinal ? 0U : (1U << 24);
        const uint32_t r0 = r[0], r1 = r[1], r2 = r[2], r3 = r[3], r4 = r[4];
        const uint32_t s1 = r1 * 5U, s2 = r2 * 5U, s3 = r3 * 5U, s4 = r4 * 5U;

        uint32_t h0 = h[0], h1 = h[1], h2 = h[2], h3 = h[3], h4 = h[4];

        while (bytes >= 16) {
            h0 += (loadLe32(m + 0)) & 0x3ffffffU;
            h1 += (loadLe32(m + 3) >> 2) & 0x3ffffffU;
            h2 += (loadLe32(m + 6) >> 4) & 0x3ffffffU;
            h3 += (loadLe32(m + 9) >> 6) & 0x3ffffffU;
            h4 += (loadLe32(m + 12) >> 8) | hibit;

            const uint64_t d0 = static_cast<uint64_t>(h0) * r0
                                + static_cast<uint64_t>(h1) * s4
                                + static_cast<uint64_t>(h2) * s3
                                + static_cast<uint64_t>(h3) * s2
                                + static_cast<uint64_t>(h4) * s1;
            uint64_t d1 = static_cast<uint64_t>(h0) * r1
                          + static_cast<uint64_t>(h1) * r0
                          + static_cast<uint64_t>(h2) * s4
                          + static_cast<uint64_t>(h3) * s3
                          + static_cast<uint64_t>(h4) * s2;
            uint64_t d2 = static_cast<uint64_t>(h0) * r2
                          + static_cast<uint64_t>(h1) * r1
                          + static_cast<uint64_t>(h2) * r0
                          + static_cast<uint64_t>(h3) * s4
                          + static_cast<uint64_t>(h4) * s3;
            uint64_t d3 = static_cast<uint64_t>(h0) * r3
                          + static_cast<uint64_t>(h1) * r2
                          + static_cast<uint64_t>(h2) * r1
                          + static_cast<uint64_t>(h3) * r0
                          + static_cast<uint64_t>(h4) * s4;
            uint64_t d4 = static_cast<uint64_t>(h0) * r4
                          + static_cast<uint64_t>(h1) * r3
                          + static_cast<uint64_t>(h2) * r2
                          + static_cast<uint64_t>(h3) * r1
                          + static_cast<uint64_t>(h4) * r0;

            uint32_t c = static_cast<uint32_t>(d0 >> 26); h0 = static_cast<uint32_t>(d0) & 0x3ffffffU;
            d1 += c; c = static_cast<uint32_t>(d1 >> 26); h1 = static_cast<uint32_t>(d1) & 0x3ffffffU;
            d2 += c; c = static_cast<uint32_t>(d2 >> 26); h2 = static_cast<uint32_t>(d2) & 0x3ffffffU;
            d3 += c; c = static_cast<uint32_t>(d3 >> 26); h3 = static_cast<uint32_t>(d3) & 0x3ffffffU;
            d4 += c; c = static_cast<uint32_t>(d4 >> 26); h4 = static_cast<uint32_t>(d4) & 0x3ffffffU;
            h0 += c * 5U; c = h0 >> 26; h0 &= 0x3ffffffU;
            h1 += c;

            m += 16;
            bytes -= 16;
        }

        h[0] = h0; h[1] = h1; h[2] = h2; h[3] = h3; h[4] = h4;
    }

    void update(const uint8_t *m, size_t bytes)
    {
        if (leftover > 0) {
            const size_t want = std::min<size_t>(16 - leftover, bytes);
            std::memcpy(buf + leftover, m, want);
            m += want;
            bytes -= want;
            leftover += want;
            if (leftover < 16) {
                return;
            }
            blocks(buf, 16, false);
            leftover = 0;
        }
        if (bytes >= 16) {
            const size_t full = bytes & ~size_t(15);
            blocks(m, full, false);
            m += full;
            bytes -= full;
        }
        if (bytes > 0) {
            std::memcpy(buf, m, bytes);
            leftover = bytes;
        }
    }

    void padZeroTo16()
    {
        if (leftover > 0) {
            static const uint8_t zeros[16] = {};
            update(zeros, 16 - leftover);
        }
    }

    void finish(uint8_t mac[16])
    {
        if (leftover > 0) {
            buf[leftover++] = 1U;
            while (leftover < 16) {
                buf[leftover++] = 0U;
            }
            blocks(buf, 16, true);
        }

        uint32_t h0 = h[0], h1 = h[1], h2 = h[2], h3 = h[3], h4 = h[4];
        uint32_t c = h1 >> 26; h1 &= 0x3ffffffU;
        h2 += c; c = h2 >> 26; h2 &= 0x3ffffffU;
        h3 += c; c = h3 >> 26; h3 &= 0x3ffffffU;
        h4 += c; c = h4 >> 26; h4 &= 0x3ffffffU;
        h0 += c * 5U; c = h0 >> 26; h0 &= 0x3ffffffU;
        h1 += c;

        // Compute h + (-p) = h + 5 - 2^130
        uint32_t g0 = h0 + 5U; c = g0 >> 26; g0 &= 0x3ffffffU;
        uint32_t g1 = h1 + c; c = g1 >> 26; g1 &= 0x3ffffffU;
        uint32_t g2 = h2 + c; c = g2 >> 26; g2 &= 0x3ffffffU;
        uint32_t g3 = h3 + c; c = g3 >> 26; g3 &= 0x3ffffffU;
        uint32_t g4 = h4 + c - (1U << 26);

        // Select h if h < p, or g if h >= p
        uint32_t mask = (g4 >> 31) - 1U;
        g0 &= mask; g1 &= mask; g2 &= mask; g3 &= mask; g4 &= mask;
        mask = ~mask;
        h0 = (h0 & mask) | g0;
        h1 = (h1 & mask) | g1;
        h2 = (h2 & mask) | g2;
        h3 = (h3 & mask) | g3;
        h4 = (h4 & mask) | g4;

        // Recombine 26-bit limbs into 32-bit words
        h0 = (h0) | (h1 << 26);
        h1 = (h1 >> 6) | (h2 << 20);
        h2 = (h2 >> 12) | (h3 << 14);
        h3 = (h3 >> 18) | (h4 << 8);

        uint64_t f = static_cast<uint64_t>(h0) + pad[0];
        h0 = static_cast<uint32_t>(f);
        f = static_cast<uint64_t>(h1) + pad[1] + (f >> 32);
        h1 = static_cast<uint32_t>(f);
        f = static_cast<uint64_t>(h2) + pad[2] + (f >> 32);
        h2 = static_cast<uint32_t>(f);
        f = static_cast<uint64_t>(h3) + pad[3] + (f >> 32);
        h3 = static_cast<uint32_t>(f);

        storeLe32(mac + 0, h0);
        storeLe32(mac + 4, h1);
        storeLe32(mac + 8, h2);
        storeLe32(mac + 12, h3);

        std::memset(r, 0, sizeof(r));
        std::memset(h, 0, sizeof(h));
        std::memset(pad, 0, sizeof(pad));
        std::memset(buf, 0, sizeof(buf));
    }
};

void computeAeadTag(const uint8_t key[32],
                    const uint8_t nonce[12],
                    const uint8_t *aad,
                    size_t aadLen,
                    const uint8_t *ct,
                    size_t ctLen,
                    uint8_t tagOut[16])
{
    uint8_t polyBlock[64];
    chacha20Block(key, 0U, nonce, polyBlock);

    Poly1305Ctx poly;
    poly.init(polyBlock);
    if (aadLen > 0) {
        poly.update(aad, aadLen);
        poly.padZeroTo16();
    }
    if (ctLen > 0) {
        poly.update(ct, ctLen);
        poly.padZeroTo16();
    }
    uint8_t lens[16];
    storeLe64(lens, static_cast<uint64_t>(aadLen));
    storeLe64(lens + 8, static_cast<uint64_t>(ctLen));
    poly.update(lens, 16);
    poly.finish(tagOut);
    std::memset(polyBlock, 0, sizeof(polyBlock));
}

} // namespace

bool encryptAead(const QByteArray &key32,
                 const QByteArray &nonce12,
                 const QByteArray &aad,
                 const QByteArray &plaintext,
                 QByteArray &ciphertextOut,
                 QByteArray &tag16Out)
{
    if (key32.size() != 32 || nonce12.size() != 12) {
        return false;
    }
    ciphertextOut.resize(plaintext.size());
    if (!plaintext.isEmpty()) {
        chacha20Xor(reinterpret_cast<const uint8_t *>(key32.constData()),
                    1U,
                    reinterpret_cast<const uint8_t *>(nonce12.constData()),
                    reinterpret_cast<const uint8_t *>(plaintext.constData()),
                    reinterpret_cast<uint8_t *>(ciphertextOut.data()),
                    static_cast<size_t>(plaintext.size()));
    }
    tag16Out.resize(16);
    computeAeadTag(reinterpret_cast<const uint8_t *>(key32.constData()),
                   reinterpret_cast<const uint8_t *>(nonce12.constData()),
                   reinterpret_cast<const uint8_t *>(aad.constData()),
                   static_cast<size_t>(aad.size()),
                   reinterpret_cast<const uint8_t *>(ciphertextOut.constData()),
                   static_cast<size_t>(ciphertextOut.size()),
                   reinterpret_cast<uint8_t *>(tag16Out.data()));
    return true;
}

bool decryptAead(const QByteArray &key32,
                 const QByteArray &nonce12,
                 const QByteArray &aad,
                 const QByteArray &ciphertext,
                 const QByteArray &tag16,
                 QByteArray &plaintextOut)
{
    if (key32.size() != 32 || nonce12.size() != 12 || tag16.size() != 16) {
        return false;
    }
    uint8_t expectedTag[16];
    computeAeadTag(reinterpret_cast<const uint8_t *>(key32.constData()),
                   reinterpret_cast<const uint8_t *>(nonce12.constData()),
                   reinterpret_cast<const uint8_t *>(aad.constData()),
                   static_cast<size_t>(aad.size()),
                   reinterpret_cast<const uint8_t *>(ciphertext.constData()),
                   static_cast<size_t>(ciphertext.size()),
                   expectedTag);

    volatile uint8_t diff = 0;
    const auto *got = reinterpret_cast<const uint8_t *>(tag16.constData());
    for (int i = 0; i < 16; ++i) {
        diff |= static_cast<uint8_t>(expectedTag[i] ^ got[i]);
    }
    std::memset(expectedTag, 0, sizeof(expectedTag));
    if (diff != 0) {
        plaintextOut.clear();
        return false;
    }

    plaintextOut.resize(ciphertext.size());
    if (!ciphertext.isEmpty()) {
        chacha20Xor(reinterpret_cast<const uint8_t *>(key32.constData()),
                    1U,
                    reinterpret_cast<const uint8_t *>(nonce12.constData()),
                    reinterpret_cast<const uint8_t *>(ciphertext.constData()),
                    reinterpret_cast<uint8_t *>(plaintextOut.data()),
                    static_cast<size_t>(ciphertext.size()));
    }
    return true;
}

QByteArray randomBytes(int length)
{
    if (length <= 0) {
        return QByteArray();
    }
    QByteArray out(length, Qt::Uninitialized);
    QRandomGenerator *rng = QRandomGenerator::system();
    int i = 0;
    while (i + 4 <= length) {
        const quint32 w = rng->generate();
        std::memcpy(out.data() + i, &w, 4);
        i += 4;
    }
    if (i < length) {
        const quint32 w = rng->generate();
        std::memcpy(out.data() + i, &w, static_cast<size_t>(length - i));
    }
    return out;
}

} // namespace AutofillCrypto
} // namespace Morph

namespace {

AutofillStore *s_autofillInstance = nullptr;
const QByteArray kVaultAad("morph-autofill-vault-v1");

bool writeFileAtomic0600(const QString &path, const QByteArray &data)
{
    if (path.isEmpty()) {
        return false;
    }
    const QFileInfo fi(path);
    QDir().mkpath(fi.absolutePath());
    const QString tmpPath = path + QStringLiteral(".tmp.%1.%2")
                                       .arg(QCoreApplication::applicationPid())
                                       .arg(QUuid::createUuid().toString(QUuid::Id128));
    const QByteArray encodedTmp = QFile::encodeName(tmpPath);
    const int fd = ::open(encodedTmp.constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        return false;
    }
    ::fchmod(fd, 0600);
    qint64 written = 0;
    while (written < data.size()) {
        const ssize_t n = ::write(fd, data.constData() + written,
                                  static_cast<size_t>(data.size() - written));
        if (n <= 0) {
            ::close(fd);
            ::unlink(encodedTmp.constData());
            return false;
        }
        written += n;
    }
    ::fsync(fd);
    ::close(fd);

    const QByteArray encodedDst = QFile::encodeName(path);
    if (::rename(encodedTmp.constData(), encodedDst.constData()) != 0) {
        ::unlink(encodedTmp.constData());
        return false;
    }
    return true;
}

QString profileHashForPath(const QString &storagePath)
{
    const QFileInfo fi(storagePath);
    const QString canonDir = fi.dir().canonicalPath();
    const QString seed = (canonDir.isEmpty() ? fi.absolutePath() : canonDir)
                         + QLatin1Char('/') + fi.fileName();
    return QString::fromLatin1(
        QCryptographicHash::hash(seed.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

bool shouldTrySecretService(const QString &storagePath)
{
    if (qEnvironmentVariable("MORPH_AUTOFILL_DISABLE_KEYRING") == QLatin1String("1")) {
        return false;
    }
    if (qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS")) {
        return false;
    }
    // Keep isolated temporary/test profiles off the user's real desktop keyring.
    if (storagePath.startsWith(QStringLiteral("/tmp/"))
        || storagePath.startsWith(QStringLiteral("/var/tmp/"))) {
        return false;
    }
    return true;
}

void registerSecretServiceMetaTypes()
{
    static bool registered = false;
    if (!registered) {
        qDBusRegisterMetaType<DbusSecretStruct>();
        qDBusRegisterMetaType<StringMap>();
        qDBusRegisterMetaType<SecretMap>();
        registered = true;
    }
}

} // namespace

AutofillStore::AutofillStore(QObject *parent)
    : QObject(parent)
{
    connect(&m_peerChannel, &Morph::PeerNotifyChannel::notificationReceived,
            this, &AutofillStore::syncFromStorage);
}

AutofillStore::~AutofillStore() = default;

AutofillStore *AutofillStore::instance()
{
    if (!s_autofillInstance) {
        s_autofillInstance = new AutofillStore(QCoreApplication::instance());
    }
    return s_autofillInstance;
}

QString AutofillStore::storagePath() const
{
    return m_storagePath;
}

void AutofillStore::setStoragePath(const QString &path)
{
    const QString clean = path.trimmed();
    if (clean == m_storagePath) {
        return;
    }
    m_peerChannel.stop();
    m_storagePath = clean;
    m_lockPath.clear();
    m_cachedKey.clear();
    m_cachedKeyBackend.clear();

    if (isFileBacked()) {
        Morph::startDatabasePeerChannel(m_peerChannel,
                                        m_storagePath,
                                        QStringLiteral("af-"),
                                        &m_lockPath);
        syncFromStorage();
    } else {
        applyVault(VaultData{}, QStringLiteral("memory"));
    }
    Q_EMIT storagePathChanged();
}

int AutofillStore::credentialsCount() const
{
    return m_vault.credentials.size();
}

int AutofillStore::profilesCount() const
{
    return m_vault.profiles.size();
}

QStringList AutofillStore::neverSaveOrigins() const
{
    return m_vault.neverSaveOrigins;
}

QString AutofillStore::keyBackend() const
{
    return m_keyBackend;
}

void AutofillStore::setAutofillPasswordsEnabled(bool enabled)
{
    if (m_autofillPasswordsEnabled != enabled) {
        m_autofillPasswordsEnabled = enabled;
        Q_EMIT configChanged();
    }
}

void AutofillStore::setAutofillFormsEnabled(bool enabled)
{
    if (m_autofillFormsEnabled != enabled) {
        m_autofillFormsEnabled = enabled;
        Q_EMIT configChanged();
    }
}

void AutofillStore::setOfferSavePasswords(bool enabled)
{
    if (m_offerSavePasswords != enabled) {
        m_offerSavePasswords = enabled;
        Q_EMIT configChanged();
    }
}

QString AutofillStore::normalizeOrigin(const QUrl &url)
{
    if (!url.isValid()) {
        return QString();
    }
    const QString scheme = url.scheme().toLower();
    if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
        return QString();
    }
    const QString host = url.host().toLower();
    if (host.isEmpty()) {
        return QString();
    }
    int port = url.port(-1);
    if ((scheme == QLatin1String("http") && port == 80)
        || (scheme == QLatin1String("https") && port == 443)) {
        port = -1;
    }
    const bool isIpv6 = host.contains(QLatin1Char(':')) && !host.startsWith(QLatin1Char('['));
    const QString formattedHost = isIpv6 ? (QLatin1Char('[') + host + QLatin1Char(']')) : host;
    if (port > 0) {
        return QStringLiteral("%1://%2:%3").arg(scheme, formattedHost).arg(port);
    }
    return QStringLiteral("%1://%2").arg(scheme, formattedHost);
}

QString AutofillStore::hostFromOrigin(const QString &origin)
{
    const QUrl u(origin);
    return u.isValid() ? u.host().toLower() : QString();
}

QString AutofillStore::normalizeOriginString(const QString &rawUrl) const
{
    QString trimmed = rawUrl.trimmed();
    if (trimmed.isEmpty()) {
        return QString();
    }
    if (!trimmed.contains(QStringLiteral("://"))) {
        trimmed.prepend(QStringLiteral("https://"));
    }
    return normalizeOrigin(QUrl::fromUserInput(trimmed));
}

bool AutofillStore::isFileBacked() const
{
    return !m_storagePath.isEmpty() && m_storagePath != QLatin1String(":memory:");
}

QString AutofillStore::keyFilePath() const
{
    if (!isFileBacked()) {
        return QString();
    }
    const QFileInfo fi(m_storagePath);
    return fi.absolutePath() + QStringLiteral("/.autofill.key");
}

bool AutofillStore::readKeyFromSecretService(const QString &profileHash, QByteArray &keyOut) const
{
    registerSecretServiceMetaTypes();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()
        || !bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.secrets"))) {
        return false;
    }

    QDBusInterface defCol(QStringLiteral("org.freedesktop.secrets"),
                          QStringLiteral("/org/freedesktop/secrets/aliases/default"),
                          QStringLiteral("org.freedesktop.Secret.Collection"),
                          bus);
    defCol.setTimeout(1000);
    if (!defCol.isValid() || defCol.property("Locked").toBool()) {
        return false;
    }

    QDBusInterface svc(QStringLiteral("org.freedesktop.secrets"),
                       QStringLiteral("/org/freedesktop/secrets"),
                       QStringLiteral("org.freedesktop.Secret.Service"),
                       bus);
    svc.setTimeout(1000);
    if (!svc.isValid()) {
        return false;
    }

    QDBusMessage openReply = svc.call(QStringLiteral("OpenSession"),
                                      QStringLiteral("plain"),
                                      QVariant::fromValue(QDBusVariant(QString())));
    if (openReply.type() != QDBusMessage::ReplyMessage || openReply.arguments().size() < 2) {
        return false;
    }
    const QDBusObjectPath sessionPath = qvariant_cast<QDBusObjectPath>(openReply.arguments().at(1));
    if (sessionPath.path().isEmpty()) {
        return false;
    }

    auto closeSession = [&]() {
        QDBusInterface sess(QStringLiteral("org.freedesktop.secrets"),
                            sessionPath.path(),
                            QStringLiteral("org.freedesktop.Secret.Session"),
                            bus);
        sess.setTimeout(500);
        sess.call(QStringLiteral("Close"));
    };

    StringMap attrs;
    attrs.insert(QStringLiteral("application"), QStringLiteral("morph-browser"));
    attrs.insert(QStringLiteral("service"), QStringLiteral("morph-autofill-vault"));
    attrs.insert(QStringLiteral("profile"), profileHash);

    QDBusMessage searchReply = svc.call(QStringLiteral("SearchItems"), QVariant::fromValue(attrs));
    if (searchReply.type() != QDBusMessage::ReplyMessage || searchReply.arguments().isEmpty()) {
        closeSession();
        return false;
    }
    const auto unlocked = qdbus_cast<QList<QDBusObjectPath>>(searchReply.arguments().at(0));
    if (unlocked.isEmpty()) {
        closeSession();
        return false;
    }

    QList<QDBusObjectPath> targetItems{unlocked.first()};
    QDBusMessage secReply = svc.call(QStringLiteral("GetSecrets"),
                                     QVariant::fromValue(targetItems),
                                     QVariant::fromValue(sessionPath));
    closeSession();
    if (secReply.type() != QDBusMessage::ReplyMessage || secReply.arguments().isEmpty()) {
        return false;
    }

    const SecretMap secrets = qdbus_cast<SecretMap>(secReply.arguments().at(0));
    if (!secrets.contains(unlocked.first())) {
        return false;
    }
    const QByteArray decoded = QByteArray::fromBase64(secrets.value(unlocked.first()).value);
    if (decoded.size() != 32) {
        return false;
    }
    keyOut = decoded;
    return true;
}

bool AutofillStore::writeKeyToSecretService(const QString &profileHash, const QByteArray &key) const
{
    if (key.size() != 32) {
        return false;
    }
    registerSecretServiceMetaTypes();
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected() || !bus.interface()
        || !bus.interface()->isServiceRegistered(QStringLiteral("org.freedesktop.secrets"))) {
        return false;
    }

    QDBusInterface defCol(QStringLiteral("org.freedesktop.secrets"),
                          QStringLiteral("/org/freedesktop/secrets/aliases/default"),
                          QStringLiteral("org.freedesktop.Secret.Collection"),
                          bus);
    defCol.setTimeout(1000);
    if (!defCol.isValid() || defCol.property("Locked").toBool()) {
        return false;
    }

    QDBusInterface svc(QStringLiteral("org.freedesktop.secrets"),
                       QStringLiteral("/org/freedesktop/secrets"),
                       QStringLiteral("org.freedesktop.Secret.Service"),
                       bus);
    svc.setTimeout(1000);
    if (!svc.isValid()) {
        return false;
    }

    QDBusMessage openReply = svc.call(QStringLiteral("OpenSession"),
                                      QStringLiteral("plain"),
                                      QVariant::fromValue(QDBusVariant(QString())));
    if (openReply.type() != QDBusMessage::ReplyMessage || openReply.arguments().size() < 2) {
        return false;
    }
    const QDBusObjectPath sessionPath = qvariant_cast<QDBusObjectPath>(openReply.arguments().at(1));
    if (sessionPath.path().isEmpty()) {
        return false;
    }

    StringMap attrs;
    attrs.insert(QStringLiteral("application"), QStringLiteral("morph-browser"));
    attrs.insert(QStringLiteral("service"), QStringLiteral("morph-autofill-vault"));
    attrs.insert(QStringLiteral("profile"), profileHash);

    QVariantMap props;
    props.insert(QStringLiteral("org.freedesktop.Secret.Item.Label"),
                 QStringLiteral("Morph Browser Autofill Vault Key"));
    props.insert(QStringLiteral("org.freedesktop.Secret.Item.Attributes"),
                 QVariant::fromValue(attrs));

    DbusSecretStruct secret;
    secret.session = sessionPath;
    secret.value = key.toBase64();
    secret.contentType = QStringLiteral("text/plain");

    QDBusMessage createReply = defCol.call(QStringLiteral("CreateItem"),
                                           props,
                                           QVariant::fromValue(secret),
                                           true);
    QDBusInterface sess(QStringLiteral("org.freedesktop.secrets"),
                        sessionPath.path(),
                        QStringLiteral("org.freedesktop.Secret.Session"),
                        bus);
    sess.setTimeout(500);
    sess.call(QStringLiteral("Close"));

    if (createReply.type() != QDBusMessage::ReplyMessage || createReply.arguments().isEmpty()) {
        return false;
    }
    const QDBusObjectPath itemPath = qvariant_cast<QDBusObjectPath>(createReply.arguments().at(0));
    return !itemPath.path().isEmpty() && itemPath.path() != QLatin1String("/");
}

bool AutofillStore::readKeyFromLocalFile(QByteArray &keyOut) const
{
    const QString path = keyFilePath();
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        return false;
    }
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QByteArray raw = QByteArray::fromBase64(f.readAll().trimmed());
    if (raw.size() != 32) {
        return false;
    }
    keyOut = raw;
    return true;
}

bool AutofillStore::writeKeyToLocalFile(const QByteArray &key) const
{
    if (key.size() != 32) {
        return false;
    }
    const QString path = keyFilePath();
    if (path.isEmpty()) {
        return false;
    }
    return writeFileAtomic0600(path, key.toBase64() + '\n');
}

bool AutofillStore::ensureMasterKeyLocked(const QString &preferredBackend,
                                          QByteArray &keyOut,
                                          QString &backendOut) const
{
    if (m_cachedKey.size() == 32
        && (preferredBackend.isEmpty() || preferredBackend == m_cachedKeyBackend)) {
        keyOut = m_cachedKey;
        backendOut = m_cachedKeyBackend;
        return true;
    }

    const QString pHash = profileHashForPath(m_storagePath);
    const bool allowKeyring = shouldTrySecretService(m_storagePath);

    // If vault already specifies a backend, respect it first so we never lose access.
    if (preferredBackend == QLatin1String("secret-service") && allowKeyring) {
        if (readKeyFromSecretService(pHash, keyOut)) {
            backendOut = QStringLiteral("secret-service");
            m_cachedKey = keyOut;
            m_cachedKeyBackend = backendOut;
            return true;
        }
    }
    if (preferredBackend == QLatin1String("local-keyfile")) {
        if (readKeyFromLocalFile(keyOut)) {
            backendOut = QStringLiteral("local-keyfile");
            m_cachedKey = keyOut;
            m_cachedKeyBackend = backendOut;
            return true;
        }
    }

    // Auto-discover existing key
    if (allowKeyring && readKeyFromSecretService(pHash, keyOut)) {
        backendOut = QStringLiteral("secret-service");
        m_cachedKey = keyOut;
        m_cachedKeyBackend = backendOut;
        return true;
    }
    if (readKeyFromLocalFile(keyOut)) {
        backendOut = QStringLiteral("local-keyfile");
        m_cachedKey = keyOut;
        m_cachedKeyBackend = backendOut;
        return true;
    }

    // Generate new 256-bit key
    QByteArray freshKey = Morph::AutofillCrypto::randomBytes(32);
    if (freshKey.size() != 32) {
        return false;
    }
    if (allowKeyring && writeKeyToSecretService(pHash, freshKey)) {
        keyOut = freshKey;
        backendOut = QStringLiteral("secret-service");
        m_cachedKey = keyOut;
        m_cachedKeyBackend = backendOut;
        return true;
    }
    if (writeKeyToLocalFile(freshKey)) {
        keyOut = freshKey;
        backendOut = QStringLiteral("local-keyfile");
        m_cachedKey = keyOut;
        m_cachedKeyBackend = backendOut;
        return true;
    }
    return false;
}

bool AutofillStore::readVaultLocked(VaultData &out, QString &backendOut) const
{
    out = VaultData{};
    if (!isFileBacked() || !QFileInfo::exists(m_storagePath)) {
        backendOut = m_cachedKeyBackend.isEmpty()
                         ? (shouldTrySecretService(m_storagePath)
                                ? QStringLiteral("secret-service")
                                : QStringLiteral("local-keyfile"))
                         : m_cachedKeyBackend;
        return true;
    }

    QFile file(m_storagePath);
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const QJsonDocument envDoc = QJsonDocument::fromJson(file.readAll());
    if (!envDoc.isObject()) {
        return false;
    }
    const QJsonObject env = envDoc.object();
    if (env.value(QStringLiteral("version")).toInt() != 1
        || env.value(QStringLiteral("cipher")).toString() != QLatin1String("chacha20-poly1305")) {
        return false;
    }

    const QString keySource = env.value(QStringLiteral("keySource")).toString();
    QByteArray key;
    if (!ensureMasterKeyLocked(keySource, key, backendOut)) {
        return false;
    }

    const QByteArray nonce = QByteArray::fromBase64(env.value(QStringLiteral("nonce")).toString().toLatin1());
    const QByteArray tag = QByteArray::fromBase64(env.value(QStringLiteral("tag")).toString().toLatin1());
    const QByteArray ct = QByteArray::fromBase64(env.value(QStringLiteral("ciphertext")).toString().toLatin1());

    QByteArray plaintext;
    if (!Morph::AutofillCrypto::decryptAead(key, nonce, kVaultAad, ct, tag, plaintext)) {
        return false;
    }

    const QJsonDocument payloadDoc = QJsonDocument::fromJson(plaintext);
    if (!payloadDoc.isObject()) {
        return false;
    }
    const QJsonObject root = payloadDoc.object();

    const QJsonArray credsArr = root.value(QStringLiteral("credentials")).toArray();
    for (const QJsonValue &val : credsArr) {
        const QJsonObject o = val.toObject();
        const QString origin = normalizeOrigin(QUrl(o.value(QStringLiteral("origin")).toString()));
        const QString password = o.value(QStringLiteral("password")).toString();
        if (origin.isEmpty() || password.isEmpty()) {
            continue;
        }
        CredentialEntry e;
        e.id = o.value(QStringLiteral("id")).toString();
        if (e.id.isEmpty()) {
            e.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        e.origin = origin;
        e.host = hostFromOrigin(origin);
        e.username = o.value(QStringLiteral("username")).toString();
        e.password = password;
        e.title = o.value(QStringLiteral("title")).toString();
        e.createdAt = static_cast<qint64>(o.value(QStringLiteral("createdAt")).toDouble());
        e.updatedAt = static_cast<qint64>(o.value(QStringLiteral("updatedAt")).toDouble());
        e.lastUsedAt = static_cast<qint64>(o.value(QStringLiteral("lastUsedAt")).toDouble());
        out.credentials.append(e);
    }

    const QJsonArray profArr = root.value(QStringLiteral("profiles")).toArray();
    for (const QJsonValue &val : profArr) {
        const QJsonObject o = val.toObject();
        FormProfileEntry p;
        p.id = o.value(QStringLiteral("id")).toString();
        if (p.id.isEmpty()) {
            p.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        p.label = o.value(QStringLiteral("label")).toString();
        p.fullName = o.value(QStringLiteral("fullName")).toString();
        p.email = o.value(QStringLiteral("email")).toString();
        p.phone = o.value(QStringLiteral("phone")).toString();
        p.organization = o.value(QStringLiteral("organization")).toString();
        p.streetAddress = o.value(QStringLiteral("streetAddress")).toString();
        p.city = o.value(QStringLiteral("city")).toString();
        p.postalCode = o.value(QStringLiteral("postalCode")).toString();
        p.country = o.value(QStringLiteral("country")).toString();
        p.updatedAt = static_cast<qint64>(o.value(QStringLiteral("updatedAt")).toDouble());
        out.profiles.append(p);
    }

    const QJsonArray neverArr = root.value(QStringLiteral("neverSaveOrigins")).toArray();
    for (const QJsonValue &val : neverArr) {
        const QString norm = normalizeOrigin(QUrl(val.toString()));
        if (!norm.isEmpty() && !out.neverSaveOrigins.contains(norm)) {
            out.neverSaveOrigins.append(norm);
        }
    }

    return true;
}

bool AutofillStore::writeVaultLocked(const VaultData &data, QString &backendOut) const
{
    if (!isFileBacked()) {
        backendOut = QStringLiteral("memory");
        return true;
    }

    QByteArray key;
    if (!ensureMasterKeyLocked(m_cachedKeyBackend, key, backendOut)) {
        return false;
    }

    QJsonArray credsArr;
    for (const CredentialEntry &e : data.credentials) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), e.id);
        o.insert(QStringLiteral("origin"), e.origin);
        o.insert(QStringLiteral("username"), e.username);
        o.insert(QStringLiteral("password"), e.password);
        o.insert(QStringLiteral("title"), e.title);
        o.insert(QStringLiteral("createdAt"), static_cast<double>(e.createdAt));
        o.insert(QStringLiteral("updatedAt"), static_cast<double>(e.updatedAt));
        o.insert(QStringLiteral("lastUsedAt"), static_cast<double>(e.lastUsedAt));
        credsArr.append(o);
    }

    QJsonArray profArr;
    for (const FormProfileEntry &p : data.profiles) {
        QJsonObject o;
        o.insert(QStringLiteral("id"), p.id);
        o.insert(QStringLiteral("label"), p.label);
        o.insert(QStringLiteral("fullName"), p.fullName);
        o.insert(QStringLiteral("email"), p.email);
        o.insert(QStringLiteral("phone"), p.phone);
        o.insert(QStringLiteral("organization"), p.organization);
        o.insert(QStringLiteral("streetAddress"), p.streetAddress);
        o.insert(QStringLiteral("city"), p.city);
        o.insert(QStringLiteral("postalCode"), p.postalCode);
        o.insert(QStringLiteral("country"), p.country);
        o.insert(QStringLiteral("updatedAt"), static_cast<double>(p.updatedAt));
        profArr.append(o);
    }

    QJsonArray neverArr;
    for (const QString &origin : data.neverSaveOrigins) {
        neverArr.append(origin);
    }

    QJsonObject payload;
    payload.insert(QStringLiteral("credentials"), credsArr);
    payload.insert(QStringLiteral("profiles"), profArr);
    payload.insert(QStringLiteral("neverSaveOrigins"), neverArr);

    const QByteArray plaintext = QJsonDocument(payload).toJson(QJsonDocument::Compact);
    const QByteArray nonce = Morph::AutofillCrypto::randomBytes(12);
    QByteArray ciphertext;
    QByteArray tag;
    if (!Morph::AutofillCrypto::encryptAead(key, nonce, kVaultAad, plaintext, ciphertext, tag)) {
        return false;
    }

    QJsonObject envelope;
    envelope.insert(QStringLiteral("version"), 1);
    envelope.insert(QStringLiteral("cipher"), QStringLiteral("chacha20-poly1305"));
    envelope.insert(QStringLiteral("keySource"), backendOut);
    envelope.insert(QStringLiteral("nonce"), QString::fromLatin1(nonce.toBase64()));
    envelope.insert(QStringLiteral("tag"), QString::fromLatin1(tag.toBase64()));
    envelope.insert(QStringLiteral("ciphertext"), QString::fromLatin1(ciphertext.toBase64()));

    return writeFileAtomic0600(m_storagePath, QJsonDocument(envelope).toJson(QJsonDocument::Indented));
}

void AutofillStore::applyVault(const VaultData &data, const QString &backend)
{
    auto sameVault = [](const VaultData &a, const VaultData &b) -> bool {
        if (a.neverSaveOrigins != b.neverSaveOrigins
            || a.credentials.size() != b.credentials.size()
            || a.profiles.size() != b.profiles.size()) {
            return false;
        }
        for (int i = 0; i < a.credentials.size(); ++i) {
            const auto &x = a.credentials.at(i);
            const auto &y = b.credentials.at(i);
            if (x.id != y.id || x.origin != y.origin || x.username != y.username
                || x.password != y.password || x.title != y.title
                || x.updatedAt != y.updatedAt || x.lastUsedAt != y.lastUsedAt) {
                return false;
            }
        }
        for (int i = 0; i < a.profiles.size(); ++i) {
            const auto &x = a.profiles.at(i);
            const auto &y = b.profiles.at(i);
            if (x.id != y.id || x.label != y.label || x.fullName != y.fullName
                || x.email != y.email || x.phone != y.phone
                || x.organization != y.organization || x.streetAddress != y.streetAddress
                || x.city != y.city || x.postalCode != y.postalCode
                || x.country != y.country || x.updatedAt != y.updatedAt) {
                return false;
            }
        }
        return true;
    };

    if (m_keyBackend == backend && sameVault(m_vault, data)) {
        return;
    }
    m_vault = data;
    m_keyBackend = backend;
    Q_EMIT vaultChanged();
}

void AutofillStore::syncFromStorage()
{
    if (!isFileBacked()) {
        return;
    }
    Morph::FileLockGuard guard(m_lockPath);
    VaultData loaded;
    QString backend;
    if (readVaultLocked(loaded, backend)) {
        applyVault(loaded, backend);
    }
}

void AutofillStore::syncNow()
{
    syncFromStorage();
}

QVariantList AutofillStore::listCredentials(const QString &filter, bool includeSecrets) const
{
    const QString needle = filter.trimmed().toLower();
    QList<CredentialEntry> sorted = m_vault.credentials;
    std::sort(sorted.begin(), sorted.end(), [](const CredentialEntry &a, const CredentialEntry &b) {
        if (a.host != b.host) {
            return a.host < b.host;
        }
        return a.username.toLower() < b.username.toLower();
    });

    QVariantList out;
    for (const CredentialEntry &e : sorted) {
        if (!needle.isEmpty()
            && !e.host.contains(needle)
            && !e.origin.toLower().contains(needle)
            && !e.username.toLower().contains(needle)
            && !e.title.toLower().contains(needle)) {
            continue;
        }
        QVariantMap m;
        m.insert(QStringLiteral("id"), e.id);
        m.insert(QStringLiteral("origin"), e.origin);
        m.insert(QStringLiteral("host"), e.host);
        m.insert(QStringLiteral("username"), e.username);
        m.insert(QStringLiteral("title"), e.title);
        m.insert(QStringLiteral("createdAt"), e.createdAt);
        m.insert(QStringLiteral("updatedAt"), e.updatedAt);
        m.insert(QStringLiteral("lastUsedAt"), e.lastUsedAt);
        if (includeSecrets) {
            m.insert(QStringLiteral("password"), e.password);
        }
        out.append(m);
    }
    return out;
}

QString AutofillStore::revealPassword(const QString &id) const
{
    for (const CredentialEntry &e : m_vault.credentials) {
        if (e.id == id) {
            return e.password;
        }
    }
    return QString();
}

QVariantList AutofillStore::matchingCredentialSuggestions(const QUrl &pageUrl,
                                                          const QString &usernamePrefix) const
{
    if (!m_autofillPasswordsEnabled) {
        return QVariantList();
    }
    const QString origin = normalizeOrigin(pageUrl);
    if (origin.isEmpty()) {
        return QVariantList();
    }
    const QString prefix = usernamePrefix.trimmed().toLower();
    QList<CredentialEntry> matches;
    for (const CredentialEntry &e : m_vault.credentials) {
        if (e.origin != origin) {
            continue;
        }
        if (!prefix.isEmpty() && !e.username.toLower().contains(prefix)) {
            continue;
        }
        matches.append(e);
    }
    std::sort(matches.begin(), matches.end(), [](const CredentialEntry &a, const CredentialEntry &b) {
        if (a.lastUsedAt != b.lastUsedAt) {
            return a.lastUsedAt > b.lastUsedAt;
        }
        return a.updatedAt > b.updatedAt;
    });

    QVariantList out;
    for (const CredentialEntry &e : matches) {
        QVariantMap m;
        m.insert(QStringLiteral("kind"), QStringLiteral("credential"));
        m.insert(QStringLiteral("id"), e.id);
        m.insert(QStringLiteral("origin"), e.origin);
        m.insert(QStringLiteral("host"), e.host);
        m.insert(QStringLiteral("username"), e.username);
        m.insert(QStringLiteral("title"), e.title);
        // Never include raw password in suggestion lists.
        out.append(m);
    }
    return out;
}

QVariantMap AutofillStore::credentialForFill(const QString &id, const QUrl &pageUrl)
{
    QVariantMap result{{QStringLiteral("ok"), false}};
    if (!m_autofillPasswordsEnabled) {
        return result;
    }
    const QString origin = normalizeOrigin(pageUrl);
    if (origin.isEmpty() || id.isEmpty()) {
        return result;
    }

    auto fillFromList = [&](VaultData &vault, bool &found) -> QVariantMap {
        for (CredentialEntry &e : vault.credentials) {
            if (e.id == id && e.origin == origin) {
                e.lastUsedAt = QDateTime::currentMSecsSinceEpoch();
                found = true;
                return QVariantMap{
                    {QStringLiteral("ok"), true},
                    {QStringLiteral("id"), e.id},
                    {QStringLiteral("origin"), e.origin},
                    {QStringLiteral("username"), e.username},
                    {QStringLiteral("password"), e.password},
                };
            }
        }
        return result;
    };

    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        if (!readVaultLocked(latest, backend)) {
            latest = m_vault;
            backend = m_keyBackend;
        }
        bool found = false;
        result = fillFromList(latest, found);
        if (found) {
            writeVaultLocked(latest, backend);
            applyVault(latest, backend);
            m_peerChannel.broadcast();
        }
        return result;
    }

    bool found = false;
    result = fillFromList(m_vault, found);
    if (found) {
        Q_EMIT vaultChanged();
    }
    return result;
}

QVariantMap AutofillStore::evaluateSaveCandidate(const QUrl &pageUrl,
                                                 const QString &username,
                                                 const QString &password) const
{
    QVariantMap out{{QStringLiteral("action"), QStringLiteral("none")}};
    if (!m_offerSavePasswords || password.isEmpty()) {
        return out;
    }
    const QString origin = normalizeOrigin(pageUrl);
    if (origin.isEmpty() || m_vault.neverSaveOrigins.contains(origin)) {
        return out;
    }
    const QString cleanUser = username.trimmed();
    for (const CredentialEntry &e : m_vault.credentials) {
        if (e.origin == origin && e.username == cleanUser) {
            if (e.password == password) {
                return out; // Already saved identically
            }
            out.insert(QStringLiteral("action"), QStringLiteral("update"));
            out.insert(QStringLiteral("existingId"), e.id);
            out.insert(QStringLiteral("origin"), origin);
            out.insert(QStringLiteral("host"), hostFromOrigin(origin));
            out.insert(QStringLiteral("username"), cleanUser);
            return out;
        }
    }
    out.insert(QStringLiteral("action"), QStringLiteral("save"));
    out.insert(QStringLiteral("origin"), origin);
    out.insert(QStringLiteral("host"), hostFromOrigin(origin));
    out.insert(QStringLiteral("username"), cleanUser);
    return out;
}

QString AutofillStore::saveCredential(const QUrl &pageUrl,
                                      const QString &username,
                                      const QString &password,
                                      const QString &title)
{
    const QString origin = normalizeOrigin(pageUrl);
    if (origin.isEmpty() || password.isEmpty()) {
        return QString();
    }
    const QString cleanUser = username.trimmed();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    auto mutate = [&](VaultData &vault) -> QString {
        vault.neverSaveOrigins.removeAll(origin);
        for (CredentialEntry &e : vault.credentials) {
            if (e.origin == origin && e.username == cleanUser) {
                e.password = password;
                if (!title.trimmed().isEmpty()) {
                    e.title = title.trimmed();
                }
                e.updatedAt = now;
                return e.id;
            }
        }
        CredentialEntry entry;
        entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        entry.origin = origin;
        entry.host = hostFromOrigin(origin);
        entry.username = cleanUser;
        entry.password = password;
        entry.title = title.trimmed();
        entry.createdAt = now;
        entry.updatedAt = now;
        entry.lastUsedAt = 0;
        vault.credentials.append(entry);
        return entry.id;
    };

    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        const QString id = mutate(latest);
        if (!writeVaultLocked(latest, backend)) {
            return QString();
        }
        applyVault(latest, backend);
        m_peerChannel.broadcast();
        return id;
    }

    const QString id = mutate(m_vault);
    Q_EMIT vaultChanged();
    return id;
}

bool AutofillStore::updateCredential(const QString &id,
                                     const QUrl &pageUrl,
                                     const QString &username,
                                     const QString &password,
                                     const QString &title)
{
    const QString origin = normalizeOrigin(pageUrl);
    if (id.isEmpty() || origin.isEmpty() || password.isEmpty()) {
        return false;
    }
    const QString cleanUser = username.trimmed();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    auto mutate = [&](VaultData &vault) -> bool {
        for (CredentialEntry &e : vault.credentials) {
            if (e.id == id) {
                e.origin = origin;
                e.host = hostFromOrigin(origin);
                e.username = cleanUser;
                e.password = password;
                e.title = title.trimmed();
                e.updatedAt = now;
                return true;
            }
        }
        return false;
    };

    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        if (!mutate(latest)) {
            return false;
        }
        if (!writeVaultLocked(latest, backend)) {
            return false;
        }
        applyVault(latest, backend);
        m_peerChannel.broadcast();
        return true;
    }

    if (!mutate(m_vault)) {
        return false;
    }
    Q_EMIT vaultChanged();
    return true;
}

bool AutofillStore::removeCredential(const QString &id)
{
    if (id.isEmpty()) {
        return false;
    }

    auto mutate = [&](VaultData &vault) -> bool {
        for (int i = 0; i < vault.credentials.size(); ++i) {
            if (vault.credentials.at(i).id == id) {
                vault.credentials.removeAt(i);
                return true;
            }
        }
        return false;
    };

    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        if (!mutate(latest)) {
            return false;
        }
        if (!writeVaultLocked(latest, backend)) {
            return false;
        }
        applyVault(latest, backend);
        m_peerChannel.broadcast();
        return true;
    }

    if (!mutate(m_vault)) {
        return false;
    }
    Q_EMIT vaultChanged();
    return true;
}

void AutofillStore::clearAllCredentials()
{
    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        latest.credentials.clear();
        if (writeVaultLocked(latest, backend)) {
            applyVault(latest, backend);
            m_peerChannel.broadcast();
        }
        return;
    }
    m_vault.credentials.clear();
    Q_EMIT vaultChanged();
}

bool AutofillStore::isOriginNeverSaved(const QUrl &pageUrl) const
{
    const QString origin = normalizeOrigin(pageUrl);
    return !origin.isEmpty() && m_vault.neverSaveOrigins.contains(origin);
}

void AutofillStore::addNeverSaveOrigin(const QUrl &pageUrl)
{
    const QString origin = normalizeOrigin(pageUrl);
    if (origin.isEmpty()) {
        return;
    }
    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        if (!latest.neverSaveOrigins.contains(origin)) {
            latest.neverSaveOrigins.append(origin);
            std::sort(latest.neverSaveOrigins.begin(), latest.neverSaveOrigins.end());
            if (writeVaultLocked(latest, backend)) {
                applyVault(latest, backend);
                m_peerChannel.broadcast();
            }
        }
        return;
    }
    if (!m_vault.neverSaveOrigins.contains(origin)) {
        m_vault.neverSaveOrigins.append(origin);
        std::sort(m_vault.neverSaveOrigins.begin(), m_vault.neverSaveOrigins.end());
        Q_EMIT vaultChanged();
    }
}

bool AutofillStore::removeNeverSaveOrigin(const QString &origin)
{
    const QString clean = origin.trimmed();
    if (clean.isEmpty()) {
        return false;
    }
    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        if (latest.neverSaveOrigins.removeAll(clean) == 0) {
            return false;
        }
        if (!writeVaultLocked(latest, backend)) {
            return false;
        }
        applyVault(latest, backend);
        m_peerChannel.broadcast();
        return true;
    }
    if (m_vault.neverSaveOrigins.removeAll(clean) == 0) {
        return false;
    }
    Q_EMIT vaultChanged();
    return true;
}

QString AutofillStore::profileFieldValue(const FormProfileEntry &p, const QString &fieldType)
{
    if (fieldType == QLatin1String("fullName")) return p.fullName;
    if (fieldType == QLatin1String("email")) return p.email;
    if (fieldType == QLatin1String("phone")) return p.phone;
    if (fieldType == QLatin1String("organization")) return p.organization;
    if (fieldType == QLatin1String("streetAddress")) return p.streetAddress;
    if (fieldType == QLatin1String("city")) return p.city;
    if (fieldType == QLatin1String("postalCode")) return p.postalCode;
    if (fieldType == QLatin1String("country")) return p.country;
    return QString();
}

QVariantMap AutofillStore::profileToMap(const FormProfileEntry &p)
{
    QVariantMap m;
    m.insert(QStringLiteral("id"), p.id);
    m.insert(QStringLiteral("label"), p.label);
    m.insert(QStringLiteral("fullName"), p.fullName);
    m.insert(QStringLiteral("email"), p.email);
    m.insert(QStringLiteral("phone"), p.phone);
    m.insert(QStringLiteral("organization"), p.organization);
    m.insert(QStringLiteral("streetAddress"), p.streetAddress);
    m.insert(QStringLiteral("city"), p.city);
    m.insert(QStringLiteral("postalCode"), p.postalCode);
    m.insert(QStringLiteral("country"), p.country);
    m.insert(QStringLiteral("updatedAt"), p.updatedAt);

    QStringList parts;
    if (!p.fullName.isEmpty()) parts.append(p.fullName);
    if (!p.email.isEmpty()) parts.append(p.email);
    if (!p.phone.isEmpty()) parts.append(p.phone);
    if (!p.city.isEmpty()) parts.append(p.city);
    m.insert(QStringLiteral("summary"), parts.join(QStringLiteral(" • ")));
    return m;
}

QVariantList AutofillStore::listProfiles() const
{
    QVariantList out;
    for (const FormProfileEntry &p : m_vault.profiles) {
        out.append(profileToMap(p));
    }
    return out;
}

QVariantList AutofillStore::matchingProfileSuggestions(const QString &fieldType,
                                                       const QString &typedPrefix) const
{
    if (!m_autofillFormsEnabled || fieldType.isEmpty()) {
        return QVariantList();
    }
    const QString needle = typedPrefix.trimmed().toLower();
    QVariantList out;
    for (const FormProfileEntry &p : m_vault.profiles) {
        const QString val = profileFieldValue(p, fieldType).trimmed();
        if (val.isEmpty()) {
            continue;
        }
        if (!needle.isEmpty() && !val.toLower().contains(needle)) {
            continue;
        }
        QVariantMap m = profileToMap(p);
        m.insert(QStringLiteral("kind"), QStringLiteral("profile"));
        m.insert(QStringLiteral("fieldType"), fieldType);
        m.insert(QStringLiteral("primaryValue"), val);
        out.append(m);
    }
    return out;
}

QVariantMap AutofillStore::profileForFill(const QString &id) const
{
    if (!m_autofillFormsEnabled || id.isEmpty()) {
        return QVariantMap{{QStringLiteral("ok"), false}};
    }
    for (const FormProfileEntry &p : m_vault.profiles) {
        if (p.id == id) {
            QVariantMap m = profileToMap(p);
            m.insert(QStringLiteral("ok"), true);
            return m;
        }
    }
    return QVariantMap{{QStringLiteral("ok"), false}};
}

QString AutofillStore::saveProfile(const QVariantMap &profileData)
{
    FormProfileEntry entry;
    entry.id = profileData.value(QStringLiteral("id")).toString().trimmed();
    entry.label = profileData.value(QStringLiteral("label")).toString().trimmed();
    entry.fullName = profileData.value(QStringLiteral("fullName")).toString().trimmed();
    entry.email = profileData.value(QStringLiteral("email")).toString().trimmed();
    entry.phone = profileData.value(QStringLiteral("phone")).toString().trimmed();
    entry.organization = profileData.value(QStringLiteral("organization")).toString().trimmed();
    entry.streetAddress = profileData.value(QStringLiteral("streetAddress")).toString().trimmed();
    entry.city = profileData.value(QStringLiteral("city")).toString().trimmed();
    entry.postalCode = profileData.value(QStringLiteral("postalCode")).toString().trimmed();
    entry.country = profileData.value(QStringLiteral("country")).toString().trimmed();
    entry.updatedAt = QDateTime::currentMSecsSinceEpoch();

    if (entry.fullName.isEmpty() && entry.email.isEmpty() && entry.phone.isEmpty()
        && entry.organization.isEmpty() && entry.streetAddress.isEmpty()
        && entry.city.isEmpty() && entry.postalCode.isEmpty() && entry.country.isEmpty()) {
        return QString();
    }
    if (entry.label.isEmpty()) {
        if (!entry.fullName.isEmpty()) {
            entry.label = entry.fullName;
        } else if (!entry.email.isEmpty()) {
            entry.label = entry.email;
        } else {
            entry.label = QStringLiteral("Profile");
        }
    }

    auto mutate = [&](VaultData &vault) -> QString {
        if (!entry.id.isEmpty()) {
            for (FormProfileEntry &p : vault.profiles) {
                if (p.id == entry.id) {
                    p = entry;
                    return entry.id;
                }
            }
        }
        entry.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        vault.profiles.append(entry);
        return entry.id;
    };

    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        const QString id = mutate(latest);
        if (!writeVaultLocked(latest, backend)) {
            return QString();
        }
        applyVault(latest, backend);
        m_peerChannel.broadcast();
        return id;
    }

    const QString id = mutate(m_vault);
    Q_EMIT vaultChanged();
    return id;
}

bool AutofillStore::removeProfile(const QString &id)
{
    if (id.isEmpty()) {
        return false;
    }
    auto mutate = [&](VaultData &vault) -> bool {
        for (int i = 0; i < vault.profiles.size(); ++i) {
            if (vault.profiles.at(i).id == id) {
                vault.profiles.removeAt(i);
                return true;
            }
        }
        return false;
    };

    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        if (!mutate(latest)) {
            return false;
        }
        if (!writeVaultLocked(latest, backend)) {
            return false;
        }
        applyVault(latest, backend);
        m_peerChannel.broadcast();
        return true;
    }

    if (!mutate(m_vault)) {
        return false;
    }
    Q_EMIT vaultChanged();
    return true;
}

void AutofillStore::clearAllProfiles()
{
    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData latest;
        QString backend;
        readVaultLocked(latest, backend);
        latest.profiles.clear();
        if (writeVaultLocked(latest, backend)) {
            applyVault(latest, backend);
            m_peerChannel.broadcast();
        }
        return;
    }
    m_vault.profiles.clear();
    Q_EMIT vaultChanged();
}

void AutofillStore::clearAllData()
{
    if (isFileBacked()) {
        Morph::FileLockGuard guard(m_lockPath);
        VaultData empty;
        QString backend = m_cachedKeyBackend;
        if (writeVaultLocked(empty, backend)) {
            applyVault(empty, backend);
            m_peerChannel.broadcast();
        }
        return;
    }
    m_vault = VaultData{};
    Q_EMIT vaultChanged();
}

void AutofillStore::copySecretToClipboard(const QString &secret) const
{
    if (secret.isEmpty()) {
        return;
    }
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        cb->setText(secret);
    }
}

QString AutofillStore::autofillAppWorldScript() const
{
    return QStringLiteral(R"MORPH_AF(
(function() {
  if (window.__morphAutofillInstalled) return;
  window.__morphAutofillInstalled = true;
  if (location.protocol !== 'http:' && location.protocol !== 'https:') return;

  var nextId = 1000000;
  var cbs = {};
  var ready = false;
  var queue = [];
  var fieldSeq = 1;
  var fieldMap = Object.create(null);
  var activeFieldId = '';
  var activeEl = null;
  var pendingCandidate = null;
  var suppressFocusUntil = 0;

  var sendRaw = function(msg) {
    if (typeof qt === 'undefined' || !qt.webChannelTransport) return;
    qt.webChannelTransport.send(JSON.stringify(msg));
  };

  var invoke = function(method, args, cb) {
    if (!ready) {
      queue.push([method, args, cb]);
      return;
    }
    var id = nextId++;
    if (cb) cbs[id] = cb;
    sendRaw({ type: 6, id: id, object: 'morphAutofill', method: method, args: args });
  };

  var hookTransport = function() {
    if (typeof qt === 'undefined' || !qt.webChannelTransport) return false;
    var prevOnMsg = qt.webChannelTransport.onmessage;
    qt.webChannelTransport.onmessage = function(ev) {
      if (prevOnMsg) {
        try { prevOnMsg(ev); } catch (e) {}
      }
      try {
        var msg = JSON.parse(ev.data);
        if (msg.type === 10 && Object.prototype.hasOwnProperty.call(msg, 'id') && cbs[msg.id]) {
          var cb = cbs[msg.id];
          delete cbs[msg.id];
          cb(msg.data);
        }
      } catch (e) {}
    };
    var id = nextId++;
    cbs[id] = function() {
      sendRaw({ type: 4 });
      ready = true;
      while (queue.length) {
        var q = queue.shift();
        invoke(q[0], q[1], q[2]);
      }
    };
    sendRaw({ type: 3, id: id });
    return true;
  };

  var isVisibleInput = function(el) {
    if (!el || el.tagName !== 'INPUT') return false;
    if (el.disabled || el.readOnly) return false;
    var t = (el.type || 'text').toLowerCase();
    if (t === 'hidden' || t === 'submit' || t === 'button' || t === 'reset'
        || t === 'checkbox' || t === 'radio' || t === 'file' || t === 'image'
        || t === 'range' || t === 'color' || t === 'date' || t === 'search') {
      return false;
    }
    var st = window.getComputedStyle(el);
    if (!st || st.display === 'none' || st.visibility === 'hidden' || st.opacity === '0') {
      return false;
    }
    var r = el.getBoundingClientRect();
    return r.width > 4 && r.height > 4;
  };

  var getFieldId = function(el) {
    if (!el.__morphAfId) {
      el.__morphAfId = 'af-' + (fieldSeq++);
    }
    fieldMap[el.__morphAfId] = el;
    return el.__morphAfId;
  };

  var scopeContainer = function(el) {
    if (el && el.form) return el.form;
    var cur = el ? el.parentElement : null;
    for (var depth = 0; cur && depth < 5; ++depth) {
      if (cur.querySelectorAll && cur.querySelectorAll('input').length >= 2) {
        return cur;
      }
      cur = cur.parentElement;
    }
    return document;
  };

  var findInputsInScope = function(el) {
    var root = scopeContainer(el);
    var list = root.querySelectorAll ? root.querySelectorAll('input') : [];
    var out = [];
    for (var i = 0; i < list.length; ++i) {
      if (isVisibleInput(list[i])) out.push(list[i]);
    }
    return out;
  };

  var findAssociatedPasswordInput = function(el) {
    if (!el) return null;
    if ((el.type || '').toLowerCase() === 'password') return el;
    var inputs = findInputsInScope(el);
    for (var i = 0; i < inputs.length; ++i) {
      if ((inputs[i].type || '').toLowerCase() === 'password') {
        return inputs[i];
      }
    }
    return null;
  };

  var findAssociatedUsernameInput = function(pwEl) {
    if (!pwEl) return null;
    var inputs = findInputsInScope(pwEl);
    var pwIdx = inputs.indexOf(pwEl);
    if (pwIdx < 0) return null;
    for (var i = pwIdx - 1; i >= 0; --i) {
      var cand = inputs[i];
      var ct = (cand.type || 'text').toLowerCase();
      if (ct === 'text' || ct === 'email' || ct === 'tel') {
        return cand;
      }
    }
    return null;
  };

  var classifyInput = function(el) {
    if (!isVisibleInput(el)) return null;
    var t = (el.type || 'text').toLowerCase();
    var ac = (el.getAttribute('autocomplete') || '').toLowerCase();
    var hint = ((el.name || '') + ' ' + (el.id || '') + ' ' + (el.placeholder || '') + ' ' + ac).toLowerCase();

    if (/\b(one-time-code|otp|totp|2fa|captcha|mfa)\b/.test(hint)) {
      return null;
    }
    if (t === 'password' || ac.indexOf('current-password') >= 0 || ac.indexOf('new-password') >= 0) {
      return { category: 'credential', fieldType: 'password' };
    }
    var pwEl = findAssociatedPasswordInput(el);
    if (ac.indexOf('username') >= 0 || (pwEl && findAssociatedUsernameInput(pwEl) === el)) {
      return { category: 'credential', fieldType: 'username' };
    }
    if (t === 'email' || ac.indexOf('email') >= 0 || /(^|[^a-z])e-?mail([^a-z]|$)/.test(hint)) {
      return { category: 'profile', fieldType: 'email' };
    }
    if (t === 'tel' || ac.indexOf('tel') >= 0 || /(phone|mobile|telephone|\btel\b)/.test(hint)) {
      return { category: 'profile', fieldType: 'phone' };
    }
    if (ac.indexOf('postal-code') >= 0 || /(postal|zip[-_]?code|\bzip\b)/.test(hint)) {
      return { category: 'profile', fieldType: 'postalCode' };
    }
    if (ac.indexOf('address-level2') >= 0 || /\b(city|town)\b/.test(hint)) {
      return { category: 'profile', fieldType: 'city' };
    }
    if (ac.indexOf('country') >= 0 || /\bcountry\b/.test(hint)) {
      return { category: 'profile', fieldType: 'country' };
    }
    if (ac.indexOf('street-address') >= 0 || ac.indexOf('address-line') >= 0 || /(street|address)/.test(hint)) {
      return { category: 'profile', fieldType: 'streetAddress' };
    }
    if (ac.indexOf('organization') >= 0 || /(company|organization|\borg\b)/.test(hint)) {
      return { category: 'profile', fieldType: 'organization' };
    }
    if (ac === 'name' || ac.indexOf('given-name') >= 0 || ac.indexOf('family-name') >= 0
        || /(full[-_ ]?name|your[-_ ]?name|^name$|\bfio\b)/.test(hint)) {
      return { category: 'profile', fieldType: 'fullName' };
    }
    return null;
  };

  var nativeSetter = Object.getOwnPropertyDescriptor(window.HTMLInputElement.prototype, 'value');
  var setInputValue = function(el, value) {
    if (!el) return;
    try {
      if (nativeSetter && nativeSetter.set) {
        nativeSetter.set.call(el, value);
      } else {
        el.value = value;
      }
      el.dispatchEvent(new Event('input', { bubbles: true, cancelable: true }));
      el.dispatchEvent(new Event('change', { bubbles: true, cancelable: true }));
    } catch (e) {}
  };

  var requestSuggestionsFor = function(el) {
    if (!el || Date.now() < suppressFocusUntil) return;
    var cls = classifyInput(el);
    if (!cls) {
      if (activeFieldId) {
        activeFieldId = '';
        activeEl = null;
        invoke('hideSuggestions', []);
      }
      return;
    }
    var fid = getFieldId(el);
    activeFieldId = fid;
    activeEl = el;
    var r = el.getBoundingClientRect();
    var payload = {
      origin: location.origin,
      url: location.href,
      fieldId: fid,
      category: cls.category,
      fieldType: cls.fieldType,
      typedValue: (cls.fieldType === 'password') ? '' : (el.value || ''),
      rectX: r.left,
      rectY: r.top,
      rectW: r.width,
      rectH: r.height
    };
    invoke('requestSuggestions', [JSON.stringify(payload)]);
  };

  var recordPasswordCandidate = function(pwEl) {
    if (!pwEl || !isVisibleInput(pwEl)) return;
    var pwd = pwEl.value || '';
    if (!pwd) return;
    var userEl = findAssociatedUsernameInput(pwEl);
    var userVal = userEl ? (userEl.value || '').trim() : '';
    pendingCandidate = {
      origin: location.origin,
      url: location.href,
      title: document.title || '',
      username: userVal,
      password: pwd,
      ts: Date.now()
    };
  };

  var flushSaveCandidate = function(scopeEl) {
    if (scopeEl) {
      var inputs = scopeEl.querySelectorAll ? scopeEl.querySelectorAll('input[type="password"]') : [];
      for (var i = 0; i < inputs.length; ++i) {
        if (inputs[i].value) {
          recordPasswordCandidate(inputs[i]);
          break;
        }
      }
    }
    if (!pendingCandidate || !pendingCandidate.password) return;
    var cand = pendingCandidate;
    pendingCandidate = null;
    invoke('submitCredentialCandidate', [JSON.stringify(cand)]);
  };

  window.__morphAutofillApplyCredential = function(fieldId, username, password) {
    var el = fieldMap[fieldId] || activeEl || document.activeElement;
    if (!el || el.tagName !== 'INPUT') return false;
    suppressFocusUntil = Date.now() + 300;
    var pwEl = findAssociatedPasswordInput(el);
    var userEl = pwEl ? findAssociatedUsernameInput(pwEl) : el;
    if (userEl && username !== undefined && username !== null) {
      setInputValue(userEl, username);
    }
    if (pwEl && password !== undefined && password !== null) {
      setInputValue(pwEl, password);
    } else if (!pwEl && el && username !== undefined && username !== null) {
      setInputValue(el, username);
    }
    pendingCandidate = null;
    return true;
  };

  window.__morphAutofillApplyProfile = function(fieldId, fieldsObj) {
    var el = fieldMap[fieldId] || activeEl || document.activeElement;
    if (!el || el.tagName !== 'INPUT' || !fieldsObj) return false;
    suppressFocusUntil = Date.now() + 300;
    var inputs = findInputsInScope(el);
    var filled = 0;
    for (var i = 0; i < inputs.length; ++i) {
      var inp = inputs[i];
      var cls = classifyInput(inp);
      if (!cls || cls.category !== 'profile') continue;
      var val = fieldsObj[cls.fieldType];
      if (val && typeof val === 'string' && val.length > 0) {
        if (inp === el || !inp.value) {
          setInputValue(inp, val);
          filled++;
        }
      }
    }
    return filled > 0;
  };

  document.addEventListener('focusin', function(ev) {
    var t = ev.target;
    if (t && t.tagName === 'INPUT') {
      requestSuggestionsFor(t);
    }
  }, true);

  document.addEventListener('click', function(ev) {
    var t = ev.target;
    if (t && t.tagName === 'INPUT') {
      requestSuggestionsFor(t);
      return;
    }
    // Detect SPA submit button click inside a container with a password field
    var btn = t && t.closest ? t.closest('button, input[type="submit"], [role="button"]') : null;
    if (btn) {
      var root = btn.form || (btn.closest ? btn.closest('form') : null) || scopeContainer(btn);
      if (root) {
        var pw = root.querySelector ? root.querySelector('input[type="password"]') : null;
        if (pw && pw.value) {
          recordPasswordCandidate(pw);
          setTimeout(function() { flushSaveCandidate(null); }, 120);
        }
      }
    }
  }, true);

  document.addEventListener('input', function(ev) {
    var t = ev.target;
    if (!t || t.tagName !== 'INPUT') return;
    if ((t.type || '').toLowerCase() === 'password') {
      recordPasswordCandidate(t);
    }
    if (t === activeEl) {
      requestSuggestionsFor(t);
    }
  }, true);

  document.addEventListener('keydown', function(ev) {
    if (ev.key === 'Escape' && activeFieldId) {
      activeFieldId = '';
      invoke('hideSuggestions', []);
      return;
    }
    if (ev.key === 'Enter' && ev.target && ev.target.tagName === 'INPUT') {
      var pw = findAssociatedPasswordInput(ev.target);
      if (pw && pw.value) {
        recordPasswordCandidate(pw);
        setTimeout(function() { flushSaveCandidate(null); }, 120);
      }
    }
  }, true);

  document.addEventListener('submit', function(ev) {
    flushSaveCandidate(ev.target);
  }, true);

  document.addEventListener('focusout', function() {
    setTimeout(function() {
      var ae = document.activeElement;
      if (!ae || ae.tagName !== 'INPUT' || !classifyInput(ae)) {
        if (activeFieldId) {
          activeFieldId = '';
          activeEl = null;
          invoke('hideSuggestions', []);
        }
      }
    }, 180);
  }, true);

  window.addEventListener('scroll', function() {
    if (activeFieldId) {
      activeFieldId = '';
      invoke('hideSuggestions', []);
    }
  }, true);

  window.addEventListener('pagehide', function() {
    flushSaveCandidate(null);
  });

  if (!hookTransport()) {
    var tries = 0;
    var timer = setInterval(function() {
      if (hookTransport() || ++tries > 50) {
        clearInterval(timer);
      }
    }, 25);
  }
})();
)MORPH_AF");
}
