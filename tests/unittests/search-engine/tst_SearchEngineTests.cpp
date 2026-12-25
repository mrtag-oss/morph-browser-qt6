/*
 * Copyright 2015 Canonical Ltd.
 *
 * This file is part of webbrowser-app.
 *
 * webbrowser-app is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * webbrowser-app is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

// Qt
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTextStream>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>

// local
#include <QtCore/QSettings>
#include "searchengine.h"

class SearchEngineTests : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir* dir1;
    QTemporaryDir* dir2;
    SearchEngine* engine;
    QSignalSpy* searchPathsSpy;
    QSignalSpy* filenameSpy;
    QSignalSpy* nameSpy;
    QSignalSpy* descriptionSpy;
    QSignalSpy* urlTemplateSpy;
    QSignalSpy* suggestionsUrlTemplateSpy;
    QSignalSpy* validSpy;

private Q_SLOTS:
    void init()
    {
        dir1 = new QTemporaryDir;
        QVERIFY(dir1->isValid());

        dir2 = new QTemporaryDir;
        QVERIFY(dir2->isValid());

        engine = new SearchEngine;
        searchPathsSpy = new QSignalSpy(engine, SIGNAL(searchPathsChanged()));
        filenameSpy = new QSignalSpy(engine, SIGNAL(filenameChanged()));
        nameSpy = new QSignalSpy(engine, SIGNAL(nameChanged()));
        descriptionSpy = new QSignalSpy(engine, SIGNAL(descriptionChanged()));
        urlTemplateSpy = new QSignalSpy(engine, SIGNAL(urlTemplateChanged()));
        suggestionsUrlTemplateSpy = new QSignalSpy(engine, SIGNAL(suggestionsUrlTemplateChanged()));
        validSpy = new QSignalSpy(engine, SIGNAL(validChanged()));

        QFile file(QDir(dir1->path()).absoluteFilePath("engine1.xml"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&file);
        out << "<OpenSearchDescription xmlns=\"http://a9.com/-/spec/opensearch/1.1/\">";
        out << "<ShortName>engine1</ShortName>";
        out << "<Description>engine1 search</Description>";
        out << "<Url type=\"text/html\" template=\"https://example.org/search1?q={searchTerms}\"/>";
        out << "<Url type=\"application/x-suggestions+json\" template=\"https://example.org/suggest1?q={searchTerms}\"/>";
        out << "</OpenSearchDescription>";
        file.close();

        file.setFileName(QDir(dir2->path()).absoluteFilePath("engine2.xml"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        out.setDevice(&file);
        out << "<OpenSearchDescription xmlns=\"http://a9.com/-/spec/opensearch/1.1/\">";
        out << "<ShortName>engine2</ShortName>";
        out << "<Url type=\"text/html\" template=\"https://example.org/search2?q={searchTerms}\"/>";
        out << "</OpenSearchDescription>";
        file.close();

        file.setFileName(QDir(dir2->path()).absoluteFilePath("invalid.xml"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        out.setDevice(&file);
        out << "invalid";
        file.close();

        engine->setSearchPaths({dir1->path(), dir2->path()});
        QCOMPARE(searchPathsSpy->count(), 1);
        searchPathsSpy->clear();
        nameSpy->clear();
        descriptionSpy->clear();
        urlTemplateSpy->clear();
        suggestionsUrlTemplateSpy->clear();
        validSpy->clear();
        QVERIFY(!engine->isValid());
    }

    void cleanup()
    {
        delete validSpy;
        delete suggestionsUrlTemplateSpy;
        delete urlTemplateSpy;
        delete descriptionSpy;
        delete nameSpy;
        delete filenameSpy;
        delete searchPathsSpy;
        delete engine;
        delete dir1;
        delete dir2;
    }

    void shouldChangeSearchPaths()
    {
        QCOMPARE(engine->searchPaths(), QStringList({dir1->path(), dir2->path()}));
        engine->setSearchPaths({dir2->path()});
        QCOMPARE(searchPathsSpy->count(), 1);
        QCOMPARE(engine->searchPaths(), QStringList({dir2->path()}));
    }

    void shouldChangeFilename()
    {
        QVERIFY(engine->filename().isEmpty());
        engine->setFilename("engine1");
        QCOMPARE(filenameSpy->count(), 1);
        QCOMPARE(engine->filename(), QString("engine1"));
        engine->setFilename("");
        QCOMPARE(filenameSpy->count(), 2);
        QVERIFY(engine->filename().isEmpty());
    }

    void shouldParseValidDescriptionWithDescription()
    {
        engine->setFilename("engine1");
        QCOMPARE(nameSpy->count(), 1);
        QCOMPARE(engine->name(), QString("engine1"));
        QCOMPARE(descriptionSpy->count(), 1);
        QCOMPARE(engine->description(), QString("engine1 search"));
        QCOMPARE(urlTemplateSpy->count(), 1);
        QCOMPARE(engine->urlTemplate(), QString("https://example.org/search1?q={searchTerms}"));
        QCOMPARE(suggestionsUrlTemplateSpy->count(), 1);
        QCOMPARE(engine->suggestionsUrlTemplate(), QString("https://example.org/suggest1?q={searchTerms}"));
        QCOMPARE(validSpy->count(), 1);
        QVERIFY(engine->isValid());
    }

    void shouldParseValidDescriptionWithoutDescriptionAndSuggestionsTemplate()
    {
        engine->setFilename("engine2");
        QCOMPARE(nameSpy->count(), 1);
        QCOMPARE(engine->name(), QString("engine2"));
        QVERIFY(descriptionSpy->isEmpty());
        QVERIFY(engine->description().isEmpty());
        QCOMPARE(urlTemplateSpy->count(), 1);
        QCOMPARE(engine->urlTemplate(), QString("https://example.org/search2?q={searchTerms}"));
        QVERIFY(suggestionsUrlTemplateSpy->isEmpty());
        QVERIFY(engine->suggestionsUrlTemplate().isEmpty());
        QCOMPARE(validSpy->count(), 1);
        QVERIFY(engine->isValid());
    }

    void shouldFailToParseInvalidDescription()
    {
        engine->setFilename("invalid");
        QVERIFY(nameSpy->isEmpty());
        QVERIFY(engine->name().isEmpty());
        QVERIFY(descriptionSpy->isEmpty());
        QVERIFY(engine->description().isEmpty());
        QVERIFY(urlTemplateSpy->isEmpty());
        QVERIFY(engine->urlTemplate().isEmpty());
        QVERIFY(suggestionsUrlTemplateSpy->isEmpty());
        QVERIFY(engine->suggestionsUrlTemplate().isEmpty());
        QVERIFY(validSpy->isEmpty());
        QVERIFY(!engine->isValid());
    }

    void shouldFailToLocateNonexistentDescription()
    {
        engine->setFilename("nonexistent");
        QVERIFY(nameSpy->isEmpty());
        QVERIFY(engine->name().isEmpty());
        QVERIFY(descriptionSpy->isEmpty());
        QVERIFY(engine->description().isEmpty());
        QVERIFY(urlTemplateSpy->isEmpty());
        QVERIFY(engine->urlTemplate().isEmpty());
        QVERIFY(suggestionsUrlTemplateSpy->isEmpty());
        QVERIFY(engine->suggestionsUrlTemplate().isEmpty());
        QVERIFY(validSpy->isEmpty());
        QVERIFY(!engine->isValid());
    }

    void shouldOverrideExistingDescription()
    {
        QFile file(QDir(dir1->path()).absoluteFilePath("engine2.xml"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        QTextStream out(&file);
        out << "<OpenSearchDescription xmlns=\"http://a9.com/-/spec/opensearch/1.1/\">";
        out << "<ShortName>engine2-overridden</ShortName>";
        out << "<Description>engine2 overridden search</Description>";
        out << "<Url type=\"text/html\" template=\"https://example.org/search2overridden?q={searchTerms}\"/>";
        out << "<Url type=\"application/x-suggestions+json\" template=\"https://example.org/suggest2?q={searchTerms}\"/>";
        out << "</OpenSearchDescription>";
        file.close();

        engine->setFilename("engine2");
        QCOMPARE(nameSpy->count(), 1);
        QCOMPARE(engine->name(), QString("engine2-overridden"));
        QCOMPARE(descriptionSpy->count(), 1);
        QCOMPARE(engine->description(), QString("engine2 overridden search"));
        QCOMPARE(urlTemplateSpy->count(), 1);
        QCOMPARE(engine->urlTemplate(), QString("https://example.org/search2overridden?q={searchTerms}"));
        QCOMPARE(suggestionsUrlTemplateSpy->count(), 1);
        QCOMPARE(engine->suggestionsUrlTemplate(), QString("https://example.org/suggest2?q={searchTerms}"));
        QCOMPARE(validSpy->count(), 1);
        QVERIFY(engine->isValid());
    }

    void shouldOverrideAndInvalidateDescription()
    {
        QFile file(QDir(dir1->path()).absoluteFilePath("engine2.xml"));
        QVERIFY(file.open(QIODevice::WriteOnly | QIODevice::Text));
        file.close();

        engine->setFilename("engine2");
        QVERIFY(nameSpy->isEmpty());
        QVERIFY(engine->name().isEmpty());
        QVERIFY(descriptionSpy->isEmpty());
        QVERIFY(engine->description().isEmpty());
        QVERIFY(urlTemplateSpy->isEmpty());
        QVERIFY(engine->urlTemplate().isEmpty());
        QVERIFY(suggestionsUrlTemplateSpy->isEmpty());
        QVERIFY(engine->suggestionsUrlTemplate().isEmpty());
        QVERIFY(validSpy->isEmpty());
        QVERIFY(!engine->isValid());
    }

    void shouldNormalizeAndValidateTemplates()
    {
        QCOMPARE(engine->normalizeTemplateUrl("  https://ya.ru/search/?text=%s  "),
                 QString("https://ya.ru/search/?text={searchTerms}"));
        QCOMPARE(engine->normalizeTemplateUrl("https://example.org/?q={searchTerms}&lang=%s"),
                 QString("https://example.org/?q={searchTerms}&lang=%s"));

        QCOMPARE(engine->validateEngineInput("", "https://example.org/?q={searchTerms}"),
                 QString("empty_name"));
        QCOMPARE(engine->validateEngineInput("BadUrl", "not-a-url"),
                 QString("invalid_url"));
        QCOMPARE(engine->validateEngineInput("FtpUrl", "ftp://example.org/?q={searchTerms}"),
                 QString("invalid_url"));
        QCOMPARE(engine->validateEngineInput("NoQuery", "https://example.org/search"),
                 QString("missing_placeholder"));
        QCOMPARE(engine->validateEngineInput("BadSuggest", "https://example.org/?q=%s", "javascript:alert(1)"),
                 QString("invalid_suggestions_url"));
        QCOMPARE(engine->validateEngineInput("NoSuggestPlaceholder", "https://example.org/?q=%s", "https://example.org/suggest"),
                 QString("missing_suggestions_placeholder"));

        QCOMPARE(engine->validateEngineInput("Yandex", "https://ya.ru/search/?text=%s"),
                 QString());
        QCOMPARE(engine->validateEngineInput("Yandex", "https://ya.ru/search/?text={searchTerms}",
                                             "https://suggest.ya.ru/s?part=%s"),
                 QString());
    }

    void shouldGenerateSafeUniqueFilenames()
    {
        QCOMPARE(engine->generateUniqueFilename("Яндекс Поиск"), QString("yandeks-poisk"));
        QCOMPARE(engine->generateUniqueFilename("My Custom! (Search)"), QString("my-custom-search"));
        QCOMPARE(engine->generateUniqueFilename("!!!"), QString("custom"));
        QCOMPARE(engine->generateUniqueFilename("engine1"), QString("engine1-2"));
        QCOMPARE(engine->generateUniqueFilename("engine2"), QString("engine2-2"));
    }

    void shouldCreateEditOverrideAndRemoveCustomEngines()
    {
        QVERIFY(engine->listEngineFilenames().contains("engine1"));
        QVERIFY(engine->listEngineFilenames().contains("engine2"));

        // Reject unsafe filenames and invalid inputs
        QVERIFY(!engine->saveCustomEngine("../escape", "Escape", "https://example.org/?q=%s"));
        QVERIFY(!engine->saveCustomEngine("a/b", "Slash", "https://example.org/?q=%s"));
        QVERIFY(!engine->saveCustomEngine("bad", "Bad", "https://example.org/search"));

        // Create custom engine inside a not-yet-existing writable dir1/sub
        QTemporaryDir nestedRoot;
        QVERIFY(nestedRoot.isValid());
        const QString userDir = nestedRoot.path() + "/user/searchengines";
        engine->setSearchPaths({userDir, dir2->path()});

        QSignalSpy catalogSpy(engine, &SearchEngine::catalogChanged);
        QVERIFY(engine->saveCustomEngine("kagi", "Kagi", "https://kagi.com/search?hl=ru&q=%s",
                                         "https://kagi.com/api/autosuggest?q=%s"));
        QVERIFY(catalogSpy.count() >= 1);
        QVERIFY(engine->listEngineFilenames().contains("kagi"));
        QVERIFY(engine->listEngineFilenames().contains("engine2"));

        engine->setFilename("kagi");
        QVERIFY(engine->isValid());
        QVERIFY(engine->isUserDefined());
        QVERIFY(!engine->isBuiltIn());
        QCOMPARE(engine->name(), QString("Kagi"));
        QCOMPARE(engine->urlTemplate(), QString("https://kagi.com/search?hl=ru&q={searchTerms}"));
        QCOMPARE(engine->suggestionsUrlTemplate(), QString("https://kagi.com/api/autosuggest?q={searchTerms}"));

        // Live edit of currently selected engine updates properties immediately
        QVERIFY(engine->saveCustomEngine("kagi", "Kagi Edited", "https://kagi.com/search?q={searchTerms}", ""));
        QCOMPARE(engine->name(), QString("Kagi Edited"));
        QCOMPARE(engine->urlTemplate(), QString("https://kagi.com/search?q={searchTerms}"));
        QCOMPARE(engine->suggestionsUrlTemplate(), QString(""));

        // Watcher also catches external edits from another process/window
        QVERIFY(engine->saveCustomEngine("kagi", "Kagi Watcher", "https://kagi.com/search?v=2&q={searchTerms}", ""));
        SearchEngine mirror;
        mirror.setSearchPaths({userDir, dir2->path()});
        mirror.setFilename("kagi");
        QCOMPARE(mirror.name(), QString("Kagi Watcher"));

        QVERIFY(engine->saveCustomEngine("kagi", "Kagi Synced", "https://kagi.com/search?v=3&q={searchTerms}", ""));
        QTRY_COMPARE(mirror.name(), QString("Kagi Synced"));
        QCOMPARE(mirror.urlTemplate(), QString("https://kagi.com/search?v=3&q={searchTerms}"));

        // Built-in engine starts as !userDefined && builtIn; overriding makes userDefined && builtIn
        engine->setFilename("engine2");
        QVERIFY(engine->isValid());
        QVERIFY(!engine->isUserDefined());
        QVERIFY(engine->isBuiltIn());

        QVERIFY(engine->saveCustomEngine("engine2", "Engine2 Custom", "https://custom2.example/?q=%s"));
        QVERIFY(engine->isUserDefined());
        QVERIFY(engine->isBuiltIn());
        QCOMPARE(engine->name(), QString("Engine2 Custom"));

        // Resetting built-in removes user override and restores original dir2/engine2.xml
        QVERIFY(engine->removeCustomEngine("engine2"));
        QVERIFY(engine->isValid());
        QVERIFY(!engine->isUserDefined());
        QVERIFY(engine->isBuiltIn());
        QCOMPARE(engine->name(), QString("engine2"));
        QCOMPARE(engine->urlTemplate(), QString("https://example.org/search2?q={searchTerms}"));

        // Deleting purely custom engine invalidates it cleanly and refuses unsafe paths or built-ins
        QVERIFY(!engine->removeCustomEngine("../engine2"));
        QVERIFY(!engine->removeCustomEngine("engine2"));
        engine->setFilename("kagi");
        QVERIFY(engine->removeCustomEngine("kagi"));
        QVERIFY(!engine->isValid());
        QVERIFY(!engine->isUserDefined());
        QVERIFY(!engine->isBuiltIn());
    }

    void shouldSyncActiveEngineAcrossInstances()
    {
        QTemporaryDir configDir;
        QVERIFY(configDir.isValid());
        const QByteArray oldXdgConfig = qgetenv("XDG_CONFIG_HOME");
        const QString oldOrg = QCoreApplication::organizationName();
        const QString oldApp = QCoreApplication::applicationName();

        qputenv("XDG_CONFIG_HOME", configDir.path().toUtf8());
        QCoreApplication::setOrganizationName(QStringLiteral("morph-browser-test"));
        QCoreApplication::setApplicationName(QStringLiteral("morph-browser-test"));

        {
            SearchEngine publisher;
            SearchEngine subscriber;
            subscriber.setWatchActiveConfig(true);
            QCOMPARE(subscriber.activeEngine(), QStringLiteral("duckduckgo"));

            QSignalSpy activeSpy(&subscriber, &SearchEngine::activeEngineChanged);
            publisher.publishActiveEngine(QStringLiteral("yandex-custom"));

            QTRY_COMPARE(subscriber.activeEngine(), QStringLiteral("yandex-custom"));
            QVERIFY(activeSpy.count() >= 1);

            QSettings verifySettings;
            verifySettings.sync();
            QCOMPARE(verifySettings.value(QStringLiteral("searchEngine")).toString(),
                     QStringLiteral("yandex-custom"));
        }

        if (oldXdgConfig.isEmpty()) {
            qunsetenv("XDG_CONFIG_HOME");
        } else {
            qputenv("XDG_CONFIG_HOME", oldXdgConfig);
        }
        QCoreApplication::setOrganizationName(oldOrg);
        QCoreApplication::setApplicationName(oldApp);
    }

    void shouldDiscoverFrequentSearchEnginesAndEnrichOpenSearch()
    {
        QTemporaryDir root;
        QVERIFY(root.isValid());
        const QString userDir = root.path() + "/searchengines";

        SearchEngine tracker;
        tracker.setSearchPaths({userDir, dir2->path()});
        tracker.setWatchSuggestions(true);

        SearchEngine mirror;
        mirror.setSearchPaths({userDir, dir2->path()});
        mirror.setWatchSuggestions(true);

        QCOMPARE(tracker.suggestedEngines().count(), 0);

        // Reloading the exact same query multiple times must not hit threshold 3
        for (int i = 0; i < 5; ++i) {
            tracker.recordSearchVisit("https://kagi.example/search?hl=ru&q=cats&utm_source=test", "cats - Kagi");
        }
        QCOMPARE(tracker.suggestedEngines().count(), 0);

        // False-positive URLs (WordPress ?p=42, /login, numeric ?s=1, redirect URL in ?q=) must be ignored
        tracker.recordSearchVisit("https://blog.example/?p=42", "Post 42");
        tracker.recordSearchVisit("https://blog.example/?p=43", "Post 43");
        tracker.recordSearchVisit("https://blog.example/?p=44", "Post 44");
        tracker.recordSearchVisit("https://auth.example/login?q=alice", "Login");
        tracker.recordSearchVisit("https://auth.example/login?q=bob", "Login");
        tracker.recordSearchVisit("https://auth.example/login?q=carol", "Login");
        tracker.recordSearchVisit("https://num.example/?s=1", "One");
        tracker.recordSearchVisit("https://num.example/?s=2", "Two");
        tracker.recordSearchVisit("https://num.example/?s=3", "Three");
        tracker.recordSearchVisit("https://redir.example/?q=https://other.example/a", "Redir");
        tracker.recordSearchVisit("https://redir.example/?q=https://other.example/b", "Redir");
        tracker.recordSearchVisit("https://redir.example/?q=https://other.example/c", "Redir");
        QCOMPARE(tracker.suggestedEngines().count(), 0);

        // Already-installed engine endpoints (dir2/engine2.xml uses https://example.org/search2?q={searchTerms}) are suppressed
        tracker.recordSearchVisit("https://example.org/search2?q=one", "one");
        tracker.recordSearchVisit("https://example.org/search2?q=two", "two");
        tracker.recordSearchVisit("https://example.org/search2?q=three", "three");
        QCOMPARE(tracker.suggestedEngines().count(), 0);

        // 2 more distinct searches on kagi.example hits threshold=3 and syncs to mirror
        tracker.recordSearchVisit("https://kagi.example/search?hl=ru&q=dogs&ei=skipme", "dogs - Kagi");
        QCOMPARE(tracker.suggestedEngines().count(), 0);
        tracker.recordSearchVisit("https://kagi.example/search?hl=ru&q=birds", "birds - Kagi");

        QCOMPARE(tracker.suggestedEngines().count(), 1);
        const QVariantMap item = tracker.suggestedEngines().first().toMap();
        QCOMPARE(item.value("name").toString(), QString("Kagi"));
        QCOMPARE(item.value("urlTemplate").toString(), QString("https://kagi.example/search?hl=ru&q={searchTerms}"));
        QCOMPARE(item.value("count").toInt(), 3);

        QTRY_COMPARE(mirror.suggestedEngines().count(), 1);

        // OpenSearch XML enriches official ShortName and suggestions URL
        tracker.applyOpenSearchXml(
            "https://kagi.example/search?q=birds",
            QStringLiteral(
                "<OpenSearchDescription xmlns=\"http://a9.com/-/spec/opensearch/1.1/\">"
                "  <ShortName>Kagi Official</ShortName>"
                "  <Url type=\"text/html\" template=\"https://kagi.example/search?hl=ru&amp;q={searchTerms}\"/>"
                "  <Url type=\"application/x-suggestions+json\" template=\"https://kagi.example/autosuggest?q={searchTerms}\"/>"
                "</OpenSearchDescription>"));

        const QVariantMap enriched = tracker.suggestedEngines().first().toMap();
        QCOMPARE(enriched.value("name").toString(), QString("Kagi Official"));
        QCOMPARE(enriched.value("suggestionsUrlTemplate").toString(),
                 QString("https://kagi.example/autosuggest?q={searchTerms}"));
        QTRY_COMPARE(mirror.suggestedEngines().first().toMap().value("name").toString(),
                     QString("Kagi Official"));

        // Installing the suggestion saves XML and removes it from both tracker and mirror suggestions
        const QString installedFile = tracker.installSuggestedEngine(
            enriched.value("key").toString(),
            enriched.value("name").toString(),
            enriched.value("urlTemplate").toString(),
            enriched.value("suggestionsUrlTemplate").toString());
        QCOMPARE(installedFile, QString("kagi-official"));
        QCOMPARE(tracker.suggestedEngines().count(), 0);
        QTRY_COMPARE(mirror.suggestedEngines().count(), 0);

        // Dismissing another candidate prevents it from reappearing even on additional searches
        tracker.recordSearchVisit("https://searx.example/search?q=one", "one - SearX");
        tracker.recordSearchVisit("https://searx.example/search?q=two", "two - SearX");
        tracker.recordSearchVisit("https://searx.example/search?q=three", "three - SearX");
        QCOMPARE(tracker.suggestedEngines().count(), 1);
        const QString searxKey = tracker.suggestedEngines().first().toMap().value("key").toString();
        QVERIFY(tracker.dismissSuggestedEngine(searxKey));
        QCOMPARE(tracker.suggestedEngines().count(), 0);
        QCOMPARE(tracker.dismissedSuggestionsCount(), 1);
        QTRY_COMPARE(mirror.dismissedSuggestionsCount(), 1);
        tracker.recordSearchVisit("https://searx.example/search?q=four", "four - SearX");
        QCOMPARE(tracker.suggestedEngines().count(), 0);

        // Restoring dismissed suggestions surfaces SearX again immediately in both instances
        QCOMPARE(tracker.restoreDismissedSuggestions(), 1);
        QCOMPARE(tracker.dismissedSuggestionsCount(), 0);
        QCOMPARE(tracker.suggestedEngines().count(), 1);
        QCOMPARE(tracker.suggestedEngines().first().toMap().value("name").toString(), QString("SearX"));
        QTRY_COMPARE(mirror.suggestedEngines().count(), 1);
        QTRY_COMPARE(mirror.dismissedSuggestionsCount(), 0);
    }
};

QTEST_MAIN(SearchEngineTests)

#include "tst_SearchEngineTests.moc"
