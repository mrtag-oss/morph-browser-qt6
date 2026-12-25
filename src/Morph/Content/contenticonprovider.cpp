#include "contenticonprovider.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QPainter>
#include <QSvgRenderer>

namespace {

constexpr int kDefaultIconSize = 128;

QImage renderSvgBytes(const QByteArray &svgBytes, const QSize &targetSize)
{
    QSvgRenderer renderer(svgBytes);
    if (!renderer.isValid()) {
        return QImage();
    }
    const QSize outSize = targetSize.isValid() && !targetSize.isEmpty()
        ? targetSize
        : QSize(kDefaultIconSize, kDefaultIconSize);
    QImage image(outSize, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    painter.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform, true);
    renderer.render(&painter);
    return image;
}

QByteArray builtinIconSvg(const QString &key)
{
    if (key == QLatin1String("morph-copy-link") || key == QLatin1String("__clipboard__")) {
        return QByteArrayLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 128 128'>"
            "<defs>"
            "<linearGradient id='bg' x1='0' y1='0' x2='1' y2='1'>"
            "<stop offset='0%' stop-color='#2F80ED'/>"
            "<stop offset='100%' stop-color='#1558D6'/>"
            "</linearGradient>"
            "</defs>"
            "<rect width='128' height='128' fill='url(#bg)'/>"
            "<g transform='rotate(-45 64 64)' fill='none' stroke='#FFFFFF' stroke-width='9.5' stroke-linecap='round' stroke-linejoin='round'>"
            "<rect x='22' y='47' width='38' height='34' rx='17' ry='17'/>"
            "<rect x='68' y='47' width='38' height='34' rx='17' ry='17'/>"
            "<line x1='50' y1='64' x2='78' y2='64'/>"
            "</g>"
            "</svg>"
        );
    }
    if (key == QLatin1String("morph-copy-text") || key == QLatin1String("edit-copy")) {
        return QByteArrayLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 128 128'>"
            "<defs>"
            "<linearGradient id='bg' x1='0' y1='0' x2='1' y2='1'>"
            "<stop offset='0%' stop-color='#2F80ED'/>"
            "<stop offset='100%' stop-color='#1558D6'/>"
            "</linearGradient>"
            "</defs>"
            "<rect width='128' height='128' fill='url(#bg)'/>"
            "<path d='M42 36 V28 A8 8 0 0 1 50 20 H88 A8 8 0 0 1 96 28 V78 A8 8 0 0 1 88 86 H80' "
            "fill='none' stroke='#FFFFFF' stroke-opacity='0.78' stroke-width='7.5' stroke-linecap='round' stroke-linejoin='round'/>"
            "<rect x='32' y='38' width='50' height='68' rx='8' ry='8' fill='none' stroke='#FFFFFF' stroke-width='7.5'/>"
            "<line x1='45' y1='58' x2='69' y2='58' stroke='#FFFFFF' stroke-width='6.5' stroke-linecap='round'/>"
            "<line x1='45' y1='73' x2='69' y2='73' stroke='#FFFFFF' stroke-width='6.5' stroke-linecap='round'/>"
            "<line x1='45' y1='88' x2='61' y2='88' stroke='#FFFFFF' stroke-width='6.5' stroke-linecap='round'/>"
            "</svg>"
        );
    }
    if (key == QLatin1String("morph-files") || key == QLatin1String("__filepicker__")) {
        return QByteArrayLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 128 128'>"
            "<defs>"
            "<linearGradient id='bg' x1='0' y1='0' x2='1' y2='1'>"
            "<stop offset='0%' stop-color='#F59E0B'/>"
            "<stop offset='100%' stop-color='#D97706'/>"
            "</linearGradient>"
            "</defs>"
            "<rect width='128' height='128' fill='url(#bg)'/>"
            "<path d='M26 40 A8 8 0 0 1 34 32 H54 L63 42 H94 A8 8 0 0 1 102 50 V88 A8 8 0 0 1 94 96 H34 A8 8 0 0 1 26 88 Z' "
            "fill='#FFFFFF' fill-opacity='0.95'/>"
            "</svg>"
        );
    }
    if (key == QLatin1String("morph-generic-app")) {
        return QByteArrayLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 128 128'>"
            "<defs>"
            "<linearGradient id='bg' x1='0' y1='0' x2='1' y2='1'>"
            "<stop offset='0%' stop-color='#64748B'/>"
            "<stop offset='100%' stop-color='#475569'/>"
            "</linearGradient>"
            "</defs>"
            "<rect width='128' height='128' fill='url(#bg)'/>"
            "<rect x='30' y='30' width='28' height='28' rx='6' fill='#FFFFFF'/>"
            "<rect x='70' y='30' width='28' height='28' rx='6' fill='#FFFFFF' fill-opacity='0.85'/>"
            "<rect x='30' y='70' width='28' height='28' rx='6' fill='#FFFFFF' fill-opacity='0.85'/>"
            "<rect x='70' y='70' width='28' height='28' rx='6' fill='#FFFFFF'/>"
            "</svg>"
        );
    }
    return QByteArray();
}

QImage scaleIfRequested(const QImage &img, const QSize &requestedSize)
{
    if (img.isNull() || !requestedSize.isValid() || requestedSize.isEmpty()) {
        return img;
    }
    if (img.size() == requestedSize) {
        return img;
    }
    return img.scaled(requestedSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
}

} // namespace

ContentIconProvider::ContentIconProvider()
    : QQuickImageProvider(QQuickImageProvider::Image)
{
}

ContentIconProvider *ContentIconProvider::instance()
{
    static ContentIconProvider *s_instance = new ContentIconProvider();
    return s_instance;
}

