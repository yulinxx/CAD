#include "AprilXBridge.h"

#include "laser/LaserJobController.h"
#include "model/DocumentManager.h"
#include "model/DocumentSession.h"
#include "ports/ICadCommandPort.h"

namespace AprX
{
    AprilXBridge::AprilXBridge(QObject* parent)
        : QObject(parent)
    {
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
                if (activeSession() && activeSession()->id() == id)
                    refreshFromManager();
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

    DocumentSession* AprilXBridge::activeSession() const
    {
        return m_documents ? m_documents->activeDocument() : nullptr;
    }

    void AprilXBridge::refreshFromManager()
    {
        emit activeDocumentChanged();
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
        if (session->dirty())
        {
            requestClose(documentId);
            setStatusText(QStringLiteral("Unsaved changes in %1 - confirm discard to close.")
                .arg(session->displayTitle()));
            return false;
        }
        return m_documents->closeDocument(documentId);
    }

    void AprilXBridge::confirmClose()
    {
        const QString id = m_pendingCloseId;
        m_pendingCloseId.clear();
        emit pendingCloseChanged();
        if (m_documents && !id.isEmpty())
            m_documents->closeDocument(id);
    }

    void AprilXBridge::cancelClose()
    {
        m_pendingCloseId.clear();
        emit pendingCloseChanged();
    }

    void AprilXBridge::requestClose(const QString& documentId)
    {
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
}  // namespace AprX
