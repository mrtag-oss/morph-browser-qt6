/*
 * Copyright 2020 UBports Foundation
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

#include "browser-utils.h"
#include "child-environment.h"
#include "desktop-app-utils.h"
#include "device-mode-utils.h"
#include "webgl-utils.h"
#include "shared-cookie-sync.h"
#include "shared-localstorage-sync.h"
#include "tabhost-client.h"
#include "tabhost-ipc.h"
#include "window-slot-utils.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCollator>
#include <QColor>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QCursor>
#include <QDataStream>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QDrag>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QHeaderView>
#include <QImage>
#include <QImageReader>
#include <QInputDevice>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLibrary>
#include <QLineEdit>
#include <QListView>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLocale>
#include <QLockFile>
#include <QMimeData>
#include <QMimeDatabase>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QQuickItem>
#include <QQuickWebEngineProfile>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QSslCertificate>
#include <QSslCipher>
#include <QSslConfiguration>
#include <QSslError>
#include <QSslKey>
#include <QSslSocket>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTextDocument>
#include <QTextStream>
#include <QTimer>
#include <QTreeView>
#include <QUuid>
#include <QWheelEvent>
#include <QWindow>
#include <QtEndian>
#include <QtPrintSupport/QPrinterInfo>
#include <QtWebEngineCore/QWebEngineCookieStore>
#include <QtWebEngineCore/QWebEngineHistory>
#include <QtWebEngineCore/QWebEngineHistoryItem>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstring>
#include <memory>

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {
bool startDetachedSanitized(const QString &program, const QStringList &args) {
  if (program.isEmpty()) {
    return false;
  }
  QProcess proc;
  proc.setProgram(program);
  proc.setArguments(args);
  proc.setWorkingDirectory(QDir::homePath());
  proc.setProcessEnvironment(Morph::sanitizedChildEnvironment());
  return proc.startDetached();
}

struct SchemeMimeAssociations {
  QString defaultDesktopId;
  QStringList orderedDesktopIds;
};

struct DefaultBrowserState {
  bool isDefault = false;
  QString defaultDesktopId;
  QString displayName;
};

QString canonicalPathOrAbs(const QString &path) {
  if (path.isEmpty()) {
    return QString();
  }
  const QFileInfo fi(path);
  const QString canon = fi.canonicalFilePath();
  return canon.isEmpty() ? fi.absoluteFilePath() : canon;
}

bool desktopEntryMatchesCurrentBrowser(const Morph::DesktopAppEntry &entry) {
  const QStringList tokens = Morph::splitExecLine(entry.execLine);
  if (tokens.isEmpty()) {
    return false;
  }

  QString program = tokens.first();
  if (!QFileInfo(program).isAbsolute()) {
    program = QStandardPaths::findExecutable(program);
  }
  const QString canonProgram = canonicalPathOrAbs(program);
  if (canonProgram.isEmpty()) {
    return false;
  }

  const QString exePath = QCoreApplication::applicationFilePath();
  const QString exeDir = QCoreApplication::applicationDirPath();
  const QString execTarget = Morph::resolveDesktopExecTarget(exePath, exeDir);
  const QString canonTarget = canonicalPathOrAbs(execTarget);
  const QString canonExe = canonicalPathOrAbs(exePath);

  return canonProgram == canonTarget || canonProgram == canonExe;
}

bool writeDefaultToMimeappsFile(const QString &mimeType,
                                const QString &desktopId) {
  const QString normalizedMime = mimeType.trimmed().toLower();
  if (normalizedMime.isEmpty() || desktopId.isEmpty()) {
    return false;
  }

  QString cfgHome = qEnvironmentVariable("XDG_CONFIG_HOME");
  if (cfgHome.isEmpty()) {
    cfgHome = QDir::homePath() + QStringLiteral("/.config");
  }
  if (!QDir().mkpath(cfgHome)) {
    return false;
  }

  const QString mimeappsPath = cfgHome + QStringLiteral("/mimeapps.list");
  QStringList lines;
  QFile existing(mimeappsPath);
  if (existing.exists()) {
    if (!existing.open(QIODevice::ReadOnly | QIODevice::Text)) {
      return false;
    }
    QTextStream in(&existing);
    while (!in.atEnd()) {
      lines.append(in.readLine());
    }
    existing.close();
  }

  const QString targetLine = normalizedMime + QLatin1Char('=') + desktopId;
  int defaultHeaderIdx = -1;
  int nextSectionIdx = lines.size();
  int existingKeyIdx = -1;

  for (int i = 0; i < lines.size(); ++i) {
    const QString trimmed = lines.at(i).trimmed();
    if (trimmed.startsWith(QLatin1Char('[')) &&
        trimmed.endsWith(QLatin1Char(']'))) {
      if (defaultHeaderIdx == -1) {
        if (trimmed == QLatin1String("[Default Applications]")) {
          defaultHeaderIdx = i;
        }
      } else {
        nextSectionIdx = i;
        break;
      }
      continue;
    }
    if (defaultHeaderIdx != -1) {
      const int eq = trimmed.indexOf(QLatin1Char('='));
      if (eq > 0 && trimmed.left(eq).trimmed().toLower() == normalizedMime) {
        existingKeyIdx = i;
      }
    }
  }

  if (defaultHeaderIdx == -1) {
    if (!lines.isEmpty() && !lines.last().trimmed().isEmpty()) {
      lines.append(QString());
    }
    lines.append(QStringLiteral("[Default Applications]"));
    lines.append(targetLine);
  } else if (existingKeyIdx != -1) {
    lines[existingKeyIdx] = targetLine;
  } else {
    lines.insert(nextSectionIdx, targetLine);
  }

  QSaveFile out(mimeappsPath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
    return false;
  }
  const QByteArray payload =
      (lines.join(QLatin1Char('\n')) + QLatin1Char('\n')).toUtf8();
  if (out.write(payload) != payload.size() || !out.commit()) {
    return false;
  }
  return true;
}

QString readDefaultFromMimeappsFiles(const QString &mimeType) {
  QStringList candidates;
  const QString cfgHome = qEnvironmentVariable("XDG_CONFIG_HOME").isEmpty()
                              ? QDir::homePath() + QStringLiteral("/.config")
                              : qEnvironmentVariable("XDG_CONFIG_HOME");
  const QString desktopEnv =
      qEnvironmentVariable("XDG_CURRENT_DESKTOP").toLower();
  if (!desktopEnv.isEmpty()) {
    for (const QString &d :
         desktopEnv.split(QLatin1Char(':'), Qt::SkipEmptyParts)) {
      candidates.append(cfgHome + QStringLiteral("/%1-mimeapps.list").arg(d));
    }
  }
  candidates.append(cfgHome + QStringLiteral("/mimeapps.list"));

  const QString dataHome =
      qEnvironmentVariable("XDG_DATA_HOME").isEmpty()
          ? QDir::homePath() + QStringLiteral("/.local/share")
          : qEnvironmentVariable("XDG_DATA_HOME");
  candidates.append(dataHome + QStringLiteral("/applications/mimeapps.list"));
  candidates.append(QStringLiteral("/etc/xdg/mimeapps.list"));

  for (const QString &path : candidates) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      continue;
    }
    bool inDefaultSection = false;
    QTextStream in(&file);
    while (!in.atEnd()) {
      const QString line = in.readLine().trimmed();
      if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
        continue;
      }
      if (line.startsWith(QLatin1Char('['))) {
        inDefaultSection = (line == QLatin1String("[Default Applications]"));
        continue;
      }
      if (!inDefaultSection) {
        continue;
      }
      const int eq = line.indexOf(QLatin1Char('='));
      if (eq > 0 && line.left(eq).trimmed().toLower() == mimeType) {
        const QStringList vals =
            line.mid(eq + 1).split(QLatin1Char(';'), Qt::SkipEmptyParts);
        if (!vals.isEmpty()) {
          return vals.first().trimmed();
        }
      }
    }
  }
  return QString();
}

SchemeMimeAssociations queryMimeAssociations(const QString &mimeType) {
  SchemeMimeAssociations result;
  const QString normalizedMime = mimeType.trimmed().toLower();
  if (normalizedMime.isEmpty()) {
    return result;
  }

  const QString gioPath = QStandardPaths::findExecutable(QStringLiteral("gio"));
  if (!gioPath.isEmpty()) {
    QProcess proc;
    QProcessEnvironment env = Morph::sanitizedChildEnvironment();
    env.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    proc.setProcessEnvironment(env);
    proc.start(gioPath, {QStringLiteral("mime"), normalizedMime});
    if (proc.waitForFinished(1500) &&
        proc.exitStatus() == QProcess::NormalExit) {
      const QString output = QString::fromUtf8(proc.readAllStandardOutput());
      const QStringList lines = output.split(QLatin1Char('\n'));
      for (const QString &rawLine : lines) {
        const QString trimmed = rawLine.trimmed();
        if (trimmed.isEmpty()) {
          continue;
        }
        if (trimmed.startsWith(QLatin1String("Default application"),
                               Qt::CaseInsensitive)) {
          const int colon = trimmed.indexOf(QLatin1Char(':'));
          if (colon != -1) {
            const QString id = trimmed.mid(colon + 1).trimmed();
            if (id.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
              result.defaultDesktopId = id;
            }
          }
        } else if ((rawLine.startsWith(QLatin1Char('\t')) ||
                    rawLine.startsWith(QLatin1String("  "))) &&
                   trimmed.endsWith(QLatin1String(".desktop"),
                                    Qt::CaseInsensitive)) {
          if (!result.orderedDesktopIds.contains(trimmed)) {
            result.orderedDesktopIds.append(trimmed);
          }
        }
      }
    }
  }

  if (result.defaultDesktopId.isEmpty() && gioPath.isEmpty()) {
    const QString xdgMimePath =
        QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
    if (!xdgMimePath.isEmpty()) {
      QProcess proc;
      proc.setProcessEnvironment(Morph::sanitizedChildEnvironment());
      proc.start(xdgMimePath, {QStringLiteral("query"),
                               QStringLiteral("default"), normalizedMime});
      if (proc.waitForFinished(1500) &&
          proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
        const QString id =
            QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
        if (id.endsWith(QLatin1String(".desktop"), Qt::CaseInsensitive)) {
          result.defaultDesktopId = id;
        }
      }
    }
  }

  if (result.defaultDesktopId.isEmpty()) {
    result.defaultDesktopId = readDefaultFromMimeappsFiles(normalizedMime);
  }
  return result;
}

SchemeMimeAssociations querySchemeMimeAssociations(const QString &scheme) {
  return queryMimeAssociations(QStringLiteral("x-scheme-handler/") + scheme);
}

bool setDefaultMimeHandler(const QString &mimeType, const QString &desktopId) {
  const QString normalizedMime = mimeType.trimmed().toLower();
  if (normalizedMime.isEmpty() || desktopId.isEmpty()) {
    return false;
  }
  const QProcessEnvironment env = Morph::sanitizedChildEnvironment();

  const QString gioPath = QStandardPaths::findExecutable(QStringLiteral("gio"));
  if (!gioPath.isEmpty()) {
    QProcess proc;
    proc.setProcessEnvironment(env);
    proc.start(gioPath, {QStringLiteral("mime"), normalizedMime, desktopId});
    if (proc.waitForFinished(2000) &&
        proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
      return true;
    }
  }

  const QString xdgMimePath =
      QStandardPaths::findExecutable(QStringLiteral("xdg-mime"));
  if (!xdgMimePath.isEmpty()) {
    QProcess proc;
    proc.setProcessEnvironment(env);
    proc.start(xdgMimePath,
               {QStringLiteral("default"), desktopId, normalizedMime});
    if (proc.waitForFinished(2000) &&
        proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0) {
      return true;
    }
  }

  return writeDefaultToMimeappsFile(normalizedMime, desktopId);
}

bool setDefaultSchemeHandler(const QString &scheme, const QString &desktopId) {
  if (scheme.isEmpty()) {
    return false;
  }
  return setDefaultMimeHandler(QStringLiteral("x-scheme-handler/") + scheme,
                               desktopId);
}

bool hasDesktopEnvironment(const QStringList &desktops, const char *name) {
  return std::any_of(
      desktops.cbegin(), desktops.cend(), [name](const QString &entry) {
        return entry.compare(QLatin1String(name), Qt::CaseInsensitive) == 0;
      });
}

bool isDefaultBrowserDesktopCandidate(const QString &desktopId) {
  return desktopId.compare(Morph::defaultBrowserDesktopId(),
                           Qt::CaseInsensitive) == 0 ||
         desktopId.compare(Morph::hiddenDefaultBrowserDesktopId(),
                           Qt::CaseInsensitive) == 0;
}

bool findSystemVisibleMorphDesktopEntry(const QString &userAppsDir,
                                        Morph::DesktopAppEntry &outEntry) {
  const QString cleanUserApps = canonicalPathOrAbs(userAppsDir);
  const QString targetName = Morph::defaultBrowserDesktopId();
  for (const QString &dir : Morph::desktopSearchDirs()) {
    if (!cleanUserApps.isEmpty() && canonicalPathOrAbs(dir) == cleanUserApps) {
      continue;
    }
    const QString candidate = QDir(dir).filePath(targetName);
    if (QFileInfo::exists(candidate) &&
        Morph::parseDesktopFile(candidate, outEntry, false)) {
      return true;
    }
  }
  return false;
}

void removeGeneratedDefaultDesktopIfPresent(const QString &desktopPath) {
  QFile f(desktopPath);
  if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
    return;
  }
  const QByteArray raw = f.readAll();
  f.close();
  if (raw.contains("StartupWMClass=morph-browser") &&
      raw.contains("MimeType=")) {
    QFile::remove(desktopPath);
  }
}

DefaultBrowserState inspectDefaultBrowserState() {
  DefaultBrowserState state;
  const QString httpDefault =
      queryMimeAssociations(QStringLiteral("x-scheme-handler/http"))
          .defaultDesktopId;
  const QString httpsDefault =
      queryMimeAssociations(QStringLiteral("x-scheme-handler/https"))
          .defaultDesktopId;
  const QString htmlDefault =
      queryMimeAssociations(QStringLiteral("text/html")).defaultDesktopId;

  state.defaultDesktopId = httpDefault;

  const bool mimesMatchMorph =
      !httpDefault.isEmpty() && isDefaultBrowserDesktopCandidate(httpDefault) &&
      httpsDefault.compare(httpDefault, Qt::CaseInsensitive) == 0 &&
      htmlDefault.compare(httpDefault, Qt::CaseInsensitive) == 0;

  if (mimesMatchMorph) {
    Morph::DesktopAppEntry morphEntry;
    if (Morph::findDesktopEntryById(httpDefault, morphEntry, true, true) &&
        desktopEntryMatchesCurrentBrowser(morphEntry)) {
      state.isDefault = true;

      const QStringList desktops =
          qEnvironmentVariable("XDG_CURRENT_DESKTOP")
              .split(QLatin1Char(':'), Qt::SkipEmptyParts);
      const bool needXdgSettingsCheck =
          hasDesktopEnvironment(desktops, "KDE") ||
          hasDesktopEnvironment(desktops, "XFCE") ||
          !qEnvironmentVariableIsEmpty("BROWSER");
      if (needXdgSettingsCheck) {
        const QString xdgSettingsPath =
            QStandardPaths::findExecutable(QStringLiteral("xdg-settings"));
        if (!xdgSettingsPath.isEmpty()) {
          QProcess proc;
          proc.setProcessEnvironment(Morph::sanitizedChildEnvironment());
          proc.start(xdgSettingsPath, {QStringLiteral("check"),
                                       QStringLiteral("default-web-browser"),
                                       morphEntry.desktopId});
          if (proc.waitForFinished(2000) &&
              proc.exitStatus() == QProcess::NormalExit &&
              proc.exitCode() == 0) {
            const QString answer =
                QString::fromUtf8(proc.readAllStandardOutput())
                    .trimmed()
                    .toLower();
            if (answer == QLatin1String("no")) {
              state.isDefault = false;
            }
          }
        }
      }
    }
  }

  if (!state.isDefault && !httpDefault.isEmpty() &&
      !Morph::isSelfDesktopId(httpDefault)) {
    Morph::DesktopAppEntry other;
    if (Morph::findDesktopEntryById(httpDefault, other, true, false) &&
        !other.name.isEmpty()) {
      state.displayName = other.name;
    }
  }
  return state;
}

QVariantMap makeAppVariant(const Morph::DesktopAppEntry &entry,
                           const QString &fallbackIconUrl, bool isDefault) {
  QString iconUrl = Morph::resolveDesktopIconUrl(entry.iconName);
  if (iconUrl.isEmpty()) {
    iconUrl = fallbackIconUrl;
  }
  QVariantMap map;
  map.insert(QStringLiteral("desktopId"), entry.desktopId);
  map.insert(QStringLiteral("name"), entry.name);
  map.insert(QStringLiteral("iconSource"), iconUrl);
  map.insert(QStringLiteral("isDefault"), isDefault);
  return map;
}
} // namespace

double BrowserUtils::s_currentZoomFactor = 1.0;
bool BrowserUtils::s_desktopMode = false;
bool BrowserUtils::s_desktopModeExplicitlySet = false;
bool BrowserUtils::s_sendingSyntheticWheel = false;

namespace {
bool s_autoscrollOverrideCursorActive = false;
}

BrowserUtils::BrowserUtils(QObject *parent) : QObject(parent) {
  if (!s_desktopModeExplicitlySet) {
    s_desktopMode = Morph::detectCurrentDesktopEnvironment();
  }
}

BrowserUtils::~BrowserUtils() {
  clearAutoscrollCursor();
  if (m_tabTransferServer) {
    m_tabTransferServer->close();
    m_tabTransferServer->deleteLater();
    m_tabTransferServer = nullptr;
  }
  if (!m_tabTransferServerPath.isEmpty()) {
    QLocalServer::removeServer(m_tabTransferServerPath);
    QFile::remove(m_tabTransferServerPath);
  }
  qDeleteAll(m_pendingExportSockets);
  m_pendingExportSockets.clear();
  qDeleteAll(m_pendingDropSockets);
  m_pendingDropSockets.clear();
  m_pendingInProcessDrops.clear();
  m_registeredDropWindows.clear();
  const auto activeDialogs = m_activeWebFileDialogs.values();
  m_activeWebFileDialogs.clear();
  for (const QPointer<QFileDialog> &dlg : activeDialogs) {
    if (dlg) {
      dlg->disconnect(this);
      dlg->close();
      dlg->deleteLater();
    }
  }
  const QStringList previewIds = m_activePdfPreviews.keys();
  for (const QString &reqId : previewIds) {
    cancelPdfPreview(reqId);
  }
  releaseIncognitoSession();
  for (QProcess *proc : findChildren<QProcess *>()) {
    // Detach signal handlers before teardown so waiting/killing does not
    // trigger fallback external-launch callbacks during shutdown.
    proc->disconnect(this);
    if (proc->state() != QProcess::NotRunning) {
      proc->waitForFinished(1000);
      if (proc->state() != QProcess::NotRunning) {
        proc->kill();
        proc->waitForFinished(200);
      }
    }
  }
}

Morph::SharedLocalStorageSync *
BrowserUtils::lsSyncForMode(bool incognito) const {
  return incognito ? m_incognitoLocalStorageSync : m_localStorageSync;
}

bool BrowserUtils::acquireIncognitoSession() {
  const QString baseDataDir =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  return m_incognitoGuard.acquire(baseDataDir);
}

void BrowserUtils::releaseIncognitoSession() {
  if (m_incognitoCookieSync) {
    m_incognitoCookieSync->flushPendingNow();
    m_incognitoCookieSync->detachProfile();
  }
  if (m_incognitoLocalStorageSync) {
    m_incognitoLocalStorageSync->flushPendingNow();
    m_incognitoLocalStorageSync->detachProfile();
  }
  m_incognitoGuard.release();
}

QString BrowserUtils::incognitoDownloadsDatabasePath() const {
  if (!m_incognitoGuard.isActive() || m_incognitoGuard.sessionDir().isEmpty()) {
    return QString();
  }
  return m_incognitoGuard.sessionDir() + QStringLiteral("/downloads.sqlite");
}

void BrowserUtils::attachSharedCookieSync(QObject *profileObject) {
  auto *profile = qobject_cast<QQuickWebEngineProfile *>(profileObject);
  if (!profile) {
    return;
  }
  bool ok = false;
  int slot = qEnvironmentVariableIntValue("MORPH_WINDOW_SLOT", &ok);
  if (!ok || slot < 1) {
    slot = 1;
  }
  const QString baseDataDir =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (profile->isOffTheRecord()) {
    if (!acquireIncognitoSession()) {
      return;
    }
    if (!m_incognitoCookieSync) {
      m_incognitoCookieSync = new Morph::SharedCookieSync(this);
    }
    m_incognitoCookieSync->attachProfile(profile, baseDataDir, slot);

    if (!m_incognitoLocalStorageSync) {
      m_incognitoLocalStorageSync = new Morph::SharedLocalStorageSync(this);
      connect(m_incognitoLocalStorageSync,
              &Morph::SharedLocalStorageSync::originChanged, this,
              &BrowserUtils::incognitoLocalStorageOriginUpdated);
    }
    m_incognitoLocalStorageSync->attachProfile(profile, baseDataDir, slot);
    return;
  }

  if (!m_cookieSync) {
    m_cookieSync = new Morph::SharedCookieSync(this);
  }
  m_cookieSync->attachProfile(profile, baseDataDir, slot);

  if (!m_localStorageSync) {
    m_localStorageSync = new Morph::SharedLocalStorageSync(this);
    connect(m_localStorageSync, &Morph::SharedLocalStorageSync::originChanged,
            this, &BrowserUtils::localStorageOriginUpdated);
  }
  m_localStorageSync->attachProfile(profile, baseDataDir, slot);
}

void BrowserUtils::flushSharedCookies() {
  if (m_cookieSync) {
    m_cookieSync->flushPendingNow();
  }
  if (m_localStorageSync) {
    m_localStorageSync->flushPendingNow();
  }
  if (m_incognitoCookieSync) {
    m_incognitoCookieSync->flushPendingNow();
  }
  if (m_incognitoLocalStorageSync) {
    m_incognitoLocalStorageSync->flushPendingNow();
  }
}

void BrowserUtils::clearSharedLocalStorage() {
  if (m_localStorageSync) {
    m_localStorageSync->clearAllSharedLocalStorage();
  }
  if (m_incognitoLocalStorageSync) {
    m_incognitoLocalStorageSync->clearAllSharedLocalStorage();
  }
}

QString BrowserUtils::localStorageMainWorldHookScript() const {
  return Morph::SharedLocalStorageSync::mainWorldHookScriptSource();
}

QString BrowserUtils::localStorageAppWorldBridgeScript() const {
  return Morph::SharedLocalStorageSync::appWorldBridgeScriptSource();
}

QString BrowserUtils::buildLocalStoragePreloadScript(const QUrl &url,
                                                     bool incognito) {
  Morph::SharedLocalStorageSync *sync = lsSyncForMode(incognito);
  return sync ? sync->buildPreloadScriptForUrl(url) : QString();
}

QString BrowserUtils::syncLocalStorageOrigin(const QString &origin,
                                             const QString &snapshotJson,
                                             bool wasPreloaded,
                                             bool incognito) {
  Morph::SharedLocalStorageSync *sync = lsSyncForMode(incognito);
  return sync ? sync->syncOriginSnapshot(origin, snapshotJson, wasPreloaded)
              : QStringLiteral("{}");
}

void BrowserUtils::commitLocalStorageDelta(const QString &origin,
                                           const QString &upsertsJson,
                                           const QString &deletedKeysJson,
                                           bool incognito) {
  if (Morph::SharedLocalStorageSync *sync = lsSyncForMode(incognito)) {
    sync->commitOriginDelta(origin, upsertsJson, deletedKeysJson);
  }
}

QString BrowserUtils::urlOrigin(const QUrl &url) const {
  return Morph::normalizedHttpOrigin(url);
}

void BrowserUtils::deleteAllCookiesOfProfile(QObject *profileObject) {
  QQuickWebEngineProfile *profile =
      qobject_cast<QQuickWebEngineProfile *>(profileObject);
  if (!profile || !profile->cookieStore()) {
    return;
  }
  if (profile->isOffTheRecord()) {
    if (m_incognitoCookieSync &&
        m_incognitoCookieSync->attachedProfile() == profile) {
      m_incognitoCookieSync->clearAllSharedCookies();
      return;
    }
    profile->cookieStore()->deleteAllCookies();
    return;
  }
  if (!m_cookieSync || m_cookieSync->attachedProfile() != profile) {
    attachSharedCookieSync(profile);
  }
  if (m_cookieSync && m_cookieSync->attachedProfile() == profile) {
    m_cookieSync->clearAllSharedCookies();
    return;
  }
  profile->cookieStore()->deleteAllCookies();
}

bool BrowserUtils::openUrlExternally(const QUrl &url) {
  if (!url.isValid() || url.isEmpty() || url.scheme().isEmpty()) {
    return false;
  }

  const QString urlString = url.toString(QUrl::FullyEncoded);
  if (urlString.isEmpty() || urlString.contains(QChar::Null)) {
    return false;
  }

  const QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP")
                                   .split(QLatin1Char(':'), Qt::SkipEmptyParts);
  const bool isKde =
      std::any_of(desktops.cbegin(), desktops.cend(), [](const QString &entry) {
        return entry.compare(QLatin1String("KDE"), Qt::CaseInsensitive) == 0;
      });

  const QString gioPath = QStandardPaths::findExecutable(QStringLiteral("gio"));
  const QString xdgOpenPath =
      QStandardPaths::findExecutable(QStringLiteral("xdg-open"));

  // On KDE, prefer xdg-open (which delegates to kde-open) so KDE settings take
  // precedence; elsewhere, prefer `gio open` which supports
  // DBusActivatable/quoted desktop entries cleanly and exits non-zero when no
  // XDG handler is registered so we can fall back.
  if (isKde && !xdgOpenPath.isEmpty()) {
    if (startDetachedSanitized(xdgOpenPath, {urlString})) {
      return true;
    }
  }

  auto openWithFallback = [xdgOpenPath, url, urlString]() -> bool {
    if (!xdgOpenPath.isEmpty() &&
        startDetachedSanitized(xdgOpenPath, {urlString})) {
      return true;
    }
    return QDesktopServices::openUrl(url);
  };

  if (!gioPath.isEmpty()) {
    auto *proc = new QProcess(this);
    proc->setProgram(gioPath);
    proc->setArguments({QStringLiteral("open"), urlString});
    proc->setWorkingDirectory(QDir::homePath());
    proc->setProcessEnvironment(Morph::sanitizedChildEnvironment());
    // gio open spawns the target handler (e.g. via gio-launch-desktop)
    // inheriting stdio and exits immediately. Leaving QProcess pipes attached
    // closes the read ends on deleteLater() and kills the launched app with
    // SIGPIPE on its first stdout/stderr write.
    proc->setStandardInputFile(QProcess::nullDevice());
    proc->setStandardOutputFile(QProcess::nullDevice());
    proc->setStandardErrorFile(QProcess::nullDevice());

    auto handled = std::make_shared<bool>(false);
    connect(proc, qOverload<int, QProcess::ExitStatus>(&QProcess::finished),
            this,
            [proc, handled, openWithFallback](int exitCode,
                                              QProcess::ExitStatus exitStatus) {
              if (*handled) {
                return;
              }
              *handled = true;
              if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                openWithFallback();
              }
              proc->deleteLater();
            });
    connect(proc, &QProcess::errorOccurred, this,
            [proc, handled, openWithFallback](QProcess::ProcessError) {
              if (*handled) {
                return;
              }
              *handled = true;
              openWithFallback();
              proc->deleteLater();
            });
    proc->start();
    return true;
  }

  return openWithFallback();
}

QStringList BrowserUtils::buildNewWindowArguments(const QUrl &url,
                                                  bool incognito,
                                                  const QString &handoffFile,
                                                  qulonglong attachTabId) {
  QStringList args;
  args << (incognito ? QStringLiteral("--incognito")
                     : QStringLiteral("--new-window"));
  args << QStringLiteral("--new-session");
  if (attachTabId > 0) {
    args << QStringLiteral("--tab-attach=%1").arg(attachTabId);
  }
  if (!handoffFile.isEmpty()) {
    args << (QStringLiteral("--tab-handoff=") + handoffFile);
  }
  if (url.isValid() && !url.toString().isEmpty()) {
    args << url.toString();
  }
  return args;
}

QProcessEnvironment
BrowserUtils::buildNewWindowEnvironment(const QProcessEnvironment &baseEnv) {
  QProcessEnvironment env = baseEnv;
  static const char *const kStripVars[] = {
      "DESKTOP_FILE_HINT",           "APP_ID",
      "APP_DESKTOP_FILE_PATH",       "LOMIRI_APP_LAUNCH_ARCH",
      "MORPH_BROWSER_LOMIRI_REEXEC", "MORPH_WINDOW_SLOT",
      "MORPH_WINDOW_LOCK_FD",        "MORPH_BROWSER_FOREGROUND"};
  for (const char *var : kStripVars) {
    env.remove(QLatin1String(var));
  }
  return env;
}

bool BrowserUtils::launchNewWindowProcess(const QStringList &arguments,
                                          qint64 *pidOut) {
  flushSharedCookies();

  const QString exePath = QCoreApplication::applicationFilePath();
  if (exePath.isEmpty()) {
    return false;
  }

  const QFileInfo exeInfo(exePath);
  const QString exeDir = exeInfo.absolutePath();
  QString program = exeInfo.canonicalFilePath().isEmpty()
                        ? exePath
                        : exeInfo.canonicalFilePath();
  QString workDir = exeDir;

  const QFileInfo portableRunner(exeDir + QStringLiteral("/../run.sh"));
  if (portableRunner.exists() && portableRunner.isFile() &&
      portableRunner.isExecutable()) {
    const QString canonRunner = portableRunner.canonicalFilePath();
    if (!canonRunner.isEmpty()) {
      program = canonRunner;
      workDir = QFileInfo(canonRunner).absolutePath();
    }
  }

  QProcess proc;
  proc.setProgram(program);
  proc.setArguments(arguments);
  proc.setWorkingDirectory(workDir);
  QProcessEnvironment childEnv =
      buildNewWindowEnvironment(QProcessEnvironment::systemEnvironment());
  if (!childEnv.contains(QStringLiteral("QTWEBENGINE_REMOTE_DEBUGGING")) &&
      TabHostClient::preferredCdpPort() > 0) {
    childEnv.insert(QStringLiteral("QTWEBENGINE_REMOTE_DEBUGGING"),
                    QString::number(TabHostClient::preferredCdpPort()));
  }
  proc.setProcessEnvironment(childEnv);
  return proc.startDetached(pidOut);
}

bool BrowserUtils::openNewWindowProcess(const QUrl &url, bool incognito) {
  return launchNewWindowProcess(buildNewWindowArguments(url, incognito));
}

QVariantMap BrowserUtils::externalAppOptionsForUrl(const QUrl &url) const {
  QVariantMap result;
  const QString scheme = url.scheme().trimmed().toLower();
  result.insert(QStringLiteral("scheme"), scheme);

  QVariantMap defaultAppVariant;
  QVariantList suggestedList;
  if (scheme.isEmpty()) {
    result.insert(QStringLiteral("defaultApp"), defaultAppVariant);
    result.insert(QStringLiteral("suggestedApps"), suggestedList);
    return result;
  }

  const QString mimeType = QStringLiteral("x-scheme-handler/") + scheme;
  const SchemeMimeAssociations assoc = querySchemeMimeAssociations(scheme);
  const QList<Morph::DesktopAppEntry> allEntries =
      Morph::loadDesktopEntries(true);

  QHash<QString, Morph::DesktopAppEntry> byDesktopId;
  QHash<QString, QString> fallbackIconByKey;
  for (const Morph::DesktopAppEntry &entry : allEntries) {
    byDesktopId.insert(entry.desktopId, entry);
    if (!entry.noDisplay && !Morph::isSelfDesktopId(entry.desktopId)) {
      const QString key = Morph::normalizedDesktopDedupeKey(entry.id);
      if (!key.isEmpty() && !fallbackIconByKey.contains(key)) {
        const QString iconUrl = Morph::resolveDesktopIconUrl(entry.iconName);
        if (!iconUrl.isEmpty()) {
          fallbackIconByKey.insert(key, iconUrl);
        }
      }
    }
  }

  QSet<QString> seenDesktopIds;
  QSet<QString> seenDedupeKeys;

  if (!assoc.defaultDesktopId.isEmpty() &&
      !Morph::isSelfDesktopId(assoc.defaultDesktopId) &&
      byDesktopId.contains(assoc.defaultDesktopId)) {
    const Morph::DesktopAppEntry &defEntry =
        byDesktopId[assoc.defaultDesktopId];
    const QString key = Morph::normalizedDesktopDedupeKey(defEntry.id);
    defaultAppVariant =
        makeAppVariant(defEntry, fallbackIconByKey.value(key), true);
    seenDesktopIds.insert(defEntry.desktopId);
    if (!key.isEmpty()) {
      seenDedupeKeys.insert(key);
    }
  }

  auto tryAddSuggested = [&](const Morph::DesktopAppEntry &entry) {
    if (entry.noDisplay || Morph::isSelfDesktopId(entry.desktopId)) {
      return;
    }
    if (seenDesktopIds.contains(entry.desktopId)) {
      return;
    }
    const QString key = Morph::normalizedDesktopDedupeKey(entry.id);
    if (!key.isEmpty() && seenDedupeKeys.contains(key)) {
      return;
    }
    seenDesktopIds.insert(entry.desktopId);
    if (!key.isEmpty()) {
      seenDedupeKeys.insert(key);
    }
    suggestedList.append(
        makeAppVariant(entry, fallbackIconByKey.value(key), false));
  };

  for (const QString &desktopId : assoc.orderedDesktopIds) {
    if (byDesktopId.contains(desktopId)) {
      tryAddSuggested(byDesktopId[desktopId]);
    }
  }
  for (const Morph::DesktopAppEntry &entry : allEntries) {
    if (entry.mimeTypes.contains(mimeType)) {
      tryAddSuggested(entry);
    }
  }

  result.insert(QStringLiteral("defaultApp"), defaultAppVariant);
  result.insert(QStringLiteral("suggestedApps"), suggestedList);
  return result;
}

bool BrowserUtils::openUrlWithApp(const QUrl &url, const QString &desktopId,
                                  bool setAsDefault) {
  if (!url.isValid() || url.isEmpty() || url.scheme().isEmpty()) {
    return false;
  }

  const QString urlString = url.toString(QUrl::FullyEncoded);
  if (urlString.isEmpty() || urlString.contains(QChar::Null)) {
    return false;
  }

  const QString scheme = url.scheme().trimmed().toLower();
  const bool isExplicitDesktopId =
      !desktopId.isEmpty() && desktopId != QLatin1String("__system__");

  if (setAsDefault && isExplicitDesktopId) {
    setDefaultSchemeHandler(scheme, desktopId);
  }

  if (!isExplicitDesktopId) {
    return openUrlExternally(url);
  }

  const QList<Morph::DesktopAppEntry> entries = Morph::loadDesktopEntries(true);
  for (const Morph::DesktopAppEntry &entry : entries) {
    if (entry.desktopId == desktopId) {
      QString program;
      const QStringList args = Morph::expandDesktopExecArgs(
          entry.execLine, entry.name, entry.desktopFile, {urlString},
          {urlString}, program);
      if (startDetachedSanitized(program, args)) {
        return true;
      }
      break;
    }
  }

  const QString gtkLaunch =
      QStandardPaths::findExecutable(QStringLiteral("gtk-launch"));
  if (!gtkLaunch.isEmpty() &&
      startDetachedSanitized(gtkLaunch, {desktopId, urlString})) {
    return true;
  }

  return openUrlExternally(url);
}

namespace {
constexpr int kMaxClosedTabs = 25;

QString closedTabsFilePath(bool createDir) {
  const QString dir =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  if (dir.isEmpty()) {
    return {};
  }
  if (createDir) {
    QDir().mkpath(dir);
  }
  return dir + QStringLiteral("/closed_tabs.json");
}

QJsonArray readClosedTabsLocked(const QString &path) {
  QFile file(path);
  if (!file.exists() || !file.open(QIODevice::ReadOnly)) {
    return {};
  }
  QJsonParseError err;
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
  if (err.error != QJsonParseError::NoError || !doc.isArray()) {
    return {};
  }
  QJsonArray sanitized;
  for (const QJsonValue &val : doc.array()) {
    if (!val.isObject()) {
      continue;
    }
    const QJsonObject obj = val.toObject();
    const QJsonObject state = obj.value(QStringLiteral("state")).toObject();
    if (state.value(QStringLiteral("url")).toString().trimmed().isEmpty()) {
      continue;
    }
    sanitized.append(obj);
  }
  while (sanitized.size() > kMaxClosedTabs) {
    sanitized.removeFirst();
  }
  return sanitized;
}

bool writeClosedTabsLocked(const QString &path, const QJsonArray &entries) {
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    qWarning() << "Failed to open closed tabs store for writing:" << path
               << file.errorString();
    return false;
  }
  file.write(QJsonDocument(entries).toJson(QJsonDocument::Compact));
  if (!file.commit()) {
    qWarning() << "Failed to commit closed tabs store:" << path
               << file.errorString();
    return false;
  }
  return true;
}

bool acquireClosedTabsLock(QLockFile &lock) {
  lock.setStaleLockTime(5000);
  if (!lock.tryLock(500)) {
    qWarning() << "Failed to lock closed tabs store:" << lock.error();
    return false;
  }
  return true;
}
} // namespace

bool BrowserUtils::hasClosedTabs() const { return !loadClosedTabs().isEmpty(); }

QVariantList BrowserUtils::loadClosedTabs() const {
  const QString path = closedTabsFilePath(true);
  if (path.isEmpty() || !QFileInfo::exists(path)) {
    return {};
  }
  QLockFile lock(path + QStringLiteral(".lock"));
  if (!acquireClosedTabsLock(lock)) {
    return {};
  }
  return readClosedTabsLocked(path).toVariantList();
}

QVariantList BrowserUtils::pushClosedTab(const QVariantMap &state, int index) {
  if (state.value(QStringLiteral("url")).toString().trimmed().isEmpty()) {
    return loadClosedTabs();
  }
  const QString path = closedTabsFilePath(true);
  if (path.isEmpty()) {
    return {};
  }
  QLockFile lock(path + QStringLiteral(".lock"));
  if (!acquireClosedTabsLock(lock)) {
    return {};
  }
  QJsonArray entries = readClosedTabsLocked(path);
  QJsonObject entry;
  entry.insert(QStringLiteral("state"), QJsonObject::fromVariantMap(state));
  entry.insert(QStringLiteral("index"), index);
  entries.append(entry);
  while (entries.size() > kMaxClosedTabs) {
    entries.removeFirst();
  }
  writeClosedTabsLocked(path, entries);
  lock.unlock();
  Q_EMIT closedTabsChanged();
  return entries.toVariantList();
}

QVariantMap BrowserUtils::popClosedTab() {
  const QString path = closedTabsFilePath(false);
  if (path.isEmpty() || !QFileInfo::exists(path)) {
    return {};
  }
  QLockFile lock(path + QStringLiteral(".lock"));
  if (!acquireClosedTabsLock(lock)) {
    return {};
  }
  QJsonArray entries = readClosedTabsLocked(path);
  if (entries.isEmpty()) {
    return {};
  }
  const QJsonObject entry = entries.last().toObject();
  entries.removeLast();
  writeClosedTabsLocked(path, entries);
  lock.unlock();
  Q_EMIT closedTabsChanged();
  return entry.toVariantMap();
}

void BrowserUtils::clearClosedTabs() {
  const QString path = closedTabsFilePath(false);
  if (path.isEmpty() || !QFileInfo::exists(path)) {
    Q_EMIT closedTabsChanged();
    return;
  }
  QLockFile lock(path + QStringLiteral(".lock"));
  if (!acquireClosedTabsLock(lock)) {
    return;
  }
  writeClosedTabsLocked(path, QJsonArray());
  lock.unlock();
  Q_EMIT closedTabsChanged();
}

bool BrowserUtils::isDefaultBrowser() const {
  return inspectDefaultBrowserState().isDefault;
}

QString BrowserUtils::defaultBrowserName() const {
  return inspectDefaultBrowserState().displayName;
}

bool BrowserUtils::refreshDefaultBrowserState() {
  const DefaultBrowserState state = inspectDefaultBrowserState();
  const bool changed = !m_hasDefaultBrowserSnapshot ||
                       m_lastIsDefaultBrowser != state.isDefault ||
                       m_lastDefaultBrowserName != state.displayName;
  m_hasDefaultBrowserSnapshot = true;
  m_lastIsDefaultBrowser = state.isDefault;
  m_lastDefaultBrowserName = state.displayName;
  if (changed) {
    Q_EMIT defaultBrowserChanged();
  }
  return state.isDefault;
}

bool BrowserUtils::setAsDefaultBrowser() {
  QString dataHome = Morph::resolveDataHome();
  if (dataHome.isEmpty()) {
    dataHome =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  }
  if (dataHome.isEmpty()) {
    return false;
  }

  const QString appsDir = dataHome + QStringLiteral("/applications");
  const QString exePath = QCoreApplication::applicationFilePath();
  const QString exeDir = QCoreApplication::applicationDirPath();
  const QString execTarget = Morph::resolveDesktopExecTarget(exePath, exeDir);
  const QString iconPath = Morph::resolveBrowserAssetPath(
      exeDir, QStringLiteral("morph-browser.svg"));
  const QString splashPath = Morph::resolveBrowserAssetPath(
      exeDir, QStringLiteral("morph-browser-splash.svg"));

  QString desktopId = Morph::defaultBrowserDesktopId();
  Morph::DesktopAppEntry systemMorphEntry;
  if (findSystemVisibleMorphDesktopEntry(appsDir, systemMorphEntry)) {
    if (desktopEntryMatchesCurrentBrowser(systemMorphEntry)) {
      removeGeneratedDefaultDesktopIfPresent(appsDir + QLatin1Char('/') +
                                             Morph::defaultBrowserDesktopId());
      removeGeneratedDefaultDesktopIfPresent(
          appsDir + QLatin1Char('/') + Morph::hiddenDefaultBrowserDesktopId());
    } else {
      // Another visible morph-browser.desktop already exists in system XDG
      // dirs; register a NoDisplay=true desktop ID so app drawers (e.g. Lomiri
      // Dash) do not display a duplicate "Morph Browser" shortcut.
      removeGeneratedDefaultDesktopIfPresent(appsDir + QLatin1Char('/') +
                                             Morph::defaultBrowserDesktopId());
      desktopId = Morph::hiddenDefaultBrowserDesktopId();
      if (Morph::writeDefaultBrowserDesktopEntry(appsDir, execTarget, iconPath,
                                                 splashPath, true, desktopId)
              .isEmpty()) {
        return false;
      }
    }
  } else {
    removeGeneratedDefaultDesktopIfPresent(
        appsDir + QLatin1Char('/') + Morph::hiddenDefaultBrowserDesktopId());
    if (Morph::writeDefaultBrowserDesktopEntry(appsDir, execTarget, iconPath,
                                               splashPath, false, desktopId)
            .isEmpty()) {
      return false;
    }
  }

  const QProcessEnvironment env = Morph::sanitizedChildEnvironment();
  const QString updateDbPath =
      QStandardPaths::findExecutable(QStringLiteral("update-desktop-database"));
  if (!updateDbPath.isEmpty()) {
    QProcess dbProc;
    dbProc.setProcessEnvironment(env);
    dbProc.start(updateDbPath, {appsDir});
    dbProc.waitForFinished(1500);
  }

  const QString xdgSettingsPath =
      QStandardPaths::findExecutable(QStringLiteral("xdg-settings"));
  if (!xdgSettingsPath.isEmpty() && qEnvironmentVariableIsEmpty("BROWSER")) {
    QProcess settingsProc;
    settingsProc.setProcessEnvironment(env);
    settingsProc.start(xdgSettingsPath,
                       {QStringLiteral("set"),
                        QStringLiteral("default-web-browser"), desktopId});
    settingsProc.waitForFinished(4000);
  }

  static const QStringList kDefaultMimeTypes = {
      QStringLiteral("x-scheme-handler/http"),
      QStringLiteral("x-scheme-handler/https"),
      QStringLiteral("text/html"),
      QStringLiteral("application/xhtml+xml"),
      QStringLiteral("application/x-mimearchive"),
      QStringLiteral("x-scheme-handler/about"),
      QStringLiteral("x-scheme-handler/unknown")};
  for (const QString &mimeType : kDefaultMimeTypes) {
    if (queryMimeAssociations(mimeType).defaultDesktopId.compare(
            desktopId, Qt::CaseInsensitive) != 0) {
      setDefaultMimeHandler(mimeType, desktopId);
    }
  }

  const DefaultBrowserState updated = inspectDefaultBrowserState();
  m_hasDefaultBrowserSnapshot = true;
  m_lastIsDefaultBrowser = updated.isDefault;
  m_lastDefaultBrowserName = updated.displayName;
  Q_EMIT defaultBrowserChanged();
  return updated.isDefault;
}

namespace {

QString resolveShortcutDataHome() {
  QString dataHome = Morph::resolveDataHome();
  if (dataHome.isEmpty()) {
    dataHome =
        QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
  }
  return dataHome;
}

QString resolveExistingDesktopDir() {
  const QString homeClean = QDir::cleanPath(QDir::homePath());
  QStringList candidates;
  const QString xdgDesktop =
      QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
  if (!xdgDesktop.isEmpty()) {
    candidates.append(QDir::cleanPath(xdgDesktop));
  }
  if (!homeClean.isEmpty()) {
    candidates.append(QDir::cleanPath(homeClean + QStringLiteral("/Desktop")));
  }
  for (const QString &cand : candidates) {
    if (cand.isEmpty() || cand == homeClean) {
      continue;
    }
    const QFileInfo fi(cand);
    if (fi.exists() && fi.isDir() && fi.isWritable()) {
      return cand;
    }
  }
  return QString();
}

QString sanitizeShortcutIdForFile(const QString &rawId) {
  QString out;
  out.reserve(rawId.size());
  for (const QChar ch : rawId) {
    if ((ch >= QLatin1Char('a') && ch <= QLatin1Char('z')) ||
        (ch >= QLatin1Char('A') && ch <= QLatin1Char('Z')) ||
        (ch >= QLatin1Char('0') && ch <= QLatin1Char('9')) ||
        ch == QLatin1Char('-') || ch == QLatin1Char('_')) {
      out.append(ch.toLower());
    }
  }
  return out;
}

QImage loadCachedFaviconFromDisk(const QUrl &url) {
  if (!url.isValid() || url.isEmpty()) {
    return QImage();
  }
  const QString cacheDir =
      QStandardPaths::writableLocation(QStandardPaths::CacheLocation) +
      QStringLiteral("/favicons");
  if (cacheDir.isEmpty() || !QDir(cacheDir).exists()) {
    return QImage();
  }
  const QString id = url.toString(QUrl::None);
  QString extension;
  const int dotIdx = id.lastIndexOf(QLatin1Char('.'));
  if (dotIdx != -1) {
    extension = id.mid(dotIdx);
  }
  const QString hash = QString::fromLatin1(
      QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Md5).toHex());
  const QString candidate = cacheDir + QLatin1Char('/') + hash + extension;
  QFileInfo fi(candidate);
  if (fi.exists() && fi.size() > 0) {
    QImage img(candidate);
    if (!img.isNull()) {
      return img;
    }
  }
  return QImage();
}

QImage downloadFaviconBounded(const QUrl &url, int timeoutMs = 2500) {
  if (!url.isValid() || (url.scheme() != QLatin1String("http") &&
                         url.scheme() != QLatin1String("https"))) {
    return QImage();
  }
  QNetworkAccessManager nam;
  QNetworkRequest req(url);
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::NoLessSafeRedirectPolicy);
  req.setMaximumRedirectsAllowed(5);
  req.setHeader(QNetworkRequest::UserAgentHeader,
                QStringLiteral("Mozilla/5.0 MorphBrowser"));

  QPointer<QNetworkReply> reply = nam.get(req);
  if (!reply) {
    return QImage();
  }

  QEventLoop loop;
  QTimer timer;
  timer.setSingleShot(true);
  QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
  QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
  timer.start(timeoutMs);
  loop.exec(QEventLoop::ExcludeUserInputEvents);

  QImage result;
  if (reply) {
    if (reply->isFinished() && reply->error() == QNetworkReply::NoError) {
      const QByteArray bytes = reply->readAll();
      if (!bytes.isEmpty() && bytes.size() <= 4 * 1024 * 1024) {
        result = QImage::fromData(bytes);
      }
    } else {
      reply->abort();
    }
    reply->deleteLater();
  }
  return result;
}

QImage renderShortcutIconPng(const QImage &sourceIcon, const QUrl &pageUrl,
                             const QString &title) {
  constexpr int kSize = 128;
  QImage canvas(kSize, kSize, QImage::Format_ARGB32_Premultiplied);
  canvas.fill(Qt::transparent);

  QPainter painter(&canvas);
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  painter.setRenderHint(QPainter::TextAntialiasing, true);

  if (!sourceIcon.isNull() && sourceIcon.width() > 0 &&
      sourceIcon.height() > 0) {
    if (sourceIcon.width() >= 48 && sourceIcon.height() >= 48) {
      const QImage scaled = sourceIcon.scaled(kSize, kSize, Qt::KeepAspectRatio,
                                              Qt::SmoothTransformation);
      const int x = (kSize - scaled.width()) / 2;
      const int y = (kSize - scaled.height()) / 2;
      painter.drawImage(x, y, scaled);
      return canvas;
    }

    // Small 16x16 / 32x32 favicons look much cleaner on a crisp rounded card.
    const QRectF cardRect(4.0, 4.0, kSize - 8.0, kSize - 8.0);
    QPainterPath path;
    path.addRoundedRect(cardRect, 24.0, 24.0);
    painter.fillPath(path, QColor(0xF7, 0xF9, 0xFC));
    painter.setPen(QPen(QColor(0xD4, 0xDC, 0xE6), 2.0));
    painter.drawPath(path);

    const QImage scaled = sourceIcon.scaled(72, 72, Qt::KeepAspectRatio,
                                            Qt::SmoothTransformation);
    const int x = (kSize - scaled.width()) / 2;
    const int y = (kSize - scaled.height()) / 2;
    painter.drawImage(x, y, scaled);
    return canvas;
  }

  // Crisp colored monogram fallback when the site provides no favicon.
  static const QColor kPalette[] = {
      QColor(0x0D, 0x74, 0x99), QColor(0x25, 0x63, 0xEB),
      QColor(0x4F, 0x46, 0xE5), QColor(0x05, 0x96, 0x69),
      QColor(0xD9, 0x77, 0x06), QColor(0xDC, 0x26, 0x26),
      QColor(0x93, 0x33, 0xEA), QColor(0x33, 0x41, 0x55)};
  const QString seed = !pageUrl.host().isEmpty() ? pageUrl.host().toLower()
                                                 : title.trimmed().toLower();
  const uint idx = qHash(seed) % (sizeof(kPalette) / sizeof(kPalette[0]));
  const QColor baseColor = kPalette[idx];

  const QRectF cardRect(4.0, 4.0, kSize - 8.0, kSize - 8.0);
  QPainterPath path;
  path.addRoundedRect(cardRect, 26.0, 26.0);
  QLinearGradient grad(cardRect.topLeft(), cardRect.bottomRight());
  grad.setColorAt(0.0, baseColor.lighter(115));
  grad.setColorAt(1.0, baseColor.darker(110));
  painter.fillPath(path, grad);

  QString letterSource = title.trimmed();
  if (letterSource.isEmpty()) {
    letterSource = pageUrl.host().trimmed();
    if (letterSource.startsWith(QLatin1String("www."), Qt::CaseInsensitive)) {
      letterSource = letterSource.mid(4);
    }
  }
  QString glyph = QStringLiteral("W");
  for (const QChar ch : letterSource) {
    if (ch.isLetterOrNumber()) {
      glyph = QString(ch.toUpper());
      break;
    }
  }

  QFont font;
  font.setBold(true);
  font.setPixelSize(62);
  painter.setFont(font);
  painter.setPen(Qt::white);
  painter.drawText(cardRect, Qt::AlignCenter, glyph);
  return canvas;
}

void refreshDesktopDatabaseBestEffort(const QString &appsDir) {
  const QString updateDbPath =
      QStandardPaths::findExecutable(QStringLiteral("update-desktop-database"));
  if (updateDbPath.isEmpty() || appsDir.isEmpty()) {
    return;
  }
  QProcess dbProc;
  dbProc.setProcessEnvironment(Morph::sanitizedChildEnvironment());
  dbProc.start(updateDbPath, {appsDir});
  dbProc.waitForFinished(1500);
}

bool parseSiteShortcutMetadata(const QString &filePath, QVariantMap &outMap) {
  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return false;
  }
  bool inDesktopEntry = false;
  bool isSiteShortcut = false;
  QString name;
  QString comment;
  QString iconPath;
  QString execLine;
  QString shortcutId;
  QString shortcutUrl;
  QString modeStr;

  QTextStream stream(&file);
  while (!stream.atEnd()) {
    const QString line = stream.readLine().trimmed();
    if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
      continue;
    }
    if (line.startsWith(QLatin1Char('['))) {
      if (line == QLatin1String("[Desktop Entry]")) {
        inDesktopEntry = true;
        continue;
      }
      if (inDesktopEntry) {
        break;
      }
      continue;
    }
    if (!inDesktopEntry) {
      continue;
    }
    const int eq = line.indexOf(QLatin1Char('='));
    if (eq <= 0) {
      continue;
    }
    const QString key = line.left(eq).trimmed();
    const QString val = line.mid(eq + 1).trimmed();
    if (key == QLatin1String("Name")) {
      name = val;
    } else if (key == QLatin1String("Comment")) {
      comment = val;
    } else if (key == QLatin1String("Icon")) {
      iconPath = val;
    } else if (key == QLatin1String("Exec")) {
      execLine = val;
    } else if (key == QLatin1String("X-Morph-Site-Shortcut")) {
      isSiteShortcut = Morph::parseDesktopBool(val);
    } else if (key == QLatin1String("X-Morph-Shortcut-Id")) {
      shortcutId = val;
    } else if (key == QLatin1String("X-Morph-Shortcut-Url")) {
      shortcutUrl = val;
    } else if (key == QLatin1String("X-Morph-Shortcut-Mode")) {
      modeStr = val;
    }
  }

  if (!isSiteShortcut || name.isEmpty() || execLine.isEmpty()) {
    return false;
  }

  const QFileInfo fi(filePath);
  if (shortcutId.isEmpty()) {
    shortcutId = fi.completeBaseName();
  }
  if (shortcutUrl.isEmpty()) {
    shortcutUrl = comment;
  }

  QString iconUrl;
  if (!iconPath.isEmpty()) {
    const QFileInfo iconFi(iconPath);
    if (iconFi.isAbsolute() && iconFi.exists()) {
      iconUrl = QUrl::fromLocalFile(iconFi.absoluteFilePath()).toString();
    } else {
      iconUrl = Morph::resolveDesktopIconUrl(iconPath);
    }
  }

  outMap.clear();
  outMap.insert(QStringLiteral("id"), shortcutId);
  outMap.insert(QStringLiteral("desktopFile"), fi.absoluteFilePath());
  outMap.insert(QStringLiteral("title"), name);
  outMap.insert(QStringLiteral("url"), shortcutUrl);
  outMap.insert(QStringLiteral("iconPath"), iconPath);
  outMap.insert(QStringLiteral("iconUrl"), iconUrl);
  outMap.insert(QStringLiteral("execLine"), execLine);
  outMap.insert(
      QStringLiteral("openAsWindow"),
      modeStr.compare(QStringLiteral("window"), Qt::CaseInsensitive) == 0);
  return true;
}

} // namespace

bool BrowserUtils::hasDesktopDirectory() const {
  return !resolveExistingDesktopDir().isEmpty();
}

QString BrowserUtils::normalizeShortcutUrl(const QString &rawUrl) const {
  QString trimmed = rawUrl.trimmed();
  trimmed.remove(QChar::Null);
  trimmed.replace(QLatin1Char('\r'), QString());
  trimmed.replace(QLatin1Char('\n'), QString());
  if (trimmed.isEmpty()) {
    return QString();
  }

  static const QRegularExpression explicitSchemeRe(
      QStringLiteral("^[A-Za-z][A-Za-z0-9+.-]*:"));
  static const QRegularExpression hostPortRe(
      QStringLiteral("^[A-Za-z0-9._-]+:[0-9]+([/?#].*)?$"));
  const bool hasExplicitScheme = explicitSchemeRe.match(trimmed).hasMatch() &&
                                 !hostPortRe.match(trimmed).hasMatch();

  QUrl url;
  if (hasExplicitScheme || trimmed.startsWith(QLatin1Char('/'))) {
    url = QUrl::fromUserInput(trimmed);
  } else {
    const QString lower = trimmed.toLower();
    const bool looksLocal = lower == QLatin1String("localhost") ||
                            lower.startsWith(QLatin1String("localhost:")) ||
                            lower.startsWith(QLatin1String("localhost/")) ||
                            lower.startsWith(QLatin1String("127.0.0.1")) ||
                            lower.startsWith(QLatin1String("[::1]"));
    url = QUrl::fromUserInput(
        (looksLocal ? QStringLiteral("http://") : QStringLiteral("https://")) +
        trimmed);
  }

  if (!url.isValid() || url.isEmpty()) {
    return QString();
  }
  const QString scheme = url.scheme().toLower();
  if (scheme != QLatin1String("http") && scheme != QLatin1String("https") &&
      scheme != QLatin1String("file")) {
    return QString();
  }
  if ((scheme == QLatin1String("http") || scheme == QLatin1String("https")) &&
      url.host().trimmed().isEmpty()) {
    return QString();
  }
  return url.toString(QUrl::FullyEncoded);
}

QString BrowserUtils::saveShortcutIcon(const QUrl &pageUrl,
                                       const QString &title,
                                       const QUrl &iconUrl,
                                       const QString &shortcutId) const {
  const QString dataHome = resolveShortcutDataHome();
  if (dataHome.isEmpty()) {
    return QString();
  }
  const QString iconsDir =
      dataHome + QStringLiteral("/morph-browser/shortcut-icons");
  if (!QDir().mkpath(iconsDir)) {
    return QString();
  }

  QString safeId = sanitizeShortcutIdForFile(shortcutId);
  if (safeId.isEmpty()) {
    const QByteArray digest =
        QCryptographicHash::hash(pageUrl.toString(QUrl::FullyEncoded).toUtf8(),
                                 QCryptographicHash::Sha256)
            .toHex()
            .left(12);
    safeId = QStringLiteral("icon-") + QString::fromLatin1(digest);
  }
  const QString destPath =
      iconsDir + QLatin1Char('/') + safeId + QStringLiteral(".png");

  QImage loaded;
  if (!iconUrl.isEmpty()) {
    if (TabHostClient::isGlobalEnabled()) {
      loaded = TabHostClient::instance()->cachedFavicon(iconUrl);
    }
    if (loaded.isNull() && iconUrl.isLocalFile()) {
      loaded.load(iconUrl.toLocalFile());
    }
    if (loaded.isNull() && iconUrl.scheme() == QLatin1String("data")) {
      const QString raw = iconUrl.toString();
      const int comma = raw.indexOf(QLatin1Char(','));
      if (comma > 0 && raw.left(comma).contains(QLatin1String(";base64"),
                                                Qt::CaseInsensitive)) {
        loaded = QImage::fromData(
            QByteArray::fromBase64(raw.mid(comma + 1).toLatin1()));
      }
    }
    QUrl realIconUrl = iconUrl;
    const QString rawStr = iconUrl.toString();
    const QString favPrefix = QStringLiteral("image://favicon/");
    if (rawStr.startsWith(favPrefix)) {
      realIconUrl = QUrl(rawStr.mid(favPrefix.size()));
    }
    if (loaded.isNull() && realIconUrl.isLocalFile()) {
      loaded.load(realIconUrl.toLocalFile());
    }
    if (loaded.isNull()) {
      loaded = loadCachedFaviconFromDisk(realIconUrl);
    }
    if (loaded.isNull() && qEnvironmentVariable("MORPH_SHORTCUT_NO_NETWORK") !=
                               QLatin1String("1")) {
      loaded = downloadFaviconBounded(realIconUrl);
    }
  }

  if (loaded.isNull() &&
      qEnvironmentVariable("MORPH_SHORTCUT_NO_NETWORK") != QLatin1String("1") &&
      (pageUrl.scheme() == QLatin1String("http") ||
       pageUrl.scheme() == QLatin1String("https")) &&
      !pageUrl.host().isEmpty()) {
    QUrl rootFavicon;
    rootFavicon.setScheme(pageUrl.scheme());
    rootFavicon.setHost(pageUrl.host());
    if (pageUrl.port() != -1) {
      rootFavicon.setPort(pageUrl.port());
    }
    rootFavicon.setPath(QStringLiteral("/favicon.ico"));
    loaded = loadCachedFaviconFromDisk(rootFavicon);
    if (loaded.isNull()) {
      loaded = downloadFaviconBounded(rootFavicon);
    }
  }

  const QImage rendered = renderShortcutIconPng(loaded, pageUrl, title);
  QSaveFile outFile(destPath);
  if (!outFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return QString();
  }
  outFile.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                         QFileDevice::ReadGroup | QFileDevice::ReadOther);
  if (!rendered.save(&outFile, "PNG") || !outFile.commit()) {
    return QString();
  }
  return QFileInfo(destPath).absoluteFilePath();
}

QVariantMap BrowserUtils::createSiteShortcut(const QUrl &url,
                                             const QString &title,
                                             const QUrl &iconUrl,
                                             bool openAsWindow,
                                             bool alsoPlaceOnDesktop) {
  QVariantMap result;
  result.insert(QStringLiteral("ok"), false);

  const QString normalizedStr = normalizeShortcutUrl(url.toString());
  if (normalizedStr.isEmpty()) {
    result.insert(QStringLiteral("error"),
                  QStringLiteral("Invalid or unsupported URL"));
    return result;
  }
  const QUrl normalizedUrl(normalizedStr);

  QString cleanTitle = title;
  cleanTitle.remove(QChar::Null);
  cleanTitle.replace(QLatin1Char('\r'), QLatin1Char(' '));
  cleanTitle.replace(QLatin1Char('\n'), QLatin1Char(' '));
  cleanTitle = cleanTitle.trimmed();
  if (cleanTitle.isEmpty()) {
    cleanTitle = normalizedUrl.host().isEmpty() ? normalizedUrl.fileName()
                                                : normalizedUrl.host();
  }
  if (cleanTitle.isEmpty()) {
    cleanTitle = QStringLiteral("Website");
  }

  const QString dataHome = resolveShortcutDataHome();
  if (dataHome.isEmpty()) {
    result.insert(QStringLiteral("error"),
                  QStringLiteral("Unable to locate XDG applications folder"));
    return result;
  }
  const QString appsDir = dataHome + QStringLiteral("/applications");

  const QString shortcutId =
      Morph::siteShortcutDesktopId(normalizedUrl, cleanTitle);
  const QString iconPath =
      saveShortcutIcon(normalizedUrl, cleanTitle, iconUrl, shortcutId);

  const QString exePath = QCoreApplication::applicationFilePath();
  const QString exeDir = QCoreApplication::applicationDirPath();
  QString execLine;
  if (openAsWindow) {
    const QString webappExec =
        Morph::resolveWebappDesktopExecTarget(exePath, exeDir);
    if (webappExec.isEmpty()) {
      result.insert(QStringLiteral("error"),
                    QStringLiteral("webapp-container executable not found"));
      return result;
    }
    QStringList parts;
    parts << Morph::quoteDesktopExecArg(webappExec);
    parts << Morph::quoteDesktopExecArg(QStringLiteral("--app-id=") +
                                        shortcutId);
    parts << Morph::quoteDesktopExecArg(QStringLiteral("--name=") + cleanTitle);
    if (!iconPath.isEmpty()) {
      parts << Morph::quoteDesktopExecArg(QStringLiteral("--icon=") + iconPath);
    }
    parts << QStringLiteral("--enable-back-forward")
          << QStringLiteral("--enable-addressbar")
          << QStringLiteral("--store-session-cookies")
          << Morph::quoteDesktopExecArg(normalizedStr);
    execLine = parts.join(QLatin1Char(' '));
  } else {
    const QString browserExec =
        Morph::resolveDesktopExecTarget(exePath, exeDir);
    if (browserExec.isEmpty()) {
      result.insert(QStringLiteral("error"),
                    QStringLiteral("morph-browser executable not found"));
      return result;
    }
    execLine = Morph::quoteDesktopExecArg(browserExec) + QLatin1Char(' ') +
               Morph::quoteDesktopExecArg(normalizedStr);
  }

  const QString desktopFile = Morph::writeSiteShortcutDesktopEntry(
      appsDir, shortcutId, cleanTitle, normalizedUrl, execLine, iconPath,
      openAsWindow);
  if (desktopFile.isEmpty()) {
    result.insert(QStringLiteral("error"),
                  QStringLiteral("Failed to write .desktop shortcut file"));
    return result;
  }

  QString desktopCopyPath;
  if (alsoPlaceOnDesktop) {
    const QString desktopDir = resolveExistingDesktopDir();
    if (!desktopDir.isEmpty()) {
      const QString targetCopy = desktopDir + QLatin1Char('/') + shortcutId +
                                 QStringLiteral(".desktop");
      if (copyLocalFile(desktopFile, targetCopy)) {
        QFile::setPermissions(
            targetCopy, QFileDevice::ReadOwner | QFileDevice::WriteOwner |
                            QFileDevice::ExeOwner | QFileDevice::ReadGroup |
                            QFileDevice::ExeGroup | QFileDevice::ReadOther |
                            QFileDevice::ExeOther);
        desktopCopyPath = targetCopy;
      }
    }
  }

  refreshDesktopDatabaseBestEffort(appsDir);
  Q_EMIT systemSiteShortcutsChanged();

  result.insert(QStringLiteral("ok"), true);
  result.insert(QStringLiteral("id"), shortcutId);
  result.insert(QStringLiteral("desktopFile"), desktopFile);
  result.insert(QStringLiteral("desktopCopy"), desktopCopyPath);
  result.insert(QStringLiteral("iconPath"), iconPath);
  result.insert(QStringLiteral("iconUrl"),
                iconPath.isEmpty() ? QString()
                                   : QUrl::fromLocalFile(iconPath).toString());
  result.insert(QStringLiteral("title"), cleanTitle);
  result.insert(QStringLiteral("url"), normalizedStr);
  result.insert(QStringLiteral("openAsWindow"), openAsWindow);
  result.insert(QStringLiteral("error"), QString());
  return result;
}

QVariantList BrowserUtils::listSystemSiteShortcuts() const {
  QVariantList list;
  const QString dataHome = resolveShortcutDataHome();
  if (dataHome.isEmpty()) {
    return list;
  }
  QDir appsDir(dataHome + QStringLiteral("/applications"));
  if (!appsDir.exists()) {
    return list;
  }

  const QStringList files =
      appsDir.entryList({QStringLiteral("morph-shortcut-*.desktop")},
                        QDir::Files | QDir::Readable, QDir::Name);
  for (const QString &fileName : files) {
    QVariantMap item;
    if (parseSiteShortcutMetadata(appsDir.filePath(fileName), item)) {
      list.append(item);
    }
  }

  std::sort(list.begin(), list.end(), [](const QVariant &a, const QVariant &b) {
    const QString ta = a.toMap().value(QStringLiteral("title")).toString();
    const QString tb = b.toMap().value(QStringLiteral("title")).toString();
    return ta.compare(tb, Qt::CaseInsensitive) < 0;
  });
  return list;
}

bool BrowserUtils::removeSystemSiteShortcut(const QString &shortcutId) {
  QString cleanId = shortcutId.trimmed();
  if (cleanId.endsWith(QLatin1String(".desktop"))) {
    cleanId.chop(8);
  }
  if (!Morph::isOwnSiteShortcutDesktopHintCStr(cleanId.toUtf8().constData()) ||
      cleanId.contains(QLatin1Char('/')) ||
      cleanId.contains(QLatin1Char('\\'))) {
    return false;
  }

  const QString dataHome = resolveShortcutDataHome();
  if (dataHome.isEmpty()) {
    return false;
  }
  const QString appsDir = dataHome + QStringLiteral("/applications");
  const QString desktopFile =
      appsDir + QLatin1Char('/') + cleanId + QStringLiteral(".desktop");
  bool removedAny = false;
  if (QFileInfo::exists(desktopFile)) {
    removedAny = QFile::remove(desktopFile) || removedAny;
  }

  const QString desktopDir = resolveExistingDesktopDir();
  if (!desktopDir.isEmpty()) {
    const QString desktopCopy =
        desktopDir + QLatin1Char('/') + cleanId + QStringLiteral(".desktop");
    if (QFileInfo::exists(desktopCopy)) {
      removedAny = QFile::remove(desktopCopy) || removedAny;
    }
  }

  const QString iconPath = dataHome +
                           QStringLiteral("/morph-browser/shortcut-icons/") +
                           cleanId + QStringLiteral(".png");
  if (QFileInfo::exists(iconPath)) {
    QFile::remove(iconPath);
  }

  if (removedAny) {
    refreshDesktopDatabaseBestEffort(appsDir);
    Q_EMIT systemSiteShortcutsChanged();
  }
  return removedAny;
}

bool BrowserUtils::launchSystemSiteShortcut(const QString &shortcutId) {
  QString cleanId = shortcutId.trimmed();
  if (cleanId.endsWith(QLatin1String(".desktop"))) {
    cleanId.chop(8);
  }
  if (!Morph::isOwnSiteShortcutDesktopHintCStr(cleanId.toUtf8().constData()) ||
      cleanId.contains(QLatin1Char('/')) ||
      cleanId.contains(QLatin1Char('\\'))) {
    return false;
  }
  const QString dataHome = resolveShortcutDataHome();
  if (dataHome.isEmpty()) {
    return false;
  }
  const QString desktopPath = dataHome + QStringLiteral("/applications/") +
                              cleanId + QStringLiteral(".desktop");
  QVariantMap meta;
  if (!parseSiteShortcutMetadata(desktopPath, meta)) {
    return false;
  }
  QString program;
  const QStringList args = Morph::expandDesktopExecArgs(
      meta.value(QStringLiteral("execLine")).toString(),
      meta.value(QStringLiteral("title")).toString(), desktopPath, {}, {},
      program);
  if (program.isEmpty()) {
    return false;
  }
  // Unescape freedesktop '%%' back to '%' before launching directly.
  QStringList unescapedArgs;
  unescapedArgs.reserve(args.size());
  for (QString a : args) {
    a.replace(QStringLiteral("%%"), QStringLiteral("%"));
    unescapedArgs.append(a);
  }
  return startDetachedSanitized(program, unescapedArgs);
}

QVariantList BrowserUtils::availableAudioCaptureDevices() const {
  QVariantList devices;
  const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
  if (pactl.isEmpty()) {
    return devices;
  }

  const QProcessEnvironment env = Morph::sanitizedChildEnvironment();
  QProcess jsonProc;
  jsonProc.setProcessEnvironment(env);
  jsonProc.start(pactl, {QStringLiteral("-f"), QStringLiteral("json"),
                         QStringLiteral("list"), QStringLiteral("sources")});
  if (jsonProc.waitForFinished(1500) &&
      jsonProc.exitStatus() == QProcess::NormalExit &&
      jsonProc.exitCode() == 0) {
    QJsonParseError err;
    const QJsonDocument doc =
        QJsonDocument::fromJson(jsonProc.readAllStandardOutput(), &err);
    if (err.error == QJsonParseError::NoError && doc.isArray()) {
      for (const QJsonValue &val : doc.array()) {
        if (!val.isObject()) {
          continue;
        }
        const QJsonObject obj = val.toObject();
        const QString name =
            obj.value(QStringLiteral("name")).toString().trimmed();
        if (name.isEmpty() || name.endsWith(QLatin1String(".monitor"))) {
          continue;
        }
        const QJsonObject props =
            obj.value(QStringLiteral("properties")).toObject();
        if (props.value(QStringLiteral("device.class")).toString() ==
            QLatin1String("monitor")) {
          continue;
        }
        QString desc =
            obj.value(QStringLiteral("description")).toString().trimmed();
        if (desc.isEmpty()) {
          desc = name;
        }
        QVariantMap entry;
        entry.insert(QStringLiteral("id"), name);
        entry.insert(QStringLiteral("displayName"), desc);
        devices.append(entry);
      }
      return devices;
    }
  }

  QProcess shortProc;
  shortProc.setProcessEnvironment(env);
  shortProc.start(pactl, {QStringLiteral("list"), QStringLiteral("short"),
                          QStringLiteral("sources")});
  if (!shortProc.waitForFinished(1500) ||
      shortProc.exitStatus() != QProcess::NormalExit ||
      shortProc.exitCode() != 0) {
    return devices;
  }
  const QStringList lines = QString::fromUtf8(shortProc.readAllStandardOutput())
                                .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  for (const QString &line : lines) {
    const QStringList cols = line.split(QLatin1Char('\t'));
    if (cols.size() < 2) {
      continue;
    }
    const QString name = cols.at(1).trimmed();
    if (name.isEmpty() || name.endsWith(QLatin1String(".monitor"))) {
      continue;
    }
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), name);
    entry.insert(QStringLiteral("displayName"), name);
    devices.append(entry);
  }
  return devices;
}

QString BrowserUtils::defaultAudioCaptureDevice() const {
  const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
  if (pactl.isEmpty()) {
    return {};
  }
  QProcess proc;
  proc.setProcessEnvironment(Morph::sanitizedChildEnvironment());
  proc.start(pactl, {QStringLiteral("get-default-source")});
  if (!proc.waitForFinished(1500) ||
      proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
    return {};
  }
  return QString::fromUtf8(proc.readAllStandardOutput()).trimmed();
}

bool BrowserUtils::setDefaultAudioCaptureDevice(const QString &deviceId) {
  const QString trimmed = deviceId.trimmed();
  if (trimmed.isEmpty()) {
    qunsetenv("PULSE_SOURCE");
    return false;
  }
  qputenv("PULSE_SOURCE", trimmed.toUtf8());
  const QString pactl = QStandardPaths::findExecutable(QStringLiteral("pactl"));
  if (pactl.isEmpty()) {
    return true;
  }
  QProcess proc;
  proc.setProcessEnvironment(Morph::sanitizedChildEnvironment());
  proc.start(pactl, {QStringLiteral("set-default-source"), trimmed});
  return proc.waitForFinished(1500) &&
         proc.exitStatus() == QProcess::NormalExit && proc.exitCode() == 0;
}

QVariantList BrowserUtils::availableVideoCaptureDevices() const {
  QVariantList devices;
#ifdef Q_OS_LINUX
  QDir sysDir(QStringLiteral("/sys/class/video4linux"));
  if (!sysDir.exists()) {
    return devices;
  }
  QStringList nodes = sysDir.entryList({QStringLiteral("video*")},
                                       QDir::Dirs | QDir::NoDotAndDotDot);
  const QRegularExpression numRe(QStringLiteral("(\\d+)$"));
  std::sort(nodes.begin(), nodes.end(),
            [&numRe](const QString &a, const QString &b) {
              const auto ma = numRe.match(a);
              const auto mb = numRe.match(b);
              if (ma.hasMatch() && mb.hasMatch()) {
                return ma.captured(1).toInt() < mb.captured(1).toInt();
              }
              return a < b;
            });

  for (const QString &node : nodes) {
    const QString devPath = QStringLiteral("/dev/") + node;
    const int fd =
        ::open(QFile::encodeName(devPath).constData(), O_RDONLY | O_NONBLOCK);
    if (fd < 0) {
      continue;
    }
    v4l2_capability cap{};
    const int rc = ::ioctl(fd, VIDIOC_QUERYCAP, &cap);
    ::close(fd);
    if (rc != 0) {
      continue;
    }
    const quint32 caps = (cap.capabilities & V4L2_CAP_DEVICE_CAPS)
                             ? cap.device_caps
                             : cap.capabilities;
    if ((caps & (V4L2_CAP_VIDEO_CAPTURE | V4L2_CAP_VIDEO_CAPTURE_MPLANE)) ==
        0) {
      continue;
    }
    QString label;
    QFile nameFile(sysDir.filePath(node + QStringLiteral("/name")));
    if (nameFile.open(QIODevice::ReadOnly)) {
      label = QString::fromUtf8(nameFile.readAll()).trimmed();
    }
    if (label.isEmpty()) {
      label =
          QString::fromUtf8(reinterpret_cast<const char *>(cap.card)).trimmed();
    }
    if (label.isEmpty()) {
      label = devPath;
    }
    QVariantMap entry;
    entry.insert(QStringLiteral("id"), devPath);
    entry.insert(QStringLiteral("displayName"), label);
    devices.append(entry);
  }
#endif
  return devices;
}

QString BrowserUtils::defaultVideoCaptureDevice() const {
  return m_defaultVideoCaptureDevice;
}

bool BrowserUtils::setDefaultVideoCaptureDevice(const QString &deviceId) {
  const QString trimmed = deviceId.trimmed();
  if (m_defaultVideoCaptureDevice != trimmed) {
    m_defaultVideoCaptureDevice = trimmed;
    Q_EMIT defaultVideoCaptureDeviceChanged();
  }
  return !trimmed.isEmpty();
}

namespace {
QByteArray buildPreferredVideoPrefJson(const BrowserUtils *utils,
                                       const QString &requestedDeviceId) {
  const QString effectiveId =
      !requestedDeviceId.trimmed().isEmpty()
          ? requestedDeviceId.trimmed()
          : (utils ? utils->defaultVideoCaptureDevice().trimmed() : QString());

  QJsonObject pref;
  if (effectiveId.isEmpty()) {
    pref.insert(QStringLiteral("enabled"), false);
    pref.insert(QStringLiteral("id"), QString());
    pref.insert(QStringLiteral("label"), QString());
    pref.insert(QStringLiteral("index"), -1);
    return QJsonDocument(pref).toJson(QJsonDocument::Compact);
  }

  QString label = effectiveId;
  int index = -1;
  if (utils) {
    const QVariantList devs = utils->availableVideoCaptureDevices();
    for (int i = 0; i < devs.size(); ++i) {
      const QVariantMap m = devs.at(i).toMap();
      if (m.value(QStringLiteral("id")).toString() == effectiveId) {
        index = i;
        const QString dn =
            m.value(QStringLiteral("displayName")).toString().trimmed();
        if (!dn.isEmpty()) {
          label = dn;
        }
        break;
      }
    }
  }

  pref.insert(QStringLiteral("enabled"), true);
  pref.insert(QStringLiteral("id"), effectiveId);
  pref.insert(QStringLiteral("label"), label);
  pref.insert(QStringLiteral("index"), index);
  return QJsonDocument(pref).toJson(QJsonDocument::Compact);
}
} // namespace

QString BrowserUtils::preferredVideoDeviceRuntimeUpdateScript(
    const QString &deviceId) const {
  const QString prefJson =
      QString::fromUtf8(buildPreferredVideoPrefJson(this, deviceId));
  return QStringLiteral("(function(){try{window.__morphPreferredVideoDevice=%1;"
                        "}catch(e){}})();")
      .arg(prefJson);
}

QString
BrowserUtils::preferredVideoDeviceScript(const QString &deviceId) const {
  const QString prefJson =
      QString::fromUtf8(buildPreferredVideoPrefJson(this, deviceId));
  return QStringLiteral(R"JS((function() {
  try {
    window.__morphPreferredVideoDevice = %1;
    if (window.__morphPreferredVideoHookInstalled) {
      return;
    }
    var md = navigator && navigator.mediaDevices;
    if (!md || typeof md.getUserMedia !== 'function' || typeof md.enumerateDevices !== 'function') {
      return;
    }
    window.__morphPreferredVideoHookInstalled = true;

    var origEnumerate = md.enumerateDevices.bind(md);
    var origGetUserMedia = md.getUserMedia.bind(md);

    function matchPreferredVideo(videoInputs, pref) {
      if (!pref || !pref.enabled || !videoInputs || videoInputs.length === 0) {
        return null;
      }
      var i;
      if (pref.id) {
        for (i = 0; i < videoInputs.length; ++i) {
          if (videoInputs[i].deviceId && videoInputs[i].deviceId === pref.id) {
            return videoInputs[i];
          }
        }
      }
      if (pref.label) {
        var needle = String(pref.label).toLowerCase();
        for (i = 0; i < videoInputs.length; ++i) {
          var lbl = String(videoInputs[i].label || '').toLowerCase();
          if (lbl && lbl === needle) {
            return videoInputs[i];
          }
        }
        for (i = 0; i < videoInputs.length; ++i) {
          var lbl2 = String(videoInputs[i].label || '').toLowerCase();
          if (lbl2 && lbl2.indexOf(needle) >= 0) {
            return videoInputs[i];
          }
        }
      }
      if (typeof pref.index === 'number' && pref.index >= 0 && pref.index < videoInputs.length) {
        return videoInputs[pref.index];
      }
      return null;
    }

    function hasExplicitDeviceId(videoConstraint) {
      if (!videoConstraint || typeof videoConstraint !== 'object') {
        return false;
      }
      if (videoConstraint.deviceId !== undefined && videoConstraint.deviceId !== null && videoConstraint.deviceId !== '') {
        return true;
      }
      if (Array.isArray(videoConstraint.advanced)) {
        for (var i = 0; i < videoConstraint.advanced.length; ++i) {
          var adv = videoConstraint.advanced[i];
          if (adv && adv.deviceId !== undefined && adv.deviceId !== null && adv.deviceId !== '') {
            return true;
          }
        }
      }
      if (videoConstraint.mandatory && videoConstraint.mandatory.sourceId) {
        return true;
      }
      return false;
    }

    function cloneVideoWithExactDevice(videoConstraint, deviceId) {
      var base = (videoConstraint && typeof videoConstraint === 'object')
        ? Object.assign({}, videoConstraint)
        : {};
      base.deviceId = { exact: deviceId };
      return base;
    }

    function requestPreferredWithFallback(origConstraints, matchedDeviceId) {
      var nextConstraints = Object.assign({}, origConstraints, {
        video: cloneVideoWithExactDevice(origConstraints.video, matchedDeviceId)
      });
      return origGetUserMedia(nextConstraints).catch(function(err) {
        if (err && (err.name === 'NotAllowedError' || err.name === 'SecurityError')) {
          throw err;
        }
        return origGetUserMedia(origConstraints);
      });
    }

    md.enumerateDevices = function() {
      return origEnumerate().then(function(list) {
        var pref = window.__morphPreferredVideoDevice;
        if (!pref || !pref.enabled || !Array.isArray(list) || list.length < 2) {
          return list;
        }
        var videoInputs = [];
        var firstVideoIdx = -1;
        for (var i = 0; i < list.length; ++i) {
          if (list[i] && list[i].kind === 'videoinput') {
            if (firstVideoIdx < 0) firstVideoIdx = i;
            videoInputs.push(list[i]);
          }
        }
        if (videoInputs.length < 2 || firstVideoIdx < 0) {
          return list;
        }
        var matched = matchPreferredVideo(videoInputs, pref);
        if (!matched) {
          return list;
        }
        var matchPos = list.indexOf(matched);
        if (matchPos <= firstVideoIdx) {
          return list;
        }
        var reordered = list.slice();
        reordered.splice(matchPos, 1);
        reordered.splice(firstVideoIdx, 0, matched);
        return reordered;
      });
    };

    md.getUserMedia = function(constraints) {
      var pref = window.__morphPreferredVideoDevice;
      if (!pref || !pref.enabled || !constraints || !constraints.video || hasExplicitDeviceId(constraints.video)) {
        return origGetUserMedia(constraints);
      }
      return origEnumerate().then(function(list) {
        var videoInputs = (list || []).filter(function(d) { return d && d.kind === 'videoinput'; });
        var hasIds = videoInputs.some(function(d) { return !!d.deviceId; });
        if (hasIds) {
          var matched = matchPreferredVideo(videoInputs, pref);
          if (matched && matched.deviceId) {
            return requestPreferredWithFallback(constraints, matched.deviceId);
          }
          return origGetUserMedia(constraints);
        }
        // First visit on this origin before camera permission is granted:
        // request permission first, then transparently switch to the preferred camera if needed.
        return origGetUserMedia(constraints).then(function(stream) {
          return origEnumerate().then(function(postList) {
            var postVideos = (postList || []).filter(function(d) { return d && d.kind === 'videoinput'; });
            var matchedAfter = matchPreferredVideo(postVideos, pref);
            var curTracks = stream.getVideoTracks ? stream.getVideoTracks() : [];
            var curDevId = (curTracks.length > 0 && curTracks[0].getSettings)
              ? (curTracks[0].getSettings().deviceId || '')
              : '';
            if (!matchedAfter || !matchedAfter.deviceId || curDevId === matchedAfter.deviceId) {
              return stream;
            }
            var videoOnly = { video: cloneVideoWithExactDevice(constraints.video, matchedAfter.deviceId) };
            return origGetUserMedia(videoOnly).then(function(prefStream) {
              var newTracks = prefStream.getVideoTracks ? prefStream.getVideoTracks() : [];
              if (newTracks.length > 0) {
                for (var j = 0; j < curTracks.length; ++j) {
                  try { curTracks[j].stop(); } catch (e) {}
                  try { stream.removeTrack(curTracks[j]); } catch (e) {}
                }
                for (var k = 0; k < newTracks.length; ++k) {
                  try { stream.addTrack(newTracks[k]); } catch (e) {}
                }
              }
              return stream;
            }).catch(function() {
              return stream;
            });
          }).catch(function() {
            return stream;
          });
        });
      }).catch(function(err) {
        if (err && (err.name === 'NotAllowedError' || err.name === 'SecurityError')) {
          throw err;
        }
        return origGetUserMedia(constraints);
      });
    };
  } catch (e) {}
})();)JS")
      .arg(prefJson);
}

namespace {
QString tabDndRuntimeDir() {
  QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
  if (dir.isEmpty()) {
    dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
  }
  if (dir.isEmpty() || dir.size() > 75) {
    dir = QDir::tempPath();
  }
  QDir().mkpath(dir);
  return QDir::cleanPath(dir);
}

QByteArray framePacket(const QByteArray &payload) {
  QByteArray out;
  out.resize(4 + payload.size());
  qToBigEndian(static_cast<quint32>(payload.size()),
               reinterpret_cast<uchar *>(out.data()));
  std::memcpy(out.data() + 4, payload.constData(),
              static_cast<size_t>(payload.size()));
  return out;
}

bool tryExtractFramedPacket(QByteArray &buffer, QByteArray &outPayload) {
  if (buffer.size() < 4) {
    return false;
  }
  const quint32 len = qFromBigEndian<quint32>(
      reinterpret_cast<const uchar *>(buffer.constData()));
  if (len > 32U * 1024U * 1024U) {
    buffer.clear();
    return false;
  }
  if (buffer.size() < 4 + static_cast<int>(len)) {
    return false;
  }
  outPayload = buffer.mid(4, static_cast<int>(len));
  buffer.remove(0, 4 + static_cast<int>(len));
  return true;
}

QPixmap renderTabDragPixmap(const QString &title, const QUrl &iconSource,
                            const QString &previewUrl,
                            const QSizeF &previewSize, int previewTopCrop,
                            int previewBorderWidth) {
  const QSize targetSize(
      qBound(160, previewSize.width() > 1 ? qRound(previewSize.width()) : 240,
             320),
      qBound(40, previewSize.height() > 1 ? qRound(previewSize.height()) : 160,
             220));

  QString previewPath;
  if (!previewUrl.isEmpty()) {
    const QUrl pu(previewUrl);
    previewPath = pu.isLocalFile() ? pu.toLocalFile() : previewUrl;
  }
  if (!previewPath.isEmpty() && QFileInfo::exists(previewPath)) {
    QImage img(previewPath);
    if (!img.isNull()) {
      const int crop = qBound(0, previewTopCrop, qMax(0, img.height() - 1));
      if (crop > 0) {
        img = img.copy(0, crop, img.width(), img.height() - crop);
      }
      const int bw =
          qBound(1, previewBorderWidth > 0 ? previewBorderWidth : 2, 6);
      QImage scaled = img.scaled(targetSize - QSize(bw * 2, bw * 2),
                                 Qt::KeepAspectRatio, Qt::SmoothTransformation);
      QPixmap px(scaled.size() + QSize(bw * 2, bw * 2));
      px.fill(Qt::transparent);
      QPainter painter(&px);
      painter.setRenderHint(QPainter::Antialiasing, true);
      painter.setBrush(QColor(QStringLiteral("#2D2D32")));
      painter.setPen(QPen(QColor(QStringLiteral("#5C8FD6")), bw));
      painter.drawRoundedRect(px.rect().adjusted(0, 0, -1, -1), 8, 8);
      painter.drawImage(bw, bw, scaled);
      return px;
    }
  }

  const int badgeW = 240;
  const int badgeH = 44;
  QPixmap px(badgeW, badgeH);
  px.fill(Qt::transparent);
  QPainter painter(&px);
  painter.setRenderHint(QPainter::Antialiasing, true);

  QPainterPath clipPath;
  clipPath.addRoundedRect(QRectF(1, 1, badgeW - 2, badgeH - 2), 8, 8);
  painter.fillPath(clipPath, QColor(QStringLiteral("#2B2B30")));
  painter.setPen(QPen(QColor(QStringLiteral("#5C8FD6")), 1.5));
  painter.drawRoundedRect(QRectF(1, 1, badgeW - 2, badgeH - 2), 8, 8);

  int textX = 14;
  if (iconSource.isValid() && iconSource.isLocalFile()) {
    QPixmap iconPx(iconSource.toLocalFile());
    if (!iconPx.isNull()) {
      painter.drawPixmap(
          12, (badgeH - 18) / 2,
          iconPx.scaled(18, 18, Qt::KeepAspectRatio, Qt::SmoothTransformation));
      textX = 38;
    }
  }

  painter.setPen(QColor(QStringLiteral("#F4F4F6")));
  QFont font = painter.font();
  font.setPixelSize(13);
  font.setWeight(QFont::Medium);
  painter.setFont(font);
  const QString label =
      title.trimmed().isEmpty() ? QStringLiteral("Tab") : title.trimmed();
  const QString elided = painter.fontMetrics().elidedText(label, Qt::ElideRight,
                                                          badgeW - textX - 12);
  painter.drawText(QRect(textX, 0, badgeW - textX - 12, badgeH),
                   Qt::AlignVCenter | Qt::AlignLeft, elided);
  return px;
}

void cleanupStaleTabHandoffs(const QString &dirPath) {
  QDir dir(dirPath);
  const QStringList entries =
      dir.entryList({QStringLiteral("morph-tab-handoff-*.json")}, QDir::Files);
  const qint64 nowSecs = QDateTime::currentSecsSinceEpoch();
  for (const QString &name : entries) {
    const QString fullPath = dir.filePath(name);
    const qint64 mtime = QFileInfo(fullPath).lastModified().toSecsSinceEpoch();
    if (mtime > 0 && (nowSecs - mtime) > 120) {
      QFile::remove(fullPath);
    }
  }
}
} // namespace

qint64 BrowserUtils::currentPid() const {
  return QCoreApplication::applicationPid();
}

QString BrowserUtils::tabDragServerName() const {
  if (!m_tabTransferServerPath.isEmpty()) {
    return m_tabTransferServerPath;
  }
  return tabDndRuntimeDir() + QStringLiteral("/mb-tabdnd-%1.sock")
                                  .arg(QCoreApplication::applicationPid());
}

void BrowserUtils::pullSharedState(bool incognito) {
  if (incognito) {
    if (m_incognitoCookieSync) {
      m_incognitoCookieSync->pullFromSharedStore();
    }
    if (m_incognitoLocalStorageSync) {
      m_incognitoLocalStorageSync->pullFromSharedStore();
    }
    return;
  }
  if (m_cookieSync) {
    m_cookieSync->pullFromSharedStore();
  }
  if (m_localStorageSync) {
    m_localStorageSync->pullFromSharedStore();
  }
}

QVariantMap BrowserUtils::captureWebViewState(QObject *webviewObject) const {
  QVariantMap result;
  if (!webviewObject) {
    return result;
  }

  const QUrl url = webviewObject->property("url").toUrl();
  const QString title = webviewObject->property("title").toString();
  const QUrl icon = webviewObject->property("icon").toUrl();
  const double zoomFactor = webviewObject->property("zoomFactor").toDouble();
  const QPointF scrollPos =
      webviewObject->property("scrollPosition").toPointF();

  result.insert(QStringLiteral("url"), url.toString());
  result.insert(QStringLiteral("title"), title);
  result.insert(QStringLiteral("icon"), icon.toString());
  result.insert(QStringLiteral("zoomFactor"), zoomFactor);
  result.insert(QStringLiteral("scrollX"), scrollPos.x());
  result.insert(QStringLiteral("scrollY"), scrollPos.y());

  QVariantList backList;
  QVariantList forwardList;
  if (auto *hist = qvariant_cast<QWebEngineHistory *>(
          webviewObject->property("history"))) {
    const int total = hist->count();
    const int curIdx = hist->currentItemIndex();
    for (int i = 0; i < total; ++i) {
      const QWebEngineHistoryItem item = hist->itemAt(i);
      if (!item.isValid() || item.url().isEmpty()) {
        continue;
      }
      QVariantMap entry;
      entry.insert(QStringLiteral("url"), item.url().toString());
      entry.insert(QStringLiteral("title"), item.title());
      entry.insert(QStringLiteral("icon"), item.iconUrl().toString());
      if (i < curIdx) {
        backList.append(entry);
      } else if (i > curIdx) {
        forwardList.append(entry);
      }
    }
  }
  result.insert(QStringLiteral("backItems"), backList);
  result.insert(QStringLiteral("forwardItems"), forwardList);
  return result;
}

void BrowserUtils::clearWebViewHistory(QObject *webviewObject) const {
  if (!webviewObject) {
    return;
  }
  if (auto *hist = qvariant_cast<QWebEngineHistory *>(
          webviewObject->property("history"))) {
    hist->clear();
  }
}

QString BrowserUtils::buildSessionStoragePreloadScript(
    const QUrl &url, const QVariantMap &sessionStorageByOrigin) const {
  const QString origin = Morph::normalizedHttpOrigin(url);
  if (origin.isEmpty() || !sessionStorageByOrigin.contains(origin)) {
    return QString();
  }
  const QVariantMap items = sessionStorageByOrigin.value(origin).toMap();
  const QByteArray originJson =
      QJsonDocument(QJsonArray{origin}).toJson(QJsonDocument::Compact);
  const QString originLiteral =
      QString::fromUtf8(originJson.mid(1, originJson.size() - 2));
  const QString itemsJson =
      QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(items))
                            .toJson(QJsonDocument::Compact));

  return QStringLiteral("(function(){\n"
                        "try{\n"
                        "  if(location.origin!==%1)return;\n"
                        "  if(window.__morphSsRestoredDone===%1)return;\n"
                        "  sessionStorage.clear();\n"
                        "  var items=%2;\n"
                        "  var keys=Object.keys(items);\n"
                        "  for(var i=0;i<keys.length;++i){\n"
                        "    sessionStorage.setItem(keys[i],items[keys[i]]);\n"
                        "  }\n"
                        "  window.__morphSsRestoredDone=%1;\n"
                        "  window.__morphSsRestoredApplied=true;\n"
                        "}catch(e){}\n"
                        "})();")
      .arg(originLiteral, itemsJson);
}

int BrowserUtils::execTabDrag(QObject *sourceItem, const QString &mimeType,
                              const QVariantMap &payload, const QString &title,
                              const QUrl &iconSource, const QString &previewUrl,
                              const QSizeF &previewSize, int previewTopCrop,
                              int previewBorderWidth) {
  // Mir 2.14 / Lomiri shell crashes inside wl_data_device when QDrag::exec runs
  // on Wayland clients; never invoke QDrag on Wayland unless explicitly forced.
  if (QGuiApplication::platformName().startsWith(QStringLiteral("wayland"),
                                                 Qt::CaseInsensitive) &&
      qEnvironmentVariableIntValue("MORPH_FORCE_OS_TAB_DRAG") != 1) {
    return static_cast<int>(Qt::IgnoreAction);
  }

  if (m_tabDragActive) {
    return static_cast<int>(Qt::IgnoreAction);
  }

  ensureTabTransferServer();

  QVariantMap effectivePayload = payload;
  if (!effectivePayload.contains(QStringLiteral("sourcePid"))) {
    effectivePayload.insert(QStringLiteral("sourcePid"), currentPid());
  }
  if (!effectivePayload.contains(QStringLiteral("sourceIpcServer"))) {
    effectivePayload.insert(QStringLiteral("sourceIpcServer"),
                            tabDragServerName());
  }
  const QByteArray jsonBytes =
      QJsonDocument(QJsonObject::fromVariantMap(effectivePayload))
          .toJson(QJsonDocument::Compact);

  const QString effectiveMime = mimeType.trimmed().isEmpty()
                                    ? QStringLiteral("webbrowser/tab-public")
                                    : mimeType.trimmed();

  QObject *dragOwner = sourceItem ? sourceItem : this;
  auto *drag = new QDrag(dragOwner);
  auto *mime = new QMimeData();
  mime->setData(effectiveMime, jsonBytes);
  if (effectiveMime != QLatin1String("application/x-morph-browser-tab")) {
    mime->setData(QStringLiteral("application/x-morph-browser-tab"), jsonBytes);
  }
  drag->setMimeData(mime);

  const QPixmap preview =
      renderTabDragPixmap(title, iconSource, previewUrl, previewSize,
                          previewTopCrop, previewBorderWidth);
  if (!preview.isNull()) {
    drag->setPixmap(preview);
    drag->setHotSpot(
        QPoint(preview.width() / 2, qMin(20, preview.height() / 2)));
  }

  m_tabDragActive = true;
  Q_EMIT tabDragActiveChanged();

  const Qt::DropAction action = drag->exec(Qt::CopyAction | Qt::MoveAction);

  m_tabDragActive = false;
  Q_EMIT tabDragActiveChanged();

  return static_cast<int>(action);
}

QVariantMap BrowserUtils::parseTabDragData(const QVariant &data) const {
  if (data.typeId() == QMetaType::QVariantMap) {
    return data.toMap();
  }
  QByteArray raw;
  if (data.typeId() == QMetaType::QByteArray) {
    raw = data.toByteArray();
  } else if (data.typeId() == QMetaType::QString) {
    raw = data.toString().toUtf8();
  } else if (data.canConvert<QByteArray>()) {
    raw = data.toByteArray();
  } else if (data.canConvert<QString>()) {
    raw = data.toString().toUtf8();
  }
  if (raw.isEmpty()) {
    return {};
  }
  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  return doc.isObject() ? doc.object().toVariantMap() : QVariantMap{};
}

QString BrowserUtils::ensureTabTransferServer() {
  if (m_tabTransferServer && m_tabTransferServer->isListening()) {
    return m_tabTransferServerPath;
  }

  m_tabTransferServerPath =
      tabDndRuntimeDir() + QStringLiteral("/mb-tabdnd-%1.sock")
                               .arg(QCoreApplication::applicationPid());
  QLocalServer::removeServer(m_tabTransferServerPath);
  QFile::remove(m_tabTransferServerPath);

  if (!m_tabTransferServer) {
    m_tabTransferServer = new QLocalServer(this);
    m_tabTransferServer->setSocketOptions(QLocalServer::UserAccessOption);
    connect(m_tabTransferServer, &QLocalServer::newConnection, this, [this]() {
      while (m_tabTransferServer &&
             m_tabTransferServer->hasPendingConnections()) {
        QLocalSocket *sock = m_tabTransferServer->nextPendingConnection();
        if (!sock) {
          continue;
        }
        auto *rxBuf = new QByteArray();
        auto handleReadable = [this, sock, rxBuf]() {
          rxBuf->append(sock->readAll());
          QByteArray reqPayload;
          while (tryExtractFramedPacket(*rxBuf, reqPayload)) {
            const QJsonDocument reqDoc = QJsonDocument::fromJson(reqPayload);
            const QJsonObject reqObj =
                reqDoc.isObject() ? reqDoc.object() : QJsonObject{};
            const QString op = reqObj.value(QStringLiteral("op")).toString();
            const QString windowId =
                reqObj.value(QStringLiteral("windowId")).toString();
            const QString tabUniqueId =
                reqObj.value(QStringLiteral("tabUniqueId")).toString();
            const int tabIndex =
                reqObj.value(QStringLiteral("tabIndex")).toInt(-1);

            if (op == QLatin1String("commit")) {
              Q_EMIT tabTransferCommitted(windowId, tabUniqueId, tabIndex);
              sock->write(framePacket(QByteArrayLiteral("{\"ok\":true}")));
              sock->flush();
              if (sock->bytesToWrite() > 0) {
                sock->waitForBytesWritten(300);
              }
              sock->disconnectFromServer();
              return;
            }

            if (op == QLatin1String("info")) {
              QJsonArray winArr;
              for (auto it = m_registeredDropWindows.constBegin();
                   it != m_registeredDropWindows.constEnd(); ++it) {
                const TabDropWindowInfo &info = it.value();
                if (info.tabCount <= 0) {
                  continue;
                }
                QJsonObject wObj;
                wObj.insert(QStringLiteral("windowId"), info.windowId);
                wObj.insert(QStringLiteral("incognito"), info.incognito);
                wObj.insert(QStringLiteral("activeTabTitle"),
                            info.activeTabTitle);
                wObj.insert(QStringLiteral("tabCount"), info.tabCount);
                wObj.insert(QStringLiteral("tabTitles"),
                            QJsonArray::fromStringList(info.tabTitles));
                winArr.append(wObj);
              }
              QJsonObject replyObj;
              replyObj.insert(QStringLiteral("ok"), true);
              replyObj.insert(
                  QStringLiteral("pid"),
                  static_cast<qint64>(QCoreApplication::applicationPid()));
              replyObj.insert(QStringLiteral("serverName"),
                              m_tabTransferServerPath);
              replyObj.insert(QStringLiteral("windows"), winArr);
              sock->write(framePacket(
                  QJsonDocument(replyObj).toJson(QJsonDocument::Compact)));
              sock->flush();
              if (sock->bytesToWrite() > 0) {
                sock->waitForBytesWritten(300);
              }
              sock->disconnectFromServer();
              return;
            }

            if (op == QLatin1String("drop")) {
              const int insertIndex =
                  reqObj.value(QStringLiteral("insertIndex")).toInt(-1);
              const QVariantMap tabState =
                  reqObj.value(QStringLiteral("tabState"))
                      .toObject()
                      .toVariantMap();
              const bool hasTarget = m_registeredDropWindows.contains(windowId);
              const bool stateValid =
                  !tabState.isEmpty() &&
                  (tabState.value(QStringLiteral("valid")).toBool() ||
                   tabState.contains(QStringLiteral("url")) ||
                   tabState.contains(QStringLiteral("uniqueId")));
              const bool modeMatches =
                  hasTarget &&
                  (m_registeredDropWindows.value(windowId).incognito ==
                   tabState.value(QStringLiteral("incognito")).toBool());
              if (!hasTarget || !stateValid || !modeMatches) {
                sock->write(framePacket(
                    QByteArrayLiteral("{\"ok\":false,\"error\":\"target-"
                                      "unavailable-or-incognito-mismatch\"}")));
                sock->flush();
                if (sock->bytesToWrite() > 0) {
                  sock->waitForBytesWritten(300);
                }
                sock->disconnectFromServer();
                return;
              }
              const QString requestId =
                  QUuid::createUuid().toString(QUuid::WithoutBraces);
              m_pendingDropSockets.insert(requestId, sock);
              Q_EMIT remoteTabDropRequested(requestId, windowId, tabState,
                                            insertIndex);
              if (m_pendingDropSockets.contains(requestId)) {
                respondRemoteTabDrop(requestId, false,
                                     QStringLiteral("unhandled"));
              }
              return;
            }

            const QString requestId =
                QUuid::createUuid().toString(QUuid::WithoutBraces);
            m_pendingExportSockets.insert(requestId, sock);
            Q_EMIT tabExportRequested(requestId, windowId, tabUniqueId,
                                      tabIndex);

            if (m_pendingExportSockets.contains(requestId)) {
              QVariantMap fallback;
              fallback.insert(QStringLiteral("ok"), false);
              completeTabExportRequest(requestId, fallback);
            }
            return;
          }
        };
        connect(sock, &QLocalSocket::disconnected, sock, [this, sock, rxBuf]() {
          for (auto it = m_pendingExportSockets.begin();
               it != m_pendingExportSockets.end();) {
            if (it.value() == sock) {
              it = m_pendingExportSockets.erase(it);
            } else {
              ++it;
            }
          }
          for (auto it = m_pendingDropSockets.begin();
               it != m_pendingDropSockets.end();) {
            if (it.value() == sock) {
              it = m_pendingDropSockets.erase(it);
            } else {
              ++it;
            }
          }
          delete rxBuf;
          sock->deleteLater();
        });
        connect(sock, &QLocalSocket::readyRead, this, handleReadable);
        if (sock->bytesAvailable() > 0) {
          handleReadable();
        }
      }
    });
  }

  if (!m_tabTransferServer->listen(m_tabTransferServerPath)) {
    qWarning() << "Failed to listen on tab transfer socket:"
               << m_tabTransferServerPath << m_tabTransferServer->errorString();
    return QString();
  }
  return m_tabTransferServerPath;
}

void BrowserUtils::completeTabExportRequest(const QString &requestId,
                                            const QVariantMap &state) {
  QLocalSocket *sock = m_pendingExportSockets.take(requestId);
  if (!sock) {
    return;
  }
  QVariantMap reply = state;
  if (!reply.contains(QStringLiteral("ok"))) {
    reply.insert(QStringLiteral("ok"), true);
  }
  const QByteArray json = QJsonDocument(QJsonObject::fromVariantMap(reply))
                              .toJson(QJsonDocument::Compact);
  sock->write(framePacket(json));
  sock->flush();
  sock->waitForBytesWritten(300);
  sock->disconnectFromServer();
}

namespace {
QVariantMap sendTabTransferPacket(const QString &serverName,
                                  const QJsonObject &req,
                                  int connectTimeoutMs = 1000,
                                  int replyTimeoutMs = 2000) {
  QVariantMap fail;
  fail.insert(QStringLiteral("ok"), false);
  if (serverName.isEmpty()) {
    return fail;
  }

  QLocalSocket sock;
  sock.connectToServer(serverName);
  if (!sock.waitForConnected(connectTimeoutMs)) {
    qWarning() << "Tab transfer connect failed:" << serverName
               << sock.errorString();
    return fail;
  }

  sock.write(framePacket(QJsonDocument(req).toJson(QJsonDocument::Compact)));
  sock.flush();
  if (sock.bytesToWrite() > 0) {
    sock.waitForBytesWritten(qMin(500, replyTimeoutMs));
  }

  QByteArray rxBuf;
  QElapsedTimer timer;
  timer.start();
  while (timer.elapsed() < replyTimeoutMs) {
    const int remainingMs =
        qMax(1, replyTimeoutMs - static_cast<int>(timer.elapsed()));
    if (sock.bytesAvailable() > 0 ||
        sock.waitForReadyRead(qMin(250, remainingMs))) {
      rxBuf.append(sock.readAll());
      QByteArray replyBytes;
      if (tryExtractFramedPacket(rxBuf, replyBytes)) {
        const QJsonDocument doc = QJsonDocument::fromJson(replyBytes);
        if (doc.isObject()) {
          return doc.object().toVariantMap();
        }
        return fail;
      }
    } else if (sock.state() == QLocalSocket::UnconnectedState) {
      rxBuf.append(sock.readAll());
      QByteArray replyBytes;
      if (tryExtractFramedPacket(rxBuf, replyBytes)) {
        const QJsonDocument doc = QJsonDocument::fromJson(replyBytes);
        if (doc.isObject()) {
          return doc.object().toVariantMap();
        }
      }
      break;
    }
  }
  qWarning() << "Tab transfer reply timed out:" << serverName
             << "op=" << req.value(QStringLiteral("op")).toString()
             << "elapsedMs=" << timer.elapsed() << "state=" << sock.state()
             << "err=" << sock.errorString();
  return fail;
}
} // namespace

QVariantMap BrowserUtils::requestCrossProcessTabTransfer(
    const QString &serverName, const QString &sourceWindowId,
    const QString &tabUniqueId, int tabIndex) {
  QJsonObject req;
  req.insert(QStringLiteral("op"), QStringLiteral("export"));
  req.insert(QStringLiteral("windowId"), sourceWindowId);
  req.insert(QStringLiteral("tabUniqueId"), tabUniqueId);
  req.insert(QStringLiteral("tabIndex"), tabIndex);
  return sendTabTransferPacket(serverName, req);
}

bool BrowserUtils::confirmCrossProcessTabTransfer(const QString &serverName,
                                                  const QString &sourceWindowId,
                                                  const QString &tabUniqueId,
                                                  int tabIndex) {
  QJsonObject req;
  req.insert(QStringLiteral("op"), QStringLiteral("commit"));
  req.insert(QStringLiteral("windowId"), sourceWindowId);
  req.insert(QStringLiteral("tabUniqueId"), tabUniqueId);
  req.insert(QStringLiteral("tabIndex"), tabIndex);
  return sendTabTransferPacket(serverName, req)
      .value(QStringLiteral("ok"))
      .toBool();
}

bool BrowserUtils::openNewWindowWithTabState(const QVariantMap &tabState,
                                             bool incognito) {
  flushSharedCookies();

  const QString runtimeDir = tabDndRuntimeDir();
  cleanupStaleTabHandoffs(runtimeDir);

  static std::atomic<quint64> s_handoffSeq{0};
  const QString handoffPath =
      QStringLiteral("%1/morph-tab-handoff-%2-%3-%4.json")
          .arg(runtimeDir)
          .arg(QCoreApplication::applicationPid())
          .arg(++s_handoffSeq)
          .arg(QUuid::createUuid().toString(QUuid::Id128));

  QVariantMap payload = tabState;
  payload.insert(QStringLiteral("incognito"), incognito);
  const QByteArray json = QJsonDocument(QJsonObject::fromVariantMap(payload))
                              .toJson(QJsonDocument::Compact);

  QSaveFile out(handoffPath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  if (out.write(json) != json.size() || !out.commit()) {
    return false;
  }
  QFile::setPermissions(handoffPath,
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner);

  if (!launchNewWindowProcess(
          buildNewWindowArguments(QUrl(), incognito, handoffPath))) {
    QFile::remove(handoffPath);
    return false;
  }
  return true;
}

bool BrowserUtils::openNewWindowWithTabAttach(qulonglong tabId,
                                              const QVariantMap &tabState,
                                              bool incognito) {
  if (tabId == 0 || !TabHostClient::instance()->enabled()) {
    return openNewWindowWithTabState(tabState, incognito);
  }

  if (!TabHostClient::instance()->parkTab(tabId, 0)) {
    return openNewWindowWithTabState(tabState, incognito);
  }

  const QString runtimeDir = tabDndRuntimeDir();
  cleanupStaleTabHandoffs(runtimeDir);

  static std::atomic<quint64> s_attachHandoffSeq{0};
  const QString handoffPath =
      QStringLiteral("%1/morph-tab-handoff-%2-%3-%4.json")
          .arg(runtimeDir)
          .arg(QCoreApplication::applicationPid())
          .arg(++s_attachHandoffSeq)
          .arg(QUuid::createUuid().toString(QUuid::Id128));

  QVariantMap payload = tabState;
  payload.insert(QStringLiteral("valid"), true);
  payload.insert(QStringLiteral("incognito"), incognito);
  payload.insert(QStringLiteral("attachTabId"), tabId);
  const QByteArray json = QJsonDocument(QJsonObject::fromVariantMap(payload))
                              .toJson(QJsonDocument::Compact);

  QSaveFile out(handoffPath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) ||
      out.write(json) != json.size() || !out.commit()) {
    return false;
  }
  QFile::setPermissions(handoffPath,
                        QFileDevice::ReadOwner | QFileDevice::WriteOwner);

  qint64 childPid = 0;
  if (!launchNewWindowProcess(
          buildNewWindowArguments(QUrl(), incognito, handoffPath, tabId),
          &childPid)) {
    QFile::remove(handoffPath);
    return false;
  }

  TabHostClient::instance()->parkTab(tabId, childPid);
  return true;
}

QVariantMap BrowserUtils::consumeTabHandoffFile(const QString &filePath) {
  QVariantMap empty;
  if (filePath.isEmpty()) {
    return empty;
  }
  QFile file(filePath);
  if (!file.exists()) {
    return empty;
  }
  QByteArray raw;
  if (file.open(QIODevice::ReadOnly)) {
    raw = file.readAll();
    file.close();
  }
  QFile::remove(filePath);

  const QJsonDocument doc = QJsonDocument::fromJson(raw);
  if (!doc.isObject()) {
    return empty;
  }
  QVariantMap result = doc.object().toVariantMap();
  result.insert(QStringLiteral("valid"), true);
  return result;
}

bool BrowserUtils::prefersOverlayTabDrag() const {
  if (qEnvironmentVariableIsSet("MORPH_OVERLAY_TAB_DRAG")) {
    return qEnvironmentVariableIntValue("MORPH_OVERLAY_TAB_DRAG") != 0;
  }
  if (qEnvironmentVariableIntValue("MORPH_FORCE_OS_TAB_DRAG") == 1) {
    return false;
  }
  return QGuiApplication::platformName().startsWith(QStringLiteral("wayland"),
                                                    Qt::CaseInsensitive);
}

void BrowserUtils::registerTabDropWindow(const QString &windowId,
                                         bool incognito,
                                         const QString &activeTabTitle,
                                         int tabCount,
                                         const QStringList &tabTitles) {
  if (windowId.isEmpty()) {
    return;
  }
  ensureTabTransferServer();
  TabDropWindowInfo info;
  info.windowId = windowId;
  info.incognito = incognito;
  info.activeTabTitle = activeTabTitle;
  info.tabCount = tabCount;
  info.tabTitles = tabTitles;
  m_registeredDropWindows.insert(windowId, info);
}

void BrowserUtils::unregisterTabDropWindow(const QString &windowId) {
  if (windowId.isEmpty()) {
    return;
  }
  m_registeredDropWindows.remove(windowId);
}

QVariantList
BrowserUtils::listTabTransferTargets(const QString &excludeWindowId,
                                     bool incognito) {
  QVariantList result;
  const QString ownServer = ensureTabTransferServer();
  const qint64 ownPid = QCoreApplication::applicationPid();

  for (auto it = m_registeredDropWindows.constBegin();
       it != m_registeredDropWindows.constEnd(); ++it) {
    const TabDropWindowInfo &info = it.value();
    if (info.windowId == excludeWindowId || info.incognito != incognito ||
        info.tabCount <= 0) {
      continue;
    }
    QVariantMap entry;
    entry.insert(QStringLiteral("serverName"), ownServer);
    entry.insert(QStringLiteral("pid"), ownPid);
    entry.insert(QStringLiteral("windowId"), info.windowId);
    entry.insert(QStringLiteral("incognito"), info.incognito);
    entry.insert(QStringLiteral("activeTabTitle"), info.activeTabTitle);
    entry.insert(QStringLiteral("tabCount"), info.tabCount);
    entry.insert(QStringLiteral("tabTitles"), info.tabTitles);
    entry.insert(QStringLiteral("sameProcess"), true);
    result.append(entry);
  }

  const QString ownFileName = QFileInfo(ownServer).fileName();
  const bool hasProcFs = QFileInfo::exists(QStringLiteral("/proc/1"));
  const QFileInfoList entries =
      QDir(tabDndRuntimeDir())
          .entryInfoList(QStringList{QStringLiteral("mb-tabdnd-*.sock")},
                         QDir::System | QDir::Files | QDir::NoSymLinks,
                         QDir::Name);

  QJsonObject infoReq;
  infoReq.insert(QStringLiteral("op"), QStringLiteral("info"));

  for (const QFileInfo &fi : entries) {
    if (fi.fileName() == ownFileName || fi.absoluteFilePath() == ownServer) {
      continue;
    }
    const QString base = fi.completeBaseName(); // mb-tabdnd-<pid>
    const qint64 remotePid =
        base.mid(QStringLiteral("mb-tabdnd-").size()).toLongLong();
    if (remotePid == ownPid) {
      continue;
    }
    if (hasProcFs && remotePid > 0 &&
        !QFileInfo::exists(QStringLiteral("/proc/%1").arg(remotePid))) {
      QFile::remove(fi.absoluteFilePath());
      continue;
    }

    QVariantMap reply =
        sendTabTransferPacket(fi.absoluteFilePath(), infoReq, 350, 1200);
    if (!reply.value(QStringLiteral("ok")).toBool() &&
        (!hasProcFs || remotePid <= 0 ||
         QFileInfo::exists(QStringLiteral("/proc/%1").arg(remotePid)))) {
      reply = sendTabTransferPacket(fi.absoluteFilePath(), infoReq, 350, 1200);
    }
    if (!reply.value(QStringLiteral("ok")).toBool()) {
      continue;
    }
    const QVariantList windows =
        reply.value(QStringLiteral("windows")).toList();
    const QString srvName =
        reply.value(QStringLiteral("serverName")).toString().isEmpty()
            ? fi.absoluteFilePath()
            : reply.value(QStringLiteral("serverName")).toString();
    const qint64 replyPid = reply.value(QStringLiteral("pid")).toLongLong();
    for (const QVariant &wVar : windows) {
      const QVariantMap wMap = wVar.toMap();
      const QString winId = wMap.value(QStringLiteral("windowId")).toString();
      const int tabCount = wMap.value(QStringLiteral("tabCount")).toInt();
      const bool winIncog = wMap.value(QStringLiteral("incognito")).toBool();
      if (winId.isEmpty() || winId == excludeWindowId ||
          winIncog != incognito || tabCount <= 0) {
        continue;
      }
      QVariantMap entry;
      entry.insert(QStringLiteral("serverName"), srvName);
      entry.insert(QStringLiteral("pid"), replyPid > 0 ? replyPid : remotePid);
      entry.insert(QStringLiteral("windowId"), winId);
      entry.insert(QStringLiteral("incognito"), winIncog);
      entry.insert(QStringLiteral("activeTabTitle"),
                   wMap.value(QStringLiteral("activeTabTitle")).toString());
      entry.insert(QStringLiteral("tabCount"), tabCount);
      entry.insert(QStringLiteral("tabTitles"),
                   wMap.value(QStringLiteral("tabTitles")).toStringList());
      entry.insert(QStringLiteral("sameProcess"), false);
      result.append(entry);
    }
  }

  return result;
}

bool BrowserUtils::pushTabToTransferTarget(const QString &targetServerName,
                                           const QString &targetWindowId,
                                           const QVariantMap &tabState,
                                           int insertIndex) {
  const bool stateValid = !tabState.isEmpty() &&
                          (tabState.value(QStringLiteral("valid")).toBool() ||
                           tabState.contains(QStringLiteral("url")) ||
                           tabState.contains(QStringLiteral("uniqueId")));
  if (targetWindowId.isEmpty() || !stateValid) {
    return false;
  }

  flushSharedCookies();

  const QString ownServer = ensureTabTransferServer();
  if (targetServerName.isEmpty() || targetServerName == ownServer) {
    if (!m_registeredDropWindows.contains(targetWindowId)) {
      return false;
    }
    if (m_registeredDropWindows.value(targetWindowId).incognito !=
        tabState.value(QStringLiteral("incognito")).toBool()) {
      return false;
    }
    const QString reqId =
        QStringLiteral("local-%1")
            .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    m_pendingInProcessDrops.insert(reqId, false);
    Q_EMIT remoteTabDropRequested(reqId, targetWindowId, tabState, insertIndex);
    return m_pendingInProcessDrops.take(reqId);
  }

  QJsonObject req;
  req.insert(QStringLiteral("op"), QStringLiteral("drop"));
  req.insert(QStringLiteral("windowId"), targetWindowId);
  req.insert(QStringLiteral("insertIndex"), insertIndex);
  req.insert(QStringLiteral("tabState"), QJsonObject::fromVariantMap(tabState));

  const QVariantMap reply =
      sendTabTransferPacket(targetServerName, req, 400, 3000);
  return reply.value(QStringLiteral("ok")).toBool();
}

void BrowserUtils::respondRemoteTabDrop(const QString &requestId, bool accepted,
                                        const QString &error) {
  if (m_pendingInProcessDrops.contains(requestId)) {
    m_pendingInProcessDrops.insert(requestId, accepted);
    return;
  }
  QLocalSocket *sock = m_pendingDropSockets.take(requestId);
  if (!sock) {
    return;
  }
  QJsonObject reply;
  reply.insert(QStringLiteral("ok"), accepted);
  if (!error.isEmpty()) {
    reply.insert(QStringLiteral("error"), error);
  }
  sock->write(framePacket(QJsonDocument(reply).toJson(QJsonDocument::Compact)));
  sock->flush();
  sock->waitForBytesWritten(300);
  sock->disconnectFromServer();
}

void BrowserUtils::persistClipboardBeforeClose() {
  Morph::persistClipboardBeforeShutdown();
}

bool BrowserUtils::hasPointerDevice() const {
  const auto devices = QInputDevice::devices();
  for (const QInputDevice *dev : devices) {
    if (!dev) {
      continue;
    }
    const auto type = dev->type();
    if (type == QInputDevice::DeviceType::Mouse ||
        type == QInputDevice::DeviceType::TouchPad) {
      return true;
    }
  }
  return false;
}

bool BrowserUtils::defaultDesktopMode() const {
  return Morph::detectCurrentDesktopEnvironment();
}

bool BrowserUtils::accelerated2dCanvasEnabled() const {
  return Morph::shouldEnableAccelerated2dCanvas();
}

bool BrowserUtils::hasSavedDesktopModeSetting() const {
  QSettings settings;
  return settings.contains(QStringLiteral("setDesktopMode")) ||
         settings.contains(QStringLiteral("setdesktopmode")) ||
         settings.contains(QStringLiteral("tabletMode")) ||
         settings.contains(QStringLiteral("tabletmode"));
}

namespace {

QString formatColonHex(const QByteArray &raw) {
  const QByteArray hex = raw.toHex().toUpper();
  QString out;
  out.reserve(hex.size() + hex.size() / 2);
  for (int i = 0; i < hex.size(); i += 2) {
    if (i > 0) {
      out.append(QLatin1Char(':'));
    }
    out.append(QChar::fromLatin1(hex.at(i)));
    if (i + 1 < hex.size()) {
      out.append(QChar::fromLatin1(hex.at(i + 1)));
    }
  }
  return out;
}

QString formatCertificateSerial(const QByteArray &serial) {
  const QString s = QString::fromLatin1(serial).trimmed().toUpper();
  if (s.isEmpty() || s.contains(QLatin1Char(':'))) {
    return s;
  }
  QString out;
  out.reserve(s.size() + s.size() / 2);
  for (int i = 0; i < s.size(); i += 2) {
    if (i > 0) {
      out.append(QLatin1Char(':'));
    }
    out.append(s.mid(i, 2));
  }
  return out;
}

QString sslProtocolLabel(QSsl::SslProtocol proto) {
  QT_WARNING_PUSH
  QT_WARNING_DISABLE_DEPRECATED
  switch (proto) {
  case QSsl::TlsV1_3:
  case QSsl::TlsV1_3OrLater:
    return QStringLiteral("TLS 1.3");
  case QSsl::TlsV1_2:
  case QSsl::TlsV1_2OrLater:
    return QStringLiteral("TLS 1.2");
  case QSsl::TlsV1_1:
    return QStringLiteral("TLS 1.1");
  case QSsl::TlsV1_0:
    return QStringLiteral("TLS 1.0");
  case QSsl::DtlsV1_2:
  case QSsl::DtlsV1_2OrLater:
    return QStringLiteral("DTLS 1.2");
  case QSsl::DtlsV1_0:
    return QStringLiteral("DTLS 1.0");
  default:
    return QStringLiteral("TLS");
  }
  QT_WARNING_POP
}

QString keyAlgorithmLabel(QSsl::KeyAlgorithm alg) {
  switch (alg) {
  case QSsl::Rsa:
    return QStringLiteral("RSA");
  case QSsl::Ec:
    return QStringLiteral("ECDSA");
  case QSsl::Dsa:
    return QStringLiteral("DSA");
  case QSsl::Dh:
    return QStringLiteral("DH");
  default:
    return QStringLiteral("Opaque");
  }
}

QVariantMap serializeSslCertificate(const QSslCertificate &cert) {
  QVariantMap m;
  if (cert.isNull()) {
    return m;
  }
  const auto joinInfo = [](const QStringList &vals) {
    return vals.join(QStringLiteral(", "));
  };

  const QString cn = joinInfo(cert.subjectInfo(QSslCertificate::CommonName));
  const QString org = joinInfo(cert.subjectInfo(QSslCertificate::Organization));
  const QString ou =
      joinInfo(cert.subjectInfo(QSslCertificate::OrganizationalUnitName));
  const QString loc = joinInfo(cert.subjectInfo(QSslCertificate::LocalityName));
  const QString st =
      joinInfo(cert.subjectInfo(QSslCertificate::StateOrProvinceName));
  const QString country =
      joinInfo(cert.subjectInfo(QSslCertificate::CountryName));

  const QString issuerCn =
      joinInfo(cert.issuerInfo(QSslCertificate::CommonName));
  const QString issuerOrg =
      joinInfo(cert.issuerInfo(QSslCertificate::Organization));
  const QString issuerCountry =
      joinInfo(cert.issuerInfo(QSslCertificate::CountryName));

  const QDateTime now = QDateTime::currentDateTimeUtc();
  const QDateTime eff = cert.effectiveDate().toUTC();
  const QDateTime exp = cert.expiryDate().toUTC();

  const QSslKey pubKey = cert.publicKey();
  QStringList sans;
  const auto altNames = cert.subjectAlternativeNames();
  for (auto it = altNames.cbegin(); it != altNames.cend(); ++it) {
    QString prefix;
    switch (it.key()) {
    case QSsl::DnsEntry:
      prefix = QStringLiteral("DNS: ");
      break;
    case QSsl::IpAddressEntry:
      prefix = QStringLiteral("IP: ");
      break;
    case QSsl::EmailEntry:
      prefix = QStringLiteral("Email: ");
      break;
    default:
      prefix = QStringLiteral("URI: ");
      break;
    }
    const QString entry = prefix + it.value();
    if (!sans.contains(entry)) {
      sans.append(entry);
    }
  }

  const QString verRaw = QString::fromLatin1(cert.version()).trimmed();
  const QString verStr =
      verRaw.isEmpty()
          ? QString()
          : (verRaw.startsWith(QLatin1Char('v'), Qt::CaseInsensitive)
                 ? verRaw
                 : (QStringLiteral("v") + verRaw));

  m.insert(QStringLiteral("subjectDisplayName"), cert.subjectDisplayName());
  m.insert(QStringLiteral("commonName"),
           cn.isEmpty() ? cert.subjectDisplayName() : cn);
  m.insert(QStringLiteral("organization"), org);
  m.insert(QStringLiteral("organizationalUnit"), ou);
  m.insert(QStringLiteral("locality"), loc);
  m.insert(QStringLiteral("state"), st);
  m.insert(QStringLiteral("country"), country);
  m.insert(QStringLiteral("issuerDisplayName"), cert.issuerDisplayName());
  m.insert(QStringLiteral("issuerCommonName"),
           issuerCn.isEmpty() ? cert.issuerDisplayName() : issuerCn);
  m.insert(QStringLiteral("issuerOrganization"), issuerOrg);
  m.insert(QStringLiteral("issuerCountry"), issuerCountry);
  m.insert(QStringLiteral("serialNumber"),
           formatCertificateSerial(cert.serialNumber()));
  m.insert(QStringLiteral("version"), verStr);
  m.insert(QStringLiteral("effectiveDate"),
           eff.isValid()
               ? eff.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss 'UTC'"))
               : QString());
  m.insert(QStringLiteral("expiryDate"),
           exp.isValid()
               ? exp.toString(QStringLiteral("yyyy-MM-dd hh:mm:ss 'UTC'"))
               : QString());
  m.insert(QStringLiteral("isExpired"), exp.isValid() && now > exp);
  m.insert(QStringLiteral("isNotYetValid"), eff.isValid() && now < eff);
  m.insert(QStringLiteral("isSelfSigned"), cert.isSelfSigned());
  m.insert(QStringLiteral("publicKeyAlgorithm"),
           pubKey.isNull() ? QString() : keyAlgorithmLabel(pubKey.algorithm()));
  m.insert(QStringLiteral("publicKeyBits"),
           pubKey.isNull() ? 0 : pubKey.length());
  m.insert(QStringLiteral("sha256"),
           formatColonHex(cert.digest(QCryptographicHash::Sha256)));
  m.insert(QStringLiteral("sha1"),
           formatColonHex(cert.digest(QCryptographicHash::Sha1)));
  m.insert(QStringLiteral("subjectAlternativeNames"), sans);
  m.insert(QStringLiteral("pem"), QString::fromLatin1(cert.toPem()));
  return m;
}

std::atomic<quint64> s_certInspectSeq{0};

} // namespace

QVariantMap BrowserUtils::parseCertificatePem(const QString &pem) const {
  const QList<QSslCertificate> certs =
      QSslCertificate::fromData(pem.toUtf8(), QSsl::Pem);
  if (certs.isEmpty()) {
    return QVariantMap();
  }
  return serializeSslCertificate(certs.first());
}

QVariantMap
BrowserUtils::allocatePdfSaveTarget(const QString &suggestedTitle,
                                    const QUrl &pageUrl,
                                    const QString &preferredDir) const {
  QString dir = preferredDir.trimmed();
  if (dir.isEmpty()) {
    dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  }
  if (dir.isEmpty()) {
    dir = QDir::homePath() + QStringLiteral("/Downloads");
  }
  dir = QDir::cleanPath(dir);
  QDir().mkpath(dir);

  auto sanitizeStem = [](QString text) -> QString {
    text.replace(
        QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f\"/:*?\\\\<>|~]")),
        QStringLiteral("_"));
    text.replace(QRegularExpression(QStringLiteral("\\s+")),
                 QStringLiteral(" "));
    text = text.trimmed();
    while (text.startsWith(QLatin1Char('.'))) {
      text.remove(0, 1);
      text = text.trimmed();
    }
    while (text.endsWith(QLatin1Char('.'))) {
      text.chop(1);
      text = text.trimmed();
    }
    if (text.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
      text.chop(4);
      text = text.trimmed();
    }
    if (text.size() > 120) {
      text = text.left(120).trimmed();
    }
    return text;
  };

  QString base = sanitizeStem(suggestedTitle);
  if (base.isEmpty() && pageUrl.isValid()) {
    base = sanitizeStem(pageUrl.host());
  }
  if (base.isEmpty()) {
    base = QStringLiteral("page");
  }

  QString fileName = base + QStringLiteral(".pdf");
  QString filePath = dir + QLatin1Char('/') + fileName;
  for (int i = 1; QFileInfo::exists(filePath) && i < 10000; ++i) {
    fileName = QStringLiteral("%1 (%2).pdf").arg(base).arg(i);
    filePath = dir + QLatin1Char('/') + fileName;
  }

  QVariantMap out;
  out.insert(QStringLiteral("directory"), dir);
  out.insert(QStringLiteral("fileName"), fileName);
  out.insert(QStringLiteral("filePath"), filePath);
  return out;
}

qint64 BrowserUtils::fileSize(const QString &filePath) const {
  if (filePath.isEmpty()) {
    return 0;
  }
  const QFileInfo fi(filePath);
  return (fi.exists() && fi.isFile()) ? fi.size() : 0;
}

bool BrowserUtils::removeLocalFile(const QString &filePath) const {
  if (filePath.isEmpty()) {
    return false;
  }
  return QFile::remove(filePath);
}

QVariantList BrowserUtils::listPrinters() const {
  QVariantList result;
  QSet<QString> seen;

  const QList<QPrinterInfo> available = QPrinterInfo::availablePrinters();
  for (const QPrinterInfo &info : available) {
    const QString name = info.printerName().trimmed();
    if (name.isEmpty() || seen.contains(name)) {
      continue;
    }
    seen.insert(name);
    QVariantMap entry;
    entry.insert(QStringLiteral("name"), name);
    entry.insert(QStringLiteral("description"), info.description());
    entry.insert(QStringLiteral("location"), info.location());
    entry.insert(QStringLiteral("makeAndModel"), info.makeAndModel());
    entry.insert(QStringLiteral("isDefault"), info.isDefault());
    entry.insert(QStringLiteral("state"), static_cast<int>(info.state()));
    result.append(entry);
  }

  // Fallback to `lpstat` CLI if Qt's printsupport plugin was unavailable.
  if (result.isEmpty()) {
    QString defaultPrinter;
    QProcess defProc;
    defProc.start(QStringLiteral("lpstat"), QStringList{QStringLiteral("-d")});
    if (defProc.waitForFinished(1500) && defProc.exitCode() == 0) {
      const QString out = QString::fromUtf8(defProc.readAllStandardOutput());
      const int colon = out.lastIndexOf(QLatin1Char(':'));
      if (colon >= 0) {
        defaultPrinter = out.mid(colon + 1).trimmed();
      }
    }

    QProcess listProc;
    listProc.start(QStringLiteral("lpstat"), QStringList{QStringLiteral("-a")});
    if (listProc.waitForFinished(1500) && listProc.exitCode() == 0) {
      const QStringList lines =
          QString::fromUtf8(listProc.readAllStandardOutput())
              .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
      for (const QString &line : lines) {
        const QString name = line.section(QLatin1Char(' '), 0, 0).trimmed();
        if (name.isEmpty() || seen.contains(name)) {
          continue;
        }
        seen.insert(name);
        QVariantMap entry;
        entry.insert(QStringLiteral("name"), name);
        entry.insert(QStringLiteral("description"), QString());
        entry.insert(QStringLiteral("location"), QString());
        entry.insert(QStringLiteral("makeAndModel"), QString());
        entry.insert(QStringLiteral("isDefault"),
                     !defaultPrinter.isEmpty() && name == defaultPrinter);
        entry.insert(QStringLiteral("state"), 0);
        result.append(entry);
      }
    }
  }

  std::stable_sort(
      result.begin(), result.end(), [](const QVariant &a, const QVariant &b) {
        const QVariantMap ma = a.toMap();
        const QVariantMap mb = b.toMap();
        const bool defA = ma.value(QStringLiteral("isDefault")).toBool();
        const bool defB = mb.value(QStringLiteral("isDefault")).toBool();
        if (defA != defB) {
          return defA;
        }
        return ma.value(QStringLiteral("name"))
                   .toString()
                   .compare(mb.value(QStringLiteral("name")).toString(),
                            Qt::CaseInsensitive) < 0;
      });

  return result;
}

static QString cupsMediaForPageSize(const QString &pageSize) {
  const QString key = pageSize.trimmed().toUpper();
  if (key == QLatin1String("LETTER")) {
    return QStringLiteral("na_letter_8.5x11in");
  }
  if (key == QLatin1String("LEGAL")) {
    return QStringLiteral("na_legal_8.5x14in");
  }
  if (key == QLatin1String("A3")) {
    return QStringLiteral("iso_a3_297x420mm");
  }
  if (key == QLatin1String("A5")) {
    return QStringLiteral("iso_a5_148x210mm");
  }
  return QStringLiteral("iso_a4_210x297mm");
}

static QString sanitizePageRanges(const QString &raw) {
  QString cleaned;
  cleaned.reserve(raw.size());
  for (const QChar &ch : raw) {
    if (ch.isDigit() || ch == QLatin1Char('-') || ch == QLatin1Char(',')) {
      cleaned.append(ch);
    }
  }
  while (cleaned.startsWith(QLatin1Char(',')) ||
         cleaned.startsWith(QLatin1Char('-'))) {
    cleaned.remove(0, 1);
  }
  while (cleaned.endsWith(QLatin1Char(',')) ||
         cleaned.endsWith(QLatin1Char('-'))) {
    cleaned.chop(1);
  }
  return cleaned;
}

QVariantMap BrowserUtils::printPdfFileToPrinter(
    const QString &printerName, const QString &pdfPath, const QString &jobTitle,
    const QVariantMap &options) const {
  QVariantMap out;
  out.insert(QStringLiteral("ok"), false);
  out.insert(QStringLiteral("jobId"), 0);

  const QString trimmedPrinter = printerName.trimmed();
  if (trimmedPrinter.isEmpty()) {
    out.insert(QStringLiteral("error"), tr("No printer selected"));
    return out;
  }

  const QFileInfo pdfInfo(pdfPath);
  if (!pdfInfo.exists() || !pdfInfo.isFile() || pdfInfo.size() <= 0) {
    out.insert(QStringLiteral("error"),
               tr("PDF document to print could not be prepared"));
    return out;
  }

  const int copies =
      qBound(1, options.value(QStringLiteral("copies"), 1).toInt(), 99);
  const QString media = cupsMediaForPageSize(
      options.value(QStringLiteral("pageSize"), QStringLiteral("A4"))
          .toString());
  const bool landscape =
      options.value(QStringLiteral("landscape"), false).toBool();
  const QString pageRanges = sanitizePageRanges(
      options.value(QStringLiteral("pageRanges")).toString());
  const bool duplex = options.value(QStringLiteral("duplex"), false).toBool();
  const QString title =
      jobTitle.trimmed().isEmpty() ? pdfInfo.fileName() : jobTitle.trimmed();

  // Primary path: direct vector PDF submission via libcups.so.2 (opaque option
  // pointers only).
  QLibrary cupsLib(QStringLiteral("cups"), 2);
  if (!cupsLib.load()) {
    cupsLib.setFileName(QStringLiteral("cups"));
    cupsLib.load();
  }
  if (cupsLib.isLoaded()) {
    using CupsAddOptionFn = int (*)(const char *, const char *, int, void **);
    using CupsFreeOptionsFn = void (*)(int, void *);
    using CupsPrintFileFn =
        int (*)(const char *, const char *, const char *, int, void *);
    using CupsLastErrorStringFn = const char *(*)(void);

    auto fnAddOpt =
        reinterpret_cast<CupsAddOptionFn>(cupsLib.resolve("cupsAddOption"));
    auto fnFreeOpts =
        reinterpret_cast<CupsFreeOptionsFn>(cupsLib.resolve("cupsFreeOptions"));
    auto fnPrintFile =
        reinterpret_cast<CupsPrintFileFn>(cupsLib.resolve("cupsPrintFile"));
    auto fnLastErr = reinterpret_cast<CupsLastErrorStringFn>(
        cupsLib.resolve("cupsLastErrorString"));

    if (fnAddOpt && fnFreeOpts && fnPrintFile) {
      void *cupsOpts = nullptr;
      int numOpts = 0;
      const QByteArray copiesStr = QByteArray::number(copies);
      const QByteArray mediaStr = media.toUtf8();
      numOpts = fnAddOpt("copies", copiesStr.constData(), numOpts, &cupsOpts);
      numOpts = fnAddOpt("media", mediaStr.constData(), numOpts, &cupsOpts);
      numOpts = fnAddOpt("orientation-requested", landscape ? "4" : "3",
                         numOpts, &cupsOpts);
      numOpts = fnAddOpt("fit-to-page", "true", numOpts, &cupsOpts);
      numOpts = fnAddOpt("sides", duplex ? "two-sided-long-edge" : "one-sided",
                         numOpts, &cupsOpts);
      if (!pageRanges.isEmpty()) {
        const QByteArray rangeBytes = pageRanges.toUtf8();
        numOpts =
            fnAddOpt("page-ranges", rangeBytes.constData(), numOpts, &cupsOpts);
      }

      const QByteArray printerBytes = trimmedPrinter.toUtf8();
      const QByteArray fileBytes = pdfInfo.absoluteFilePath().toUtf8();
      const QByteArray titleBytes = title.toUtf8();
      const int jobId =
          fnPrintFile(printerBytes.constData(), fileBytes.constData(),
                      titleBytes.constData(), numOpts, cupsOpts);
      const QString errStr = (jobId <= 0 && fnLastErr && fnLastErr())
                                 ? QString::fromUtf8(fnLastErr())
                                 : QString();
      fnFreeOpts(numOpts, cupsOpts);

      if (jobId > 0) {
        out.insert(QStringLiteral("ok"), true);
        out.insert(QStringLiteral("jobId"), jobId);
        out.insert(QStringLiteral("error"), QString());
        return out;
      }
      out.insert(QStringLiteral("error"),
                 errStr.isEmpty() ? tr("Failed to submit print job to CUPS")
                                  : errStr);
      return out;
    }
  }

  // Fallback path: `lp` command-line utility if libcups is unavailable.
  QStringList lpArgs;
  lpArgs << QStringLiteral("-d") << trimmedPrinter << QStringLiteral("-t")
         << title << QStringLiteral("-n") << QString::number(copies)
         << QStringLiteral("-o") << (QStringLiteral("media=") + media)
         << QStringLiteral("-o")
         << (landscape ? QStringLiteral("orientation-requested=4")
                       : QStringLiteral("orientation-requested=3"))
         << QStringLiteral("-o") << QStringLiteral("fit-to-page")
         << QStringLiteral("-o")
         << (duplex ? QStringLiteral("sides=two-sided-long-edge")
                    : QStringLiteral("sides=one-sided"));
  if (!pageRanges.isEmpty()) {
    lpArgs << QStringLiteral("-P") << pageRanges;
  }
  lpArgs << pdfInfo.absoluteFilePath();

  QProcess lpProc;
  lpProc.start(QStringLiteral("lp"), lpArgs);
  if (!lpProc.waitForStarted(2000)) {
    out.insert(QStringLiteral("error"),
               tr("No printing backend (CUPS/lp) is available on this system"));
    return out;
  }
  if (!lpProc.waitForFinished(10000) || lpProc.exitCode() != 0) {
    const QString err =
        QString::fromUtf8(lpProc.readAllStandardError()).trimmed();
    out.insert(QStringLiteral("error"),
               err.isEmpty() ? tr("Printing failed") : err);
    return out;
  }
  out.insert(QStringLiteral("ok"), true);
  out.insert(QStringLiteral("jobId"), 1);
  out.insert(QStringLiteral("error"), QString());
  return out;
}

bool BrowserUtils::renderSelectionToPdf(
    const QString &filePath, const QString &selectedHtml,
    const QString &selectedText, const QString &pageTitle,
    const QString &pageUrl, const QString &pageSizeName, bool landscape) const {
  const QString cleanPath = filePath.trimmed();
  if (cleanPath.isEmpty()) {
    return false;
  }
  const QString trimmedText = selectedText.trimmed();
  QString sanitizedHtml = selectedHtml.trimmed();
  if (trimmedText.isEmpty() && sanitizedHtml.isEmpty()) {
    return false;
  }

  const QFileInfo outInfo(cleanPath);
  if (!QDir().mkpath(outInfo.absolutePath())) {
    return false;
  }

  if (!sanitizedHtml.isEmpty()) {
    // Strip executable, embedded, form, image, and site-specific styling
    // tags/attributes so dark-mode pages always print cleanly as dark ink on
    // white paper.
    static const QRegularExpression kStripPairedTags(
        QStringLiteral("<(script|style|noscript|iframe|object|svg|canvas|video|"
                       "audio|form|button)[^>]*>[\\s\\S]*?</\\1>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kStripVoidTags(
        QStringLiteral("<(img|input|embed|source|track|meta|link|script|iframe|"
                       "svg)[^>]*/?>"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kStripAttrs(
        QStringLiteral("\\s+(style|class|id|on[a-z]+)\\s*=\\s*(\"[^\"]*\"|'[^']"
                       "*'|[^\\s>]+)"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression kStripJsHref(
        QStringLiteral("href\\s*=\\s*(\"|')\\s*javascript:[^\"']*\\1"),
        QRegularExpression::CaseInsensitiveOption);
    sanitizedHtml.remove(kStripPairedTags);
    sanitizedHtml.remove(kStripVoidTags);
    sanitizedHtml.remove(kStripAttrs);
    sanitizedHtml.replace(kStripJsHref, QStringLiteral("href=\"#\""));

    QTextDocument probe;
    probe.setHtml(sanitizedHtml);
    if (probe.toPlainText().trimmed().isEmpty()) {
      sanitizedHtml.clear();
    }
  }

  QString bodyHtml;
  if (!sanitizedHtml.isEmpty()) {
    bodyHtml = sanitizedHtml;
  } else {
    // Convert plain text paragraphs cleanly while preserving line breaks
    QString escaped = selectedText.toHtmlEscaped();
    escaped.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    escaped.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    const QStringList paragraphs = escaped.split(QStringLiteral("\n\n"));
    for (QString p : paragraphs) {
      p.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
      bodyHtml += QStringLiteral("<p>") + p + QStringLiteral("</p>");
    }
  }

  QString headerHtml;
  const QString cleanTitle = pageTitle.trimmed();
  const QString cleanUrl = pageUrl.trimmed();
  if (!cleanTitle.isEmpty() || !cleanUrl.isEmpty()) {
    headerHtml +=
        QStringLiteral("<div style=\"margin-bottom: 10pt; padding-bottom: 6pt; "
                       "border-bottom: 1px solid #cccccc;\">");
    if (!cleanTitle.isEmpty()) {
      headerHtml += QStringLiteral("<div style=\"font-size: 12pt; font-weight: "
                                   "bold; color: #111111;\">") +
                    cleanTitle.toHtmlEscaped() + QStringLiteral("</div>");
    }
    if (!cleanUrl.isEmpty()) {
      headerHtml += QStringLiteral("<div style=\"font-size: 8.5pt; color: "
                                   "#555555; margin-top: 2pt;\">") +
                    cleanUrl.toHtmlEscaped() + QStringLiteral("</div>");
    }
    headerHtml += QStringLiteral("</div>");
  }

  const QString fullHtml =
      QStringLiteral(
          "<!DOCTYPE html><html><head><meta charset=\"utf-8\"></head><body>") +
      headerHtml + QStringLiteral("<div>") + bodyHtml +
      QStringLiteral("</div></body></html>");

  QPageSize::PageSizeId psId = QPageSize::A4;
  const QString psKey = pageSizeName.trimmed().toLower();
  if (psKey == QLatin1String("letter")) {
    psId = QPageSize::Letter;
  } else if (psKey == QLatin1String("legal")) {
    psId = QPageSize::Legal;
  } else if (psKey == QLatin1String("a3")) {
    psId = QPageSize::A3;
  } else if (psKey == QLatin1String("a5")) {
    psId = QPageSize::A5;
  }

  QPageLayout layout(QPageSize(psId),
                     landscape ? QPageLayout::Landscape : QPageLayout::Portrait,
                     QMarginsF(15.0, 15.0, 15.0, 15.0),
                     QPageLayout::Millimeter);

  QPdfWriter writer(cleanPath);
  writer.setPageLayout(layout);
  writer.setResolution(96);
  writer.setCreator(QStringLiteral("Morph Browser"));
  writer.setTitle(cleanTitle.isEmpty() ? QStringLiteral("Selection")
                                       : cleanTitle);

  QTextDocument doc;
  doc.setDefaultFont(QFont(QStringLiteral("Sans Serif"), 10));
  doc.setDefaultStyleSheet(QStringLiteral(
      "body { color: #111111; font-size: 10.5pt; line-height: 1.45; }"
      "h1 { font-size: 15pt; margin: 8pt 0 4pt 0; }"
      "h2 { font-size: 13pt; margin: 7pt 0 4pt 0; }"
      "h3, h4 { font-size: 11.5pt; margin: 6pt 0 3pt 0; }"
      "p { margin: 0 0 6pt 0; }"
      "pre, code { font-family: monospace; font-size: 9.5pt; background-color: "
      "#f4f4f4; }"
      "blockquote { margin: 6pt 0 6pt 12pt; color: #333333; }"
      "a { color: #1a5fb4; text-decoration: underline; }"
      "table { border-collapse: collapse; margin: 6pt 0; }"
      "td, th { border: 1px solid #cccccc; padding: 4pt 6pt; }"));
  doc.setHtml(fullHtml);
  doc.print(&writer);

  const QFileInfo resultInfo(cleanPath);
  return resultInfo.exists() && resultInfo.size() > 0;
}

