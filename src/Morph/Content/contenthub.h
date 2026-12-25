#ifndef MORPH_CONTENT_CONTENTHUB_H
#define MORPH_CONTENT_CONTENTHUB_H

#include "contentstore.h"
#include "contenttransfer.h"

#include <QObject>
#include <QString>

/**
 * QML singleton managing incoming/outgoing content transfers and default storage.
 */
class ContentHub : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool hasPending READ hasPending NOTIFY hasPendingChanged)
    Q_PROPERTY(ContentStore *defaultStore READ defaultStore CONSTANT)

public:
    static ContentHub *instance();

    bool hasPending() const;
    ContentStore *defaultStore() const;

    Q_INVOKABLE QObject *importExportHandler() const;
    Q_INVOKABLE void restoreImports();
    Q_INVOKABLE QObject *getStoreForScope(int scope);

Q_SIGNALS:
    void importRequested(ContentTransfer *transfer);
    void exportRequested(ContentTransfer *transfer);
    void shareRequested(ContentTransfer *transfer);
    void hasPendingChanged();
    void finishedImportsChanged();

private:
    explicit ContentHub(QObject *parent = nullptr);

    ContentStore *m_defaultStore = nullptr;
    bool m_hasPending = false;
};

#endif // MORPH_CONTENT_CONTENTHUB_H
