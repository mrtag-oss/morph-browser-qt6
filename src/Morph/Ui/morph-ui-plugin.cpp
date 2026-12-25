/*
 * Pure Qt 6 Fusion UI plugin for Morph Browser.
 */
#include "morph-ui-plugin.h"
#include "morph-ui-icons.h"

#include <QByteArray>
#include <QClipboard>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QInputDevice>
#include <QMimeData>
#include <QPainter>
#include <QPalette>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSet>
#include <QStyleHints>
#include <QSvgRenderer>
#include <QUrlQuery>

#include <clocale>
#include <libintl.h>
#include <memory>

// -------------------- MorphI18n --------------------

MorphI18n::MorphI18n(QObject *parent)
    : QObject(parent)
{
    std::setlocale(LC_MESSAGES, "");
    const QString envLocale = qEnvironmentVariable("MORPH_BROWSER_LOCALE_DIR");
    const QString localeDir = (!envLocale.isEmpty() && QDir(envLocale).exists())
        ? envLocale
        : QStringLiteral("/usr/share/locale");
    bindtextdomain(m_domain, localeDir);
}

void MorphI18n::setDomain(const QString &domain)
{
    if (m_domain == domain) {
        return;
    }
    m_domain = domain;
    const QString envLocale = qEnvironmentVariable("MORPH_BROWSER_LOCALE_DIR");
    if (!envLocale.isEmpty() && QDir(envLocale).exists()) {
        bindtextdomain(m_domain, envLocale);
    }
    Q_EMIT domainChanged();
}

QString MorphI18n::language() const
{
    const QString lang = qEnvironmentVariable("LANGUAGE");
    if (!lang.isEmpty()) {
        return lang;
    }
    return qEnvironmentVariable("LANG");
}

void MorphI18n::bindtextdomain(const QString &domain, const QString &directory)
{
    if (domain.isEmpty() || directory.isEmpty()) {
        return;
    }
    const QByteArray dom = domain.toUtf8();
    const QByteArray dir = directory.toUtf8();
    ::bindtextdomain(dom.constData(), dir.constData());
    ::bind_textdomain_codeset(dom.constData(), "UTF-8");
}

QString MorphI18n::tr(const QString &text) const
{
    return dtr(m_domain, text);
}

QString MorphI18n::tr(const QString &singular, const QString &plural, int n) const
{
    return dtr(m_domain, singular, plural, n);
}

QString MorphI18n::dtr(const QString &domain, const QString &text) const
{
    if (text.isEmpty()) {
        return text;
    }
    const QString effectiveDomain = domain.isEmpty() ? m_domain : domain;
    const QByteArray dom = effectiveDomain.toUtf8();
    const QByteArray msg = text.toUtf8();
    const char *res = ::dgettext(dom.constData(), msg.constData());
    return res ? QString::fromUtf8(res) : text;
}

QString MorphI18n::dtr(const QString &domain, const QString &singular, const QString &plural, int n) const
{
    const QString effectiveDomain = domain.isEmpty() ? m_domain : domain;
    const QByteArray dom = effectiveDomain.toUtf8();
    const QByteArray s = singular.toUtf8();
    const QByteArray p = plural.toUtf8();
    const char *res = ::dngettext(dom.constData(), s.constData(), p.constData(), static_cast<unsigned long>(n));
    return res ? QString::fromUtf8(res) : (n == 1 ? singular : plural);
}

QString MorphI18n::ctr(const QString &context, const QString &text) const
{
    if (context.isEmpty()) {
        return tr(text);
    }
    const QByteArray dom = m_domain.toUtf8();
    const QByteArray ctxMsg = context.toUtf8() + '\x04' + text.toUtf8();
    const char *res = ::dgettext(dom.constData(), ctxMsg.constData());
    if (!res || std::strcmp(res, ctxMsg.constData()) == 0) {
        return tr(text);
    }
    return QString::fromUtf8(res);
}

// -------------------- MorphPalette & MorphTheme (Qt 6 Fusion) --------------------

MorphPalette::MorphPalette(QObject *parent)
    : QObject(parent)
    , m_normal(new MorphPaletteValues(this))
    , m_selected(new MorphPaletteValues(this))
    , m_disabled(new MorphPaletteValues(this))
    , m_highlighted(new MorphPaletteValues(this))
    , m_focused(new MorphPaletteValues(this))
{
    applyFusionPalette(false);
}

