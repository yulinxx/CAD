#include "AprilXBridge.h"

#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/ICadCommandPort.h"
#include "ports/ISceneBindingPort.h"

namespace AprX
{
    AprilXBridge::AprilXBridge(QObject* parent)
        : QObject(parent)
    {
    }

    AprilXBridge::~AprilXBridge()
    {
        // 端口比桥接晚析构时，不能保留指向本对象的变更回调。
        if (m_scenePort)
            m_scenePort->setChangeHandler({});
    }

    void AprilXBridge::setDocumentManager(DocumentManager* manager)
    {
        m_documents = manager;
        if (!m_documents)
            return;
        connect(m_documents, &DocumentManager::activeChanged, this,
            [this](int) { refreshFromManager(); });
        connect(m_documents, &DocumentManager::documentCreated, this,
            [this](const QString&) { refreshFromManager(); });
        connect(m_documents, &DocumentManager::documentClosed, this,
            [this](const QString&) { refreshFromManager(); });
        connect(m_documents, &DocumentManager::documentChanged, this,
            [this](const QString& id) {
                DocumentSession* active = activeSession();
                if (!active || active->id() != id)
                    return;
                const QString tool = active->activeTool();
                const bool toolChanged = m_lastActiveTool != tool;
                if (toolChanged)
                {
                    m_lastActiveTool = tool;
                    emit activeToolChanged();
                }
                emit activeDocumentChanged();
                if (!toolChanged)
                    refreshSceneSnapshot();
            });
        emit documentsModelChanged();
        refreshFromManager();
    }

    void AprilXBridge::setLaserController(LaserJobController* controller)
    {
        m_laser = controller;
        if (!m_laser)
            return;
        connect(m_laser, &LaserJobController::statusMessage, this, &AprilXBridge::setStatusText);
    }

    void AprilXBridge::setCadPort(ICadCommandPort* port)
    {
        m_cadPort = port;
        emit cadConnectionChanged();
    }

    void AprilXBridge::setSceneBindingPort(ISceneBindingPort* port)
    {
        if (m_scenePort && m_scenePort != port)
            m_scenePort->setChangeHandler({});
        m_scenePort = port;
        if (m_scenePort)
        {
            // 端口只发变更通知；重新拉取快照即可，不能再调 refresh() 形成回调环。
            m_scenePort->setChangeHandler([this]() { refreshSceneSnapshot(); });
        }
        refreshSceneSnapshot();
    }

    DocumentSession* AprilXBridge::activeSession() const
    {
        return m_documents ? m_documents->activeDocument() : nullptr;
    }

    void AprilXBridge::refreshFromManager()
    {
        m_lastActiveTool = activeSession() ? activeSession()->activeTool() : QString();
        emit activeDocumentChanged();
        emit activeToolChanged();
        if (m_scenePort)
            m_scenePort->refresh();
        refreshSceneSnapshot();
    }

    bool AprilXBridge::sceneAvailable() const
    {
        return m_scenePort && m_scenePort->isConnected();
    }

    void AprilXBridge::refreshSceneSnapshot()
    {
        const bool available = sceneAvailable();
        m_sceneItems = available ? m_scenePort->sceneItems() : QVariantList{};
        m_propertyItems = available ? m_scenePort->propertyItems() : QVariantList{};
        m_selectedCount = available ? m_scenePort->selectedCount() : 0;
        m_selectionSummary = available ? m_scenePort->selectionSummary() : QString();

        m_selectedTypeName = m_propertyItems.isEmpty()
            ? QString()
            : m_propertyItems.first().toMap().value(QStringLiteral("typeName")).toString();
        if (m_selectedTypeName.isEmpty() && !m_sceneItems.isEmpty())
        {
            for (const QVariant& value : m_sceneItems)
            {
                const QVariantMap item = value.toMap();
                if (item.value(QStringLiteral("selected")).toBool())
                {
                    m_selectedTypeName = item.value(QStringLiteral("type")).toString();
                    break;
                }
            }
        }

        emit sceneChanged();
        emit propertiesChanged();
    }

    QAbstractItemModel* AprilXBridge::documentsModel() const
    {
        return m_documents ? m_documents->model() : nullptr;
    }

    int AprilXBridge::activeDocumentIndex() const
    {
        return m_documents ? m_documents->activeIndex() : -1;
    }