void ContentIconProvider::registerPeerIcon(const QString &appId, const QByteArray &data, const QString &iconName)
{
    if (appId.isEmpty()) {
        return;
    }
    QMutexLocker locker(&m_mutex);
    IconSpec existing = m_icons.value(appId);
    if (!data.isEmpty()) {
        existing.data = data;
    }
    if (!iconName.isEmpty()) {
        existing.iconName = iconName;
    }
    m_icons.insert(appId, existing);
}

QImage ContentIconProvider::renderImageFromBytes(const QByteArray &bytes, const QSize &targetSize) const
{
    if (bytes.isEmpty()) {
        return QImage();
    }
    const QByteArray trimmed = bytes.trimmed();
    if (trimmed.startsWith('<')) {
        QImage svgImg = renderSvgBytes(bytes, targetSize);
        if (!svgImg.isNull()) {
            return svgImg;
        }
    }
    QImage img = QImage::fromData(bytes);
    return scaleIfRequested(img, targetSize);
}

QString ContentIconProvider::findThemeIconFile(const QString &iconName) const
{
    if (iconName.isEmpty()) {
        return QString();
    }
    static const QStringList themes = {
        QStringLiteral("Adwaita"),
        QStringLiteral("breeze"),
        QStringLiteral("hicolor"),
        QStringLiteral("suru"),
        QStringLiteral("Humanity"),
        QStringLiteral("mate")
    };
    static const QStringList sizes = {
        QStringLiteral("256x256"),
        QStringLiteral("128x128"),
        QStringLiteral("scalable"),
        QStringLiteral("64x64"),
        QStringLiteral("48x48"),
        QStringLiteral("48")
    };
    static const QStringList contexts = {
        QStringLiteral("apps"),
        QStringLiteral("actions"),
        QStringLiteral("places"),
        QStringLiteral("mimetypes"),
        QStringLiteral("status")
    };
    static const QStringList extensions = {
        QStringLiteral(".png"),
        QStringLiteral(".svg")
    };

    const QString homeIcons = QDir::homePath() + QStringLiteral("/.local/share/icons");
    const QStringList roots = { homeIcons, QStringLiteral("/usr/share/icons") };

    for (const QString &root : roots) {
        for (const QString &theme : themes) {
            for (const QString &sizeDir : sizes) {
                for (const QString &ctx : contexts) {
                    for (const QString &ext : extensions) {
                        const QString candidate1 = QStringLiteral("%1/%2/%3/%4/%5%6")
                            .arg(root, theme, sizeDir, ctx, iconName, ext);
                        if (QFileInfo::exists(candidate1)) {
                            return candidate1;
                        }
                        const QString candidate2 = QStringLiteral("%1/%2/%3/%4/%5%6")
                            .arg(root, theme, ctx, sizeDir, iconName, ext);
                        if (QFileInfo::exists(candidate2)) {
                            return candidate2;
                        }
                    }
                }
            }
        }
    }

    for (const QString &ext : { QStringLiteral(".png"), QStringLiteral(".svg"), QStringLiteral(".xpm") }) {
        const QString pixmap = QStringLiteral("/usr/share/pixmaps/%1%2").arg(iconName, ext);
        if (QFileInfo::exists(pixmap)) {
            return pixmap;
        }
    }
    return QString();
}

QImage ContentIconProvider::renderImageFromName(const QString &iconName, const QSize &targetSize) const
{
    if (iconName.isEmpty()) {
        return QImage();
    }
    const QSize desired = targetSize.isValid() && !targetSize.isEmpty()
        ? targetSize
        : QSize(kDefaultIconSize, kDefaultIconSize);

    const QByteArray builtin = builtinIconSvg(iconName);
    if (!builtin.isEmpty()) {
        QImage svgImg = renderSvgBytes(builtin, desired);
        if (!svgImg.isNull()) {
            return svgImg;
        }
    }

    if (QDir::isAbsolutePath(iconName) && QFileInfo::exists(iconName)) {
        if (iconName.endsWith(QStringLiteral(".svg"), Qt::CaseInsensitive)
            || iconName.endsWith(QStringLiteral(".svgz"), Qt::CaseInsensitive)) {
            QFile f(iconName);
            if (f.open(QIODevice::ReadOnly)) {
                QImage svg = renderSvgBytes(f.readAll(), desired);
                if (!svg.isNull()) {
                    return svg;
                }
            }
        }
        return scaleIfRequested(QImage(iconName), desired);
    }

    const QString directFile = findThemeIconFile(iconName);
    if (!directFile.isEmpty()) {
        return renderImageFromName(directFile, desired);
    }

    const QIcon themeIcon = QIcon::fromTheme(iconName);
    if (!themeIcon.isNull()) {
        return themeIcon.pixmap(desired).toImage();
    }
    return QImage();
}

QImage ContentIconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QSize target = (requestedSize.isValid() && !requestedSize.isEmpty())
        ? requestedSize
        : QSize(kDefaultIconSize, kDefaultIconSize);

    IconSpec spec;
    {
        QMutexLocker locker(&m_mutex);
        spec = m_icons.value(id);
    }

    QImage image = renderImageFromBytes(spec.data, target);
    if (image.isNull()) {
        image = renderImageFromName(spec.iconName, target);
    }
    if (image.isNull()) {
        const QByteArray builtinById = builtinIconSvg(id);
        if (!builtinById.isEmpty()) {
            image = renderSvgBytes(builtinById, target);
        }
    }
    if (image.isNull() && !id.startsWith(QStringLiteral("__"))) {
        image = renderImageFromName(id, target);
    }
    if (image.isNull()) {
        image = renderSvgBytes(builtinIconSvg(QStringLiteral("morph-generic-app")), target);
    }
    if (size) {
        *size = image.size();
    }
    return image;
}