void MorphPalette::applyFusionPalette(bool dark)
{
    auto fill = [dark](MorphPaletteValues *v, bool isSelected, bool isDisabled) {
        if (!dark) {
            v->background = isSelected ? QColor(QStringLiteral("#D6EAF8")) : QColor(QStringLiteral("#EFEFEF"));
            v->backgroundText = isDisabled ? QColor(QStringLiteral("#8E8E8E")) : QColor(QStringLiteral("#1B1B1B"));
            v->backgroundSecondaryText = QColor(QStringLiteral("#5C5C5C"));
            v->backgroundTertiaryText = QColor(QStringLiteral("#767676"));
            v->foreground = isSelected ? QColor(QStringLiteral("#E5F1FB")) : QColor(QStringLiteral("#FFFFFF"));
            v->foregroundText = v->backgroundText;
            v->base = isSelected ? QColor(QStringLiteral("#308CC6")) : QColor(QStringLiteral("#C8C8C8"));
            v->baseText = v->backgroundText;
            v->overlay = QColor(QStringLiteral("#FFFFFF"));
            v->overlayText = QColor(QStringLiteral("#1B1B1B"));
            v->overlaySecondaryText = QColor(QStringLiteral("#5C5C5C"));
            v->focus = isDisabled ? QColor(QStringLiteral("#8BBEE0")) : QColor(QStringLiteral("#308CC6"));
            v->focusText = QColor(QStringLiteral("#FFFFFF"));
            v->positive = isDisabled ? QColor(QStringLiteral("#92C49E")) : QColor(QStringLiteral("#2E8540"));
            v->positiveText = QColor(QStringLiteral("#FFFFFF"));
            v->negative = isDisabled ? QColor(QStringLiteral("#DF9893")) : QColor(QStringLiteral("#C9372C"));
            v->negativeText = QColor(QStringLiteral("#FFFFFF"));
            v->activity = QColor(QStringLiteral("#308CC6"));
            v->activityText = QColor(QStringLiteral("#FFFFFF"));
            v->position = QColor(QStringLiteral("#DCDCDC"));
            v->positionText = QColor(QStringLiteral("#1B1B1B"));
            v->field = QColor(QStringLiteral("#FFFFFF"));
            v->fieldText = QColor(QStringLiteral("#1B1B1B"));
            v->raised = QColor(QStringLiteral("#F5F5F5"));
            v->raisedText = QColor(QStringLiteral("#1B1B1B"));
            v->raisedSecondaryText = QColor(QStringLiteral("#5C5C5C"));
        } else {
            v->background = isSelected ? QColor(QStringLiteral("#2B4D69")) : QColor(QStringLiteral("#2B2B2B"));
            v->backgroundText = isDisabled ? QColor(QStringLiteral("#7A7A7A")) : QColor(QStringLiteral("#EAEAEA"));
            v->backgroundSecondaryText = QColor(QStringLiteral("#B0B0B0"));
            v->backgroundTertiaryText = QColor(QStringLiteral("#8E8E8E"));
            v->foreground = isSelected ? QColor(QStringLiteral("#2E5372")) : QColor(QStringLiteral("#353535"));
            v->foregroundText = v->backgroundText;
            v->base = isSelected ? QColor(QStringLiteral("#3A9AD9")) : QColor(QStringLiteral("#525252"));
            v->baseText = v->backgroundText;
            v->overlay = QColor(QStringLiteral("#323232"));
            v->overlayText = QColor(QStringLiteral("#EAEAEA"));
            v->overlaySecondaryText = QColor(QStringLiteral("#B0B0B0"));
            v->focus = isDisabled ? QColor(QStringLiteral("#396380")) : QColor(QStringLiteral("#3A9AD9"));
            v->focusText = QColor(QStringLiteral("#FFFFFF"));
            v->positive = isDisabled ? QColor(QStringLiteral("#3B6E47")) : QColor(QStringLiteral("#3FA656"));
            v->positiveText = QColor(QStringLiteral("#FFFFFF"));
            v->negative = isDisabled ? QColor(QStringLiteral("#824440")) : QColor(QStringLiteral("#E05246"));
            v->negativeText = QColor(QStringLiteral("#FFFFFF"));
            v->activity = QColor(QStringLiteral("#3A9AD9"));
            v->activityText = QColor(QStringLiteral("#FFFFFF"));
            v->position = QColor(QStringLiteral("#424242"));
            v->positionText = QColor(QStringLiteral("#FFFFFF"));
            v->field = QColor(QStringLiteral("#232323"));
            v->fieldText = QColor(QStringLiteral("#EAEAEA"));
            v->raised = QColor(QStringLiteral("#3C3C3C"));
            v->raisedText = QColor(QStringLiteral("#EAEAEA"));
            v->raisedSecondaryText = QColor(QStringLiteral("#B0B0B0"));
        }
        Q_EMIT v->changed();
    };

    fill(m_normal, false, false);
    fill(m_selected, true, false);
    fill(m_disabled, false, true);
    fill(m_highlighted, true, false);
    fill(m_focused, false, false);

    // Keep Qt Fusion application QPalette aligned with the active light/dark mode
    if (auto *guiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        QPalette pal;
        if (!dark) {
            pal.setColor(QPalette::Window, QColor(QStringLiteral("#EFEFEF")));
            pal.setColor(QPalette::WindowText, QColor(QStringLiteral("#1B1B1B")));
            pal.setColor(QPalette::Base, QColor(QStringLiteral("#FFFFFF")));
            pal.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#F7F7F7")));
            pal.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#FFFFDC")));
            pal.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#1B1B1B")));
            pal.setColor(QPalette::Text, QColor(QStringLiteral("#1B1B1B")));
            pal.setColor(QPalette::Button, QColor(QStringLiteral("#EAEAEA")));
            pal.setColor(QPalette::ButtonText, QColor(QStringLiteral("#1B1B1B")));
            pal.setColor(QPalette::Highlight, QColor(QStringLiteral("#308CC6")));
            pal.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#FFFFFF")));
            pal.setColor(QPalette::Link, QColor(QStringLiteral("#1D6FA5")));
            pal.setColor(QPalette::Mid, QColor(QStringLiteral("#C8C8C8")));
            pal.setColor(QPalette::Dark, QColor(QStringLiteral("#A0A0A0")));
            pal.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#767676")));
        } else {
            pal.setColor(QPalette::Window, QColor(QStringLiteral("#2B2B2B")));
            pal.setColor(QPalette::WindowText, QColor(QStringLiteral("#EAEAEA")));
            pal.setColor(QPalette::Base, QColor(QStringLiteral("#232323")));
            pal.setColor(QPalette::AlternateBase, QColor(QStringLiteral("#303030")));
            pal.setColor(QPalette::ToolTipBase, QColor(QStringLiteral("#3A3A3A")));
            pal.setColor(QPalette::ToolTipText, QColor(QStringLiteral("#EAEAEA")));
            pal.setColor(QPalette::Text, QColor(QStringLiteral("#EAEAEA")));
            pal.setColor(QPalette::Button, QColor(QStringLiteral("#383838")));
            pal.setColor(QPalette::ButtonText, QColor(QStringLiteral("#EAEAEA")));
            pal.setColor(QPalette::Highlight, QColor(QStringLiteral("#3A9AD9")));
            pal.setColor(QPalette::HighlightedText, QColor(QStringLiteral("#FFFFFF")));
            pal.setColor(QPalette::Link, QColor(QStringLiteral("#5CB3EA")));
            pal.setColor(QPalette::Mid, QColor(QStringLiteral("#6E6E6E")));
            pal.setColor(QPalette::Dark, QColor(QStringLiteral("#505050")));
            pal.setColor(QPalette::Light, QColor(QStringLiteral("#555555")));
            pal.setColor(QPalette::PlaceholderText, QColor(QStringLiteral("#8E8E8E")));
        }
        guiApp->setPalette(pal);
    }
}

MorphTheme::MorphTheme(QObject *parent)
    : QObject(parent)
    , m_palette(new MorphPalette(this))
{
    if (auto *hints = QGuiApplication::styleHints()) {
        connect(hints, &QStyleHints::colorSchemeChanged, this, [this]() {
            if (m_name.isEmpty() || m_name == QLatin1String("System")) {
                refreshPalette();
            }
        });
    }
    refreshPalette();
}

void MorphTheme::setName(const QString &name)
{
    QString normalized = name.trimmed();
    if (normalized.contains(QLatin1String("Dark"), Qt::CaseInsensitive)) {
        normalized = QStringLiteral("Fusion.Dark");
    } else if (normalized.contains(QLatin1String("Light"), Qt::CaseInsensitive)
               || normalized.contains(QLatin1String("Ambiance"), Qt::CaseInsensitive)) {
        normalized = QStringLiteral("Fusion.Light");
    } else if (normalized.isEmpty() || normalized.compare(QLatin1String("System"), Qt::CaseInsensitive) == 0) {
        normalized = QStringLiteral("System");
    }
    if (m_name == normalized) {
        return;
    }
    m_name = normalized;
    refreshPalette();
    Q_EMIT nameChanged();
}

