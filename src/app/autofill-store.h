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

#ifndef __AUTOFILL_STORE_H__
#define __AUTOFILL_STORE_H__

#include "shared-sync-utils.h"

#include <QtCore/QByteArray>
#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QVariantList>
#include <QtCore/QVariantMap>

namespace Morph
{

/**
 * RFC 8439 ChaCha20-Poly1305 AEAD primitives used to encrypt the autofill
 * vault on disk without external crypto header dependencies.
 */
namespace AutofillCrypto
{
bool encryptAead(const QByteArray &key32,
                 const QByteArray &nonce12,
                 const QByteArray &aad,
                 const QByteArray &plaintext,
                 QByteArray &ciphertextOut,
                 QByteArray &tag16Out);

bool decryptAead(const QByteArray &key32,
                 const QByteArray &nonce12,
                 const QByteArray &aad,
                 const QByteArray &ciphertext,
                 const QByteArray &tag16,
                 QByteArray &plaintextOut);

QByteArray randomBytes(int length);
} // namespace AutofillCrypto

} // namespace Morph

/**
 * Encrypted, multi-window-synchronized store for saved website credentials
 * (logins/passwords), never-save site exceptions, and personal form autofill
 * profiles.
 *
 * Vault contents are encrypted at rest with RFC 8439 ChaCha20-Poly1305 using a
 * 256-bit key stored in the Freedesktop Secret Service keyring when available
 * and unlocked, falling back cleanly to a strict 0600 local key file.
 * Concurrent access and live cross-window synchronization use advisory POSIX
 * flock + Morph::PeerNotifyChannel.
 */
class AutofillStore : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QString storagePath READ storagePath WRITE setStoragePath NOTIFY storagePathChanged)
    Q_PROPERTY(int credentialsCount READ credentialsCount NOTIFY vaultChanged)
    Q_PROPERTY(int profilesCount READ profilesCount NOTIFY vaultChanged)
    Q_PROPERTY(QStringList neverSaveOrigins READ neverSaveOrigins NOTIFY vaultChanged)
    Q_PROPERTY(QString keyBackend READ keyBackend NOTIFY vaultChanged)
    Q_PROPERTY(bool autofillPasswordsEnabled READ autofillPasswordsEnabled WRITE setAutofillPasswordsEnabled NOTIFY configChanged)
    Q_PROPERTY(bool autofillFormsEnabled READ autofillFormsEnabled WRITE setAutofillFormsEnabled NOTIFY configChanged)
    Q_PROPERTY(bool offerSavePasswords READ offerSavePasswords WRITE setOfferSavePasswords NOTIFY configChanged)

