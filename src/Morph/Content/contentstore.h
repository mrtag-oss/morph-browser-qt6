#ifndef MORPH_CONTENT_CONTENTSTORE_H
#define MORPH_CONTENT_CONTENTSTORE_H

#include "contentscope.h"

#include <QObject>
#include <QString>

/**
 * Represents a storage location (URI + ContentScope) for content transfers.
 */
class ContentStore : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString uri READ uri WRITE setUri NOTIFY uriChanged)
    Q_PROPERTY(ContentScope::Scope scope READ scope WRITE setScope NOTIFY scopeChanged)

public:
    explicit ContentStore(QObject *parent = nullptr);

    QString uri() const;
    void setUri(const QString &uri);

    ContentScope::Scope scope() const;
    void setScope(ContentScope::Scope scope);

Q_SIGNALS:
    void uriChanged();
    void scopeChanged();

private:
    ContentScope::Scope m_scope;
    QString m_uri;
};

#endif // MORPH_CONTENT_CONTENTSTORE_H
