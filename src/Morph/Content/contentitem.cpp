#include "contentitem.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>

ContentItem::ContentItem(QObject *parent)
    : QObject(parent)
{
}

QString ContentItem::name() const
{
    return m_name;
}

void ContentItem::setName(const QString &name)
{
    if (m_name == name) {
        return;
    }
    m_name = name;
    Q_EMIT nameChanged();
}

QUrl ContentItem::url() const
{
    return m_url;
}

void ContentItem::setUrl(const QUrl &url)
{
    if (m_url == url) {
        return;
    }
    m_url = url;
    Q_EMIT urlChanged();
}

QString ContentItem::text() const
{
    return m_text;
}

void ContentItem::setText(const QString &text)
{
    if (m_text == text) {
        return;
    }
    m_text = text;
    Q_EMIT textChanged();
}

QUrl ContentItem::toDataURI()
{
    if (!m_url.isLocalFile()) {
        if (!m_text.isEmpty()) {
            const QByteArray encoded = m_text.toUtf8().toBase64();
            return QUrl(QStringLiteral("data:text/plain;base64,") + QString::fromLatin1(encoded));
        }
        return m_url;
    }

    QFile file(m_url.toLocalFile());
    if (!file.open(QIODevice::ReadOnly)) {
        return QUrl();
    }
    const QMimeType mime = QMimeDatabase().mimeTypeForFile(file.fileName());
    const QByteArray base64 = file.readAll().toBase64();
    return QUrl(QStringLiteral("data:%1;base64,%2").arg(mime.name(), QString::fromLatin1(base64)));
}

bool ContentItem::transferFile(const QString &dir, const QString &fileName, bool removeSource)
{
    if (!m_url.isLocalFile() || dir.isEmpty()) {
        return false;
    }
    const QString srcPath = m_url.toLocalFile();
    const QFileInfo srcInfo(srcPath);
    if (!srcInfo.exists()) {
        return false;
    }
    QDir targetDir(dir);
    if (!targetDir.exists() && !targetDir.mkpath(QStringLiteral("."))) {
        return false;
    }
    const QString targetName = fileName.isEmpty() ? srcInfo.fileName() : fileName;
    const QString dstPath = targetDir.filePath(targetName);
    if (srcPath == dstPath) {
        return true;
    }
    if (QFile::exists(dstPath)) {
        QFile::remove(dstPath);
    }
    bool ok = removeSource ? QFile::rename(srcPath, dstPath) : QFile::copy(srcPath, dstPath);
    if (!ok && removeSource) {
        ok = QFile::copy(srcPath, dstPath) && QFile::remove(srcPath);
    }
    if (ok) {
        setUrl(QUrl::fromLocalFile(dstPath));
    }
    return ok;
}

bool ContentItem::move(const QString &dir)
{
    return transferFile(dir, QString(), true);
}

bool ContentItem::move(const QString &dir, const QString &fileName)
{
    return transferFile(dir, fileName, true);
}

bool ContentItem::copy(const QString &dir)
{
    return transferFile(dir, QString(), false);
}

bool ContentItem::copy(const QString &dir, const QString &fileName)
{
    return transferFile(dir, fileName, false);
}