public:
    explicit AutofillStore(QObject *parent = nullptr);
    ~AutofillStore() override;

    static AutofillStore *instance();

    QString storagePath() const;
    void setStoragePath(const QString &path);

    int credentialsCount() const;
    int profilesCount() const;
    QStringList neverSaveOrigins() const;
    QString keyBackend() const;

    bool autofillPasswordsEnabled() const { return m_autofillPasswordsEnabled; }
    void setAutofillPasswordsEnabled(bool enabled);

    bool autofillFormsEnabled() const { return m_autofillFormsEnabled; }
    void setAutofillFormsEnabled(bool enabled);

    bool offerSavePasswords() const { return m_offerSavePasswords; }
    void setOfferSavePasswords(bool enabled);

    static QString normalizeOrigin(const QUrl &url);
    static QString hostFromOrigin(const QString &origin);

    Q_INVOKABLE QString normalizeOriginString(const QString &rawUrl) const;
    Q_INVOKABLE void syncNow();

    // Credentials CRUD (passwords omitted by default in listCredentials)
    Q_INVOKABLE QVariantList listCredentials(const QString &filter = QString(),
                                             bool includeSecrets = false) const;
    Q_INVOKABLE QString revealPassword(const QString &id) const;
    Q_INVOKABLE QVariantList matchingCredentialSuggestions(const QUrl &pageUrl,
                                                           const QString &usernamePrefix = QString()) const;
    Q_INVOKABLE QVariantMap credentialForFill(const QString &id, const QUrl &pageUrl);
    Q_INVOKABLE QVariantMap evaluateSaveCandidate(const QUrl &pageUrl,
                                                  const QString &username,
                                                  const QString &password) const;
    Q_INVOKABLE QString saveCredential(const QUrl &pageUrl,
                                       const QString &username,
                                       const QString &password,
                                       const QString &title = QString());
    Q_INVOKABLE bool updateCredential(const QString &id,
                                      const QUrl &pageUrl,
                                      const QString &username,
                                      const QString &password,
                                      const QString &title = QString());
    Q_INVOKABLE bool removeCredential(const QString &id);
    Q_INVOKABLE void clearAllCredentials();

    // Never-save site exceptions
    Q_INVOKABLE bool isOriginNeverSaved(const QUrl &pageUrl) const;
    Q_INVOKABLE void addNeverSaveOrigin(const QUrl &pageUrl);
    Q_INVOKABLE bool removeNeverSaveOrigin(const QString &origin);

    // Form autofill personal data profiles CRUD
    Q_INVOKABLE QVariantList listProfiles() const;
    Q_INVOKABLE QVariantList matchingProfileSuggestions(const QString &fieldType,
                                                        const QString &typedPrefix = QString()) const;
    Q_INVOKABLE QVariantMap profileForFill(const QString &id) const;
    Q_INVOKABLE QString saveProfile(const QVariantMap &profileData);
    Q_INVOKABLE bool removeProfile(const QString &id);
    Q_INVOKABLE void clearAllProfiles();

    // Combined clear & helpers
    Q_INVOKABLE void clearAllData();
    Q_INVOKABLE void copySecretToClipboard(const QString &secret) const;
    Q_INVOKABLE QString autofillAppWorldScript() const;

Q_SIGNALS:
    void storagePathChanged();
    void vaultChanged();
    void configChanged();

private Q_SLOTS:
    void syncFromStorage();

private:
    struct CredentialEntry {
        QString id;
        QString origin;
        QString host;
        QString username;
        QString password;
        QString title;
        qint64 createdAt = 0;
        qint64 updatedAt = 0;
        qint64 lastUsedAt = 0;
    };

    struct FormProfileEntry {
        QString id;
        QString label;
        QString fullName;
        QString email;
        QString phone;
        QString organization;
        QString streetAddress;
        QString city;
        QString postalCode;
        QString country;
        qint64 updatedAt = 0;
    };

    struct VaultData {
        QList<CredentialEntry> credentials;
        QList<FormProfileEntry> profiles;
        QStringList neverSaveOrigins;
    };

    bool isFileBacked() const;
    QString keyFilePath() const;
    bool ensureMasterKeyLocked(const QString &preferredBackend, QByteArray &keyOut, QString &backendOut) const;
    bool readKeyFromSecretService(const QString &profileHash, QByteArray &keyOut) const;
    bool writeKeyToSecretService(const QString &profileHash, const QByteArray &key) const;
    bool readKeyFromLocalFile(QByteArray &keyOut) const;
    bool writeKeyToLocalFile(const QByteArray &key) const;
    bool readVaultLocked(VaultData &out, QString &backendOut) const;
    bool writeVaultLocked(const VaultData &data, QString &backendOut) const;
    void applyVault(const VaultData &data, const QString &backend);
    static QString profileFieldValue(const FormProfileEntry &p, const QString &fieldType);
    static QVariantMap profileToMap(const FormProfileEntry &p);

    QString m_storagePath;
    QString m_lockPath;
    QString m_keyBackend;
    mutable QByteArray m_cachedKey;
    mutable QString m_cachedKeyBackend;
    Morph::PeerNotifyChannel m_peerChannel;

    VaultData m_vault;
    bool m_autofillPasswordsEnabled = true;
    bool m_autofillFormsEnabled = true;
    bool m_offerSavePasswords = true;
};

#endif // __AUTOFILL_STORE_H__
