/*
 * Copyright 2013-2014 Canonical Ltd.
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
#include <QtCore/QTemporaryDir>
#include <QtCore/QTemporaryFile>
#include <QtTest/QSignalSpy>
#include <QtTest/QtTest>

// local
#include "bookmarks-folderlist-model.h"
#include "bookmarks-model.h"

class BookmarksModelTests : public QObject
{
    Q_OBJECT

private:
    BookmarksModel* model;

private Q_SLOTS:
    void init()
    {
        model = new BookmarksModel;
        model->setDatabasePath(":memory:");
    }

    void cleanup()
    {
        delete model;
    }

    void shouldBeInitiallyEmpty()
    {
        QCOMPARE(model->rowCount(), 0);
    }

    void shouldExposeRoleNames()
    {
        QList<QByteArray> roleNames = model->roleNames().values();
        QVERIFY(roleNames.contains("url"));
        QVERIFY(roleNames.contains("title"));
        QVERIFY(roleNames.contains("icon"));
        QVERIFY(roleNames.contains("created"));
        QVERIFY(roleNames.contains("folder"));
    }

    void shouldAddNewEntries()
    {
        QSignalSpy spy(model, SIGNAL(rowsInserted(QModelIndex, int, int)));

        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(spy.count(), 1);
        QVariantList args = spy.takeFirst();
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(args.at(2).toInt(), 0);

        model->add(QUrl("http://wikipedia.org/"), "Wikipedia", QUrl(), "");
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(spy.count(), 1);
        args = spy.takeFirst();
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(args.at(2).toInt(), 0);

        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl(), "");
        QCOMPARE(model->rowCount(), 3);
        QCOMPARE(spy.count(), 1);
        args = spy.takeFirst();
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(args.at(2).toInt(), 0);

        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        QCOMPARE(model->rowCount(), 3);
        QVERIFY(spy.isEmpty());
    }

    void shouldRemoveEntries()
    {
        QSignalSpy spy(model, SIGNAL(rowsRemoved(QModelIndex, int, int)));
        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        model->add(QUrl("http://wikipedia.org/"), "Wikipedia", QUrl(), "");
        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl(), "");
        QCOMPARE(model->rowCount(), 3);
        QVERIFY(spy.isEmpty());

        model->remove(QUrl("http://ubuntu.com/"));
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(spy.count(), 1);
        QVariantList args = spy.takeFirst();
        // Model is chronologically sorted so deleting the last entry added
        // actually deletes the first item in the model
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(args.at(2).toInt(), 0);

        model->remove(QUrl("http://ubuntu.com/"));
        QCOMPARE(model->rowCount(), 2);
        QVERIFY(spy.isEmpty());
    }

    void shouldUpdateEntries()
    {
        QSignalSpy spy(model, SIGNAL(dataChanged(const QModelIndex&, const QModelIndex&, const QVector<int>&)));
        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl(), "");
        QCOMPARE(model->rowCount(), 2);
        QVERIFY(spy.isEmpty());

        model->update(QUrl("http://example.org/"), "New Domain Title", "SampleFolder");
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(spy.count(), 1);
        QList<QVariant> args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 1);
        QCOMPARE(args.at(1).toModelIndex().row(), 1);
        QVector<int> roles = args.at(2).value<QVector<int> >();
        QVERIFY(roles.size() >= 2);
        QVERIFY(roles.contains(BookmarksModel::Title));
        QVERIFY(roles.contains(BookmarksModel::Folder));

        QCOMPARE(model->data(model->index(1, 0), BookmarksModel::Url).toUrl(), QUrl("http://example.org/"));
        QCOMPARE(model->data(model->index(1, 0), BookmarksModel::Title).toString(), QString("New Domain Title"));
        QCOMPARE(model->data(model->index(1, 0), BookmarksModel::Icon).toUrl(), QUrl(""));
        QCOMPARE(model->data(model->index(1, 0), BookmarksModel::Folder).toString(), QString("SampleFolder"));

        QCOMPARE(model->data(model->index(0, 0), BookmarksModel::Url).toUrl(), QUrl("http://ubuntu.com/"));
    }

    void shouldContainEntries()
    {
        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl(), "");

        QVERIFY(model->contains(QUrl("http://ubuntu.com/")));
        QVERIFY(!model->contains(QUrl("http://wikipedia.org/")));
    }

    void shouldKeepEntriesSortedChronologically()
    {
        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl(), "");
        model->add(QUrl("http://wikipedia.org/"), "Wikipedia", QUrl(), "");
        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");

        QCOMPARE(model->data(model->index(0, 0), BookmarksModel::Url).toUrl(), QUrl("http://example.org/"));
        QCOMPARE(model->data(model->index(1, 0), BookmarksModel::Url).toUrl(), QUrl("http://wikipedia.org/"));
        QCOMPARE(model->data(model->index(2, 0), BookmarksModel::Url).toUrl(), QUrl("http://ubuntu.com/"));
    }

    void shouldReturnData()
    {
        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl("image://webicon/123"), "SampleFolder");
        QVERIFY(!model->data(QModelIndex(), BookmarksModel::Url).isValid());
        QVERIFY(!model->data(model->index(-1, 0), BookmarksModel::Url).isValid());
        QVERIFY(!model->data(model->index(3, 0), BookmarksModel::Url).isValid());
        QCOMPARE(model->data(model->index(0, 0), BookmarksModel::Url).toUrl(), QUrl("http://ubuntu.com/"));
        QCOMPARE(model->data(model->index(0, 0), BookmarksModel::Title).toString(), QString("Ubuntu"));
        QCOMPARE(model->data(model->index(0, 0), BookmarksModel::Icon).toUrl(), QUrl("image://webicon/123"));
        QVERIFY(model->data(model->index(0, 0), BookmarksModel::Created).toDateTime() <= QDateTime::currentDateTime());
        QCOMPARE(model->data(model->index(0, 0), BookmarksModel::Folder).toString(), QString("SampleFolder"));
        QVERIFY(!model->data(model->index(0, 0), BookmarksModel::Folder + 1).isValid());
    }

    void shouldReturnDatabasePath()
    {
        QCOMPARE(model->databasePath(), QString(":memory:"));
    }

    void shouldNotifyWhenSettingDatabasePath()
    {
        QSignalSpy spyPath(model, SIGNAL(databasePathChanged()));
        QSignalSpy spyReset(model, SIGNAL(modelReset()));

        model->setDatabasePath(":memory:");
        QVERIFY(spyPath.isEmpty());
        QVERIFY(spyReset.isEmpty());

        model->setDatabasePath("");
        QCOMPARE(spyPath.count(), 1);
        QCOMPARE(spyReset.count(), 1);
        QCOMPARE(model->databasePath(), QString(":memory:"));
    }

    void shouldSerializeOnDisk()
    {
        QSKIP("Broken on focal");
        QTemporaryFile tempFile;
        tempFile.open();
        QString fileName = tempFile.fileName();
        delete model;
        model = new BookmarksModel;
        model->setDatabasePath(fileName);
        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        model->add(QUrl("http://ubuntu.com/"), "Ubuntu", QUrl(), "");
        delete model;
        model = new BookmarksModel;
        model->setDatabasePath(fileName);
        QCOMPARE(model->rowCount(), 2);
    }

    void shouldCountNumberOfEntries()
    {
        QSignalSpy spyCount(model, SIGNAL(rowCountChanged()));
        QCOMPARE(model->property("count").toInt(), 0);
        model->add(QUrl("http://example.org/"), "Example Domain", QUrl(), "");
        QCOMPARE(model->property("count").toInt(), 1);
        QCOMPARE(spyCount.count(), 1);
        model->add(QUrl("http://example.com/"), "Example Domain", QUrl(), "");
        QCOMPARE(model->property("count").toInt(), 2);
        QCOMPARE(spyCount.count(), 2);
        model->remove(QUrl("http://example.com/"));
        QCOMPARE(model->property("count").toInt(), 1);
        QCOMPARE(spyCount.count(), 3);
    }

    void shouldPopulateModelWithExistingFolders()
    {
        QTemporaryFile tempFile;
        tempFile.open();
        QString fileName = tempFile.fileName();
        delete model;
        model = new BookmarksModel;
        QSignalSpy spy(model, SIGNAL(folderAdded(QString)));
        model->setDatabasePath(fileName);
        model->addFolder("SampleFolder");
        model->addFolder("AnotherFolder");
        // The empty folder is added by default
        QCOMPARE(spy.count(), 3);
        QCOMPARE(model->folders().count(), 3);
        delete model;
        model = new BookmarksModel;
        QSignalSpy spyPopulate(model, SIGNAL(folderAdded(QString)));
        model->setDatabasePath(fileName);
        QCOMPARE(spyPopulate.count(), 3);
        QCOMPARE(model->folders().count(), 3);
    }

    void shouldSyncLiveAcrossMultipleInstances()
    {
        QTemporaryDir rtDir;
        QTemporaryDir dbDir;
        QVERIFY(rtDir.isValid() && dbDir.isValid());
        const QByteArray prevRuntime = qgetenv("XDG_RUNTIME_DIR");
        qputenv("XDG_RUNTIME_DIR", rtDir.path().toUtf8());

        const QString dbPath = dbDir.path() + QStringLiteral("/bookmarks.sqlite");
        {
            BookmarksModel m1;
            BookmarksModel m2;
            BookmarksFolderListModel folderList2;
            folderList2.setSourceModel(&m2);

            m1.setDatabasePath(dbPath);
            m2.setDatabasePath(dbPath);

            const QUrl u1(QStringLiteral("https://example.org/page1"));
            const QUrl icon1(QStringLiteral("https://example.org/favicon.ico"));
            m1.add(u1, QStringLiteral("Site 1"), icon1, QStringLiteral("Work"));

            QTRY_COMPARE_WITH_TIMEOUT(m2.rowCount(), 1, 3000);
            QVERIFY(m2.contains(u1));
            QCOMPARE(m2.data(m2.index(0, 0), BookmarksModel::Title).toString(), QStringLiteral("Site 1"));
            QCOMPARE(m2.data(m2.index(0, 0), BookmarksModel::Folder).toString(), QStringLiteral("Work"));
            QVERIFY(m2.folders().contains(QStringLiteral("Work")));
            QVERIFY(folderList2.indexOf(QStringLiteral("Work")) != -1);

            m2.update(u1, QStringLiteral("Site 1 Renamed"), QStringLiteral("Personal"));
            QTRY_COMPARE_WITH_TIMEOUT(
                m1.data(m1.index(0, 0), BookmarksModel::Title).toString(),
                QStringLiteral("Site 1 Renamed"),
                3000);
            QCOMPARE(m1.data(m1.index(0, 0), BookmarksModel::Folder).toString(), QStringLiteral("Personal"));

            const QUrl uRace1(QStringLiteral("https://race-a.example/"));
            const QUrl uRace2(QStringLiteral("https://race-b.example/"));
            m1.add(uRace1, QStringLiteral("Race A"), QUrl(), QString());
            m2.add(uRace2, QStringLiteral("Race B"), QUrl(), QString());
            QTRY_VERIFY_WITH_TIMEOUT(m1.rowCount() == 3 && m2.rowCount() == 3, 3000);
            QVERIFY(m1.contains(uRace2) && m2.contains(uRace1));

            m1.remove(u1);
            QTRY_COMPARE_WITH_TIMEOUT(m2.rowCount(), 2, 3000);
            QVERIFY(!m2.contains(u1));
        }

        if (prevRuntime.isEmpty()) {
            qunsetenv("XDG_RUNTIME_DIR");
        } else {
            qputenv("XDG_RUNTIME_DIR", prevRuntime);
        }
    }
};

QTEST_MAIN(BookmarksModelTests)
#include "tst_BookmarksModelTests.moc"
