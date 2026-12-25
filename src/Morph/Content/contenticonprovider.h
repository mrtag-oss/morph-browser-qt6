#ifndef MORPH_CONTENT_CONTENTICONPROVIDER_H
#define MORPH_CONTENT_CONTENTICONPROVIDER_H

#include <QByteArray>
#include <QImage>
#include <QMap>
#include <QMutex>
#include <QQuickImageProvider>
#include <QString>

/**
 * QQuickImageProvider resolving peer icons from D-Bus byte blobs, local files, or XDG themes.
 */
class ContentIconProvider : public QQuickImageProvider
{
public:
    struct IconSpec {
        QByteArray data;
        QString iconName;
    };

    static ContentIconProvider *instance();

    void registerPeerIcon(const QString &appId, const QByteArray &data, const QString &iconName);
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

private:
    ContentIconProvider();

    QImage renderImageFromBytes(const QByteArray &bytes, const QSize &targetSize) const;
    QImage renderImageFromName(const QString &iconName, const QSize &targetSize) const;
    QString findThemeIconFile(const QString &iconName) const;

    mutable QMutex m_mutex;
    QMap<QString, IconSpec> m_icons;
};

#endif // MORPH_CONTENT_CONTENTICONPROVIDER_H