void MorphTheme::refreshPalette()
{
    bool nextDark = false;
    if (m_name == QLatin1String("Fusion.Dark")) {
        nextDark = true;
    } else if (m_name == QLatin1String("System")) {
        if (auto *hints = QGuiApplication::styleHints()) {
            nextDark = (hints->colorScheme() == Qt::ColorScheme::Dark);
        }
    }
    m_dark = nextDark;
    m_palette->applyFusionPalette(m_dark);
}

// -------------------- MorphFontUtils / MorphQuickUtils --------------------

qreal MorphFontUtils::sizeToPixels(const QString &size) const
{
    const QString s = size.toLower();
    if (s == QLatin1String("xx-small")) return 10.0;
    if (s == QLatin1String("x-small")) return 11.0;
    if (s == QLatin1String("small")) return 13.0;
    if (s == QLatin1String("medium")) return 14.0;
    if (s == QLatin1String("large")) return 18.0;
    if (s == QLatin1String("x-large")) return 22.0;
    return 14.0;
}

QObject *MorphQuickUtils::rootItem(QObject *object) const
{
    auto pickWindowRoot = [](QQuickWindow *win) -> QQuickItem * {
        if (!win || !win->contentItem()) {
            return nullptr;
        }
        QQuickItem *contentRoot = win->contentItem();
        QQuickItem *singleNonOverlay = nullptr;
        int nonOverlayCount = 0;
        for (QQuickItem *child : contentRoot->childItems()) {
            if (child && !child->inherits("QQuickOverlay")) {
                singleNonOverlay = child;
                ++nonOverlayCount;
            }
        }
        return (nonOverlayCount == 1 && singleNonOverlay) ? singleNonOverlay : contentRoot;
    };

    auto pickRoot = [&pickWindowRoot](QQuickItem *item) -> QQuickItem * {
        if (!item) {
            return nullptr;
        }
        if (item->window()) {
            return pickWindowRoot(item->window());
        }
        QQuickItem *top = item;
        while (top->parentItem()) {
            top = top->parentItem();
        }
        return top;
    };

    if (auto *item = qobject_cast<QQuickItem *>(object)) {
        return pickRoot(item);
    }
    if (auto *win = qobject_cast<QQuickWindow *>(object)) {
        return pickWindowRoot(win);
    }
    for (QObject *p = object ? object->parent() : nullptr; p; p = p->parent()) {
        if (auto *item = qobject_cast<QQuickItem *>(p)) {
            return pickRoot(item);
        }
        if (auto *win = qobject_cast<QQuickWindow *>(p)) {
            return pickWindowRoot(win);
        }
    }
    for (QWindow *w : QGuiApplication::topLevelWindows()) {
        if (auto *qw = qobject_cast<QQuickWindow *>(w); qw && qw->isVisible()) {
            if (auto *r = pickWindowRoot(qw)) {
                return r;
            }
        }
    }
    return nullptr;
}

QObject *MorphQuickUtils::createPopupObject(const QVariant &popup, QObject *caller, QObject *parentItem, const QVariantMap &params) const
{
    QQmlContext *callerCtx = caller ? qmlContext(caller) : nullptr;
    if (!callerCtx && parentItem) {
        callerCtx = qmlContext(parentItem);
    }
    QQmlEngine *engine = callerCtx ? callerCtx->engine() : (caller ? qmlEngine(caller) : nullptr);
    if (!engine && parentItem) {
        engine = qmlEngine(parentItem);
    }
    if (!engine) {
        engine = qmlEngine(this);
    }
    if (!engine) {
        return nullptr;
    }
    if (!callerCtx) {
        callerCtx = engine->rootContext();
    }

    QQmlComponent *comp = qobject_cast<QQmlComponent *>(popup.value<QObject *>());
    std::unique_ptr<QQmlComponent> ownedComp;
    if (!comp) {
        QUrl url;
        if (popup.typeId() == QMetaType::QUrl) {
            url = popup.toUrl();
        } else {
            const QString s = popup.toString();
            if (!s.isEmpty()) {
                url = QUrl(s);
                if (url.isRelative() && callerCtx) {
                    url = callerCtx->resolvedUrl(url);
                }
            }
        }
        if (!url.isValid()) {
            qWarning() << "PopupUtils.open: invalid popup argument:" << popup;
            return nullptr;
        }
        ownedComp = std::make_unique<QQmlComponent>(engine, url);
        comp = ownedComp.get();
        if (comp->isError()) {
            qWarning() << "PopupUtils.open failed to load component:" << url << comp->errorString();
            return nullptr;
        }
    }

    QQmlContext *createCtx = comp->creationContext() ? comp->creationContext() : callerCtx;
    QObject *obj = comp->beginCreate(createCtx);
    if (!obj) {
        qWarning() << "PopupUtils.open beginCreate failed:" << comp->errorString();
        return nullptr;
    }

    if (auto *parentQuick = qobject_cast<QQuickItem *>(parentItem)) {
        if (auto *objQuick = qobject_cast<QQuickItem *>(obj)) {
            objQuick->setParentItem(parentQuick);
        }
        obj->setParent(parentQuick);
    } else if (parentItem) {
        obj->setParent(parentItem);
    }

    QVariantMap initProps = params;
    if (caller && !initProps.contains(QStringLiteral("caller"))
        && obj->metaObject()->indexOfProperty("caller") >= 0) {
        initProps.insert(QStringLiteral("caller"), QVariant::fromValue(caller));
    }
    if (!initProps.isEmpty()) {
        comp->setInitialProperties(obj, initProps);
    }

    comp->completeCreate();
    QQmlEngine::setObjectOwnership(obj, QQmlEngine::JavaScriptOwnership);
    return obj;
}

void MorphQuickUtils::destroyObject(QObject *obj) const
{
    if (!obj) {
        return;
    }
    if (auto *item = qobject_cast<QQuickItem *>(obj)) {
        item->setVisible(false);
        item->setParentItem(nullptr);
    }
    obj->deleteLater();
}

QString MorphQuickUtils::className(QObject *object) const
{
    return object ? QString::fromLatin1(object->metaObject()->className()) : QString();
}

