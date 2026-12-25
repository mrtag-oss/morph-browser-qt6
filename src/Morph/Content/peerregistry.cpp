#include "peerregistry.h"

#include "../../app/child-environment.h"
#include "../../app/desktop-app-utils.h"
#include "contenticonprovider.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>
#include <QSet>
#include <QStandardPaths>
#include <QUrlQuery>

namespace {

constexpr qint64 kDesktopCacheTtlMs = 5000;

QString resolveSelfBrowserIcon() {
  const QString morphDir = qEnvironmentVariable("MORPH_BROWSER_DIR");
  QStringList candidates;
  if (!morphDir.isEmpty()) {
    candidates.append(QDir(morphDir).filePath(QStringLiteral("morph-browser.svg")));
  }
  const QString appDir = QCoreApplication::applicationDirPath();
  if (!appDir.isEmpty()) {
    candidates.append(QDir(appDir + QStringLiteral("/../share/morph-browser"))
                          .filePath(QStringLiteral("morph-browser.svg")));
    candidates.append(QDir(appDir).filePath(QStringLiteral("morph-browser.svg")));
  }
  candidates.append(QStringLiteral("/usr/share/morph-browser/morph-browser.svg"));
  candidates.append(QStringLiteral("/usr/local/share/morph-browser/morph-browser.svg"));
  for (const QString &path : candidates) {
    if (QFileInfo::exists(path)) {
      return QFileInfo(path).absoluteFilePath();
    }
  }
  return QStringLiteral("morph-browser");
}

PeerRegistry::PeerInfo makeSelfBrowserPeer(const QList<PeerRegistry::PeerInfo> &desktopApps) {
  for (const PeerRegistry::PeerInfo &app : desktopApps) {
    if (Morph::isSelfDesktopId(app.id)) {
      PeerRegistry::PeerInfo self = app;
      self.id = QStringLiteral("__morph_browser__");
      if (self.name.isEmpty()) {
        self.name = QStringLiteral("Morph Browser");
      }
      if (self.iconName.isEmpty() || !QFileInfo::exists(self.iconName)) {
        self.iconName = resolveSelfBrowserIcon();
      }
      return self;
    }
  }
  PeerRegistry::PeerInfo self;
  self.id = QStringLiteral("__morph_browser__");
  self.name = QStringLiteral("Morph Browser");
  self.iconName = resolveSelfBrowserIcon();
  const QString exePath = QCoreApplication::applicationFilePath();
  if (!exePath.isEmpty()) {
    self.execLine = QStringLiteral("\"%1\" %u").arg(exePath);
  }
  self.mimeTypes = {
      QStringLiteral("text/html"),
      QStringLiteral("application/xhtml+xml"),
      QStringLiteral("application/x-mimearchive"),
      QStringLiteral("multipart/related"),
      QStringLiteral("text/xml"),
      QStringLiteral("application/xml"),
      QStringLiteral("application/pdf"),
      QStringLiteral("text/plain"),
      QStringLiteral("image/"),
      QStringLiteral("audio/"),
      QStringLiteral("video/")
  };
  self.kind = PeerRegistry::SourceKind::DesktopApp;
  return self;
}

bool isMimeViewableInMorphBrowser(const QString &normalizedMime, ContentType::Type type) {
  if (!normalizedMime.isEmpty()) {
    if (normalizedMime == QLatin1String("text/html") ||
        normalizedMime == QLatin1String("application/xhtml+xml") ||
        normalizedMime == QLatin1String("application/x-mimearchive") ||
        normalizedMime == QLatin1String("multipart/related") ||
        normalizedMime == QLatin1String("message/rfc822") ||
        normalizedMime == QLatin1String("text/xml") ||
        normalizedMime == QLatin1String("application/xml") ||
        normalizedMime == QLatin1String("application/pdf") ||
        normalizedMime == QLatin1String("application/x-pdf") ||
        normalizedMime == QLatin1String("application/vnd.pdf") ||
        normalizedMime == QLatin1String("text/plain") ||
        normalizedMime.startsWith(QLatin1String("image/")) ||
        normalizedMime.startsWith(QLatin1String("audio/")) ||
        normalizedMime.startsWith(QLatin1String("video/"))) {
      return true;
    }
    return false;
  }
  return type == ContentType::Documents ||
         type == ContentType::Pictures ||
         type == ContentType::Music ||
         type == ContentType::Videos ||
         type == ContentType::Links ||
         type == ContentType::Text;
}

QStringList wantedDestinationMimesForExplicitMime(const QString &normalizedMime) {
  if (normalizedMime.isEmpty()) {
    return {};
  }
  if (normalizedMime == QLatin1String("application/x-mimearchive") ||
      normalizedMime == QLatin1String("multipart/related") ||
      normalizedMime == QLatin1String("message/rfc822")) {
    return {
        QStringLiteral("application/x-mimearchive"),
        QStringLiteral("multipart/related"),
        QStringLiteral("text/html"),
        QStringLiteral("application/xhtml+xml")
    };
  }
  if (normalizedMime == QLatin1String("text/html") ||
      normalizedMime == QLatin1String("application/xhtml+xml")) {
    return {
        QStringLiteral("text/html"),
        QStringLiteral("application/xhtml+xml")
    };
  }
  return { normalizedMime };
}

} // namespace

