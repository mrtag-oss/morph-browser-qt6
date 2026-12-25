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

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QUrl>
#include <QtCore/QtEndian>
#include <QtNetwork/QLocalSocket>
#include <QtTest/QtTest>

#include "browser-utils.h"
#include "desktop-app-utils.h"
#include "window-slot-utils.h"

namespace {

class ScopedEnv {
public:
  void set(const char *name, const QByteArray &value) {
    saveOriginal(name);
    qputenv(name, value);
  }

  void unset(const char *name) {
    saveOriginal(name);
    qunsetenv(name);
  }

  ~ScopedEnv() {
    for (auto it = m_originals.cbegin(); it != m_originals.cend(); ++it) {
      if (it.value().has_value()) {
        qputenv(it.key().constData(), *it.value());
      } else {
        qunsetenv(it.key().constData());
      }
    }
  }

private:
  void saveOriginal(const char *name) {
    const QByteArray key(name);
    if (m_originals.contains(key)) {
      return;
    }
    if (qEnvironmentVariableIsSet(name)) {
      m_originals.insert(key, qgetenv(name));
    } else {
      m_originals.insert(key, std::nullopt);
    }
  }

  QMap<QByteArray, std::optional<QByteArray>> m_originals;
};

bool writeExecutableFile(const QString &path, const QByteArray &content) {
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  if (file.write(content) != content.size()) {
    return false;
  }
  file.close();
  return file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                             QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                             QFileDevice::ExeGroup | QFileDevice::ReadOther |
                             QFileDevice::ExeOther);
}

QByteArray readFileBytes(const QString &path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    return {};
  }
  return file.readAll();
}

} // namespace

class BrowserUtilsTests : public QObject {
  Q_OBJECT

private Q_SLOTS:
  void test_gioOpenDetachesStdioSoSpawnedAppSurvivesRepeatedCalls() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString binDir = tempDir.filePath(QStringLiteral("bin"));
    const QString logFile = tempDir.filePath(QStringLiteral("calls.log"));
    const QString survivedFile =
        tempDir.filePath(QStringLiteral("survived.log"));
    const QString pythonExe =
        QStandardPaths::findExecutable(QStringLiteral("python3"));
    QVERIFY(!pythonExe.isEmpty());

    // Child process mirrors gio-launch-desktop -> GUI app (e.g. kmail):
    // inherits FDs 0/1/2, sleeps past gio exit and QProcess::deleteLater(),
    // resets SIGPIPE to SIG_DFL (like a C/Qt binary), writes to stdout and
    // stderr, and then appends a survival marker.
    const QString childScript =
        tempDir.filePath(QStringLiteral("slow_writer.py"));
    const QByteArray childCode =
        "#!" + pythonExe.toUtf8() +
        "\n"
        "import os, signal, sys, time\n"
        "signal.signal(signal.SIGPIPE, signal.SIG_DFL)\n"
        "time.sleep(0.15)\n"
        "os.write(1, b'delayed stdout message\\n')\n"
        "os.write(2, b'delayed stderr message\\n')\n"
        "with open('" +
        survivedFile.toUtf8() +
        "', 'a', encoding='utf-8') as f:\n"
        "    f.write(sys.argv[1] + '\\n')\n";
    QVERIFY(writeExecutableFile(childScript, childCode));

    const QByteArray mockGio = "#!" + pythonExe.toUtf8() +
                               "\n"
                               "import subprocess, sys\n"
                               "with open('" +
                               logFile.toUtf8() +
                               "', 'a', encoding='utf-8') as f:\n"
                               "    f.write(' '.join(sys.argv[1:]) + '\\n')\n"
                               "subprocess.Popen(['" +
                               childScript.toUtf8() +
                               "', sys.argv[2]], start_new_session=True)\n"
                               "sys.exit(0)\n";
    QVERIFY(writeExecutableFile(binDir + QStringLiteral("/gio"), mockGio));

    ScopedEnv env;
    env.set("XDG_CURRENT_DESKTOP", QByteArrayLiteral("Lomiri"));
    env.set("PATH", binDir.toUtf8() + ":" + qgetenv("PATH"));

    BrowserUtils browserUtils;
    for (int i = 1; i <= 3; ++i) {
      const QUrl url(QStringLiteral("mailto:user%1@openvk.org").arg(i));
      QVERIFY(browserUtils.openUrlExternally(url));
    }