int MorphQuickUtils::slotPosition(QObject *object) const
{
    if (!object) {
        return MorphSlotsLayout::Trailing;
    }
    if (auto *att = qobject_cast<MorphSlotsLayoutAttached *>(
            qmlAttachedPropertiesObject<MorphSlotsLayout>(object, false))) {
        return att->position();
    }
    return MorphSlotsLayout::Trailing;
}

QObject *MorphQuickUtils::viewItems(QObject *object) const
{
    if (!object) {
        return nullptr;
    }
    return qmlAttachedPropertiesObject<MorphViewItems>(object, true);
}

bool MorphQuickUtils::touchScreenAvailable() const
{
    for (const QInputDevice *dev : QInputDevice::devices()) {
        if (dev->type() == QInputDevice::DeviceType::TouchScreen) {
            return true;
        }
    }
    return false;
}

// -------------------- MorphMimeData & MorphClipboard --------------------

QStringList MorphMimeData::formats() const
{
    QStringList f;
    if (!m_text.isEmpty()) f.append(QStringLiteral("text/plain"));
    if (!m_html.isEmpty()) f.append(QStringLiteral("text/html"));
    if (!m_urls.isEmpty()) f.append(QStringLiteral("text/uri-list"));
    if (m_color.isValid()) f.append(QStringLiteral("application/x-color"));
    return f;
}

void MorphMimeData::setData(const QVariant &d)
{
    m_data = d;
    if (d.typeId() == QMetaType::QString) {
        m_text = d.toString();
    } else if (d.typeId() == QMetaType::QUrl) {
        const QUrl u = d.toUrl();
        m_urls = {u};
        m_text = u.toString();
    } else if (d.canConvert<QVariantList>()) {
        const QVariantList list = d.toList();
        if (list.size() >= 2 && list.at(0).toString().startsWith(QLatin1String("text/"))) {
            const QString mime = list.at(0).toString();
            if (mime == QLatin1String("text/html")) {
                m_html = list.at(1).toString();
            } else {
                m_text = list.at(1).toString();
            }
        }
    }
    Q_EMIT dataChanged();
}

void MorphMimeData::syncFromSystemClipboard()
{
    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb) {
        return;
    }
    const QMimeData *md = cb->mimeData(QClipboard::Clipboard);
    m_text = md ? md->text() : QString();
    m_html = md ? md->html() : QString();
    m_urls = md ? md->urls() : QList<QUrl>();
    m_color = (md && md->hasColor()) ? md->colorData().value<QColor>() : QColor();
    m_data = m_text;
}

MorphClipboard::MorphClipboard(QObject *parent)
    : QObject(parent)
    , m_data(new MorphMimeData(this))
{
    if (QClipboard *cb = QGuiApplication::clipboard()) {
        connect(cb, &QClipboard::dataChanged, this, [this]() {
            m_data->syncFromSystemClipboard();
            Q_EMIT dataChanged();
        });
    }
    m_data->syncFromSystemClipboard();
}

MorphMimeData *MorphClipboard::data()
{
    m_data->syncFromSystemClipboard();
    return m_data;
}

void MorphClipboard::push(const QVariant &value)
{
    QClipboard *cb = QGuiApplication::clipboard();
    if (!cb) {
        return;
    }
    auto *md = new QMimeData();
    if (auto *morphMd = qobject_cast<MorphMimeData *>(value.value<QObject *>())) {
        if (!morphMd->text().isEmpty()) {
            md->setText(morphMd->text());
        }
        if (!morphMd->html().isEmpty()) {
            md->setHtml(morphMd->html());
        }
        if (!morphMd->urls().isEmpty()) {
            md->setUrls(morphMd->urls());
            if (!md->hasText()) {
                md->setText(morphMd->urls().first().toString());
            }
        }
        if (morphMd->color().isValid()) {
            md->setColorData(morphMd->color());
        }
    } else if (value.canConvert<QVariantList>()) {
        const QVariantList list = value.toList();
        for (int i = 0; i + 1 < list.size(); i += 2) {
            const QString mime = list.at(i).toString();
            const QVariant payload = list.at(i + 1);
            if (mime == QLatin1String("text/plain")) {
                md->setText(payload.toString());
            } else if (mime == QLatin1String("text/html")) {
                md->setHtml(payload.toString());
            } else if (mime == QLatin1String("text/uri-list")) {
                const QUrl u(payload.toString());
                if (u.isValid()) {
                    md->setUrls({u});
                }
                if (!md->hasText()) {
                    md->setText(payload.toString());
                }
            } else {
                md->setData(mime, payload.toByteArray());
            }
        }
    } else if (value.typeId() == QMetaType::QUrl) {
        const QUrl u = value.toUrl();
        md->setUrls({u});
        md->setText(u.toString());
    } else {
        md->setText(value.toString());
    }
    cb->setMimeData(md, QClipboard::Clipboard);
    m_data->syncFromSystemClipboard();
    Q_EMIT dataChanged();
}

// -------------------- MorphSortFilterModel --------------------

void MorphFilterSpec::setProperty(const QString &prop)
{
    if (m_property != prop) {
        m_property = prop;
        Q_EMIT changed();
    }
}

void MorphFilterSpec::setPattern(const QRegularExpression &pat)
{
    if (m_pattern != pat) {
        m_pattern = pat;
        Q_EMIT changed();
    }
}

void MorphSortSpec::setProperty(const QString &prop)
{
    if (m_property != prop) {
        m_property = prop;
        Q_EMIT changed();
    }
}

void MorphSortSpec::setOrder(Qt::SortOrder ord)
{
    if (m_order != ord) {
        m_order = ord;
        Q_EMIT changed();
    }
}

MorphSortFilterModel::MorphSortFilterModel(QObject *parent)
    : QSortFilterProxyModel(parent)
    , m_filter(new MorphFilterSpec(this))
    , m_sort(new MorphSortSpec(this))
{
    setDynamicSortFilter(true);
    connect(m_filter, &MorphFilterSpec::changed, this, &MorphSortFilterModel::applyFilterAndSort);
    connect(m_sort, &MorphSortSpec::changed, this, &MorphSortFilterModel::applyFilterAndSort);
    connect(this, &QAbstractItemModel::rowsInserted, this, &MorphSortFilterModel::countChanged);
    connect(this, &QAbstractItemModel::rowsRemoved, this, &MorphSortFilterModel::countChanged);
    connect(this, &QAbstractItemModel::modelReset, this, &MorphSortFilterModel::countChanged);
    connect(this, &QAbstractItemModel::layoutChanged, this, &MorphSortFilterModel::countChanged);
}

