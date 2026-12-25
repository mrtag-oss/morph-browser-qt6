/*
 * Copyright 2014-2015 Canonical Ltd.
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

// local
#include "searchengine.h"
#include "../shared-sync-utils.h"

// Qt
#include <QtCore/QBuffer>
#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QHash>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QLockFile>
#include <QtCore/QPointer>
#include <QtCore/QRegularExpression>
#include <QtCore/QSaveFile>
#include <QtCore/QSet>
#include <QtCore/QSettings>
#include <QtCore/QTimer>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtCore/QXmlStreamReader>
#include <QtCore/QXmlStreamWriter>

#include <atomic>

namespace {

QString sanitizeExplicitFilename(const QString &raw) {
  QString cleaned = raw.trimmed();
  if (cleaned.endsWith(QLatin1String(".xml"), Qt::CaseInsensitive)) {
    cleaned.chop(4);
  }
  static const QRegularExpression kSafeNameRe(
      QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]*$"));
  if (cleaned.isEmpty() || cleaned.contains(QLatin1String("..")) ||
      !kSafeNameRe.match(cleaned).hasMatch()) {
    return QString();
  }
  return cleaned;
}

QString transliterateCyrillicToAscii(const QString &input) {
  static const QHash<QChar, QString> kMap = {
      {QChar(0x0430), QStringLiteral("a")},
      {QChar(0x0431), QStringLiteral("b")},
      {QChar(0x0432), QStringLiteral("v")},
      {QChar(0x0433), QStringLiteral("g")},
      {QChar(0x0434), QStringLiteral("d")},
      {QChar(0x0435), QStringLiteral("e")},
      {QChar(0x0451), QStringLiteral("e")},
      {QChar(0x0436), QStringLiteral("zh")},
      {QChar(0x0437), QStringLiteral("z")},
      {QChar(0x0438), QStringLiteral("i")},
      {QChar(0x0439), QStringLiteral("y")},
      {QChar(0x043A), QStringLiteral("k")},
      {QChar(0x043B), QStringLiteral("l")},
      {QChar(0x043C), QStringLiteral("m")},
      {QChar(0x043D), QStringLiteral("n")},
      {QChar(0x043E), QStringLiteral("o")},
      {QChar(0x043F), QStringLiteral("p")},
      {QChar(0x0440), QStringLiteral("r")},
      {QChar(0x0441), QStringLiteral("s")},
      {QChar(0x0442), QStringLiteral("t")},
      {QChar(0x0443), QStringLiteral("u")},
      {QChar(0x0444), QStringLiteral("f")},
      {QChar(0x0445), QStringLiteral("h")},
      {QChar(0x0446), QStringLiteral("ts")},
      {QChar(0x0447), QStringLiteral("ch")},
      {QChar(0x0448), QStringLiteral("sh")},
      {QChar(0x0449), QStringLiteral("sch")},
      {QChar(0x044A), QString()},
      {QChar(0x044B), QStringLiteral("y")},
      {QChar(0x044C), QString()},
      {QChar(0x044D), QStringLiteral("e")},
      {QChar(0x044E), QStringLiteral("yu")},
      {QChar(0x044F), QStringLiteral("ya")},
  };
  QString out;
  out.reserve(input.size());
  for (const QChar ch : input.toLower()) {
    const auto it = kMap.constFind(ch);
    if (it != kMap.constEnd()) {
      out += it.value();
    } else {
      out += ch;
    }
  }
  return out;
}

bool isValidSearchTemplateUrl(const QString &normalizedUrl) {
  if (normalizedUrl.isEmpty() || normalizedUrl.contains(QLatin1Char(' ')) ||
      normalizedUrl.contains(QLatin1Char('\n')) ||
      normalizedUrl.contains(QLatin1Char('\r'))) {
    return false;
  }
  QString probe = normalizedUrl;
  probe.replace(QStringLiteral("{searchTerms}"), QStringLiteral("query"));
  const QUrl url(probe);
  const QString scheme = url.scheme().toLower();
  return url.isValid() &&
         (scheme == QLatin1String("http") ||
          scheme == QLatin1String("https")) &&
         !url.host().isEmpty();
}

} // namespace

struct SearchEngineSyncHub {
  enum Kind { Catalog, Config, Suggestions };

  struct ChannelEntry {
    Morph::PeerNotifyChannel *channel = nullptr;
    int refs = 0;
  };

  QPointer<QFileSystemWatcher> watcher;
  QHash<QString, int> pathRefs;
  QHash<QString, ChannelEntry> channels;
  QList<SearchEngine *> instances;

  static SearchEngineSyncHub &instance() {
    static SearchEngineSyncHub hub;
    return hub;
  }

  static QString kindPrefix(Kind kind) {
    switch (kind) {
    case Catalog:
      return QStringLiteral("se-cat-");
    case Config:
      return QStringLiteral("se-cfg-");
    case Suggestions:
      return QStringLiteral("se-sug-");
    }
    return QStringLiteral("se-");
  }

  static QString canonicalDir(const QString &dirPath) {
    if (dirPath.isEmpty()) {
      return QString();
    }
    const QString canon = QFileInfo(dirPath).canonicalFilePath();
    return canon.isEmpty() ? QDir::cleanPath(QFileInfo(dirPath).absoluteFilePath()) : canon;
  }

  void ensureWatcher() {
    if (watcher) {
      return;
    }
    watcher = new QFileSystemWatcher(QCoreApplication::instance());
    QObject::connect(watcher.data(), &QFileSystemWatcher::directoryChanged,
                     watcher.data(), [this](const QString &path) {
                       dispatchPathChange(path);
                     });
    QObject::connect(watcher.data(), &QFileSystemWatcher::fileChanged,
                     watcher.data(), [this](const QString &path) {
                       dispatchPathChange(path);
                     });
  }

  void updatePaths(QStringList &current, const QStringList &desired) {
    if (current == desired) {
      return;
    }
    QStringList toRemove;
    for (const QString &p : current) {
      if (!desired.contains(p)) {
        toRemove.append(p);
      }
    }
    QStringList toAdd;
    for (const QString &p : desired) {
      if (!current.contains(p)) {
        toAdd.append(p);
      }
    }
    current = desired;

    for (const QString &p : toRemove) {
      auto it = pathRefs.find(p);
      if (it != pathRefs.end()) {
        if (--(it.value()) <= 0) {
          pathRefs.erase(it);
          if (watcher) {
            watcher->removePath(p);
          }
        }
      }
    }
    if (!toAdd.isEmpty()) {
      ensureWatcher();
      for (const QString &p : toAdd) {
        int &cnt = pathRefs[p];
        if (cnt == 0 && watcher) {
          watcher->addPath(p);
        }
        ++cnt;
      }
    }
  }

  void updateChannel(Kind kind, QString &currentDir, const QString &rawDir) {
    const QString nextDir = canonicalDir(rawDir);
    if (currentDir == nextDir) {
      return;
    }
    const QString prefix = kindPrefix(kind);
    if (!currentDir.isEmpty()) {
      const QString oldKey = prefix + QLatin1Char('|') + currentDir;
      auto it = channels.find(oldKey);
      if (it != channels.end()) {
        if (--(it->refs) <= 0) {
          if (it->channel) {
            it->channel->stop();
            delete it->channel;
          }
          channels.erase(it);
        }
      }
    }
    currentDir = nextDir;
    if (!currentDir.isEmpty()) {
      const QString newKey = prefix + QLatin1Char('|') + currentDir;
      ChannelEntry &entry = channels[newKey];
      if (entry.refs == 0) {
        auto *ch = new Morph::PeerNotifyChannel(QCoreApplication::instance());
        static std::atomic<quint64> s_seq{0};
        const QString tag = QStringLiteral("%1-%2")
                                .arg(QCoreApplication::applicationPid())
                                .arg(++s_seq);
        const QString dirCopy = currentDir;
        QObject::connect(ch, &Morph::PeerNotifyChannel::notificationReceived,
                         ch, [this, kind, dirCopy]() {
                           dispatchKindChange(kind, dirCopy, nullptr);
                         });
        ch->startWithTag(Morph::sharedRuntimeSocketDir(currentDir), prefix, tag,
                         QByteArrayLiteral("SYNC"));
        entry.channel = ch;
      }
      ++entry.refs;
    }
  }

  void notify(Kind kind, const QString &rawDir, SearchEngine *sender) {
    const QString dir = canonicalDir(rawDir);
    if (dir.isEmpty()) {
      return;
    }
    const QString key = kindPrefix(kind) + QLatin1Char('|') + dir;
    auto it = channels.find(key);
    if (it != channels.end() && it->channel) {
      it->channel->broadcast();
    } else {
      // Ephemeral broadcast if writer isn't watching this dir itself.
      auto *ephem = new Morph::PeerNotifyChannel(QCoreApplication::instance());
      static std::atomic<quint64> s_ephem{0};
      const QString tag = QStringLiteral("w-%1-%2")
                              .arg(QCoreApplication::applicationPid())
                              .arg(++s_ephem);
      if (ephem->startWithTag(Morph::sharedRuntimeSocketDir(dir),
                              kindPrefix(kind), tag,
                              QByteArrayLiteral("SYNC"))) {
        ephem->broadcast();
      }
      QTimer::singleShot(500, ephem, [ephem]() {
        ephem->stop();
        ephem->deleteLater();
      });
    }
    dispatchKindChange(kind, dir, sender);
  }

  void dispatchPathChange(const QString &path);
  void dispatchKindChange(Kind kind, const QString &dir, SearchEngine *skip);
};

void SearchEngineSyncHub::dispatchPathChange(const QString &path) {
  QList<QPointer<SearchEngine>> snapshot;
  snapshot.reserve(instances.size());
  for (SearchEngine *se : std::as_const(instances)) {
    snapshot.append(se);
  }
  for (const QPointer<SearchEngine> &se : std::as_const(snapshot)) {
    if (!se) {
      continue;
    }
    if (se->m_watchedCatalogPaths.contains(path)) {
      se->updateWatcherPaths();
      se->locateAndParseDescription();
      Q_EMIT se->catalogChanged();
    }
    if (se->m_watchActiveConfig && se->m_watchedConfigPaths.contains(path)) {
      se->syncActiveConfig();
    }
    if (se->m_watchSuggestions && se->m_watchedSuggestionPaths.contains(path)) {
      se->reloadSuggestions();
    }
  }
}

void SearchEngineSyncHub::dispatchKindChange(Kind kind, const QString &dir,
                                             SearchEngine *skip) {
  QList<QPointer<SearchEngine>> snapshot;
  snapshot.reserve(instances.size());
  for (SearchEngine *se : std::as_const(instances)) {
    if (se && se != skip) {
      snapshot.append(se);
    }
  }
  for (const QPointer<SearchEngine> &se : std::as_const(snapshot)) {
    if (!se) {
      continue;
    }
    if (kind == Catalog && se->m_catalogChannelDir == dir) {
      se->updateWatcherPaths();
      se->locateAndParseDescription();
      Q_EMIT se->catalogChanged();
    } else if (kind == Config && se->m_watchActiveConfig &&
               se->m_configChannelDir == dir) {
      se->syncActiveConfig();
    } else if (kind == Suggestions && se->m_watchSuggestions &&
               se->m_suggestionsChannelDir == dir) {
      se->reloadSuggestions();
    }
  }
}

SearchEngine::SearchEngine(QObject *parent) : QObject(parent) {
  SearchEngineSyncHub::instance().instances.append(this);
}

SearchEngine::~SearchEngine() {
  auto &hub = SearchEngineSyncHub::instance();
  hub.instances.removeAll(this);
  hub.updatePaths(m_watchedCatalogPaths, {});
  hub.updatePaths(m_watchedConfigPaths, {});
  hub.updatePaths(m_watchedSuggestionPaths, {});
  hub.updateChannel(SearchEngineSyncHub::Catalog, m_catalogChannelDir, QString());
  hub.updateChannel(SearchEngineSyncHub::Config, m_configChannelDir, QString());
  hub.updateChannel(SearchEngineSyncHub::Suggestions, m_suggestionsChannelDir, QString());
}

const QStringList &SearchEngine::searchPaths() const { return m_searchPaths; }

void SearchEngine::setSearchPaths(const QStringList &searchPaths) {
  if (searchPaths != m_searchPaths) {
    m_searchPaths = searchPaths;
    Q_EMIT searchPathsChanged();
    updateWatcherPaths();
    locateAndParseDescription();
    if (m_watchSuggestions) {
      updateSuggestionsWatcherPaths();
      reloadSuggestions();
    }
  }
}

const QString &SearchEngine::filename() const { return m_filename; }

void SearchEngine::setFilename(const QString &filename) {
  if (filename != m_filename) {
    m_filename = filename;
    Q_EMIT filenameChanged();
    locateAndParseDescription();
  }
}

const QString &SearchEngine::name() const { return m_name; }

const QString &SearchEngine::description() const { return m_description; }

const QString &SearchEngine::urlTemplate() const { return m_template; }

const QString &SearchEngine::suggestionsUrlTemplate() const {
  return m_suggestionsTemplate;
}

bool SearchEngine::isValid() const {
  return !m_searchPaths.isEmpty() && !m_filename.isEmpty() &&
         !m_name.isEmpty() && !m_template.isEmpty();
}

bool SearchEngine::isUserDefined() const { return m_userDefined; }

bool SearchEngine::isBuiltIn() const { return m_builtIn; }

void SearchEngine::reload() {
  updateWatcherPaths();
  locateAndParseDescription();
}

QStringList SearchEngine::listEngineFilenames() const {
  QSet<QString> seen;
  QStringList names;
  for (const QString &dirPath : m_searchPaths) {
    QDir dir(dirPath);
    if (!dir.exists()) {
      continue;
    }
    const QStringList xmlFiles = dir.entryList(
        {QStringLiteral("*.xml")}, QDir::Files | QDir::Readable, QDir::Name);
    for (const QString &fileName : xmlFiles) {
      QString baseName = fileName;
      if (baseName.endsWith(QLatin1String(".xml"), Qt::CaseInsensitive)) {
        baseName.chop(4);
      }
      if (!baseName.isEmpty() && !seen.contains(baseName)) {
        seen.insert(baseName);
        names.append(baseName);
      }
    }
  }
  names.sort(Qt::CaseSensitive);
  return names;
}

QString SearchEngine::normalizeTemplateUrl(const QString &rawUrl) const {
  QString trimmed = rawUrl.trimmed();
  if (!trimmed.contains(QStringLiteral("{searchTerms}")) &&
      trimmed.contains(QStringLiteral("%s"), Qt::CaseInsensitive)) {
    static const QRegularExpression kPercentSRe(
        QStringLiteral("%s"), QRegularExpression::CaseInsensitiveOption);
    trimmed.replace(kPercentSRe, QStringLiteral("{searchTerms}"));
  }
  return trimmed;
}

QString
SearchEngine::validateEngineInput(const QString &name,
                                  const QString &urlTemplate,
                                  const QString &suggestionsTemplate) const {
  if (name.trimmed().isEmpty()) {
    return QStringLiteral("empty_name");
  }

  const QString normalizedUrl = normalizeTemplateUrl(urlTemplate);
  if (!isValidSearchTemplateUrl(normalizedUrl)) {
    return QStringLiteral("invalid_url");
  }
  if (!normalizedUrl.contains(QStringLiteral("{searchTerms}"))) {
    return QStringLiteral("missing_placeholder");
  }

  const QString trimmedSuggestions = suggestionsTemplate.trimmed();
  if (!trimmedSuggestions.isEmpty()) {
    const QString normalizedSuggestions =
        normalizeTemplateUrl(trimmedSuggestions);
    if (!isValidSearchTemplateUrl(normalizedSuggestions)) {
      return QStringLiteral("invalid_suggestions_url");
    }
    if (!normalizedSuggestions.contains(QStringLiteral("{searchTerms}"))) {
      return QStringLiteral("missing_suggestions_placeholder");
    }
  }

  return QString();
}

QString SearchEngine::generateUniqueFilename(const QString &name) const {
  QString base = transliterateCyrillicToAscii(name);
  base.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")),
               QStringLiteral("-"));
  base.remove(QRegularExpression(QStringLiteral("^-+|-+$")));
  if (base.isEmpty()) {
    base = QStringLiteral("custom");
  }

  auto existsAnywhere = [this](const QString &candidate) -> bool {
    const QString file = candidate + QStringLiteral(".xml");
    for (const QString &dirPath : m_searchPaths) {
      if (QDir(dirPath).exists(file)) {
        return true;
      }
    }
    return false;
  };

  if (!existsAnywhere(base)) {
    return base;
  }
  for (int suffix = 2; suffix < 10000; ++suffix) {
    const QString candidate = QStringLiteral("%1-%2").arg(base).arg(suffix);
    if (!existsAnywhere(candidate)) {
      return candidate;
    }
  }
  return QString();
}

bool SearchEngine::saveCustomEngine(const QString &filename,
                                    const QString &name,
                                    const QString &urlTemplate,
                                    const QString &suggestionsUrlTemplate,
                                    const QString &description) {
  if (m_searchPaths.isEmpty()) {
    return false;
  }
  const QString cleanName = sanitizeExplicitFilename(filename);
  if (cleanName.isEmpty()) {
    return false;
  }
  if (!validateEngineInput(name, urlTemplate, suggestionsUrlTemplate)
           .isEmpty()) {
    return false;
  }

  const QString targetDir = m_searchPaths.first();
  if (!QDir().mkpath(targetDir)) {
    return false;
  }

  const QString cleanTitle = name.trimmed();
  const QString cleanUrl = normalizeTemplateUrl(urlTemplate);
  const QString cleanSuggestions = normalizeTemplateUrl(suggestionsUrlTemplate);
  const QString cleanDescription =
      description.trimmed().isEmpty() ? cleanTitle : description.trimmed();

  const QString filePath =
      QDir(targetDir).filePath(cleanName + QStringLiteral(".xml"));
  QSaveFile out(filePath);
  if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
    return false;
  }

  QXmlStreamWriter xml(&out);
  xml.setAutoFormatting(true);
  xml.setAutoFormattingIndent(2);
  xml.writeStartElement(QStringLiteral("OpenSearchDescription"));
  xml.writeDefaultNamespace(
      QStringLiteral("http://a9.com/-/spec/opensearch/1.1/"));
  xml.writeTextElement(QStringLiteral("ShortName"), cleanTitle);
  xml.writeTextElement(QStringLiteral("Description"), cleanDescription);

  xml.writeEmptyElement(QStringLiteral("Url"));
  xml.writeAttribute(QStringLiteral("type"), QStringLiteral("text/html"));
  xml.writeAttribute(QStringLiteral("template"), cleanUrl);

  if (!cleanSuggestions.isEmpty()) {
    xml.writeEmptyElement(QStringLiteral("Url"));
    xml.writeAttribute(QStringLiteral("type"),
                       QStringLiteral("application/x-suggestions+json"));
    xml.writeAttribute(QStringLiteral("template"), cleanSuggestions);
  }

  xml.writeEndElement();
  if (!out.commit()) {
    return false;
  }

  updateWatcherPaths();
  locateAndParseDescription();
  Q_EMIT catalogChanged();
  SearchEngineSyncHub::instance().notify(SearchEngineSyncHub::Catalog,
                                         m_searchPaths.first(), this);
  return true;
}

bool SearchEngine::removeCustomEngine(const QString &filename) {
  if (m_searchPaths.isEmpty()) {
    return false;
  }
  const QString cleanName = sanitizeExplicitFilename(filename);
  if (cleanName.isEmpty()) {
    return false;
  }

  const QString filePath =
      QDir(m_searchPaths.first()).filePath(cleanName + QStringLiteral(".xml"));
  if (!QFileInfo::exists(filePath)) {
    return false;
  }
  if (!QFile::remove(filePath)) {
    return false;
  }

  updateWatcherPaths();
  locateAndParseDescription();
  Q_EMIT catalogChanged();
  SearchEngineSyncHub::instance().notify(SearchEngineSyncHub::Catalog,
                                         m_searchPaths.first(), this);
  return true;
}

void SearchEngine::updateWatcherPaths() {
  QStringList desiredPaths;
  QString channelDir;
  for (int i = 0; i < m_searchPaths.size(); ++i) {
    const QString &path = m_searchPaths.at(i);
    if (path.isEmpty()) {
      continue;
    }
    const QFileInfo fi(path);
    if (i == 0) {
      channelDir = fi.absoluteFilePath();
    }
    if (fi.exists() && fi.isDir()) {
      desiredPaths.append(fi.absoluteFilePath());
    } else if (i == 0) {
      const QFileInfo parentInfo(fi.absolutePath());
      if (parentInfo.exists() && parentInfo.isDir()) {
        desiredPaths.append(parentInfo.absoluteFilePath());
      }
    }
  }
  if (!m_activeFilePath.isEmpty() && QFileInfo::exists(m_activeFilePath)) {
    desiredPaths.append(m_activeFilePath);
  }
  desiredPaths.removeDuplicates();

  auto &hub = SearchEngineSyncHub::instance();
  hub.updatePaths(m_watchedCatalogPaths, desiredPaths);
  hub.updateChannel(SearchEngineSyncHub::Catalog, m_catalogChannelDir, channelDir);
}

namespace {

bool parseOpenSearchXmlDevice(QIODevice *device, QString *nameOut,
                              QString *descriptionOut, QString *urlTemplateOut,
                              QString *suggestionsTemplateOut) {
  if (!device || !device->isReadable()) {
    return false;
  }
  QXmlStreamReader parser(device);
  while (!parser.atEnd()) {
    parser.readNext();
    if (!parser.isStartElement()) {
      continue;
    }
    const QStringView elem = parser.name();
    if (elem == QLatin1String("ShortName")) {
      if (nameOut) {
        *nameOut = parser.readElementText().trimmed();
      }
    } else if (elem == QLatin1String("Description")) {
      if (descriptionOut) {
        *descriptionOut = parser.readElementText().trimmed();
      }
    } else if (elem == QLatin1String("Url")) {
      const QStringView type = parser.attributes().value(QLatin1String("type"));
      if (type == QLatin1String("text/html")) {
        if (urlTemplateOut) {
          *urlTemplateOut = parser.attributes()
                                .value(QLatin1String("template"))
                                .toString()
                                .trimmed();
        }
      } else if (type == QLatin1String("application/x-suggestions+json")) {
        if (suggestionsTemplateOut) {
          *suggestionsTemplateOut = parser.attributes()
                                        .value(QLatin1String("template"))
                                        .toString()
                                        .trimmed();
        }
      }
    }
  }
  return !parser.hasError();
}

} // namespace

void SearchEngine::locateAndParseDescription() {
  QString filepath;
  bool nextUserDefined = false;
  bool nextBuiltIn = false;

  if (!m_filename.isEmpty() && !m_searchPaths.isEmpty()) {
    const QString xmlName = m_filename + QStringLiteral(".xml");
    for (int i = 0; i < m_searchPaths.size(); ++i) {
      QDir dir(m_searchPaths.at(i));
      if (dir.exists(xmlName)) {
        if (filepath.isEmpty()) {
          filepath = dir.filePath(xmlName);
        }
        if (i == 0) {
          nextUserDefined = true;
        } else {
          nextBuiltIn = true;
        }
      }
    }
  }

  m_activeFilePath = filepath;
  updateWatcherPaths();

  const bool oldUserDefined = m_userDefined;
  const bool oldBuiltIn = m_builtIn;
  m_userDefined = nextUserDefined;
  m_builtIn = nextBuiltIn;

  QString oldName = m_name;
  m_name.clear();
  QString oldDescription = m_description;
  m_description.clear();
  QString oldTemplate = m_template;
  m_template.clear();
  QString oldSuggestionsTemplate = m_suggestionsTemplate;
  m_suggestionsTemplate.clear();
  bool wasValid = !m_searchPaths.isEmpty() && !m_filename.isEmpty() &&
                  !oldName.isEmpty() && !oldTemplate.isEmpty();

  if (!filepath.isEmpty()) {
    QFile file(filepath);
    if (file.open(QIODevice::ReadOnly)) {
      parseOpenSearchXmlDevice(&file, &m_name, &m_description, &m_template,
                               &m_suggestionsTemplate);
    }
  }
  if (m_name != oldName) {
    Q_EMIT nameChanged();
  }
  if (m_description != oldDescription) {
    Q_EMIT descriptionChanged();
  }
  if (m_template != oldTemplate) {
    Q_EMIT urlTemplateChanged();
  }
  if (m_suggestionsTemplate != oldSuggestionsTemplate) {
    Q_EMIT suggestionsUrlTemplateChanged();
  }
  if (isValid() != wasValid) {
    Q_EMIT validChanged();
  }
  if (m_userDefined != oldUserDefined || m_builtIn != oldBuiltIn) {
    Q_EMIT customStateChanged();
  }
}

bool SearchEngine::watchActiveConfig() const { return m_watchActiveConfig; }

void SearchEngine::setWatchActiveConfig(bool watch) {
  if (m_watchActiveConfig == watch) {
    return;
  }
  m_watchActiveConfig = watch;
  if (m_watchActiveConfig) {
    syncActiveConfig();
  } else {
    auto &hub = SearchEngineSyncHub::instance();
    hub.updatePaths(m_watchedConfigPaths, {});
    hub.updateChannel(SearchEngineSyncHub::Config, m_configChannelDir, QString());
  }
  Q_EMIT watchActiveConfigChanged();
}

QString SearchEngine::activeEngine() const { return m_activeEngine; }

void SearchEngine::updateConfigWatcherPaths() {
  if (!m_watchActiveConfig) {
    return;
  }
  const QSettings settings;
  const QString configPath = settings.fileName();
  if (configPath.isEmpty()) {
    return;
  }
  const QString configDir = QFileInfo(configPath).absolutePath();
  QStringList desired;
  if (!configDir.isEmpty()) {
    QDir().mkpath(configDir);
    desired.append(configDir);
  }
  if (QFileInfo::exists(configPath)) {
    desired.append(configPath);
  }
  desired.removeDuplicates();
  auto &hub = SearchEngineSyncHub::instance();
  hub.updatePaths(m_watchedConfigPaths, desired);
  hub.updateChannel(SearchEngineSyncHub::Config, m_configChannelDir, configDir);
}

void SearchEngine::syncActiveConfig() {
  if (!m_watchActiveConfig) {
    return;
  }
  updateConfigWatcherPaths();
  QSettings settings;
  const QString configPath = settings.fileName();
  if (configPath.isEmpty()) {
    return;
  }
  QLockFile lock(configPath + QStringLiteral(".morphse.lock"));
  lock.setStaleLockTime(2000);
  lock.tryLock(300);
  settings.sync();
  const QString diskEngine =
      settings
          .value(QStringLiteral("searchEngine"), QStringLiteral("duckduckgo"))
          .toString()
          .trimmed();
  if (!diskEngine.isEmpty() && diskEngine != m_activeEngine) {
    m_activeEngine = diskEngine;
    Q_EMIT activeEngineChanged(m_activeEngine);
  }
}

void SearchEngine::publishActiveEngine(const QString &engine) {
  const QString trimmed = engine.trimmed();
  if (trimmed.isEmpty()) {
    return;
  }
  QSettings settings;
  const QString configPath = settings.fileName();
  if (!configPath.isEmpty()) {
    QDir().mkpath(QFileInfo(configPath).absolutePath());
    QLockFile lock(configPath + QStringLiteral(".morphse.lock"));
    lock.setStaleLockTime(2000);
    lock.tryLock(500);
    settings.setValue(QStringLiteral("searchEngine"), trimmed);
    settings.sync();
  }
  updateConfigWatcherPaths();
  if (trimmed != m_activeEngine) {
    m_activeEngine = trimmed;
    Q_EMIT activeEngineChanged(m_activeEngine);
  }
  if (!configPath.isEmpty()) {
    SearchEngineSyncHub::instance().notify(
        SearchEngineSyncHub::Config, QFileInfo(configPath).absolutePath(), this);
  }
}

namespace {

QString normalizedHostWithPort(const QUrl &url) {
  QString host = url.host().toLower();
  if (host.startsWith(QLatin1String("www.")) && host.size() > 4) {
    host.remove(0, 4);
  }
  if (host.isEmpty()) {
    return QString();
  }
  const int port = url.port(-1);
  const int defaultPort =
      (url.scheme().toLower() == QLatin1String("https")) ? 443 : 80;
  if (port > 0 && port != defaultPort) {
    return host + QLatin1Char(':') + QString::number(port);
  }
  return host;
}

QString normalizedEndpointPath(const QUrl &url) {
  QString p = url.path();
  while (p.size() > 1 && p.endsWith(QLatin1Char('/'))) {
    p.chop(1);
  }
  return p.isEmpty() ? QStringLiteral("/") : p;
}

QString normalizedEndpointKey(const QUrl &url) {
  const QString hostPort = normalizedHostWithPort(url);
  return hostPort.isEmpty()
             ? QString()
             : (hostPort + QLatin1Char('|') + normalizedEndpointPath(url));
}

QString placeholderQueryKey(const QString &urlTemplate) {
  const QUrl parsed = QUrl::fromUserInput(urlTemplate);
  if (!parsed.isValid()) {
    return QString();
  }
  const QList<QPair<QString, QString>> items =
      QUrlQuery(parsed).queryItems(QUrl::FullyDecoded);
  for (const auto &item : items) {
    if (item.second.contains(QStringLiteral("{searchTerms}"))) {
      return item.first;
    }
  }
  return QString();
}

bool isUtilityOrAuthPath(const QString &pathLower) {
  static const QStringList kBlocked = {
      QStringLiteral("/login"),  QStringLiteral("/signin"),
      QStringLiteral("/signup"), QStringLiteral("/auth"),
      QStringLiteral("/oauth"),  QStringLiteral("/callback"),
      QStringLiteral("/logout"), QStringLiteral("/redirect")};
  for (const QString &part : kBlocked) {
    if (pathLower.contains(part)) {
      return true;
    }
  }
  return false;
}

bool isEphemeralParam(const QString &keyLower, const QString &val) {
  if (val.isEmpty() || val.size() > 24 || keyLower.size() > 16) {
    return true;
  }
  static const QStringList kIgnoredKeys = {
      QStringLiteral("oq"),     QStringLiteral("gs_l"),
      QStringLiteral("gs_lcp"), QStringLiteral("gs_lcrp"),
      QStringLiteral("ei"),     QStringLiteral("ved"),
      QStringLiteral("uact"),   QStringLiteral("sclient"),
      QStringLiteral("source"), QStringLiteral("sourceid"),
      QStringLiteral("sxsrf"),  QStringLiteral("bih"),
      QStringLiteral("biw"),    QStringLiteral("dpr"),
      QStringLiteral("fbclid"), QStringLiteral("gclid"),
      QStringLiteral("yclid"),  QStringLiteral("mc_cid"),
      QStringLiteral("mc_eid"), QStringLiteral("sid"),
      QStringLiteral("token"),  QStringLiteral("nonce"),
      QStringLiteral("ts"),     QStringLiteral("t"),
      QStringLiteral("_")};
  if (keyLower.startsWith(QLatin1String("utm_")) ||
      kIgnoredKeys.contains(keyLower)) {
    return true;
  }
  return false;
}

bool isValidSearchQueryValue(const QString &keyLower, const QString &val,
                             bool fromHint) {
  const QString trimmed = val.trimmed();
  if (trimmed.isEmpty() || trimmed.size() > 120) {
    return false;
  }
  const QString lowerVal = trimmed.toLower();
  if (lowerVal.startsWith(QLatin1String("http://")) ||
      lowerVal.startsWith(QLatin1String("https://"))) {
    return false;
  }
  if (lowerVal == QLatin1String("true") || lowerVal == QLatin1String("false") ||
      lowerVal == QLatin1String("null") ||
      lowerVal == QLatin1String("undefined")) {
    return false;
  }
  if (!fromHint && keyLower == QLatin1String("s")) {
    static const QRegularExpression kDigitsOnly(QStringLiteral("^\\d+$"));
    if (trimmed.size() < 2 || kDigitsOnly.match(trimmed).hasMatch()) {
      return false;
    }
  }
  return true;
}

bool extractSearchCandidateInfo(const QUrl &url, const QString &hintUrlTemplate,
                                QString *keyOut, QString *templateOut,
                                QString *queryTermOut) {
  const QString scheme = url.scheme().toLower();
  if (scheme != QLatin1String("http") && scheme != QLatin1String("https")) {
    return false;
  }
  const QString hostPort = normalizedHostWithPort(url);
  if (hostPort.isEmpty()) {
    return false;
  }
  const QString pathLower = url.path().toLower();
  if (isUtilityOrAuthPath(pathLower)) {
    return false;
  }

  const QList<QPair<QString, QString>> items =
      QUrlQuery(url).queryItems(QUrl::FullyDecoded);
  if (items.isEmpty()) {
    return false;
  }

  QStringList candidateKeys;
  const QString hintKey = placeholderQueryKey(hintUrlTemplate);
  if (!hintKey.isEmpty()) {
    candidateKeys << hintKey.toLower();
  }
  static const QStringList kDefaultKeys = {
      QStringLiteral("q"),       QStringLiteral("query"),
      QStringLiteral("search"),  QStringLiteral("search_query"),
      QStringLiteral("text"),    QStringLiteral("wd"),
      QStringLiteral("p"),       QStringLiteral("s"),
      QStringLiteral("term"),    QStringLiteral("terms"),
      QStringLiteral("keyword"), QStringLiteral("keywords"),
      QStringLiteral("eingabe"), QStringLiteral("find")};
  for (const QString &k : kDefaultKeys) {
    if (!candidateKeys.contains(k)) {
      candidateKeys << k;
    }
  }

  QString matchedKey;
  QString matchedValue;
  bool fromHint = false;
  for (const QString &target : candidateKeys) {
    if (target == QLatin1String("p") && target != hintKey.toLower()) {
      const bool pathSuggestsSearch =
          pathLower.contains(QLatin1String("search")) ||
          pathLower.contains(QLatin1String("find")) ||
          pathLower.contains(QLatin1String("results")) ||
          hostPort.startsWith(QLatin1String("search.")) ||
          hostPort.contains(QLatin1String("yahoo."));
      if (!pathSuggestsSearch) {
        continue;
      }
    }
    for (const auto &pair : items) {
      if (pair.first.toLower() == target) {
        const bool hintMatched =
            (!hintKey.isEmpty() && target == hintKey.toLower());
        if (isValidSearchQueryValue(target, pair.second, hintMatched)) {
          matchedKey = pair.first;
          matchedValue = pair.second.trimmed();
          fromHint = hintMatched;
          break;
        }
      }
    }
    if (!matchedKey.isEmpty()) {
      break;
    }
  }
  if (matchedKey.isEmpty()) {
    return false;
  }

  const QString normPath = normalizedEndpointPath(url);
  *keyOut = hostPort + QLatin1Char('|') + normPath + QLatin1Char('|') +
            matchedKey.toLower();
  *queryTermOut = matchedValue;

  if (fromHint && !hintUrlTemplate.isEmpty()) {
    *templateOut = hintUrlTemplate;
    return true;
  }

  QString base = scheme + QStringLiteral("://") + url.host().toLower();
  const int port = url.port(-1);
  const int defPort = (scheme == QLatin1String("https")) ? 443 : 80;
  if (port > 0 && port != defPort) {
    base += QLatin1Char(':') + QString::number(port);
  }
  base += url.path().isEmpty() ? QStringLiteral("/") : url.path();

  QStringList queryParts;
  int contextKept = 0;
  for (const auto &pair : items) {
    if (pair.first.toLower() == matchedKey.toLower()) {
      continue;
    }
    if (contextKept >= 2 ||
        isEphemeralParam(pair.first.toLower(), pair.second)) {
      continue;
    }
    queryParts << QString::fromUtf8(QUrl::toPercentEncoding(pair.first)) +
                      QLatin1Char('=') +
                      QString::fromUtf8(QUrl::toPercentEncoding(pair.second));
    ++contextKept;
  }
  queryParts << QString::fromUtf8(QUrl::toPercentEncoding(matchedKey)) +
                    QStringLiteral("={searchTerms}");
  *templateOut = base + QLatin1Char('?') + queryParts.join(QLatin1Char('&'));
  return true;
}

QString deriveSuggestedEngineName(const QUrl &url, const QString &pageTitle,
                                  const QString &openSearchTitle,
                                  const QString &queryTerm,
                                  const QString &hintShortName) {
  if (!hintShortName.trimmed().isEmpty()) {
    return hintShortName.trimmed();
  }
  const QString cleanOs = openSearchTitle.trimmed();
  if (!cleanOs.isEmpty() && cleanOs.toLower() != QLatin1String("opensearch") &&
      cleanOs.toLower() != QLatin1String("search")) {
    return cleanOs;
  }

  QString host = url.host().toLower();
  if (host.startsWith(QLatin1String("www.")) && host.size() > 4) {
    host.remove(0, 4);
  }
  static const QRegularExpression kIpRe(
      QStringLiteral("^\\d+\\.\\d+\\.\\d+\\.\\d+$"));
  const bool isIp =
      kIpRe.match(host).hasMatch() || host == QLatin1String("localhost");

  QString stem;
  if (!isIp) {
    const QStringList parts = host.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    if (parts.size() >= 2) {
      stem = (parts.first() == QLatin1String("search") ||
              parts.first() == QLatin1String("find")) &&
                     parts.size() >= 3
                 ? parts.at(1)
                 : parts.at(qMax(0, parts.size() - 2));
    } else if (!parts.isEmpty()) {
      stem = parts.first();
    }
  }

  const QString trimmedTitle = pageTitle.trimmed();
  if (!trimmedTitle.isEmpty()) {
    static const QRegularExpression kSepRe(
        QStringLiteral("\\s+(?:-|\\||:|\\x{2013}|\\x{2014})\\s+|:\\s+"));
    const QStringList segments = trimmedTitle.split(kSepRe, Qt::SkipEmptyParts);
    if (segments.size() >= 2) {
      QString stemCompact = stem;
      stemCompact.remove(QLatin1Char('-')).remove(QLatin1Char('_'));
      const QString lowerQuery = queryTerm.toLower();
      for (const QString &rawSeg : segments) {
        const QString seg = rawSeg.trimmed();
        if (seg.size() < 2 || seg.size() > 36 ||
            seg.contains(QLatin1Char('/'))) {
          continue;
        }
        const QString segLower = seg.toLower();
        if (!lowerQuery.isEmpty() && segLower.contains(lowerQuery)) {
          continue;
        }
        QString segCompact = segLower;
        segCompact.remove(QLatin1Char('-')).remove(QLatin1Char('_'));
        const bool stemMatch =
            !stemCompact.isEmpty() && segCompact.contains(stemCompact);
        if (isIp || stemMatch) {
          return seg;
        }
      }
    }
  }

  if (!stem.isEmpty()) {
    QString cap = stem;
    cap[0] = cap[0].toUpper();
    return cap;
  }
  return host;
}

} // namespace

bool SearchEngine::watchSuggestions() const { return m_watchSuggestions; }

void SearchEngine::setWatchSuggestions(bool watch) {
  if (m_watchSuggestions == watch) {
    return;
  }
  m_watchSuggestions = watch;
  if (m_watchSuggestions) {
    connect(this, &SearchEngine::catalogChanged, this,
            &SearchEngine::suggestedEnginesChanged, Qt::UniqueConnection);
    updateSuggestionsWatcherPaths();
    reloadSuggestions();
  } else {
    auto &hub = SearchEngineSyncHub::instance();
    hub.updatePaths(m_watchedSuggestionPaths, {});
    hub.updateChannel(SearchEngineSyncHub::Suggestions, m_suggestionsChannelDir, QString());
  }
  Q_EMIT watchSuggestionsChanged();
}

int SearchEngine::suggestionThreshold() const { return m_suggestionThreshold; }

void SearchEngine::setSuggestionThreshold(int threshold) {
  const int clamped = qMax(1, threshold);
  if (m_suggestionThreshold == clamped) {
    return;
  }
  m_suggestionThreshold = clamped;
  Q_EMIT suggestionThresholdChanged();
  Q_EMIT suggestedEnginesChanged();
}

QString SearchEngine::suggestedStorePath() const {
  if (m_searchPaths.isEmpty() || m_searchPaths.first().trimmed().isEmpty()) {
    return QString();
  }
  const QFileInfo seDir(m_searchPaths.first());
  const QString appDataRoot = seDir.absolutePath();
  if (appDataRoot.isEmpty()) {
    return QString();
  }
  return appDataRoot + QStringLiteral("/searchsuggestions/candidates.json");
}

void SearchEngine::updateSuggestionsWatcherPaths() {
  if (!m_watchSuggestions) {
    return;
  }
  const QString storePath = suggestedStorePath();
  if (storePath.isEmpty()) {
    return;
  }
  const QString storeDir = QFileInfo(storePath).absolutePath();
  QStringList desired;
  if (!storeDir.isEmpty()) {
    QDir().mkpath(storeDir);
    desired.append(storeDir);
  }
  if (QFileInfo::exists(storePath)) {
    desired.append(storePath);
  }
  desired.removeDuplicates();
  auto &hub = SearchEngineSyncHub::instance();
  hub.updatePaths(m_watchedSuggestionPaths, desired);
  hub.updateChannel(SearchEngineSyncHub::Suggestions, m_suggestionsChannelDir, storeDir);
}

QList<SearchEngine::SuggestedCandidate>
SearchEngine::readCandidatesFromDisk() const {
  QList<SuggestedCandidate> out;
  const QString storePath = suggestedStorePath();
  if (storePath.isEmpty() || !QFileInfo::exists(storePath)) {
    return out;
  }
  QFile f(storePath);
  if (!f.open(QIODevice::ReadOnly)) {
    return out;
  }
  const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
  if (!doc.isObject()) {
    return out;
  }
  const QJsonArray arr =
      doc.object().value(QStringLiteral("candidates")).toArray();
  for (const QJsonValue &val : arr) {
    if (!val.isObject()) {
      continue;
    }
    const QJsonObject obj = val.toObject();
    SuggestedCandidate c;
    c.key = obj.value(QStringLiteral("key")).toString();
    c.name = obj.value(QStringLiteral("name")).toString();
    c.urlTemplate = obj.value(QStringLiteral("urlTemplate")).toString();
    c.suggestionsUrlTemplate =
        obj.value(QStringLiteral("suggestionsUrlTemplate")).toString();
    c.lastSeen =
        static_cast<qint64>(obj.value(QStringLiteral("lastSeen")).toDouble());
    c.dismissed = obj.value(QStringLiteral("dismissed")).toBool(false);
    const QJsonArray qArr = obj.value(QStringLiteral("queries")).toArray();
    for (const QJsonValue &qv : qArr) {
      const QString qs = qv.toString().trimmed();
      if (!qs.isEmpty()) {
        c.queries.append(qs);
      }
    }
    if (!c.key.isEmpty() && !c.urlTemplate.isEmpty()) {
      out.append(c);
    }
  }
  return out;
}

bool SearchEngine::writeCandidatesToDisk(
    const QList<SuggestedCandidate> &candidates) const {
  const QString storePath = suggestedStorePath();
  if (storePath.isEmpty()) {
    return false;
  }
  QDir().mkpath(QFileInfo(storePath).absolutePath());

  QList<SuggestedCandidate> sorted = candidates;
  std::sort(sorted.begin(), sorted.end(),
            [](const SuggestedCandidate &a, const SuggestedCandidate &b) {
              return a.lastSeen > b.lastSeen;
            });
  if (sorted.size() > 50) {
    sorted = sorted.mid(0, 50);
  }

  QJsonArray arr;
  for (const SuggestedCandidate &c : sorted) {
    QJsonObject obj;
    obj.insert(QStringLiteral("key"), c.key);
    obj.insert(QStringLiteral("name"), c.name);
    obj.insert(QStringLiteral("urlTemplate"), c.urlTemplate);
    obj.insert(QStringLiteral("suggestionsUrlTemplate"),
               c.suggestionsUrlTemplate);
    obj.insert(QStringLiteral("lastSeen"), static_cast<double>(c.lastSeen));
    obj.insert(QStringLiteral("dismissed"), c.dismissed);
    QJsonArray qArr;
    for (const QString &q : c.queries) {
      qArr.append(q);
    }
    obj.insert(QStringLiteral("queries"), qArr);
    arr.append(obj);
  }

  QJsonObject root;
  root.insert(QStringLiteral("version"), 1);
  root.insert(QStringLiteral("candidates"), arr);

  QSaveFile file(storePath);
  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }
  file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
  return file.commit();
}

bool SearchEngine::isEndpointAlreadyInstalled(
    const QString &urlTemplate) const {
  const QUrl candUrl = QUrl::fromUserInput(urlTemplate);
  const QString candHost = normalizedHostWithPort(candUrl);
  const QString candPath = normalizedEndpointPath(candUrl);
  if (candHost.isEmpty()) {
    return false;
  }

  const QStringList installedNames = listEngineFilenames();
  for (const QString &fname : installedNames) {
    const QString xmlFile = fname + QStringLiteral(".xml");
    for (const QString &dirPath : m_searchPaths) {
      const QFileInfo fi(QDir(dirPath).filePath(xmlFile));
      if (!fi.exists()) {
        continue;
      }
      QFile file(fi.filePath());
      if (!file.open(QIODevice::ReadOnly)) {
        break;
      }
      QString dummyName;
      QString dummyDesc;
      QString tpl;
      QString dummySug;
      parseOpenSearchXmlDevice(&file, &dummyName, &dummyDesc, &tpl, &dummySug);
      const QUrl instUrl = QUrl::fromUserInput(tpl);
      const QString instHost = normalizedHostWithPort(instUrl);
      const QString instPath = normalizedEndpointPath(instUrl);
      if (instHost == candHost && instPath == candPath) {
        return true;
      }
      if (fname.startsWith(QLatin1String("wikipedia")) &&
          candHost.endsWith(QLatin1String(".wikipedia.org"))) {
        return true;
      }
      break;
    }
  }
  return false;
}

void SearchEngine::reloadSuggestions() {
  updateSuggestionsWatcherPaths();
  const QString storePath = suggestedStorePath();
  QList<SuggestedCandidate> loaded;
  if (!storePath.isEmpty()) {
    QLockFile lock(storePath + QStringLiteral(".lock"));
    lock.setStaleLockTime(2000);
    lock.tryLock(300);
    loaded = readCandidatesFromDisk();
  }

  bool changed = (loaded.size() != m_suggestedCandidates.size());
  if (!changed) {
    for (int i = 0; i < loaded.size(); ++i) {
      const SuggestedCandidate &a = loaded.at(i);
      const SuggestedCandidate &b = m_suggestedCandidates.at(i);
      if (a.key != b.key || a.name != b.name ||
          a.urlTemplate != b.urlTemplate ||
          a.suggestionsUrlTemplate != b.suggestionsUrlTemplate ||
          a.queries != b.queries || a.dismissed != b.dismissed) {
        changed = true;
        break;
      }
    }
  }
  if (changed) {
    m_suggestedCandidates = std::move(loaded);
    Q_EMIT suggestedEnginesChanged();
  }
}

QVariantList SearchEngine::suggestedEngines() const {
  QList<SuggestedCandidate> matching;
  for (const SuggestedCandidate &c : m_suggestedCandidates) {
    if (c.dismissed || c.queries.size() < m_suggestionThreshold) {
      continue;
    }
    if (isEndpointAlreadyInstalled(c.urlTemplate)) {
      continue;
    }
    matching.append(c);
  }

  std::sort(matching.begin(), matching.end(),
            [](const SuggestedCandidate &a, const SuggestedCandidate &b) {
              if (a.queries.size() != b.queries.size()) {
                return a.queries.size() > b.queries.size();
              }
              return a.lastSeen > b.lastSeen;
            });

  QVariantList result;
  for (const SuggestedCandidate &c : matching) {
    QVariantMap item;
    item.insert(QStringLiteral("key"), c.key);
    item.insert(QStringLiteral("name"), c.name);
    item.insert(QStringLiteral("urlTemplate"), c.urlTemplate);
    item.insert(QStringLiteral("suggestionsUrlTemplate"),
                c.suggestionsUrlTemplate);
    item.insert(QStringLiteral("count"), c.queries.size());
    item.insert(QStringLiteral("lastSeen"), c.lastSeen);
    result.append(item);
  }
  return result;
}

void SearchEngine::recordSearchVisit(const QString &url,
                                     const QString &pageTitle,
                                     const QString &openSearchTitle) {
  const QString storePath = suggestedStorePath();
  if (storePath.isEmpty()) {
    return;
  }

  const QUrl parsed = QUrl::fromUserInput(url.trimmed());
  const OpenSearchHint hint =
      m_openSearchHintsByHost.value(normalizedEndpointKey(parsed));

  QString key;
  QString urlTemplate;
  QString queryTerm;
  if (!extractSearchCandidateInfo(parsed, hint.urlTemplate, &key, &urlTemplate,
                                  &queryTerm)) {
    return;
  }
  if (isEndpointAlreadyInstalled(urlTemplate)) {
    return;
  }

  const QString candidateName = deriveSuggestedEngineName(
      parsed, pageTitle, openSearchTitle, queryTerm, hint.shortName);
  const QString queryLower = queryTerm.trimmed().toLower();
  const qint64 nowEpoch = QDateTime::currentSecsSinceEpoch();

  QDir().mkpath(QFileInfo(storePath).absolutePath());
  QLockFile lock(storePath + QStringLiteral(".lock"));
  lock.setStaleLockTime(2000);
  lock.tryLock(500);

  QList<SuggestedCandidate> candidates = readCandidatesFromDisk();
  int foundIdx = -1;
  for (int i = 0; i < candidates.size(); ++i) {
    if (candidates.at(i).key == key) {
      foundIdx = i;
      break;
    }
  }

  if (foundIdx >= 0 && candidates.at(foundIdx).dismissed) {
    return;
  }

  if (foundIdx < 0) {
    SuggestedCandidate c;
    c.key = key;
    c.name = candidateName;
    c.urlTemplate = urlTemplate;
    c.suggestionsUrlTemplate = hint.suggestionsTemplate;
    c.queries << queryLower;
    c.lastSeen = nowEpoch;
    candidates.append(c);
  } else {
    SuggestedCandidate &c = candidates[foundIdx];
    if (!c.queries.contains(queryLower)) {
      if (c.queries.size() >= 20) {
        c.queries.removeFirst();
      }
      c.queries.append(queryLower);
    }
    const QString bareHost = parsed.host().toLower();
    if (!hint.shortName.trimmed().isEmpty() ||
        !openSearchTitle.trimmed().isEmpty() || c.name.isEmpty() ||
        c.name.compare(bareHost, Qt::CaseInsensitive) == 0) {
      c.name = candidateName;
    }
    if (!hint.urlTemplate.isEmpty()) {
      c.urlTemplate = hint.urlTemplate;
    }
    if (!hint.suggestionsTemplate.isEmpty()) {
      c.suggestionsUrlTemplate = hint.suggestionsTemplate;
    }
    c.lastSeen = nowEpoch;
  }

  if (writeCandidatesToDisk(candidates)) {
    m_suggestedCandidates = candidates;
    updateSuggestionsWatcherPaths();
    Q_EMIT suggestedEnginesChanged();
    SearchEngineSyncHub::instance().notify(
        SearchEngineSyncHub::Suggestions,
        QFileInfo(storePath).absolutePath(), this);
  }
}

void SearchEngine::applyOpenSearchXml(const QString &pageUrl,
                                      const QString &xmlData) {
  if (xmlData.trimmed().isEmpty() || xmlData.size() > 65536) {
    return;
  }
  const QUrl parsedPage = QUrl::fromUserInput(pageUrl.trimmed());
  const QString hostPort = normalizedHostWithPort(parsedPage);
  if (hostPort.isEmpty()) {
    return;
  }

  QByteArray utf8 = xmlData.toUtf8();
  QBuffer buffer(&utf8);
  buffer.open(QIODevice::ReadOnly);

  QString shortName;
  QString desc;
  QString rawUrlTemplate;
  QString rawSugTemplate;
  if (!parseOpenSearchXmlDevice(&buffer, &shortName, &desc, &rawUrlTemplate,
                                &rawSugTemplate)) {
    return;
  }

  const QString normalizedUrl = normalizeTemplateUrl(rawUrlTemplate);
  if (!isValidSearchTemplateUrl(normalizedUrl) ||
      !normalizedUrl.contains(QStringLiteral("{searchTerms}"))) {
    return;
  }
  QString normalizedSug;
  if (!rawSugTemplate.trimmed().isEmpty()) {
    const QString candSug = normalizeTemplateUrl(rawSugTemplate);
    if (isValidSearchTemplateUrl(candSug) &&
        candSug.contains(QStringLiteral("{searchTerms}"))) {
      normalizedSug = candSug;
    }
  }

  const QString hintEndpoint =
      normalizedEndpointKey(QUrl::fromUserInput(normalizedUrl));

  OpenSearchHint hint;
  hint.shortName = shortName.trimmed();
  hint.urlTemplate = normalizedUrl;
  hint.suggestionsTemplate = normalizedSug;
  if (!hintEndpoint.isEmpty()) {
    m_openSearchHintsByHost.insert(hintEndpoint, hint);
  }

  const QString storePath = suggestedStorePath();
  if (storePath.isEmpty()) {
    return;
  }

  QDir().mkpath(QFileInfo(storePath).absolutePath());
  QLockFile lock(storePath + QStringLiteral(".lock"));
  lock.setStaleLockTime(2000);
  lock.tryLock(500);

  QList<SuggestedCandidate> candidates = readCandidatesFromDisk();
  bool updated = false;
  for (SuggestedCandidate &c : candidates) {
    if (c.dismissed) {
      continue;
    }
    const QString candEndpoint =
        normalizedEndpointKey(QUrl::fromUserInput(c.urlTemplate));
    if (!hintEndpoint.isEmpty() && candEndpoint == hintEndpoint) {
      if (!hint.shortName.isEmpty() && c.name != hint.shortName) {
        c.name = hint.shortName;
        updated = true;
      }
      if (c.urlTemplate != hint.urlTemplate) {
        c.urlTemplate = hint.urlTemplate;
        updated = true;
      }
      if (!hint.suggestionsTemplate.isEmpty() &&
          c.suggestionsUrlTemplate != hint.suggestionsTemplate) {
        c.suggestionsUrlTemplate = hint.suggestionsTemplate;
        updated = true;
      }
    }
  }
  if (updated && writeCandidatesToDisk(candidates)) {
    m_suggestedCandidates = candidates;
    updateSuggestionsWatcherPaths();
    Q_EMIT suggestedEnginesChanged();
    SearchEngineSyncHub::instance().notify(
        SearchEngineSyncHub::Suggestions,
        QFileInfo(storePath).absolutePath(), this);
  }
}

QString SearchEngine::installSuggestedEngine(
    const QString &key, const QString &name, const QString &urlTemplate,
    const QString &suggestionsUrlTemplate, const QString &description) {
  const QString filename = generateUniqueFilename(name);
  if (filename.isEmpty()) {
    return QString();
  }
  if (!saveCustomEngine(filename, name, urlTemplate, suggestionsUrlTemplate,
                        description)) {
    return QString();
  }
  clearSuggestedEngine(key);
  return filename;
}

bool SearchEngine::dismissSuggestedEngine(const QString &key) {
  const QString storePath = suggestedStorePath();
  const QString cleanKey = key.trimmed();
  if (storePath.isEmpty() || cleanKey.isEmpty()) {
    return false;
  }

  QDir().mkpath(QFileInfo(storePath).absolutePath());
  QLockFile lock(storePath + QStringLiteral(".lock"));
  lock.setStaleLockTime(2000);
  lock.tryLock(500);

  QList<SuggestedCandidate> candidates = readCandidatesFromDisk();
  bool found = false;
  for (SuggestedCandidate &c : candidates) {
    if (c.key == cleanKey) {
      c.dismissed = true;
      found = true;
      break;
    }
  }
  if (!found) {
    SuggestedCandidate stub;
    stub.key = cleanKey;
    stub.urlTemplate =
        QStringLiteral("https://dismissed.invalid/?q={searchTerms}");
    stub.lastSeen = QDateTime::currentSecsSinceEpoch();
    stub.dismissed = true;
    candidates.append(stub);
  }

  if (writeCandidatesToDisk(candidates)) {
    m_suggestedCandidates = candidates;
    updateSuggestionsWatcherPaths();
    Q_EMIT suggestedEnginesChanged();
    SearchEngineSyncHub::instance().notify(
        SearchEngineSyncHub::Suggestions,
        QFileInfo(storePath).absolutePath(), this);
    return true;
  }
  return false;
}

int SearchEngine::dismissedSuggestionsCount() const {
  int count = 0;
  for (const SuggestedCandidate &c : m_suggestedCandidates) {
    if (c.dismissed && c.queries.size() >= m_suggestionThreshold &&
        !isEndpointAlreadyInstalled(c.urlTemplate)) {
      ++count;
    }
  }
  return count;
}

int SearchEngine::restoreDismissedSuggestions() {
  const QString storePath = suggestedStorePath();
  if (storePath.isEmpty() || !QFileInfo::exists(storePath)) {
    return 0;
  }

  QLockFile lock(storePath + QStringLiteral(".lock"));
  lock.setStaleLockTime(2000);
  lock.tryLock(500);

  QList<SuggestedCandidate> candidates = readCandidatesFromDisk();
  int restored = 0;
  for (SuggestedCandidate &c : candidates) {
    if (c.dismissed) {
      c.dismissed = false;
      ++restored;
    }
  }
  if (restored > 0 && writeCandidatesToDisk(candidates)) {
    m_suggestedCandidates = candidates;
    updateSuggestionsWatcherPaths();
    Q_EMIT suggestedEnginesChanged();
    SearchEngineSyncHub::instance().notify(
        SearchEngineSyncHub::Suggestions,
        QFileInfo(storePath).absolutePath(), this);
  }
  return restored;
}

bool SearchEngine::clearSuggestedEngine(const QString &key) {
  const QString storePath = suggestedStorePath();
  const QString cleanKey = key.trimmed();
  if (storePath.isEmpty() || cleanKey.isEmpty() ||
      !QFileInfo::exists(storePath)) {
    return false;
  }

  QLockFile lock(storePath + QStringLiteral(".lock"));
  lock.setStaleLockTime(2000);
  lock.tryLock(500);

  QList<SuggestedCandidate> candidates = readCandidatesFromDisk();
  bool removed = false;
  for (int i = candidates.size() - 1; i >= 0; --i) {
    if (candidates.at(i).key == cleanKey) {
      candidates.removeAt(i);
      removed = true;
    }
  }
  if (removed && writeCandidatesToDisk(candidates)) {
    m_suggestedCandidates = candidates;
    Q_EMIT suggestedEnginesChanged();
    SearchEngineSyncHub::instance().notify(
        SearchEngineSyncHub::Suggestions,
        QFileInfo(storePath).absolutePath(), this);
    return true;
  }
  return false;
}
