#ifndef MORPH_CONTENT_CONTENTHANDLER_H
#define MORPH_CONTENT_CONTENTHANDLER_H

#include <QObject>

/**
 * QML enum wrapper describing the role of a ContentPeer (Source, Destination, Share).
 */
class ContentHandler : public QObject
{
    Q_OBJECT

public:
    enum Handler {
        Source = 0,
        Destination = 1,
        Share = 2
    };
    Q_ENUM(Handler)

    explicit ContentHandler(QObject *parent = nullptr);
};

#endif // MORPH_CONTENT_CONTENTHANDLER_H