void MorphSortFilterModel::setModel(QAbstractItemModel *source)
{
    if (sourceModel() == source) {
        return;
    }
    if (sourceModel()) {
        disconnect(sourceModel(), &QAbstractItemModel::modelReset, this, &MorphSortFilterModel::applyFilterAndSort);
    }
    setSourceModel(source);
    if (source) {
        connect(source, &QAbstractItemModel::modelReset, this, &MorphSortFilterModel::applyFilterAndSort);
    }
    applyFilterAndSort();
    Q_EMIT modelChanged();
    Q_EMIT countChanged();
}

int MorphSortFilterModel::roleForName(const QString &name) const
{
    if (name.isEmpty() || !sourceModel()) {
        return -1;
    }
    const QHash<int, QByteArray> roles = sourceModel()->roleNames();
    const QByteArray target = name.toUtf8();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        if (it.value() == target) {
            return it.key();
        }
    }
    return -1;
}

void MorphSortFilterModel::applyFilterAndSort()
{
    const int fRole = roleForName(m_filter->property());
    beginFilterChange();
    if (fRole >= 0) {
        setFilterRole(fRole);
    }
    endFilterChange();

    const int sRole = roleForName(m_sort->property());
    if (sRole >= 0) {
        setSortRole(sRole);
        QSortFilterProxyModel::sort(0, m_sort->order());
    } else {
        QSortFilterProxyModel::sort(-1);
    }
    Q_EMIT countChanged();
}

bool MorphSortFilterModel::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QRegularExpression pat = m_filter->pattern();
    const QString prop = m_filter->property();
    if (prop.isEmpty() || !pat.isValid() || pat.pattern().isEmpty()) {
        return true;
    }
    if (!sourceModel()) {
        return true;
    }
    const int role = roleForName(prop);
    if (role < 0) {
        return true;
    }
    const QModelIndex idx = sourceModel()->index(sourceRow, 0, sourceParent);
    const QVariant val = sourceModel()->data(idx, role);
    return pat.match(val.toString()).hasMatch();
}

QVariantMap MorphSortFilterModel::get(int row) const
{
    QVariantMap out;
    if (row < 0 || row >= rowCount()) {
        return out;
    }
    const QModelIndex idx = index(row, 0);
    const QHash<int, QByteArray> roles = roleNames();
    for (auto it = roles.cbegin(); it != roles.cend(); ++it) {
        out.insert(QString::fromUtf8(it.value()), data(idx, it.key()));
    }
    return out;
}

int MorphSortFilterModel::mapRowToSource(int row) const
{
    if (row < 0 || row >= rowCount()) {
        return -1;
    }
    return mapToSource(index(row, 0)).row();
}

// -------------------- MorphViewItems --------------------

void MorphViewItemsAttached::setSelectMode(bool enabled)
{
    if (m_selectMode == enabled) {
        return;
    }
    m_selectMode = enabled;
    if (!m_selectMode && !m_selectedIndices.isEmpty()) {
        m_selectedIndices.clear();
        Q_EMIT selectedIndicesChanged();
    }
    Q_EMIT selectModeChanged();
}

void MorphViewItemsAttached::setSelectedIndices(const QVariantList &indices)
{
    if (m_selectedIndices == indices) {
        return;
    }
    m_selectedIndices = indices;
    Q_EMIT selectedIndicesChanged();
}

void MorphViewItemsAttached::setDragMode(bool enabled)
{
    if (m_dragMode == enabled) {
        return;
    }
    m_dragMode = enabled;
    Q_EMIT dragModeChanged();
}

bool MorphViewItemsAttached::isSelected(int index) const
{
    for (const QVariant &v : m_selectedIndices) {
        if (v.toInt() == index) {
            return true;
        }
    }
    return false;
}

void MorphViewItemsAttached::setSelected(int index, bool selected)
{
    const bool currently = isSelected(index);
    if (currently == selected) {
        return;
    }
    QVariantList next = m_selectedIndices;
    if (selected) {
        next.append(index);
    } else {
        for (int i = next.size() - 1; i >= 0; --i) {
            if (next.at(i).toInt() == index) {
                next.removeAt(i);
            }
        }
    }
    m_selectedIndices = next;
    Q_EMIT selectedIndicesChanged();
}

void MorphViewItemsAttached::toggleSelected(int index)
{
    setSelected(index, !isSelected(index));
}

MorphViewItemsAttached *MorphViewItems::qmlAttachedProperties(QObject *object)
{
    return new MorphViewItemsAttached(object);
}

// -------------------- MorphSlotsLayout --------------------

void MorphSlotsLayoutAttached::setPosition(int pos)
{
    if (m_position != pos) {
        m_position = pos;
        Q_EMIT positionChanged();
        if (auto *item = qobject_cast<QQuickItem *>(parent())) {
            if (auto *layout = qobject_cast<MorphSlotsLayout *>(item->parentItem())) {
                layout->polish();
            }
        }
    }
}

MorphSlotsLayout::MorphSlotsLayout(QQuickItem *parent)
    : QQuickItem(parent)
    , m_padding(new MorphSlotsLayoutPadding(this))
{
    connect(m_padding, &MorphSlotsLayoutPadding::changed, this, &MorphSlotsLayout::scheduleLayout);
    setImplicitHeight(44.0);
}

MorphSlotsLayoutAttached *MorphSlotsLayout::qmlAttachedProperties(QObject *object)
{
    return new MorphSlotsLayoutAttached(object);
}

void MorphSlotsLayout::setMainSlot(QQuickItem *slot)
{
    if (m_mainSlot == slot) {
        return;
    }
    m_mainSlot = slot;
    if (m_mainSlot) {
        if (m_mainSlot->parentItem() != this) {
            m_mainSlot->setParentItem(this);
        }
        trackSlotItem(m_mainSlot);
    }
    Q_EMIT mainSlotChanged();
    scheduleLayout();
}

void MorphSlotsLayout::connectParentWidth()
{
    if (m_parentWidthConn) {
        disconnect(m_parentWidthConn);
    }
    if (QQuickItem *p = parentItem()) {
        if (width() <= 0.0 && p->width() > 0.0) {
            setWidth(p->width());
        }
        m_parentWidthConn = connect(p, &QQuickItem::widthChanged, this, [this, p]() {
            setWidth(p->width());
        });
    }
}