QString BrowserUtils::createTempPrintPdfPath() const {
  QString cacheDir =
      QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  if (cacheDir.isEmpty()) {
    cacheDir = QDir::tempPath() + QStringLiteral("/morph-browser");
  }
  const QString pdfTmpDir =
      QDir::cleanPath(cacheDir + QStringLiteral("/pdf_tmp"));
  QDir().mkpath(pdfTmpDir);
  return pdfTmpDir + QStringLiteral("/print-") +
         QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".pdf");
}

namespace {
QString pdfTempRootDir() {
  QString cacheDir =
      QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  if (cacheDir.isEmpty()) {
    cacheDir = QDir::tempPath() + QStringLiteral("/morph-browser");
  }
  return QDir::cleanPath(cacheDir + QStringLiteral("/pdf_tmp"));
}

int estimatePdfPageCount(const QString &pdfPath) {
  QFile f(pdfPath);
  if (!f.open(QIODevice::ReadOnly)) {
    return 0;
  }
  // Cap direct scan at 16 MB for responsiveness
  const QByteArray bytes = f.read(16 * 1024 * 1024);
  if (bytes.isEmpty()) {
    return 0;
  }
  // Try /Type /Pages ... /Count N (take maximum /Count found across page tree)
  int maxCount = 0;
  static const QRegularExpression kPagesCountRe(
      QStringLiteral("/Type\\s*/Pages\\b[^>]{0,400}/Count\\s+(\\d+)"));
  const QString latin = QString::fromLatin1(bytes);
  auto it = kPagesCountRe.globalMatch(latin);
  while (it.hasNext()) {
    const int n = it.next().captured(1).toInt();
    if (n > maxCount && n < 100000) {
      maxCount = n;
    }
  }
  if (maxCount > 0) {
    return maxCount;
  }
  // Fallback: count individual /Type /Page dictionaries (excluding /Pages)
  static const QRegularExpression kSinglePageRe(
      QStringLiteral("/Type\\s*/Page(?![A-Za-z0-9])"));
  int singleCount = 0;
  auto sit = kSinglePageRe.globalMatch(latin);
  while (sit.hasNext()) {
    sit.next();
    ++singleCount;
  }
  return singleCount;
}

bool resolveBundledGhostscript(QString &gsBinOut,
                               QProcessEnvironment &envOut) {
  QStringList candidateRoots;
  const QString envBundle = qEnvironmentVariable("MORPH_BUNDLE_DIR").trimmed();
  if (!envBundle.isEmpty()) {
    candidateRoots.append(envBundle);
  }
  const QString appDir = QCoreApplication::applicationDirPath();
  if (!appDir.isEmpty()) {
    candidateRoots.append(QDir::cleanPath(appDir + QStringLiteral("/..")));
  }

  for (const QString &root : candidateRoots) {
    const QString gsPath =
        QDir::cleanPath(root + QStringLiteral("/libexec/gs"));
    const QFileInfo fi(gsPath);
    if (!fi.exists() || !fi.isFile() || !fi.isExecutable()) {
      continue;
    }
    gsBinOut = fi.absoluteFilePath();
    envOut = Morph::sanitizedChildEnvironment();
    const QString gsLibDir =
        QDir::cleanPath(root + QStringLiteral("/libexec/gs-lib"));
    QStringList gsLdPaths;
    if (QDir(gsLibDir).exists()) {
      gsLdPaths.append(gsLibDir);
    }
    const QString compatLibDir =
        qEnvironmentVariable("MORPH_COMPAT_LIB_DIR").trimmed();
    if (!compatLibDir.isEmpty() && QDir(compatLibDir).exists()) {
      gsLdPaths.append(compatLibDir);
    }
    if (!gsLdPaths.isEmpty()) {
      const QString prevLd = envOut.value(QStringLiteral("LD_LIBRARY_PATH"));
      if (!prevLd.isEmpty()) {
        gsLdPaths.append(prevLd);
      }
      envOut.insert(QStringLiteral("LD_LIBRARY_PATH"),
                    gsLdPaths.join(QLatin1Char(':')));
    }
    const QString gsShareRoot =
        QDir::cleanPath(root + QStringLiteral("/libexec/gs-share"));
    if (QDir(gsShareRoot).exists()) {
      QStringList gsPaths;
      const QStringList verDirs =
          QDir(gsShareRoot).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
      for (const QString &vd : verDirs) {
        const QString base = gsShareRoot + QLatin1Char('/') + vd;
        const QString resInit = base + QStringLiteral("/Resource/Init");
        const QString resDir = base + QStringLiteral("/Resource");
        const QString libDir = base + QStringLiteral("/lib");
        const QString fontDir = base + QStringLiteral("/Resource/Font");
        if (QDir(resInit).exists()) gsPaths.append(resInit);
        if (QDir(libDir).exists()) gsPaths.append(libDir);
        if (QDir(fontDir).exists()) gsPaths.append(fontDir);
        if (QDir(resDir).exists()) gsPaths.append(resDir);
      }
      if (!gsPaths.isEmpty()) {
        envOut.insert(QStringLiteral("GS_LIB"), gsPaths.join(QLatin1Char(':')));
      }
    }
    return true;
  }
  return false;
}
} // namespace