PeerRegistry &PeerRegistry::instance() {
  static PeerRegistry s_instance;
  return s_instance;
}

QList<PeerRegistry::PeerInfo> PeerRegistry::loadDesktopApps() {
  const qint64 now = QDateTime::currentMSecsSinceEpoch();
  if (!m_cachedApps.isEmpty() &&
      (now - m_cacheTimestampMs) < kDesktopCacheTtlMs) {
    return m_cachedApps;
  }

  QList<PeerInfo> apps;
  QSet<QString> seenAppKeys;
  const QList<Morph::DesktopAppEntry> entries =
      Morph::loadDesktopEntries(false);
  for (const Morph::DesktopAppEntry &entry : entries) {
    const QString appKey = Morph::normalizedDesktopDedupeKey(entry.id);
    if (seenAppKeys.contains(appKey)) {
      continue;
    }
    seenAppKeys.insert(appKey);

    PeerInfo peer;
    peer.id = entry.id;
    peer.name = entry.name;
    peer.iconName = entry.iconName;
    peer.desktopFile = entry.desktopFile;
    peer.execLine = entry.execLine;
    peer.mimeTypes = entry.mimeTypes;
    peer.kind = SourceKind::DesktopApp;
    apps.append(peer);
    ContentIconProvider::instance()->registerPeerIcon(peer.id, peer.iconData,
                                                      peer.iconName);
  }

  m_cachedApps = apps;
  m_cacheTimestampMs = now;
  return m_cachedApps;
}

PeerRegistry::PeerInfo
PeerRegistry::findMatchingDesktopApp(const QString &peerId,
                                     const QList<PeerInfo> &apps) const {
  const QString target = Morph::normalizedDesktopDedupeKey(peerId);
  for (const PeerInfo &app : apps) {
    if (app.id == peerId ||
        Morph::normalizedDesktopDedupeKey(app.id) == target) {
      return app;
    }
  }
  return PeerInfo();
}

bool PeerRegistry::matchesMimeList(const QStringList &appMimes,
                                   const QStringList &wantedMimes) const {
  if (appMimes.isEmpty() || wantedMimes.isEmpty()) {
    return false;
  }
  for (const QString &wanted : wantedMimes) {
    for (const QString &appMime : appMimes) {
      if (wanted.endsWith(QLatin1Char('/')) ||
          wanted.endsWith(QLatin1Char('.'))) {
        if (appMime.startsWith(wanted)) {
          return true;
        }
      } else if (appMime == wanted) {
        return true;
      }
    }
  }
  return false;
}