void MorphSlotsLayout::trackSlotItem(QQuickItem *item)
{
    if (!item || item->property("_morphSlotTracked").toBool()) {
        return;
    }
    item->setProperty("_morphSlotTracked", true);
    connect(item, &QQuickItem::implicitWidthChanged, this, &MorphSlotsLayout::scheduleLayout);
    connect(item, &QQuickItem::implicitHeightChanged, this, &MorphSlotsLayout::scheduleLayout);
    connect(item, &QQuickItem::widthChanged, this, &MorphSlotsLayout::scheduleLayout);
    connect(item, &QQuickItem::heightChanged, this, &MorphSlotsLayout::scheduleLayout);
    connect(item, &QQuickItem::visibleChanged, this, &MorphSlotsLayout::scheduleLayout);
}

void MorphSlotsLayout::scheduleLayout()
{
    polish();
}

void MorphSlotsLayout::componentComplete()
{
    QQuickItem::componentComplete();
    connectParentWidth();
    for (QQuickItem *child : childItems()) {
        trackSlotItem(child);
    }
    polish();
}

void MorphSlotsLayout::geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChange(newGeometry, oldGeometry);
    if (!qFuzzyCompare(newGeometry.width(), oldGeometry.width())
        || !qFuzzyCompare(newGeometry.height(), oldGeometry.height())) {
        polish();
    }
}

void MorphSlotsLayout::itemChange(ItemChange change, const ItemChangeData &value)
{
    QQuickItem::itemChange(change, value);
    if (change == ItemParentHasChanged) {
        connectParentWidth();
        polish();
    } else if (change == ItemChildAddedChange && value.item) {
        trackSlotItem(value.item);
        polish();
    } else if (change == ItemChildRemovedChange) {
        if (value.item == m_mainSlot) {
            m_mainSlot = nullptr;
        }
        polish();
    }
}

void MorphSlotsLayout::updatePolish()
{
    const qreal w = width() > 0.0 ? width() : (parentItem() ? parentItem()->width() : 300.0);
    const qreal spacing = 10.0;

    QList<QQuickItem *> leading;
    QList<QQuickItem *> trailing;
    for (QQuickItem *c : childItems()) {
        if (!c || c == m_mainSlot || !c->isVisible()) {
            continue;
        }
        int pos = MorphSlotsLayout::Trailing;
        if (auto *att = qobject_cast<MorphSlotsLayoutAttached *>(
                qmlAttachedPropertiesObject<MorphSlotsLayout>(c, false))) {
            pos = att->position();
        }
        if (pos == MorphSlotsLayout::Leading || pos == MorphSlotsLayout::First) {
            leading.append(c);
        } else {
            trailing.append(c);
        }
    }

    auto itemW = [](QQuickItem *c) -> qreal {
        return c->width() > 0.0 ? c->width() : c->implicitWidth();
    };
    auto itemH = [](QQuickItem *c) -> qreal {
        return c->height() > 0.0 ? c->height() : c->implicitHeight();
    };

    qreal maxH = 0.0;
    qreal leftX = m_padding->leading();
    for (QQuickItem *c : leading) {
        const qreal cw = itemW(c);
        const qreal ch = itemH(c);
        c->setX(leftX);
        leftX += cw + spacing;
        maxH = qMax(maxH, ch);
    }

    qreal rightX = w - m_padding->trailing();
    for (int i = trailing.size() - 1; i >= 0; --i) {
        QQuickItem *c = trailing.at(i);
        const qreal cw = itemW(c);
        const qreal ch = itemH(c);
        rightX -= cw;
        c->setX(rightX);
        rightX -= spacing;
        maxH = qMax(maxH, ch);
    }

    if (m_mainSlot && m_mainSlot->isVisible()) {
        const qreal mainLeft = leading.isEmpty() ? m_padding->leading() : leftX;
        const qreal mainRight = trailing.isEmpty() ? (w - m_padding->trailing()) : rightX;
        const qreal mainW = qMax<qreal>(0.0, mainRight - mainLeft);
        m_mainSlot->setX(mainLeft);
        if (!qFuzzyCompare(m_mainSlot->width(), mainW)) {
            m_mainSlot->setWidth(mainW);
        }
        maxH = qMax(maxH, itemH(m_mainSlot));
    }

    const qreal targetH = qMax<qreal>(44.0, maxH + m_padding->top() + m_padding->bottom());
    if (!qFuzzyCompare(implicitHeight(), targetH)) {
        setImplicitHeight(targetH);
    }
    if (!qFuzzyCompare(height(), targetH)) {
        setHeight(targetH);
    }

    const qreal availH = height();
    auto centerY = [availH, &itemH](QQuickItem *c) {
        if (!c) return;
        if (auto *att = qobject_cast<MorphSlotsLayoutAttached *>(
                qmlAttachedPropertiesObject<MorphSlotsLayout>(c, false))) {
            if (att->overrideVerticalPositioning()) {
                return;
            }
        }
        c->setY(qMax<qreal>(0.0, (availH - itemH(c)) / 2.0));
    };
    for (QQuickItem *c : leading) centerY(c);
    for (QQuickItem *c : trailing) centerY(c);
    centerY(m_mainSlot);
}

// -------------------- MorphInputDeviceModel --------------------

MorphInputDeviceModel::MorphInputDeviceModel(QObject *parent)
    : QAbstractListModel(parent)
{
    rebuild();
}

void MorphInputDeviceModel::setFilter(int f)
{
    if (m_filter != f) {
        m_filter = f;
        rebuild();
        Q_EMIT filterChanged();
    }
}