    // Wait until all 3 delayed child writers finish writing after
    // QProcess::deleteLater() runs.
    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(readFileBytes(survivedFile))
                                  .split(QLatin1Char('\n'), Qt::SkipEmptyParts)
                                  .count(),
                              3, 3000);

    QStringList calls = QString::fromUtf8(readFileBytes(logFile))
                            .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    calls.sort();
    QCOMPARE(calls, QStringList({
                        QStringLiteral("open mailto:user1@openvk.org"),
                        QStringLiteral("open mailto:user2@openvk.org"),
                        QStringLiteral("open mailto:user3@openvk.org"),
                    }));

    QStringList survived = QString::fromUtf8(readFileBytes(survivedFile))
                               .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    survived.sort();
    QCOMPARE(survived, QStringList({
                           QStringLiteral("mailto:user1@openvk.org"),
                           QStringLiteral("mailto:user2@openvk.org"),
                           QStringLiteral("mailto:user3@openvk.org"),
                       }));
  }

  void test_gioFailureFallsBackToXdgOpen() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString binDir = tempDir.filePath(QStringLiteral("bin"));
    const QString gioLog = tempDir.filePath(QStringLiteral("gio.log"));
    const QString xdgLog = tempDir.filePath(QStringLiteral("xdg.log"));
    const QString pythonExe =
        QStandardPaths::findExecutable(QStringLiteral("python3"));
    QVERIFY(!pythonExe.isEmpty());

    const QByteArray failingGio =
        "#!" + pythonExe.toUtf8() +
        "\n"
        "import sys\n"
        "with open('" +
        gioLog.toUtf8() +
        "', 'a', encoding='utf-8') as f:\n"
        "    f.write(' '.join(sys.argv[1:]) + '\\n')\n"
        "sys.exit(1)\n";
    QVERIFY(writeExecutableFile(binDir + QStringLiteral("/gio"), failingGio));

    const QByteArray mockXdgOpen =
        "#!" + pythonExe.toUtf8() +
        "\n"
        "import os, signal, sys, time\n"
        "signal.signal(signal.SIGPIPE, signal.SIG_DFL)\n"
        "time.sleep(0.05)\n"
        "os.write(2, b'xdg-open stderr ok\\n')\n"
        "with open('" +
        xdgLog.toUtf8() +
        "', 'a', encoding='utf-8') as f:\n"
        "    f.write(' '.join(sys.argv[1:]) + '\\n')\n"
        "sys.exit(0)\n";
    QVERIFY(
        writeExecutableFile(binDir + QStringLiteral("/xdg-open"), mockXdgOpen));

    ScopedEnv env;
    env.set("XDG_CURRENT_DESKTOP", QByteArrayLiteral("Lomiri"));
    env.set("PATH", binDir.toUtf8() + ":" + qgetenv("PATH"));

    BrowserUtils browserUtils;
    const QUrl url(QStringLiteral("mailto:contact@openvk.org"));
    QVERIFY(browserUtils.openUrlExternally(url));

    QTRY_COMPARE_WITH_TIMEOUT(
        QString::fromUtf8(readFileBytes(xdgLog)).trimmed(),
        QStringLiteral("mailto:contact@openvk.org"), 3000);
    QCOMPARE(QString::fromUtf8(readFileBytes(gioLog)).trimmed(),
             QStringLiteral("open mailto:contact@openvk.org"));
  }

  void
  test_openUrlWithAppAlwaysPersistsDefaultAndAllowsSubsequentExternalOpen() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    const QString binDir = tempDir.filePath(QStringLiteral("bin"));
    const QString homeDir = tempDir.filePath(QStringLiteral("home"));
    const QString configDir = homeDir + QStringLiteral("/.config");
    const QString dataDir = homeDir + QStringLiteral("/.local/share");
    const QString appsDir = dataDir + QStringLiteral("/applications");
    const QString mockAppLog = tempDir.filePath(QStringLiteral("mockmail.log"));
    const QString pythonExe =
        QStandardPaths::findExecutable(QStringLiteral("python3"));
    QVERIFY(!pythonExe.isEmpty());
    QDir().mkpath(configDir);
    QDir().mkpath(appsDir);

    const QByteArray mockApp = "#!" + pythonExe.toUtf8() +
                               "\n"
                               "import os, signal, sys, time\n"
                               "signal.signal(signal.SIGPIPE, signal.SIG_DFL)\n"
                               "time.sleep(0.12)\n"
                               "os.write(1, b'app stdout ok\\n')\n"
                               "os.write(2, b'app stderr ok\\n')\n"
                               "with open('" +
                               mockAppLog.toUtf8() +
                               "', 'a', encoding='utf-8') as f:\n"
                               "    f.write(sys.argv[1] + '\\n')\n";
    const QString mockAppPath = binDir + QStringLiteral("/mockmail");
    QVERIFY(writeExecutableFile(mockAppPath, mockApp));

    const QString desktopPath = appsDir + QStringLiteral("/mockmail.desktop");
    const QByteArray desktopContent = "[Desktop Entry]\n"
                                      "Type=Application\n"
                                      "Name=Mock Mail\n"
                                      "Exec=" +
                                      mockAppPath.toUtf8() +
                                      " %u\n"
                                      "MimeType=x-scheme-handler/mailto;\n";
    QVERIFY(writeExecutableFile(desktopPath, desktopContent));

    // Mock gio that supports both `gio mime <mime> [<desktop>]` (updating
    // mimeapps.list) and `gio open <url>` (spawning mockmail cleanly via the
    // desktop Exec).
    const QString mimeAppsPath = configDir + QStringLiteral("/mimeapps.list");
    const QByteArray mockGio =
        "#!" + pythonExe.toUtf8() +
        "\n"
        "import os, subprocess, sys\n"
        "if len(sys.argv) >= 4 and sys.argv[1] == 'mime':\n"
        "    with open('" +
        mimeAppsPath.toUtf8() +
        "', 'w', encoding='utf-8') as f:\n"
        "        f.write('[Default Applications]\\n' + sys.argv[2] + '=' + "
        "sys.argv[3] + '\\n')\n"
        "    sys.exit(0)\n"
        "if len(sys.argv) == 3 and sys.argv[1] == 'mime':\n"
        "    if os.path.exists('" +
        mimeAppsPath.toUtf8() +
        "'):\n"
        "        print(\"Default application for '\" + sys.argv[2] + \"': "
        "mockmail.desktop\")\n"
        "    sys.exit(0)\n"
        "if len(sys.argv) >= 3 and sys.argv[1] == 'open':\n"
        "    subprocess.Popen(['" +
        mockAppPath.toUtf8() +
        "', sys.argv[2]], start_new_session=True)\n"
        "    sys.exit(0)\n"
        "sys.exit(1)\n";
    QVERIFY(writeExecutableFile(binDir + QStringLiteral("/gio"), mockGio));

    ScopedEnv env;
    env.set("HOME", homeDir.toUtf8());
    env.set("XDG_CONFIG_HOME", configDir.toUtf8());
    env.set("XDG_DATA_HOME", dataDir.toUtf8());
    env.set("XDG_DATA_DIRS", dataDir.toUtf8());
    env.set("XDG_CURRENT_DESKTOP", QByteArrayLiteral("Lomiri"));
    env.set("PATH", binDir.toUtf8() + ":" + qgetenv("PATH"));

    BrowserUtils browserUtils;
    const QUrl mailtoUrl(QStringLiteral("mailto:contact@openvk.org"));

    // Click 1 ("Always"): opens selected desktop entry and sets it as default.
    QVERIFY(browserUtils.openUrlWithApp(
        mailtoUrl, QStringLiteral("mockmail.desktop"), true));

    const QVariantMap options =
        browserUtils.externalAppOptionsForUrl(mailtoUrl);
    QCOMPARE(options.value(QStringLiteral("scheme")).toString(),
             QStringLiteral("mailto"));
    QCOMPARE(options.value(QStringLiteral("defaultApp"))
                 .toMap()
                 .value(QStringLiteral("desktopId"))
                 .toString(),
             QStringLiteral("mockmail.desktop"));

    // Clicks 2 and 3 (domain now permanently allowed -> openUrlExternally via
    // gio open).
    QVERIFY(browserUtils.openUrlExternally(mailtoUrl));
    QVERIFY(browserUtils.openUrlExternally(mailtoUrl));

    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(readFileBytes(mockAppLog))
                                  .split(QLatin1Char('\n'), Qt::SkipEmptyParts)
                                  .count(),
                              3, 3000);
  }

  void test_buildNewWindowArgumentsAndEnvironment() {
    QCOMPARE(BrowserUtils::buildNewWindowArguments(QUrl(), false),
             QStringList({QStringLiteral("--new-window"),
                          QStringLiteral("--new-session")}));
    QCOMPARE(BrowserUtils::buildNewWindowArguments(
                 QUrl(QStringLiteral("https://example.com")), true),
             QStringList({QStringLiteral("--incognito"),
                          QStringLiteral("--new-session"),
                          QStringLiteral("https://example.com")}));

    QProcessEnvironment raw;
    raw.insert(QStringLiteral("HOME"), QStringLiteral("/home/test"));
    raw.insert(QStringLiteral("DESKTOP_FILE_HINT"),
               QStringLiteral("morph-browser-qt6-win-2.desktop"));
    raw.insert(QStringLiteral("APP_ID"), QStringLiteral("morph-browser"));
    raw.insert(QStringLiteral("APP_DESKTOP_FILE_PATH"),
               QStringLiteral("/tmp/a.desktop"));
    raw.insert(QStringLiteral("LOMIRI_APP_LAUNCH_ARCH"),
               QStringLiteral("x86_64"));
    raw.insert(QStringLiteral("MORPH_BROWSER_LOMIRI_REEXEC"),
               QStringLiteral("1"));
    raw.insert(QStringLiteral("MORPH_WINDOW_SLOT"), QStringLiteral("2"));
    raw.insert(QStringLiteral("MORPH_WINDOW_LOCK_FD"), QStringLiteral("9"));
    raw.insert(QStringLiteral("MORPH_BROWSER_FOREGROUND"), QStringLiteral("1"));

    const QProcessEnvironment clean =
        BrowserUtils::buildNewWindowEnvironment(raw);
    QCOMPARE(clean.value(QStringLiteral("HOME")), QStringLiteral("/home/test"));
    QVERIFY(!clean.contains(QStringLiteral("DESKTOP_FILE_HINT")));
    QVERIFY(!clean.contains(QStringLiteral("APP_ID")));
    QVERIFY(!clean.contains(QStringLiteral("APP_DESKTOP_FILE_PATH")));
    QVERIFY(!clean.contains(QStringLiteral("LOMIRI_APP_LAUNCH_ARCH")));
    QVERIFY(!clean.contains(QStringLiteral("MORPH_BROWSER_LOMIRI_REEXEC")));
    QVERIFY(!clean.contains(QStringLiteral("MORPH_WINDOW_SLOT")));
    QVERIFY(!clean.contains(QStringLiteral("MORPH_WINDOW_LOCK_FD")));
    QVERIFY(!clean.contains(QStringLiteral("MORPH_BROWSER_FOREGROUND")));
  }

  void test_closedTabHistoryPersistence() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    ScopedEnv env;
    env.set("HOME", tempDir.path().toUtf8());
    env.set("XDG_DATA_HOME",
            (tempDir.path() + QStringLiteral("/data")).toUtf8());

    BrowserUtils writer;
    QSignalSpy changedSpy(&writer, &BrowserUtils::closedTabsChanged);
    writer.clearClosedTabs();
    QCOMPARE(writer.loadClosedTabs().size(), 0);
    QVERIFY(!writer.hasClosedTabs());

    // Empty URL must not be persisted
    QVariantMap emptyState{{QStringLiteral("url"), QString()}};
    writer.pushClosedTab(emptyState, 0);
    QVERIFY(!writer.hasClosedTabs());

    // Push two entries across restart (separate BrowserUtils instance reads
    // them back LIFO)
    const QVariantMap firstState{
        {QStringLiteral("url"), QStringLiteral("https://first.example/")},
        {QStringLiteral("title"), QStringLiteral("First")},
        {QStringLiteral("uniqueId"), QStringLiteral("id-1")},
    };
    const QVariantMap secondState{
        {QStringLiteral("url"), QStringLiteral("https://second.example/")},
        {QStringLiteral("title"), QStringLiteral("Second")},
        {QStringLiteral("uniqueId"), QStringLiteral("id-2")},
    };
    QCOMPARE(writer.pushClosedTab(firstState, 0).size(), 1);
    QCOMPARE(writer.pushClosedTab(secondState, 2).size(), 2);
    QVERIFY(writer.hasClosedTabs());
    QVERIFY(changedSpy.count() >= 2);

    BrowserUtils restarted;
    QVERIFY(restarted.hasClosedTabs());
    const QVariantList loaded = restarted.loadClosedTabs();
    QCOMPARE(loaded.size(), 2);

    const QVariantMap poppedLast = restarted.popClosedTab();
    QCOMPARE(poppedLast.value(QStringLiteral("index")).toInt(), 2);
    QCOMPARE(poppedLast.value(QStringLiteral("state"))
                 .toMap()
                 .value(QStringLiteral("url"))
                 .toString(),
             QStringLiteral("https://second.example/"));

    BrowserUtils nextRestart;
    QCOMPARE(nextRestart.loadClosedTabs().size(), 1);
    const QVariantMap poppedFirst = nextRestart.popClosedTab();
    QCOMPARE(poppedFirst.value(QStringLiteral("state"))
                 .toMap()
                 .value(QStringLiteral("url"))
                 .toString(),
             QStringLiteral("https://first.example/"));
    QVERIFY(!nextRestart.hasClosedTabs());
    QVERIFY(nextRestart.popClosedTab().isEmpty());

    // Cap at 25 entries cleanly + clearClosedTabs resets store
    for (int i = 0; i < 30; ++i) {
      writer.pushClosedTab(
          {{QStringLiteral("url"),
            QStringLiteral("https://item-%1.example/").arg(i)}},
          i);
    }
    const QVariantList capped = restarted.loadClosedTabs();
    QCOMPARE(capped.size(), 25);
    QCOMPARE(capped.first()
                 .toMap()
                 .value(QStringLiteral("state"))
                 .toMap()
                 .value(QStringLiteral("url"))
                 .toString(),
             QStringLiteral("https://item-5.example/"));
    writer.clearClosedTabs();
    QVERIFY(!restarted.hasClosedTabs());
  }

  void test_defaultBrowserDesktopEntryGeneration() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());

    // Portable ../run.sh detection vs non-portable binary path
    const QString portableDir =
        tempDir.path() + QStringLiteral("/portable space dir");
    const QString binDir = portableDir + QStringLiteral("/bin");
    QDir().mkpath(binDir);
    const QString fakeBin = binDir + QStringLiteral("/morph-browser");
    const QString fakeRunner = portableDir + QStringLiteral("/run.sh");
    QVERIFY(writeExecutableFile(fakeBin, "#!/bin/sh\nexit 0\n"));
    QVERIFY(writeExecutableFile(fakeRunner, "#!/bin/sh\nexit 0\n"));
    QCOMPARE(Morph::resolveDesktopExecTarget(fakeBin, binDir),
             QFileInfo(fakeRunner).canonicalFilePath());

    const QString appsDir = tempDir.path() + QStringLiteral("/apps");
    const QString iconPath =
        tempDir.path() + QStringLiteral("/morph-browser.svg");
    const QString splashPath =
        tempDir.path() + QStringLiteral("/morph-browser-splash.svg");
    QVERIFY(writeExecutableFile(iconPath, "<svg/>"));
    QVERIFY(writeExecutableFile(splashPath, "<svg/>"));

    const QString desktopPath = Morph::writeDefaultBrowserDesktopEntry(
        appsDir, fakeRunner, iconPath, splashPath);
    QVERIFY(!desktopPath.isEmpty());
    QCOMPARE(QFileInfo(desktopPath).fileName(),
             Morph::defaultBrowserDesktopId());
    QVERIFY(!Morph::isOwnQt6DesktopHint(desktopPath));

    const QByteArray raw = readFileBytes(desktopPath);
    QVERIFY(!raw.contains("NoDisplay=true"));
    QVERIFY(raw.contains("Categories=Network;WebBrowser;\n"));
    QVERIFY(raw.contains("x-scheme-handler/http;"));
    QVERIFY(raw.contains("x-scheme-handler/https;"));
    QVERIFY(raw.contains("text/html;"));
    QVERIFY(raw.contains("application/xhtml+xml;"));
    QVERIFY(raw.contains("StartupWMClass=morph-browser\n"));

    const QStringList parsedExec =
        Morph::splitExecLine(QStringLiteral("\"%1\" %u").arg(fakeRunner));
    QCOMPARE(parsedExec.first(), fakeRunner);
  }

  void test_defaultBrowserRegistrationAndStatus() {
    QTemporaryDir tempDir;
    QVERIFY(tempDir.isValid());
    const QString homeDir = tempDir.path() + QStringLiteral("/home");
    const QString cfgDir = tempDir.path() + QStringLiteral("/cfg");
    const QString dataDir = tempDir.path() + QStringLiteral("/data");
    const QString sysDataDir = tempDir.path() + QStringLiteral("/sysdata");
    QDir().mkpath(homeDir);
    QDir().mkpath(cfgDir);
    QDir().mkpath(dataDir + QStringLiteral("/applications"));
    QDir().mkpath(sysDataDir + QStringLiteral("/applications"));

    ScopedEnv env;
    env.set("HOME", homeDir.toUtf8());
    env.set("XDG_CONFIG_HOME", cfgDir.toUtf8());
    env.set("XDG_DATA_HOME", dataDir.toUtf8());
    env.set("XDG_DATA_DIRS", sysDataDir.toUtf8());
    env.set("XDG_CURRENT_DESKTOP", "Lomiri");
    env.unset("BROWSER");

    BrowserUtils utils;
    QVERIFY(!utils.isDefaultBrowser());
    QVERIFY(utils.defaultBrowserName().isEmpty());

    const QString otherDesktop =
        sysDataDir + QStringLiteral("/applications/other-browser.desktop");
    {
      QFile f(otherDesktop);
      QVERIFY(
          f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate));
      f.write("[Desktop Entry]\n"
              "Version=1.0\n"
              "Type=Application\n"
              "Name=Other Browser\n"
              "Exec=/bin/true %u\n"
              "Categories=Network;WebBrowser;\n"
              "MimeType=text/html;application/xhtml+xml;x-scheme-handler/"
              "http;x-scheme-handler/https;\n");
    }

    const QString mimeappsPath = cfgDir + QStringLiteral("/mimeapps.list");
    auto writeMimeDefaults = [&mimeappsPath](const QString &httpId,
                                             const QString &httpsId,
                                             const QString &htmlId) {
      QFile f(mimeappsPath);
      QVERIFY(
          f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate));
      f.write(QStringLiteral("[Default Applications]\n"
                             "x-scheme-handler/http=%1\n"
                             "x-scheme-handler/https=%2\n"
                             "text/html=%3\n")
                  .arg(httpId, httpsId, htmlId)
                  .toUtf8());
    };

    writeMimeDefaults(QStringLiteral("other-browser.desktop"),
                      QStringLiteral("other-browser.desktop"),
                      QStringLiteral("other-browser.desktop"));
    QVERIFY(!utils.isDefaultBrowser());
    QCOMPARE(utils.defaultBrowserName(), QStringLiteral("Other Browser"));

    // Competing morph-browser.desktop pointing at a different executable must
    // not report as self default
    const QString foreignMorphDesktop =
        sysDataDir + QStringLiteral("/applications/morph-browser.desktop");
    {
      QFile f(foreignMorphDesktop);
      QVERIFY(
          f.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate));
      f.write("[Desktop Entry]\n"
              "Version=1.0\n"
              "Type=Application\n"
              "Name=Morph Browser\n"
              "Exec=/bin/true %u\n"
              "Categories=Network;WebBrowser;\n"
              "MimeType=text/html;application/xhtml+xml;x-scheme-handler/"
              "http;x-scheme-handler/https;\n");
    }
    writeMimeDefaults(QStringLiteral("morph-browser.desktop"),
                      QStringLiteral("morph-browser.desktop"),
                      QStringLiteral("morph-browser.desktop"));
    QVERIFY(!utils.isDefaultBrowser());
    QVERIFY(utils.defaultBrowserName().isEmpty());

    // Reset back to Other Browser, then invoke setAsDefaultBrowser()
    writeMimeDefaults(QStringLiteral("other-browser.desktop"),
                      QStringLiteral("other-browser.desktop"),
                      QStringLiteral("other-browser.desktop"));
    QVERIFY(!utils.refreshDefaultBrowserState());

    QSignalSpy spy(&utils, &BrowserUtils::defaultBrowserChanged);
    QVERIFY(utils.setAsDefaultBrowser());
    QVERIFY(spy.count() >= 1);
    QVERIFY(utils.isDefaultBrowser());
    QVERIFY(utils.defaultBrowserName().isEmpty());

    const QString userDesktop =
        dataDir + QStringLiteral("/applications/morph-browser-default.desktop");
    const QString staleDupDesktop =
        dataDir + QStringLiteral("/applications/morph-browser.desktop");
    QVERIFY(QFileInfo::exists(userDesktop));
    QVERIFY(!QFileInfo::exists(staleDupDesktop));
    const QByteArray writtenDesktop = readFileBytes(userDesktop);
    QVERIFY(writtenDesktop.contains("NoDisplay=true\n"));
    QVERIFY(writtenDesktop.contains(
        QCoreApplication::applicationFilePath().toUtf8()));
    QVERIFY(Morph::isSelfDesktopId(
        QStringLiteral("morph-browser-default.desktop")));

    if (!QStandardPaths::findExecutable(QStringLiteral("xdg-mime")).isEmpty()) {
      auto queryXdgMime = [](const QString &mime) -> QString {
        QProcess proc;
        proc.start(QStringLiteral("xdg-mime"),
                   {QStringLiteral("query"), QStringLiteral("default"), mime});
        if (!proc.waitForFinished(3000) ||
            proc.exitStatus() != QProcess::NormalExit) {
          return {};
        }
        return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
      };
      QCOMPARE(queryXdgMime(QStringLiteral("x-scheme-handler/http")),
               QStringLiteral("morph-browser-default.desktop"));
      QCOMPARE(queryXdgMime(QStringLiteral("x-scheme-handler/https")),
               QStringLiteral("morph-browser-default.desktop"));
      QCOMPARE(queryXdgMime(QStringLiteral("text/html")),
               QStringLiteral("morph-browser-default.desktop"));
      QCOMPARE(queryXdgMime(QStringLiteral("application/xhtml+xml")),
               QStringLiteral("morph-browser-default.desktop"));
    }

    // Split handler (https hijacked externally) must report false and notify on
    // refresh
    writeMimeDefaults(QStringLiteral("morph-browser-default.desktop"),
                      QStringLiteral("other-browser.desktop"),
                      QStringLiteral("morph-browser-default.desktop"));
    QVERIFY(!utils.isDefaultBrowser());
    QVERIFY(!utils.refreshDefaultBrowserState());
    QVERIFY(utils.setAsDefaultBrowser());
    QVERIFY(utils.isDefaultBrowser());

    // Legacy visible ~/.local/share/applications/morph-browser.desktop gets
    // cleaned up if present
    {
      QFile dup(staleDupDesktop);
      QVERIFY(dup.open(QIODevice::WriteOnly | QIODevice::Text |
                       QIODevice::Truncate));
      dup.write("[Desktop Entry]\nName=Morph Browser\nExec=/bin/true "
                "%u\nMimeType=text/html;\nStartupWMClass=morph-browser\n");
    }
    QVERIFY(utils.setAsDefaultBrowser());
    QVERIFY(!QFileInfo::exists(staleDupDesktop));
    QVERIFY(QFileInfo::exists(userDesktop));

    // Removing our mock sysDataDir desktop still respects
    // /usr/share/applications/morph-browser.desktop if installed on host
    QVERIFY(QFile::remove(foreignMorphDesktop));
    const bool hasHostSystemMorph =
        QFileInfo::exists(
            QStringLiteral("/usr/share/applications/morph-browser.desktop")) ||
        QFileInfo::exists(QStringLiteral(
            "/usr/local/share/applications/morph-browser.desktop"));
    QVERIFY(utils.setAsDefaultBrowser());
    QVERIFY(utils.isDefaultBrowser());
    if (hasHostSystemMorph) {
      QVERIFY(!QFileInfo::exists(staleDupDesktop));
      QVERIFY(QFileInfo::exists(userDesktop));
      QVERIFY(readFileBytes(userDesktop).contains("NoDisplay=true\n"));
    } else {
      QVERIFY(QFileInfo::exists(staleDupDesktop));
      QVERIFY(!QFileInfo::exists(userDesktop));
      QVERIFY(!readFileBytes(staleDupDesktop).contains("NoDisplay=true"));
    }

    // Full switch away to Other Browser updates defaultBrowserName and emits
    // signal
    spy.clear();
    writeMimeDefaults(QStringLiteral("other-browser.desktop"),
                      QStringLiteral("other-browser.desktop"),
                      QStringLiteral("other-browser.desktop"));
    QVERIFY(!utils.refreshDefaultBrowserState());
    QVERIFY(spy.count() >= 1);
    QCOMPARE(utils.defaultBrowserName(), QStringLiteral("Other Browser"));
  }

  void shouldDiscoverCaptureDevicesWithoutMonitoringNoise() {
    BrowserUtils utils;
    const QString origSource = utils.defaultAudioCaptureDevice();

    const QVariantList audioDevices = utils.availableAudioCaptureDevices();
    for (const QVariant &v : audioDevices) {
      const QVariantMap m = v.toMap();
      const QString id = m.value(QStringLiteral("id")).toString();
      const QString name = m.value(QStringLiteral("displayName")).toString();
      QVERIFY(!id.isEmpty());
      QVERIFY(!name.isEmpty());
      QVERIFY(!id.endsWith(QLatin1String(".monitor")));
    }

    const QVariantList videoDevices = utils.availableVideoCaptureDevices();
    for (const QVariant &v : videoDevices) {
      const QVariantMap m = v.toMap();
      QVERIFY(!m.value(QStringLiteral("id")).toString().isEmpty());
      QVERIFY(!m.value(QStringLiteral("displayName")).toString().isEmpty());
    }

    QVERIFY(!utils.setDefaultAudioCaptureDevice(QString()));
    if (!origSource.isEmpty()) {
      QVERIFY(utils.setDefaultAudioCaptureDevice(origSource));
      QCOMPARE(utils.defaultAudioCaptureDevice(), origSource);
    }
  }

  void shouldHandleTabDragPayloadSessionPreloadAndHandoffIpc() {
    BrowserUtils utils;

    // 1. parseTabDragData handles UTF-8 QByteArray (ArrayBuffer) & QString JSON
    const QByteArray payloadBytes(
        "{\"sourcePid\":1234,\"title\":\"\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82\","
        "\"incognito\":false}");
    const QVariantMap parsedBytes = utils.parseTabDragData(payloadBytes);
    QCOMPARE(parsedBytes.value(QStringLiteral("sourcePid")).toInt(), 1234);
    QCOMPARE(parsedBytes.value(QStringLiteral("title")).toString(),
             QString::fromUtf8("\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82"));
    QCOMPARE(parsedBytes.value(QStringLiteral("incognito")).toBool(), false);

    const QVariantMap parsedStr =
        utils.parseTabDragData(QString::fromUtf8(payloadBytes));
    QCOMPARE(parsedStr.value(QStringLiteral("title")).toString(),
             QString::fromUtf8("\xD0\xA2\xD0\xB5\xD1\x81\xD1\x82"));

    // 2. buildSessionStoragePreloadScript generates safe origin-scoped seeding
    // script
    QVariantMap ssMap;
    QVariantMap originItems;
    originItems.insert(QStringLiteral("token"), QStringLiteral("abc-42"));
    ssMap.insert(QStringLiteral("http://example.com:8080"), originItems);
    const QString ssScript = utils.buildSessionStoragePreloadScript(
        QUrl(QStringLiteral("http://example.com:8080/dashboard")), ssMap);
    QVERIFY(ssScript.contains(QStringLiteral("http://example.com:8080")));
    QVERIFY(ssScript.contains(QStringLiteral("abc-42")));
    QVERIFY(utils
                .buildSessionStoragePreloadScript(
                    QUrl(QStringLiteral("https://other.org/")), ssMap)
                .isEmpty());

    // 3. buildNewWindowArguments encodes optional --tab-handoff=
    const QStringList args = BrowserUtils::buildNewWindowArguments(
        QUrl(), true, QStringLiteral("/tmp/handoff.json"));
    QVERIFY(args.contains(QStringLiteral("--incognito")));
    QVERIFY(args.contains(QStringLiteral("--new-session")));
    QVERIFY(args.contains(QStringLiteral("--tab-handoff=/tmp/handoff.json")));

    // 4. consumeTabHandoffFile reads JSON and deletes the file immediately
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString handoffPath = dir.filePath(QStringLiteral("handoff.json"));
    {
      QFile hf(handoffPath);
      QVERIFY(hf.open(QIODevice::WriteOnly | QIODevice::Truncate));
      hf.write("{\"url\":\"https://example.org/"
               "p2\",\"scrollY\":320,\"incognito\":false}");
    }
    QVERIFY(QFileInfo::exists(handoffPath));
    const QVariantMap handoff = utils.consumeTabHandoffFile(handoffPath);
    QVERIFY(handoff.value(QStringLiteral("valid")).toBool());
    QCOMPARE(handoff.value(QStringLiteral("url")).toString(),
             QStringLiteral("https://example.org/p2"));
    QCOMPARE(handoff.value(QStringLiteral("scrollY")).toInt(), 320);
    QVERIFY(!QFileInfo::exists(handoffPath));

    // 5. Cross-process IPC socket round-trip via ensureTabTransferServer +
    // completeTabExportRequest
    const QString srv = utils.ensureTabTransferServer();
    QVERIFY(!srv.isEmpty());
    QObject::connect(&utils, &BrowserUtils::tabExportRequested, &utils,
                     [&utils](const QString &reqId, const QString &winId,
                              const QString &tabUid, int tabIdx) {
                       QVariantMap st;
                       st.insert(
                           QStringLiteral("url"),
                           QStringLiteral("https://example.net/returned"));
                       st.insert(QStringLiteral("winId"), winId);
                       st.insert(QStringLiteral("tabUid"), tabUid);
                       st.insert(QStringLiteral("tabIdx"), tabIdx);
                       QVariantMap reply;
                       reply.insert(QStringLiteral("ok"), true);
                       reply.insert(QStringLiteral("state"), st);
                       utils.completeTabExportRequest(reqId, reply);
                     });

    // Drive server & client concurrently using a worker thread so blocking
    // waitForReadyRead runs cleanly
    QVariantMap ipcResult;
    QThread *clientThread = QThread::create([&]() {
      BrowserUtils client;
      ipcResult = client.requestCrossProcessTabTransfer(
          srv, QStringLiteral("win-src-2"), QStringLiteral("tab-uid-7"), 1);
    });
    QEventLoop loop;
    QObject::connect(clientThread, &QThread::finished, &loop,
                     &QEventLoop::quit);
    clientThread->start();
    loop.exec();
    clientThread->wait();
    delete clientThread;

    QVERIFY(ipcResult.value(QStringLiteral("ok")).toBool());
    const QVariantMap stOut = ipcResult.value(QStringLiteral("state")).toMap();
    QCOMPARE(stOut.value(QStringLiteral("url")).toString(),
             QStringLiteral("https://example.net/returned"));
    QCOMPARE(stOut.value(QStringLiteral("winId")).toString(),
             QStringLiteral("win-src-2"));
    QCOMPARE(stOut.value(QStringLiteral("tabUid")).toString(),
             QStringLiteral("tab-uid-7"));
    QCOMPARE(stOut.value(QStringLiteral("tabIdx")).toInt(), 1);

    // 6. Commit acknowledgment notification via confirmCrossProcessTabTransfer
    QString committedWinId;
    QString committedUid;
    int committedIdx = -1;
    QObject::connect(
        &utils, &BrowserUtils::tabTransferCommitted, &utils,
        [&](const QString &winId, const QString &tabUid, int tabIdx) {
          committedWinId = winId;
          committedUid = tabUid;
          committedIdx = tabIdx;
        });

    bool commitOk = false;
    QThread *commitThread = QThread::create([&]() {
      BrowserUtils client;
      commitOk = client.confirmCrossProcessTabTransfer(
          srv, QStringLiteral("win-src-2"), QStringLiteral("tab-uid-7"), 1);
    });
    QEventLoop commitLoop;
    QObject::connect(commitThread, &QThread::finished, &commitLoop,
                     &QEventLoop::quit);
    commitThread->start();
    commitLoop.exec();
    commitThread->wait();
    delete commitThread;

    QVERIFY(commitOk);
    QCOMPARE(committedWinId, QStringLiteral("win-src-2"));
    QCOMPARE(committedUid, QStringLiteral("tab-uid-7"));
    QCOMPARE(committedIdx, 1);
  }

  void shouldHandleOverlayTabDragRegistryAndCrossProcessDrop() {
    ScopedEnv env;
    env.set("MORPH_OVERLAY_TAB_DRAG", "1");
    env.unset("MORPH_FORCE_OS_TAB_DRAG");

    BrowserUtils utils;
    QVERIFY(utils.prefersOverlayTabDrag());

    env.set("MORPH_OVERLAY_TAB_DRAG", "0");
    QVERIFY(!utils.prefersOverlayTabDrag());
    env.unset("MORPH_OVERLAY_TAB_DRAG");
    if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"),
                                                   Qt::CaseInsensitive)) {
      QVERIFY(utils.prefersOverlayTabDrag());
      // Verify execTabDrag never invokes OS QDrag::exec on Wayland
      QCOMPARE(utils.execTabDrag(nullptr,
                                 QStringLiteral("webbrowser/tab-public"), {}),
               static_cast<int>(Qt::IgnoreAction));
    }

    const QString srv = utils.ensureTabTransferServer();
    QVERIFY(!srv.isEmpty());

    utils.registerTabDropWindow(
        QStringLiteral("win-pub-a"), false, QStringLiteral("Public A"), 2,
        {QStringLiteral("Tab 1"), QStringLiteral("Public A")});
    utils.registerTabDropWindow(QStringLiteral("win-pub-empty"), false,
                                QStringLiteral("Empty"), 0);
    utils.registerTabDropWindow(QStringLiteral("win-inc-a"), true,
                                QStringLiteral("Private A"), 1,
                                {QStringLiteral("Private A")});

    // Local discovery excludes self windowId, empty windows, and mismatched
    // incognito windows
    const QVariantList pubTargets =
        utils.listTabTransferTargets(QStringLiteral("win-other"), false);
    QCOMPARE(pubTargets.size(), 1);
    QCOMPARE(
        pubTargets.first().toMap().value(QStringLiteral("windowId")).toString(),
        QStringLiteral("win-pub-a"));
    QCOMPARE(
        pubTargets.first().toMap().value(QStringLiteral("tabCount")).toInt(),
        2);

    const QVariantList incTargets =
        utils.listTabTransferTargets(QStringLiteral("win-inc-other"), true);
    QCOMPARE(incTargets.size(), 1);
    QCOMPARE(
        incTargets.first().toMap().value(QStringLiteral("windowId")).toString(),
        QStringLiteral("win-inc-a"));

    // Same-process direct transfer validates incognito match and delivers state
    QString recvReqId;
    QString recvWinId;
    QVariantMap recvState;
    int recvInsertIdx = -1;
    QObject::connect(&utils, &BrowserUtils::remoteTabDropRequested, &utils,
                     [&](const QString &reqId, const QString &winId,
                         const QVariantMap &state, int insIdx) {
                       recvReqId = reqId;
                       recvWinId = winId;
                       recvState = state;
                       recvInsertIdx = insIdx;
                       utils.respondRemoteTabDrop(reqId, true);
                     });

    QVariantMap badModeState{
        {QStringLiteral("valid"), true},
        {QStringLiteral("incognito"), true},
        {QStringLiteral("url"), QStringLiteral("https://example.org/secret")}};
    QVERIFY(!utils.pushTabToTransferTarget(srv, QStringLiteral("win-pub-a"),
                                           badModeState, 0));

    QVariantMap goodState{
        {QStringLiteral("valid"), true},
        {QStringLiteral("incognito"), false},
        {QStringLiteral("uniqueId"), QStringLiteral("tab-ov-1")},
        {QStringLiteral("url"), QStringLiteral("https://example.org/ov")},
        {QStringLiteral("title"), QStringLiteral("Overlay Tab")},
        {QStringLiteral("scrollY"), 333},
        {QStringLiteral("zoomFactor"), 1.25}};
    QVERIFY(utils.pushTabToTransferTarget(srv, QStringLiteral("win-pub-a"),
                                          goodState, 1));
    QCOMPARE(recvWinId, QStringLiteral("win-pub-a"));
    QCOMPARE(recvInsertIdx, 1);
    QCOMPARE(recvState.value(QStringLiteral("url")).toString(),
             QStringLiteral("https://example.org/ov"));

    // Socket protocol test ("op": "info" and "op": "drop") from peer thread
    auto roundtripPacket = [&](const QJsonObject &reqObj) -> QJsonObject {
      QJsonObject result;
      QThread *th = QThread::create([&]() {
        QLocalSocket sock;
        sock.connectToServer(srv);
        if (!sock.waitForConnected(1000)) {
          return;
        }
        const QByteArray payload =
            QJsonDocument(reqObj).toJson(QJsonDocument::Compact);
        QByteArray pkt(4 + payload.size(), '\0');
        qToBigEndian(static_cast<quint32>(payload.size()),
                     reinterpret_cast<uchar *>(pkt.data()));
        std::memcpy(pkt.data() + 4, payload.constData(),
                    static_cast<size_t>(payload.size()));
        sock.write(pkt);
        sock.flush();
        sock.waitForBytesWritten(500);
        QByteArray rx;
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 2000) {
          if (sock.bytesAvailable() > 0 || sock.waitForReadyRead(200)) {
            rx.append(sock.readAll());
            if (rx.size() >= 4) {
              const quint32 len = qFromBigEndian<quint32>(
                  reinterpret_cast<const uchar *>(rx.constData()));
              if (rx.size() >= 4 + static_cast<int>(len)) {
                result =
                    QJsonDocument::fromJson(rx.mid(4, static_cast<int>(len)))
                        .object();
                break;
              }
            }
          }
        }
      });
      QEventLoop loop;
      QObject::connect(th, &QThread::finished, &loop, &QEventLoop::quit);
      th->start();
      loop.exec();
      th->wait();
      delete th;
      return result;
    };

    const QJsonObject infoRes = roundtripPacket(
        QJsonObject{{QStringLiteral("op"), QStringLiteral("info")}});
    QVERIFY(infoRes.value(QStringLiteral("ok")).toBool());
    QCOMPARE(infoRes.value(QStringLiteral("windows")).toArray().size(),
             2); // win-pub-a + win-inc-a (not empty!)

    // Mismatched incognito drop over socket is rejected
    const QJsonObject badDropRes = roundtripPacket(
        QJsonObject{{QStringLiteral("op"), QStringLiteral("drop")},
                    {QStringLiteral("windowId"), QStringLiteral("win-pub-a")},
                    {QStringLiteral("insertIndex"), -1},
                    {QStringLiteral("tabState"),
                     QJsonObject::fromVariantMap(badModeState)}});
    QVERIFY(!badDropRes.value(QStringLiteral("ok")).toBool());

    // Matching public drop over socket succeeds cleanly
    recvState.clear();
    const QJsonObject goodDropRes = roundtripPacket(QJsonObject{
        {QStringLiteral("op"), QStringLiteral("drop")},
        {QStringLiteral("windowId"), QStringLiteral("win-pub-a")},
        {QStringLiteral("insertIndex"), 0},
        {QStringLiteral("tabState"), QJsonObject::fromVariantMap(goodState)}});
    QVERIFY(goodDropRes.value(QStringLiteral("ok")).toBool());
    QCOMPARE(recvInsertIdx, 0);
    QCOMPARE(recvState.value(QStringLiteral("uniqueId")).toString(),
             QStringLiteral("tab-ov-1"));

    utils.unregisterTabDropWindow(QStringLiteral("win-pub-a"));
    utils.unregisterTabDropWindow(QStringLiteral("win-inc-a"));
  }

  void testHttpsCertificateInspection() {
    BrowserUtils utils;

    // Non-HTTPS URL fails cleanly without hanging
    QSignalSpy spy(&utils, &BrowserUtils::certificateDetailsReady);
    const QString reqId = utils.inspectHttpsCertificate(
        QUrl(QStringLiteral("http://example.com")));
    QVERIFY(!reqId.isEmpty());
    QTRY_COMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), reqId);
    const QVariantMap httpRes = spy.at(0).at(1).toMap();
    QCOMPARE(httpRes.value(QStringLiteral("ok")).toBool(), false);
    QVERIFY(!httpRes.value(QStringLiteral("error")).toString().isEmpty());

    // Generate a real self-signed X.509 cert via openssl and verify
    // parseCertificatePem
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString keyPath = dir.path() + QStringLiteral("/key.pem");
    const QString certPath = dir.path() + QStringLiteral("/cert.pem");
    QProcess proc;
    proc.start(
        QStringLiteral("openssl"),
        {QStringLiteral("req"), QStringLiteral("-x509"),
         QStringLiteral("-newkey"), QStringLiteral("rsa:2048"),
         QStringLiteral("-nodes"), QStringLiteral("-keyout"), keyPath,
         QStringLiteral("-out"), certPath, QStringLiteral("-days"),
         QStringLiteral("30"), QStringLiteral("-subj"),
         QStringLiteral("/CN=morph-test.local/O=Morph Test Org/OU=QA/C=US"),
         QStringLiteral("-addext"),
         QStringLiteral("subjectAltName=DNS:morph-test.local,IP:127.0.0.1")});
    if (proc.waitForFinished(5000) && proc.exitCode() == 0) {
      QFile cf(certPath);
      QVERIFY(cf.open(QIODevice::ReadOnly));
      const QString pem = QString::fromUtf8(cf.readAll());
      const QVariantMap parsed = utils.parseCertificatePem(pem);
      QCOMPARE(parsed.value(QStringLiteral("commonName")).toString(),
               QStringLiteral("morph-test.local"));
      QCOMPARE(parsed.value(QStringLiteral("organization")).toString(),
               QStringLiteral("Morph Test Org"));
      QCOMPARE(parsed.value(QStringLiteral("organizationalUnit")).toString(),
               QStringLiteral("QA"));
      QCOMPARE(parsed.value(QStringLiteral("country")).toString(),
               QStringLiteral("US"));
      QCOMPARE(parsed.value(QStringLiteral("issuerCommonName")).toString(),
               QStringLiteral("morph-test.local"));
      QCOMPARE(parsed.value(QStringLiteral("publicKeyAlgorithm")).toString(),
               QStringLiteral("RSA"));
      QCOMPARE(parsed.value(QStringLiteral("publicKeyBits")).toInt(), 2048);
      QCOMPARE(parsed.value(QStringLiteral("isSelfSigned")).toBool(), true);
      QCOMPARE(parsed.value(QStringLiteral("isExpired")).toBool(), false);
      QCOMPARE(parsed.value(QStringLiteral("sha256")).toString().length(),
               95); // 32 bytes * 2 + 31 colons
      QCOMPARE(parsed.value(QStringLiteral("sha1")).toString().length(),
               59); // 20 bytes * 2 + 19 colons
      const QStringList sans =
          parsed.value(QStringLiteral("subjectAlternativeNames"))
              .toStringList();
      QVERIFY(sans.contains(QStringLiteral("DNS: morph-test.local")));
      QVERIFY(sans.contains(QStringLiteral("IP: 127.0.0.1")));
      QVERIFY(
          !parsed.value(QStringLiteral("serialNumber")).toString().isEmpty());
      QVERIFY(parsed.value(QStringLiteral("pem"))
                  .toString()
                  .contains(QStringLiteral("BEGIN CERTIFICATE")));
    }
  }

  void testPdfSaveTargetAllocation() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dlDir = dir.path() + QStringLiteral("/pdf_downloads");

    BrowserUtils utils;
    // Sanitizes forbidden chars, strips leading dots and duplicate .pdf suffix,
    // creates dir
    const QVariantMap first = utils.allocatePdfSaveTarget(
        QStringLiteral("  ..Report: Q1/Q2 \"2026\"?.pdf  "),
        QUrl(QStringLiteral("https://example.org/docs")), dlDir);
    QCOMPARE(first.value(QStringLiteral("directory")).toString(), dlDir);
    QCOMPARE(first.value(QStringLiteral("fileName")).toString(),
             QStringLiteral("Report_ Q1_Q2 _2026__.pdf"));
    QVERIFY(QDir(dlDir).exists());

    // Write file so second allocation deduplicates to " (1).pdf"
    const QString p1 = first.value(QStringLiteral("filePath")).toString();
    {
      QFile f(p1);
      QVERIFY(f.open(QIODevice::WriteOnly));
      f.write("%PDF-1.4\n%%EOF\n");
    }
    QCOMPARE(utils.fileSize(p1), qint64(15));

    const QVariantMap second = utils.allocatePdfSaveTarget(
        QStringLiteral("Report: Q1/Q2 \"2026\"?"),
        QUrl(QStringLiteral("https://example.org/docs")), dlDir);
    QCOMPARE(second.value(QStringLiteral("fileName")).toString(),
             QStringLiteral("Report_ Q1_Q2 _2026__ (1).pdf"));

    // Fallback to URL host when title is empty, and "page" when URL has no host
    const QVariantMap hostFallback = utils.allocatePdfSaveTarget(
        QString(), QUrl(QStringLiteral("https://openvk.org/")), dlDir);
    QCOMPARE(hostFallback.value(QStringLiteral("fileName")).toString(),
             QStringLiteral("openvk.org.pdf"));

    const QVariantMap emptyFallback =
        utils.allocatePdfSaveTarget(QStringLiteral("..."), QUrl(), dlDir);
    QCOMPARE(emptyFallback.value(QStringLiteral("fileName")).toString(),
             QStringLiteral("page.pdf"));

    QVERIFY(utils.removeLocalFile(p1));
    QCOMPARE(utils.fileSize(p1), qint64(0));
  }

  void testRenderSelectionToPdf() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    BrowserUtils utils;

    // Empty path or empty content must fail cleanly
    QVERIFY(!utils.renderSelectionToPdf(
        QString(), QStringLiteral("<p>Hello</p>"), QStringLiteral("Hello")));
    QVERIFY(
        !utils.renderSelectionToPdf(dir.path() + QStringLiteral("/empty.pdf"),
                                    QString(), QStringLiteral("   \n\t  ")));

    // Rich HTML selection with dark-theme inline styles, scripts, Cyrillic &
    // Latin
    const QString richPdf = dir.path() + QStringLiteral("/rich_selection.pdf");
    const QString html =
        QStringLiteral("<div style=\"color:#ffffff;background:#000000\" "
                       "class=\"dark-box\" onclick=\"evil()\">"
                       "<script>alert('XSS_MUST_NOT_APPEAR')</script>"
                       "<style>body{color:white;}</style>"
                       "<h2>Выделенный заголовок</h2>"
                       "<p>Selected <b>bold</b> paragraph with Кириллица and "
                       "<a href=\"javascript:void(0)\">safe link</a>.</p>"
                       "<ul><li>Item One</li><li>Пункт Два</li></ul>"
                       "</div>");
    const QString plain =
        QStringLiteral("Выделенный заголовок\nSelected bold paragraph with "
                       "Кириллица and safe link.\nItem One\nПункт Два");

    QVERIFY(utils.renderSelectionToPdf(
        richPdf, html, plain, QStringLiteral("Dark Article"),
        QStringLiteral("https://example.org/article"), QStringLiteral("A4"),
        false));

    QFile f1(richPdf);
    QVERIFY(f1.open(QIODevice::ReadOnly));
    const QByteArray bytes1 = f1.readAll();
    QVERIFY(bytes1.startsWith("%PDF-"));
    QVERIFY(bytes1.size() > 500);

    // Plain-text fallback in Letter Landscape with HTML metacharacters
    const QString plainPdf =
        dir.path() + QStringLiteral("/plain_selection.pdf");
    QVERIFY(utils.renderSelectionToPdf(
        plainPdf, QString(),
        QStringLiteral(
            "First line <alpha & beta>\n\nSecond paragraph: Проверка текста."),
        QStringLiteral("Plain Note"),
        QStringLiteral("https://example.org/note"), QStringLiteral("Letter"),
        true));

    QFile f2(plainPdf);
    QVERIFY(f2.open(QIODevice::ReadOnly));
    const QByteArray bytes2 = f2.readAll();
    QVERIFY(bytes2.startsWith("%PDF-"));
    QVERIFY(bytes2.size() > 500);

    // If pdftotext is installed, verify extracted text content and script
    // stripping
    QProcess pdfProc;
    pdfProc.start(QStringLiteral("pdftotext"), {richPdf, QStringLiteral("-")});
    if (pdfProc.waitForFinished(5000) && pdfProc.exitCode() == 0) {
      const QString extracted =
          QString::fromUtf8(pdfProc.readAllStandardOutput());
      QVERIFY(extracted.contains(QStringLiteral("Dark Article")));
      QVERIFY(extracted.contains(QStringLiteral("Выделенный заголовок")));
      QVERIFY(extracted.contains(QStringLiteral("Кириллица")));
      QVERIFY(extracted.contains(QStringLiteral("Item One")));
      QVERIFY(extracted.contains(QStringLiteral("Пункт Два")));
      QVERIFY(!extracted.contains(QStringLiteral("XSS_MUST_NOT_APPEAR")));
    }

    QProcess pdfProc2;
    pdfProc2.start(QStringLiteral("pdftotext"),
                   {plainPdf, QStringLiteral("-")});
    if (pdfProc2.waitForFinished(5000) && pdfProc2.exitCode() == 0) {
      const QString extracted2 =
          QString::fromUtf8(pdfProc2.readAllStandardOutput());
      QVERIFY(extracted2.contains(QStringLiteral("<alpha & beta>")));
      QVERIFY(extracted2.contains(QStringLiteral("Проверка текста.")));
    }
  }

  void testPdfPreviewAndPageRanges() {
    BrowserUtils utils;

    // 1. parsePageRanges validation
    const QVariantMap allRes = utils.parsePageRanges(QString(), 5);
    QCOMPARE(allRes.value(QStringLiteral("valid")).toBool(), true);
    QCOMPARE(allRes.value(QStringLiteral("pages")).toList().size(), 5);

    const QVariantMap multiRes =
        utils.parsePageRanges(QStringLiteral("1-2, 4, 2"), 5);
    QCOMPARE(multiRes.value(QStringLiteral("valid")).toBool(), true);
    QCOMPARE(multiRes.value(QStringLiteral("pages")).toList(),
             QVariantList({1, 2, 4}));

    const QVariantMap openEnded =
        utils.parsePageRanges(QStringLiteral("3-"), 5);
    QCOMPARE(openEnded.value(QStringLiteral("valid")).toBool(), true);
    QCOMPARE(openEnded.value(QStringLiteral("pages")).toList(),
             QVariantList({3, 4, 5}));

    const QVariantMap outOfBounds =
        utils.parsePageRanges(QStringLiteral("1, 8"), 5);
    QCOMPARE(outOfBounds.value(QStringLiteral("valid")).toBool(), false);
    QVERIFY(!outOfBounds.value(QStringLiteral("error")).toString().isEmpty());

    const QVariantMap reversed =
        utils.parsePageRanges(QStringLiteral("4-2"), 5);
    QCOMPARE(reversed.value(QStringLiteral("valid")).toBool(), false);

    const QVariantMap garbage = utils.parsePageRanges(QStringLiteral("abc"), 5);
    QCOMPARE(garbage.value(QStringLiteral("valid")).toBool(), false);

    // 2. removeLocalDirectory safety guard refuses directories outside pdf_tmp
    QTemporaryDir outsideDir;
    QVERIFY(outsideDir.isValid());
    QCOMPARE(utils.removeLocalDirectory(outsideDir.path()), false);
    QVERIFY(QDir(outsideDir.path()).exists());

    // 3. renderPdfPreviewAsync on a generated 2-page PDF
    const QString pdfPath = utils.createTempPrintPdfPath();
    QString longHtml;
    for (int i = 1; i <= 65; ++i) {
      longHtml += QStringLiteral("<p>Line %1: Предпросмотр печати Morph "
                                 "Browser — проверка многостраничного PDF.</p>")
                      .arg(i);
    }
    QVERIFY(utils.renderSelectionToPdf(
        pdfPath, longHtml, QStringLiteral("fallback"),
        QStringLiteral("Preview Unit Test"),
        QStringLiteral("https://example.org/preview"), QStringLiteral("A4"),
        false));

    QSignalSpy spy(&utils, &BrowserUtils::pdfPreviewReady);
    const QString reqId = utils.renderPdfPreviewAsync(pdfPath, 96, 10);
    QVERIFY(!reqId.isEmpty());
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.count(), 1);
    QCOMPARE(spy.at(0).at(0).toString(), reqId);

    const bool ok = spy.at(0).at(1).toBool();
    const QStringList urls = spy.at(0).at(2).toStringList();
    const int totalPages = spy.at(0).at(3).toInt();
    const QString previewDir = spy.at(0).at(4).toString();

    const bool hasRenderer =
        !QStandardPaths::findExecutable(QStringLiteral("pdftoppm")).isEmpty() ||
        !QStandardPaths::findExecutable(QStringLiteral("gs")).isEmpty() ||
        !QStandardPaths::findExecutable(QStringLiteral("mutool")).isEmpty();
    if (hasRenderer) {
      QVERIFY2(ok, qPrintable(spy.at(0).at(5).toString()));
      QVERIFY(urls.size() >= 2);
      QCOMPARE(totalPages, urls.size());
      QVERIFY(!previewDir.isEmpty());
      const QString firstPng = QUrl(urls.first()).toLocalFile();
      QImage img(firstPng);
      QVERIFY(!img.isNull());
      QVERIFY(img.height() > img.width()); // A4 Portrait
      QVERIFY(utils.removeLocalDirectory(previewDir));
      QVERIFY(!QDir(previewDir).exists());

      // 4. extractPdfPages extracts a single page cleanly when gs is available
      if (!QStandardPaths::findExecutable(QStringLiteral("gs")).isEmpty()) {
        const QString subsetPdf = utils.createTempPrintPdfPath();
        QVERIFY(utils.extractPdfPages(pdfPath, subsetPdf, QStringLiteral("2")));
        QVERIFY(utils.fileSize(subsetPdf) > 500);
        // Re-preview extracted PDF and verify it has exactly 1 page
        QSignalSpy subSpy(&utils, &BrowserUtils::pdfPreviewReady);
        const QString subReq = utils.renderPdfPreviewAsync(subsetPdf, 72, 5);
        QVERIFY(!subReq.isEmpty());
        QVERIFY(subSpy.wait(10000));
        QCOMPARE(subSpy.at(0).at(1).toBool(), true);
        QCOMPARE(subSpy.at(0).at(2).toStringList().size(), 1);
        utils.removeLocalDirectory(subSpy.at(0).at(4).toString());
        utils.removeLocalFile(subsetPdf);
        // Reject unsafe pageListSpec
        QCOMPARE(
            utils.extractPdfPages(pdfPath, subsetPdf, QStringLiteral("1;rm")),
            false);
      }
    }

    // Invalid path returns empty requestId
    QCOMPARE(
        utils.renderPdfPreviewAsync(QStringLiteral("/nonexistent/file.pdf")),
        QString());
    utils.removeLocalFile(pdfPath);
  }
};

QTEST_MAIN(BrowserUtilsTests)
#include "tst_BrowserUtilsTests.moc"
