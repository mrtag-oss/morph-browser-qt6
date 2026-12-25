/*
 * Pure Qt 6 Fusion UI foundation for Morph Browser (no Lomiri/Suru dependency).
 */
#pragma once

#include <QAbstractListModel>
#include <QColor>
#include <QEasingCurve>
#include <QObject>
#include <QQmlEngine>
#include <QQmlExtensionPlugin>
#include <QQuickImageProvider>
#include <QQuickItem>
#include <QRegularExpression>
#include <QSortFilterProxyModel>
#include <QUrl>
#include <QVariant>
#include <QVariantList>
#include <QVariantMap>

class MorphI18n : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString domain READ domain WRITE setDomain NOTIFY domainChanged)
    Q_PROPERTY(QString language READ language CONSTANT)
public:
    explicit MorphI18n(QObject *parent = nullptr);

    QString domain() const { return m_domain; }
    void setDomain(const QString &domain);
    QString language() const;

    Q_INVOKABLE void bindtextdomain(const QString &domain, const QString &directory);
    Q_INVOKABLE QString tr(const QString &text) const;
    Q_INVOKABLE QString tr(const QString &singular, const QString &plural, int n) const;
    Q_INVOKABLE QString dtr(const QString &domain, const QString &text) const;
    Q_INVOKABLE QString dtr(const QString &domain, const QString &singular, const QString &plural, int n) const;
    Q_INVOKABLE QString ctr(const QString &context, const QString &text) const;
    Q_INVOKABLE QString tag(const QString &text) const { return text; }

Q_SIGNALS:
    void domainChanged();

private:
    QString m_domain = QStringLiteral("morph-browser");
};

class MorphUnits : public QObject
{
    Q_OBJECT
    Q_PROPERTY(qreal gridUnit READ gridUnit CONSTANT)
public:
    explicit MorphUnits(QObject *parent = nullptr) : QObject(parent) {}

    qreal gridUnit() const { return 8.0; }
    Q_INVOKABLE qreal gu(qreal value) const { return qRound(value * 8.0); }
    Q_INVOKABLE qreal dp(qreal value) const { return qRound(value); }
};

class MorphPaletteValues : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QColor background MEMBER background NOTIFY changed)
    Q_PROPERTY(QColor backgroundText MEMBER backgroundText NOTIFY changed)
    Q_PROPERTY(QColor backgroundSecondaryText MEMBER backgroundSecondaryText NOTIFY changed)
    Q_PROPERTY(QColor backgroundTertiaryText MEMBER backgroundTertiaryText NOTIFY changed)
    Q_PROPERTY(QColor foreground MEMBER foreground NOTIFY changed)
    Q_PROPERTY(QColor foregroundText MEMBER foregroundText NOTIFY changed)
    Q_PROPERTY(QColor base MEMBER base NOTIFY changed)
    Q_PROPERTY(QColor baseText MEMBER baseText NOTIFY changed)
    Q_PROPERTY(QColor overlay MEMBER overlay NOTIFY changed)
    Q_PROPERTY(QColor overlayText MEMBER overlayText NOTIFY changed)
    Q_PROPERTY(QColor overlaySecondaryText MEMBER overlaySecondaryText NOTIFY changed)
    Q_PROPERTY(QColor focus MEMBER focus NOTIFY changed)
    Q_PROPERTY(QColor focusText MEMBER focusText NOTIFY changed)
    Q_PROPERTY(QColor positive MEMBER positive NOTIFY changed)
    Q_PROPERTY(QColor positiveText MEMBER positiveText NOTIFY changed)
    Q_PROPERTY(QColor negative MEMBER negative NOTIFY changed)
    Q_PROPERTY(QColor negativeText MEMBER negativeText NOTIFY changed)
    Q_PROPERTY(QColor activity MEMBER activity NOTIFY changed)
    Q_PROPERTY(QColor activityText MEMBER activityText NOTIFY changed)
    Q_PROPERTY(QColor position MEMBER position NOTIFY changed)
    Q_PROPERTY(QColor positionText MEMBER positionText NOTIFY changed)
    Q_PROPERTY(QColor field MEMBER field NOTIFY changed)
    Q_PROPERTY(QColor fieldText MEMBER fieldText NOTIFY changed)
    Q_PROPERTY(QColor raised MEMBER raised NOTIFY changed)
    Q_PROPERTY(QColor raisedText MEMBER raisedText NOTIFY changed)
    Q_PROPERTY(QColor raisedSecondaryText MEMBER raisedSecondaryText NOTIFY changed)