QString BrowserUtils::renderPdfPreviewAsync(const QString &pdfPath, int dpi,
                                            int maxPages) {
  const QString cleanPdf = pdfPath.trimmed();
  const QFileInfo pdfInfo(cleanPdf);
  if (cleanPdf.isEmpty() || !pdfInfo.exists() || !pdfInfo.isFile() ||
      pdfInfo.size() <= 0) {
    return QString();
  }

  const int clampedDpi = qBound(72, dpi, 200);
  const int clampedMax = qBound(1, maxPages, 100);
  const QString reqId = QUuid::createUuid().toString(QUuid::Id128);
  const QString tmpRoot = pdfTempRootDir();
  const QString previewDir =
      QDir::cleanPath(tmpRoot + QStringLiteral("/preview-") + reqId);
  if (!QDir().mkpath(previewDir)) {
    return QString();
  }

  const QString pdftoppmBin =
      QStandardPaths::findExecutable(QStringLiteral("pdftoppm"));
  const QString gsBin = QStandardPaths::findExecutable(QStringLiteral("gs"));
  const QString mutoolBin =
      QStandardPaths::findExecutable(QStringLiteral("mutool"));

  QString bundledGsBin;
  QProcessEnvironment procEnv = Morph::sanitizedChildEnvironment();
  QString program;
  QStringList args;
  if (!pdftoppmBin.isEmpty()) {
    program = pdftoppmBin;
    args = {QStringLiteral("-png"),
            QStringLiteral("-r"),
            QString::number(clampedDpi),
            QStringLiteral("-f"),
            QStringLiteral("1"),
            QStringLiteral("-l"),
            QString::number(clampedMax),
            pdfInfo.absoluteFilePath(),
            previewDir + QStringLiteral("/page")};
  } else if (!gsBin.isEmpty()) {
    program = gsBin;
    args = {QStringLiteral("-q"),
            QStringLiteral("-dSAFER"),
            QStringLiteral("-dNOPAUSE"),
            QStringLiteral("-dBATCH"),
            QStringLiteral("-sDEVICE=png16m"),
            QStringLiteral("-r%1").arg(clampedDpi),
            QStringLiteral("-dTextAlphaBits=4"),
            QStringLiteral("-dGraphicsAlphaBits=4"),
            QStringLiteral("-dFirstPage=1"),
            QStringLiteral("-dLastPage=%1").arg(clampedMax),
            QStringLiteral("-sOutputFile=%1/page-%04d.png").arg(previewDir),
            pdfInfo.absoluteFilePath()};
  } else if (!mutoolBin.isEmpty()) {
    program = mutoolBin;
    args = {QStringLiteral("draw"),
            QStringLiteral("-q"),
            QStringLiteral("-F"),
            QStringLiteral("png"),
            QStringLiteral("-r"),
            QString::number(clampedDpi),
            QStringLiteral("-o"),
            previewDir + QStringLiteral("/page-%04d.png"),
            pdfInfo.absoluteFilePath(),
            QStringLiteral("1-%1").arg(clampedMax)};
  } else if (resolveBundledGhostscript(bundledGsBin, procEnv)) {
    program = bundledGsBin;
    args = {QStringLiteral("-q"),
            QStringLiteral("-dSAFER"),
            QStringLiteral("-dNOPAUSE"),
            QStringLiteral("-dBATCH"),
            QStringLiteral("-sDEVICE=png16m"),
            QStringLiteral("-r%1").arg(clampedDpi),
            QStringLiteral("-dTextAlphaBits=4"),
            QStringLiteral("-dGraphicsAlphaBits=4"),
            QStringLiteral("-dFirstPage=1"),
            QStringLiteral("-dLastPage=%1").arg(clampedMax),
            QStringLiteral("-sOutputFile=%1/page-%04d.png").arg(previewDir),
            pdfInfo.absoluteFilePath()};
  } else {
    const int estPages = estimatePdfPageCount(pdfInfo.absoluteFilePath());
    QDir(previewDir).removeRecursively();
    QMetaObject::invokeMethod(
        this,
        [this, reqId, estPages]() {
          emit pdfPreviewReady(
              reqId, false, QStringList(), estPages, QString(),
              QStringLiteral("Print preview requires Ghostscript (gs) or "
                             "poppler-utils (pdftoppm)."));
        },
        Qt::QueuedConnection);
    return reqId;
  }

  auto *proc = new QProcess(this);
  proc->setProcessEnvironment(procEnv);

  ActivePdfPreview state;
  state.process = proc;
  state.previewDir = previewDir;
  state.maxPages = clampedMax;
  state.parsedTotalPages = estimatePdfPageCount(pdfInfo.absoluteFilePath());
  m_activePdfPreviews.insert(reqId, state);

  connect(
      proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
      [this, reqId, proc](int exitCode, QProcess::ExitStatus status) {
        proc->deleteLater();
        if (!m_activePdfPreviews.contains(reqId)) {
          return;
        }
        const ActivePdfPreview info = m_activePdfPreviews.take(reqId);

        QDir outDir(info.previewDir);
        QStringList pngNames =
            outDir.entryList({QStringLiteral("*.png")}, QDir::Files);
        QCollator collator;
        collator.setNumericMode(true);
        std::sort(pngNames.begin(), pngNames.end(),
                  [&collator](const QString &a, const QString &b) {
                    return collator.compare(a, b) < 0;
                  });

        QStringList urls;
        urls.reserve(pngNames.size());
        for (const QString &name : pngNames) {
          urls.append(
              QUrl::fromLocalFile(outDir.absoluteFilePath(name)).toString());
        }

        if (status == QProcess::NormalExit && exitCode == 0 &&
            !urls.isEmpty()) {
          int totalPages = urls.size();
          if (urls.size() >= info.maxPages &&
              info.parsedTotalPages > totalPages) {
            totalPages = info.parsedTotalPages;
          }
          emit pdfPreviewReady(reqId, true, urls, totalPages, info.previewDir,
                               QString());
          return;
        }

        const QString errText =
            QString::fromUtf8(proc->readAllStandardError()).trimmed();
        QDir(info.previewDir).removeRecursively();
        emit pdfPreviewReady(
            reqId, false, QStringList(), info.parsedTotalPages, QString(),
            errText.isEmpty() ? QStringLiteral("Failed to render print preview")
                              : errText);
      });

  connect(proc, &QProcess::errorOccurred, this,
          [this, reqId, proc](QProcess::ProcessError err) {
            if (err != QProcess::FailedToStart) {
              return;
            }
            proc->deleteLater();
            if (!m_activePdfPreviews.contains(reqId)) {
              return;
            }
            const ActivePdfPreview info = m_activePdfPreviews.take(reqId);
            QDir(info.previewDir).removeRecursively();
            emit pdfPreviewReady(
                reqId, false, QStringList(), info.parsedTotalPages, QString(),
                QStringLiteral("Failed to start PDF preview renderer"));
          });

  proc->start(program, args);
  return reqId;
}

