#include "DocumentManager.h"
#include "../../_compat/CadPortsAliases.h"

#include "../../_compat/CadPortsAliases.h"   // 兼容别名，仅客户层使用

namespace AprX
{
    // ---------------- DocumentListModel ----------------
    DocumentListModel::DocumentListModel(DocumentManager* owner)
        : QAbstractListModel(owner)
        , m_owner(owner)
    {
    }

    int DocumentListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid() || !m_owner)
            return 0;
        return m_owner->count();
    }

    QVariant DocumentListModel::data(const QModelIndex& index, int role) const
    {
        if (!index.isValid() || !m_owner || index.row() < 0 || index.row() >= m_owner->count())
            return {};
        const DocumentSession* session = m_owner->documents().at(index.row());
        switch (role)
        {
        case IdRole: return session->id();
        case TitleRole: return session->displayTitle();
        case KindRole: return session->kindText();
        case IsThreeDRole: return session->threeD();
        case DirtyRole: return session->dirty();
        case FilePathRole: return session->filePath();
        case ActiveRole: return index.row() == m_owner->activeIndex();
        case ActiveToolRole: return session->activeTool();
        default: return {};
        }
    }

    QHash<int, QByteArray> DocumentListModel::roleNames() const
    {
        return {
            { IdRole, "docId" },
            { TitleRole, "title" },
            { KindRole, "kind" },
            { IsThreeDRole, "isThreeD" },
            { DirtyRole, "dirty" },
            { FilePathRole, "filePath" },
            { ActiveRole, "active" },
            { ActiveToolRole, "activeTool" },
        };
    }

    void DocumentListModel::beginInsert(int first, int last)
    {
        beginInsertRows(QModelIndex(), first, last);
    }

    void DocumentListModel::endInsert()
    {
        endInsertRows();
    }

    void DocumentListModel::beginRemove(int first, int last)
    {
        beginRemoveRows(QModelIndex(), first, last);
    }

    void DocumentListModel::endRemove()
    {
        endRemoveRows();
    }

    void DocumentListModel::refreshRow(int row)
    {
        if (row < 0)
            return;
        const QModelIndex idx = index(row);
        emit dataChanged(idx, idx);
    }

    void DocumentListModel::refreshActive(int oldRow, int newRow)
    {
        refreshRow(oldRow);
        refreshRow(newRow);
    }

    // ---------------- DocumentManager ----------------
    DocumentManager::DocumentManager(QObject* parent)
        : QObject(parent)
        , m_model(new DocumentListModel(this))
    {
    }

    DocumentSession* DocumentManager::activeDocument() const
    {
        if (m_activeIndex < 0 || m_activeIndex >= m_documents.size())
            return nullptr;
        return m_documents.at(m_activeIndex);
    }

    DocumentSession* DocumentManager::documentById(const QString& id) const
    {
        for (DocumentSession* session : m_documents)
        {
            if (session->id() == id)
                return session;
        }
        return nullptr;
    }

    int DocumentManager::indexOf(const QString& id) const
    {
        for (int i = 0; i < m_documents.size(); ++i)
        {
            if (m_documents.at(i)->id() == id)
                return i;
        }
        return -1;
    }

    QString DocumentManager::activeDocumentId() const
    {
        const DocumentSession* session = activeDocument();
        return session ? session->id() : QString();
    }

    bool DocumentManager::containsDocument(const QString& documentId) const
    {
        return indexOf(documentId) >= 0;
    }

    bool DocumentManager::isThreeD(const QString& documentId) const
    {
        const DocumentSession* session = documentById(documentId);
        return session && session->threeD();
    }

    QString DocumentManager::createDocument(DocumentKind kind, const QString& title)
    {
        QString text = title.trimmed();
        if (text.isEmpty())
        {
            text = AprX::isThreeD(kind)
                ? QStringLiteral("Untitled3D-%1").arg(m_next3D++)
                : QStringLiteral("Untitled-%1").arg(m_next2D++);
        }
        auto* session = new DocumentSession(kind, text, this);
        const int row = m_documents.size();
        m_model->beginInsert(row, row);
        m_documents.append(session);
        connectSession(session, row);
        m_model->endInsert();

        const int oldActive = m_activeIndex;
        m_activeIndex = row;
        m_model->refreshActive(oldActive, m_activeIndex);
        emit documentCreated(session->id());
        emitActiveChanged(oldActive);
        return session->id();
    }

    bool DocumentManager::closeDocument(const QString& id)
    {
        const int row = indexOf(id);
        if (row < 0)
            return false;
        DocumentSession* session = m_documents.at(row);
        const int oldActive = m_activeIndex;
        const QString oldActiveId = activeDocumentId();
        m_model->beginRemove(row, row);
        m_documents.removeAt(row);
        m_model->endRemove();
        session->deleteLater();
        emit documentClosed(id);

        if (m_documents.isEmpty())
        {
            m_activeIndex = -1;
        }
        else if (row == oldActive)
        {
            m_activeIndex = qMin(row, m_documents.size() - 1);
        }
        else if (row < oldActive)
        {
            m_activeIndex = oldActive - 1;
        }
        m_model->refreshActive(oldActive, m_activeIndex);
        // 行号变化或同一行号上的身份变化都要通知，QML 的 activeIndex 依赖该信号。
        if (m_activeIndex != oldActive || activeDocumentId() != oldActiveId)
            emitActiveChanged(oldActive);
        if (m_activeIndex == oldActive && activeDocumentId() == oldActiveId)
            emit documentChanged(id);
        return true;
    }

    bool DocumentManager::activateDocument(const QString& id)
    {
        return activateIndex(indexOf(id));
    }

    bool DocumentManager::activateIndex(int index)
    {
        if (index < 0 || index >= m_documents.size() || index == m_activeIndex)
            return false;
        const int oldActive = m_activeIndex;
        m_activeIndex = index;
        m_model->refreshActive(oldActive, m_activeIndex);
        emitActiveChanged(oldActive);
        return true;
    }

    bool DocumentManager::setKind(const QString& id, DocumentKind kind)
    {
        DocumentSession* session = documentById(id);
        if (!session || session->kind() == kind)
            return false;
        session->setKind(kind);
        return true;
    }

    bool DocumentManager::renameDocument(const QString& id, const QString& title)
    {
        DocumentSession* session = documentById(id);
        if (!session || title.trimmed().isEmpty())
            return false;
        session->setTitle(title.trimmed());
        return true;
    }

    void DocumentManager::markDirty(const QString& id, bool dirty)
    {
        if (DocumentSession* session = documentById(id))
            session->setDirty(dirty);
    }

    void DocumentManager::connectSession(DocumentSession* session, int row)
    {
        // row 只在连接瞬间用于刷新定位；后续行号变化时由集合增删的整体通知兜底，
        // 这里用 documentChanged(id) 让订阅者按 id 自行查找，避免持有易失的行号。
        Q_UNUSED(row);
        const QString id = session->id();
        const auto notify = [this, id]() {
            m_model->refreshRow(indexOf(id));
            emit documentChanged(id);
        };
        connect(session, &DocumentSession::titleChanged, this, notify);
        connect(session, &DocumentSession::kindChanged, this, notify);
        connect(session, &DocumentSession::dirtyChanged, this, notify);
        connect(session, &DocumentSession::filePathChanged, this, notify);
        connect(session, &DocumentSession::activeToolChanged, this, notify);
    }

    void DocumentManager::emitActiveChanged(int oldIndex)
    {
        Q_UNUSED(oldIndex);
        emit activeChanged(m_activeIndex);
    }
}  // namespace AprX
