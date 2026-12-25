#ifndef MORPH_CONTENT_CONTENTTRANSFER_H
#define MORPH_CONTENT_CONTENTTRANSFER_H

#include "contenthandler.h"
#include "contentstore.h"
#include "contenttype.h"
#include "peerregistry.h"

#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>

class ContentItem;

/**
 * Pure Qt 6 content transfer operation (Share, Export, or Import) between morph-browser and an XDG/native peer.
 */
class ContentTransfer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(State state READ state WRITE setState NOTIFY stateChanged)
    Q_PROPERTY(Direction direction READ direction CONSTANT)
    Q_PROPERTY(SelectionType selectionType READ selectionType WRITE setSelectionType NOTIFY selectionTypeChanged)
    Q_PROPERTY(QString store READ store WRITE setStorePath NOTIFY storeChanged)
    Q_PROPERTY(QVariantList items READ items WRITE setItems NOTIFY itemsChanged)
    Q_PROPERTY(QString downloadId READ downloadId WRITE setDownloadId NOTIFY downloadIdChanged)
    Q_PROPERTY(ContentType::Type contentType READ contentType CONSTANT)
    Q_PROPERTY(QString source READ source CONSTANT)
    Q_PROPERTY(QString destination READ destination CONSTANT)

public:
    enum State {
        Created = 0,
        Initiated = 1,
        InProgress = 2,
        Charged = 3,
        Collected = 4,
        Aborted = 5,
        Finalized = 6,
        Downloading = 7,
        Downloaded = 8
    };
    Q_ENUM(State)

    enum Direction {
        Import = 0,
        Export = 1,
        Share = 2
    };
    Q_ENUM(Direction)

    enum SelectionType {
        Single = 0,
        Multiple = 1
    };
    Q_ENUM(SelectionType)

    explicit ContentTransfer(QObject *parent = nullptr);
    ContentTransfer(const PeerRegistry::PeerInfo &peer,
                    ContentHandler::Handler handler,
                    ContentType::Type type,
                    QObject *parent = nullptr);

    State state() const;
    void setState(State state);

    Direction direction() const;

    SelectionType selectionType() const;
    void setSelectionType(SelectionType type);

    QString store() const;
    void setStorePath(const QString &storePath);
    Q_INVOKABLE void setStore(ContentStore *contentStore);

    QVariantList items() const;
    void setItems(const QVariantList &items);

    QString downloadId() const;
    void setDownloadId(const QString &downloadId);

    ContentType::Type contentType() const;
    QString source() const;
    QString destination() const;

    Q_INVOKABLE bool start();
    Q_INVOKABLE bool finalize();

    void beginSourceRequest();

Q_SIGNALS:
    void stateChanged();
    void itemsChanged();
    void selectionTypeChanged();
    void storeChanged();
    void downloadIdChanged();

private Q_SLOTS:
    void openNativeFilePicker();

private:
    QList<PeerRegistry::ItemPayload> snapshotItems() const;
    bool deliverChargedItems();
    void updateStateInternal(State newState);

    PeerRegistry::PeerInfo m_peer;
    ContentHandler::Handler m_handler = ContentHandler::Share;
    ContentType::Type m_contentType = ContentType::Unknown;
    Direction m_direction = Share;
    State m_state = InProgress;
    SelectionType m_selectionType = Single;
    QString m_storePath;
    QVariantList m_items;
    QString m_downloadId;
};

#endif // MORPH_CONTENT_CONTENTTRANSFER_H