bool BrowserUtils::cancelPdfPreview(const QString &requestId) {
  if (requestId.isEmpty() || !m_activePdfPreviews.contains(requestId)) {
    return false;
  }
  const ActivePdfPreview info = m_activePdfPreviews.take(requestId);
  if (info.process) {
    info.process->disconnect(this);
    if (info.process->state() != QProcess::NotRunning) {
      info.process->kill();
      info.process->waitForFinished(1500);
    }
    info.process->deleteLater();
  }
  if (!info.previewDir.isEmpty()) {
    QDir(info.previewDir).removeRecursively();
  }
  return true;
}

bool BrowserUtils::removeLocalDirectory(const QString &dirPath) const {
  const QString cleanPath = QDir::cleanPath(dirPath.trimmed());
  if (cleanPath.isEmpty()) {
    return false;
  }
  const QString allowedRoot = pdfTempRootDir();
  const QString prefix = allowedRoot + QLatin1Char('/');
  if (!cleanPath.startsWith(prefix)) {
    return false;
  }
  QDir dir(cleanPath);
  if (!dir.exists()) {
    return true;
  }
  return dir.removeRecursively();
}

QVariantMap BrowserUtils::parsePageRanges(const QString &rangesText,
                                          int totalPages) const {
  QVariantMap out;
  QVariantList pages;
  const int safeTotal = qMax(0, totalPages);
  const QString trimmed = rangesText.trimmed();

  if (trimmed.isEmpty()) {
    for (int i = 1; i <= safeTotal; ++i) {
      pages.append(i);
    }
    out.insert(QStringLiteral("valid"), true);
    out.insert(QStringLiteral("pages"), pages);
    out.insert(QStringLiteral("error"), QString());
    return out;
  }

  if (safeTotal <= 0) {
    out.insert(QStringLiteral("valid"), true);
    out.insert(QStringLiteral("pages"), pages);
    out.insert(QStringLiteral("error"), QString());
    return out;
  }

  QSet<int> selected;
  const QStringList parts = trimmed.split(QLatin1Char(','), Qt::SkipEmptyParts);
  if (parts.isEmpty()) {
    out.insert(QStringLiteral("valid"), false);
    out.insert(QStringLiteral("pages"), pages);
    out.insert(QStringLiteral("error"), QStringLiteral("Invalid page range"));
    return out;
  }

  for (const QString &rawPart : parts) {
    const QString part = rawPart.trimmed();
    if (part.isEmpty()) {
      continue;
    }
    const int dashIdx = part.indexOf(QLatin1Char('-'));
    if (dashIdx < 0) {
      bool ok = false;
      const int p = part.toInt(&ok);
      if (!ok || p < 1 || p > safeTotal) {
        out.insert(QStringLiteral("valid"), false);
        out.insert(QStringLiteral("pages"), QVariantList());
        out.insert(QStringLiteral("error"),
                   QStringLiteral("Invalid page number: %1").arg(part));
        return out;
      }
      selected.insert(p);
    } else {
      if (part.indexOf(QLatin1Char('-'), dashIdx + 1) >= 0) {
        out.insert(QStringLiteral("valid"), false);
        out.insert(QStringLiteral("pages"), QVariantList());
        out.insert(QStringLiteral("error"),
                   QStringLiteral("Invalid page range: %1").arg(part));
        return out;
      }
      const QString leftStr = part.left(dashIdx).trimmed();
      const QString rightStr = part.mid(dashIdx + 1).trimmed();
      bool okL = true;
      bool okR = true;
      const int startP = leftStr.isEmpty() ? 1 : leftStr.toInt(&okL);
      const int endP = rightStr.isEmpty() ? safeTotal : rightStr.toInt(&okR);
      if ((leftStr.isEmpty() && rightStr.isEmpty()) || !okL || !okR ||
          startP < 1 || endP < startP || endP > safeTotal) {
        out.insert(QStringLiteral("valid"), false);
        out.insert(QStringLiteral("pages"), QVariantList());
        out.insert(QStringLiteral("error"),
                   QStringLiteral("Invalid page range: %1").arg(part));
        return out;
      }
      for (int p = startP; p <= endP; ++p) {
        selected.insert(p);
      }
    }
  }

  QList<int> sortedPages(selected.begin(), selected.end());
  std::sort(sortedPages.begin(), sortedPages.end());
  for (int p : sortedPages) {
    pages.append(p);
  }
  out.insert(QStringLiteral("valid"), !pages.isEmpty());
  out.insert(QStringLiteral("pages"), pages);
  out.insert(QStringLiteral("error"),
             pages.isEmpty() ? QStringLiteral("No pages selected") : QString());
  return out;
}

