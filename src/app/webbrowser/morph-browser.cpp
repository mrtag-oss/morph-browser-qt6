/*
 * Copyright 2013-2017 Canonical Ltd.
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

#include "morph-browser.h"
#include "bookmarks-folderlist-model.h"
#include "bookmarks-model.h"
#include "config.h"
#include "history-domainlist-model.h"
#include "history-lastvisitdatelist-model.h"
#include "history-model.h"
#include "limit-proxy-model.h"
#include "reparenter.h"
#include "searchengine.h"
#include "site-shortcuts-model.h"
#include "tabhost-client.h"
#include "tabs-model.h"
#include "text-search-filter-model.h"
#include "webgl-utils.h"
#include "widevine-plugin-helper.h"
#include "window-slot-utils.h"

// Qt
#include <QSettings>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QLoggingCategory>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTextStream>
#include <QtCore/QVariant>
#include <QtCore/QtGlobal>
#include <QtGui/QGuiApplication>
#include <QtGui/QIcon>
#include <QtQml/QQmlProperty>
#include <QtQml/QtQml>
#include <QtQuick/QQuickWindow>
#include <QtWebEngineQuick/qtwebenginequickglobal.h>

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <pthread.h>
#include <unistd.h>
#include <utility>
#include <vector>

extern char **environ;

namespace {

// Serialize environment mutations and swap `environ` to immutable snapshots
// without freeing prior arrays/entries so concurrent `getenv()` calls in
// Qt/Chromium worker threads cannot race on reallocated `__environ` pointers.
pthread_mutex_t g_environMutex = PTHREAD_MUTEX_INITIALIZER;

bool envEntryMatchesName(const char *entry, const char *name,
                         std::size_t nameLen) {
  return entry && std::strncmp(entry, name, nameLen) == 0 &&
         entry[nameLen] == '=';
}

int countEnvironEntries(char **cur) {
  int count = 0;
  if (cur) {
    while (cur[count] != nullptr) {
      ++count;
    }
  }
  return count;
}

int findEnvironIndex(char **cur, int count, const char *name,
                     std::size_t nameLen) {
  for (int i = 0; i < count; ++i) {
    if (envEntryMatchesName(cur[i], name, nameLen)) {
      return i;
    }
  }
  return -1;
}

bool publishUpsertedEnvironLocked(char **cur, int count, int matchIdx,
                                  char *entry) {
  const int nextCount = count + (matchIdx >= 0 ? 0 : 1);
  char **next = static_cast<char **>(
      std::malloc(sizeof(char *) * (static_cast<std::size_t>(nextCount) + 1)));
  if (!next) {
    return false;
  }
  for (int i = 0; i < count; ++i) {
    next[i] = (i == matchIdx) ? entry : cur[i];
  }
  if (matchIdx < 0) {
    next[count] = entry;
  }
  next[nextCount] = nullptr;
  __atomic_store_n(&environ, next, __ATOMIC_RELEASE);
  return true;
}

// Single-threaded startup helper: removes `name` from both `environ` and the
// initial stack buffer backing `/proc/<pid>/environ`.
void scrubStartupEnvVar(const char *name) {
  if (!name || name[0] == '\0') {
    return;
  }
  const std::size_t nameLen = std::strlen(name);
  std::vector<std::pair<char *, std::size_t>> toZero;
  char **cur = __atomic_load_n(&environ, __ATOMIC_RELAXED);
  if (cur) {
    for (int i = 0; cur[i] != nullptr; ++i) {
      if (envEntryMatchesName(cur[i], name, nameLen)) {
        toZero.emplace_back(cur[i], std::strlen(cur[i]));
      }
    }
  }
  unsetenv(name);
  for (const auto &item : toZero) {
    std::memset(item.first, 0, item.second);
  }
}

} // namespace

extern "C" __attribute__((visibility("default"))) int
setenv(const char *name, const char *value, int overwrite) {
  if (!name || name[0] == '\0' || std::strchr(name, '=') != nullptr) {
    errno = EINVAL;
    return -1;
  }

  const char *effectiveVal = value ? value : "";
  const std::size_t nameLen = std::strlen(name);
  const std::size_t valLen = std::strlen(effectiveVal);

  pthread_mutex_lock(&g_environMutex);
  char **cur = __atomic_load_n(&environ, __ATOMIC_RELAXED);
  const int count = countEnvironEntries(cur);
  const int matchIdx = findEnvironIndex(cur, count, name, nameLen);
  if (matchIdx >= 0 && (!overwrite || std::strcmp(cur[matchIdx] + nameLen + 1,
                                                  effectiveVal) == 0)) {
    pthread_mutex_unlock(&g_environMutex);
    return 0;
  }

  char *entry = static_cast<char *>(std::malloc(nameLen + 1 + valLen + 1));
  if (!entry) {
    pthread_mutex_unlock(&g_environMutex);
    errno = ENOMEM;
    return -1;
  }
  std::memcpy(entry, name, nameLen);
  entry[nameLen] = '=';
  std::memcpy(entry + nameLen + 1, effectiveVal, valLen + 1);

  const bool published =
      publishUpsertedEnvironLocked(cur, count, matchIdx, entry);
  if (!published) {
    std::free(entry);
    errno = ENOMEM;
  }
  pthread_mutex_unlock(&g_environMutex);
  return published ? 0 : -1;
}

extern "C" __attribute__((visibility("default"))) int
unsetenv(const char *name) {
  if (!name || name[0] == '\0' || std::strchr(name, '=') != nullptr) {
    errno = EINVAL;
    return -1;
  }

  const std::size_t nameLen = std::strlen(name);

  pthread_mutex_lock(&g_environMutex);
  char **cur = __atomic_load_n(&environ, __ATOMIC_RELAXED);
  const int count = countEnvironEntries(cur);
  int matches = 0;
  for (int i = 0; i < count; ++i) {
    if (envEntryMatchesName(cur[i], name, nameLen)) {
      ++matches;
    }
  }
  if (matches == 0) {
    pthread_mutex_unlock(&g_environMutex);
    return 0;
  }

  const int nextCount = count - matches;
  char **next = static_cast<char **>(
      std::malloc(sizeof(char *) * (static_cast<std::size_t>(nextCount) + 1)));
  if (!next) {
    pthread_mutex_unlock(&g_environMutex);
    errno = ENOMEM;
    return -1;
  }

  int outIdx = 0;
  for (int i = 0; i < count; ++i) {
    if (!envEntryMatchesName(cur[i], name, nameLen)) {
      next[outIdx++] = cur[i];
    }
  }
  next[outIdx] = nullptr;

  __atomic_store_n(&environ, next, __ATOMIC_RELEASE);
  pthread_mutex_unlock(&g_environMutex);
  return 0;
}

extern "C" __attribute__((visibility("default"))) int putenv(char *string) {
  if (!string) {
    errno = EINVAL;
    return -1;
  }

  const char *eq = std::strchr(string, '=');
  if (!eq) {
    return unsetenv(string);
  }

  const std::size_t nameLen = static_cast<std::size_t>(eq - string);
  if (nameLen == 0) {
    errno = EINVAL;
    return -1;
  }

  pthread_mutex_lock(&g_environMutex);
  char **cur = __atomic_load_n(&environ, __ATOMIC_RELAXED);
  const int count = countEnvironEntries(cur);
  const int matchIdx = findEnvironIndex(cur, count, string, nameLen);
  if (matchIdx >= 0 && cur[matchIdx] == string) {
    pthread_mutex_unlock(&g_environMutex);
    return 0;
  }

  const bool published =
      publishUpsertedEnvironLocked(cur, count, matchIdx, string);
  if (!published) {
    errno = ENOMEM;
  }
  pthread_mutex_unlock(&g_environMutex);
  return published ? 0 : -1;
}

namespace {

QString resolveExecutablePath(const char *argv0) {
  QFileInfo selfExe(QStringLiteral("/proc/self/exe"));
  if (selfExe.isSymLink()) {
    const QString target = selfExe.symLinkTarget();
    if (!target.isEmpty()) {
      return target;
    }
  }
  if (argv0 && *argv0) {
    return QFileInfo(QString::fromLocal8Bit(argv0)).canonicalFilePath();
  }
  return QString();
}

bool hasHelpArg(int argc, char **argv) {
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && (std::strcmp(argv[i], "-h") == 0 ||
                    std::strcmp(argv[i], "--help") == 0)) {
      return true;
    }
  }
  return false;
}

bool hasVersionArg(int argc, char **argv) {
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && (std::strcmp(argv[i], "-v") == 0 ||
                    std::strcmp(argv[i], "--version") == 0)) {
      return true;
    }
  }
  return false;
}

bool hasHelpOrVersionArg(int argc, char **argv) {
  return hasHelpArg(argc, argv) || hasVersionArg(argc, argv);
}

void writeUsageText(const QString &command) {
  QTextStream out(stdout);
  out << "Usage: " << command << " [-h|--help] [--inspector]"
      << " [--app-id=APP_ID] [--new-session] [URL]" << Qt::endl;
  out << "Options:" << Qt::endl;
  out << "  -h, --help         display this help message and exit" << Qt::endl;
  out << "  --inspector[=PORT] run a remote inspector on a specified port or "
      << REMOTE_INSPECTOR_PORT << " as the default port" << Qt::endl;
  out << "  --app-id=APP_ID    run the application with a specific APP_ID"
      << Qt::endl;
  out << "  --new-session      do not restore open tabs from the last session"
      << Qt::endl;
  out << "  --new-window       open (the passed URLs in) a new browser window"
      << Qt::endl;
  out << "  --incognito        open (the passed URLs in) an incognito window"
      << Qt::endl;
}

bool envPathListContains(const QByteArray &rawList, const QString &target) {
  if (rawList.isEmpty() || target.isEmpty()) {
    return false;
  }
  const QString targetCanon = QFileInfo(target).canonicalFilePath();
  const QStringList parts = QString::fromLocal8Bit(rawList).split(
      QLatin1Char(':'), Qt::SkipEmptyParts);
  for (const QString &part : parts) {
    if (part == target) {
      return true;
    }
    if (!targetCanon.isEmpty() &&
        QFileInfo(part).canonicalFilePath() == targetCanon) {
      return true;
    }
  }
  return false;
}

bool prependEnvPath(const char *name, const QStringList &dirs) {
  QStringList toPrepend;
  const QByteArray current = qgetenv(name);
  for (const QString &dir : dirs) {
    if (QDir(dir).exists() && !envPathListContains(current, dir)) {
      toPrepend << dir;
    }
  }
  if (toPrepend.isEmpty()) {
    return false;
  }
  QString updated = toPrepend.join(QLatin1Char(':'));
  if (!current.isEmpty()) {
    updated += QLatin1Char(':') + QString::fromLocal8Bit(current);
  }
  setenv(name, updated.toLocal8Bit().constData(), 1);
  return true;
}

void setEnvIfUnset(const char *name, const QString &value) {
  if (!value.isEmpty() && qEnvironmentVariableIsEmpty(name)) {
    setenv(name, value.toLocal8Bit().constData(), 1);
  }
}

bool configurePortableEnvironment(const QString &exeDir) {
  if (exeDir.isEmpty()) {
    return false;
  }
  const QFileInfo rootInfo(exeDir + QStringLiteral("/.."));
  const QString portableRoot = rootInfo.canonicalFilePath().isEmpty()
                                   ? rootInfo.absoluteFilePath()
                                   : rootInfo.canonicalFilePath();

  const QString qmlDir = portableRoot + QStringLiteral("/qml");
  const QString libDir = portableRoot + QStringLiteral("/lib");
  const QString shareDir =
      portableRoot + QStringLiteral("/share/morph-browser");
  if (!QDir(qmlDir + QStringLiteral("/Morph/Ui")).exists() ||
      !QDir(libDir).exists() || !QDir(shareDir).exists()) {
    return false;
  }

  const QString morphWebDir = qmlDir + QStringLiteral("/Morph/Web");
  const QString pluginsDir = portableRoot + QStringLiteral("/plugins");
  const QString resourcesDir = portableRoot + QStringLiteral("/resources");
  const QString localeDir = portableRoot + QStringLiteral("/share/locale");
  const QString webEngineProc = exeDir + QStringLiteral("/QtWebEngineProcess");

  const bool ldUpdated =
      prependEnvPath("LD_LIBRARY_PATH", QStringList() << libDir << morphWebDir);

  // Only expose bundled plugins directly when LD_LIBRARY_PATH was already
  // active at process start; otherwise wait until immediately before execv().
  if (!ldUpdated && QDir(pluginsDir).exists()) {
    prependEnvPath("QT_PLUGIN_PATH", QStringList() << pluginsDir);
  }
  prependEnvPath("QML_IMPORT_PATH", QStringList() << qmlDir);
  prependEnvPath("QML2_IMPORT_PATH", QStringList() << qmlDir);

  if (QFileInfo::exists(webEngineProc)) {
    setEnvIfUnset("QTWEBENGINEPROCESS_PATH", webEngineProc);
  }
  if (QDir(resourcesDir).exists()) {
    setEnvIfUnset("QTWEBENGINE_RESOURCES_PATH", resourcesDir);
  }
  setEnvIfUnset("QT_QUICK_CONTROLS_STYLE", QStringLiteral("Fusion"));
  setEnvIfUnset("MORPH_BROWSER_DIR", shareDir);
  setEnvIfUnset("MORPH_BROWSER_IMPORTS_DIR", qmlDir);
  if (QDir(localeDir).exists()) {
    setEnvIfUnset("MORPH_BROWSER_LOCALE_DIR", localeDir);
  }

  return ldUpdated;
}

bool hasExpectedDesktopHint(int argc, char **argv,
                            const QString &expectedHint) {
  const QString envHint = QString::fromLocal8Bit(qgetenv("DESKTOP_FILE_HINT"));
  const QString base = envHint.section(QLatin1Char('/'), -1);
  if (base == expectedHint) {
    return true;
  }
  for (int i = 1; i < argc; ++i) {
    if (argv[i] && std::strncmp(argv[i], "--desktop_file_hint=", 20) == 0) {
      return true;
    }
  }
  return false;
}

bool shouldSkipDesktopReexec(int argc, char **argv) {
  if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")) {
    return true;
  }
  const QByteArray platform = qgetenv("QT_QPA_PLATFORM");
  if (platform == "offscreen" || platform == "minimal") {
    return true;
  }
  if (!qEnvironmentVariableIsEmpty("MORPH_BROWSER_LOMIRI_REEXEC")) {
    return true;
  }
  for (int i = 1; i < argc; ++i) {
    if (!argv[i]) {
      continue;
    }
    if (std::strcmp(argv[i], "-h") == 0 ||
        std::strcmp(argv[i], "--help") == 0 ||
        std::strcmp(argv[i], "-v") == 0 ||
        std::strcmp(argv[i], "--version") == 0) {
      return true;
    }
    if ((std::strcmp(argv[i], "-platform") == 0 ||
         std::strcmp(argv[i], "--platform") == 0) &&
        i + 1 < argc && argv[i + 1] &&
        (std::strcmp(argv[i + 1], "offscreen") == 0 ||
         std::strcmp(argv[i + 1], "minimal") == 0)) {
      return true;
    }
    if (std::strcmp(argv[i], "-platform=offscreen") == 0 ||
        std::strcmp(argv[i], "--platform=offscreen") == 0 ||
        std::strcmp(argv[i], "-platform=minimal") == 0 ||
        std::strcmp(argv[i], "--platform=minimal") == 0) {
      return true;
    }
  }
  return false;
}

} // namespace

WebbrowserApp::WebbrowserApp(int &argc, char **argv)
    : BrowserApplication(argc, argv) {}

void WebbrowserApp::setSplashImagePath(const QString &path) {
  m_splashImagePath = path;
}

void WebbrowserApp::qmlEngineCreated(QQmlEngine *engine) {
  BrowserApplication::qmlEngineCreated(engine);
  if (engine) {
    if (TabHostClient::isGlobalEnabled()) {
      TabHostClient::instance()->takeOrAttachFaviconProvider(engine);
    }
    const QUrl url = m_splashImagePath.isEmpty()
                         ? QUrl()
                         : QUrl::fromLocalFile(m_splashImagePath);
    engine->rootContext()->setContextProperty(QStringLiteral("splashImageUrl"),
                                              url);
  }
}

void WebbrowserApp::qmlEngineComponentsLoaded(QQmlEngine *engine) {
  BrowserApplication::qmlEngineComponentsLoaded(engine);
  if (engine && TabHostClient::isGlobalEnabled()) {
    // Re-attach after QML module imports (notably QtWebEngineQuickPlugin,
    // which registers its own "favicon" provider on import and replaces any
    // earlier provider registered before component loading).
    TabHostClient::instance()->takeOrAttachFaviconProvider(engine);
  }
}

#define MAKE_SINGLETON_FACTORY(type)                                           \
  static QObject *type##_singleton_factory(QQmlEngine *engine,                 \
                                           QJSEngine *scriptEngine) {          \
    Q_UNUSED(engine);                                                          \
    Q_UNUSED(scriptEngine);                                                    \
    return new type();                                                         \
  }

MAKE_SINGLETON_FACTORY(BookmarksModel)
MAKE_SINGLETON_FACTORY(HistoryModel)
MAKE_SINGLETON_FACTORY(Reparenter)
MAKE_SINGLETON_FACTORY(SiteShortcutsModel)

bool WebbrowserApp::initialize() {
  TabHostClient::setGlobalEnabled(
      qEnvironmentVariable("MORPH_DISABLE_TAB_HOST") != QLatin1String("1"));
  const char *uri = "webbrowserapp.private";
  qmlRegisterSingletonType<HistoryModel>(uri, 0, 1, "HistoryModel",
                                         HistoryModel_singleton_factory);
  qmlRegisterType<HistoryDomainListModel>(uri, 0, 1, "HistoryDomainListModel");
  qmlRegisterType<HistoryLastVisitDateListModel>(
      uri, 0, 1, "HistoryLastVisitDateListModel");
  qmlRegisterType<LimitProxyModel>(uri, 0, 1, "LimitProxyModel");
  qmlRegisterType<TabsModel>(uri, 0, 1, "TabsModel");
  qmlRegisterSingletonType<BookmarksModel>(uri, 0, 1, "BookmarksModel",
                                           BookmarksModel_singleton_factory);
  qmlRegisterType<BookmarksFolderListModel>(uri, 0, 1,
                                            "BookmarksFolderListModel");
  qmlRegisterType<SearchEngine>(uri, 0, 1, "SearchEngine");
  qmlRegisterType<TextSearchFilterModel>(uri, 0, 1, "TextSearchFilterModel");
  qmlRegisterSingletonType<Reparenter>(uri, 0, 1, "Reparenter",
                                       Reparenter_singleton_factory);
  qmlRegisterSingletonType<SiteShortcutsModel>(
      uri, 0, 1, "SiteShortcutsModel", SiteShortcutsModel_singleton_factory);

  const QString filePath =
      UbuntuBrowserDirectory() + "/webbrowser/morph-browser.qml";

  const QString singletonAppId =
      windowSlot() >= 2
          ? QStringLiteral("morph-browser_win-%1_1").arg(windowSlot())
          : QString();

  if (BrowserApplication::initialize(filePath, QStringLiteral("morph-browser"),
                                     singletonAppId)) {
    // QtWebEngine::initialize();

    WidevinePluginHelper::configureChromiumWidevineFlag();

    QStringList searchEnginesSearchPaths;
    searchEnginesSearchPaths
        << QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
               "/searchengines";
    searchEnginesSearchPaths
        << UbuntuBrowserDirectory() + "/webbrowser/searchengines";
    m_engine->rootContext()->setContextProperty("searchEnginesSearchPaths",
                                                searchEnginesSearchPaths);

    m_engine->rootContext()->setContextProperty("__platformName",
                                                platformName());

    m_component->completeCreate();

    QVariantList urls;
    Q_FOREACH (const QUrl &url, this->urls()) {
      urls.append(url);
    }
    bool newSession = m_arguments.contains(QStringLiteral("--new-session"));
    bool incognito = m_arguments.contains(QStringLiteral("--incognito"));
    QString tabHandoffFile;
    qulonglong tabAttachId = 0;
    for (int i = 0; i < m_arguments.size(); ++i) {
      const QString &arg = m_arguments.at(i);
      if (arg.startsWith(QStringLiteral("--tab-handoff="))) {
        tabHandoffFile = arg.mid(14);
      } else if (arg == QStringLiteral("--tab-handoff") &&
                 (i + 1) < m_arguments.size()) {
        tabHandoffFile = m_arguments.at(++i);
      } else if (arg.startsWith(QStringLiteral("--tab-attach="))) {
        tabAttachId = arg.mid(13).toULongLong();
      } else if (arg == QStringLiteral("--tab-attach") &&
                 (i + 1) < m_arguments.size()) {
        tabAttachId = m_arguments.at(++i).toULongLong();
      }
    }
    QMetaObject::invokeMethod(
        m_object, "init", Q_ARG(QVariant, QVariant(urls)),
        Q_ARG(QVariant, newSession), Q_ARG(QVariant, incognito),
        Q_ARG(QVariant, tabHandoffFile),
        Q_ARG(QVariant, static_cast<qulonglong>(tabAttachId)));

    return true;
  } else {
    return false;
  }
}

void WebbrowserApp::printUsage() const {
  const QString command =
      QFileInfo(QCoreApplication::applicationFilePath()).fileName();
  writeUsageText(command);
}

void WebbrowserApp::onNewInstanceLaunched(const QStringList &arguments) const {
  bool newWindow = false;
  bool incognito = false;
  QVariantList urls;
  Q_FOREACH (const QString &argument, arguments) {
    if (argument == QStringLiteral("--new-window") ||
        argument == QStringLiteral("--new-session")) {
      newWindow = true;
    } else if (argument == QStringLiteral("--incognito")) {
      incognito = true;
    } else if (!argument.startsWith(QStringLiteral("-"))) {
      QUrl url = QUrl::fromUserInput(argument);
      if (url.isValid()) {
        urls.append(url);
      }
    }
  }
  // Launching the browser again with no URL (e.g. via run.sh or desktop icon)
  // should open an additional window so multiple browser windows can be used
  // simultaneously.
  if (urls.isEmpty()) {
    newWindow = true;
  }
  QMetaObject::invokeMethod(
      m_object, "openUrls", Q_ARG(QVariant, QVariant(urls)),
      Q_ARG(QVariant, newWindow), Q_ARG(QVariant, incognito));
}

int main(int argc, char **argv) {
  const QString exePath = resolveExecutablePath(argc > 0 ? argv[0] : nullptr);
  if (hasHelpArg(argc, argv)) {
    const QString fallbackName = (argc > 0 && argv[0])
                                     ? QString::fromLocal8Bit(argv[0])
                                     : QStringLiteral("morph-browser");
    const QString cmd =
        QFileInfo(exePath.isEmpty() ? fallbackName : exePath).fileName();
    writeUsageText(cmd);
    return 0;
  }
  if (hasVersionArg(argc, argv)) {
    QTextStream out(stdout);
    out << "morph-browser " << QStringLiteral(MORPH_BROWSER_VERSION) << " (Qt "
        << QString::fromLatin1(qVersion()) << ")" << Qt::endl;
    return 0;
  }

  const QString exeDir =
      exePath.isEmpty() ? QString() : QFileInfo(exePath).absolutePath();
  const QString iconPath = Morph::resolveBrowserAssetPath(
      exeDir, QStringLiteral("morph-browser.svg"));
  const QString splashPath = Morph::resolveBrowserAssetPath(
      exeDir, QStringLiteral("morph-browser-splash.svg"));
  const QString execTarget = Morph::resolveDesktopExecTarget(exePath, exeDir);

  const bool helpOrVersion = hasHelpOrVersionArg(argc, argv);
  const bool skipReexec = shouldSkipDesktopReexec(argc, argv);
  const bool needLdReexec = configurePortableEnvironment(exeDir);

  int windowSlot = 1;
  int slotLockFd = -1;
  QString slotDesktopPath;
  QString effectiveDesktopId =
      helpOrVersion ? QString() : Morph::desktopIdForSlot(1);

  if (!helpOrVersion) {
    const QString dataHome = Morph::resolveDataHome();
    const QString appsDir = dataHome.isEmpty()
                                ? QString()
                                : (dataHome + QStringLiteral("/applications"));
    const QString baseAppDataDir =
        dataHome.isEmpty()
            ? QString()
            : (dataHome + QStringLiteral("/morph-browser/morph-browser"));
    const QString lockDir =
        baseAppDataDir.isEmpty()
            ? QString()
            : (baseAppDataDir + QStringLiteral("/window-profiles"));

    bool adoptedInheritedSlot = false;
    if (qEnvironmentVariableIsSet("MORPH_WINDOW_LOCK_FD") &&
        qEnvironmentVariableIsSet("MORPH_WINDOW_SLOT")) {
      bool okSlot = false;
      bool okFd = false;
      const int envSlot =
          qEnvironmentVariableIntValue("MORPH_WINDOW_SLOT", &okSlot);
      const int envFd =
          qEnvironmentVariableIntValue("MORPH_WINDOW_LOCK_FD", &okFd);
      if (okSlot && okFd && envSlot >= 1 && Morph::adoptSlotLockFd(envFd)) {
        windowSlot = envSlot;
        slotLockFd = envFd;
        adoptedInheritedSlot = true;
      }
    }
    scrubStartupEnvVar("MORPH_WINDOW_LOCK_FD");

    if (!adoptedInheritedSlot && !lockDir.isEmpty()) {
      QStringList args;
      for (int i = 1; i < argc; ++i) {
        if (argv[i]) {
          args.append(QString::fromLocal8Bit(argv[i]));
        }
      }

      if (!Morph::wantsSeparateNewWindowLaunch(args)) {
        const QString slot1Lock = Morph::slotLockFilePath(lockDir, 1);
        if (Morph::tryAcquireSlotLock(slot1Lock, slotLockFd)) {
          windowSlot = 1;
        } else {
          windowSlot = -1;
          const QString primarySocket =
              baseAppDataDir + QStringLiteral("/morph-browser/SingletonSocket");
          const QString fallbackSocket =
              baseAppDataDir + QStringLiteral("/SingletonSocket");
          QElapsedTimer fwdTimer;
          fwdTimer.start();
          while (fwdTimer.elapsed() < 3000) {
            if (Morph::forwardArgsToPrimarySingletonSocket(primarySocket, args,
                                                           400) ||
                Morph::forwardArgsToPrimarySingletonSocket(fallbackSocket, args,
                                                           100)) {
              return 0;
            }
            if (!Morph::isSlotLockHeld(slot1Lock)) {
              if (Morph::tryAcquireSlotLock(slot1Lock, slotLockFd)) {
                windowSlot = 1;
                break;
              }
            }
            ::usleep(30000);
          }
          if (windowSlot < 0) {
            windowSlot = Morph::acquireLowestFreeSlot(lockDir, 1, slotLockFd);
          }
        }
      } else {
        windowSlot = Morph::acquireLowestFreeSlot(lockDir, 1, slotLockFd);
      }

      if (windowSlot < 1) {
        windowSlot = 1;
      }
      if (!appsDir.isEmpty()) {
        Morph::cleanupStaleWindowSlotDesktopFiles(appsDir, lockDir, windowSlot);
        slotDesktopPath = Morph::writeQt6DesktopEntry(
            appsDir, execTarget, iconPath, splashPath, windowSlot);
      }
    } else if (!appsDir.isEmpty()) {
      slotDesktopPath = Morph::writeQt6DesktopEntry(
          appsDir, execTarget, iconPath, splashPath, windowSlot);
    }

    setenv("MORPH_WINDOW_SLOT", QByteArray::number(windowSlot).constData(), 1);

    const QString preferredHint = Morph::desktopFileNameForSlot(windowSlot);
    const QString expectedHint =
        Morph::resolveCompositorSafeDesktopHint(preferredHint);
    if (!expectedHint.isEmpty()) {
      effectiveDesktopId = QFileInfo(expectedHint).completeBaseName();
    } else {
      effectiveDesktopId.clear();
    }
    if (!skipReexec && !exePath.isEmpty()) {
      const QString currentEnvHint =
          QString::fromLocal8Bit(qgetenv("DESKTOP_FILE_HINT"))
              .section(QLatin1Char('/'), -1);
      const bool needHintReexec =
          expectedHint.isEmpty()
              ? !currentEnvHint.isEmpty()
              : !hasExpectedDesktopHint(argc, argv, expectedHint);
      if (needLdReexec || needHintReexec) {
        const QByteArray prevPluginPath = qgetenv("QT_PLUGIN_PATH");
        const bool pluginWasSet = qEnvironmentVariableIsSet("QT_PLUGIN_PATH");
        const QString pluginsDir =
            QFileInfo(exeDir + QStringLiteral("/../plugins"))
                .absoluteFilePath();
        if (QDir(pluginsDir).exists()) {
          prependEnvPath("QT_PLUGIN_PATH", QStringList() << pluginsDir);
        }
        if (expectedHint.isEmpty()) {
          unsetenv("DESKTOP_FILE_HINT");
        } else if (needHintReexec) {
          setenv("DESKTOP_FILE_HINT", expectedHint.toUtf8().constData(), 1);
        }
        if (slotLockFd >= 0 && Morph::setFdCloexec(slotLockFd, false)) {
          setenv("MORPH_WINDOW_LOCK_FD",
                 QByteArray::number(slotLockFd).constData(), 1);
        }
        setenv("MORPH_BROWSER_LOMIRI_REEXEC", "1", 1);
        const QByteArray exeBytes = exePath.toLocal8Bit();
        execv(exeBytes.constData(), argv);
        Morph::setFdCloexec(slotLockFd, true);
        scrubStartupEnvVar("MORPH_WINDOW_LOCK_FD");
        if (pluginWasSet) {
          setenv("QT_PLUGIN_PATH", prevPluginPath.constData(), 1);
        } else {
          unsetenv("QT_PLUGIN_PATH");
        }
      }
    }
  }

  qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
  qputenv("QT_AUTO_SCREEN_SCALE_FACTOR", "true");
  // Avoid Qt 6.12 threaded QSGRenderThread ConnectionData races when closing
  // tabs/popups on Wayland/EGL.
  if (!qEnvironmentVariableIsSet("QSG_RENDER_LOOP")) {
    qputenv("QSG_RENDER_LOOP", "basic");
  }
  // Pre-seed QtWebEngine Wayland/GL defaults while single-threaded so worker
  // threads avoid unnecessary late updates. Only force EGL_PLATFORM=wayland
  // when not explicitly running on X11/xcb.
  const QByteArray qpaPlatform = qgetenv("QT_QPA_PLATFORM").trimmed();
  const bool explicitXcb = (qpaPlatform == "xcb" || qpaPlatform.startsWith("xcb;"));
  if (!qEnvironmentVariableIsSet("EGL_PLATFORM") &&
      !explicitXcb &&
      qEnvironmentVariableIsSet("WAYLAND_DISPLAY")) {
    qputenv("EGL_PLATFORM", "wayland");
  }
  if (!qEnvironmentVariableIsSet("force_s3tc_enable")) {
    qputenv("force_s3tc_enable", "true");
  }
  QCoreApplication::setOrganizationName("morph-browser");
  QCoreApplication::setApplicationName("morph-browser");

  if (WidevinePluginHelper::configureChromiumWidevineFlag()) {
    qWarning() << "Widevine enabled at startup with path:"
               << WidevinePluginHelper::getWidevineLibPath();
  }

  // Disable touch-events in Chromium by default on desktop/VMs so that mouse
  // drag is never converted into touch pan/flick gestures and text selection
  // works smoothly.
  QByteArray chromiumFlags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
  if (!chromiumFlags.contains("--touch-events")) {
    if (!chromiumFlags.isEmpty()) {
      chromiumFlags += " ";
    }
    chromiumFlags += "--touch-events=disabled";
    qputenv("QTWEBENGINE_CHROMIUM_FLAGS", chromiumFlags);
  }
  Morph::configureWebGLForProcess();

  const int requestedCdpPort =
      qEnvironmentVariableIntValue("QTWEBENGINE_REMOTE_DEBUGGING");
  if (requestedCdpPort > 0 &&
      qEnvironmentVariable("MORPH_DISABLE_TAB_HOST") != QLatin1String("1")) {
    TabHostClient::setPreferredCdpPort(requestedCdpPort);
    unsetenv("QTWEBENGINE_REMOTE_DEBUGGING");
  }

  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
  QtWebEngineQuick::initialize();
  WebbrowserApp app(argc, argv);
  app.setWindowSlot(windowSlot, slotLockFd, slotDesktopPath);
  app.setSplashImagePath(splashPath);
  if (!effectiveDesktopId.isEmpty()) {
    QGuiApplication::setDesktopFileName(effectiveDesktopId);
  }
  if (!iconPath.isEmpty()) {
    app.setWindowIcon(QIcon(iconPath));
  }

#ifndef QT_DEBUG
  // Reduce the amount of logging to the console
  QLoggingCategory::setFilterRules(QStringLiteral("*.debug=false\n"
                                                  "*.info=false\n"));
#endif
  if (app.initialize()) {
    return app.run();
  } else {
    return 0;
  }
}