QList<PeerRegistry::PeerInfo>
PeerRegistry::findPeers(ContentHandler::Handler handler,
                        ContentType::Type type,
                        const QString &explicitMimeType) {
  QList<PeerInfo> finalPeers;
  if (type == ContentType::Undefined) {
    return finalPeers;
  }

  const QString normalizedMime =
      explicitMimeType.section(QLatin1Char(';'), 0, 0).trimmed().toLower();
  const QList<PeerInfo> desktopApps = loadDesktopApps();

  QSet<QString> seenKeys;

  auto appendUnique = [&](const PeerInfo &peer) {
    const QString key = peer.id.startsWith(QStringLiteral("__"))
                            ? peer.id
                            : Morph::normalizedDesktopDedupeKey(peer.id);
    if (key.isEmpty() || seenKeys.contains(key)) {
      return;
    }
    seenKeys.insert(key);
    ContentIconProvider::instance()->registerPeerIcon(peer.id, peer.iconData,
                                                      peer.iconName);
    finalPeers.append(peer);
  };

  if (handler == ContentHandler::Source) {
    PeerInfo filePicker;
    filePicker.id = QStringLiteral("__filepicker__");
    filePicker.name = QCoreApplication::translate("ContentPeerPicker", "Files");
    filePicker.iconName = QStringLiteral("folder");
    filePicker.kind = SourceKind::BuiltinFilePicker;
    appendUnique(filePicker);
  }

  if (handler == ContentHandler::Destination &&
      isMimeViewableInMorphBrowser(normalizedMime, type)) {
    appendUnique(makeSelfBrowserPeer(desktopApps));
  }

  if (handler == ContentHandler::Share ||
      handler == ContentHandler::Destination) {
    const QStringList specificMimes =
        (handler == ContentHandler::Destination)
            ? wantedDestinationMimesForExplicitMime(normalizedMime)
            : QStringList();
    const QStringList fallbackMimes =
        (handler == ContentHandler::Share)
            ? ContentType::mimeTypesForShare(type)
            : ContentType::mimeTypesForDestination(type);

    bool matchedSpecific = false;
    if (!specificMimes.isEmpty()) {
      for (const PeerInfo &app : desktopApps) {
        if (Morph::isSelfDesktopId(app.id)) {
          continue;
        }
        if (matchesMimeList(app.mimeTypes, specificMimes)) {
          appendUnique(app);
          matchedSpecific = true;
        }
      }
    }

    if (specificMimes.isEmpty() || !matchedSpecific) {
      for (const PeerInfo &app : desktopApps) {
        if (Morph::isSelfDesktopId(app.id)) {
          continue;
        }
        if (matchesMimeList(app.mimeTypes, fallbackMimes)) {
          appendUnique(app);
        }
      }
    }
  }

  if (handler == ContentHandler::Share &&
      (type == ContentType::Links || type == ContentType::Text ||
       type == ContentType::All)) {
    PeerInfo clipboardPeer;
    clipboardPeer.id = QStringLiteral("__clipboard__");
    clipboardPeer.name =
        (type == ContentType::Links)
            ? QCoreApplication::translate("ContentPeerPicker", "Copy Link")
            : QCoreApplication::translate("ContentPeerPicker", "Copy Text");
    clipboardPeer.iconName =
        (type == ContentType::Links)
            ? QStringLiteral("morph-copy-link")
            : QStringLiteral("morph-copy-text");
    clipboardPeer.kind = SourceKind::BuiltinClipboard;
    appendUnique(clipboardPeer);
  }

  return finalPeers;
}

PeerRegistry::PeerInfo
PeerRegistry::peerForId(const QString &appId, ContentHandler::Handler handler) {
  Q_UNUSED(handler)
  if (appId.isEmpty()) {
    return PeerInfo();
  }
  if (appId == QLatin1String("__clipboard__")) {
    PeerInfo p;
    p.id = appId;
    p.name = QCoreApplication::translate("ContentPeerPicker", "Copy Link");
    p.iconName = QStringLiteral("morph-copy-link");
    p.kind = SourceKind::BuiltinClipboard;
    ContentIconProvider::instance()->registerPeerIcon(p.id, p.iconData, p.iconName);
    return p;
  }
  if (appId == QLatin1String("__filepicker__")) {
    PeerInfo p;
    p.id = appId;
    p.name = QCoreApplication::translate("ContentPeerPicker", "Files");
    p.iconName = QStringLiteral("folder");
    p.kind = SourceKind::BuiltinFilePicker;
    ContentIconProvider::instance()->registerPeerIcon(p.id, p.iconData, p.iconName);
    return p;
  }
  if (appId == QLatin1String("__morph_browser__")) {
    PeerInfo p = makeSelfBrowserPeer(loadDesktopApps());
    ContentIconProvider::instance()->registerPeerIcon(p.id, p.iconData, p.iconName);
    return p;
  }

  const QList<PeerInfo> apps = loadDesktopApps();
  const PeerInfo match = findMatchingDesktopApp(appId, apps);
  if (!match.id.isEmpty()) {
    return match;
  }

  PeerInfo fallback;
  fallback.id = appId;
  fallback.name = appId;
  return fallback;
}

QProcessEnvironment PeerRegistry::sanitizedChildEnvironment() const {
  return Morph::sanitizedChildEnvironment();
}

QString PeerRegistry::writeTempSharedText(const QString &text,
                                          const QString &suggestedName) const {
  const QString baseCache =
      QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
  const QString shareDir =
      (baseCache.isEmpty() ? QDir::tempPath() : baseCache) +
      QStringLiteral("/shared");
  QDir().mkpath(shareDir);

  QString baseName = suggestedName;
  if (baseName.isEmpty()) {
    baseName = QStringLiteral("shared-%1.txt")
                   .arg(QDateTime::currentMSecsSinceEpoch());
  } else if (!baseName.contains(QLatin1Char('.'))) {
    baseName += QStringLiteral(".txt");
  }
  const QString path =
      shareDir + QLatin1Char('/') + QFileInfo(baseName).fileName();
  QFile out(path);
  if (out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
    out.write(text.toUtf8());
    out.close();
    return path;
  }
  return QString();
}

