#ifndef MORPH_CONTENT_CONTENTSCOPE_H
#define MORPH_CONTENT_CONTENTSCOPE_H

#include <QObject>

/**
 * QML enum describing storage scope for ContentStore.
 */
class ContentScope : public QObject
{
    Q_OBJECT

public:
    enum Scope {
        System = 0,
        User = 1,
        App = 2
    };
    Q_ENUM(Scope)

    explicit ContentScope(QObject *parent = nullptr);
};

#endif // MORPH_CONTENT_CONTENTSCOPE_H