void MorphInputDeviceModel::rebuild()
{
    beginResetModel();
    m_devices.clear();
    QSet<QString> seen;

    for (const QInputDevice *dev : QInputDevice::devices()) {
        bool match = (m_filter == 0);
        if ((m_filter & MorphInputInfo::Keyboard) && dev->type() == QInputDevice::DeviceType::Keyboard) {
            match = true;
        }
        if ((m_filter & MorphInputInfo::Mouse) && dev->type() == QInputDevice::DeviceType::Mouse) {
            match = true;
        }
        if ((m_filter & MorphInputInfo::TouchScreen) && dev->type() == QInputDevice::DeviceType::TouchScreen) {
            match = true;
        }
        if ((m_filter & MorphInputInfo::TouchPad) && dev->type() == QInputDevice::DeviceType::TouchPad) {
            match = true;
        }
        if (match && !seen.contains(dev->name())) {
            seen.insert(dev->name());
            m_devices.append(dev->name());
        }
    }

    // Also inspect Linux /sys/class/input so Wayland sessions (where Qt does not
    // synthesize QInputDevice entries until pointer enter) accurately detect mice,
    // touchpads, keyboards, and touchscreens just like udev-backed models.
    auto readLineTrimmed = [](const QString &path) -> QString {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return QString();
        return QString::fromUtf8(f.readAll()).trimmed();
    };
    auto hasBit = [](const QString &hexWords, int bit) -> bool {
        if (hexWords.isEmpty() || bit < 0) return false;
        const QStringList parts = hexWords.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        const int wordBits = static_cast<int>(sizeof(unsigned long) * 8);
        const int wordIdxFromRight = bit / wordBits;
        const int bitInWord = bit % wordBits;
        const int idx = parts.size() - 1 - wordIdxFromRight;
        if (idx < 0 || idx >= parts.size()) return false;
        bool ok = false;
        const qulonglong val = parts.at(idx).toULongLong(&ok, 16);
        return ok && ((val & (qulonglong(1) << bitInWord)) != 0);
    };

    QDir sysInput(QStringLiteral("/sys/class/input"));
    if (sysInput.exists()) {
        const QStringList entries = sysInput.entryList({QStringLiteral("input*")}, QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &entry : entries) {
            const QString base = sysInput.filePath(entry);
            const QString name = readLineTrimmed(base + QStringLiteral("/name"));
            if (name.isEmpty()) continue;
            const QString lower = name.toLower();
            const QString capEv = readLineTrimmed(base + QStringLiteral("/capabilities/ev"));
            const QString capRel = readLineTrimmed(base + QStringLiteral("/capabilities/rel"));
            const QString capAbs = readLineTrimmed(base + QStringLiteral("/capabilities/abs"));
            const QString capKey = readLineTrimmed(base + QStringLiteral("/capabilities/key"));
            const QString props = readLineTrimmed(base + QStringLiteral("/properties"));

            const bool hasRelXY = hasBit(capEv, 2) && hasBit(capRel, 0) && hasBit(capRel, 1);
            const bool hasAbsXY = hasBit(capEv, 3) && hasBit(capAbs, 0) && hasBit(capAbs, 1);
            const bool isDirect = hasBit(props, 1); // INPUT_PROP_DIRECT
            const bool isPointerProp = hasBit(props, 0); // INPUT_PROP_POINTER
            const bool hasTouchpadName = lower.contains(QLatin1String("touchpad")) || lower.contains(QLatin1String("synaptics")) || lower.contains(QLatin1String("trackpad"));
            const bool hasMouseSubdir = !QDir(base).entryList({QStringLiteral("mouse*")}, QDir::Dirs | QDir::NoDotAndDotDot).isEmpty();
            const bool hasAlphaKeys = hasBit(capEv, 1) && hasBit(capKey, 30) && hasBit(capKey, 48); // KEY_A & KEY_B

            const bool isTouchPad = hasTouchpadName || (hasAbsXY && !isDirect && isPointerProp && hasBit(capKey, 325 /* BTN_TOOL_FINGER */));
            const bool isTouchScreen = !isTouchPad && (isDirect && hasAbsXY && (hasBit(capKey, 330 /* BTN_TOUCH */) || hasBit(capAbs, 53 /* ABS_MT_POSITION_X */)));
            const bool isMouse = !isTouchPad && !isTouchScreen && (hasRelXY || (hasMouseSubdir && !isDirect));
            const bool isKeyboard = hasAlphaKeys;

            bool match = (m_filter == 0);
            if ((m_filter & MorphInputInfo::Mouse) && isMouse) match = true;
            if ((m_filter & MorphInputInfo::TouchPad) && isTouchPad) match = true;
            if ((m_filter & MorphInputInfo::TouchScreen) && isTouchScreen) match = true;
            if ((m_filter & MorphInputInfo::Keyboard) && isKeyboard) match = true;

            if (match && !seen.contains(name)) {
                seen.insert(name);
                m_devices.append(name);
            }
        }
    }

    endResetModel();
    Q_EMIT countChanged();
}

int MorphInputDeviceModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_devices.size();
}

QVariant MorphInputDeviceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_devices.size()) {
        return QVariant();
    }
    if (role == NameRole || role == Qt::DisplayRole) {
        return m_devices.at(index.row());
    }
    if (role == DevicePathRole) {
        return QString();
    }
    return QVariant();
}

QHash<int, QByteArray> MorphInputDeviceModel::roleNames() const
{
    return {
        {NameRole, QByteArrayLiteral("name")},
        {DevicePathRole, QByteArrayLiteral("devicePath")},
    };
}

// -------------------- MorphIconProvider --------------------

MorphIconProvider::MorphIconProvider()
    : QQuickImageProvider(QQuickImageProvider::Pixmap)
{
}