bool BrowserUtils::extractPdfPages(const QString &srcPdfPath,
                                   const QString &dstPdfPath,
                                   const QString &pageListSpec) const {
  const QString cleanSrc = srcPdfPath.trimmed();
  const QString cleanDst = dstPdfPath.trimmed();
  const QString cleanPages = pageListSpec.trimmed();
  if (cleanSrc.isEmpty() || cleanDst.isEmpty() || cleanPages.isEmpty()) {
    return false;
  }
  const QFileInfo srcInfo(cleanSrc);
  if (!srcInfo.exists() || !srcInfo.isFile() || srcInfo.size() <= 0) {
    return false;
  }
  // Strictly allow only digits, commas, hyphens, and spaces in pageListSpec
  static const QRegularExpression kSafePageList(
      QStringLiteral("^[0-9,\\-\\s]+$"));
  if (!kSafePageList.match(cleanPages).hasMatch()) {
    return false;
  }
  QString gsBin = QStandardPaths::findExecutable(QStringLiteral("gs"));
  QProcessEnvironment procEnv = Morph::sanitizedChildEnvironment();
  if (gsBin.isEmpty()) {
    if (!resolveBundledGhostscript(gsBin, procEnv)) {
      return false;
    }
  }

  const QFileInfo dstInfo(cleanDst);
  if (!QDir().mkpath(dstInfo.absolutePath())) {
    return false;
  }
  const QString tmpOut =
      dstInfo.absolutePath() + QStringLiteral("/.morph-extract-") +
      QUuid::createUuid().toString(QUuid::Id128) + QStringLiteral(".pdf");

  QProcess proc;
  proc.setProcessEnvironment(procEnv);
  proc.start(gsBin, {QStringLiteral("-q"), QStringLiteral("-dSAFER"),
                     QStringLiteral("-dNOPAUSE"), QStringLiteral("-dBATCH"),
                     QStringLiteral("-sDEVICE=pdfwrite"),
                     QStringLiteral("-sPageList=%1").arg(cleanPages),
                     QStringLiteral("-sOutputFile=%1").arg(tmpOut),
                     srcInfo.absoluteFilePath()});
  if (!proc.waitForFinished(15000) ||
      proc.exitStatus() != QProcess::NormalExit || proc.exitCode() != 0) {
    QFile::remove(tmpOut);
    return false;
  }
  const QFileInfo tmpInfo(tmpOut);
  if (!tmpInfo.exists() || tmpInfo.size() <= 0) {
    QFile::remove(tmpOut);
    return false;
  }
  if (QFile::exists(cleanDst)) {
    QFile::remove(cleanDst);
  }
  if (!QFile::rename(tmpOut, cleanDst)) {
    const bool copied = QFile::copy(tmpOut, cleanDst);
    QFile::remove(tmpOut);
    return copied;
  }
  return true;
}

QString BrowserUtils::localFilePathFromUrl(const QUrl &url) const {
  if (!url.isValid() || !url.isLocalFile()) {
    return QString();
  }
  return url.toLocalFile();
}