    QString AprilXBridge::activeDocumentId() const
    {
        DocumentSession* session = activeSession();
        return session ? session->id() : QString();
    }

    QString AprilXBridge::activeTitle() const
    {
        DocumentSession* session = activeSession();
        return session ? session->displayTitle() : QString();
    }

    QString AprilXBridge::activeKind() const
    {
        DocumentSession* session = activeSession();
        return session ? session->kindText() : QString();
    }

    bool AprilXBridge::isThreeD() const
    {
        DocumentSession* session = activeSession();
        return session && session->threeD();
    }

    bool AprilXBridge::hasActiveDocument() const
    {
        return activeSession() != nullptr;
    }

    QString AprilXBridge::activeTool() const
    {
        DocumentSession* session = activeSession();
        return session ? session->activeTool() : QString();
    }

    QString AprilXBridge::activeFilePath() const
    {
        DocumentSession* session = activeSession();
        return session ? session->filePath() : QString();
    }

    bool AprilXBridge::isCadConnected() const
    {
        return m_cadPort && m_cadPort->isConnected();
    }

    bool AprilXBridge::geometricModelingAvailable() const
    {
#ifdef ENABLE_GEOMODELCORE
        return true;
#else
        return false;
#endif
    }

    QString AprilXBridge::pendingCloseTitle() const
    {
        if (!m_documents || m_pendingCloseId.isEmpty())
            return QString();
        DocumentSession* session = m_documents->documentById(m_pendingCloseId);
        return session ? session->displayTitle() : QString();
    }

    void AprilXBridge::setStatusText(const QString& text)
    {
        if (m_statusText == text)
            return;
        m_statusText = text;
        emit statusTextChanged();
        emit statusMessage(text);
    }

    void AprilXBridge::dispatchCommand(const QString& commandId)
    {
        if (m_invoker && !commandId.isEmpty())
            m_invoker->invoke(commandId);
    }

    bool AprilXBridge::newDocument(const QString& kind)
    {
        DocumentKind parsed = DocumentKind::TwoD;
        kindFromString(kind, &parsed);
        return m_documents && !m_documents->createDocument(parsed).isEmpty();
    }

    bool AprilXBridge::closeDocument(const QString& documentId)
    {
        if (!m_documents)
            return false;
        DocumentSession* session = m_documents->documentById(documentId);
        if (!session)
            return false;
        if (m_closeGuard)
        {
            const QString reason = m_closeGuard->closeBlockReason(documentId);
            if (!reason.isEmpty())
            {
                setStatusText(reason);
                return false;
            }
        }
        if (session->dirty())
        {
            requestClose(documentId);
            setStatusText(QStringLiteral("Unsaved changes in %1 - confirm discard to close.")
                .arg(session->displayTitle()));
            return false;
        }
        return m_documents->closeDocument(documentId);
    }

    bool AprilXBridge::prepareApplicationClose()
    {
        if (m_applicationCloseAllowed)
            return true;
        if (m_applicationShutdownStarted)
            return false;
        if (!m_documents || m_documents->count() == 0)
        {
            m_applicationShutdownStarted = true;
            emit applicationCloseConfirmed();
            return true;
        }
        m_applicationClosePending = true;
        for (const DocumentSession* session : m_documents->documents())
        {
            if (m_closeGuard)
            {
                const QString reason = m_closeGuard->closeBlockReason(session->id());
                if (!reason.isEmpty())
                {
                    setStatusText(reason);
                    m_applicationClosePending = false;
                    return false;
                }
            }
        }
        for (const DocumentSession* session : m_documents->documents())
        {
            if (session->dirty())
            {
                requestClose(session->id());
                return false;
            }
        }
        m_applicationClosePending = false;
        m_applicationShutdownStarted = true;
        emit applicationCloseConfirmed();
        return true;
    }

    void AprilXBridge::completeApplicationClose()
    {
        m_applicationCloseAllowed = true;
        m_applicationShutdownStarted = false;
        m_applicationClosePending = false;
        m_pendingCloseId.clear();
        emit pendingCloseChanged();
    }