QPixmap MorphIconProvider::requestPixmap(const QString &id, QSize *size, const QSize &requestedSize)
{
    const int w = requestedSize.width() > 0 ? requestedSize.width() : 24;
    const int h = requestedSize.height() > 0 ? requestedSize.height() : 24;
    if (size) {
        *size = QSize(w, h);
    }

    QString iconName = id;
    QColor tintColor;
    const int qIdx = id.indexOf(QLatin1Char('?'));
    if (qIdx >= 0) {
        iconName = id.left(qIdx);
        const QUrlQuery query(id.mid(qIdx + 1));
        const QString colStr = query.queryItemValue(QStringLiteral("color"));
        if (!colStr.isEmpty()) {
            const QColor parsed(colStr);
            if (parsed.isValid()) {
                tintColor = parsed;
            }
        }
    }
    iconName = iconName.trimmed();
    QString defaultStroke = QStringLiteral("#1B1B1B");
    if (auto *guiApp = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        const QColor wt = guiApp->palette().color(QPalette::WindowText);
        if (wt.isValid()) {
            defaultStroke = wt.name(QColor::HexRgb);
        }
    }
    const QString strokeColor = tintColor.isValid()
        ? tintColor.name(QColor::HexRgb)
        : defaultStroke;

    const auto &icons = morphBuiltinSvgIcons();
    QString body = icons.value(iconName);
    if (body.isEmpty() && iconName.endsWith(QLatin1String("-symbolic"))) {
        body = icons.value(iconName.left(iconName.size() - 9));
    }

    auto renderSvg = [w, h, &strokeColor](const QString &svgBody) -> QPixmap {
        const QString svgDoc = QStringLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' "
            "fill='none' stroke='%1' color='%1' stroke-width='1.9' "
            "stroke-linecap='round' stroke-linejoin='round'>%2</svg>")
            .arg(strokeColor, svgBody);
        QSvgRenderer renderer(svgDoc.toUtf8());
        QPixmap pm(w, h);
        pm.fill(Qt::transparent);
        QPainter p(&pm);
        p.setRenderHint(QPainter::Antialiasing, true);
        renderer.render(&p, QRectF(0, 0, w, h));
        p.end();
        return pm;
    };

    if (!body.isEmpty()) {
        return renderSvg(body);
    }

    // Fallback to standard desktop icon theme (non-Suru, e.g. Adwaita/hicolor)
    QIcon icon = QIcon::fromTheme(iconName);
    if (icon.isNull() && !iconName.endsWith(QLatin1String("-symbolic"))) {
        icon = QIcon::fromTheme(iconName + QStringLiteral("-symbolic"));
    }
    if (!icon.isNull()) {
        QPixmap pm = icon.pixmap(QSize(w, h));
        if (!pm.isNull() && tintColor.isValid()) {
            QPixmap tinted(pm.size());
            tinted.fill(Qt::transparent);
            QPainter p(&tinted);
            p.drawPixmap(0, 0, pm);
            p.setCompositionMode(QPainter::CompositionMode_SourceIn);
            p.fillRect(tinted.rect(), tintColor);
            p.end();
            return tinted;
        }
        return pm;
    }

    // Smart MIME / generic category fallback so download/file icons are never blank
    const QString lower = iconName.toLower();
    if (lower.contains(QLatin1String("archive")) || lower.contains(QLatin1String("tar"))
        || lower.contains(QLatin1String("zip")) || lower.contains(QLatin1String("gzip"))
        || lower.contains(QLatin1String("bzip")) || lower.contains(QLatin1String("xz"))
        || lower.contains(QLatin1String("compress")) || lower.contains(QLatin1String("package"))
        || lower.contains(QLatin1String("deb")) || lower.contains(QLatin1String("rpm"))) {
        return renderSvg(icons.value(QStringLiteral("package-x-generic")));
    }
    if (lower.contains(QLatin1String("pdf"))) {
        return renderSvg(icons.value(QStringLiteral("application-pdf")));
    }
    if (lower.startsWith(QLatin1String("image")) || lower.contains(QLatin1String("picture"))) {
        return renderSvg(icons.value(QStringLiteral("image-x-generic")));
    }
    if (lower.startsWith(QLatin1String("video")) || lower.contains(QLatin1String("movie"))) {
        return renderSvg(icons.value(QStringLiteral("video-x-generic")));
    }
    if (lower.startsWith(QLatin1String("audio")) || lower.contains(QLatin1String("sound"))) {
        return renderSvg(icons.value(QStringLiteral("audio-x-generic")));
    }
    if (lower.startsWith(QLatin1String("text"))) {
        return renderSvg(icons.value(QStringLiteral("text-x-generic")));
    }
    if (!lower.isEmpty()) {
        return renderSvg(icons.value(QStringLiteral("file")));
    }

    QPixmap pm(w, h);
    pm.fill(Qt::transparent);
    return pm;
}

// -------------------- MorphUiPlugin --------------------

void MorphUiPlugin::registerTypes(const char *uri)
{
    if (QQuickStyle::name().isEmpty()) {
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
    }

    qmlRegisterType<MorphSortFilterModel>(uri, 1, 0, "SortFilterModel");
    qmlRegisterUncreatableType<MorphFilterSpec>(uri, 1, 0, "FilterSpec", QStringLiteral("Owned by SortFilterModel"));
    qmlRegisterUncreatableType<MorphSortSpec>(uri, 1, 0, "SortSpec", QStringLiteral("Owned by SortFilterModel"));
    qmlRegisterUncreatableType<MorphPaletteValues>(uri, 1, 0, "PaletteValues", QStringLiteral("Owned by Theme"));
    qmlRegisterUncreatableType<MorphPalette>(uri, 1, 0, "Palette", QStringLiteral("Owned by Theme"));
    qmlRegisterUncreatableType<MorphTheme>(uri, 1, 0, "Theme", QStringLiteral("Context singleton"));
    qmlRegisterUncreatableType<MorphViewItems>(uri, 1, 0, "ViewItems", QStringLiteral("Attached property only"));
    qmlRegisterType<MorphSlotsLayout>(uri, 1, 0, "SlotsLayout");
    qmlRegisterUncreatableType<MorphSlotsLayoutPadding>(uri, 1, 0, "SlotsLayoutPadding", QStringLiteral("Owned by SlotsLayout"));
    qmlRegisterType<MorphMimeData>(uri, 1, 0, "MimeData");
    qmlRegisterType<MorphScreenSaver>(uri, 1, 0, "ScreenSaver");
    qmlRegisterUncreatableType<MorphInputInfo>(uri, 1, 0, "InputInfo", QStringLiteral("Enum container"));
    qmlRegisterType<MorphInputDeviceModel>(uri, 1, 0, "InputDeviceModel");
}

void MorphUiPlugin::initializeEngine(QQmlEngine *engine, const char *uri)
{
    Q_UNUSED(uri);
    if (!engine) {
        return;
    }
    if (!engine->imageProvider(QStringLiteral("theme"))) {
        engine->addImageProvider(QStringLiteral("theme"), new MorphIconProvider());
    }
    if (!engine->imageProvider(QStringLiteral("morph-icon"))) {
        engine->addImageProvider(QStringLiteral("morph-icon"), new MorphIconProvider());
    }

    QQmlContext *ctx = engine->rootContext();
    auto ensureContextObj = [engine, ctx](const QString &name, auto factory) {
        if (!ctx->contextProperty(name).isValid()) {
            ctx->setContextProperty(name, factory(engine));
        }
    };
    ensureContextObj(QStringLiteral("i18n"), [](QObject *p) { return new MorphI18n(p); });
    ensureContextObj(QStringLiteral("units"), [](QObject *p) { return new MorphUnits(p); });
    ensureContextObj(QStringLiteral("theme"), [](QObject *p) { return new MorphTheme(p); });
    ensureContextObj(QStringLiteral("FontUtils"), [](QObject *p) { return new MorphFontUtils(p); });
    ensureContextObj(QStringLiteral("QuickUtils"), [](QObject *p) { return new MorphQuickUtils(p); });
    ensureContextObj(QStringLiteral("Clipboard"), [](QObject *p) { return new MorphClipboard(p); });
    ensureContextObj(QStringLiteral("MorphAnimation"), [](QObject *p) { return new MorphAnimation(p); });
    ensureContextObj(QStringLiteral("MorphColors"), [](QObject *p) { return new MorphColors(p); });
    ensureContextObj(QStringLiteral("MathUtils"), [](QObject *p) { return new MorphMathUtils(p); });
    ensureContextObj(QStringLiteral("UriHandler"), [](QObject *p) { return new MorphUriHandler(p); });
}