bool BrowserUtils::copyLocalFile(const QString &srcPath,
                                 const QString &dstPath) const {
  if (srcPath.isEmpty() || dstPath.isEmpty()) {
    return false;
  }
  const QFileInfo srcInfo(srcPath);
  if (!srcInfo.exists() || !srcInfo.isFile()) {
    return false;
  }
  const QFileInfo dstInfo(dstPath);
  if (srcInfo.canonicalFilePath() == dstInfo.canonicalFilePath() &&
      !srcInfo.canonicalFilePath().isEmpty()) {
    return true;
  }
  QDir().mkpath(dstInfo.absolutePath());
  QFile src(srcPath);
  if (!src.open(QIODevice::ReadOnly)) {
    return false;
  }
  QSaveFile dst(dstPath);
  if (!dst.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  constexpr qint64 kChunk = 65536;
  while (!src.atEnd()) {
    const QByteArray chunk = src.read(kChunk);
    if (chunk.isEmpty() && !src.atEnd()) {
      return false;
    }
    if (dst.write(chunk) != chunk.size()) {
      return false;
    }
  }
  return dst.commit();
}

bool BrowserUtils::writeBase64File(const QString &filePath,
                                   const QString &base64Data) const {
  if (filePath.isEmpty() || base64Data.isEmpty()) {
    return false;
  }
  const QByteArray bytes = QByteArray::fromBase64(base64Data.toLatin1());
  if (bytes.isEmpty()) {
    return false;
  }
  const QFileInfo fi(filePath);
  QDir().mkpath(fi.absolutePath());
  QSaveFile out(filePath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  if (out.write(bytes) != bytes.size()) {
    return false;
  }
  return out.commit();
}

QString BrowserUtils::choosePdfSaveFile(const QString &suggestedPath) const {
  QString initial = suggestedPath.trimmed();
  if (initial.isEmpty()) {
    initial =
        QStandardPaths::writableLocation(QStandardPaths::DownloadLocation) +
        QStringLiteral("/document.pdf");
  }
  QString chosen =
      QFileDialog::getSaveFileName(nullptr, tr("Save as PDF"), initial,
                                   tr("PDF Files (*.pdf);;All Files (*)"),
                                   nullptr, QFileDialog::DontUseNativeDialog);
  if (chosen.isEmpty()) {
    return QString();
  }
  if (!chosen.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
    chosen += QStringLiteral(".pdf");
  }
  return chosen;
}

namespace {
std::atomic<quint64> s_webFileDialogSeq{0};

QStringList extractWebFileDialogGlobs(const QStringList &acceptedMimeTypes) {
  QStringList globs;
  QSet<QString> seenGlobs;
  auto addGlob = [&globs, &seenGlobs](const QString &pattern) {
    const QString trimmed = pattern.trimmed();
    if (trimmed.isEmpty() || trimmed == QLatin1String("*") ||
        trimmed == QLatin1String("*.*")) {
      return;
    }
    const QString key = trimmed.toLower();
    if (!seenGlobs.contains(key)) {
      seenGlobs.insert(key);
      globs.append(trimmed);
    }
  };

  QMimeDatabase mimeDb;
  QList<QMimeType> allMimes;
  bool loadedAllMimes = false;

  for (const QString &rawEntry : acceptedMimeTypes) {
    const QStringList parts =
        rawEntry.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
      QString token = part.section(QLatin1Char(';'), 0, 0).trimmed();
      if (token.isEmpty() || token == QLatin1String("*/*") ||
          token == QLatin1String("*")) {
        continue;
      }
      if (token.startsWith(QLatin1Char('.'))) {
        addGlob(QLatin1Char('*') + token);
        continue;
      }
      if (token.endsWith(QStringLiteral("/*"))) {
        const QString prefix =
            token.left(token.size() - 1).toLower(); // e.g. "image/"
        if (!loadedAllMimes) {
          allMimes = mimeDb.allMimeTypes();
          loadedAllMimes = true;
        }
        for (const QMimeType &mt : std::as_const(allMimes)) {
          if (mt.name().startsWith(prefix, Qt::CaseInsensitive)) {
            for (const QString &pat : mt.globPatterns()) {
              addGlob(pat);
            }
          }
        }
        continue;
      }
      if (token.contains(QLatin1Char('/'))) {
        const QMimeType mt = mimeDb.mimeTypeForName(token);
        if (mt.isValid()) {
          for (const QString &pat : mt.globPatterns()) {
            addGlob(pat);
          }
        }
        continue;
      }
      if (!token.contains(QLatin1Char('*'))) {
        addGlob(QStringLiteral("*.") + token);
      } else {
        addGlob(token);
      }
    }
  }
  return globs;
}

QStringList
buildWebFileDialogNameFilters(const QStringList &acceptedMimeTypes) {
  const QStringList globs = extractWebFileDialogGlobs(acceptedMimeTypes);
  QStringList filters;
  if (!globs.isEmpty()) {
    filters.append(
        QCoreApplication::translate("BrowserUtils", "Supported files (%1)")
            .arg(globs.join(QLatin1Char(' '))));
  }
  filters.append(QCoreApplication::translate("BrowserUtils", "All files (*)"));
  return filters;
}

QString formatHumanFileSize(qint64 bytes) {
  if (bytes < 0) {
    return QString();
  }
  static const char *const kUnits[] = {"B", "KB", "MB", "GB", "TB"};
  double value = static_cast<double>(bytes);
  int unit = 0;
  while (value >= 1024.0 && unit < 4) {
    value /= 1024.0;
    ++unit;
  }
  if (unit == 0) {
    return QStringLiteral("%1 B").arg(bytes);
  }
  return QStringLiteral("%1 %2").arg(
      QString::number(value, 'f', value >= 100.0 ? 0 : 1),
      QLatin1String(kUnits[unit]));
}

QString iconNameForMime(const QMimeType &mime) {
  const QString name = mime.name();
  if (name == QLatin1String("application/pdf")) {
    return QStringLiteral("application-pdf");
  }
  if (name.startsWith(QLatin1String("image/"))) {
    return QStringLiteral("image-x-generic");
  }
  if (name.startsWith(QLatin1String("video/"))) {
    return QStringLiteral("video-x-generic");
  }
  if (name.startsWith(QLatin1String("audio/"))) {
    return QStringLiteral("audio-x-generic");
  }
  if (name.startsWith(QLatin1String("text/"))) {
    return QStringLiteral("text-x-generic");
  }
  if (name.contains(QLatin1String("zip")) ||
      name.contains(QLatin1String("tar")) ||
      name.contains(QLatin1String("gzip")) ||
      name.contains(QLatin1String("compressed")) ||
      name.contains(QLatin1String("archive")) ||
      name.contains(QLatin1String("debian"))) {
    return QStringLiteral("package-x-generic");
  }
  return QStringLiteral("file");
}

QStringList parseTypedFileNames(const QString &rawInput) {
  const QString trimmed = rawInput.trimmed();
  if (trimmed.isEmpty()) {
    return {};
  }
  if (!trimmed.contains(QLatin1Char('"'))) {
    return {trimmed};
  }
  QStringList tokens;
  QString current;
  bool inQuotes = false;
  for (int i = 0; i < trimmed.size(); ++i) {
    const QChar ch = trimmed.at(i);
    if (ch == QLatin1Char('"')) {
      if (inQuotes) {
        if (!current.trimmed().isEmpty()) {
          tokens.append(current.trimmed());
        }
        current.clear();
        inQuotes = false;
      } else {
        if (!current.trimmed().isEmpty()) {
          tokens.append(current.trimmed());
        }
        current.clear();
        inQuotes = true;
      }
    } else if (!inQuotes && ch.isSpace()) {
      if (!current.trimmed().isEmpty()) {
        tokens.append(current.trimmed());
      }
      current.clear();
    } else {
      current.append(ch);
    }
  }
  if (!current.trimmed().isEmpty()) {
    tokens.append(current.trimmed());
  }
  return tokens;
}

QStringList expandMultiFolderSelection(const QStringList &cleanedFiles) {
  struct FileEntry {
    QString path;
    int relDepth = 0;
  };
  QVector<FileEntry> expanded;
  QSet<QString> seen;
  for (const QString &entry : cleanedFiles) {
    const QFileInfo fi(entry);
    if (fi.isDir()) {
      const QString cleanRoot = QDir::cleanPath(fi.absoluteFilePath());
      QDirIterator it(cleanRoot, QDir::Files | QDir::NoDotAndDotDot,
                      QDirIterator::Subdirectories);
      while (it.hasNext()) {
        const QString fp = QDir::cleanPath(it.next());
        if (!seen.contains(fp)) {
          seen.insert(fp);
          const QString rel = QDir(cleanRoot).relativeFilePath(fp);
          expanded.append({fp, int(rel.count(QLatin1Char('/')))});
        }
      }
    } else if (fi.isFile()) {
      const QString fp = QDir::cleanPath(fi.absoluteFilePath());
      if (!seen.contains(fp)) {
        seen.insert(fp);
        expanded.append({fp, 0});
      }
    }
  }
  if (expanded.isEmpty()) {
    return cleanedFiles;
  }
  std::stable_sort(expanded.begin(), expanded.end(),
                   [](const FileEntry &a, const FileEntry &b) {
                     return a.relDepth < b.relDepth;
                   });
  QStringList deliverFiles;
  deliverFiles.reserve(expanded.size());
  for (const FileEntry &fe : expanded) {
    deliverFiles.append(fe.path);
  }
  return deliverFiles;
}

QWindow *resolveParentQWindow(QObject *parentWindow) {
  if (auto *win = qobject_cast<QWindow *>(parentWindow)) {
    return win;
  }
  if (auto *item = qobject_cast<QQuickItem *>(parentWindow)) {
    if (item->window()) {
      return item->window();
    }
  }
  if (QWindow *focused = QGuiApplication::focusWindow()) {
    return focused;
  }
  const QWindowList topLevels = QGuiApplication::topLevelWindows();
  for (QWindow *win : topLevels) {
    if (win && win->isVisible() && (win->type() == Qt::Window)) {
      return win;
    }
  }
  return nullptr;
}
} // namespace

class WindowsMarqueeOverlay : public QWidget {
public:
  explicit WindowsMarqueeOverlay(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setFocusPolicy(Qt::NoFocus);
    hide();
  }

protected:
  void paintEvent(QPaintEvent *) override {
    if (width() <= 0 || height() <= 0) {
      return;
    }
    QPainter p(this);
    p.fillRect(rect(), QColor(0, 120, 215, 56));
    p.setPen(QPen(QColor(0, 120, 215, 225), 1.0));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
  }
};

class AndroidCheckItemDelegate : public QStyledItemDelegate {
public:
  AndroidCheckItemDelegate(QFileDialog *dialog,
                           const std::shared_ptr<bool> &androidMode,
                           bool directoriesOnly, QObject *parent)
      : QStyledItemDelegate(parent), m_dialog(dialog),
        m_androidMode(androidMode), m_directoriesOnly(directoriesOnly) {}

  void paint(QPainter *painter, const QStyleOptionViewItem &option,
             const QModelIndex &index) const override {
    if (!m_androidMode || !(*m_androidMode) || index.column() != 0) {
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }

    // Paint full-width row/item background first (preserving Windows blue
    // hover/selection fill)
    QStyleOptionViewItem bgOpt(option);
    initStyleOption(&bgOpt, index);
    bgOpt.text.clear();
    bgOpt.icon = QIcon();
    bgOpt.features &= ~QStyleOptionViewItem::HasDecoration;
    bgOpt.features &= ~QStyleOptionViewItem::HasDisplay;
    const QWidget *widget = bgOpt.widget;
    QStyle *style = widget ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &bgOpt, painter, widget);

    // Paint icon + text cleanly shifted right to leave room for the circular
    // checkbox
    constexpr int kCheckSlotW = 24;
    QStyleOptionViewItem fgOpt(option);
    initStyleOption(&fgOpt, index);
    fgOpt.rect.adjust(kCheckSlotW, 0, 0, 0);
    fgOpt.state &= ~(QStyle::State_Selected | QStyle::State_MouseOver |
                     QStyle::State_HasFocus);
    // Keep dark legible text on light Windows/Android selection fill
    fgOpt.palette.setColor(QPalette::Text, QColor(17, 17, 17));
    fgOpt.palette.setColor(QPalette::HighlightedText, QColor(17, 17, 17));
    style->drawControl(QStyle::CE_ItemViewItem, &fgOpt, painter, widget);

    // Draw crisp Android circular checkbox for selectable targets
    // (files in ExistingFiles mode; directories in UploadFolder / Directory
    // mode)
    bool isDir = false;
    const QString fp = index.data(QFileSystemModel::FilePathRole).toString();
    if (!fp.isEmpty()) {
      isDir = QFileInfo(fp).isDir();
    } else if (m_dialog) {
      const QString nm = index.data(Qt::DisplayRole).toString();
      if (!nm.isEmpty()) {
        isDir = QFileInfo(m_dialog->directory().filePath(nm)).isDir();
      }
    }
    if (m_directoriesOnly ? !isDir : isDir) {
      return;
    }

    const bool selected = (option.state & QStyle::State_Selected);
    const qreal cx = option.rect.left() + kCheckSlotW * 0.5;
    const qreal cy = option.rect.top() + option.rect.height() * 0.5;
    const qreal r = 7.2;

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, true);
    if (selected) {
      painter->setPen(Qt::NoPen);
      painter->setBrush(QColor(0, 120, 215));
      painter->drawEllipse(QPointF(cx, cy), r, r);

      QPen checkPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
      painter->setPen(checkPen);
      painter->setBrush(Qt::NoBrush);
      QPainterPath tick;
      tick.moveTo(cx - 3.3, cy + 0.1);
      tick.lineTo(cx - 0.9, cy + 2.7);
      tick.lineTo(cx + 3.6, cy - 2.6);
      painter->drawPath(tick);
    } else {
      painter->setPen(QPen(QColor(122, 122, 122), 1.4));
      painter->setBrush(QColor(255, 255, 255, 220));
      painter->drawEllipse(QPointF(cx, cy), r - 0.4, r - 0.4);
    }
    painter->restore();
  }

  QSize sizeHint(const QStyleOptionViewItem &option,
                 const QModelIndex &index) const override {
    QSize sz = QStyledItemDelegate::sizeHint(option, index);
    if (m_androidMode && *m_androidMode && index.column() == 0) {
      sz.setWidth(sz.width() + 24);
    }
    return sz;
  }

private:
  QPointer<QFileDialog> m_dialog;
  std::shared_ptr<bool> m_androidMode;
  bool m_directoriesOnly = false;
};