public:
    explicit MorphPaletteValues(QObject *parent = nullptr) : QObject(parent) {}

    QColor background;
    QColor backgroundText;
    QColor backgroundSecondaryText;
    QColor backgroundTertiaryText;
    QColor foreground;
    QColor foregroundText;
    QColor base;
    QColor baseText;
    QColor overlay;
    QColor overlayText;
    QColor overlaySecondaryText;
    QColor focus;
    QColor focusText;
    QColor positive;
    QColor positiveText;
    QColor negative;
    QColor negativeText;
    QColor activity;
    QColor activityText;
    QColor position;
    QColor positionText;
    QColor field;
    QColor fieldText;
    QColor raised;
    QColor raisedText;
    QColor raisedSecondaryText;

Q_SIGNALS:
    void changed();
};

class MorphPalette : public QObject
{
    Q_OBJECT
    Q_PROPERTY(MorphPaletteValues *normal READ normal CONSTANT)
    Q_PROPERTY(MorphPaletteValues *selected READ selected CONSTANT)
    Q_PROPERTY(MorphPaletteValues *disabled READ disabled CONSTANT)
    Q_PROPERTY(MorphPaletteValues *highlighted READ highlighted CONSTANT)
    Q_PROPERTY(MorphPaletteValues *focused READ focused CONSTANT)
public:
    explicit MorphPalette(QObject *parent = nullptr);

    MorphPaletteValues *normal() const { return m_normal; }
    MorphPaletteValues *selected() const { return m_selected; }
    MorphPaletteValues *disabled() const { return m_disabled; }
    MorphPaletteValues *highlighted() const { return m_highlighted; }
    MorphPaletteValues *focused() const { return m_focused; }

    void applyFusionPalette(bool dark);

private:
    MorphPaletteValues *m_normal;
    MorphPaletteValues *m_selected;
    MorphPaletteValues *m_disabled;
    MorphPaletteValues *m_highlighted;
    MorphPaletteValues *m_focused;
};

class MorphTheme : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString name READ name WRITE setName NOTIFY nameChanged)
    Q_PROPERTY(bool dark READ isDark NOTIFY nameChanged)
    Q_PROPERTY(MorphPalette *palette READ palette CONSTANT)
public:
    explicit MorphTheme(QObject *parent = nullptr);

    QString name() const { return m_name; }
    void setName(const QString &name);
    bool isDark() const { return m_dark; }
    MorphPalette *palette() const { return m_palette; }

Q_SIGNALS:
    void nameChanged();

private:
    void refreshPalette();

    QString m_name = QStringLiteral("Fusion.Light");
    bool m_dark = false;
    MorphPalette *m_palette;
};

class MorphFontUtils : public QObject
{
    Q_OBJECT
public:
    explicit MorphFontUtils(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE qreal sizeToPixels(const QString &size) const;
};

class MorphQuickUtils : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool touchScreenAvailable READ touchScreenAvailable CONSTANT)
    Q_PROPERTY(bool keyboardAttached READ keyboardAttached CONSTANT)
public:
    explicit MorphQuickUtils(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE QObject *rootItem(QObject *object) const;
    Q_INVOKABLE QString className(QObject *object) const;
    Q_INVOKABLE int slotPosition(QObject *object) const;
    Q_INVOKABLE QObject *viewItems(QObject *object) const;
    Q_INVOKABLE QObject *createPopupObject(const QVariant &popup, QObject *caller, QObject *parentItem, const QVariantMap &params) const;
    Q_INVOKABLE void destroyObject(QObject *obj) const;
    bool touchScreenAvailable() const;
    bool keyboardAttached() const { return true; }
};

class MorphAnimation : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int FastDuration READ fastDuration CONSTANT)
    Q_PROPERTY(int SnapDuration READ snapDuration CONSTANT)
    Q_PROPERTY(int BriskDuration READ briskDuration CONSTANT)
    Q_PROPERTY(int SleepyDuration READ sleepyDuration CONSTANT)
    Q_PROPERTY(QEasingCurve StandardEasing READ standardEasing CONSTANT)
public:
    explicit MorphAnimation(QObject *parent = nullptr) : QObject(parent) {}

    int fastDuration() const { return 120; }
    int snapDuration() const { return 160; }
    int briskDuration() const { return 220; }
    int sleepyDuration() const { return 360; }
    QEasingCurve standardEasing() const { return QEasingCurve(QEasingCurve::OutCubic); }
};

