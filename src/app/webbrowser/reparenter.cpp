/*
 * Copyright 2016 Canonical Ltd.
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
 
#include "reparenter.h"

#include <QtCore/QPointer>
#include <QtCore/QVariantMap>
#include <QtQml>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQml/QQmlProperty>
#include <QtQuick/QQuickItem>

Reparenter::Reparenter()
{
}

// Upon deconstruction ensure that all created contexts are destroyed
Reparenter::~Reparenter()
{
    cleanup();
}

void Reparenter::cleanup()
{
    auto contexts = m_contexts;
    m_contexts.clear();

    for (auto i = contexts.begin(); i != contexts.end(); ++i) {
        QPointer<QQmlContext> context = i.key();
        QPointer<QObject> obj = i.value();

        if (QQuickItem *item = qobject_cast<QQuickItem *>(obj.data())) {
            item->setParentItem(nullptr);
            item->setVisible(false);
        }

        // If there is valid object then delete
        if (obj) {
            delete obj;
        }

        // If there is a valid context then delete
        if (context) {
            delete context;
        }
    }
}

// Create an object of the given component with the context given
// if no context is given then the context is the instance of this class
// this method is required so that a custom context can be created, so that
// when tabs are moved between Windows and the window is destroyed, its context
// it not also destroyed
QObject *Reparenter::createObject(QQmlComponent *comp, QQuickItem *parent, QVariantMap properties, QQuickItem *contextItem)
{
    // Make context for the object
    QPointer<QQmlContext> context;

    if (contextItem == Q_NULLPTR) {
        // Build context from parent when it belongs to a QML engine; otherwise fall back to component's engine.
        if (QQmlEngine *eng = parent ? qmlEngine(parent) : Q_NULLPTR) {
            context = new QQmlContext(eng->rootContext());
            context->setContextObject(parent);
        } else {
            QQmlEngine *compEng = qmlEngine(comp);
            context = new QQmlContext(compEng ? compEng->rootContext() : comp->creationContext());
        }
    } else {
        QQmlContext *ctx = QQmlEngine::contextForObject(contextItem);
        if (!ctx) {
            QQmlEngine *eng = qmlEngine(contextItem);
            if (!eng) {
                eng = qmlEngine(comp);
            }
            ctx = eng ? eng->rootContext() : comp->creationContext();
        }
        context = new QQmlContext(ctx);
        context->setContextObject(contextItem);
    }

    // Make component
    QPointer<QObject> obj = comp->beginCreate(context);

    // Set visual and actual parent
    reparent(qobject_cast<QQuickItem *>(obj), parent);

    // Load properties into object
    for (QString key : properties.keys()) {
        QQmlProperty::write(obj, key, properties.value(key));
    }

    // Add to store
    m_contexts.insert(context, obj);

    comp->completeCreate();

    return obj;
}

// Contexts that have been created by us, must be destroyed by us
// so this helper method destroys the context and object
void Reparenter::destroyContextAndObject(QQuickItem *item)
{
    if (!item) {
        return;
    }

    // Detach visual parent item so render thread does not touch it anymore
    item->setParentItem(nullptr);
    item->setVisible(false);

    QQmlContext *objContext = QQmlEngine::contextForObject(item);
    QQmlContext *context = nullptr;
    if (objContext && m_contexts.contains(objContext)) {
        context = objContext;
    } else if (objContext && objContext->parentContext() && m_contexts.contains(objContext->parentContext())) {
        context = objContext->parentContext();
    }

    if (context) {
        m_contexts.remove(context);
        context->deleteLater();
    }

    // Delete the object
    item->deleteLater();
}

// Reparent the actual objects parent and its visual parent
void Reparenter::reparent(QQuickItem *obj, QQuickItem *newParent)
{
    // Set object and visual parent
    obj->setParent(newParent);
    obj->setParentItem(newParent);
}

