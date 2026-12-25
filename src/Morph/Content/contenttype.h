#ifndef MORPH_CONTENT_CONTENTTYPE_H
#define MORPH_CONTENT_CONTENTTYPE_H

#include <QObject>
#include <QString>
#include <QStringList>

/**
 * QML enum and conversion helpers for Morph Content content categories.
 */
class ContentType : public QObject
{
    Q_OBJECT

public:
    enum Type {
        Undefined = -2,
        All = -1,
        Unknown = 0,
        Documents = 1,
        Pictures = 2,
        Music = 3,
        Contacts = 4,
        Videos = 5,
        Links = 6,
        EBooks = 7,
        Text = 8,
        Events = 9
    };
    Q_ENUM(Type)

    explicit ContentType(QObject *parent = nullptr);

    static QString toTypeId(int type);
    static Type fromTypeId(const QString &typeId);
    static QList<Type> expandAllTypes();
    static QStringList mimeTypesForShare(Type type);
    static QStringList mimeTypesForDestination(Type type);
};

#endif // MORPH_CONTENT_CONTENTTYPE_H
