/*
 * Copyright 2015-2016 Canonical Ltd.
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

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtTest/QSignalSpy>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTemporaryFile>
#include <QtSql/QSqlQuery>
#include <QtTest/QtTest>
#include "downloads-model.h"

class DownloadsModelTests : public QObject
{
    Q_OBJECT

private:
    QTemporaryDir homeDir;
    DownloadsModel* model;

private Q_SLOTS:
    void init()
    {
        model = new DownloadsModel;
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
        QVERIFY(roleNames.contains("downloadId"));
        QVERIFY(roleNames.contains("url"));
        QVERIFY(roleNames.contains("path"));
        QVERIFY(roleNames.contains("filename"));
        QVERIFY(roleNames.contains("mimetype"));
        QVERIFY(roleNames.contains("complete"));
        QVERIFY(roleNames.contains("paused"));
        QVERIFY(roleNames.contains("error"));
        QVERIFY(roleNames.contains("created"));
        QVERIFY(roleNames.contains("incognito"));
    }

    void shouldContainAddedEntries()
    {
        QVERIFY(!model->contains(QStringLiteral("testid")));
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""),  QStringLiteral("text/html"), false);
        QVERIFY(model->contains(QStringLiteral("testid")));
    }

    void shouldAddNewEntries()
    {
        QSignalSpy spy(model, SIGNAL(rowsInserted(const QModelIndex&, int, int)));

        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        QCOMPARE(model->rowCount(), 1);
        QCOMPARE(spy.count(), 1);
        QVariantList args = spy.takeFirst();
        QCOMPARE(args.at(0).toInt(), 0);
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(model->data(model->index(0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid"));
        QCOMPARE(model->data(model->index(0), DownloadsModel::Url).toUrl(), QUrl(QStringLiteral("http://example.org/")));
        QCOMPARE(model->data(model->index(0), DownloadsModel::Mimetype).toString(), QStringLiteral("text/plain"));

        model->add(QStringLiteral("testid2"), QUrl(QStringLiteral("http://example.org/pdf")), QStringLiteral(""), QStringLiteral("application/pdf"), false);
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(spy.count(), 1);
        args = spy.takeFirst();
        QCOMPARE(args.at(0).toInt(), 0);
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(model->data(model->index(0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid2"));
        QCOMPARE(model->data(model->index(0), DownloadsModel::Url).toUrl(), QUrl(QStringLiteral("http://example.org/pdf")));
        QCOMPARE(model->data(model->index(0), DownloadsModel::Mimetype).toString(), QStringLiteral("application/pdf"));
    }

    void shouldRemoveCancelled()
    {
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        model->add(QStringLiteral("testid2"), QUrl(QStringLiteral("http://example.org/pdf")), QStringLiteral(""), QStringLiteral("application/pdf"), false);
        model->add(QStringLiteral("testid3"), QUrl(QStringLiteral("https://example.org/secure.png")), QStringLiteral(""), QStringLiteral("image/png"), false);
        QCOMPARE(model->rowCount(), 3);

        model->cancelDownload(QStringLiteral("testid2"));
        QCOMPARE(model->rowCount(), 2);

        model->cancelDownload(QStringLiteral("invalid"));
        QCOMPARE(model->rowCount(), 2);
    }

    void shouldCompleteDownloads()
    {
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        QVERIFY(!model->data(model->index(0, 0), DownloadsModel::Complete).toBool());
        QSignalSpy spy(model, SIGNAL(dataChanged(const QModelIndex&, const QModelIndex&, const QVector<int>&)));

        model->setComplete(QStringLiteral("testid"), true);
        QVERIFY(model->data(model->index(0, 0), DownloadsModel::Complete).toBool());
        QCOMPARE(spy.count(), 1);
        QVariantList args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 0);
        QCOMPARE(args.at(1).toModelIndex().row(), 0);
        QVector<int> roles = args.at(2).value<QVector<int> >();
        QCOMPARE(roles.size(), 1);
        QCOMPARE(roles.at(0), (int) DownloadsModel::Complete);

        model->setComplete(QStringLiteral("testid"), true);
        QVERIFY(model->data(model->index(0, 0), DownloadsModel::Complete).toBool());
        QVERIFY(spy.isEmpty());

        model->setComplete(QStringLiteral("testid"), false);
        QVERIFY(!model->data(model->index(0, 0), DownloadsModel::Complete).toBool());
        QCOMPARE(spy.count(), 1);
        args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 0);
        QCOMPARE(args.at(1).toModelIndex().row(), 0);
        roles = args.at(2).value<QVector<int> >();
        QCOMPARE(roles.size(), 1);
        QCOMPARE(roles.at(0), (int) DownloadsModel::Complete);
    }

    void shouldSetError()
    {
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        QVERIFY(model->data(model->index(0, 0), DownloadsModel::Error).toString().isEmpty());
        QSignalSpy spy(model, SIGNAL(dataChanged(const QModelIndex&, const QModelIndex&, const QVector<int>&)));

        model->setError(QStringLiteral("testid"), QStringLiteral("foo"));
        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::Error).toString(), QStringLiteral("foo"));
        QCOMPARE(spy.count(), 1);
        QVariantList args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 0);
        QCOMPARE(args.at(1).toModelIndex().row(), 0);
        QVector<int> roles = args.at(2).value<QVector<int> >();
        QCOMPARE(roles.size(), 1);
        QCOMPARE(roles.at(0), (int) DownloadsModel::Error);

        model->setError(QStringLiteral("testid"), QStringLiteral("foo"));
        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::Error).toString(), QStringLiteral("foo"));
        QVERIFY(spy.isEmpty());

        model->setError(QStringLiteral("testid"), QString("bar"));
        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::Error).toString(), QStringLiteral("bar"));
        QCOMPARE(spy.count(), 1);
        args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 0);
        QCOMPARE(args.at(1).toModelIndex().row(), 0);
        roles = args.at(2).value<QVector<int> >();
        QCOMPARE(roles.size(), 1);
        QCOMPARE(roles.at(0), (int) DownloadsModel::Error);
    }

    void shouldPauseAndResumeDownload()
    {
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        QVERIFY(!model->data(model->index(0, 0), DownloadsModel::Paused).toBool());
        QSignalSpy spy(model, SIGNAL(dataChanged(const QModelIndex&, const QModelIndex&, const QVector<int>&)));

        model->pauseDownload(QStringLiteral("testid"));
        QVERIFY(model->data(model->index(0, 0), DownloadsModel::Paused).toBool());
        QCOMPARE(spy.count(), 1);
        QVariantList args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 0);
        QCOMPARE(args.at(1).toModelIndex().row(), 0);
        QVector<int> roles = args.at(2).value<QVector<int> >();
        QCOMPARE(roles.size(), 1);
        QCOMPARE(roles.at(0), (int) DownloadsModel::Paused);

        model->pauseDownload(QStringLiteral("testid"));
        QVERIFY(model->data(model->index(0, 0), DownloadsModel::Paused).toBool());
        QVERIFY(spy.isEmpty());

        model->resumeDownload(QStringLiteral("testid"));
        QVERIFY(!model->data(model->index(0, 0), DownloadsModel::Paused).toBool());
        QCOMPARE(spy.count(), 1);
        args = spy.takeFirst();
        QCOMPARE(args.at(0).toModelIndex().row(), 0);
        QCOMPARE(args.at(1).toModelIndex().row(), 0);
        roles = args.at(2).value<QVector<int> >();
        QCOMPARE(roles.size(), 1);
        QCOMPARE(roles.at(0), (int) DownloadsModel::Paused);
    }

    void shouldKeepEntriesSortedChronologically()
    {
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        model->add(QStringLiteral("testid2"), QUrl(QStringLiteral("http://example.org/pdf")), QStringLiteral(""), QStringLiteral("application/pdf"), false);
        model->add(QStringLiteral("testid3"), QUrl(QStringLiteral("https://example.org/secure.png")), QStringLiteral(""), QStringLiteral("image/png"), false);

        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid3"));
        QCOMPARE(model->data(model->index(1, 0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid2"));
        QCOMPARE(model->data(model->index(2, 0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid"));
    }

    void shouldReturnData()
    {
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        QVERIFY(!model->data(QModelIndex(), DownloadsModel::DownloadId).isValid());
        QVERIFY(!model->data(model->index(-1, 0), DownloadsModel::DownloadId).isValid());
        QVERIFY(!model->data(model->index(3, 0), DownloadsModel::DownloadId).isValid());
        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid"));
        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::Url).toUrl(), QUrl(QStringLiteral("http://example.org/")));
        QCOMPARE(model->data(model->index(0, 0), DownloadsModel::Mimetype).toString(), QStringLiteral("text/plain"));
        QVERIFY(model->data(model->index(0, 0), DownloadsModel::Created).toDateTime() <= QDateTime::currentDateTime());
        QVERIFY(!model->data(model->index(0, 0), DownloadsModel::Complete).toBool());
        QVERIFY(!model->data(model->index(0, 0), DownloadsModel::Incognito).toBool());
        QVERIFY(!model->data(model->index(0, 0), -1).isValid());
    }

    void shouldReturnDatabasePath()
    {
        QCOMPARE(model->databasePath(), QStringLiteral(":memory:"));
    }

    void shouldNotifyWhenSettingDatabasePath()
    {
        QSignalSpy spyPath(model, SIGNAL(databasePathChanged()));
        QSignalSpy spyReset(model, SIGNAL(modelReset()));

        model->setDatabasePath(QStringLiteral(":memory:"));
        QVERIFY(spyPath.isEmpty());
        QVERIFY(spyReset.isEmpty());

        model->setDatabasePath(QStringLiteral(""));
        QCOMPARE(spyPath.count(), 1);
        QCOMPARE(spyReset.count(), 1);
        QCOMPARE(model->databasePath(), QStringLiteral(":memory:"));
    }

    void shouldSerializeOnDisk()
    {
        QTemporaryFile tempFile;
        tempFile.open();
        QString fileName = tempFile.fileName();
        delete model;
        model = new DownloadsModel;
        model->setDatabasePath(fileName);
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        model->add(QStringLiteral("testid2"), QUrl(QStringLiteral("http://example.org/pdf")), QStringLiteral(""), QStringLiteral("application/pdf"), false);
        model->add(QStringLiteral("testid3"), QUrl(QStringLiteral("http://example.org/incognito.pdf")), QStringLiteral(""), QStringLiteral("application/pdf"), true);
        QCOMPARE(model->rowCount(), 3);
        delete model;
        model = new DownloadsModel;
        model->setDatabasePath(fileName);
        model->fetchMore();
        QCOMPARE(model->rowCount(), 2);
    }

    void shouldCountNumberOfEntries()
    {
        QCOMPARE(model->property("count").toInt(), 0);
        QCOMPARE(model->rowCount(), 0);
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        QCOMPARE(model->property("count").toInt(), 1);
        QCOMPARE(model->rowCount(), 1);
        model->add(QStringLiteral("testid2"), QUrl(QStringLiteral("http://example.org/pdf")), QStringLiteral(""), QStringLiteral("application/pdf"), false);
        QCOMPARE(model->property("count").toInt(), 2);
        QCOMPARE(model->rowCount(), 2);
        model->add(QStringLiteral("testid3"), QUrl(QStringLiteral("https://example.org/secure.png")), QStringLiteral(""), QStringLiteral("image/png"), false);
        QCOMPARE(model->property("count").toInt(), 3);
        QCOMPARE(model->rowCount(), 3);
    }

    void shouldPruneIncognitoDownloads()
    {
        model->add(QStringLiteral("testid1"), QUrl(QStringLiteral("http://example.org/1")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        model->add(QStringLiteral("testid2"), QUrl(QStringLiteral("http://example.org/2")), QStringLiteral(""), QStringLiteral("text/plain"), true);
        model->add(QStringLiteral("testid3"), QUrl(QStringLiteral("http://example.org/3")), QStringLiteral(""), QStringLiteral("text/plain"), false);
        model->add(QStringLiteral("testid4"), QUrl(QStringLiteral("http://example.org/4")), QStringLiteral(""), QStringLiteral("text/plain"), true);
        QCOMPARE(model->rowCount(), 4);
        QSignalSpy spyRowsRemoved(model, SIGNAL(rowsRemoved(const QModelIndex&, int, int)));
        QSignalSpy spyRowCountChanged(model, SIGNAL(rowCountChanged()));
        model->pruneIncognitoDownloads();
        QCOMPARE(model->rowCount(), 2);
        QCOMPARE(model->data(model->index(0), DownloadsModel::DownloadId).toString(), QStringLiteral("testid3"));
        QCOMPARE(model->data(model->index(1), DownloadsModel::DownloadId).toString(), QStringLiteral("testid1"));
        QCOMPARE(spyRowsRemoved.count(), 2);
        QCOMPARE(spyRowCountChanged.count(), 2);
    }

    void shouldDeleteDownload()
    {
        // Need a file saved on disk to allow deleting it
        QTemporaryFile tempFile(QStringLiteral("XXXXXX.txt"));
        tempFile.open();
        tempFile.write(QByteArray("foo bar baz"));
        tempFile.close();
        QString filePath = tempFile.fileName();
        QString fileName = QFileInfo(filePath).fileName();
        model->add(QStringLiteral("testid"), QUrl(QStringLiteral("http://example.org/")), filePath, QStringLiteral("text/plain"), false);
        QString path = model->data(model->index(0), DownloadsModel::Path).toString();
        QVERIFY(QFile::exists(path));

        QSignalSpy spyRowsRemoved(model, SIGNAL(rowsRemoved(const QModelIndex&, int, int)));
        QSignalSpy spyRowCount(model, SIGNAL(rowCountChanged()));
        model->deleteDownload(path);
        QCOMPARE(spyRowsRemoved.count(), 1);
        QVariantList args = spyRowsRemoved.takeFirst();
        QVERIFY(!args.at(0).toModelIndex().isValid());
        QCOMPARE(args.at(1).toInt(), 0);
        QCOMPARE(args.at(2).toInt(), 0);
        QCOMPARE(spyRowCount.count(), 1);
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(!QFile::exists(path));
    }

    void shouldSyncAcrossInstancesAndPreserveIncognito()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = tempDir.filePath(QStringLiteral("downloads.sqlite"));
        const QString file1Path = tempDir.filePath(QStringLiteral("a.bin"));
        const QString file2Path = tempDir.filePath(QStringLiteral("b.bin"));
        const QString errPath = tempDir.filePath(QStringLiteral("err.bin"));
        const QString incogPath = tempDir.filePath(QStringLiteral("secret.bin"));

        auto writeDummy = [](const QString& p) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("payload");
            f.close();
        };
        writeDummy(file1Path);
        writeDummy(file2Path);
        writeDummy(errPath);
        writeDummy(incogPath);

        {
            DownloadsModel model1;
            DownloadsModel model2;
            model1.setDatabasePath(dbPath);
            model2.setDatabasePath(dbPath);

            const auto roles = model2.roleNames();
            const int completeRole = roles.key(QByteArrayLiteral("complete"), -1);
            const int pausedRole = roles.key(QByteArrayLiteral("paused"), -1);
            const int errorRole = roles.key(QByteArrayLiteral("error"), -1);
            const int activeRemotelyRole = roles.key(QByteArrayLiteral("activeRemotely"), -1);
            QVERIFY(completeRole >= 0);
            QVERIFY(pausedRole >= 0);
            QVERIFY(errorRole >= 0);
            QVERIFY(activeRemotelyRole >= 0);

            auto findRowByPath = [&roles](const DownloadsModel& m, const QString& p) -> int {
                const int pathRole = roles.key(QByteArrayLiteral("path"), -1);
                for (int r = 0; r < m.rowCount(); ++r) {
                    if (m.data(m.index(r, 0), pathRole).toString() == p) {
                        return r;
                    }
                }
                return -1;
            };

            // Add in instance 1 -> live sync to instance 2
            model1.add(QStringLiteral("dl-1"), QUrl(QStringLiteral("https://example.com/a.bin")),
                       file1Path, QStringLiteral("application/octet-stream"), false);
            QTRY_VERIFY(model2.contains(QStringLiteral("dl-1")));
            QCOMPARE(model2.rowCount(), 1);
            int row1 = findRowByPath(model2, file1Path);
            QVERIFY(row1 >= 0);
            QCOMPARE(model2.data(model2.index(row1, 0), completeRole).toBool(), false);
            QCOMPARE(model2.data(model2.index(row1, 0), pausedRole).toBool(), false);

            // Incognito download stays local to instance 2 and is never persisted/synced
            model2.add(QStringLiteral("dl-incog"), QUrl(QStringLiteral("https://example.com/secret.bin")),
                       incogPath, QStringLiteral("application/octet-stream"), true);
            QCOMPARE(model2.rowCount(), 2);
            QTest::qWait(50);
            QVERIFY(!model1.contains(QStringLiteral("dl-incog")));
            QCOMPARE(model1.rowCount(), 1);

            // Pause, resume, complete in instance 1 -> syncs to instance 2 while preserving incognito
            model1.pauseDownload(QStringLiteral("dl-1"));
            QTRY_VERIFY([&]() {
                int r = findRowByPath(model2, file1Path);
                return r >= 0 && model2.data(model2.index(r, 0), pausedRole).toBool();
            }());
            model1.resumeDownload(QStringLiteral("dl-1"));
            QTRY_VERIFY([&]() {
                int r = findRowByPath(model2, file1Path);
                return r >= 0 && !model2.data(model2.index(r, 0), pausedRole).toBool();
            }());
            model1.setComplete(QStringLiteral("dl-1"), true);
            QTRY_VERIFY([&]() {
                int r = findRowByPath(model2, file1Path);
                return r >= 0 && model2.data(model2.index(r, 0), completeRole).toBool();
            }());
            QVERIFY(model2.contains(QStringLiteral("dl-incog")));
            QCOMPARE(model2.rowCount(), 2);

            // Error + cancel sync from instance 1 -> instance 2
            model1.add(QStringLiteral("dl-err"), QUrl(QStringLiteral("https://example.com/err.bin")),
                       errPath, QStringLiteral("application/octet-stream"), false);
            QTRY_VERIFY(model2.contains(QStringLiteral("dl-err")));
            model1.setError(QStringLiteral("dl-err"), QStringLiteral("network error"));
            QTRY_VERIFY([&]() {
                int r = findRowByPath(model2, errPath);
                return r >= 0 && model2.data(model2.index(r, 0), errorRole).toString() == QStringLiteral("network error");
            }());
            model1.cancelDownload(QStringLiteral("dl-err"));
            QTRY_VERIFY(!model2.contains(QStringLiteral("dl-err")));
            QVERIFY(model2.contains(QStringLiteral("dl-incog")));

            // Reverse direction: instance 2 -> instance 1 add, complete, delete
            model2.add(QStringLiteral("dl-2"), QUrl(QStringLiteral("https://example.com/b.bin")),
                       file2Path, QStringLiteral("application/octet-stream"), false);
            QTRY_VERIFY(model1.contains(QStringLiteral("dl-2")));
            model2.setComplete(QStringLiteral("dl-2"), true);
            QTRY_VERIFY([&]() {
                int r = findRowByPath(model1, file2Path);
                return r >= 0 && model1.data(model1.index(r, 0), completeRole).toBool();
            }());
            model2.deleteDownload(file2Path);
            QTRY_VERIFY(!model1.contains(QStringLiteral("dl-2")));
            QVERIFY(!QFile::exists(file2Path));

            // Prune incognito on instance 2
            model2.pruneIncognitoDownloads();
            QVERIFY(!model2.contains(QStringLiteral("dl-incog")));
            QCOMPARE(model2.rowCount(), 1);

            // New 3rd instance picks up cloned state cleanly
            DownloadsModel model3;
            model3.setDatabasePath(dbPath);
            QCOMPARE(model3.rowCount(), 1);
            QVERIFY(model3.contains(QStringLiteral("dl-1")));
            QVERIFY(!model3.contains(QStringLiteral("dl-incog")));
            model3.syncNow();
            QCOMPARE(model3.rowCount(), 1);
            QCOMPARE(model3.data(model3.index(0, 0), activeRemotelyRole).toBool(), false);
        }
    }

    void shouldMigrateLegacySchemaWithoutOwnerPid()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = tempDir.filePath(QStringLiteral("legacy-downloads.sqlite"));
        const QString oldFilePath = tempDir.filePath(QStringLiteral("old.bin"));
        {
            QFile oldFile(oldFilePath);
            QVERIFY(oldFile.open(QIODevice::WriteOnly));
            oldFile.write("legacy");
        }
        {
            QSqlDatabase legacyDb = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("legacy-dl-conn"));
            legacyDb.setDatabaseName(dbPath);
            QVERIFY(legacyDb.open());
            {
                QSqlQuery q(legacyDb);
                QVERIFY(q.exec(QStringLiteral(
                    "CREATE TABLE downloads (downloadId VARCHAR, url VARCHAR, path VARCHAR, "
                    "mimetype VARCHAR, complete BOOL, paused BOOL, error VARCHAR, "
                    "created DATETIME DEFAULT CURRENT_TIMESTAMP);")));
                q.prepare(QStringLiteral(
                    "INSERT INTO downloads (downloadId, url, path, mimetype, complete, paused, error) "
                    "VALUES ('old-1', 'https://example.com/old.bin', ?, 'application/octet-stream', 1, 0, '');"));
                q.addBindValue(oldFilePath);
                QVERIFY(q.exec());
            }
            legacyDb.close();
        }
        QSqlDatabase::removeDatabase(QStringLiteral("legacy-dl-conn"));

        {
            DownloadsModel model1;
            model1.setDatabasePath(dbPath);
            QCOMPARE(model1.rowCount(), 1);
            QVERIFY(model1.contains(QStringLiteral("old-1")));
            const int activeRemotelyRole = model1.roleNames().key(QByteArrayLiteral("activeRemotely"), -1);
            QVERIFY(activeRemotelyRole >= 0);
            QCOMPARE(model1.data(model1.index(0, 0), activeRemotelyRole).toBool(), false);

            DownloadsModel model2;
            model2.setDatabasePath(dbPath);
            model1.add(QStringLiteral("new-2"), QUrl(QStringLiteral("https://example.com/new.bin")),
                       QStringLiteral("/tmp/new.bin"), QStringLiteral("application/octet-stream"), false);
            QTRY_VERIFY(model2.contains(QStringLiteral("new-2")));
        }
    }

    void shouldSyncIncognitoBackingSeparatelyFromNormalBacking()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString normalDb = tempDir.filePath(QStringLiteral("downloads.sqlite"));
        const QString incDb = tempDir.filePath(QStringLiteral("inc-downloads.sqlite"));
        const QString normFile = tempDir.filePath(QStringLiteral("norm.bin"));
        const QString incFile1 = tempDir.filePath(QStringLiteral("inc1.bin"));
        const QString incFile2 = tempDir.filePath(QStringLiteral("inc2.bin"));

        for (const QString& p : {normFile, incFile1, incFile2}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("data");
        }

        {
            DownloadsModel model1;
            DownloadsModel model2;
            DownloadsModel normalOnlyModel;
            model1.setDatabasePath(normalDb);
            model2.setDatabasePath(normalDb);
            normalOnlyModel.setDatabasePath(normalDb);

            model1.setIncognitoDatabasePath(incDb);
            model2.setIncognitoDatabasePath(incDb);

            model1.add(QStringLiteral("norm-1"), QUrl(QStringLiteral("https://example.com/norm.bin")),
                       normFile, QStringLiteral("application/octet-stream"), false);
            QTRY_VERIFY(model2.contains(QStringLiteral("norm-1")));
            QTRY_VERIFY(normalOnlyModel.contains(QStringLiteral("norm-1")));

            model1.add(QStringLiteral("inc-1"), QUrl(QStringLiteral("https://example.com/inc1.bin")),
                       incFile1, QStringLiteral("application/octet-stream"), true);
            QTRY_VERIFY(model2.contains(QStringLiteral("inc-1")));
            QTest::qWait(50);
            QVERIFY(!normalOnlyModel.contains(QStringLiteral("inc-1")));

            model2.setComplete(QStringLiteral("inc-1"), true);
            const int completeRole = model1.roleNames().key(QByteArrayLiteral("complete"), -1);
            const int idRole = model1.roleNames().key(QByteArrayLiteral("downloadId"), -1);
            const int incRole = model1.roleNames().key(QByteArrayLiteral("incognito"), -1);
            QTRY_VERIFY([&]() {
                for (int r = 0; r < model1.rowCount(); ++r) {
                    if (model1.data(model1.index(r, 0), idRole).toString() == QLatin1String("inc-1")) {
                        return model1.data(model1.index(r, 0), completeRole).toBool()
                            && model1.data(model1.index(r, 0), incRole).toBool();
                    }
                }
                return false;
            }());

            model2.add(QStringLiteral("inc-2"), QUrl(QStringLiteral("https://example.com/inc2.bin")),
                       incFile2, QStringLiteral("application/octet-stream"), true);
            QTRY_VERIFY(model1.contains(QStringLiteral("inc-2")));
            model2.deleteDownload(incFile2);
            QTRY_VERIFY(!model1.contains(QStringLiteral("inc-2")));
            QVERIFY(!QFile::exists(incFile2));

            DownloadsModel lateIncognitoModel;
            lateIncognitoModel.setDatabasePath(normalDb);
            lateIncognitoModel.setIncognitoDatabasePath(incDb);
            QVERIFY(lateIncognitoModel.contains(QStringLiteral("inc-1")));
            QVERIFY(lateIncognitoModel.contains(QStringLiteral("norm-1")));

            model1.pruneIncognitoDownloads();
            model1.setIncognitoDatabasePath(QString());
            QVERIFY(!model1.contains(QStringLiteral("inc-1")));
            QVERIFY(model1.contains(QStringLiteral("norm-1")));
            QVERIFY(!normalOnlyModel.contains(QStringLiteral("inc-1")));
        }
    }

    void shouldCleanPartialFileAndEmitRemoteCancellationRequest()
    {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString dbPath = tempDir.filePath(QStringLiteral("downloads.sqlite"));
        const QString partialPath = tempDir.filePath(QStringLiteral("partial.bin"));
        const QString crdownloadPath = partialPath + QStringLiteral(".crdownload");
        for (const QString& p : {partialPath, crdownloadPath}) {
            QFile f(p);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("partial-data");
        }

        DownloadsModel ownerModel;
        DownloadsModel peerModel;
        ownerModel.setDatabasePath(dbPath);
        peerModel.setDatabasePath(dbPath);

        QSignalSpy cancelSpy(&ownerModel, &DownloadsModel::downloadCancellationRequested);

        ownerModel.add(QStringLiteral("dl-remote-cancel"),
                       QUrl(QStringLiteral("https://example.com/partial.bin")),
                       partialPath,
                       QStringLiteral("application/octet-stream"),
                       false);
        QTRY_VERIFY(peerModel.contains(QStringLiteral("dl-remote-cancel")));

        peerModel.cancelDownload(QStringLiteral("dl-remote-cancel"));
        QVERIFY(!peerModel.contains(QStringLiteral("dl-remote-cancel")));
        QVERIFY(!QFile::exists(partialPath));
        QVERIFY(!QFile::exists(crdownloadPath));

        QTRY_COMPARE(cancelSpy.count(), 1);
        QCOMPARE(cancelSpy.takeFirst().at(0).toString(), QStringLiteral("dl-remote-cancel"));
        QVERIFY(!ownerModel.contains(QStringLiteral("dl-remote-cancel")));
    }
};

QTEST_MAIN(DownloadsModelTests)
#include "tst_DownloadsModelTests.moc"