class MorphColors : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QColor darkGrey READ darkGrey CONSTANT)
    Q_PROPERTY(QColor porcelain READ porcelain CONSTANT)
    Q_PROPERTY(QColor silk READ silk CONSTANT)
    Q_PROPERTY(QColor slate READ slate CONSTANT)
    Q_PROPERTY(QColor graphite READ graphite CONSTANT)
    Q_PROPERTY(QColor inkstone READ inkstone CONSTANT)
    Q_PROPERTY(QColor jet READ jet CONSTANT)
    Q_PROPERTY(QColor blue READ blue CONSTANT)
    Q_PROPERTY(QColor green READ green CONSTANT)
    Q_PROPERTY(QColor red READ red CONSTANT)
    Q_PROPERTY(QColor orange READ orange CONSTANT)
public:
    explicit MorphColors(QObject *parent = nullptr) : QObject(parent) {}

    QColor darkGrey() const { return QColor(QStringLiteral("#2B2B2B")); }
    QColor porcelain() const { return QColor(QStringLiteral("#EFEFEF")); }
    QColor silk() const { return QColor(QStringLiteral("#DCDCDC")); }
    QColor slate() const { return QColor(QStringLiteral("#4A4A4A")); }
    QColor graphite() const { return QColor(QStringLiteral("#666666")); }
    QColor inkstone() const { return QColor(QStringLiteral("#333333")); }
    QColor jet() const { return QColor(QStringLiteral("#111111")); }
    QColor blue() const { return QColor(QStringLiteral("#308CC6")); }
    QColor green() const { return QColor(QStringLiteral("#2E8540")); }
    QColor red() const { return QColor(QStringLiteral("#C9372C")); }
    QColor orange() const { return QColor(QStringLiteral("#308CC6")); }
};

class MorphMathUtils : public QObject
{
    Q_OBJECT
public:
    explicit MorphMathUtils(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE qreal clamp(qreal x, qreal minVal, qreal maxVal) const
    {
        if (maxVal < minVal) {
            return minVal;
        }
        return qBound(minVal, x, maxVal);
    }
};

class MorphMimeData : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY dataChanged)
    Q_PROPERTY(QString html READ html WRITE setHtml NOTIFY dataChanged)
    Q_PROPERTY(QList<QUrl> urls READ urls WRITE setUrls NOTIFY dataChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY dataChanged)
    Q_PROPERTY(QStringList formats READ formats NOTIFY dataChanged)
    Q_PROPERTY(QVariant data READ data WRITE setData NOTIFY dataChanged)
public:
    explicit MorphMimeData(QObject *parent = nullptr) : QObject(parent) {}

    QString text() const { return m_text; }
    void setText(const QString &t) { m_text = t; Q_EMIT dataChanged(); }
    QString html() const { return m_html; }
    void setHtml(const QString &h) { m_html = h; Q_EMIT dataChanged(); }
    QList<QUrl> urls() const { return m_urls; }
    void setUrls(const QList<QUrl> &u) { m_urls = u; Q_EMIT dataChanged(); }
    QColor color() const { return m_color; }
    void setColor(const QColor &c) { m_color = c; Q_EMIT dataChanged(); }
    QStringList formats() const;
    QVariant data() const { return m_data; }
    void setData(const QVariant &d);

    void syncFromSystemClipboard();

Q_SIGNALS:
    void dataChanged();

private:
    QString m_text;
    QString m_html;
    QList<QUrl> m_urls;
    QColor m_color;
    QVariant m_data;
};

class MorphClipboard : public QObject
{
    Q_OBJECT
    Q_PROPERTY(MorphMimeData *data READ data NOTIFY dataChanged)
public:
    explicit MorphClipboard(QObject *parent = nullptr);

    MorphMimeData *data();
    Q_INVOKABLE void push(const QVariant &value);
    Q_INVOKABLE MorphMimeData *newData() const { return new MorphMimeData(); }

Q_SIGNALS:
    void dataChanged();

private:
    MorphMimeData *m_data;
};

class MorphFilterSpec : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString property READ property WRITE setProperty NOTIFY changed)
    Q_PROPERTY(QRegularExpression pattern READ pattern WRITE setPattern NOTIFY changed)
public:
    explicit MorphFilterSpec(QObject *parent = nullptr) : QObject(parent) {}

    QString property() const { return m_property; }
    void setProperty(const QString &prop);
    QRegularExpression pattern() const { return m_pattern; }
    void setPattern(const QRegularExpression &pat);

Q_SIGNALS:
    void changed();

private:
    QString m_property;
    QRegularExpression m_pattern;
};

