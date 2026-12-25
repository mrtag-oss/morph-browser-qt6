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

#ifndef __SEARCH_ENGINE_H__
#define __SEARCH_ENGINE_H__

// Qt
#include <QtCore/QHash>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>

struct SearchEngineSyncHub;

class SearchEngine : public QObject
{
    Q_OBJECT
    friend struct SearchEngineSyncHub;

    Q_PROPERTY(QStringList searchPaths READ searchPaths WRITE setSearchPaths NOTIFY searchPathsChanged)
    Q_PROPERTY(QString filename READ filename WRITE setFilename NOTIFY filenameChanged)
    Q_PROPERTY(QString name READ name NOTIFY nameChanged)
    Q_PROPERTY(QString description READ description NOTIFY descriptionChanged)
    Q_PROPERTY(QString urlTemplate READ urlTemplate NOTIFY urlTemplateChanged)
    Q_PROPERTY(QString suggestionsUrlTemplate READ suggestionsUrlTemplate NOTIFY suggestionsUrlTemplateChanged)
    Q_PROPERTY(bool valid READ isValid NOTIFY validChanged)
    Q_PROPERTY(bool userDefined READ isUserDefined NOTIFY customStateChanged)
    Q_PROPERTY(bool builtIn READ isBuiltIn NOTIFY customStateChanged)
    Q_PROPERTY(bool watchActiveConfig READ watchActiveConfig WRITE setWatchActiveConfig NOTIFY watchActiveConfigChanged)
    Q_PROPERTY(QString activeEngine READ activeEngine NOTIFY activeEngineChanged)
    Q_PROPERTY(bool watchSuggestions READ watchSuggestions WRITE setWatchSuggestions NOTIFY watchSuggestionsChanged)
    Q_PROPERTY(int suggestionThreshold READ suggestionThreshold WRITE setSuggestionThreshold NOTIFY suggestionThresholdChanged)
    Q_PROPERTY(QVariantList suggestedEngines READ suggestedEngines NOTIFY suggestedEnginesChanged)
    Q_PROPERTY(int dismissedSuggestionsCount READ dismissedSuggestionsCount NOTIFY suggestedEnginesChanged)

public:
    SearchEngine(QObject* parent=0);
    ~SearchEngine() override;

    const QStringList& searchPaths() const;
    void setSearchPaths(const QStringList& searchPaths);

    const QString& filename() const;
    void setFilename(const QString& filename);

    const QString& name() const;
    const QString& description() const;
    const QString& urlTemplate() const;
    const QString& suggestionsUrlTemplate() const;

    bool isValid() const;
    bool isUserDefined() const;
    bool isBuiltIn() const;

    bool watchActiveConfig() const;
    void setWatchActiveConfig(bool watch);
    QString activeEngine() const;

    bool watchSuggestions() const;
    void setWatchSuggestions(bool watch);
    int suggestionThreshold() const;
    void setSuggestionThreshold(int threshold);
    QVariantList suggestedEngines() const;
    int dismissedSuggestionsCount() const;

    Q_INVOKABLE void publishActiveEngine(const QString& engine);
    Q_INVOKABLE void reload();
    Q_INVOKABLE QStringList listEngineFilenames() const;
    Q_INVOKABLE QString normalizeTemplateUrl(const QString &rawUrl) const;
    Q_INVOKABLE QString validateEngineInput(const QString &name,
                                            const QString &urlTemplate,
                                            const QString &suggestionsTemplate = QString()) const;
    Q_INVOKABLE QString generateUniqueFilename(const QString &name) const;
    Q_INVOKABLE bool saveCustomEngine(const QString &filename,
                                      const QString &name,
                                      const QString &urlTemplate,
                                      const QString &suggestionsUrlTemplate = QString(),
                                      const QString &description = QString());
    Q_INVOKABLE bool removeCustomEngine(const QString &filename);
    Q_INVOKABLE void recordSearchVisit(const QString &url,
                                       const QString &pageTitle = QString(),
                                       const QString &openSearchTitle = QString());
    Q_INVOKABLE void applyOpenSearchXml(const QString &pageUrl, const QString &xmlData);
    Q_INVOKABLE QString installSuggestedEngine(const QString &key,
                                               const QString &name,
                                               const QString &urlTemplate,
                                               const QString &suggestionsUrlTemplate = QString(),
                                               const QString &description = QString());
    Q_INVOKABLE bool dismissSuggestedEngine(const QString &key);
    Q_INVOKABLE int restoreDismissedSuggestions();
    Q_INVOKABLE bool clearSuggestedEngine(const QString &key);
    Q_INVOKABLE void reloadSuggestions();

Q_SIGNALS:
    void searchPathsChanged() const;
    void filenameChanged() const;
    void nameChanged() const;
    void descriptionChanged() const;
    void urlTemplateChanged() const;
    void suggestionsUrlTemplateChanged() const;
    void validChanged() const;
    void customStateChanged() const;
    void catalogChanged() const;
    void watchActiveConfigChanged() const;
    void activeEngineChanged(const QString& engine) const;
    void watchSuggestionsChanged() const;
    void suggestionThresholdChanged() const;
    void suggestedEnginesChanged() const;

private:
    struct OpenSearchHint {
        QString shortName;
        QString urlTemplate;
        QString suggestionsTemplate;
    };

    struct SuggestedCandidate {
        QString key;
        QString name;
        QString urlTemplate;
        QString suggestionsUrlTemplate;
        QStringList queries;
        qint64 lastSeen = 0;
        bool dismissed = false;
    };

    void updateWatcherPaths();
    void updateConfigWatcherPaths();
    void updateSuggestionsWatcherPaths();
    void syncActiveConfig();
    void locateAndParseDescription();
    QString suggestedStorePath() const;
    QList<SuggestedCandidate> readCandidatesFromDisk() const;
    bool writeCandidatesToDisk(const QList<SuggestedCandidate> &candidates) const;
    bool isEndpointAlreadyInstalled(const QString &urlTemplate) const;

    QStringList m_watchedCatalogPaths;
    QStringList m_watchedConfigPaths;
    QStringList m_watchedSuggestionPaths;
    QString m_catalogChannelDir;
    QString m_configChannelDir;
    QString m_suggestionsChannelDir;
    QStringList m_searchPaths;
    QString m_filename;
    QString m_activeFilePath;
    QString m_name;
    QString m_description;
    QString m_template;
    QString m_suggestionsTemplate;
    bool m_userDefined = false;
    bool m_builtIn = false;
    bool m_watchActiveConfig = false;
    bool m_watchSuggestions = false;
    int m_suggestionThreshold = 3;
    QString m_activeEngine;
    QList<SuggestedCandidate> m_suggestedCandidates;
    QHash<QString, OpenSearchHint> m_openSearchHintsByHost;
};

#endif // __SEARCH_ENGINE_H__
