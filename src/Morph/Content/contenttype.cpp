#include "contenttype.h"

namespace {

struct TypeMapping {
    ContentType::Type type;
    const char *id;
};

constexpr TypeMapping kTypeMappings[] = {
    { ContentType::Unknown,   "unknown" },
    { ContentType::Documents, "documents" },
    { ContentType::Pictures,  "pictures" },
    { ContentType::Music,     "music" },
    { ContentType::Contacts,  "contacts" },
    { ContentType::Videos,    "videos" },
    { ContentType::Links,     "links" },
    { ContentType::EBooks,    "ebooks" },
    { ContentType::Text,      "text" },
    { ContentType::Events,    "events" },
    { ContentType::All,       "all" },
};

} // namespace

ContentType::ContentType(QObject *parent)
    : QObject(parent)
{
}

QString ContentType::toTypeId(int type)
{
    for (const auto &entry : kTypeMappings) {
        if (static_cast<int>(entry.type) == type) {
            return QString::fromLatin1(entry.id);
        }
    }
    return QStringLiteral("unknown");
}

ContentType::Type ContentType::fromTypeId(const QString &typeId)
{
    const QString normalized = typeId.trimmed().toLower();
    for (const auto &entry : kTypeMappings) {
        if (normalized == QLatin1String(entry.id)) {
            return entry.type;
        }
    }
    return Unknown;
}

QList<ContentType::Type> ContentType::expandAllTypes()
{
    // Content Hub daemon crashes when queried with "all"; expand explicitly.
    return {
        Documents, Pictures, Music, Contacts, Videos, Links, EBooks, Text, Events
    };
}

QStringList ContentType::mimeTypesForShare(Type type)
{
    switch (type) {
    case Links:
        return {
            QStringLiteral("x-scheme-handler/mailto"),
            QStringLiteral("x-scheme-handler/http"),
            QStringLiteral("x-scheme-handler/https")
        };
    case Text:
        return {
            QStringLiteral("x-scheme-handler/mailto"),
            QStringLiteral("text/plain")
        };
    case Pictures:
        return { QStringLiteral("image/") };
    case Music:
        return { QStringLiteral("audio/") };
    case Videos:
        return { QStringLiteral("video/") };
    case Contacts:
        return {
            QStringLiteral("text/vcard"),
            QStringLiteral("text/x-vcard")
        };
    case EBooks:
        return {
            QStringLiteral("application/epub+zip"),
            QStringLiteral("application/x-mobipocket-ebook"),
            QStringLiteral("application/pdf")
        };
    case Documents:
        return {
            QStringLiteral("application/pdf"),
            QStringLiteral("text/plain"),
            QStringLiteral("application/vnd.oasis.opendocument.")
        };
    case Events:
        return { QStringLiteral("text/calendar") };
    case All:
        return {
            QStringLiteral("x-scheme-handler/mailto"),
            QStringLiteral("x-scheme-handler/http"),
            QStringLiteral("x-scheme-handler/https"),
            QStringLiteral("text/plain"),
            QStringLiteral("application/pdf"),
            QStringLiteral("image/"),
            QStringLiteral("audio/"),
            QStringLiteral("video/")
        };
    case Unknown:
    case Undefined:
        break;
    }
    return {};
}

QStringList ContentType::mimeTypesForDestination(Type type)
{
    switch (type) {
    case Links:
        return {
            QStringLiteral("x-scheme-handler/http"),
            QStringLiteral("x-scheme-handler/https"),
            QStringLiteral("x-scheme-handler/mailto")
        };
    case Text:
        return {
            QStringLiteral("text/plain"),
            QStringLiteral("x-scheme-handler/mailto")
        };
    case Documents:
        return {
            QStringLiteral("application/pdf"),
            QStringLiteral("text/plain"),
            QStringLiteral("text/html"),
            QStringLiteral("application/xhtml+xml"),
            QStringLiteral("application/x-mimearchive"),
            QStringLiteral("application/vnd.oasis.opendocument."),
            QStringLiteral("application/msword")
        };
    case Unknown:
        return {
            QStringLiteral("application/pdf"),
            QStringLiteral("text/plain")
        };
    default:
        return mimeTypesForShare(type);
    }
}
