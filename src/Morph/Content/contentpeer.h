#ifndef MORPH_CONTENT_CONTENTPEER_H
#define MORPH_CONTENT_CONTENTPEER_H

#include "contenthandler.h"
#include "contentstore.h"
#include "contenttransfer.h"
#include "contenttype.h"
#include "peerregistry.h"

#include <QObject>
#include <QString>

/**
 * Represents a target or source application peer capable of handling a ContentType.
 */
class ContentPeer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString appId READ appId WRITE setAppId NOTIFY appIdChanged)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(ContentHandler::Handler handler READ handler WRITE setHandler NOTIFY handlerChanged)
    Q_PROPERTY(ContentType::Type contentType READ contentType WRITE setContentType NOTIFY contentTypeChanged)
    Q_PROPERTY(ContentTransfer::SelectionType selectionType READ selectionType WRITE setSelectionType NOTIFY selectionTypeChanged)
    Q_PROPERTY(bool isDefaultPeer READ isDefaultPeer CONSTANT)
    Q_PROPERTY(QString iconSource READ iconSource CONSTANT)

public:
    explicit ContentPeer(QObject *parent = nullptr);
    ContentPeer(const PeerRegistry::PeerInfo &info,
                ContentHandler::Handler handler,
                ContentType::Type contentType,
                QObject *parent = nullptr);

    QString appId() const;
    void setAppId(const QString &appId);

    QString name() const;

    ContentHandler::Handler handler() const;
    void setHandler(ContentHandler::Handler handler);

    ContentType::Type contentType() const;
    void setContentType(ContentType::Type contentType);

    ContentTransfer::SelectionType selectionType() const;
    void setSelectionType(ContentTransfer::SelectionType selectionType);

    bool isDefaultPeer() const;
    QString iconSource() const;

    const PeerRegistry::PeerInfo &peerInfo() const;

    Q_INVOKABLE ContentTransfer *request();
    Q_INVOKABLE ContentTransfer *request(ContentStore *store);

Q_SIGNALS:
    void appIdChanged();
    void handlerChanged();
    void contentTypeChanged();
    void selectionTypeChanged();

private:
    PeerRegistry::PeerInfo m_info;
    ContentHandler::Handler m_handler = ContentHandler::Source;
    ContentType::Type m_contentType = ContentType::Unknown;
    ContentTransfer::SelectionType m_selectionType = ContentTransfer::Single;
};

#endif // MORPH_CONTENT_CONTENTPEER_H