QString PeerRegistry::buildMailtoUri(const QList<ItemPayload> &items,
                                     ContentType::Type type) const {
  QUrl mailtoUrl(QStringLiteral("mailto:"));
  QUrlQuery query;
  QStringList bodyParts;
  QString subject;

  for (const ItemPayload &item : items) {
    const QString urlStr = item.url.toString();
    if (type == ContentType::Links && !urlStr.isEmpty()) {
      if (!item.text.isEmpty() && item.text != urlStr && subject.isEmpty()) {
        subject = item.text;
      }
      bodyParts.append(urlStr);
    } else {
      if (!item.text.isEmpty()) {
        bodyParts.append(item.text);
      }
      if (!urlStr.isEmpty()) {
        bodyParts.append(urlStr);
      }
    }
  }

  if (!subject.isEmpty()) {
    query.addQueryItem(QStringLiteral("subject"), subject);
  }
  if (!bodyParts.isEmpty()) {
    query.addQueryItem(QStringLiteral("body"),
                       bodyParts.join(QLatin1Char('\n')));
  }
  mailtoUrl.setQuery(query);
  return mailtoUrl.toString(QUrl::FullyEncoded)
      .replace(QLatin1Char('+'), QStringLiteral("%20"));
}

QStringList PeerRegistry::buildExecArguments(const PeerInfo &peer,
                                             ContentHandler::Handler handler,
                                             ContentType::Type type,
                                             const QList<ItemPayload> &items,
                                             QString &programOut) const {
  const bool mailHandlerOnly =
      peer.mimeTypes.contains(QStringLiteral("x-scheme-handler/mailto")) &&
      !peer.mimeTypes.contains(QStringLiteral("x-scheme-handler/http")) &&
      !peer.mimeTypes.contains(QStringLiteral("x-scheme-handler/https")) &&
      (handler == ContentHandler::Share || type == ContentType::Links ||
       type == ContentType::Text);

  QStringList uriArgs;
  QStringList fileArgs;
  if (mailHandlerOnly && !items.isEmpty()) {
    const QString mailto = buildMailtoUri(items, type);
    uriArgs.append(mailto);
    fileArgs.append(mailto);
  } else {
    for (const ItemPayload &item : items) {
      if (item.url.isValid() && !item.url.isEmpty()) {
        uriArgs.append(item.url.toString());
        fileArgs.append(item.url.isLocalFile() ? item.url.toLocalFile()
                                               : item.url.toString());
      } else if (!item.text.isEmpty()) {
        const QString tempFile = writeTempSharedText(item.text, item.name);
        if (!tempFile.isEmpty()) {
          uriArgs.append(QUrl::fromLocalFile(tempFile).toString());
          fileArgs.append(tempFile);
        } else {
          uriArgs.append(item.text);
          fileArgs.append(item.text);
        }
      }
    }
  }

  return Morph::expandDesktopExecArgs(peer.execLine, peer.name,
                                      peer.desktopFile, uriArgs, fileArgs,
                                      programOut);
}

bool PeerRegistry::executePeerAction(const PeerInfo &peer,
                                     ContentHandler::Handler handler,
                                     ContentType::Type type,
                                     const QList<ItemPayload> &items) {
  if (peer.kind == SourceKind::BuiltinClipboard) {
    QStringList lines;
    for (const ItemPayload &item : items) {
      if (type == ContentType::Links && item.url.isValid() &&
          !item.url.isEmpty()) {
        lines.append(item.url.toString());
      } else if (!item.text.isEmpty()) {
        lines.append(item.text);
      } else if (item.url.isValid() && !item.url.isEmpty()) {
        lines.append(item.url.toString());
      }
    }
    const QString combined = lines.join(QLatin1Char('\n'));
    if (combined.isEmpty()) {
      return false;
    }
    if (QClipboard *clipboard = QGuiApplication::clipboard()) {
      clipboard->setText(combined, QClipboard::Clipboard);
      if (clipboard->supportsSelection()) {
        clipboard->setText(combined, QClipboard::Selection);
      }
      return true;
    }
    return false;
  }

  if (peer.kind == SourceKind::DesktopApp || !peer.execLine.isEmpty()) {
    QString program;
    const QStringList args =
        buildExecArguments(peer, handler, type, items, program);
    if (program.isEmpty()) {
      return false;
    }
    QProcess proc;
    proc.setProgram(program);
    proc.setArguments(args);
    proc.setWorkingDirectory(QDir::homePath());
    proc.setProcessEnvironment(sanitizedChildEnvironment());
    return proc.startDetached();
  }

  return false;
}