class MorphSortSpec : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString property READ property WRITE setProperty NOTIFY changed)
    Q_PROPERTY(Qt::SortOrder order READ order WRITE setOrder NOTIFY changed)
public:
    explicit MorphSortSpec(QObject *parent = nullptr) : QObject(parent) {}

    QString property() const { return m_property; }
    void setProperty(const QString &prop);
    Qt::SortOrder order() const { return m_order; }
    void setOrder(Qt::SortOrder ord);

Q_SIGNALS:
    void changed();

private:
    QString m_property;
    Qt::SortOrder m_order = Qt::AscendingOrder;
};

class MorphSortFilterModel : public QSortFilterProxyModel
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel *model READ sourceModel WRITE setModel NOTIFY modelChanged)
    Q_PROPERTY(MorphFilterSpec *filter READ filter CONSTANT)
    Q_PROPERTY(MorphSortSpec *sort READ sort CONSTANT)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    explicit MorphSortFilterModel(QObject *parent = nullptr);

    void setModel(QAbstractItemModel *source);
    MorphFilterSpec *filter() const { return m_filter; }
    MorphSortSpec *sort() const { return m_sort; }
    int count() const { return rowCount(); }

    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int mapRowToSource(int row) const;

Q_SIGNALS:
    void modelChanged();
    void countChanged();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    int roleForName(const QString &name) const;
    void applyFilterAndSort();

    MorphFilterSpec *m_filter;
    MorphSortSpec *m_sort;
};

class MorphViewItemsAttached : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool selectMode READ selectMode WRITE setSelectMode NOTIFY selectModeChanged)
    Q_PROPERTY(QVariantList selectedIndices READ selectedIndices WRITE setSelectedIndices NOTIFY selectedIndicesChanged)
    Q_PROPERTY(bool dragMode READ dragMode WRITE setDragMode NOTIFY dragModeChanged)
public:
    explicit MorphViewItemsAttached(QObject *parent = nullptr) : QObject(parent) {}

    bool selectMode() const { return m_selectMode; }
    void setSelectMode(bool enabled);

    QVariantList selectedIndices() const { return m_selectedIndices; }
    void setSelectedIndices(const QVariantList &indices);

    bool dragMode() const { return m_dragMode; }
    void setDragMode(bool enabled);

    Q_INVOKABLE bool isSelected(int index) const;
    Q_INVOKABLE void setSelected(int index, bool selected);
    Q_INVOKABLE void toggleSelected(int index);

Q_SIGNALS:
    void selectModeChanged();
    void selectedIndicesChanged();
    void dragModeChanged();

private:
    bool m_selectMode = false;
    QVariantList m_selectedIndices;
    bool m_dragMode = false;
};

class MorphViewItems : public QObject
{
    Q_OBJECT
public:
    explicit MorphViewItems(QObject *parent = nullptr) : QObject(parent) {}
    static MorphViewItemsAttached *qmlAttachedProperties(QObject *object);
};
QML_DECLARE_TYPEINFO(MorphViewItems, QML_HAS_ATTACHED_PROPERTIES)

class MorphSlotsLayoutPadding : public QObject
{
    Q_OBJECT
    Q_PROPERTY(qreal top READ top WRITE setTop NOTIFY changed)
    Q_PROPERTY(qreal bottom READ bottom WRITE setBottom NOTIFY changed)
    Q_PROPERTY(qreal leading READ leading WRITE setLeading NOTIFY changed)
    Q_PROPERTY(qreal trailing READ trailing WRITE setTrailing NOTIFY changed)
public:
    explicit MorphSlotsLayoutPadding(QObject *parent = nullptr) : QObject(parent) {}
    qreal top() const { return m_top; }
    void setTop(qreal v) { if (!qFuzzyCompare(m_top, v)) { m_top = v; Q_EMIT changed(); } }
    qreal bottom() const { return m_bottom; }
    void setBottom(qreal v) { if (!qFuzzyCompare(m_bottom, v)) { m_bottom = v; Q_EMIT changed(); } }
    qreal leading() const { return m_leading; }
    void setLeading(qreal v) { if (!qFuzzyCompare(m_leading, v)) { m_leading = v; Q_EMIT changed(); } }
    qreal trailing() const { return m_trailing; }
    void setTrailing(qreal v) { if (!qFuzzyCompare(m_trailing, v)) { m_trailing = v; Q_EMIT changed(); } }

Q_SIGNALS:
    void changed();

private:
    qreal m_top = 8.0;
    qreal m_bottom = 8.0;
    qreal m_leading = 12.0;
    qreal m_trailing = 12.0;
};

