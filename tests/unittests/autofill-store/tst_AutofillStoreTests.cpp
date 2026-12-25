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

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>
#include <QtTest/QSignalSpy>
#include <QtTest/QTest>

#include <sys/stat.h>

class AutofillStoreTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        qputenv("MORPH_AUTOFILL_DISABLE_KEYRING", "1");
    }

    void testRfc8439ChaCha20Poly1305Vector()
    {
        // RFC 8439 Section 2.8.2 official AEAD test vector
        const QByteArray key = QByteArray::fromHex(
            "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f");
        const QByteArray nonce = QByteArray::fromHex("070000004041424344454647");
        const QByteArray aad = QByteArray::fromHex("50515253c0c1c2c3c4c5c6c7");
        const QByteArray plaintext(
            "Ladies and Gentlemen of the class of '99: "
            "If I could offer you only one tip for the future, sunscreen would be it.");
        const QByteArray expectedCt = QByteArray::fromHex(
            "d31a8d34648e60db7b86afbc53ef7ec2"
            "a4aded51296e08fea9e2b5a736ee62d6"
            "3dbea45e8ca9671282fafb69da92728b"
            "1a71de0a9e060b2905d6a5b67ecd3b36"
            "92ddbd7f2d778b8c9803aee328091b58"
            "fab324e4fad675945585808b4831d7bc"
            "3ff4def08e4b7a9de576d26586cec64b"
            "6116");
        const QByteArray expectedTag = QByteArray::fromHex("1ae10b594f09e26a7e902ecbd0600691");

        QByteArray ct;
        QByteArray tag;
        QVERIFY(Morph::AutofillCrypto::encryptAead(key, nonce, aad, plaintext, ct, tag));
        QCOMPARE(ct, expectedCt);
        QCOMPARE(tag, expectedTag);

        QByteArray decrypted;
        QVERIFY(Morph::AutofillCrypto::decryptAead(key, nonce, aad, ct, tag, decrypted));
        QCOMPARE(decrypted, plaintext);

        // Tampering with ciphertext, tag, nonce, or AAD must fail authentication
        QByteArray badCt = ct;
        badCt[0] = static_cast<char>(badCt[0] ^ 0x01);
        QVERIFY(!Morph::AutofillCrypto::decryptAead(key, nonce, aad, badCt, tag, decrypted));
        QVERIFY(decrypted.isEmpty());

        QByteArray badTag = tag;
        badTag[15] = static_cast<char>(badTag[15] ^ 0x80);
        QVERIFY(!Morph::AutofillCrypto::decryptAead(key, nonce, aad, ct, badTag, decrypted));

        QByteArray badAad = aad;
        badAad[0] = static_cast<char>(badAad[0] ^ 0x04);
        QVERIFY(!Morph::AutofillCrypto::decryptAead(key, nonce, badAad, ct, tag, decrypted));
    }

    void testOriginNormalizationAndStrictIsolation()
    {
        QCOMPARE(AutofillStore::normalizeOrigin(QUrl(QStringLiteral("https://Example.COM:443/login?a=1#frag"))),
                 QStringLiteral("https://example.com"));
        QCOMPARE(AutofillStore::normalizeOrigin(QUrl(QStringLiteral("http://localhost:8080/signin"))),
                 QStringLiteral("http://localhost:8080"));
        QCOMPARE(AutofillStore::normalizeOrigin(QUrl(QStringLiteral("http://example.com:80/a"))),
                 QStringLiteral("http://example.com"));
        QCOMPARE(AutofillStore::normalizeOrigin(QUrl(QStringLiteral("file:///etc/passwd"))),
                 QString());
        QCOMPARE(AutofillStore::normalizeOrigin(QUrl(QStringLiteral("javascript:alert(1)"))),
                 QString());

        AutofillStore store;
        store.setStoragePath(QStringLiteral(":memory:"));
        const QString id = store.saveCredential(
            QUrl(QStringLiteral("https://bank.example/login")),
            QStringLiteral("alice"),
            QStringLiteral("S3cr3t!Pass"),
            QStringLiteral("Bank Login"));
        QVERIFY(!id.isEmpty());

        // Matching suggestions strictly match scheme + host + port and NEVER expose password
        const QVariantList okSugg = store.matchingCredentialSuggestions(QUrl(QStringLiteral("https://bank.example/account")));
        QCOMPARE(okSugg.size(), 1);
        QCOMPARE(okSugg.first().toMap().value(QStringLiteral("username")).toString(), QStringLiteral("alice"));
        QVERIFY(!okSugg.first().toMap().contains(QStringLiteral("password")));

        QVERIFY(store.matchingCredentialSuggestions(QUrl(QStringLiteral("http://bank.example/login"))).isEmpty());
        QVERIFY(store.matchingCredentialSuggestions(QUrl(QStringLiteral("https://evil.example/login"))).isEmpty());
        QVERIFY(store.matchingCredentialSuggestions(QUrl(QStringLiteral("https://bank.example:8443/login"))).isEmpty());

        // credentialForFill enforces origin check
        QVERIFY(!store.credentialForFill(id, QUrl(QStringLiteral("https://evil.example/"))).value(QStringLiteral("ok")).toBool());
        QVERIFY(!store.credentialForFill(id, QUrl(QStringLiteral("http://bank.example/"))).value(QStringLiteral("ok")).toBool());

        const QVariantMap fill = store.credentialForFill(id, QUrl(QStringLiteral("https://bank.example/signin")));
        QVERIFY(fill.value(QStringLiteral("ok")).toBool());
        QCOMPARE(fill.value(QStringLiteral("username")).toString(), QStringLiteral("alice"));
        QCOMPARE(fill.value(QStringLiteral("password")).toString(), QStringLiteral("S3cr3t!Pass"));
    }

    void testEncryptedAtRestAndPermissions()
    {
        QTemporaryDir tmpDir(QStringLiteral("/tmp/mbaf-ut-XXXXXX"));
        QVERIFY(tmpDir.isValid());
        const QString vaultPath = tmpDir.filePath(QStringLiteral("autofill-vault.json"));

        AutofillStore writer;
        writer.setStoragePath(vaultPath);
        const QString credId = writer.saveCredential(
            QUrl(QStringLiteral("https://vault.test/login")),
            QStringLiteral("topsecret_user_991"),
            QStringLiteral("UltraSecretPassword!7742"),
            QStringLiteral("Vault Test"));
        QVERIFY(!credId.isEmpty());

        const QString profId = writer.saveProfile(QVariantMap{
            {QStringLiteral("label"), QStringLiteral("Home")},
            {QStringLiteral("fullName"), QStringLiteral("Ivan Petrov")},
            {QStringLiteral("email"), QStringLiteral("ivan.petrov@vault.test")},
            {QStringLiteral("phone"), QStringLiteral("+79991234567")},
            {QStringLiteral("streetAddress"), QStringLiteral("Lenina 42")},
            {QStringLiteral("city"), QStringLiteral("Moscow")},
            {QStringLiteral("postalCode"), QStringLiteral("101000")},
            {QStringLiteral("country"), QStringLiteral("Russia")},
        });
        QVERIFY(!profId.isEmpty());

        // Verify strict 0600 permissions on vault and keyfile
        struct stat stVault{};
        QCOMPARE(::stat(QFile::encodeName(vaultPath).constData(), &stVault), 0);
        QCOMPARE(static_cast<int>(stVault.st_mode & 0777), 0600);

        const QString keyPath = tmpDir.filePath(QStringLiteral(".autofill.key"));
        struct stat stKey{};
        QCOMPARE(::stat(QFile::encodeName(keyPath).constData(), &stKey), 0);
        QCOMPARE(static_cast<int>(stKey.st_mode & 0777), 0600);

        // Verify ZERO plaintext leakage in raw vault file
        QFile rawFile(vaultPath);
        QVERIFY(rawFile.open(QIODevice::ReadOnly));
        const QByteArray rawBytes = rawFile.readAll();
        QVERIFY(rawBytes.contains("chacha20-poly1305"));
        QVERIFY(!rawBytes.contains("topsecret_user_991"));
        QVERIFY(!rawBytes.contains("UltraSecretPassword!7742"));
        QVERIFY(!rawBytes.contains("ivan.petrov@vault.test"));
        QVERIFY(!rawBytes.contains("Lenina 42"));

        // Verify fresh reader decrypts everything cleanly
        AutofillStore reader;
        reader.setStoragePath(vaultPath);
        QCOMPARE(reader.credentialsCount(), 1);
        QCOMPARE(reader.profilesCount(), 1);
        QCOMPARE(reader.revealPassword(credId), QStringLiteral("UltraSecretPassword!7742"));
        const QVariantMap prof = reader.profileForFill(profId);
        QVERIFY(prof.value(QStringLiteral("ok")).toBool());
        QCOMPARE(prof.value(QStringLiteral("fullName")).toString(), QStringLiteral("Ivan Petrov"));
        QCOMPARE(prof.value(QStringLiteral("email")).toString(), QStringLiteral("ivan.petrov@vault.test"));
    }

    void testSaveCandidateEvaluationAndNeverSave()
    {
        AutofillStore store;
        store.setStoragePath(QStringLiteral(":memory:"));
        const QUrl loginUrl(QStringLiteral("https://app.example/login"));

        // Brand-new credential -> "save"
        QVariantMap ev = store.evaluateSaveCandidate(loginUrl, QStringLiteral("bob"), QStringLiteral("pass1"));
        QCOMPARE(ev.value(QStringLiteral("action")).toString(), QStringLiteral("save"));

        const QString id = store.saveCredential(loginUrl, QStringLiteral("bob"), QStringLiteral("pass1"));
        QVERIFY(!id.isEmpty());

        // Same password -> "none"
        ev = store.evaluateSaveCandidate(loginUrl, QStringLiteral("bob"), QStringLiteral("pass1"));
        QCOMPARE(ev.value(QStringLiteral("action")).toString(), QStringLiteral("none"));

        // Changed password -> "update"
        ev = store.evaluateSaveCandidate(loginUrl, QStringLiteral("bob"), QStringLiteral("pass2"));
        QCOMPARE(ev.value(QStringLiteral("action")).toString(), QStringLiteral("update"));
        QCOMPARE(ev.value(QStringLiteral("existingId")).toString(), id);

        // Save updated password -> upserts in place
        const QString id2 = store.saveCredential(loginUrl, QStringLiteral("bob"), QStringLiteral("pass2"));
        QCOMPARE(id2, id);
        QCOMPARE(store.credentialsCount(), 1);
        QCOMPARE(store.revealPassword(id), QStringLiteral("pass2"));

        // Never-save origin suppresses prompts
        const QUrl blockedUrl(QStringLiteral("https://nosave.example/signin"));
        store.addNeverSaveOrigin(blockedUrl);
        QVERIFY(store.isOriginNeverSaved(blockedUrl));
        ev = store.evaluateSaveCandidate(blockedUrl, QStringLiteral("bob"), QStringLiteral("pw"));
        QCOMPARE(ev.value(QStringLiteral("action")).toString(), QStringLiteral("none"));

        // Removing from never-save re-enables prompts
        QVERIFY(store.removeNeverSaveOrigin(QStringLiteral("https://nosave.example")));
        ev = store.evaluateSaveCandidate(blockedUrl, QStringLiteral("bob"), QStringLiteral("pw"));
        QCOMPARE(ev.value(QStringLiteral("action")).toString(), QStringLiteral("save"));
    }

    void testCrossInstancePeerSync()
    {
        QTemporaryDir tmpDir(QStringLiteral("/tmp/mbaf-sync-XXXXXX"));
        QVERIFY(tmpDir.isValid());
        const QString vaultPath = tmpDir.filePath(QStringLiteral("autofill-vault.json"));

        AutofillStore storeA;
        AutofillStore storeB;
        storeA.setStoragePath(vaultPath);
        storeB.setStoragePath(vaultPath);

        QSignalSpy spyB(&storeB, &AutofillStore::vaultChanged);
        const QString credId = storeA.saveCredential(
            QUrl(QStringLiteral("https://sync.example/login")),
            QStringLiteral("syncuser"),
            QStringLiteral("SyncPass#1"));
        QVERIFY(!credId.isEmpty());

        QVERIFY(spyB.wait(2000));
        QCOMPARE(storeB.credentialsCount(), 1);
        QCOMPARE(storeB.revealPassword(credId), QStringLiteral("SyncPass#1"));

        spyB.clear();
        QVERIFY(storeA.removeCredential(credId));
        QVERIFY(spyB.wait(2000));
        QCOMPARE(storeB.credentialsCount(), 0);
    }
};

QTEST_MAIN(AutofillStoreTests)
#include "tst_AutofillStoreTests.moc"
