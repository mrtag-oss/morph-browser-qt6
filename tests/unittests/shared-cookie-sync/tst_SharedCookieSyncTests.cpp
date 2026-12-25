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

#include "shared-cookie-sync.h"

#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QNetworkCookie>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <QtTest/QtTest>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineQuick/QQuickWebEngineProfile>
#include <QtWebEngineQuick/QtWebEngineQuick>

namespace
{

constexpr qint64 kWindowsToUnixEpochSecs = 11644473600LL;

struct ProfileBundle
{
    QObject *root = nullptr;
    QQuickWebEngineProfile *profile = nullptr;
    QObject *view = nullptr;
};

ProfileBundle createWebProfileAndView(QQmlEngine &engine,
                                      const QString &storageName,
                                      const QString &dataDir,
                                      const QString &cacheDir,
                                      bool offTheRecord = false)
{
    QQmlComponent comp(&engine);
    const QByteArray otrLine = offTheRecord ? QByteArray("    offTheRecord: true\n")
                                            : QByteArray("    offTheRecord: false\n"
                                                         "    storageName: '" + storageName.toUtf8() + "'\n"
                                                         "    persistentStoragePath: '" + dataDir.toUtf8() + "'\n"
                                                         "    cachePath: '" + cacheDir.toUtf8() + "'\n"
                                                         "    persistentCookiesPolicy: WebEngineProfile.ForcePersistentCookies\n");
    const QByteArray qml = QByteArray(
        "import QtQuick\nimport QtWebEngine\n"
        "Item {\n"
        "  property alias prof: p\n"
        "  property alias view: v\n"
        "  WebEngineProfile {\n"
        "    id: p\n")
        + otrLine + QByteArray(
        "  }\n"
        "  WebEngineView { id: v; profile: p; url: 'about:blank' }\n"
        "}\n");
    comp.setData(qml, QUrl(QStringLiteral("inline_%1.qml").arg(storageName)));
    ProfileBundle bundle;
    bundle.root = comp.create();
    if (bundle.root) {
        bundle.profile = bundle.root->property("prof").value<QQuickWebEngineProfile *>();
        bundle.view = bundle.root->property("view").value<QObject *>();
    }
    return bundle;
}

} // namespace

class SharedCookieSyncTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (qEnvironmentVariableIsEmpty("QTWEBENGINEPROCESS_PATH")
            && QFileInfo::exists(QStringLiteral("/home/user/Qt/6.12.1/gcc_64/libexec/QtWebEngineProcess"))) {
            qputenv("QTWEBENGINEPROCESS_PATH", "/home/user/Qt/6.12.1/gcc_64/libexec/QtWebEngineProcess");
        }
        if (qEnvironmentVariableIsEmpty("QTWEBENGINE_RESOURCES_PATH")
            && QFileInfo::exists(QStringLiteral("/home/user/Qt/6.12.1/gcc_64/resources"))) {
            qputenv("QTWEBENGINE_RESOURCES_PATH", "/home/user/Qt/6.12.1/gcc_64/resources");
        }
        if (qEnvironmentVariableIsEmpty("QML2_IMPORT_PATH")
            && QFileInfo::exists(QStringLiteral("/home/user/Qt/6.12.1/gcc_64/qml"))) {
            qputenv("QML2_IMPORT_PATH", "/home/user/Qt/6.12.1/gcc_64/qml");
        }
    }

    void testPrepareCookieForStore()
    {
        // Host-only cookie
        Morph::SharedCookieRecord hostRec;
        hostRec.name = "sid";
        hostRec.value = "abc";
        hostRec.domain = "127.0.0.1";
        hostRec.path = "/app";
        hostRec.httpOnly = true;
        auto [hostCookie, hostOrigin] = Morph::prepareCookieForStore(hostRec);
        QVERIFY(hostCookie.domain().isEmpty());
        QCOMPARE(hostOrigin, QUrl(QStringLiteral("http://127.0.0.1/")));
        QCOMPARE(hostCookie.path(), QStringLiteral("/app"));
        QVERIFY(hostCookie.isHttpOnly());

        // Domain cookie with leading dot + Secure + SameSite::None
        Morph::SharedCookieRecord domRec;
        domRec.name = "pref";
        domRec.value = "dark";
        domRec.domain = ".Example.COM";
        domRec.path = "/";
        domRec.secure = true;
        domRec.sameSite = static_cast<int>(QNetworkCookie::SameSite::None);
        auto [domCookie, domOrigin] = Morph::prepareCookieForStore(domRec);
        QCOMPARE(domCookie.domain(), QStringLiteral(".example.com"));
        QCOMPARE(domOrigin, QUrl(QStringLiteral("https://example.com/")));
        QCOMPARE(domCookie.sameSitePolicy(), QNetworkCookie::SameSite::None);

        // __Host- cookie must keep empty domain and https origin
        Morph::SharedCookieRecord hostPrefixRec;
        hostPrefixRec.name = "__Host-token";
        hostPrefixRec.value = "xyz";
        hostPrefixRec.domain = "accounts.example.com";
        hostPrefixRec.path = "/";
        hostPrefixRec.secure = true;
        hostPrefixRec.httpOnly = true;
        auto [hpCookie, hpOrigin] = Morph::prepareCookieForStore(hostPrefixRec);
        QVERIFY(hpCookie.domain().isEmpty());
        QCOMPARE(hpOrigin, QUrl(QStringLiteral("https://accounts.example.com/")));
        QVERIFY(hpCookie.isSecure());

        // IPv6 host-only cookie
        Morph::SharedCookieRecord v6Rec;
        v6Rec.name = "v6";
        v6Rec.value = "1";
        v6Rec.domain = "[::1]";
        auto [v6Cookie, v6Origin] = Morph::prepareCookieForStore(v6Rec);
        QVERIFY(v6Cookie.domain().isEmpty());
        QCOMPARE(v6Origin.host(), QStringLiteral("::1"));

        // Non-secure SameSite::None normalized to Default
        Morph::SharedCookieRecord insecureNone;
        insecureNone.name = "n";
        insecureNone.value = "v";
        insecureNone.domain = "example.com";
        insecureNone.secure = false;
        insecureNone.sameSite = static_cast<int>(QNetworkCookie::SameSite::None);
        auto [inCookie, inOrigin] = Morph::prepareCookieForStore(insecureNone);
        QCOMPARE(inCookie.sameSitePolicy(), QNetworkCookie::SameSite::Default);
        QCOMPARE(inOrigin, QUrl(QStringLiteral("http://example.com/")));
    }

    void testReadSeedCookiesFromChromiumDb()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dbPath = dir.path() + QStringLiteral("/Cookies");
        const qint64 nowSecs = 1790000000LL;
        const qint64 futureMicros = (nowSecs + 3600 + kWindowsToUnixEpochSecs) * 1000000LL;
        const qint64 pastMicros = (nowSecs - 60 + kWindowsToUnixEpochSecs) * 1000000LL;

        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("test_seed_write"));
            db.setDatabaseName(dbPath);
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(
                "CREATE TABLE cookies("
                "host_key TEXT, top_frame_site_key TEXT, name TEXT, value TEXT, "
                "encrypted_value BLOB, path TEXT, expires_utc INTEGER, "
                "is_secure INTEGER, is_httponly INTEGER, has_expires INTEGER, samesite INTEGER)"));

            // 1. Valid persistent cookie
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES('.yt.test', '', 'auth', 'tok1', X'', '/', %1, 1, 1, 1, 1)")
                               .arg(futureMicros)));
            // 2. Valid session cookie
            QVERIFY(q.exec(
                "INSERT INTO cookies VALUES('127.0.0.1', '', 'sess', 'sval', X'', '/app', 0, 0, 0, 0, -1)"));
            // 3. Expired cookie -> skipped
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES('.yt.test', '', 'old', 'gone', X'', '/', %1, 0, 0, 1, 1)")
                               .arg(pastMicros)));
            // 4. Third-party partitioned cookie -> skipped
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES('.yt.test', 'https://top.test', 'part', 'pv', X'', '/', %1, 1, 0, 1, 0)")
                               .arg(futureMicros)));
            // 5. First-party partitioned cookie -> kept cleanly
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES('.vepurovk.xyz', 'https://vepurovk.xyz', 'cf_clearance', 'cfv', X'', '/', %1, 1, 1, 1, 0)")
                               .arg(futureMicros)));
            // 6. Encrypted cookie -> skipped
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES('.yt.test', '', 'enc', '', X'763130', '/', %1, 1, 0, 1, 0)")
                               .arg(futureMicros)));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("test_seed_write"));

        const QList<Morph::SharedCookieRecord> seeds =
            Morph::readSeedCookiesFromChromiumDb(dbPath, nowSecs);
        QCOMPARE(seeds.size(), 3);

        QCOMPARE(seeds[0].domain, QStringLiteral(".yt.test"));
        QCOMPARE(seeds[0].name, QByteArray("auth"));
        QCOMPARE(seeds[0].value, QByteArray("tok1"));
        QVERIFY(seeds[0].secure);
        QVERIFY(seeds[0].httpOnly);
        QVERIFY(!seeds[0].session);
        QCOMPARE(seeds[0].expiresSecs, nowSecs + 3600);
        QCOMPARE(seeds[0].sameSite, static_cast<int>(QNetworkCookie::SameSite::Lax));

        QCOMPARE(seeds[1].domain, QStringLiteral("127.0.0.1"));
        QCOMPARE(seeds[1].name, QByteArray("sess"));
        QCOMPARE(seeds[1].path, QStringLiteral("/app"));
        QVERIFY(seeds[1].session);
        QCOMPARE(seeds[1].sameSite, static_cast<int>(QNetworkCookie::SameSite::Default));

        QCOMPARE(seeds[2].domain, QStringLiteral(".vepurovk.xyz"));
        QCOMPARE(seeds[2].name, QByteArray("cf_clearance"));
        QCOMPARE(seeds[2].value, QByteArray("cfv"));
    }

    void testSelfHealingIncompleteSecondaryDb()
    {
        QTemporaryDir baseDir;
        QVERIFY(baseDir.isValid());
        const QString p1Data = baseDir.path();
        const QString p2Data = baseDir.path() + QStringLiteral("/window-profiles/win-2");
        QDir().mkpath(p2Data);

        const qint64 futureMicros = (QDateTime::currentSecsSinceEpoch() + 86400 + kWindowsToUnixEpochSecs) * 1000000LL;
        {
            QSqlDatabase db1 = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("heal_seed1"));
            db1.setDatabaseName(p1Data + QStringLiteral("/Cookies"));
            QVERIFY(db1.open());
            QSqlQuery q(db1);
            QVERIFY(q.exec(
                "CREATE TABLE cookies("
                "creation_utc INTEGER, host_key TEXT, top_frame_site_key TEXT, name TEXT, value TEXT, "
                "encrypted_value BLOB, path TEXT, expires_utc INTEGER, "
                "is_secure INTEGER, is_httponly INTEGER, last_access_utc INTEGER, "
                "has_expires INTEGER, is_persistent INTEGER, priority INTEGER, samesite INTEGER, "
                "source_scheme INTEGER, source_port INTEGER, last_update_utc INTEGER, "
                "source_type INTEGER, has_cross_site_ancestor INTEGER)"));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES(0, '127.0.0.1', '', 'healed_ck', 'val77', X'', '/', %1, 0, 1, 0, 1, 1, 1, 2, 1, 80, 0, 0, 0)")
                               .arg(futureMicros)));
            db1.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("heal_seed1"));

        // Seed win-2 with ONLY a stale cookie and pre-existing cookie-state-win-2.json claiming revision=1
        {
            QSqlDatabase db2 = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("heal_seed2"));
            db2.setDatabaseName(p2Data + QStringLiteral("/Cookies"));
            QVERIFY(db2.open());
            QSqlQuery q(db2);
            QVERIFY(q.exec(
                "CREATE TABLE cookies("
                "creation_utc INTEGER, host_key TEXT, top_frame_site_key TEXT, name TEXT, value TEXT, "
                "encrypted_value BLOB, path TEXT, expires_utc INTEGER, "
                "is_secure INTEGER, is_httponly INTEGER, last_access_utc INTEGER, "
                "has_expires INTEGER, is_persistent INTEGER, priority INTEGER, samesite INTEGER, "
                "source_scheme INTEGER, source_port INTEGER, last_update_utc INTEGER, "
                "source_type INTEGER, has_cross_site_ancestor INTEGER)"));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES(0, '127.0.0.1', '', 'stale_old', 'gone99', X'', '/', %1, 0, 0, 0, 1, 1, 1, 0, 1, 80, 0, 0, 0)")
                               .arg(futureMicros)));
            db2.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("heal_seed2"));

        QFile stateFile(baseDir.path() + QStringLiteral("/window-profiles/cookie-state-win-2.json"));
        QVERIFY(stateFile.open(QIODevice::WriteOnly));
        stateFile.write(R"({"generation":1,"revision":1})");
        stateFile.close();

        QList<QByteArray> seenHeaders;
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, [&]() {
            auto *sock = srv.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, [&, sock]() {
                seenHeaders.append(sock->readAll());
                sock->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK");
                sock->disconnectFromHost();
            });
        });
        const QString url = QStringLiteral("http://127.0.0.1:%1/heal").arg(srv.serverPort());

        QQmlEngine engine;
        ProfileBundle b2 = createWebProfileAndView(engine, QStringLiteral("HealWin2"), p2Data, baseDir.path() + "/c2");
        QVERIFY(b2.profile && b2.view);

        Morph::SharedCookieSync sync2;
        QVERIFY(sync2.attachProfile(b2.profile, p1Data, 2));

        b2.view->setProperty("url", QUrl(url));
        QTRY_VERIFY_WITH_TIMEOUT(!seenHeaders.isEmpty(), 4000);
        const QByteArray hdr = seenHeaders.last();
        QVERIFY2(hdr.contains("healed_ck=val77"), hdr.constData());
        QVERIFY2(!hdr.contains("stale_old=gone99"), hdr.constData());
    }

    void testEndToEndProfileCookieCloneSync()
    {
        QTemporaryDir baseDir;
        QVERIFY(baseDir.isValid());
        const QString p1Data = baseDir.path();
        const QString p2Data = baseDir.path() + QStringLiteral("/window-profiles/win-2");
        QDir().mkpath(p2Data);

        // Pre-populate Slot 1 SQLite Cookies DB with an existing logged-in cookie before sync starts
        const qint64 futureMicros = (QDateTime::currentSecsSinceEpoch() + 86400 + kWindowsToUnixEpochSecs) * 1000000LL;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("test_e2e_seed"));
            db.setDatabaseName(p1Data + QStringLiteral("/Cookies"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(
                "CREATE TABLE cookies("
                "creation_utc INTEGER, host_key TEXT, top_frame_site_key TEXT, name TEXT, value TEXT, "
                "encrypted_value BLOB, path TEXT, expires_utc INTEGER, "
                "is_secure INTEGER, is_httponly INTEGER, last_access_utc INTEGER, "
                "has_expires INTEGER, is_persistent INTEGER, priority INTEGER, samesite INTEGER, "
                "source_scheme INTEGER, source_port INTEGER, last_update_utc INTEGER, "
                "source_type INTEGER, has_cross_site_ancestor INTEGER)"));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES(0, '127.0.0.1', '', 'preexisting', 'yes42', X'', '/', %1, 0, 1, 0, 1, 1, 1, 1, 1, 80, 0, 0, 0)")
                               .arg(futureMicros)));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("test_e2e_seed"));

        QList<QByteArray> receivedRequests;
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, [&]() {
            auto *sock = srv.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, [&, sock]() {
                const QByteArray req = sock->readAll();
                receivedRequests.append(req);
                if (req.startsWith("GET /login1 ")) {
                    sock->write("HTTP/1.1 200 OK\r\nSet-Cookie: win1=alpha; Path=/; HttpOnly\r\nContent-Length: 2\r\n\r\nOK");
                } else if (req.startsWith("GET /login2 ")) {
                    sock->write("HTTP/1.1 200 OK\r\nSet-Cookie: win2=beta; Path=/; Max-Age=3600\r\nContent-Length: 2\r\n\r\nOK");
                } else if (req.startsWith("GET /logout1 ")) {
                    sock->write("HTTP/1.1 200 OK\r\nSet-Cookie: win1=; Path=/; Max-Age=0\r\nContent-Length: 2\r\n\r\nOK");
                } else {
                    sock->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK");
                }
                sock->disconnectFromHost();
            });
        });
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(srv.serverPort());

        QQmlEngine engine;
        ProfileBundle b1 = createWebProfileAndView(engine, QStringLiteral("Default"), p1Data, baseDir.path() + "/c1");
        ProfileBundle b2 = createWebProfileAndView(engine, QStringLiteral("DefaultWin2"), p2Data, baseDir.path() + "/c2");
        QVERIFY(b1.profile && b2.profile);

        Morph::SharedCookieSync sync1;
        Morph::SharedCookieSync sync2;
        QVERIFY(sync1.attachProfile(b1.profile, p1Data, 1));
        QVERIFY(sync2.attachProfile(b2.profile, p1Data, 2));

        auto waitForRequestContaining = [&](const QByteArray &path, const QByteArray &expectedCookie, const QByteArray &forbiddenCookie = QByteArray()) {
            receivedRequests.clear();
            return [&](QObject *view) -> bool {
                view->setProperty("url", QUrl(baseUrl + QString::fromLatin1(path)));
                QElapsedTimer t;
                t.start();
                while (t.elapsed() < 4000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
                    for (const QByteArray &req : receivedRequests) {
                        if (req.contains("GET " + path + " ")) {
                            const bool hasExpected = expectedCookie.isEmpty() || req.contains(expectedCookie);
                            const bool hasForbidden = !forbiddenCookie.isEmpty() && req.contains(forbiddenCookie);
                            return hasExpected && !hasForbidden;
                        }
                    }
                }
                return false;
            };
        };

        // 1. Pre-existing cookie migrated from Slot 1 DB must arrive in Slot 2's VERY FIRST HTTP request!
        QVERIFY(waitForRequestContaining("/check_seed", "preexisting=yes42")(b2.view));

        // 2. Live HTTP Set-Cookie in Slot 1 -> cloned to Slot 2
        b1.view->setProperty("url", QUrl(baseUrl + "/login1"));
        QTRY_VERIFY_WITH_TIMEOUT(receivedRequests.size() >= 1, 4000);
        QTest::qWait(250);
        QVERIFY(waitForRequestContaining("/check_from_2", "win1=alpha")(b2.view));

        // 3. Live HTTP Set-Cookie in Slot 2 -> cloned back to Slot 1
        b2.view->setProperty("url", QUrl(baseUrl + "/login2"));
        QTRY_VERIFY_WITH_TIMEOUT(receivedRequests.size() >= 1, 4000);
        QTest::qWait(250);
        QVERIFY(waitForRequestContaining("/check_from_1", "win2=beta")(b1.view));

        // 4. Live Max-Age=0 deletion in Slot 1 -> deleted in Slot 2
        b1.view->setProperty("url", QUrl(baseUrl + "/logout1"));
        QTRY_VERIFY_WITH_TIMEOUT(receivedRequests.size() >= 1, 4000);
        QTest::qWait(250);
        QVERIFY(waitForRequestContaining("/check_del_2", "win2=beta", "win1=alpha")(b2.view));

        // 5. Clear all shared cookies in Slot 1 -> cleared in Slot 2 too
        sync1.clearAllSharedCookies();
        QTest::qWait(250);
        QVERIFY(waitForRequestContaining("/check_cleared_2", "", "win2=beta")(b2.view));
        QVERIFY(waitForRequestContaining("/check_cleared_1", "", "preexisting=yes42")(b1.view));
    }

    void testIncognitoSessionCookieSyncAndCleanup()
    {
        QTemporaryDir baseDir;
        QTemporaryDir runtimeDir;
        QVERIFY(baseDir.isValid());
        QVERIFY(runtimeDir.isValid());
        const QByteArray prevRuntime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", runtimeDir.path().toUtf8());
        auto restoreEnv = qScopeGuard([&]() {
            if (prevRuntime.isEmpty()) {
                qunsetenv("XDG_RUNTIME_DIR");
            } else {
                qputenv("XDG_RUNTIME_DIR", prevRuntime);
            }
        });

        const QString pData = baseDir.path();
        const QString incDir = Morph::sharedIncognitoRuntimeDir(pData);
        // Simulate stale debris left behind after an unclean crash (unlocked file)
        QVERIFY(QDir().mkpath(incDir + QStringLiteral("/locks")));
        {
            QFile staleData(incDir + QStringLiteral("/shared-cookies.json"));
            QVERIFY(staleData.open(QIODevice::WriteOnly));
            staleData.write("{\"generation\":99}");
            QFile staleLock(incDir + QStringLiteral("/locks/p-999999.lock"));
            QVERIFY(staleLock.open(QIODevice::WriteOnly));
            staleLock.write("999999\n");
        }

        // Seed normal session DB with a cookie that MUST NEVER enter incognito
        const qint64 futureMicros = (QDateTime::currentSecsSinceEpoch() + 86400 + kWindowsToUnixEpochSecs) * 1000000LL;
        {
            QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("inc_seed_normal"));
            db.setDatabaseName(pData + QStringLiteral("/Cookies"));
            QVERIFY(db.open());
            QSqlQuery q(db);
            QVERIFY(q.exec(
                "CREATE TABLE cookies("
                "creation_utc INTEGER, host_key TEXT, top_frame_site_key TEXT, name TEXT, value TEXT, "
                "encrypted_value BLOB, path TEXT, expires_utc INTEGER, "
                "is_secure INTEGER, is_httponly INTEGER, last_access_utc INTEGER, "
                "has_expires INTEGER, is_persistent INTEGER, priority INTEGER, samesite INTEGER, "
                "source_scheme INTEGER, source_port INTEGER, last_update_utc INTEGER, "
                "source_type INTEGER, has_cross_site_ancestor INTEGER)"));
            QVERIFY(q.exec(QStringLiteral(
                "INSERT INTO cookies VALUES(0, '127.0.0.1', '', 'normal_only', 'leak_no', X'', '/', %1, 0, 1, 0, 1, 1, 1, 2, 1, 80, 0, 0, 0)")
                               .arg(futureMicros)));
            db.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("inc_seed_normal"));

        Morph::IncognitoSessionGuard guard;
        QVERIFY(guard.acquire(pData));
        // Stale unlocked debris from dead crash must be wiped automatically on first acquire
        QVERIFY(!QFileInfo::exists(incDir + QStringLiteral("/shared-cookies.json")));

        QList<QByteArray> receivedRequests;
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, [&]() {
            auto *sock = srv.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, [&, sock]() {
                const QByteArray req = sock->readAll();
                receivedRequests.append(req);
                if (req.startsWith("GET /inc_login1 ")) {
                    sock->write("HTTP/1.1 200 OK\r\nSet-Cookie: inc_a=one; Path=/; HttpOnly\r\nContent-Length: 2\r\n\r\nOK");
                } else if (req.startsWith("GET /inc_login2 ")) {
                    sock->write("HTTP/1.1 200 OK\r\nSet-Cookie: inc_b=two; Path=/\r\nContent-Length: 2\r\n\r\nOK");
                } else {
                    sock->write("HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nOK");
                }
                sock->disconnectFromHost();
            });
        });
        const QString baseUrl = QStringLiteral("http://127.0.0.1:%1").arg(srv.serverPort());

        QQmlEngine engine;
        ProfileBundle inc1 = createWebProfileAndView(engine, QStringLiteral("Inc1"), QString(), QString(), true);
        ProfileBundle inc2 = createWebProfileAndView(engine, QStringLiteral("Inc2"), QString(), QString(), true);
        QVERIFY(inc1.profile && inc2.profile);
        QVERIFY(inc1.profile->isOffTheRecord() && inc2.profile->isOffTheRecord());

        Morph::SharedCookieSync sync1;
        Morph::SharedCookieSync sync2;
        QVERIFY(sync1.attachProfile(inc1.profile, pData, 2));
        QVERIFY(sync2.attachProfile(inc2.profile, pData, 3));

        // Never creates files in window-profiles/
        QVERIFY(!QFileInfo::exists(Morph::sharedProfilesDir(pData)));

        auto waitForRequestCookie = [&](QObject *view, const QByteArray &path, const QByteArray &expectedCookie, const QByteArray &forbiddenCookie = QByteArray()) -> bool {
            QElapsedTimer t;
            t.start();
            while (t.elapsed() < 4000) {
                receivedRequests.clear();
                view->setProperty("url", QUrl(baseUrl + QString::fromLatin1(path)));
                QElapsedTimer reqWait;
                reqWait.start();
                while (reqWait.elapsed() < 1000) {
                    QCoreApplication::processEvents(QEventLoop::AllEvents, 25);
                    for (const QByteArray &req : std::as_const(receivedRequests)) {
                        if (req.contains("GET " + path + " ")) {
                            const bool hasExpected = expectedCookie.isEmpty() || req.contains(expectedCookie);
                            const bool hasForbidden = !forbiddenCookie.isEmpty() && req.contains(forbiddenCookie);
                            if (hasExpected && !hasForbidden) {
                                return true;
                            }
                            break;
                        }
                    }
                }
                QTest::qWait(80);
            }
            return false;
        };

        inc1.view->setProperty("url", QUrl(baseUrl + QStringLiteral("/inc_login1")));
        QTRY_VERIFY_WITH_TIMEOUT(receivedRequests.size() >= 1, 4000);
        QVERIFY(waitForRequestCookie(inc2.view, "/check_from_inc2", "inc_a=one", "normal_only"));

        receivedRequests.clear();
        inc2.view->setProperty("url", QUrl(baseUrl + QStringLiteral("/inc_login2")));
        QTRY_VERIFY_WITH_TIMEOUT(receivedRequests.size() >= 1, 4000);
        QVERIFY(waitForRequestCookie(inc1.view, "/check_from_inc1", "inc_b=two"));

        // Clear all incognito cookies in inc1 -> cleared in inc2 cleanly
        sync1.clearAllSharedCookies();
        QVERIFY(waitForRequestCookie(inc2.view, "/check_inc_cleared", "", "inc_b=two"));

        sync1.detachProfile();
        sync2.detachProfile();
        QVERIFY(guard.release());
        QVERIFY(!QFileInfo::exists(incDir));
    }
};

int main(int argc, char *argv[])
{
    qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    SharedCookieSyncTests tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_SharedCookieSyncTests.moc"