class MorphSlotsLayoutAttached : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int position READ position WRITE setPosition NOTIFY positionChanged)
    Q_PROPERTY(bool overrideVerticalPositioning READ overrideVerticalPositioning WRITE setOverrideVerticalPositioning NOTIFY overrideVerticalPositioningChanged)
public:
    explicit MorphSlotsLayoutAttached(QObject *parent = nullptr) : QObject(parent) {}

    int position() const { return m_position; }
    void setPosition(int pos);
    bool overrideVerticalPositioning() const { return m_overrideVPos; }
    void setOverrideVerticalPositioning(bool v) { if (m_overrideVPos != v) { m_overrideVPos = v; Q_EMIT overrideVerticalPositioningChanged(); } }

Q_SIGNALS:
    void positionChanged();
    void overrideVerticalPositioningChanged();

private:
    int m_position = 1; // Trailing
    bool m_overrideVPos = false;
};

class MorphSlotsLayout : public QQuickItem
{
    Q_OBJECT
    Q_PROPERTY(QQuickItem *mainSlot READ mainSlot WRITE setMainSlot NOTIFY mainSlotChanged)
    Q_PROPERTY(MorphSlotsLayoutPadding *padding READ padding CONSTANT)
public:
    enum Position {
        Leading = 0,
        First = 0,
        Trailing = 1,
        Last = 2,
        Floating = 3
    };
    Q_ENUM(Position)

    explicit MorphSlotsLayout(QQuickItem *parent = nullptr);
    static MorphSlotsLayoutAttached *qmlAttachedProperties(QObject *object);

    QQuickItem *mainSlot() const { return m_mainSlot; }
    void setMainSlot(QQuickItem *slot);
    MorphSlotsLayoutPadding *padding() const { return m_padding; }

Q_SIGNALS:
    void mainSlotChanged();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF &newGeometry, const QRectF &oldGeometry) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;
    void updatePolish() override;

private:
    void connectParentWidth();
    void trackSlotItem(QQuickItem *item);
    void scheduleLayout();

    QQuickItem *m_mainSlot = nullptr;
    MorphSlotsLayoutPadding *m_padding = nullptr;
    QMetaObject::Connection m_parentWidthConn;
};
QML_DECLARE_TYPEINFO(MorphSlotsLayout, QML_HAS_ATTACHED_PROPERTIES)

class MorphUriHandler : public QObject
{
    Q_OBJECT
public:
    explicit MorphUriHandler(QObject *parent = nullptr) : QObject(parent) {}

Q_SIGNALS:
    void opened(const QStringList &uris);
};

class MorphScreenSaver : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool screenSaverEnabled READ screenSaverEnabled WRITE setScreenSaverEnabled NOTIFY screenSaverEnabledChanged)
public:
    explicit MorphScreenSaver(QObject *parent = nullptr) : QObject(parent) {}
    bool screenSaverEnabled() const { return m_enabled; }
    void setScreenSaverEnabled(bool enabled)
    {
        if (m_enabled != enabled) {
            m_enabled = enabled;
            Q_EMIT screenSaverEnabledChanged();
        }
    }

Q_SIGNALS:
    void screenSaverEnabledChanged();

private:
    bool m_enabled = true;
};

class MorphInputInfo : public QObject
{
    Q_OBJECT
public:
    enum DeviceType {
        Unknown = 0,
        Keyboard = 1,
        Mouse = 2,
        TouchScreen = 4,
        TouchPad = 8
    };
    Q_ENUM(DeviceType)
    explicit MorphInputInfo(QObject *parent = nullptr) : QObject(parent) {}
};

class MorphInputDeviceModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Roles {
        NameRole = Qt::UserRole + 1,
        DevicePathRole
    };

    explicit MorphInputDeviceModel(QObject *parent = nullptr);

    int filter() const { return m_filter; }
    void setFilter(int f);
    int count() const { return m_devices.size(); }

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

Q_SIGNALS:
    void filterChanged();
    void countChanged();
    void added(const QString &devicePath);
    void removed(const QString &devicePath);

private:
    void rebuild();

    int m_filter = 0;
    QStringList m_devices;
};

class MorphIconProvider : public QQuickImageProvider
{
public:
    MorphIconProvider();
    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;
};

class MorphUiPlugin : public QQmlExtensionPlugin
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:
    void registerTypes(const char *uri) override;
    void initializeEngine(QQmlEngine *engine, const char *uri) override;
};
