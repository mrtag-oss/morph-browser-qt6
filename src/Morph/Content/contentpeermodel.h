#ifndef MORPH_CONTENT_CONTENTPEERMODEL_H
#define MORPH_CONTENT_CONTENTPEERMODEL_H

#include "contenthandler.h"
#include "contentpeer.h"
#include "contenttype.h"

#include <QList>
#include <QObject>
#include <QQmlParserStatus>
#include <QVariantList>

/**
 * QML model exposing discovered ContentPeer objects matching (handler, contentType).
 */
class ContentPeerModel : public QObject, public QQmlParserStatus
{
    Q_OBJECT
    Q_INTERFACES(QQmlParserStatus)
    Q_PROPERTY(ContentType::Type contentType READ contentType WRITE setContentType NOTIFY contentTypeChanged)
    Q_PROPERTY(ContentHandler::Handler handler READ handler WRITE setHandler NOTIFY handlerChanged)
    Q_PROPERTY(QString mimeType READ mimeType WRITE setMimeType NOTIFY mimeTypeChanged)
    Q_PROPERTY(QVariantList peers READ peers NOTIFY peersChanged)

public:
    explicit ContentPeerModel(QObject *parent = nullptr);

    void classBegin() override;
    void componentComplete() override;

    ContentType::Type contentType() const;
    void setContentType(ContentType::Type contentType);

    ContentHandler::Handler handler() const;
    void setHandler(ContentHandler::Handler handler);

    QString mimeType() const;
    void setMimeType(const QString &mimeType);

    QVariantList peers() const;

public Q_SLOTS:
    void findPeers();

Q_SIGNALS:
    void contentTypeChanged();
    void handlerChanged();
    void mimeTypeChanged();
    void peersChanged();
    void findPeersCompleted();

private:
    ContentType::Type m_contentType = ContentType::Unknown;
    ContentHandler::Handler m_handler = ContentHandler::Source;
    QString m_mimeType;
    QList<ContentPeer *> m_peers;
    bool m_complete = false;
};

#endif // MORPH_CONTENT_CONTENTPEERMODEL_H