class WindowsFileViewController : public QObject {
public:
  WindowsFileViewController(QFileDialog *dialog, QAbstractItemView *view,
                            bool multiSelect, bool directoriesOnly,
                            const std::shared_ptr<bool> &sharedAndroidMode)
      : QObject(view), m_dialog(dialog), m_view(view),
        m_multiSelect(multiSelect), m_directoriesOnly(directoriesOnly),
        m_androidMode(sharedAndroidMode),
        m_overlay(new WindowsMarqueeOverlay(view->viewport())) {
    view->setDragEnabled(false);
    view->setDragDropMode(QAbstractItemView::NoDragDrop);
    view->setAcceptDrops(false);
    view->setMouseTracking(true);
    view->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    view->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    view->setProperty("androidSelectMode", false);
    if (auto *lv = qobject_cast<QListView *>(view)) {
      lv->setSelectionRectVisible(false);
    }
    if (auto *tv = qobject_cast<QTreeView *>(view)) {
      tv->setAllColumnsShowFocus(true);
      tv->header()->setStretchLastSection(false);
    }

    if (m_multiSelect) {
      view->setSelectionMode(QAbstractItemView::ExtendedSelection);
      view->setItemDelegate(new AndroidCheckItemDelegate(
          dialog, m_androidMode, m_directoriesOnly, view));
      createAndroidSelectBar();
    }

    view->installEventFilter(this);
    view->viewport()->installEventFilter(this);

    m_autoScrollTimer.setInterval(20);
    connect(&m_autoScrollTimer, &QTimer::timeout, this,
            [this]() { onAutoScrollTick(); });

    m_longPressTimer.setSingleShot(true);
    m_longPressTimer.setInterval(450);
    connect(&m_longPressTimer, &QTimer::timeout, this,
            [this]() { onLongPressTriggered(); });

    connect(dialog, &QFileDialog::directoryEntered, this, [this]() {
      cancelMarquee(false);
      setAndroidSelectMode(false);
      m_anchorIndex = QPersistentModelIndex();
      if (m_multiSelect && m_view) {
        m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
      }
    });

    if (auto *sm = view->selectionModel()) {
      connect(sm, &QItemSelectionModel::selectionChanged, this,
              [this]() { onSelectionChanged(); });
    }
  }

protected:
  bool eventFilter(QObject *watched, QEvent *event) override {
    if (!m_view || !m_dialog) {
      return false;
    }

    if (watched == m_view) {
      if (event->type() == QEvent::KeyPress) {
        auto *ke = static_cast<QKeyEvent *>(event);
        if (ke->key() == Qt::Key_Escape) {
          if (m_marqueeActive) {
            cancelMarquee(true);
            return true;
          }
          if (isAndroidSelectMode()) {
            if (auto *sm = m_view->selectionModel()) {
              sm->clearSelection();
            }
            setAndroidSelectMode(false);
            return true;
          }
        }
        if (m_multiSelect && ke->matches(QKeySequence::SelectAll)) {
          selectAllFiles();
          return true;
        }
      } else if (event->type() == QEvent::Show) {
        syncAndroidUi();
      }
      return false;
    }

    if (watched != m_view->viewport()) {
      return false;
    }

    switch (event->type()) {
    case QEvent::MouseButtonDblClick: {
      m_longPressTimer.stop();
      cancelMarquee(false);
      auto *me = static_cast<QMouseEvent *>(event);
      if (me->button() != Qt::LeftButton) {
        return false;
      }
      const QPoint vpPos = me->position().toPoint();
      QModelIndex idx = m_view->indexAt(vpPos);
      if (!idx.isValid() || isEmptySpacePos(vpPos)) {
        if (m_multiSelect) {
          m_eatNextRelease = true;
          return true;
        }
        return false;
      }
      idx = idx.siblingAtColumn(0);

      if (m_multiSelect) {
        const Qt::KeyboardModifiers mods = me->modifiers();
        if (mods & Qt::ControlModifier) {
          if (isSelectableItem(idx)) {
            if (auto *sm = m_view->selectionModel()) {
              sm->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
              sm->select(idx, QItemSelectionModel::Toggle |
                                  QItemSelectionModel::Rows);
              m_anchorIndex = idx;
              if (isAndroidSelectMode() && selectedItemCount() == 0) {
                setAndroidSelectMode(false);
              }
            }
          }
          m_eatNextRelease = true;
          return true;
        }
        if (mods & Qt::ShiftModifier) {
          const QModelIndex root = m_view->rootIndex();
          const int anchorRow =
              (m_anchorIndex.isValid() && m_anchorIndex.parent() == root)
                  ? m_anchorIndex.row()
                  : idx.row();
          selectRowRange(anchorRow, idx.row(), false);
          m_eatNextRelease = true;
          return true;
        }
        if (isAndroidSelectMode()) {
          if (!isSelectableItem(idx) && isDirectoryIndex(idx)) {
            // In file-upload mode, double-clicking a folder exits Android
            // select mode and enters it
            setAndroidSelectMode(false);
          } else if (isSelectableItem(idx)) {
            // Rapid double-tap on a selectable item in Android select mode
            // toggles instead of opening/entering
            if (auto *sm = m_view->selectionModel()) {
              sm->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
              sm->select(idx, QItemSelectionModel::Toggle |
                                  QItemSelectionModel::Rows);
              m_anchorIndex = idx;
              if (selectedItemCount() == 0) {
                setAndroidSelectMode(false);
              }
            }
            m_eatNextRelease = true;
            return true;
          }
        }
      }

      // Activate directly on the first double-click: because MouseButtonPress
      // is handled by WindowsFileViewController for Windows marquee / Android
      // long-press selection, QAbstractItemViewPrivate::pressedIndex is not
      // populated; forwarding MouseButtonDblClick to QAbstractItemView would
      // make Qt downgrade the first double-click into a plain mousePressEvent,
      // forcing two double-clicks to enter a folder or open a file.
      if (auto *sm = m_view->selectionModel()) {
        sm->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
        sm->select(idx, QItemSelectionModel::ClearAndSelect |
                            QItemSelectionModel::Rows);
      }
      m_anchorIndex = idx;
      m_eatNextRelease = true;

      const QPersistentModelIndex persistentIdx(idx);
      QPointer<QAbstractItemView> viewGuard(m_view);
      QPointer<QFileDialog> dlgGuard(m_dialog);
      if (viewGuard && dlgGuard && persistentIdx.isValid()) {
        Q_EMIT viewGuard->doubleClicked(persistentIdx);
      }
      if (viewGuard && dlgGuard && dlgGuard->isVisible() &&
          persistentIdx.isValid()) {
        Q_EMIT viewGuard->activated(persistentIdx);
      }
      return true;
    }
    case QEvent::MouseButtonPress: {
      auto *me = static_cast<QMouseEvent *>(event);
      if (me->button() != Qt::LeftButton) {
        return false;
      }
      m_eatNextRelease = false;
      const QPoint vpPos = me->position().toPoint();
      const bool emptySpace = isEmptySpacePos(vpPos);

      if (!m_multiSelect) {
        if (emptySpace) {
          if (auto *sm = m_view->selectionModel()) {
            sm->clearSelection();
          }
          m_view->setFocus(Qt::MouseFocusReason);
          return true;
        }
        return false;
      }

      auto *sm = m_view->selectionModel();
      if (!sm) {
        return false;
      }

      const bool isTouch =
          (me->source() != Qt::MouseEventNotSynthesized) ||
          (me->deviceType() == QInputDevice::DeviceType::TouchScreen);
      m_pressActive = true;
      m_marqueeActive = false;
      m_longPressTriggered = false;
      m_longPressDragActive = false;
      m_dragThreshold = isTouch ? 12 : 4;
      m_pressPos = vpPos;
      m_lastVpPos = vpPos;
      m_originContent = vpPos + scrollOffset();
      m_pressModifiers = me->modifiers();
      m_preDragSelection = sm->selection();
      m_pressedIndex = QPersistentModelIndex();
      m_longPressTimer.stop();
      m_view->setFocus(Qt::MouseFocusReason);

      if (emptySpace) {
        if (!(m_pressModifiers & (Qt::ControlModifier | Qt::ShiftModifier))) {
          sm->clearSelection();
          m_anchorIndex = QPersistentModelIndex();
          if (isAndroidSelectMode()) {
            setAndroidSelectMode(false);
          }
        }
        return true;
      }

      QModelIndex idx = m_view->indexAt(vpPos);
      if (idx.isValid()) {
        idx = idx.siblingAtColumn(0);
        m_pressedIndex = idx;
        sm->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);

        if (m_pressModifiers & Qt::ShiftModifier) {
          const QModelIndex root = m_view->rootIndex();
          const int anchorRow =
              (m_anchorIndex.isValid() && m_anchorIndex.parent() == root)
                  ? m_anchorIndex.row()
                  : idx.row();
          selectRowRange(anchorRow, idx.row(),
                         bool(m_pressModifiers & Qt::ControlModifier));
        } else if (m_pressModifiers & Qt::ControlModifier) {
          sm->select(idx,
                     QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
          m_anchorIndex = idx;
          if (isAndroidSelectMode() && selectedItemCount() == 0) {
            setAndroidSelectMode(false);
          }
        } else if (isAndroidSelectMode()) {
          // Android multi-select mode: every single tap toggles a selectable
          // item cleanly
          if (isSelectableItem(idx)) {
            sm->select(idx,
                       QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
            m_anchorIndex = idx;
            if (selectedItemCount() == 0) {
              setAndroidSelectMode(false);
            }
          }
        } else {
          // Normal Windows click: select immediately AND arm Android long-press
          // timer
          sm->select(idx, QItemSelectionModel::ClearAndSelect |
                              QItemSelectionModel::Rows);
          m_anchorIndex = idx;
          if (isSelectableItem(idx)) {
            m_longPressTimer.start();
          }
        }
        return true;
      }
      return false;
    }
    case QEvent::MouseMove: {
      if (!m_pressActive) {
        return false;
      }
      auto *me = static_cast<QMouseEvent *>(event);
      if (!(me->buttons() & Qt::LeftButton)) {
        cancelMarquee(false);
        return false;
      }
      const QPoint vpPos = me->position().toPoint();
      m_lastVpPos = vpPos;
      const int dist = (vpPos - m_pressPos).manhattanLength();

      if (m_longPressTriggered) {
        // Android long-press + swipe across files: continuously extend
        // selection
        if (!m_longPressDragActive && dist >= 6) {
          m_longPressDragActive = true;
          m_autoScrollTimer.start();
        }
        if (m_longPressDragActive) {
          updateLongPressSwipeSelection(vpPos);
        }
        return true;
      }

      if (!m_marqueeActive && dist >= m_dragThreshold) {
        m_longPressTimer.stop();
        m_marqueeActive = true;
        m_autoScrollTimer.start();
      }
      if (m_marqueeActive) {
        updateMarqueeSelection(vpPos);
      }
      return true;
    }
    case QEvent::MouseButtonRelease: {
      auto *me = static_cast<QMouseEvent *>(event);
      if (me->button() != Qt::LeftButton) {
        return false;
      }
      if (m_eatNextRelease) {
        m_eatNextRelease = false;
        return true;
      }
      if (!m_pressActive) {
        return false;
      }
      m_longPressTimer.stop();
      cancelMarquee(false);
      return true;
    }
    case QEvent::Hide: {
      m_longPressTimer.stop();
      m_eatNextRelease = false;
      if (m_marqueeActive || m_longPressDragActive) {
        cancelMarquee(false);
      }
      break;
    }
    case QEvent::Resize: {
      if (m_marqueeActive || m_longPressDragActive) {
        cancelMarquee(false);
      }
      positionAndroidSelectBar();
      break;
    }
    default:
      break;
    }
    return false;
  }

private:
  bool isAndroidSelectMode() const { return m_androidMode && *m_androidMode; }

  bool isSelectableItem(const QModelIndex &idx) const {
    if (!idx.isValid()) {
      return false;
    }
    const bool isDir = isDirectoryIndex(idx);
    return m_directoriesOnly ? isDir : !isDir;
  }

  int selectedItemCount() const {
    if (!m_view || !m_view->selectionModel()) {
      return 0;
    }
    const QModelIndex root = m_view->rootIndex();
    int count = 0;
    for (const QModelIndex &idx : m_view->selectionModel()->selectedRows(0)) {
      if (idx.parent() == root && isSelectableItem(idx)) {
        ++count;
      }
    }
    return count;
  }

  void setAndroidSelectMode(bool enabled) {
    if (!m_androidMode) {
      return;
    }
    const bool changed = (*m_androidMode != enabled);
    *m_androidMode = enabled;
    if (m_dialog) {
      for (QAbstractItemView *v :
           m_dialog->findChildren<QAbstractItemView *>()) {
        if (v->objectName() == QLatin1String("treeView") ||
            v->objectName() == QLatin1String("listView")) {
          v->setProperty("androidSelectMode", enabled);
          if (v->viewport()) {
            v->viewport()->update();
          }
        }
      }
    }
    syncAndroidUi();
    if (changed && m_view && m_view->viewport()) {
      m_view->viewport()->update();
    }
  }

  void createAndroidSelectBar() {
    if (!m_view || !m_view->viewport()) {
      return;
    }
    m_androidBar = new QFrame(m_view->viewport());
    m_androidBar->setObjectName(QStringLiteral("androidSelectBar"));
    m_androidBar->setStyleSheet(
        QStringLiteral("QFrame#androidSelectBar {"
                       "  background-color: rgba(32, 33, 36, 236);"
                       "  border: 1px solid rgba(255, 255, 255, 40);"
                       "  border-radius: 17px;"
                       "}"
                       "QFrame#androidSelectBar QLabel {"
                       "  color: #ffffff;"
                       "  font-weight: 600;"
                       "  font-size: 12px;"
                       "  padding: 0 6px;"
                       "  background: transparent;"
                       "}"
                       "QFrame#androidSelectBar QPushButton {"
                       "  color: #ffffff;"
                       "  background-color: rgba(255, 255, 255, 28);"
                       "  border: none;"
                       "  border-radius: 11px;"
                       "  padding: 4px 10px;"
                       "  font-size: 12px;"
                       "}"
                       "QFrame#androidSelectBar QPushButton:hover {"
                       "  background-color: rgba(0, 120, 215, 220);"
                       "}"));
    auto *lay = new QHBoxLayout(m_androidBar);
    lay->setContentsMargins(10, 4, 8, 4);
    lay->setSpacing(6);

    m_androidCountLabel = new QLabel(m_androidBar);
    m_androidCountLabel->setObjectName(
        QStringLiteral("androidSelectCountLabel"));
    lay->addWidget(m_androidCountLabel);

    auto *selectAllBtn =
        new QPushButton(QFileDialog::tr("Select all"), m_androidBar);
    selectAllBtn->setObjectName(QStringLiteral("androidSelectAllButton"));
    selectAllBtn->setCursor(Qt::PointingHandCursor);
    selectAllBtn->setFocusPolicy(Qt::NoFocus);
    connect(selectAllBtn, &QPushButton::clicked, this,
            [this]() { selectAllFiles(); });
    lay->addWidget(selectAllBtn);

    auto *clearBtn = new QPushButton(QStringLiteral("✕"), m_androidBar);
    clearBtn->setObjectName(QStringLiteral("androidSelectClearButton"));
    clearBtn->setToolTip(QFileDialog::tr("Clear selection"));
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->setFocusPolicy(Qt::NoFocus);
    connect(clearBtn, &QPushButton::clicked, this, [this]() {
      if (m_view && m_view->selectionModel()) {
        m_view->selectionModel()->clearSelection();
      }
      setAndroidSelectMode(false);
    });
    lay->addWidget(clearBtn);

    m_androidBar->hide();
  }

  void positionAndroidSelectBar() {
    if (!m_androidBar || !m_view || !m_view->viewport()) {
      return;
    }
    m_androidBar->adjustSize();
    const QSize sz = m_androidBar->sizeHint();
    const int vpW = m_view->viewport()->width();
    const int vpH = m_view->viewport()->height();
    const int barW = qMin(sz.width(), qMax(160, vpW - 16));
    const int barH = qMax(34, sz.height());
    const int x = qMax(8, (vpW - barW) / 2);
    const int y = qMax(8, vpH - barH - 12);
    m_androidBar->setGeometry(x, y, barW, barH);
  }

  void syncAndroidUi() {
    if (!m_androidBar || !m_androidCountLabel) {
      return;
    }
    if (m_view) {
      m_view->setProperty("androidSelectMode", isAndroidSelectMode());
    }
    if (isAndroidSelectMode() && m_view && m_view->isVisible()) {
      const int cnt = selectedItemCount();
      m_androidCountLabel->setText(QStringLiteral("✓ %1").arg(cnt));
      positionAndroidSelectBar();
      m_androidBar->raise();
      m_androidBar->show();
    } else {
      m_androidBar->hide();
    }
  }

  void syncDirectoryFileNameEdit() {
    if (!m_directoriesOnly || !m_dialog || !m_view ||
        !m_view->selectionModel()) {
      return;
    }
    const QModelIndex root = m_view->rootIndex();
    if (root.isValid() && m_view->selectionModel()->isSelected(root) &&
        !m_deselectingRoot) {
      m_deselectingRoot = true;
      m_view->selectionModel()->select(root, QItemSelectionModel::Deselect |
                                                 QItemSelectionModel::Rows);
      m_deselectingRoot = false;
    }
    auto *le = m_dialog->findChild<QLineEdit *>(QStringLiteral("fileNameEdit"));
    if (!le) {
      return;
    }
    const int childCount = selectedItemCount();
    if (childCount != 1) {
      // In QFileDialog::Directory mode, keeping a stale single folder name in
      // fileNameEdit when 0 or 2+ folders are selected can override
      // multi-folder or current-dir acceptance. Block signals so
      // QFileDialogPrivate::_q_autoCompleteFileName("") does not re-select
      // rootIndex().
      if (!le->text().isEmpty()) {
        const QSignalBlocker blocker(le);
        le->clear();
      }
    }
  }

  void onSelectionChanged() {
    syncDirectoryFileNameEdit();
    if (!isAndroidSelectMode()) {
      return;
    }
    // Wait until an active press/swipe finishes before auto-exiting on 0
    if (!m_pressActive && selectedItemCount() == 0) {
      setAndroidSelectMode(false);
      return;
    }
    syncAndroidUi();
  }

  void onLongPressTriggered() {
    if (!m_pressActive || m_marqueeActive || !m_multiSelect || !m_view) {
      return;
    }
    if (!m_pressedIndex.isValid() || !isSelectableItem(m_pressedIndex)) {
      return;
    }
    auto *sm = m_view->selectionModel();
    if (!sm) {
      return;
    }
    m_longPressTriggered = true;
    // Preserve any previously selected items and ensure the long-pressed item
    // is selected
    QItemSelection nextSel = m_preDragSelection;
    const int lastCol =
        qMax(0, m_view->model()->columnCount(m_view->rootIndex()) - 1);
    const QModelIndex pressedIdx = m_pressedIndex;
    nextSel.select(pressedIdx, pressedIdx.siblingAtColumn(lastCol));
    sm->select(nextSel,
               QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_preDragSelection = sm->selection();
    m_anchorIndex = m_pressedIndex;
    setAndroidSelectMode(true);
  }

  void updateLongPressSwipeSelection(const QPoint &vpPos) {
    if (!m_view || !m_view->model() || !m_view->selectionModel() ||
        !m_pressedIndex.isValid()) {
      return;
    }
    const QModelIndex root = m_view->rootIndex();
    QModelIndex curIdx = m_view->indexAt(QPoint(
        qBound(4, vpPos.x(), qMax(4, m_view->viewport()->width() - 4)),
        qBound(4, vpPos.y(), qMax(4, m_view->viewport()->height() - 4))));
    if (!curIdx.isValid() || curIdx.parent() != root) {
      return;
    }
    curIdx = curIdx.siblingAtColumn(0);
    const int lo = qMin(m_pressedIndex.row(), curIdx.row());
    const int hi = qMax(m_pressedIndex.row(), curIdx.row());
    const int lastCol = qMax(0, m_view->model()->columnCount(root) - 1);

    QItemSelection swipeSel = m_preDragSelection;
    for (int r = lo; r <= hi; ++r) {
      const QModelIndex idx0 = m_view->model()->index(r, 0, root);
      if (!idx0.isValid() || !isSelectableItem(idx0)) {
        continue;
      }
      swipeSel.select(idx0, m_view->model()->index(r, lastCol, root));
    }
    m_view->selectionModel()->select(swipeSel,
                                     QItemSelectionModel::ClearAndSelect |
                                         QItemSelectionModel::Rows);
    syncAndroidUi();
  }

  QPoint scrollOffset() const {
    const int sx = m_view->horizontalScrollBar()
                       ? m_view->horizontalScrollBar()->value()
                       : 0;
    const int sy =
        m_view->verticalScrollBar() ? m_view->verticalScrollBar()->value() : 0;
    return QPoint(sx, sy);
  }

  int lastVisibleColumnRight() const {
    auto *tv = qobject_cast<QTreeView *>(m_view);
    if (!tv || !tv->header()) {
      return m_view->viewport()->width();
    }
    const QHeaderView *hdr = tv->header();
    int maxRight = 0;
    for (int c = 0; c < hdr->count(); ++c) {
      if (!hdr->isSectionHidden(c)) {
        maxRight = qMax(maxRight,
                        hdr->sectionViewportPosition(c) + hdr->sectionSize(c));
      }
    }
    return maxRight > 0 ? maxRight : m_view->viewport()->width();
  }

  bool isEmptySpacePos(const QPoint &vpPos) const {
    const QModelIndex idx = m_view->indexAt(vpPos);
    if (!idx.isValid()) {
      return true;
    }
    if (qobject_cast<QTreeView *>(m_view)) {
      if (vpPos.x() > lastVisibleColumnRight()) {
        return true;
      }
    }
    return false;
  }

  bool isDirectoryIndex(const QModelIndex &idx) const {
    if (!idx.isValid()) {
      return false;
    }
    const QString filePath =
        idx.data(QFileSystemModel::FilePathRole).toString();
    if (!filePath.isEmpty()) {
      return QFileInfo(filePath).isDir();
    }
    const QString name = idx.data(Qt::DisplayRole).toString();
    if (!name.isEmpty() && m_dialog) {
      return QFileInfo(m_dialog->directory().filePath(name)).isDir();
    }
    return false;
  }

  void selectRowRange(int r1, int r2, bool keepExisting) {
    auto *model = m_view->model();
    auto *sm = m_view->selectionModel();
    if (!model || !sm) {
      return;
    }
    const QModelIndex root = m_view->rootIndex();
    const int colCount = qMax(1, model->columnCount(root));
    const int lastCol = colCount - 1;
    const int lo = qMax(0, qMin(r1, r2));
    const int hi = qMin(model->rowCount(root) - 1, qMax(r1, r2));

    QItemSelection sel;
    for (int r = lo; r <= hi; ++r) {
      const QModelIndex idx0 = model->index(r, 0, root);
      if (!idx0.isValid()) {
        continue;
      }
      if (m_multiSelect && !isSelectableItem(idx0)) {
        continue;
      }
      sel.select(idx0, model->index(r, lastCol, root));
    }
    const auto flags = (keepExisting ? QItemSelectionModel::Select
                                     : QItemSelectionModel::ClearAndSelect) |
                       QItemSelectionModel::Rows;
    sm->select(sel, flags);
  }

  void selectAllFiles() {
    auto *model = m_view->model();
    auto *sm = m_view->selectionModel();
    if (!model || !sm) {
      return;
    }
    const QModelIndex root = m_view->rootIndex();
    const int rows = model->rowCount(root);
    const int lastCol = qMax(0, model->columnCount(root) - 1);
    QItemSelection sel;
    for (int r = 0; r < rows; ++r) {
      const QModelIndex idx0 = model->index(r, 0, root);
      if (!idx0.isValid() || !isSelectableItem(idx0)) {
        continue;
      }
      sel.select(idx0, model->index(r, lastCol, root));
    }
    sm->select(sel,
               QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  }

  void updateMarqueeSelection(const QPoint &vpPos) {
    auto *model = m_view->model();
    auto *sm = m_view->selectionModel();
    if (!model || !sm) {
      return;
    }

    const QPoint originVp = m_originContent - scrollOffset();
    const QRect fullMarquee = QRect(originVp, vpPos).normalized();
    const QRect drawRect = fullMarquee.intersected(m_view->viewport()->rect());
    if (drawRect.isValid() && drawRect.width() > 0 && drawRect.height() > 0) {
      m_overlay->setGeometry(drawRect);
      m_overlay->raise();
      m_overlay->show();
      m_overlay->update();
    } else {
      m_overlay->hide();
    }

    const QModelIndex root = m_view->rootIndex();
    const int rows = model->rowCount(root);
    const int lastCol = qMax(0, model->columnCount(root) - 1);
    const bool isTree = (qobject_cast<QTreeView *>(m_view) != nullptr);
    const int treeRowRight = isTree ? lastVisibleColumnRight() : 0;

    QItemSelection hitSel;
    for (int r = 0; r < rows; ++r) {
      const QModelIndex idx0 = model->index(r, 0, root);
      if (!idx0.isValid() || !isSelectableItem(idx0)) {
        continue;
      }
      QRect itemRect = m_view->visualRect(idx0);
      if (!itemRect.isValid()) {
        continue;
      }
      if (isTree) {
        itemRect.setLeft(0);
        itemRect.setRight(qMax(itemRect.right(), treeRowRight));
      }
      if (fullMarquee.intersects(itemRect)) {
        hitSel.select(idx0, model->index(r, lastCol, root));
      }
    }

    QItemSelection finalSel;
    if (m_pressModifiers & Qt::ControlModifier) {
      // Windows Ctrl + marquee drag toggles hit items relative to pre-drag
      // selection.
      finalSel = m_preDragSelection;
      finalSel.merge(hitSel, QItemSelectionModel::Toggle);
    } else if ((m_pressModifiers & Qt::ShiftModifier) ||
               isAndroidSelectMode()) {
      // Shift + marquee (or marquee while in Android multi-select mode) adds
      // hit items.
      finalSel = m_preDragSelection;
      finalSel.merge(hitSel, QItemSelectionModel::Select);
    } else {
      finalSel = hitSel;
    }

    sm->select(finalSel,
               QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
  }

  void onAutoScrollTick() {
    if ((!m_marqueeActive && !m_longPressDragActive) || !m_view) {
      m_autoScrollTimer.stop();
      return;
    }
    const QRect vpRect = m_view->viewport()->rect();
    bool scrolled = false;
    if (QScrollBar *vb = m_view->verticalScrollBar()) {
      int dy = 0;
      if (m_lastVpPos.y() < 0) {
        dy = qBound(-24, m_lastVpPos.y() / 2 - 4, -4);
      } else if (m_lastVpPos.y() > vpRect.height()) {
        dy = qBound(4, (m_lastVpPos.y() - vpRect.height()) / 2 + 4, 24);
      }
      if (dy != 0) {
        const int before = vb->value();
        vb->setValue(before + dy);
        scrolled = scrolled || (vb->value() != before);
      }
    }
    if (QScrollBar *hb = m_view->horizontalScrollBar()) {
      int dx = 0;
      if (m_lastVpPos.x() < 0) {
        dx = qBound(-24, m_lastVpPos.x() / 2 - 4, -4);
      } else if (m_lastVpPos.x() > vpRect.width()) {
        dx = qBound(4, (m_lastVpPos.x() - vpRect.width()) / 2 + 4, 24);
      }
      if (dx != 0) {
        const int before = hb->value();
        hb->setValue(before + dx);
        scrolled = scrolled || (hb->value() != before);
      }
    }
    if (scrolled) {
      if (m_longPressDragActive) {
        updateLongPressSwipeSelection(m_lastVpPos);
      } else {
        updateMarqueeSelection(m_lastVpPos);
      }
    }
  }

  void cancelMarquee(bool restorePrevious) {
    m_autoScrollTimer.stop();
    m_longPressTimer.stop();
    if (restorePrevious && m_marqueeActive && m_view &&
        m_view->selectionModel()) {
      m_view->selectionModel()->select(m_preDragSelection,
                                       QItemSelectionModel::ClearAndSelect |
                                           QItemSelectionModel::Rows);
    }
    m_pressActive = false;
    m_marqueeActive = false;
    m_longPressTriggered = false;
    m_longPressDragActive = false;
    if (m_overlay) {
      m_overlay->hide();
    }
    if (isAndroidSelectMode() && selectedItemCount() == 0) {
      setAndroidSelectMode(false);
    }
  }

  QPointer<QFileDialog> m_dialog;
  QPointer<QAbstractItemView> m_view;
  bool m_multiSelect = false;
  bool m_directoriesOnly = false;
  std::shared_ptr<bool> m_androidMode;
  QPointer<WindowsMarqueeOverlay> m_overlay;
  QPointer<QFrame> m_androidBar;
  QPointer<QLabel> m_androidCountLabel;
  QTimer m_autoScrollTimer;
  QTimer m_longPressTimer;

  bool m_pressActive = false;
  bool m_eatNextRelease = false;
  bool m_deselectingRoot = false;
  bool m_marqueeActive = false;
  bool m_longPressTriggered = false;
  bool m_longPressDragActive = false;
  int m_dragThreshold = 4;
  QPoint m_pressPos;
  QPoint m_lastVpPos;
  QPoint m_originContent;
  Qt::KeyboardModifiers m_pressModifiers = Qt::NoModifier;
  QItemSelection m_preDragSelection;
  QPersistentModelIndex m_anchorIndex;
  QPersistentModelIndex m_pressedIndex;
};

void applyWindowsFileDialogSelection(QFileDialog *dialog, bool multiSelect,
                                     bool directoriesOnly) {
  if (!dialog) {
    return;
  }
  dialog->setStyleSheet(
      QStringLiteral("QFileDialog QTreeView, QFileDialog QListView {"
                     "  background-color: #ffffff;"
                     "  alternate-background-color: #ffffff;"
                     "  color: #111111;"
                     "  outline: 0;"
                     "  selection-background-color: #cce8ff;"
                     "  selection-color: #111111;"
                     "}"
                     "QFileDialog QTreeView::item {"
                     "  padding: 2px 4px;"
                     "  border-top: 1px solid transparent;"
                     "  border-bottom: 1px solid transparent;"
                     "  border-left: none;"
                     "  border-right: none;"
                     "}"
                     "QFileDialog QTreeView::item:hover {"
                     "  background-color: #e5f3ff;"
                     "  border-top: 1px solid #cce8ff;"
                     "  border-bottom: 1px solid #cce8ff;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QTreeView::item:selected {"
                     "  background-color: #cce8ff;"
                     "  border-top: 1px solid #99d1ff;"
                     "  border-bottom: 1px solid #99d1ff;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QTreeView::item:selected:hover {"
                     "  background-color: #bde0ff;"
                     "  border-top: 1px solid #7fc2ff;"
                     "  border-bottom: 1px solid #7fc2ff;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QTreeView::item:selected:!active {"
                     "  background-color: #e6e6e6;"
                     "  border-top: 1px solid #d0d0d0;"
                     "  border-bottom: 1px solid #d0d0d0;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QListView::item {"
                     "  padding: 2px 6px;"
                     "  border: 1px solid transparent;"
                     "}"
                     "QFileDialog QListView::item:hover {"
                     "  background-color: #e5f3ff;"
                     "  border: 1px solid #cce8ff;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QListView::item:selected {"
                     "  background-color: #cce8ff;"
                     "  border: 1px solid #99d1ff;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QListView::item:selected:hover {"
                     "  background-color: #bde0ff;"
                     "  border: 1px solid #7fc2ff;"
                     "  color: #111111;"
                     "}"
                     "QFileDialog QListView::item:selected:!active {"
                     "  background-color: #e6e6e6;"
                     "  border: 1px solid #d0d0d0;"
                     "  color: #111111;"
                     "}"));

  auto sharedAndroidMode = std::make_shared<bool>(false);
  if (auto *tv = dialog->findChild<QTreeView *>(QStringLiteral("treeView"))) {
    new WindowsFileViewController(dialog, tv, multiSelect, directoriesOnly,
                                  sharedAndroidMode);
  }
  if (auto *lv = dialog->findChild<QListView *>(QStringLiteral("listView"))) {
    new WindowsFileViewController(dialog, lv, multiSelect, directoriesOnly,
                                  sharedAndroidMode);
  }

  QPointer<QFileDialog> dlgPtr(dialog);
  QTimer::singleShot(0, dialog, [dlgPtr]() {
    if (!dlgPtr) {
      return;
    }
    auto *tv = dlgPtr->findChild<QTreeView *>(QStringLiteral("treeView"));
    if (!tv || !tv->header()) {
      return;
    }
    const int avail = qMax(360, tv->viewport()->width());
    const int sizeW = 90;
    const int typeW = 112;
    const int dateW = 142;
    const int rightGutter = 36;
    const int nameW = qMax(180, avail - sizeW - typeW - dateW - rightGutter);
    if (tv->header()->count() >= 4) {
      tv->setColumnWidth(0, nameW);
      tv->setColumnWidth(1, sizeW);
      tv->setColumnWidth(2, typeW);
      tv->setColumnWidth(3, dateW);
    }
  });
}

QVariantMap
BrowserUtils::prepareWebFileDialog(int mode, const QString &defaultFileName,
                                   const QStringList &acceptedMimeTypes) const {
  const int safeMode = (mode >= 0 && mode <= 3) ? mode : 0;
  const bool isMulti = (safeMode == 1);
  const bool isUploadFolder = (safeMode == 2);
  const bool isSave = (safeMode == 3);

  QString title;
  QString acceptLabel;
  switch (safeMode) {
  case 1:
    title = tr("Open Files");
    acceptLabel = tr("Open");
    break;
  case 2:
    title = tr("Upload Folder");
    acceptLabel = tr("Upload");
    break;
  case 3:
    title = tr("Save File");
    acceptLabel = tr("Save");
    break;
  case 0:
  default:
    title = tr("Open File");
    acceptLabel = tr("Open");
    break;
  }

  QVariantList sidebar;
  QSet<QString> seenSidebar;
  auto addSidebar = [&sidebar, &seenSidebar](const QString &label,
                                             const QString &rawPath,
                                             const QString &icon) {
    if (rawPath.isEmpty()) {
      return;
    }
    const QString clean = QDir::cleanPath(rawPath);
    if (!QDir(clean).exists() || seenSidebar.contains(clean)) {
      return;
    }
    seenSidebar.insert(clean);
    sidebar.append(QVariantMap{
        {QStringLiteral("label"), label},
        {QStringLiteral("path"), clean},
        {QStringLiteral("icon"), icon},
    });
  };
  addSidebar(tr("Computer"), QStringLiteral("/"), QStringLiteral("computer"));
  addSidebar(tr("Home"),
             QStandardPaths::writableLocation(QStandardPaths::HomeLocation),
             QStringLiteral("folder"));
  addSidebar(tr("Desktop"),
             QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
             QStringLiteral("computer"));
  addSidebar(
      tr("Documents"),
      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
      QStringLiteral("text-x-generic"));
  addSidebar(tr("Downloads"),
             QStandardPaths::writableLocation(QStandardPaths::DownloadLocation),
             QStringLiteral("download"));
  addSidebar(tr("Pictures"),
             QStandardPaths::writableLocation(QStandardPaths::PicturesLocation),
             QStringLiteral("image-x-generic"));

  QVariantList filters;
  if (!isUploadFolder) {
    const QStringList globs = extractWebFileDialogGlobs(acceptedMimeTypes);
    if (!globs.isEmpty()) {
      filters.append(QVariantMap{
          {QStringLiteral("label"),
           tr("Supported files (%1)").arg(globs.join(QLatin1Char(' ')))},
          {QStringLiteral("globs"), globs},
      });
    }
    filters.append(QVariantMap{
        {QStringLiteral("label"), tr("All files (*)")},
        {QStringLiteral("globs"), QStringList()},
    });
  } else {
    filters.append(QVariantMap{
        {QStringLiteral("label"), tr("Folders")},
        {QStringLiteral("globs"), QStringList()},
    });
  }

  QString startDir = m_lastWebFileDialogDir;
  if (startDir.isEmpty() || !QDir(startDir).exists()) {
    startDir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  }
  if (startDir.isEmpty() || !QDir(startDir).exists()) {
    startDir = QDir::homePath();
  }

  const QString trimmedDefault = defaultFileName.trimmed();
  QString preselectedName;
  if (!trimmedDefault.isEmpty()) {
    const QFileInfo defInfo(trimmedDefault);
    if (defInfo.isAbsolute()) {
      if (defInfo.isDir() && defInfo.exists()) {
        startDir = defInfo.absoluteFilePath();
      } else if (defInfo.dir().exists()) {
        startDir = defInfo.absolutePath();
        preselectedName = defInfo.fileName();
      }
    } else if (isSave) {
      preselectedName = defInfo.fileName();
    }
  }

  return QVariantMap{
      {QStringLiteral("mode"), safeMode},
      {QStringLiteral("title"), title},
      {QStringLiteral("acceptLabel"), acceptLabel},
      {QStringLiteral("multiSelect"), isMulti || isUploadFolder},
      {QStringLiteral("directoriesOnly"), isUploadFolder},
      {QStringLiteral("isSave"), isSave},
      {QStringLiteral("startDir"), QDir::cleanPath(startDir)},
      {QStringLiteral("preselectedName"),
       isUploadFolder ? QString() : preselectedName},
      {QStringLiteral("sidebar"), sidebar},
      {QStringLiteral("filters"), filters},
  };
}

QVariantMap BrowserUtils::listDirectoryEntries(const QString &dirPath,
                                               const QStringList &globFilters,
                                               bool directoriesOnly,
                                               bool showHidden,
                                               const QString &sortBy,
                                               bool sortDescending) const {
  QString cleanPath = dirPath.trimmed();
  if (cleanPath.isEmpty() || !QDir(cleanPath).exists()) {
    cleanPath = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  }
  if (cleanPath.isEmpty() || !QDir(cleanPath).exists()) {
    cleanPath = QDir::homePath();
  }
  if (cleanPath.isEmpty() || !QDir(cleanPath).exists()) {
    cleanPath = QStringLiteral("/");
  }
  cleanPath = QDir::cleanPath(QFileInfo(cleanPath).absoluteFilePath());

  QDir dir(cleanPath);
  const bool exists = dir.exists();
  QString parentPath;
  if (cleanPath != QLatin1String("/")) {
    QDir up(cleanPath);
    if (up.cdUp()) {
      parentPath = QDir::cleanPath(up.absolutePath());
    }
  }

  QVariantList breadcrumbs;
  breadcrumbs.append(QVariantMap{
      {QStringLiteral("label"), QStringLiteral("/")},
      {QStringLiteral("path"), QStringLiteral("/")},
  });
  if (cleanPath != QLatin1String("/")) {
    const QStringList segs =
        cleanPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    QString accum;
    for (const QString &seg : segs) {
      accum += QLatin1Char('/') + seg;
      breadcrumbs.append(QVariantMap{
          {QStringLiteral("label"), seg},
          {QStringLiteral("path"), accum},
      });
    }
  }

  QVector<QRegularExpression> globRegexes;
  if (!directoriesOnly && !globFilters.isEmpty()) {
    for (const QString &rawGlob : globFilters) {
      const QString g = rawGlob.trimmed();
      if (g.isEmpty() || g == QLatin1String("*") || g == QLatin1String("*.*")) {
        globRegexes.clear();
        break;
      }
      globRegexes.append(
          QRegularExpression(QRegularExpression::wildcardToRegularExpression(g),
                             QRegularExpression::CaseInsensitiveOption));
    }
  }

  QDir::Filters dirFilters = QDir::NoDotAndDotDot | QDir::AllDirs |
                             (directoriesOnly ? QDir::Dirs : QDir::Files);
  if (showHidden) {
    dirFilters |= QDir::Hidden;
  }

  const QFileInfoList rawList = dir.entryInfoList(dirFilters, QDir::NoSort);
  QMimeDatabase mimeDb;
  const QLocale locale;

  struct ItemRow {
    QString name;
    QString path;
    bool isDir = false;
    qint64 size = -1;
    QString sizeText;
    QString typeText;
    qint64 modifiedMs = 0;
    QString modifiedText;
    QString iconName;
  };

  QVector<ItemRow> rows;
  rows.reserve(rawList.size());
  for (const QFileInfo &fi : rawList) {
    const bool isDir = fi.isDir();
    if (directoriesOnly && !isDir) {
      continue;
    }
    const QString name = fi.fileName();
    if (!isDir && !globRegexes.isEmpty()) {
      bool matched = false;
      for (const QRegularExpression &rx : globRegexes) {
        if (rx.match(name).hasMatch()) {
          matched = true;
          break;
        }
      }
      if (!matched) {
        continue;
      }
    }

    ItemRow row;
    row.name = name;
    row.path = QDir::cleanPath(fi.absoluteFilePath());
    row.isDir = isDir;
    const QDateTime lm = fi.lastModified();
    row.modifiedMs = lm.isValid() ? lm.toMSecsSinceEpoch() : 0;
    row.modifiedText =
        lm.isValid() ? locale.toString(lm, QLocale::ShortFormat) : QString();
    if (isDir) {
      row.size = -1;
      row.typeText = tr("Folder");
      row.iconName = QStringLiteral("folder");
    } else {
      row.size = fi.size();
      row.sizeText = formatHumanFileSize(row.size);
      const QMimeType mt =
          mimeDb.mimeTypeForFile(name, QMimeDatabase::MatchExtension);
      row.iconName = iconNameForMime(mt);
      if (mt.isValid() && !mt.comment().isEmpty()) {
        row.typeText = mt.comment();
      } else {
        const QString suf = fi.suffix().toUpper();
        row.typeText = suf.isEmpty() ? tr("File") : tr("%1 File").arg(suf);
      }
    }
    rows.append(std::move(row));
  }

  QCollator collator;
  collator.setCaseSensitivity(Qt::CaseInsensitive);
  collator.setNumericMode(true);
  const QString sortKey = sortBy.trimmed().toLower();
  std::stable_sort(rows.begin(), rows.end(),
                   [&collator, &sortKey, sortDescending](const ItemRow &a,
                                                         const ItemRow &b) {
                     if (a.isDir != b.isDir) {
                       return a.isDir;
                     }
                     int cmp = 0;
                     if (sortKey == QLatin1String("size")) {
                       if (a.size != b.size) {
                         cmp = (a.size < b.size) ? -1 : 1;
                       }
                     } else if (sortKey == QLatin1String("type")) {
                       cmp = collator.compare(a.typeText, b.typeText);
                     } else if (sortKey == QLatin1String("modified")) {
                       if (a.modifiedMs != b.modifiedMs) {
                         cmp = (a.modifiedMs < b.modifiedMs) ? -1 : 1;
                       }
                     }
                     if (cmp == 0) {
                       cmp = collator.compare(a.name, b.name);
                     }
                     return sortDescending ? (cmp > 0) : (cmp < 0);
                   });

  QVariantList entries;
  entries.reserve(rows.size());
  for (const ItemRow &r : rows) {
    entries.append(QVariantMap{
        {QStringLiteral("name"), r.name},
        {QStringLiteral("path"), r.path},
        {QStringLiteral("isDir"), r.isDir},
        {QStringLiteral("size"), r.size},
        {QStringLiteral("sizeText"), r.sizeText},
        {QStringLiteral("typeText"), r.typeText},
        {QStringLiteral("modifiedMs"), r.modifiedMs},
        {QStringLiteral("modifiedText"), r.modifiedText},
        {QStringLiteral("iconName"), r.iconName},
    });
  }

  return QVariantMap{
      {QStringLiteral("path"), cleanPath},
      {QStringLiteral("exists"), exists},
      {QStringLiteral("parentPath"), parentPath},
      {QStringLiteral("breadcrumbs"), breadcrumbs},
      {QStringLiteral("entries"), entries},
  };
}

QString BrowserUtils::createSubdirectory(const QString &parentDir,
                                         const QString &folderName) const {
  const QString base = QDir::cleanPath(parentDir.trimmed());
  const QString name = folderName.trimmed();
  if (base.isEmpty() || name.isEmpty() || name == QLatin1String(".") ||
      name == QLatin1String("..") || name.contains(QLatin1Char('/')) ||
      name.contains(QLatin1Char('\\'))) {
    return QString();
  }
  QDir dir(base);
  if (!dir.exists()) {
    return QString();
  }
  const QString target = QDir::cleanPath(dir.filePath(name));
  if (QFileInfo::exists(target)) {
    return QFileInfo(target).isDir() ? target : QString();
  }
  if (!dir.mkdir(name)) {
    return QString();
  }
  return target;
}

QStringList
BrowserUtils::resolveWebFileDialogSelection(int mode, const QString &currentDir,
                                            const QStringList &selectedPaths,
                                            const QString &typedInput) {
  const int safeMode = (mode >= 0 && mode <= 3) ? mode : 0;
  const bool isUploadFolder = (safeMode == 2);
  const bool isSave = (safeMode == 3);
  const QString cleanDir = QDir::cleanPath(currentDir.trimmed());

  QStringList rawCandidates;
  const QString trimmedTyped = typedInput.trimmed();

  auto resolveToken = [&cleanDir](const QString &token) -> QString {
    if (token.isEmpty()) {
      return QString();
    }
    const QFileInfo fi(token);
    if (fi.isAbsolute()) {
      return QDir::cleanPath(fi.absoluteFilePath());
    }
    if (!cleanDir.isEmpty()) {
      return QDir::cleanPath(QDir(cleanDir).filePath(token));
    }
    return QDir::cleanPath(fi.absoluteFilePath());
  };

  if (isSave) {
    if (!trimmedTyped.isEmpty()) {
      rawCandidates.append(resolveToken(trimmedTyped));
    } else if (!selectedPaths.isEmpty()) {
      rawCandidates.append(QDir::cleanPath(selectedPaths.first().trimmed()));
    }
  } else if (isUploadFolder) {
    if (!selectedPaths.isEmpty()) {
      for (const QString &p : selectedPaths) {
        const QString cp = QDir::cleanPath(p.trimmed());
        if (!cp.isEmpty() && QFileInfo(cp).isDir()) {
          rawCandidates.append(cp);
        }
      }
    }
    if (rawCandidates.isEmpty() && !trimmedTyped.isEmpty()) {
      for (const QString &tok : parseTypedFileNames(trimmedTyped)) {
        const QString cp = resolveToken(tok);
        if (!cp.isEmpty() && QFileInfo(cp).isDir()) {
          rawCandidates.append(cp);
        }
      }
    }
    if (rawCandidates.isEmpty() && !cleanDir.isEmpty() &&
        QDir(cleanDir).exists()) {
      rawCandidates.append(cleanDir);
    }
  } else {
    // Open (0) or OpenMultiple (1)
    if (!selectedPaths.isEmpty()) {
      for (const QString &p : selectedPaths) {
        const QString cp = QDir::cleanPath(p.trimmed());
        const QFileInfo fi(cp);
        if (!cp.isEmpty() && fi.exists() && !fi.isDir()) {
          rawCandidates.append(cp);
        }
      }
    }
    if (rawCandidates.isEmpty() && !trimmedTyped.isEmpty()) {
      for (const QString &tok : parseTypedFileNames(trimmedTyped)) {
        const QString cp = resolveToken(tok);
        const QFileInfo fi(cp);
        if (!cp.isEmpty() && fi.exists() && !fi.isDir()) {
          rawCandidates.append(cp);
        }
      }
    }
    if (safeMode == 0 && rawCandidates.size() > 1) {
      rawCandidates = {rawCandidates.first()};
    }
  }

  QStringList cleaned;
  QSet<QString> seen;
  for (const QString &c : rawCandidates) {
    if (c.isEmpty() || seen.contains(c)) {
      continue;
    }
    if (isSave) {
      const QFileInfo fi(c);
      if (fi.isDir() || !fi.dir().exists()) {
        continue;
      }
    }
    seen.insert(c);
    cleaned.append(c);
  }

  if (cleaned.isEmpty()) {
    return {};
  }

  const QFileInfo chosenInfo(cleaned.first());
  const QString rememberDir =
      isUploadFolder
          ? (chosenInfo.dir().exists() ? chosenInfo.dir().absolutePath()
                                       : chosenInfo.absoluteFilePath())
          : chosenInfo.absolutePath();
  if (!rememberDir.isEmpty() && QDir(rememberDir).exists()) {
    m_lastWebFileDialogDir = QDir::cleanPath(rememberDir);
  }

  if (isUploadFolder && cleaned.size() > 1) {
    return expandMultiFolderSelection(cleaned);
  }
  return cleaned;
}

QString BrowserUtils::openWebFileDialog(int mode,
                                        const QString &defaultFileName,
                                        const QStringList &acceptedMimeTypes,
                                        QObject *parentWindow) {
  if (!qobject_cast<QApplication *>(QCoreApplication::instance())) {
    return QString();
  }

  const QString requestId =
      QStringLiteral("webfile-%1").arg(++s_webFileDialogSeq);
  auto *dialog = new QFileDialog();
  dialog->setOption(QFileDialog::DontUseNativeDialog, true);
  dialog->setAttribute(Qt::WA_DeleteOnClose, true);
  dialog->setWindowModality(Qt::ApplicationModal);

  // Populate convenient sidebar shortcuts (Computer, Home, Desktop, Documents,
  // Downloads, Pictures).
  QList<QUrl> sidebarUrls;
  auto addSidebarDir = [&sidebarUrls](const QString &path) {
    if (path.isEmpty() || !QDir(path).exists()) {
      return;
    }
    const QUrl u = QUrl::fromLocalFile(QDir::cleanPath(path));
    if (!sidebarUrls.contains(u)) {
      sidebarUrls.append(u);
    }
  };
  addSidebarDir(QStringLiteral("/"));
  addSidebarDir(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));
  addSidebarDir(
      QStandardPaths::writableLocation(QStandardPaths::DesktopLocation));
  addSidebarDir(
      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));
  addSidebarDir(
      QStandardPaths::writableLocation(QStandardPaths::DownloadLocation));
  addSidebarDir(
      QStandardPaths::writableLocation(QStandardPaths::PicturesLocation));
  if (!sidebarUrls.isEmpty()) {
    dialog->setSidebarUrls(sidebarUrls);
  }

  const bool isUploadFolder = (mode == 2);
  const bool isSave = (mode == 3);
  switch (mode) {
  case 1: // FileDialogRequest.FileModeOpenMultiple
    dialog->setAcceptMode(QFileDialog::AcceptOpen);
    dialog->setFileMode(QFileDialog::ExistingFiles);
    dialog->setWindowTitle(tr("Open Files"));
    break;
  case 2: // FileDialogRequest.FileModeUploadFolder
    dialog->setAcceptMode(QFileDialog::AcceptOpen);
    dialog->setFileMode(QFileDialog::Directory);
    dialog->setOption(QFileDialog::ShowDirsOnly, true);
    dialog->setWindowTitle(tr("Upload Folder"));
    break;
  case 3: // FileDialogRequest.FileModeSave
    dialog->setAcceptMode(QFileDialog::AcceptSave);
    dialog->setFileMode(QFileDialog::AnyFile);
    dialog->setWindowTitle(tr("Save File"));
    break;
  case 0: // FileDialogRequest.FileModeOpen
  default:
    dialog->setAcceptMode(QFileDialog::AcceptOpen);
    dialog->setFileMode(QFileDialog::ExistingFile);
    dialog->setWindowTitle(tr("Open File"));
    break;
  }

  if (!isUploadFolder) {
    const QStringList filters =
        buildWebFileDialogNameFilters(acceptedMimeTypes);
    dialog->setNameFilters(filters);
    if (!filters.isEmpty()) {
      dialog->selectNameFilter(filters.first());
    }
  }

  QString startDir = m_lastWebFileDialogDir;
  if (startDir.isEmpty() || !QDir(startDir).exists()) {
    startDir = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
  }
  if (startDir.isEmpty() || !QDir(startDir).exists()) {
    startDir = QDir::homePath();
  }

  const QString trimmedDefault = defaultFileName.trimmed();
  QString preselectedName;
  if (!trimmedDefault.isEmpty()) {
    const QFileInfo defInfo(trimmedDefault);
    if (defInfo.isAbsolute()) {
      if (defInfo.isDir() && defInfo.exists()) {
        startDir = defInfo.absoluteFilePath();
      } else if (defInfo.dir().exists()) {
        startDir = defInfo.absolutePath();
        preselectedName = defInfo.fileName();
      }
    } else if (isSave) {
      preselectedName = defInfo.fileName();
    }
  }
  dialog->setDirectory(startDir);
  if (!preselectedName.isEmpty() && !isUploadFolder) {
    dialog->selectFile(preselectedName);
  }

  QPointer<QWindow> transientParent(resolveParentQWindow(parentWindow));
  QSize targetSize(780, 520);
  if (transientParent && transientParent->screen()) {
    const QRect avail = transientParent->screen()->availableGeometry();
    if (avail.isValid()) {
      targetSize.setWidth(
          qMin(targetSize.width(), qMax(360, int(avail.width() * 0.9))));
      targetSize.setHeight(
          qMin(targetSize.height(), qMax(320, int(avail.height() * 0.85))));
    }
  }
  dialog->resize(targetSize);
  if (QSplitter *splitter = dialog->findChild<QSplitter *>()) {
    const int sideW = qBound(140, targetSize.width() / 4, 180);
    splitter->setSizes({sideW, qMax(240, targetSize.width() - sideW)});
  }
  applyWindowsFileDialogSelection(dialog, mode == 1 || mode == 2, mode == 2);

  // On Wayland/Lomiri, setting a transient parent on a QWidget QFileDialog
  // creates a ChildWindowTree whose nested xdg_popup menus/tooltips can crash
  // Mir/qtmir. Keep setTransientParent strictly for non-Wayland platforms.
  const bool isWayland =
      qGuiApp && qGuiApp->platformName().contains(QLatin1String("wayland"),
                                                  Qt::CaseInsensitive);
  if (!isWayland) {
    (void)dialog->winId();
    if (transientParent && dialog->windowHandle()) {
      dialog->windowHandle()->setTransientParent(transientParent);
    }
  }

  m_activeWebFileDialogs.insert(requestId, dialog);

  QPointer<BrowserUtils> self(this);
  auto completed = std::make_shared<bool>(false);
  auto finalize = [self, requestId, isUploadFolder, transientParent,
                   completed](bool accepted, const QStringList &rawFiles) {
    if (*completed) {
      return;
    }
    *completed = true;
    if (!self) {
      return;
    }
    self->m_activeWebFileDialogs.remove(requestId);
    QStringList cleanedFiles;
    cleanedFiles.reserve(rawFiles.size());
    for (const QString &entry : rawFiles) {
      const QString trimmed = entry.trimmed();
      if (!trimmed.isEmpty()) {
        cleanedFiles.append(trimmed);
      }
    }
    const bool ok = accepted && !cleanedFiles.isEmpty();
    if (ok) {
      const QFileInfo chosenInfo(cleanedFiles.first());
      const QString rememberDir =
          isUploadFolder
              ? (chosenInfo.dir().exists() ? chosenInfo.dir().absolutePath()
                                           : chosenInfo.absoluteFilePath())
              : chosenInfo.absolutePath();
      if (!rememberDir.isEmpty() && QDir(rememberDir).exists()) {
        self->m_lastWebFileDialogDir = rememberDir;
      }
    }
    QStringList deliverFiles = cleanedFiles;
    if (ok && isUploadFolder && cleanedFiles.size() > 1) {
      // QtWebEngine's FilePickerController::filesSelectedInChooser only
      // enumerates filesList.first() when filesList.first() is a directory,
      // silently dropping any additional selected directories. When multiple
      // folders are selected, expand all selected folders into their recursive
      // regular files so Chromium uploads every selected folder; place a
      // shallowest-depth file first so FilePickerController's baseDir (DirName
      // of first file) stays at the selected-folder level.
      struct FileEntry {
        QString path;
        int relDepth = 0;
      };
      QVector<FileEntry> expanded;
      QSet<QString> seen;
      for (const QString &entry : cleanedFiles) {
        const QFileInfo fi(entry);
        if (fi.isDir()) {
          const QString cleanRoot = QDir::cleanPath(fi.absoluteFilePath());
          QDirIterator it(cleanRoot, QDir::Files | QDir::NoDotAndDotDot,
                          QDirIterator::Subdirectories);
          while (it.hasNext()) {
            const QString fp = QDir::cleanPath(it.next());
            if (!seen.contains(fp)) {
              seen.insert(fp);
              const QString rel = QDir(cleanRoot).relativeFilePath(fp);
              expanded.append({fp, int(rel.count(QLatin1Char('/')))});
            }
          }
        } else if (fi.isFile()) {
          const QString fp = QDir::cleanPath(fi.absoluteFilePath());
          if (!seen.contains(fp)) {
            seen.insert(fp);
            expanded.append({fp, 0});
          }
        }
      }
      if (!expanded.isEmpty()) {
        std::stable_sort(expanded.begin(), expanded.end(),
                         [](const FileEntry &a, const FileEntry &b) {
                           return a.relDepth < b.relDepth;
                         });
        deliverFiles.clear();
        deliverFiles.reserve(expanded.size());
        for (const FileEntry &fe : expanded) {
          deliverFiles.append(fe.path);
        }
      }
    }
    Q_EMIT self->webFileDialogFinished(requestId, ok,
                                       ok ? deliverFiles : QStringList());
    if (transientParent && transientParent->isVisible()) {
      QTimer::singleShot(0, transientParent.data(), [transientParent]() {
        if (transientParent && transientParent->isVisible()) {
          transientParent->requestActivate();
        }
      });
    }
  };

  connect(dialog, &QFileDialog::finished, this,
          [dialog, isUploadFolder, finalize](int result) {
            const bool accepted = (result == QDialog::Accepted);
            QStringList picked;
            if (accepted) {
              if (isUploadFolder) {
                QAbstractItemView *activeView = nullptr;
                auto *tv =
                    dialog->findChild<QTreeView *>(QStringLiteral("treeView"));
                auto *lv =
                    dialog->findChild<QListView *>(QStringLiteral("listView"));
                if (tv && tv->isVisible()) {
                  activeView = tv;
                } else if (lv && lv->isVisible()) {
                  activeView = lv;
                } else {
                  activeView = tv ? static_cast<QAbstractItemView *>(tv)
                                  : static_cast<QAbstractItemView *>(lv);
                }
                if (activeView && activeView->selectionModel()) {
                  const QModelIndex root = activeView->rootIndex();
                  const QModelIndexList rows =
                      activeView->selectionModel()->selectedRows(0);
                  QStringList childDirs;
                  for (const QModelIndex &idx : rows) {
                    if (idx.parent() != root) {
                      continue;
                    }
                    QString fp =
                        idx.data(QFileSystemModel::FilePathRole).toString();
                    if (fp.isEmpty()) {
                      const QString nm = idx.data(Qt::DisplayRole).toString();
                      if (!nm.isEmpty()) {
                        fp = dialog->directory().filePath(nm);
                      }
                    }
                    if (!fp.isEmpty() && QFileInfo(fp).isDir()) {
                      childDirs.append(QDir::cleanPath(fp));
                    }
                  }
                  if (!childDirs.isEmpty()) {
                    picked = childDirs;
                  }
                }
              }
              if (picked.isEmpty()) {
                picked = dialog->selectedFiles();
              }
            }
            finalize(accepted, picked);
          });
  connect(dialog, &QObject::destroyed, this,
          [finalize]() { finalize(false, QStringList()); });

  dialog->open();
  return requestId;
}

void BrowserUtils::cancelWebFileDialog(const QString &requestId) {
  if (requestId.isEmpty()) {
    return;
  }
  const QPointer<QFileDialog> dialog = m_activeWebFileDialogs.value(requestId);
  if (dialog) {
    dialog->reject();
    dialog->close();
  }
}

void BrowserUtils::sendWheelEventAt(QObject *targetItem, double x, double y,
                                    double pixelX, double pixelY, int angleX,
                                    int angleY) {
  auto *item = qobject_cast<QQuickItem *>(targetItem);
  if (!item) {
    return;
  }
  QQuickWindow *win = item->window();
  if (!win) {
    return;
  }
  const QPointF scenePos = item->mapToScene(QPointF(x, y));
  const QPointF globalPos = win->mapToGlobal(scenePos);
  QWheelEvent ev(scenePos, globalPos, QPoint(qRound(pixelX), qRound(pixelY)),
                 QPoint(angleX, angleY), Qt::NoButton, Qt::NoModifier,
                 Qt::NoScrollPhase, false, Qt::MouseEventNotSynthesized);
  s_sendingSyntheticWheel = true;
  QCoreApplication::sendEvent(win, &ev);
  s_sendingSyntheticWheel = false;
}

void BrowserUtils::setAutoscrollCursor(int shape) {
  // Exact Chrome/Chromium pan-scroll cursor codes:
  // 1000=center-all (4 triangles + dot), 1001=center-v (up/down + dot),
  // 1002=center-h (left/right + dot), 1010=N, 1011=NE, 1012=E, 1013=SE, 1014=S,
  // 1015=SW, 1016=W, 1017=NW Each directional cursor renders Chrome's iconic
  // crisp center dot + single directional triangle.
  QCursor cur;
  if (shape >= 1000 && shape <= 1017) {
    static QHash<int, QCursor> s_panCursorCache;
    const qreal dpr =
        (qGuiApp && qGuiApp->primaryScreen())
            ? qMax<qreal>(1.0, qGuiApp->primaryScreen()->devicePixelRatio())
            : 1.0;
    // Wayland wl_surface.set_buffer_scale requires integer scale, and Qt 6.12's
    // QWaylandShmBuffer pads row stride up to a multiple of 256 bytes (64
    // ARGB32 pixels). Mir/Lomiri's CursorImage::as_argb_8888() reads cursor
    // buffers with tightly packed stride == width * 4, so any cursor pixel
    // width that is not a multiple of 64 shears diagonally on Lomiri/Mir. Using
    // logicalSize = 64 with integer buffer scale guarantees pxSize is a
    // multiple of 64 (stride == width * 4) with zero row padding across
    // Lomiri/Mir, Wayland, and X11.
    const int scale = qMax(1, static_cast<int>(std::ceil(dpr)));
    const int cacheKey = shape * 16 + scale;
    auto it = s_panCursorCache.constFind(cacheKey);
    if (it != s_panCursorCache.constEnd()) {
      cur = it.value();
    } else {
      const int logicalSize = 64;
      const int pxSize = logicalSize * scale;
      QImage img(pxSize, pxSize, QImage::Format_ARGB32_Premultiplied);
      img.fill(Qt::transparent);
      img.setDevicePixelRatio(scale);

      QPainter p(&img);
      p.setRenderHint(QPainter::Antialiasing, true);
      const qreal c = logicalSize * 0.5;

      auto buildDotAndTri = [&](const QList<qreal> &anglesDeg) {
        QPainterPath path;
        // Crisp center dot (~3.8px diameter) centered on hotspot (c, c)
        path.addEllipse(QPointF(c, c), 1.9, 1.9);
        for (qreal deg : anglesDeg) {
          const qreal rad = deg * 3.14159265358979323846 / 180.0;
          const qreal cs = std::cos(rad);
          const qreal sn = std::sin(rad);
          auto rotPt = [&](qreal x, qreal y) -> QPointF {
            return QPointF(c + x * cs - y * sn, c + x * sn + y * cs);
          };
          // Crisp isosceles triangle pointing UP at 0 deg (exact Chrome pan
          // proportions): tip at y = -9.3, flat base at y = -4.5, half-width
          // = 4.8 (2:1 ratio)
          QPainterPath tri;
          tri.moveTo(rotPt(0.0, -9.3));
          tri.lineTo(rotPt(-4.8, -4.5));
          tri.lineTo(rotPt(4.8, -4.5));
          tri.closeSubpath();
          path.addPath(tri);
        }
        return path;
      };

      QList<qreal> angles;
      if (shape >= 1010 && shape <= 1017) {
        angles.append((shape - 1010) * 45.0);
      } else if (shape == 1000) {
        angles << 0.0 << 90.0 << 180.0 << 270.0;
      } else if (shape == 1001) {
        angles << 0.0 << 180.0;
      } else {
        angles << 90.0 << 270.0;
      }

      const QPainterPath iconPath = buildDotAndTri(angles);

      // Subtle white outline so the black dot+triangle stays visible on dark
      // pages too, while remaining invisible on white backgrounds just like
      // Chrome on Windows.
      QPen haloPen(QColor(255, 255, 255, 225), 1.8, Qt::SolidLine, Qt::RoundCap,
                   Qt::RoundJoin);
      p.setPen(haloPen);
      p.setBrush(Qt::NoBrush);
      p.drawPath(iconPath);

      p.setPen(Qt::NoPen);
      p.setBrush(QColor(18, 18, 18));
      p.drawPath(iconPath);
      p.end();

      QPixmap pm = QPixmap::fromImage(img);
      pm.setDevicePixelRatio(scale);
      cur = QCursor(pm, logicalSize / 2, logicalSize / 2);
      s_panCursorCache.insert(cacheKey, cur);
    }
  } else {
    if (shape < 0 || shape > static_cast<int>(Qt::LastCursor)) {
      shape = static_cast<int>(Qt::SizeAllCursor);
    }
    cur = QCursor(static_cast<Qt::CursorShape>(shape));
  }

  if (s_autoscrollOverrideCursorActive) {
    QGuiApplication::changeOverrideCursor(cur);
  } else {
    QGuiApplication::setOverrideCursor(cur);
    s_autoscrollOverrideCursorActive = true;
  }
}

void BrowserUtils::clearAutoscrollCursor() {
  if (s_autoscrollOverrideCursorActive) {
    QGuiApplication::restoreOverrideCursor();
    s_autoscrollOverrideCursorActive = false;
  }
}

QVariantMap
BrowserUtils::resolvePdfDestinationPath(const QString &directory,
                                        const QString &fileName) const {
  QString dir = directory.trimmed();
  if (dir.isEmpty()) {
    dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
  }
  if (dir.isEmpty()) {
    dir = QDir::homePath() + QStringLiteral("/Downloads");
  }
  dir = QDir::cleanPath(dir);
  QDir().mkpath(dir);

  QString cleanName = QFileInfo(fileName.trimmed()).fileName();
  cleanName.replace(
      QRegularExpression(QStringLiteral("[\\x00-\\x1f\\x7f\"/:*?\\\\<>|~]")),
      QStringLiteral("_"));
  cleanName = cleanName.trimmed();
  if (cleanName.isEmpty() || cleanName == QLatin1String(".pdf")) {
    cleanName = QStringLiteral("document.pdf");
  }
  if (!cleanName.endsWith(QStringLiteral(".pdf"), Qt::CaseInsensitive)) {
    cleanName += QStringLiteral(".pdf");
  }

  QVariantMap out;
  out.insert(QStringLiteral("directory"), dir);
  out.insert(QStringLiteral("fileName"), cleanName);
  out.insert(QStringLiteral("filePath"), dir + QLatin1Char('/') + cleanName);
  return out;
}

QString BrowserUtils::inspectHttpsCertificate(const QUrl &url) {
  const QString requestId = QStringLiteral("cert-%1").arg(++s_certInspectSeq);
  const QString host = url.host();
  const int port = url.port(443);

  if (!url.isValid() ||
      url.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0 ||
      host.isEmpty()) {
    QVariantMap res;
    res.insert(QStringLiteral("ok"), false);
    res.insert(QStringLiteral("url"), url.toString());
    res.insert(QStringLiteral("host"), host);
    res.insert(QStringLiteral("port"), port);
    res.insert(QStringLiteral("error"), QStringLiteral("Not an HTTPS URL."));
    QPointer<BrowserUtils> self(this);
    QTimer::singleShot(0, this, [self, requestId, res]() {
      if (self) {
        Q_EMIT self->certificateDetailsReady(requestId, res);
      }
    });
    return requestId;
  }

  if (!QSslSocket::supportsSsl()) {
    QVariantMap res;
    res.insert(QStringLiteral("ok"), false);
    res.insert(QStringLiteral("url"), url.toString());
    res.insert(QStringLiteral("host"), host);
    res.insert(QStringLiteral("port"), port);
    res.insert(QStringLiteral("error"),
               QStringLiteral("TLS/SSL support is unavailable."));
    QPointer<BrowserUtils> self(this);
    QTimer::singleShot(0, this, [self, requestId, res]() {
      if (self) {
        Q_EMIT self->certificateDetailsReady(requestId, res);
      }
    });
    return requestId;
  }

  auto *sock = new QSslSocket(this);
  auto *timeout = new QTimer(sock);
  timeout->setSingleShot(true);

  auto done = std::make_shared<bool>(false);
  auto sslErrs = std::make_shared<QStringList>();
  QPointer<BrowserUtils> self(this);

  auto finish = [self, sock, timeout, done,
                 requestId](const QVariantMap &payload) {
    if (*done) {
      return;
    }
    *done = true;
    timeout->stop();
    if (self) {
      Q_EMIT self->certificateDetailsReady(requestId, payload);
    }
    sock->disconnect(self);
    sock->abort();
    sock->deleteLater();
  };

  sock->setPeerVerifyMode(QSslSocket::VerifyPeer);

  QObject::connect(sock, &QSslSocket::sslErrors, sock,
                   [sock, sslErrs](const QList<QSslError> &errors) {
                     for (const QSslError &e : errors) {
                       const QString s = e.errorString();
                       if (!s.isEmpty() && !sslErrs->contains(s)) {
                         sslErrs->append(s);
                       }
                     }
                     // Proceed with the inspection handshake so we can still
                     // display the full X.509 certificate details of
                     // untrusted/self-signed sites.
                     sock->ignoreSslErrors();
                   });

  QObject::connect(
      sock, &QSslSocket::encrypted, sock,
      [sock, finish, sslErrs, url, host, port]() {
        QList<QSslCertificate> chain = sock->peerCertificateChain();
        if (chain.isEmpty()) {
          const QSslCertificate leaf = sock->peerCertificate();
          if (!leaf.isNull()) {
            chain.append(leaf);
          }
        }
        QVariantList chainList;
        chainList.reserve(chain.size());
        for (const QSslCertificate &c : chain) {
          if (!c.isNull()) {
            chainList.append(serializeSslCertificate(c));
          }
        }

        const QSslCipher cipher = sock->sessionCipher();
        QVariantMap res;
        res.insert(QStringLiteral("ok"), !chainList.isEmpty());
        res.insert(QStringLiteral("url"), url.toString());
        res.insert(QStringLiteral("host"), host);
        res.insert(QStringLiteral("port"), port);
        res.insert(QStringLiteral("trusted"), sslErrs->isEmpty());
        res.insert(QStringLiteral("sslErrors"), *sslErrs);
        res.insert(QStringLiteral("protocol"),
                   sslProtocolLabel(sock->sessionProtocol()));
        res.insert(QStringLiteral("cipher"),
                   cipher.isNull() ? QString() : cipher.name());
        res.insert(QStringLiteral("cipherBits"),
                   cipher.isNull() ? 0 : cipher.usedBits());
        res.insert(QStringLiteral("chain"), chainList);
        if (chainList.isEmpty()) {
          res.insert(
              QStringLiteral("error"),
              QStringLiteral("Server did not provide a peer certificate."));
        }
        finish(res);
      });

  QObject::connect(
      sock, &QAbstractSocket::errorOccurred, sock,
      [sock, finish, url, host, port](QAbstractSocket::SocketError) {
        QVariantMap res;
        res.insert(QStringLiteral("ok"), false);
        res.insert(QStringLiteral("url"), url.toString());
        res.insert(QStringLiteral("host"), host);
        res.insert(QStringLiteral("port"), port);
        res.insert(QStringLiteral("error"), sock->errorString());
        finish(res);
      });

  QObject::connect(
      timeout, &QTimer::timeout, sock, [finish, url, host, port]() {
        QVariantMap res;
        res.insert(QStringLiteral("ok"), false);
        res.insert(QStringLiteral("url"), url.toString());
        res.insert(QStringLiteral("host"), host);
        res.insert(QStringLiteral("port"), port);
        res.insert(QStringLiteral("error"),
                   QStringLiteral("Timed out retrieving certificate details."));
        finish(res);
      });

  timeout->start(5000);
  sock->connectToHostEncrypted(host, static_cast<quint16>(port));
  return requestId;
}

namespace Morph {

namespace {

bool s_clipboardTrackerInstalled = false;
bool s_applyingInternalClipboard = false;
bool s_clipboardShuttingDown = false;
bool s_hasOwnedClipboard = false;
QVariantMap s_lastOwnedPayload;

QString clipboardSnapshotFilePath() {
  return TabHostIpc::socketDirectory() +
         QStringLiteral("/mb-clip-%1.json").arg(TabHostIpc::profileHash());
}

QString clipboardHolderStateFilePath() {
  return TabHostIpc::socketDirectory() +
         QStringLiteral("/mb-clip-%1.holder").arg(TabHostIpc::profileHash());
}

bool saveClipboardSnapshotToDisk(const QVariantMap &payload) {
  const QString path = clipboardSnapshotFilePath();
  QSaveFile sf(path);
  if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  sf.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
  const QByteArray bytes = QJsonDocument(QJsonObject::fromVariantMap(payload))
                               .toJson(QJsonDocument::Compact);
  if (sf.write(bytes) != bytes.size()) {
    sf.cancelWriting();
    return false;
  }
  return sf.commit();
}

QVariantMap
loadClipboardSnapshotFromDisk(const QString &customPath = QString()) {
  const QString path =
      customPath.isEmpty() ? clipboardSnapshotFilePath() : customPath;
  QFile f(path);
  if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
    return QVariantMap();
  }
  const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
  if (!doc.isObject()) {
    return QVariantMap();
  }
  return doc.object().toVariantMap();
}

bool isClipboardPayloadNonEmpty(const QVariantMap &payload) {
  return !payload.value(QStringLiteral("formats")).toMap().isEmpty() ||
         !payload.value(QStringLiteral("text")).toString().isEmpty() ||
         !payload.value(QStringLiteral("selectionText")).toString().isEmpty();
}

bool isHolderProcessAliveForTimestamp(qint64 expectedTimestampMs,
                                      qint64 *pidOut = nullptr) {
  QFile f(clipboardHolderStateFilePath());
  if (!f.open(QIODevice::ReadOnly)) {
    return false;
  }
  const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
  const qint64 pid = obj.value(QStringLiteral("pid")).toVariant().toLongLong();
  const qint64 ts =
      obj.value(QStringLiteral("timestampMs")).toVariant().toLongLong();
  if (pid <= 0) {
    return false;
  }
  if (::kill(static_cast<pid_t>(pid), 0) != 0) {
    return false;
  }
  QFile commFile(QStringLiteral("/proc/%1/comm").arg(pid));
  if (commFile.open(QIODevice::ReadOnly)) {
    const QByteArray comm = commFile.readAll().trimmed();
    if (comm != QByteArrayLiteral("morph-clipboard")) {
      return false;
    }
  }
  if (pidOut) {
    *pidOut = pid;
  }
  return expectedTimestampMs <= 0 || ts == expectedTimestampMs;
}

QString resolveClipboardHolderBinary() {
  const QString appFile = QCoreApplication::applicationFilePath();
  if (appFile.endsWith(QLatin1String("/morph-tab-host")) &&
      QFileInfo(appFile).isExecutable()) {
    return appFile;
  }
  const QString exeDir = QCoreApplication::applicationDirPath();
  const QStringList candidates = {
      exeDir + QStringLiteral("/morph-tab-host"),
      exeDir + QStringLiteral("/../tabhost/morph-tab-host"),
      QStringLiteral("/usr/bin/morph-tab-host"),
  };
  for (const QString &cand : candidates) {
    const QFileInfo fi(cand);
    if (fi.exists() && fi.isExecutable()) {
      return fi.absoluteFilePath();
    }
  }
  return QString();
}

} // namespace

QVariantMap exportCurrentClipboardPayload() {
  QVariantMap payload;
  QClipboard *cb = QGuiApplication::clipboard();
  if (!cb) {
    return payload;
  }

  QVariantMap formatsMap;
  if (const QMimeData *md = cb->mimeData(QClipboard::Clipboard)) {
    const QString txt = md->text();
    if (!txt.isEmpty()) {
      payload.insert(QStringLiteral("text"), txt);
      const QByteArray utf8 = txt.toUtf8();
      const QString b64 = QString::fromLatin1(utf8.toBase64());
      formatsMap.insert(QStringLiteral("text/plain;charset=utf-8"), b64);
      formatsMap.insert(QStringLiteral("text/plain"), b64);
    }
    if (md->hasHtml() && !md->html().isEmpty()) {
      formatsMap.insert(QStringLiteral("text/html"),
                        QString::fromLatin1(md->html().toUtf8().toBase64()));
    }
    const QStringList fmts = md->formats();
    for (const QString &fmt : fmts) {
      if (fmt.isEmpty()) {
        continue;
      }
      const QByteArray raw = md->data(fmt);
      if (!raw.isEmpty() && raw.size() <= (16 * 1024 * 1024)) {
        formatsMap.insert(fmt, QString::fromLatin1(raw.toBase64()));
      }
    }
    if (md->hasImage() && !formatsMap.contains(QStringLiteral("image/png"))) {
      const QImage img = qvariant_cast<QImage>(md->imageData());
      if (!img.isNull()) {
        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        if (buf.open(QIODevice::WriteOnly) && img.save(&buf, "PNG") &&
            !pngBytes.isEmpty()) {
          formatsMap.insert(QStringLiteral("image/png"),
                            QString::fromLatin1(pngBytes.toBase64()));
        }
      }
    }
  }

  if (cb->supportsSelection() && cb->ownsSelection()) {
    if (const QMimeData *selMd = cb->mimeData(QClipboard::Selection)) {
      const QString selText = selMd->text();
      if (!selText.isEmpty()) {
        payload.insert(QStringLiteral("selectionText"), selText);
      }
    }
  }

  if (!formatsMap.isEmpty() || payload.contains(QStringLiteral("text")) ||
      payload.contains(QStringLiteral("selectionText"))) {
    payload.insert(QStringLiteral("formats"), formatsMap);
    payload.insert(QStringLiteral("timestampMs"),
                   QDateTime::currentMSecsSinceEpoch());
    payload.insert(QStringLiteral("sourcePid"),
                   static_cast<qint64>(QCoreApplication::applicationPid()));
  }
  return payload;
}

bool applyClipboardPayload(const QVariantMap &payload) {
  QClipboard *cb = QGuiApplication::clipboard();
  if (!cb || !isClipboardPayloadNonEmpty(payload)) {
    return false;
  }

  auto *md = new QMimeData();
  const QVariantMap formatsMap =
      payload.value(QStringLiteral("formats")).toMap();
  for (auto it = formatsMap.constBegin(); it != formatsMap.constEnd(); ++it) {
    const QString &fmt = it.key();
    const QByteArray bytes =
        QByteArray::fromBase64(it.value().toString().toLatin1());
    if (fmt.isEmpty() || bytes.isEmpty()) {
      continue;
    }
    md->setData(fmt, bytes);
    if (fmt == QLatin1String("image/png")) {
      QImage img;
      if (img.loadFromData(bytes, "PNG") && !img.isNull()) {
        md->setImageData(img);
      }
    }
  }

  const QString text = payload.value(QStringLiteral("text")).toString();
  if (!text.isEmpty() && !md->hasText()) {
    md->setText(text);
  }

  if (md->formats().isEmpty()) {
    delete md;
    return false;
  }

  s_applyingInternalClipboard = true;
  cb->setMimeData(md, QClipboard::Clipboard);

  const QString selText =
      payload.value(QStringLiteral("selectionText")).toString();
  if (!selText.isEmpty() && cb->supportsSelection()) {
    cb->setText(selText, QClipboard::Selection);
  }
  s_applyingInternalClipboard = false;

  QVariantMap stored = payload;
  if (!stored.contains(QStringLiteral("timestampMs"))) {
    stored.insert(QStringLiteral("timestampMs"),
                  QDateTime::currentMSecsSinceEpoch());
  }
  s_lastOwnedPayload = stored;
  s_hasOwnedClipboard = true;
  saveClipboardSnapshotToDisk(stored);
  return true;
}

void recordOwnedClipboardSnapshot() {
  if (s_clipboardShuttingDown) {
    return;
  }
  QClipboard *cb = QGuiApplication::clipboard();
  if (!cb || (!cb->ownsClipboard() &&
              !(cb->supportsSelection() && cb->ownsSelection()))) {
    return;
  }
  const QVariantMap payload = exportCurrentClipboardPayload();
  if (isClipboardPayloadNonEmpty(payload)) {
    s_lastOwnedPayload = payload;
    s_hasOwnedClipboard = true;
    saveClipboardSnapshotToDisk(payload);
  }
}

void installClipboardTracker() {
  if (s_clipboardTrackerInstalled) {
    return;
  }
  QGuiApplication *app =
      qobject_cast<QGuiApplication *>(QCoreApplication::instance());
  QClipboard *cb = QGuiApplication::clipboard();
  if (!app || !cb) {
    return;
  }
  s_clipboardTrackerInstalled = true;

  QObject::connect(cb, &QClipboard::changed, app, [](QClipboard::Mode mode) {
    if (s_clipboardShuttingDown || s_applyingInternalClipboard) {
      return;
    }
    QClipboard *clip = QGuiApplication::clipboard();
    if (!clip) {
      return;
    }
    if (mode == QClipboard::Clipboard) {
      if (clip->ownsClipboard()) {
        recordOwnedClipboardSnapshot();
      } else {
        const QMimeData *curMd = clip->mimeData(QClipboard::Clipboard);
        if (curMd && !curMd->formats().isEmpty()) {
          const QString curText = curMd->text();
          const QVariantMap diskSnap = loadClipboardSnapshotFromDisk();
          const QString snapText =
              diskSnap.value(QStringLiteral("text")).toString();
          const qint64 ageMs =
              QDateTime::currentMSecsSinceEpoch() -
              diskSnap.value(QStringLiteral("timestampMs")).toLongLong();
          if (!curText.isEmpty() && curText != snapText && ageMs > 300) {
            s_hasOwnedClipboard = false;
            s_lastOwnedPayload.clear();
            QFile::remove(clipboardSnapshotFilePath());
          }
        }
      }
    } else if (mode == QClipboard::Selection) {
      if (clip->supportsSelection() && clip->ownsSelection()) {
        if (const QMimeData *selMd = clip->mimeData(QClipboard::Selection)) {
          const QString selText = selMd->text();
          if (!selText.isEmpty()) {
            if (s_lastOwnedPayload.isEmpty()) {
              s_lastOwnedPayload = loadClipboardSnapshotFromDisk();
            }
            s_lastOwnedPayload.insert(QStringLiteral("selectionText"), selText);
            s_lastOwnedPayload.insert(QStringLiteral("timestampMs"),
                                      QDateTime::currentMSecsSinceEpoch());
            s_hasOwnedClipboard = true;
            saveClipboardSnapshotToDisk(s_lastOwnedPayload);
          }
        }
      }
    }
  });

  QObject::connect(
      app, &QGuiApplication::focusWindowChanged, app, [](QWindow *focusWindow) {
        if (!focusWindow || s_clipboardShuttingDown) {
          return;
        }
        QTimer::singleShot(60, QCoreApplication::instance(), []() {
          if (s_clipboardShuttingDown) {
            return;
          }
          QClipboard *clip = QGuiApplication::clipboard();
          if (!clip || clip->ownsClipboard()) {
            return;
          }
          const QMimeData *curMd = clip->mimeData(QClipboard::Clipboard);
          if (!curMd || curMd->formats().isEmpty()) {
            return;
          }
          const QString curText = curMd->text();
          const QVariantMap diskSnap = loadClipboardSnapshotFromDisk();
          const QString snapText =
              diskSnap.value(QStringLiteral("text")).toString();
          if (!curText.isEmpty() && curText != snapText) {
            s_hasOwnedClipboard = false;
            s_lastOwnedPayload.clear();
            QFile::remove(clipboardSnapshotFilePath());
          }
        });
      });
}

void persistClipboardBeforeShutdown(bool forceRefresh) {
  Q_UNUSED(forceRefresh);
  QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
  QClipboard *cb = QGuiApplication::clipboard();
  if (!s_clipboardShuttingDown && cb &&
      (cb->ownsClipboard() ||
       (cb->supportsSelection() && cb->ownsSelection()))) {
    const QVariantMap livePayload = exportCurrentClipboardPayload();
    if (isClipboardPayloadNonEmpty(livePayload)) {
      s_lastOwnedPayload = livePayload;
      s_hasOwnedClipboard = true;
      saveClipboardSnapshotToDisk(livePayload);
    }
  }

  s_clipboardShuttingDown = true;

  if (QGuiApplication::platformName() == QLatin1String("offscreen")) {
    return;
  }

  QVariantMap payload = s_lastOwnedPayload;
  const QVariantMap diskPayload = loadClipboardSnapshotFromDisk();
  if (isClipboardPayloadNonEmpty(diskPayload) &&
      diskPayload.value(QStringLiteral("timestampMs")).toLongLong() >=
          payload.value(QStringLiteral("timestampMs")).toLongLong()) {
    payload = diskPayload;
  }

  if (!isClipboardPayloadNonEmpty(payload)) {
    return;
  }

  if (cb && !cb->ownsClipboard()) {
    const QMimeData *curMd = cb->mimeData(QClipboard::Clipboard);
    if (curMd && !curMd->formats().isEmpty()) {
      const QString curText = curMd->text();
      const QString snapText = payload.value(QStringLiteral("text")).toString();
      if (!curText.isEmpty() && curText != snapText) {
        QFile::remove(clipboardSnapshotFilePath());
        return;
      }
    }
  }

  const qint64 snapTs =
      payload.value(QStringLiteral("timestampMs")).toLongLong();
  if (isHolderProcessAliveForTimestamp(snapTs)) {
    return;
  }

  saveClipboardSnapshotToDisk(payload);
  const QString binPath = resolveClipboardHolderBinary();
  if (binPath.isEmpty()) {
    return;
  }

#ifdef Q_OS_LINUX
  int readyPipe[2] = {-1, -1};
  if (::pipe(readyPipe) != 0) {
    return;
  }
  ::fcntl(readyPipe[0], F_SETFD, FD_CLOEXEC);

  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.remove(QStringLiteral("LD_PRELOAD"));
  env.remove(QStringLiteral("DESKTOP_FILE_HINT"));
  env.remove(QStringLiteral("MORPH_WINDOW_SLOT"));
  env.remove(QStringLiteral("APP_ID"));
  env.remove(QStringLiteral("APP_DESKTOP_FILE_PATH"));
  env.remove(QStringLiteral("LOMIRI_APP_LAUNCH_ARCH"));
  env.remove(QStringLiteral("QTWEBENGINE_REMOTE_DEBUGGING"));
  if (!env.contains(QStringLiteral("QT_QPA_PLATFORM"))) {
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("wayland"));
  }

  const QStringList envList = env.toStringList();
  QList<QByteArray> rawEnv;
  rawEnv.reserve(envList.size() + 1);
  QList<char *> envp;
  envp.reserve(envList.size() + 1);
  for (const QString &entry : envList) {
    rawEnv.append(entry.toUtf8());
    envp.append(rawEnv.last().data());
  }
  envp.append(nullptr);

  const QByteArray binUtf8 = binPath.toUtf8();
  const QByteArray procName = QByteArrayLiteral("morph-clipboard");
  const QByteArray flagUtf8 = QByteArrayLiteral("--clipboard-holder");
  const QByteArray snapPathUtf8 = clipboardSnapshotFilePath().toUtf8();
  const QByteArray fdStrUtf8 = QByteArray::number(readyPipe[1]);
  char *argv[] = {const_cast<char *>(procName.constData()),
                  const_cast<char *>(flagUtf8.constData()),
                  const_cast<char *>(snapPathUtf8.constData()),
                  const_cast<char *>(fdStrUtf8.constData()), nullptr};

  const pid_t pid = ::fork();
  if (pid < 0) {
    ::close(readyPipe[0]);
    ::close(readyPipe[1]);
    return;
  }
  if (pid == 0) {
    ::close(readyPipe[0]);
    ::setsid();
    const pid_t grand = ::fork();
    if (grand > 0) {
      ::_exit(0);
    }
    ::prctl(PR_SET_NAME, "morph-clipboard", 0, 0, 0);
    const int devNull = ::open("/dev/null", O_RDWR);
    if (devNull >= 0) {
      ::dup2(devNull, STDIN_FILENO);
      ::dup2(devNull, STDOUT_FILENO);
      ::dup2(devNull, STDERR_FILENO);
      if (devNull > STDERR_FILENO && devNull != readyPipe[1]) {
        ::close(devNull);
      }
    }
    const long maxFd = ::sysconf(_SC_OPEN_MAX);
    const int limitFd =
        (maxFd > 0 && maxFd < 4096) ? static_cast<int>(maxFd) : 1024;
    for (int fd = 3; fd < limitFd; ++fd) {
      if (fd != readyPipe[1]) {
        ::close(fd);
      }
    }
    ::execve(binUtf8.constData(), argv, envp.data());
    ::_exit(127);
  }

  ::close(readyPipe[1]);
  while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
  }

