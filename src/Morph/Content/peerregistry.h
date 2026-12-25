#ifndef MORPH_CONTENT_PEERREGISTRY_H
#define MORPH_CONTENT_PEERREGISTRY_H

#include "contenthandler.h"
#include "contenttype.h"

#include <QByteArray>
#include <QList>
#include <QMetaType>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>
#include <QUrl>

/**
 * Pure Qt 6 / Freedesktop XDG peer registry: discovers share/open/import peers
 * from XDG .desktop files and built-in Qt handlers (QClipboard, QFileDialog,
 * Morph Browser), and launches external apps with a sanitized child environment.
 */
class PeerRegistry
{
public:
    enum class SourceKind {
        BuiltinClipboard,
        BuiltinFilePicker,
        DesktopApp
    };

    struct ItemPayload {
        QUrl url;
        QString text;
        QString name;
    };

    struct PeerInfo {
        QString id;
        QString name;
        QString iconName;
        QByteArray iconData;
        QString desktopFile;
        QString execLine;
        QStringList mimeTypes;
        SourceKind kind = SourceKind::DesktopApp;
        bool isDefault = false;
    };

    static PeerRegistry &instance();

    QList<PeerInfo> findPeers(ContentHandler::Handler handler,
                              ContentType::Type type,
                              const QString &explicitMimeType = QString());
    PeerInfo peerForId(const QString &appId, ContentHandler::Handler handler = ContentHandler::Share);

    bool executePeerAction(const PeerInfo &peer,
                           ContentHandler::Handler handler,
                           ContentType::Type type,
                           const QList<ItemPayload> &items);

private:
    PeerRegistry() = default;

    QList<PeerInfo> loadDesktopApps();
    PeerInfo findMatchingDesktopApp(const QString &peerId, const QList<PeerInfo> &apps) const;
    bool matchesMimeList(const QStringList &appMimes, const QStringList &wantedMimes) const;
    QProcessEnvironment sanitizedChildEnvironment() const;
    QStringList buildExecArguments(const PeerInfo &peer,
                                   ContentHandler::Handler handler,
                                   ContentType::Type type,
                                   const QList<ItemPayload> &items,
                                   QString &programOut) const;
    QString writeTempSharedText(const QString &text, const QString &suggestedName) const;
    QString buildMailtoUri(const QList<ItemPayload> &items, ContentType::Type type) const;

    QList<PeerInfo> m_cachedApps;
    qint64 m_cacheTimestampMs = 0;
};

#endif // MORPH_CONTENT_PEERREGISTRY_H
