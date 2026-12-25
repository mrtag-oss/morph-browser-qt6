/*
 * Copyright 2026 UBports Foundation
 *
 * This file is part of morph-browser.
 *
 * morph-browser is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 3.
 *
 * morph-browser is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#include "widevine-plugin-helper.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QStandardPaths>
#include <QDebug>
#include <QClipboard>
#include <QUrl>
#include <QVersionNumber>
#include <algorithm>
#include "config.h"

#include "widevine-plugin-helper-consts.h"

namespace {

QStringList widevinePlatformSubdirs()
{
#if defined(__x86_64__) || defined(_M_X64)
    return { QStringLiteral("linux_x64") };
#elif defined(__aarch64__) || defined(_M_ARM64)
    return { QStringLiteral("linux_arm64"), QStringLiteral("cros_arm64") };
#else
    return {};
#endif
}

QString resolveWidevineInRoot(const QString &rootDir)
{
    if (rootDir.isEmpty() || !QDir(rootDir).exists()) {
        return QString();
    }
    const QStringList subdirs = widevinePlatformSubdirs();
    for (const QString &subdir : subdirs) {
        const QString candidate = rootDir + QStringLiteral("/_platform_specific/") + subdir + QStringLiteral("/libwidevinecdm.so");
        if (QFile::exists(candidate)) {
            return QFileInfo(candidate).canonicalFilePath();
        }
    }
    const QString directCandidate = rootDir + QStringLiteral("/libwidevinecdm.so");
    if (QFile::exists(directCandidate)) {
        return QFileInfo(directCandidate).canonicalFilePath();
    }
    return QString();
}

QString resolveComponentUpdatedWidevine(const QString &cdmConfigDir)
{
    if (!QDir(cdmConfigDir).exists()) {
        return QString();
    }

    // Check Chrome/Chromium hint file first if present
    QFile hintFile(cdmConfigDir + QStringLiteral("/latest-component-updated-widevine-cdm"));
    if (hintFile.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(hintFile.readAll());
        if (doc.isObject()) {
            const QString hintedRoot = doc.object().value(QStringLiteral("Path")).toString();
            const QString resolved = resolveWidevineInRoot(hintedRoot);
            if (!resolved.isEmpty()) {
                return resolved;
            }
        }
    }

    // Otherwise check versioned subdirectories (newest version first)
    QDir dir(cdmConfigDir);
    QStringList versionDirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    std::sort(versionDirs.begin(), versionDirs.end(), [](const QString &a, const QString &b) {
        return QVersionNumber::fromString(a) > QVersionNumber::fromString(b);
    });
    for (const QString &ver : versionDirs) {
        const QString resolved = resolveWidevineInRoot(dir.filePath(ver));
        if (!resolved.isEmpty()) {
            return resolved;
        }
    }
    return QString();
}

QString resolveExecutableDir()
{
    const QString procExe = QFile::symLinkTarget(QStringLiteral("/proc/self/exe"));
    if (!procExe.isEmpty()) {
        return QFileInfo(procExe).absolutePath();
    }
    if (QCoreApplication::instance()) {
        return QCoreApplication::applicationDirPath();
    }
    return QString();
}

} // namespace

const QString WidevinePluginHelper::settingName = "plugins/widevineIsEnabled";
const QString WidevinePluginHelper::widevineLibPath = WidevinePluginHelper::getWidevineLibPath();

QString WidevinePluginHelper::userWidevineLibPath()
{
    if (relativeWidevineLibPath.isEmpty()) {
        return QString();
    }
    const QString genericData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    return genericData + relativeWidevineLibPath;
}

QString WidevinePluginHelper::findSystemWidevineLibPath()
{
    // 1. Portable / bundled WidevineCdm next to the executable or MORPH_BROWSER_DIR
    const QString exeDir = resolveExecutableDir();
    if (!exeDir.isEmpty()) {
        const QStringList portableRoots = {
            QDir::cleanPath(exeDir + QStringLiteral("/../WidevineCdm")),
            QDir::cleanPath(exeDir + QStringLiteral("/../lib/WidevineCdm")),
        };
        for (const QString &root : portableRoots) {
            const QString found = resolveWidevineInRoot(root);
            if (!found.isEmpty()) {
                return found;
            }
        }
    }

    const QString morphDir = qEnvironmentVariable("MORPH_BROWSER_DIR");
    if (!morphDir.isEmpty()) {
        const QString found = resolveWidevineInRoot(QDir::cleanPath(morphDir + QStringLiteral("/../../WidevineCdm")));
        if (!found.isEmpty()) {
            return found;
        }
    }

    // 2. Browser component-updated Widevine directories (newest version first)
    const QString configHome = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (!configHome.isEmpty()) {
        const QStringList componentDirs = {
            configHome + QStringLiteral("/google-chrome/WidevineCdm"),
            configHome + QStringLiteral("/chromium/WidevineCdm"),
            configHome + QStringLiteral("/BraveSoftware/Brave-Browser/WidevineCdm"),
            configHome + QStringLiteral("/vivaldi/WidevineCdm"),
            configHome + QStringLiteral("/microsoft-edge/WidevineCdm"),
        };
        for (const QString &compDir : componentDirs) {
            const QString found = resolveComponentUpdatedWidevine(compDir);
            if (!found.isEmpty()) {
                return found;
            }
        }
    }

    // 3. System browser installations
    const QStringList systemRoots = {
        QStringLiteral("/opt/google/chrome/WidevineCdm"),
        QStringLiteral("/opt/google/chrome-beta/WidevineCdm"),
        QStringLiteral("/opt/google/chrome-unstable/WidevineCdm"),
        QStringLiteral("/opt/brave.com/brave/WidevineCdm"),
        QStringLiteral("/opt/vivaldi/WidevineCdm"),
        QStringLiteral("/opt/microsoft/msedge/WidevineCdm"),
        QStringLiteral("/usr/lib/chromium/WidevineCdm"),
        QStringLiteral("/usr/lib/chromium-browser/WidevineCdm"),
        QStringLiteral("/usr/lib/x86_64-linux-gnu/chromium/WidevineCdm"),
    };
    for (const QString &root : systemRoots) {
        const QString found = resolveWidevineInRoot(root);
        if (!found.isEmpty()) {
            return found;
        }
    }

    return QString();
}

QString WidevinePluginHelper::getWidevineLibPath()
{
    // 1. Check user installed location: ~/.local/share/morph-browser/WidevineCdm/...
    const QString userLibPath = userWidevineLibPath();
    if (!userLibPath.isEmpty() && QFile::exists(userLibPath)) {
        return userLibPath;
    }

    // 2. Check portable / component-updated / system browser Widevine CDM
    const QString systemLibPath = findSystemWidevineLibPath();
    if (!systemLibPath.isEmpty()) {
        return systemLibPath;
    }

    // Fallback to user path
    return userLibPath;
}

bool WidevinePluginHelper::isWidevineEnabledSetting()
{
    const QString widevinePath = getWidevineLibPath();
    if (widevinePath.isEmpty() || !QFile::exists(widevinePath)) {
        return false;
    }

    QSettings settings;
    if (settings.contains(settingName)) {
        return settings.value(settingName).toBool();
    }
    // Enable out-of-the-box when Widevine CDM is already present on the system
    // unless the user explicitly disabled it in Settings.
    return true;
}

bool WidevinePluginHelper::configureChromiumWidevineFlag()
{
    if (!isWidevineEnabledSetting()) {
        return false;
    }
    const QString widevinePath = getWidevineLibPath();
    if (widevinePath.isEmpty() || !QFile::exists(widevinePath)) {
        return false;
    }
    QByteArray chromiumFlags = qgetenv("QTWEBENGINE_CHROMIUM_FLAGS");
    if (!chromiumFlags.contains("--widevine-path=")) {
        if (!chromiumFlags.isEmpty()) {
            chromiumFlags += " ";
        }
        const QString flagValue = widevinePath.contains(QLatin1Char(' '))
            ? (QStringLiteral("\"--widevine-path=") + widevinePath + QLatin1Char('"'))
            : (QStringLiteral("--widevine-path=") + widevinePath);
        chromiumFlags += flagValue.toUtf8();
        qputenv("QTWEBENGINE_CHROMIUM_FLAGS", chromiumFlags);
    }
    return true;
}

WidevinePluginHelper::WidevinePluginHelper(QObject *parent)
    : QObject(parent)
    , m_licenseProcess(QProcess())
    , m_extractProcess(QProcess())
    , m_cleanProcess(QProcess())
    , m_installProcess(QProcess())
    , m_uninstallProcess(QProcess())
{
    connect(&m_extractProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &WidevinePluginHelper::onExtractingFinished);
    connect(this, &WidevinePluginHelper::extractingFinished, this, &WidevinePluginHelper::requestLicenseText);
    connect(&m_installProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &WidevinePluginHelper::onInstallingProcessFinished);
    connect(&m_uninstallProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &WidevinePluginHelper::onUninstallProcessFinished);
    connect(&m_licenseProcess, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, &WidevinePluginHelper::onLicenseProcessFinished);

    connect(this, &WidevinePluginHelper::downloadFinished, this, &WidevinePluginHelper::extractLib);
    connect(this, &WidevinePluginHelper::installingFinished, this, &WidevinePluginHelper::isPluginInstalledChanged);
    connect(this, &WidevinePluginHelper::installingFinished, this, &WidevinePluginHelper::checkInstallation);
    connect(this, &WidevinePluginHelper::uninstallingFinished, this, &WidevinePluginHelper::isPluginInstalledChanged);
    connect(this, &WidevinePluginHelper::uninstallingFinished, this, &WidevinePluginHelper::checkUninstallation);
    connect(this, &WidevinePluginHelper::errorOccurred, this, [](QString err, bool){ qCritical() << "Widevine error occurred: " << err; });

    connect(&m_licenseProcess, &QProcess::errorOccurred, this, &WidevinePluginHelper::checkError);
    connect(&m_extractProcess, &QProcess::errorOccurred, this, &WidevinePluginHelper::checkError);
    connect(&m_cleanProcess, &QProcess::errorOccurred, this, &WidevinePluginHelper::checkError);
    connect(&m_installProcess, &QProcess::errorOccurred, this, &WidevinePluginHelper::checkError);
    connect(&m_uninstallProcess, &QProcess::errorOccurred, this, &WidevinePluginHelper::checkError);
}

WidevinePluginHelper::~WidevinePluginHelper()
{
    cancelDownload();
}

void WidevinePluginHelper::startDownload(const QString &urlStr)
{
    // If a system browser already has Widevine installed, copy it directly for instant setup
    const QString systemLibPath = findSystemWidevineLibPath();
    if (!systemLibPath.isEmpty() && QFile::exists(systemLibPath)) {
        qInfo() << "System Widevine CDM found at" << systemLibPath << ", copying to local directory...";
        m_downloadProgress = 100.0;
        emit downloadProgressChanged();
        saveFilePath(systemLibPath);
        emit downloadFinishedWithPath(systemLibPath);
        return;
    }

    QString urlToUse = urlStr.isEmpty() ? getWidevineUrlSource() : urlStr;
    if (urlToUse.isEmpty()) {
        emit downloadFailed(tr("Widevine source URL is not available"));
        return;
    }

    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/widevine-files";
    QDir().mkpath(cacheDir);
    m_downloadedFilePath = cacheDir + "/browser.deb";

    QFile::remove(m_downloadedFilePath);
    m_downloadFile.setFileName(m_downloadedFilePath);
    if (!m_downloadFile.open(QIODevice::WriteOnly)) {
        emit downloadFailed(tr("Failed to open destination file for download"));
        return;
    }

    m_downloadProgress = 0.0;
    emit downloadProgressChanged();
    m_isDownloading = true;
    emit isDownloadingChanged();

    if (!m_networkManager) {
        m_networkManager = new QNetworkAccessManager(this);
    }

    QNetworkRequest request{QUrl(urlToUse)};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    m_downloadReply = m_networkManager->get(request);

    connect(m_downloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (m_downloadReply && m_downloadFile.isOpen()) {
            m_downloadFile.write(m_downloadReply->readAll());
        }
    });

    connect(m_downloadReply, &QNetworkReply::downloadProgress, this, [this](qint64 received, qint64 total) {
        if (total > 0) {
            m_downloadProgress = (qreal)received / (qreal)total * 100.0;
        } else {
            m_downloadProgress = 0.0;
        }
        emit downloadProgressChanged();
    });

    connect(m_downloadReply, &QNetworkReply::finished, this, [this]() {
        m_isDownloading = false;
        emit isDownloadingChanged();

        if (!m_downloadReply) {
            return;
        }

        m_downloadReply->deleteLater();
        if (m_downloadFile.isOpen()) {
            m_downloadFile.flush();
            m_downloadFile.close();
        }

        if (m_downloadReply->error() != QNetworkReply::NoError) {
            QString err = m_downloadReply->errorString();
            m_downloadReply = nullptr;
            QFile::remove(m_downloadedFilePath);
            emit downloadFailed(err);
            return;
        }

        m_downloadReply = nullptr;
        m_downloadProgress = 100.0;
        emit downloadProgressChanged();
        emit downloadFinishedWithPath(m_downloadedFilePath);
        saveFilePath(m_downloadedFilePath);
    });
}

void WidevinePluginHelper::cancelDownload()
{
    if (m_downloadReply) {
        m_downloadReply->abort();
        m_downloadReply->deleteLater();
        m_downloadReply = nullptr;
    }
    if (m_downloadFile.isOpen()) {
        m_downloadFile.close();
    }
    const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/widevine-files");
    if (!m_downloadedFilePath.isEmpty() && m_downloadedFilePath.startsWith(cacheDir)) {
        QFile::remove(m_downloadedFilePath);
    }
    m_downloadedFilePath.clear();
    m_isDownloading = false;
    emit isDownloadingChanged();
}

void WidevinePluginHelper::uninstallPlugin()
{
    toggleWidevine(false);
    QStringList args;
    args << UbuntuBrowserDirectory() + "/webbrowser/scripts/widevine_tool.sh"
         << "uninstall";
    m_uninstallProcess.start("bash", args);
}

void WidevinePluginHelper::abortInstallation()
{
    cancelDownload();
    QStringList args;
    args << UbuntuBrowserDirectory() + "/webbrowser/scripts/widevine_tool.sh"
         << "clean";
    m_cleanProcess.start("bash", args);
}

void WidevinePluginHelper::continueInstallation()
{
    QStringList args;
    args << UbuntuBrowserDirectory() + "/webbrowser/scripts/widevine_tool.sh"
         << "install";
    m_installProcess.start("bash", args);
}

void WidevinePluginHelper::saveFilePath(QString path)
{
    m_downloadedFilePath = path;
    emit downloadFinished();
}

void WidevinePluginHelper::copyToClipboard(QString text)
{
    QGuiApplication::clipboard()->setText(text, QClipboard::Clipboard);
}

bool WidevinePluginHelper::isPluginInstalled() const
{
    const QString path = getWidevineLibPath();
    return !path.isEmpty() && QFile::exists(path);
}

bool WidevinePluginHelper::isUserPluginInstalled() const
{
    const QString path = userWidevineLibPath();
    return !path.isEmpty() && QFile::exists(path);
}

bool WidevinePluginHelper::isInstallationPossible() const
{
    return !widevineSourceFileUrl.isEmpty() || isPluginInstalled();
}

QString WidevinePluginHelper::licenseText() const
{
    return m_licenseText;
}

void WidevinePluginHelper::toggleWidevine(bool enabled)
{
    QSettings settings;
    settings.setValue(settingName, enabled);
    emit isWidevineEnabledChanged();
}

bool WidevinePluginHelper::isWidevineEnabled() const
{
    if (!isPluginInstalled() || !isInstallationPossible()) {
        return false;
    }

    return isWidevineEnabledSetting();
}

QString WidevinePluginHelper::getWidevineUrlSource() const
{
    return widevineSourceFileUrl;
}

void WidevinePluginHelper::extractLib()
{
    QStringList extractArgs;
    extractArgs << UbuntuBrowserDirectory() + "/webbrowser/scripts/widevine_tool.sh"
                << "extract" << m_downloadedFilePath;
    m_extractProcess.start("bash", extractArgs);
}

void WidevinePluginHelper::requestLicenseText()
{
    QStringList args;
    args << UbuntuBrowserDirectory() + "/webbrowser/scripts/widevine_tool.sh"
         << "license";
    m_licenseProcess.start("bash", args);
}

void WidevinePluginHelper::onLicenseProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        QByteArray output = m_licenseProcess.readAllStandardOutput();
        m_licenseText = QString::fromUtf8(output);
        emit licenseTextChanged();
    } else {
        emit errorOccurred(tr("Failed to get license. Please check the application logs for details"), true);
    }
}

void WidevinePluginHelper::checkInstallation()
{
    if (!isPluginInstalled()) {
        qCritical() << "Failed to copy files";
        emit errorOccurred(tr("Failed to copy files"), true);
    }
}

void WidevinePluginHelper::checkUninstallation()
{
    if (isUserPluginInstalled()) {
        qCritical() << "Failed to delete files";
        emit errorOccurred(tr("Failed to delete files"), false);
    }
}

void WidevinePluginHelper::onExtractingFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        emit extractingFinished();
    } else {
        emit errorOccurred(tr("Failed to extract widevine. Please check the application logs for details"), true);
    }
}

void WidevinePluginHelper::onInstallingProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        emit installingFinished();
    } else {
        emit errorOccurred(tr("Failed to install widevine. Please check the application logs for details"), true);
    }
}

void WidevinePluginHelper::onUninstallProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        emit uninstallingFinished();
    } else {
        emit errorOccurred(tr("Failed to uninstall widevine. Please check the application logs for details"), false);
    }
}

void WidevinePluginHelper::checkError()
{
    QProcess *target = qobject_cast<QProcess *>(sender());
    if (!target) {
        return;
    }
    if (target->error() != QProcess::UnknownError) {
        qCritical() << "running" << target->program() << target->arguments() << "failed:" << target->error();
    }
    if (target->exitStatus() == QProcess::CrashExit) {
        qCritical() << target->program() << target->arguments() << "crashed";
    }
    if (target->exitCode() != 0) {
        qCritical() << target->program() << target->arguments() << "failed, exit code:" << target->exitCode();
    }
}
