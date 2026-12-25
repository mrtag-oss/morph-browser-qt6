#ifndef MORPH_CONTENT_CONTENTITEM_H
#define MORPH_CONTENT_CONTENTITEM_H

#include <QObject>
#include <QString>
#include <QUrl>

/**
 * Single content payload item (URL, display name, or inline text) carried by ContentTransfer.
 */
class ContentItem : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(QUrl url READ url WRITE setUrl NOTIFY urlChanged)
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)

public:
    explicit ContentItem(QObject *parent = nullptr);

    QString name() const;
    void setName(const QString &name);

    QUrl url() const;
    void setUrl(const QUrl &url);

    QString text() const;
    void setText(const QString &text);

    Q_INVOKABLE QUrl toDataURI();
    Q_INVOKABLE bool move(const QString &dir);
    Q_INVOKABLE bool move(const QString &dir, const QString &fileName);
    Q_INVOKABLE bool copy(const QString &dir);
    Q_INVOKABLE bool copy(const QString &dir, const QString &fileName);

Q_SIGNALS:
    void nameChanged();
    void urlChanged();
    void textChanged();

private:
    bool transferFile(const QString &dir, const QString &fileName, bool removeSource);

    QString m_name;
    QUrl m_url;
    QString m_text;
};

#endif // MORPH_CONTENT_CONTENTITEM_H
