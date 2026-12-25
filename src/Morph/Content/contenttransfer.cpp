#include "contenttransfer.h"
#include "contentitem.h"

#include <QFileDialog>
#include <QPointer>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

namespace {

ContentTransfer::Direction handlerToDirection(ContentHandler::Handler handler)
{
    switch (handler) {
    case ContentHandler::Source:
        return ContentTransfer::Import;
    case ContentHandler::Destination:
        return ContentTransfer::Export;
    case ContentHandler::Share:
        return ContentTransfer::Share;
    }
    return ContentTransfer::Share;
}

QString fileDialogFilterForContentType(ContentType::Type type)
{
    switch (type) {
    case ContentType::Pictures:
        return QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.gif *.bmp *.svg);;All Files (*)");
    case ContentType::Music:
        return QStringLiteral("Audio (*.mp3 *.ogg *.flac *.wav *.m4a *.opus);;All Files (*)");
    case ContentType::Videos:
        return QStringLiteral("Videos (*.mp4 *.webm *.mkv *.avi *.mov);;All Files (*)");
    case ContentType::Documents:
    case ContentType::EBooks:
        return QStringLiteral("Documents (*.pdf *.txt *.odt *.doc *.docx *.epub);;All Files (*)");
    default:
        return QStringLiteral("All Files (*)");
    }
}

} // namespace

ContentTransfer::ContentTransfer(QObject *parent)
    : QObject(parent)
{
}

ContentTransfer::ContentTransfer(const PeerRegistry::PeerInfo &peer,
                                 ContentHandler::Handler handler,
                                 ContentType::Type type,
                                 QObject *parent)
    : QObject(parent)
    , m_peer(peer)
    , m_handler(handler)
    , m_contentType(type)
    , m_direction(handlerToDirection(handler))
    , m_state(handler == ContentHandler::Source ? Initiated : InProgress)
{
}

ContentTransfer::State ContentTransfer::state() const
{
    return m_state;
}

void ContentTransfer::updateStateInternal(State newState)
{
    if (m_state == newState) {
        return;
    }
    m_state = newState;
    Q_EMIT stateChanged();
}

void ContentTransfer::setState(State state)
{
    if (state == m_state) {
        return;
    }

    if (state == Charged && (m_state == InProgress || m_state == Downloaded || m_state == Initiated || m_state == Created)) {
        const bool ok = deliverChargedItems();
        updateStateInternal(ok ? Charged : Aborted);
        return;
    }

    if (state == Finalized) {
        finalize();
        return;
    }

    updateStateInternal(state);
}

ContentTransfer::Direction ContentTransfer::direction() const
{
    return m_direction;
}

ContentTransfer::SelectionType ContentTransfer::selectionType() const
{
    return m_selectionType;
}

void ContentTransfer::setSelectionType(SelectionType type)
{
    if (m_selectionType == type) {
        return;
    }
    m_selectionType = type;
    Q_EMIT selectionTypeChanged();
}

QString ContentTransfer::store() const
{
    return m_storePath;
}

void ContentTransfer::setStorePath(const QString &storePath)
{
    if (m_storePath == storePath) {
        return;
    }
    m_storePath = storePath;
    Q_EMIT storeChanged();
}

void ContentTransfer::setStore(ContentStore *contentStore)
{
    if (contentStore) {
        setStorePath(contentStore->uri());
    }
}

QVariantList ContentTransfer::items() const
{
    return m_items;
}

void ContentTransfer::setItems(const QVariantList &items)
{
    m_items = items;
    Q_EMIT itemsChanged();
}

QString ContentTransfer::downloadId() const
{
    return m_downloadId;
}

void ContentTransfer::setDownloadId(const QString &downloadId)
{
    if (m_downloadId == downloadId) {
        return;
    }
    m_downloadId = downloadId;
    Q_EMIT downloadIdChanged();
}

ContentType::Type ContentTransfer::contentType() const
{
    return m_contentType;
}

QString ContentTransfer::source() const
{
    return m_handler == ContentHandler::Source ? m_peer.id : QStringLiteral("morph-browser");
}

QString ContentTransfer::destination() const
{
    return m_handler == ContentHandler::Source ? QStringLiteral("morph-browser") : m_peer.id;
}

bool ContentTransfer::start()
{
    if (m_peer.kind == PeerRegistry::SourceKind::BuiltinFilePicker) {
        beginSourceRequest();
        return true;
    }
    return false;
}

bool ContentTransfer::finalize()
{
    updateStateInternal(Finalized);
    return true;
}

void ContentTransfer::beginSourceRequest()
{
    if (m_peer.kind == PeerRegistry::SourceKind::BuiltinFilePicker) {
        QTimer::singleShot(0, this, &ContentTransfer::openNativeFilePicker);
        return;
    }
    QTimer::singleShot(0, this, [this]() {
        updateStateInternal(Aborted);
    });
}

void ContentTransfer::openNativeFilePicker()
{
    auto *dialog = new QFileDialog();
    dialog->setOption(QFileDialog::DontUseNativeDialog, true);
    dialog->setAttribute(Qt::WA_DeleteOnClose, true);
    dialog->setModal(true);
    dialog->setWindowTitle(m_selectionType == Multiple
        ? tr("Select Files")
        : tr("Select File"));
    dialog->setFileMode(m_selectionType == Multiple
        ? QFileDialog::ExistingFiles
        : QFileDialog::ExistingFile);
    dialog->setNameFilter(fileDialogFilterForContentType(m_contentType));
    dialog->setDirectory(QStandardPaths::writableLocation(QStandardPaths::HomeLocation));

    QPointer<ContentTransfer> self(this);
    connect(dialog, &QFileDialog::finished, this, [self, dialog](int result) {
        if (!self) {
            return;
        }
        if (result != QDialog::Accepted) {
            self->updateStateInternal(Aborted);
            return;
        }
        const QStringList selectedFiles = dialog->selectedFiles();
        QVariantList createdItems;
        createdItems.reserve(selectedFiles.size());
        for (const QString &path : selectedFiles) {
            auto *item = new ContentItem(self);
            item->setUrl(QUrl::fromLocalFile(path));
            item->setName(path);
            createdItems.append(QVariant::fromValue<QObject *>(item));
        }
        self->setItems(createdItems);
        self->updateStateInternal(createdItems.isEmpty() ? Aborted : Charged);
    });
    dialog->open();
}

QList<PeerRegistry::ItemPayload> ContentTransfer::snapshotItems() const
{
    QList<PeerRegistry::ItemPayload> payloads;
    payloads.reserve(m_items.size());
    for (const QVariant &v : m_items) {
        QObject *obj = v.value<QObject *>();
        if (!obj) {
            continue;
        }
        PeerRegistry::ItemPayload payload;
        if (auto *item = qobject_cast<ContentItem *>(obj)) {
            payload.url = item->url();
            payload.text = item->text();
            payload.name = item->name();
        } else {
            payload.url = obj->property("url").toUrl();
            payload.text = obj->property("text").toString();
            payload.name = obj->property("name").toString();
        }
        payloads.append(payload);
    }
    return payloads;
}

bool ContentTransfer::deliverChargedItems()
{
    const QList<PeerRegistry::ItemPayload> payloads = snapshotItems();
    if (payloads.isEmpty()) {
        return false;
    }
    return PeerRegistry::instance().executePeerAction(m_peer, m_handler, m_contentType, payloads);
}