  struct pollfd pfd;
  pfd.fd = readyPipe[0];
  pfd.events = POLLIN | POLLHUP;
  pfd.revents = 0;
  int pollRc = 0;
  do {
    pollRc = ::poll(&pfd, 1, 400);
  } while (pollRc < 0 && errno == EINTR);
  if (pollRc > 0 && (pfd.revents & POLLIN)) {
    char ack = 0;
    (void)::read(readyPipe[0], &ack, 1);
  }
  ::close(readyPipe[0]);
#endif
}

int runClipboardHolderProcess(int argc, char **argv) {
#ifdef Q_OS_LINUX
  ::prctl(PR_SET_NAME, "morph-clipboard", 0, 0, 0);
#endif
  qunsetenv("DESKTOP_FILE_HINT");
  qunsetenv("APP_ID");
  qunsetenv("APP_DESKTOP_FILE_PATH");
  qunsetenv("MORPH_WINDOW_SLOT");
  qunsetenv("LOMIRI_APP_LAUNCH_ARCH");
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
    qputenv("QT_QPA_PLATFORM", "wayland");
  }

  const QString snapshotPath =
      (argc >= 3) ? QString::fromLocal8Bit(argv[2]) : QString();
  const int readyWriteFd = (argc >= 4) ? QByteArray(argv[3]).toInt() : -1;

  auto signalReadyAndClose = [readyWriteFd]() {
    if (readyWriteFd >= 0) {
      const char ack = '1';
      (void)::write(readyWriteFd, &ack, 1);
      ::close(readyWriteFd);
    }
  };

  const QVariantMap payload = loadClipboardSnapshotFromDisk(snapshotPath);
  if (!isClipboardPayloadNonEmpty(payload)) {
    signalReadyAndClose();
    return 0;
  }

  QCoreApplication::setOrganizationName(QStringLiteral("morph-browser"));
  QCoreApplication::setApplicationName(QStringLiteral("morph-clipboard"));
  QGuiApplication app(argc, argv);

  if (!applyClipboardPayload(payload)) {
    signalReadyAndClose();
    return 0;
  }

  QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
  QGuiApplication::sync();

  const qint64 myPid = QCoreApplication::applicationPid();
  const qint64 snapTs =
      payload.value(QStringLiteral("timestampMs")).toLongLong();
  {
    QSaveFile sf(clipboardHolderStateFilePath());
    if (sf.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
      sf.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
      QJsonObject st;
      st.insert(QStringLiteral("pid"), myPid);
      st.insert(QStringLiteral("timestampMs"), snapTs);
      sf.write(QJsonDocument(st).toJson(QJsonDocument::Compact));
      sf.commit();
    }
  }

  signalReadyAndClose();

  QClipboard *cb = QGuiApplication::clipboard();
  const bool hasSelection =
      payload.contains(QStringLiteral("selectionText")) &&
      !payload.value(QStringLiteral("selectionText")).toString().isEmpty() &&
      cb && cb->supportsSelection();

  auto cleanupAndQuit = [&app, myPid, snapTs, snapshotPath]() {
    QFile f(clipboardHolderStateFilePath());
    if (f.open(QIODevice::ReadOnly)) {
      const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
      if (obj.value(QStringLiteral("pid")).toVariant().toLongLong() == myPid) {
        f.close();
        QFile::remove(clipboardHolderStateFilePath());
      }
    }
    const QVariantMap diskSnap = loadClipboardSnapshotFromDisk(snapshotPath);
    if (diskSnap.value(QStringLiteral("timestampMs")).toLongLong() == snapTs) {
      QFile::remove(snapshotPath.isEmpty() ? clipboardSnapshotFilePath()
                                           : snapshotPath);
    }
    app.quit();
  };

  QObject::connect(cb, &QClipboard::changed, &app,
                   [cb, hasSelection, cleanupAndQuit](QClipboard::Mode) {
                     if (s_applyingInternalClipboard || !cb) {
                       return;
                     }
                     const bool stillOwnsClip = cb->ownsClipboard();
                     const bool stillOwnsSel =
                         hasSelection && cb->ownsSelection();
                     if (!stillOwnsClip && !stillOwnsSel) {
                       cleanupAndQuit();
                     }
                   });

  return app.exec();
}

} // namespace Morph