    void AprilXBridge::confirmClose()
    {
        const QString id = m_pendingCloseId;
        m_pendingCloseId.clear();
        emit pendingCloseChanged();
        if (!m_documents || id.isEmpty() || !m_documents->documentById(id))
        {
            m_applicationClosePending = false;
            return;
        }
        if (m_closeGuard)
        {
            const QString reason = m_closeGuard->closeBlockReason(id);
            if (!reason.isEmpty())
            {
                setStatusText(reason);
                m_applicationClosePending = false;
                return;
            }
        }
        m_documents->closeDocument(id);
        if (!m_applicationClosePending)
            return;
        if (m_documents->count() == 0)
        {
            m_applicationClosePending = false;
            m_applicationShutdownStarted = true;
            emit applicationCloseConfirmed();
            return;
        }
        // 继续处理下一个脏文档；全部确认后再请求关闭主窗口。
        for (const DocumentSession* session : m_documents->documents())
        {
            if (session->dirty())
            {
                requestClose(session->id());
                return;
            }
        }
        m_applicationClosePending = false;
        m_applicationShutdownStarted = true;
        emit applicationCloseConfirmed();
    }

    void AprilXBridge::suspendApplicationClose()
    {
        // 只退出“应用关闭编排中”状态；pendingCloseId 可能是下一份脏文档的确认请求。
        m_applicationShutdownStarted = false;
    }

    void AprilXBridge::cancelClose()
    {
        m_pendingCloseId.clear();
        m_applicationClosePending = false;
        // 仅用于尚未进入 Store 总 shutdown 的取消；一旦拒绝新操作就不能安全恢复。
        suspendApplicationClose();
        emit pendingCloseChanged();
    }

    void AprilXBridge::requestClose(const QString& documentId)
    {
        if (m_closeGuard)
        {
            const QString reason = m_closeGuard->closeBlockReason(documentId);
            if (!reason.isEmpty())
            {
                setStatusText(reason);
                return;
            }
        }
        if (m_pendingCloseId == documentId)
            return;
        m_pendingCloseId = documentId;
        emit pendingCloseChanged();
    }

    bool AprilXBridge::activateDocument(const QString& documentId)
    {
        return m_documents && m_documents->activateDocument(documentId);
    }

    bool AprilXBridge::activateIndex(int index)
    {
        return m_documents && m_documents->activateIndex(index);
    }

    bool AprilXBridge::switchActiveKind(const QString& kind)
    {
        DocumentKind parsed = DocumentKind::TwoD;
        if (!kindFromString(kind, &parsed) || !activeSession())
            return false;
        dispatchCommand(parsed == DocumentKind::ThreeD
            ? QStringLiteral("view.switch_to_3d")
            : QStringLiteral("view.switch_to_2d"));
        return true;
    }

    bool AprilXBridge::renameActiveDocument(const QString& title)
    {
        return m_documents && activeSession()
            && m_documents->renameDocument(activeSession()->id(), title);
    }

    bool AprilXBridge::renameDocument(const QString& documentId, const QString& title)
    {
        return m_documents && m_documents->renameDocument(documentId, title);
    }

    void AprilXBridge::setActiveTool(const QString& toolId)
    {
        dispatchCommand(toolId);
    }

    void AprilXBridge::setCursorPosition(double x, double y, double z, bool valid)
    {
        m_cursorX = x;
        m_cursorY = y;
        m_cursorZ = z;
        m_cursorValid = valid;
        emit cursorChanged();
    }

    void AprilXBridge::refreshScene()
    {
        refreshSceneSnapshot();
    }

    void AprilXBridge::selectSceneItem(const QString& id, bool additive)
    {
        if (m_scenePort)
            m_scenePort->select(id, additive);
        refreshSceneSnapshot();
    }

    void AprilXBridge::setSceneItemVisible(const QString& id, bool visible)
    {
        if (m_scenePort)
            m_scenePort->setVisible(id, visible);
        refreshSceneSnapshot();
    }

    void AprilXBridge::setSceneItemLocked(const QString& id, bool locked)
    {
        if (m_scenePort)
            m_scenePort->setLocked(id, locked);
        refreshSceneSnapshot();
    }

    void AprilXBridge::renameSceneItem(const QString& id, const QString& name)
    {
        if (m_scenePort)
            m_scenePort->rename(id, name);
        refreshSceneSnapshot();
    }

    bool AprilXBridge::setPropertyValue(const QString& name, const QVariant& value)
    {
        if (!m_scenePort)
            return false;
        const bool ok = m_scenePort->setProperty(name, value);
        if (ok)
            refreshSceneSnapshot();
        return ok;
    }
}  // namespace AprX
