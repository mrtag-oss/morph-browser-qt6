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

#include "shared-localstorage-sync.h"

#include <QtCore/QDir>
#include <QtCore/QScopeGuard>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtTest/QtTest>
#include <QtWebEngineQuick/QQuickWebEngineProfile>
#include <QtWebEngineQuick/QtWebEngineQuick>

class TestLsBridge : public QObject
{
    Q_OBJECT
public:
    explicit TestLsBridge(Morph::SharedLocalStorageSync *sync, QObject *parent = nullptr)
        : QObject(parent), m_sync(sync)
    {
    }

    Q_INVOKABLE QString syncOriginSnapshot(const QString &origin,
                                           const QString &snapshotJson,
                                           bool wasPreloaded)
    {
        return m_sync ? m_sync->syncOriginSnapshot(origin, snapshotJson, wasPreloaded)
                      : QStringLiteral("{}");
    }

    Q_INVOKABLE void commitOriginDelta(const QString &origin,
                                       const QString &upsertsJson,
                                       const QString &deletedKeysJson)
    {
        if (m_sync) {
            m_sync->commitOriginDelta(origin, upsertsJson, deletedKeysJson);
        }
    }

private:
    Morph::SharedLocalStorageSync *m_sync = nullptr;
};

class SharedLocalStorageSyncTests : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir m_rtDir;

    static QString evalExpr(QObject *root, const QString &expr)
    {
        const int beforeSeq = root->property("evalSeq").toInt();
        QMetaObject::invokeMethod(root, "evalJs", Q_ARG(QVariant, expr));
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 5000) {
            if (root->property("evalSeq").toInt() != beforeSeq) {
                return root->property("lastEval").toString();
            }
            QTest::qWait(15);
        }
        return QStringLiteral("__EVAL_TIMEOUT__");
    }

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
        QVERIFY(m_rtDir.isValid());
        qputenv("XDG_RUNTIME_DIR", m_rtDir.path().toUtf8());
    }

    void testNormalizedHttpOrigin()
    {
        QCOMPARE(Morph::normalizedHttpOrigin(QUrl(QStringLiteral("https://GitHub.COM:443/user/repo?a=1"))),
                 QStringLiteral("https://github.com"));
        QCOMPARE(Morph::normalizedHttpOrigin(QUrl(QStringLiteral("http://127.0.0.1:8080/login"))),
                 QStringLiteral("http://127.0.0.1:8080"));
        QCOMPARE(Morph::normalizedHttpOrigin(QUrl(QStringLiteral("http://127.0.0.1:80/login"))),
                 QStringLiteral("http://127.0.0.1"));
        QCOMPARE(Morph::normalizedHttpOrigin(QUrl(QStringLiteral("http://[::1]:8000/test"))),
                 QStringLiteral("http://[::1]:8000"));
        QVERIFY(Morph::normalizedHttpOrigin(QUrl(QStringLiteral("file:///tmp/a.html"))).isEmpty());
        QVERIFY(Morph::normalizedHttpOrigin(QUrl(QStringLiteral("about:blank"))).isEmpty());
    }

    void testReadSeedLocalStorageFromLevelDb()
    {
        QTemporaryDir seedDir;
        QVERIFY(seedDir.isValid());

        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, [&]() {
            auto *sock = srv.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, [sock]() {
                sock->readAll();
                sock->write(
                    "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n\r\n"
                    "<!doctype html><html><head><script>"
                    "localStorage.setItem('seed_user', 'alice');"
                    "localStorage.setItem('seed_unicode', 'privet_\\u043c\\u0438\\u0440');"
                    "</script></head><body>Seed</body></html>");
                sock->disconnectFromHost();
            });
        });

        const QUrl seedUrl(QStringLiteral("http://127.0.0.1:%1/ls_seed").arg(srv.serverPort()));
        const QString expectedOrigin = Morph::normalizedHttpOrigin(seedUrl);
        QVERIFY(!expectedOrigin.isEmpty());

        {
            QQmlEngine engine;
            QQmlComponent comp(&engine);
            const QByteArray qml = QByteArray(
                "import QtQuick\nimport QtWebEngine\n"
                "Item {\n"
                "  property string lastEval: ''\n"
                "  property int evalSeq: 0\n"
                "  function evalJs(expr) {\n"
                "    v.runJavaScript(expr, function(r) {\n"
                "      lastEval = (r === undefined || r === null) ? '' : String(r);\n"
                "      evalSeq += 1;\n"
                "    });\n"
                "  }\n"
                "  property alias prof: p\n"
                "  property alias view: v\n"
                "  WebEngineProfile {\n"
                "    id: p\n"
                "    storageName: 'LsLevelDbSeedTest'\n"
                "    offTheRecord: false\n"
                "    persistentStoragePath: '") + seedDir.path().toUtf8() + "'\n"
                "    cachePath: '" + (seedDir.path() + QStringLiteral("/cache")).toUtf8() + "'\n"
                "  }\n"
                "  WebEngineView {\n"
                "    id: v\n"
                "    profile: p\n"
                "  }\n"
                "}\n";
            comp.setData(qml, QUrl(QStringLiteral("ls_leveldb_seed.qml")));
            QObject *root = comp.create();
            QVERIFY2(root, qPrintable(comp.errorString()));
            QObject *view = root->property("view").value<QObject *>();
            QVERIFY(view);
            view->setProperty("url", seedUrl);
            QTRY_COMPARE_WITH_TIMEOUT(evalExpr(root, QStringLiteral("localStorage.getItem('seed_user') || ''")),
                                      QStringLiteral("alice"),
                                      5000);
            QTRY_COMPARE_WITH_TIMEOUT(evalExpr(root, QStringLiteral("localStorage.getItem('seed_unicode') || ''")),
                                      QStringLiteral("privet_\u043c\u0438\u0440"),
                                      5000);
            delete root;
            QCoreApplication::processEvents();
            QTest::qWait(300);
        }

        const QString levelDbDir = seedDir.path() + QStringLiteral("/Local Storage/leveldb");
        QHash<QString, QHash<QString, QString>> seeded;
        QTRY_VERIFY_WITH_TIMEOUT(([&]() {
            seeded = Morph::readSeedLocalStorageFromLevelDb(levelDbDir);
            return seeded.contains(expectedOrigin)
                   && seeded.value(expectedOrigin).value(QStringLiteral("seed_user")) == QLatin1String("alice");
        }()), 5000);

        QCOMPARE(seeded.value(expectedOrigin).value(QStringLiteral("seed_user")), QStringLiteral("alice"));
        QCOMPARE(seeded.value(expectedOrigin).value(QStringLiteral("seed_unicode")), QStringLiteral("privet_\u043c\u0438\u0440"));
    }

    void testEndToEndPreloadAndLiveSync()
    {
        QTemporaryDir baseDir;
        QVERIFY(baseDir.isValid());
        const QString p1Data = baseDir.path();
        const QString p2Data = baseDir.path() + QStringLiteral("/window-profiles/win-2");
        QDir().mkpath(p2Data);

        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, [&]() {
            auto *sock = srv.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, [sock]() {
                const QByteArray req = sock->readAll();
                if (req.startsWith("GET /seed1 ")) {
                    sock->write(
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n"
                        "<!doctype html><html><head><script>"
                        "localStorage.setItem('auth_token', 'tok_slot1');"
                        "localStorage.setItem('pref', 'compact');"
                        "</script></head><body>S1</body></html>");
                } else {
                    sock->write(
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n"
                        "<!doctype html><html><head><script>"
                        "window.__headTok = localStorage.getItem('auth_token');"
                        "window.__headPref = localStorage.getItem('pref');"
                        "</script></head><body>P2</body></html>");
                }
                sock->disconnectFromHost();
            });
        });

        const QUrl seedUrl(QStringLiteral("http://127.0.0.1:%1/seed1").arg(srv.serverPort()));
        const QUrl checkUrl(QStringLiteral("http://127.0.0.1:%1/check").arg(srv.serverPort()));

        Morph::SharedLocalStorageSync sync1;
        Morph::SharedLocalStorageSync sync2;
        TestLsBridge bridge1(&sync1);
        TestLsBridge bridge2(&sync2);

        QQmlEngine engine;
        engine.rootContext()->setContextProperty("bridge1", &bridge1);
        engine.rootContext()->setContextProperty("bridge2", &bridge2);
        engine.rootContext()->setContextProperty("hookJs", Morph::SharedLocalStorageSync::mainWorldHookScriptSource());
        engine.rootContext()->setContextProperty("bridgeJs", Morph::SharedLocalStorageSync::appWorldBridgeScriptSource());

        auto mkSide = [&](const QString &storageName, const QString &dataDir, const QString &cacheDir,
                          const QString &bridgeProp) -> QObject * {
            QQmlComponent comp(&engine);
            const QByteArray qml = QByteArray(
                "import QtQuick\nimport QtWebEngine\nimport QtWebChannel\n"
                "Item {\n"
                "  property alias prof: p\n"
                "  property alias view: v\n"
                "  property string lastEval: ''\n"
                "  property int evalSeq: 0\n"
                "  function evalJs(expr) {\n"
                "    v.runJavaScript(expr, function(r) {\n"
                "      lastEval = (r === undefined || r === null) ? '' : String(r);\n"
                "      evalSeq += 1;\n"
                "    });\n"
                "  }\n"
                "  function runMainJs(code) {\n"
                "    v.runJavaScript(code);\n"
                "  }\n"
                "  WebEngineProfile {\n"
                "    id: p\n"
                "    storageName: '") + storageName.toUtf8() + "'\n"
                "    offTheRecord: false\n"
                "    persistentStoragePath: '" + dataDir.toUtf8() + "'\n"
                "    cachePath: '" + cacheDir.toUtf8() + "'\n"
                "    Component.onCompleted: {\n"
                "      var s1 = WebEngine.script();\n"
                "      s1.injectionPoint = WebEngineScript.DocumentCreation;\n"
                "      s1.worldId = WebEngineScript.MainWorld;\n"
                "      s1.sourceCode = hookJs;\n"
                "      p.userScripts.insert(s1);\n"
                "      var s2 = WebEngine.script();\n"
                "      s2.injectionPoint = WebEngineScript.DocumentCreation;\n"
                "      s2.worldId = WebEngineScript.ApplicationWorld;\n"
                "      s2.sourceCode = bridgeJs;\n"
                "      p.userScripts.insert(s2);\n"
                "    }\n"
                "  }\n"
                "  WebChannel {\n"
                "    id: ch\n"
                "    registeredObjects: [proxy]\n"
                "  }\n"
                "  QtObject {\n"
                "    id: proxy\n"
                "    WebChannel.id: 'morphLs'\n"
                "    function syncOriginSnapshot(o, s, wp) { return " + bridgeProp.toUtf8() + ".syncOriginSnapshot(o, s, wp); }\n"
                "    function commitOriginDelta(o, u, d) { " + bridgeProp.toUtf8() + ".commitOriginDelta(o, u, d); }\n"
                "  }\n"
                "  WebEngineView {\n"
                "    id: v\n"
                "    profile: p\n"
                "    webChannel: ch\n"
                "    webChannelWorld: WebEngineScript.ApplicationWorld\n"
                "    property var preloadScript: null\n"
                "    function setPreload(code) {\n"
                "      if (preloadScript && v.userScripts.contains(preloadScript)) v.userScripts.remove(preloadScript);\n"
                "      preloadScript = null;\n"
                "      if (!code) return;\n"
                "      var s = WebEngine.script();\n"
                "      s.injectionPoint = WebEngineScript.DocumentCreation;\n"
                "      s.worldId = WebEngineScript.ApplicationWorld;\n"
                "      s.sourceCode = code;\n"
                "      preloadScript = s;\n"
                "      v.userScripts.insert(s);\n"
                "    }\n"
                "    function applyRemote(u, d, fc) {\n"
                "      v.runJavaScript(\"if(window.__morphLsApplyRemote)window.__morphLsApplyRemote(\" + JSON.stringify(u) + \",\" + JSON.stringify(d) + \",\" + !!fc + \");\", WebEngineScript.ApplicationWorld);\n"
                "    }\n"
                "  }\n"
                "}\n";
            comp.setData(qml, QUrl(QStringLiteral("ls_%1.qml").arg(storageName)));
            QObject *root = comp.create();
            if (!root) {
                qWarning() << "QML component error:" << comp.errorString();
            }
            return root;
        };

        QObject *r1 = mkSide(QStringLiteral("LsP1"), p1Data, baseDir.path() + QStringLiteral("/c1"), QStringLiteral("bridge1"));
        QObject *r2 = mkSide(QStringLiteral("LsP2"), p2Data, baseDir.path() + QStringLiteral("/c2"), QStringLiteral("bridge2"));
        QVERIFY(r1 && r2);
        auto *p1 = r1->property("prof").value<QQuickWebEngineProfile *>();
        auto *v1 = r1->property("view").value<QObject *>();
        auto *p2 = r2->property("prof").value<QQuickWebEngineProfile *>();
        auto *v2 = r2->property("view").value<QObject *>();
        QVERIFY(p1 && v1 && p2 && v2);

        QVERIFY(sync1.attachProfile(p1, p1Data, 1));
        QVERIFY(sync2.attachProfile(p2, p1Data, 2));

        connect(&sync1, &Morph::SharedLocalStorageSync::originChanged, v1,
                [v1](const QString &, const QString &u, const QString &d, bool fc) {
                    QMetaObject::invokeMethod(v1, "applyRemote",
                                              Q_ARG(QVariant, u),
                                              Q_ARG(QVariant, d),
                                              Q_ARG(QVariant, fc));
                });
        connect(&sync2, &Morph::SharedLocalStorageSync::originChanged, v2,
                [v2](const QString &, const QString &u, const QString &d, bool fc) {
                    QMetaObject::invokeMethod(v2, "applyRemote",
                                              Q_ARG(QVariant, u),
                                              Q_ARG(QVariant, d),
                                              Q_ARG(QVariant, fc));
                });

        // 1. Load /seed1 in Slot 1 -> populates auth_token & pref -> wait for shared-localstorage sync to Slot 2
        v1->setProperty("url", seedUrl);
        QTRY_VERIFY_WITH_TIMEOUT(sync1.buildPreloadScriptForUrl(checkUrl).contains(QStringLiteral("tok_slot1")), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(sync2.buildPreloadScriptForUrl(checkUrl).contains(QStringLiteral("tok_slot1")), 5000);

        // 2. Preload into Slot 2 BEFORE loading /check -> <head><script> must read both synchronously!
        const QString preload2 = sync2.buildPreloadScriptForUrl(checkUrl);
        QVERIFY(preload2.contains(QStringLiteral("tok_slot1")));
        QMetaObject::invokeMethod(v2, "setPreload", Q_ARG(QVariant, preload2));
        v2->setProperty("url", checkUrl);

        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r2, QStringLiteral("String(window.__headTok)")),
                                  QStringLiteral("tok_slot1"),
                                  5000);
        QCOMPARE(evalExpr(r2, QStringLiteral("String(window.__headPref)")), QStringLiteral("compact"));

        // 3. Live delta Slot 1 -> Slot 2 (setItem + removeItem)
        QMetaObject::invokeMethod(r1, "runMainJs",
                                  Q_ARG(QVariant, QStringLiteral("localStorage.setItem('live_k', 'from_win1'); localStorage.removeItem('pref');")));
        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r2, QStringLiteral("String(localStorage.getItem('live_k'))")),
                                  QStringLiteral("from_win1"),
                                  5000);
        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r2, QStringLiteral("localStorage.getItem('pref') === null ? 'NULL' : 'PRESENT'")),
                                  QStringLiteral("NULL"),
                                  5000);

        // 4. Live delta Slot 2 -> Slot 1
        QMetaObject::invokeMethod(r2, "runMainJs",
                                  Q_ARG(QVariant, QStringLiteral("localStorage.setItem('reply_k', 'from_win2');")));
        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r1, QStringLiteral("String(localStorage.getItem('reply_k'))")),
                                  QStringLiteral("from_win2"),
                                  5000);

        // 5. Clear all shared localStorage -> clears live pages and preload cache
        sync1.clearAllSharedLocalStorage();
        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r2, QStringLiteral("String(localStorage.length)")),
                                  QStringLiteral("0"),
                                  5000);
        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r1, QStringLiteral("String(localStorage.length)")),
                                  QStringLiteral("0"),
                                  5000);
        QTRY_VERIFY_WITH_TIMEOUT(!sync2.buildPreloadScriptForUrl(checkUrl).contains(QStringLiteral("tok_slot1")), 5000);

        delete r2;
        delete r1;
        QCoreApplication::processEvents();
    }

    void testIncognitoLocalStorageSyncAndDetachReset()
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
        QTcpServer srv;
        QVERIFY(srv.listen(QHostAddress::LocalHost, 0));
        connect(&srv, &QTcpServer::newConnection, [&]() {
            auto *sock = srv.nextPendingConnection();
            connect(sock, &QTcpSocket::readyRead, [sock]() {
                const QByteArray req = sock->readAll();
                if (req.startsWith("GET /inc_seed ")) {
                    sock->write(
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n"
                        "<!doctype html><html><head><script>"
                        "localStorage.setItem('inc_key', 'secret_v1');"
                        "</script></head><body>I1</body></html>");
                } else {
                    sock->write(
                        "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n\r\n"
                        "<!doctype html><html><head><script>"
                        "window.__headInc = localStorage.getItem('inc_key');"
                        "</script></head><body>I2</body></html>");
                }
                sock->disconnectFromHost();
            });
        });

        const QUrl seedUrl(QStringLiteral("http://127.0.0.1:%1/inc_seed").arg(srv.serverPort()));
        const QUrl checkUrl(QStringLiteral("http://127.0.0.1:%1/inc_check").arg(srv.serverPort()));

        Morph::IncognitoSessionGuard guard;
        QVERIFY(guard.acquire(pData));

        Morph::SharedLocalStorageSync sync1;
        Morph::SharedLocalStorageSync sync2;
        TestLsBridge bridge1(&sync1);
        TestLsBridge bridge2(&sync2);

        QQmlEngine engine;
        engine.rootContext()->setContextProperty("bridge1", &bridge1);
        engine.rootContext()->setContextProperty("bridge2", &bridge2);
        engine.rootContext()->setContextProperty("hookJs", Morph::SharedLocalStorageSync::mainWorldHookScriptSource());
        engine.rootContext()->setContextProperty("bridgeJs", Morph::SharedLocalStorageSync::appWorldBridgeScriptSource());

        auto mkOtr = [&](const QString &bridgeProp) -> QObject * {
            QQmlComponent comp(&engine);
            const QByteArray qml = QByteArray(
                "import QtQuick\nimport QtWebEngine\nimport QtWebChannel\n"
                "Item {\n"
                "  property alias prof: p\n"
                "  property alias view: v\n"
                "  property string lastEval: ''\n"
                "  property int evalSeq: 0\n"
                "  function evalJs(expr) {\n"
                "    v.runJavaScript(expr, function(r) {\n"
                "      lastEval = (r === undefined || r === null) ? '' : String(r);\n"
                "      evalSeq += 1;\n"
                "    });\n"
                "  }\n"
                "  function runMainJs(code) { v.runJavaScript(code); }\n"
                "  WebEngineProfile {\n"
                "    id: p\n"
                "    offTheRecord: true\n"
                "    Component.onCompleted: {\n"
                "      var s1 = WebEngine.script();\n"
                "      s1.injectionPoint = WebEngineScript.DocumentCreation;\n"
                "      s1.worldId = WebEngineScript.MainWorld;\n"
                "      s1.sourceCode = hookJs;\n"
                "      p.userScripts.insert(s1);\n"
                "      var s2 = WebEngine.script();\n"
                "      s2.injectionPoint = WebEngineScript.DocumentCreation;\n"
                "      s2.worldId = WebEngineScript.ApplicationWorld;\n"
                "      s2.sourceCode = bridgeJs;\n"
                "      p.userScripts.insert(s2);\n"
                "    }\n"
                "  }\n"
                "  WebChannel { id: ch; registeredObjects: [proxy] }\n"
                "  QtObject {\n"
                "    id: proxy\n"
                "    WebChannel.id: 'morphLs'\n"
                "    function syncOriginSnapshot(o, s, wp) { return " + bridgeProp.toUtf8() + ".syncOriginSnapshot(o, s, wp); }\n"
                "    function commitOriginDelta(o, u, d) { " + bridgeProp.toUtf8() + ".commitOriginDelta(o, u, d); }\n"
                "  }\n"
                "  WebEngineView {\n"
                "    id: v\n"
                "    profile: p\n"
                "    webChannel: ch\n"
                "    webChannelWorld: WebEngineScript.ApplicationWorld\n"
                "    property var preloadScript: null\n"
                "    function setPreload(code) {\n"
                "      if (preloadScript && v.userScripts.contains(preloadScript)) v.userScripts.remove(preloadScript);\n"
                "      preloadScript = null;\n"
                "      if (!code) return;\n"
                "      var s = WebEngine.script();\n"
                "      s.injectionPoint = WebEngineScript.DocumentCreation;\n"
                "      s.worldId = WebEngineScript.ApplicationWorld;\n"
                "      s.sourceCode = code;\n"
                "      preloadScript = s;\n"
                "      v.userScripts.insert(s);\n"
                "    }\n"
                "    function applyRemote(u, d, fc) {\n"
                "      var js = 'if(typeof window.__morphLsApplyRemote===\"function\"){window.__morphLsApplyRemote(' + JSON.stringify(u) + ',' + JSON.stringify(d) + ',' + (fc ? 'true' : 'false') + ');}';\n"
                "      v.runJavaScript(js, WebEngineScript.ApplicationWorld);\n"
                "    }\n"
                "  }\n"
                "}\n");
            comp.setData(qml, QUrl(QStringLiteral("inc_ls_%1.qml").arg(bridgeProp)));
            return comp.create();
        };

        auto evalExpr = [](QObject *root, const QString &expr) -> QString {
            const int before = root->property("evalSeq").toInt();
            QMetaObject::invokeMethod(root, "evalJs", Q_ARG(QVariant, expr));
            QElapsedTimer t;
            t.start();
            while (root->property("evalSeq").toInt() == before && t.elapsed() < 2000) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
            }
            return root->property("lastEval").toString();
        };

        QObject *r1 = mkOtr(QStringLiteral("bridge1"));
        QObject *r2 = mkOtr(QStringLiteral("bridge2"));
        QVERIFY(r1 && r2);
        auto *p1 = r1->property("prof").value<QQuickWebEngineProfile *>();
        auto *p2 = r2->property("prof").value<QQuickWebEngineProfile *>();
        QObject *v1 = r1->property("view").value<QObject *>();
        QObject *v2 = r2->property("view").value<QObject *>();

        QVERIFY(sync1.attachProfile(p1, pData, 2));
        QVERIFY(sync2.attachProfile(p2, pData, 3));
        QVERIFY(!QFileInfo::exists(Morph::sharedProfilesDir(pData)));

        v1->setProperty("url", seedUrl);
        QTRY_VERIFY_WITH_TIMEOUT(sync2.buildPreloadScriptForUrl(checkUrl).contains(QStringLiteral("secret_v1")), 5000);

        const QString preload2 = sync2.buildPreloadScriptForUrl(checkUrl);
        QMetaObject::invokeMethod(v2, "setPreload", Q_ARG(QVariant, preload2));
        v2->setProperty("url", checkUrl);
        QTRY_COMPARE_WITH_TIMEOUT(evalExpr(r2, QStringLiteral("String(window.__headInc)")), QStringLiteral("secret_v1"), 5000);

        // Detach resets origin on next attach in same profile without leaking secret_v1
        sync2.detachProfile();
        sync1.detachProfile();
        QVERIFY(guard.release());
        QVERIFY(!QFileInfo::exists(Morph::sharedIncognitoRuntimeDir(pData)));

        QVERIFY(guard.acquire(pData));
        QVERIFY(sync2.attachProfile(p2, pData, 2));
        const QString preloadReset = sync2.buildPreloadScriptForUrl(checkUrl);
        QVERIFY(preloadReset.contains(QStringLiteral("var forceClearFirst=true;")));

        delete r2;
        delete r1;
        QCoreApplication::processEvents();
        sync2.detachProfile();
        QVERIFY(guard.release());
    }
};

int main(int argc, char *argv[])
{
    qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
    qputenv("QT_QPA_PLATFORM", "offscreen");
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    SharedLocalStorageSyncTests tc;
    return QTest::qExec(&tc, argc, argv);
}

#include "tst_SharedLocalStorageSyncTests.moc"
