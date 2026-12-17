#include "MultiDoc/MultiDocumentHost.h"

#include "Composition/ApplicationCompositionRoot.h"

namespace CadUi
{
MultiDocumentHost::MultiDocumentHost(ApplicationCompositionRoot& root)
    : m_root(root)
{
}

QString MultiDocumentHost::createDocument()
{
    return {};
}

bool MultiDocumentHost::closeDocument(const QString& documentId)
{
    Q_UNUSED(documentId);
    return false;
}

QStringList MultiDocumentHost::documentIds() const
{
    return {};
}

QString MultiDocumentHost::activeDocumentId() const
{
    return {};
}

bool MultiDocumentHost::activateDocument(const QString& documentId)
{
    Q_UNUSED(documentId);
    return false;
}

bool MultiDocumentHost::isThreeD(const QString& documentId) const
{
    Q_UNUSED(documentId);
    return false;
}

bool MultiDocumentHost::setThreeD(const QString& documentId, bool threeD)
{
    Q_UNUSED(documentId);
    Q_UNUSED(threeD);
    return false;
}

QWidget* MultiDocumentHost::createViewport(const QString& documentId, QWidget* parent,
                                           const DocumentViewportCallbacks& callbacks)
{
    Q_UNUSED(documentId);
    Q_UNUSED(parent);
    Q_UNUSED(callbacks);
    return nullptr;
}

void MultiDocumentHost::destroyViewport(const QString& documentId, QWidget* viewport)
{
    Q_UNUSED(documentId);
    Q_UNUSED(viewport);
}

CadPorts::ICadViewport* MultiDocumentHost::viewportForDocument(const QString& documentId) const
{
    Q_UNUSED(documentId);
    return nullptr;
}

void MultiDocumentHost::activateViewport(const QString& documentId)
{
    Q_UNUSED(documentId);
}

bool MultiDocumentHost::importFile(const QString& documentId, const QString& path, QString* error)
{
    Q_UNUSED(documentId);
    Q_UNUSED(path);
    if (error)
        *error = QStringLiteral("MultiDocumentHost not implemented.");
    return false;
}

void MultiDocumentHost::exportFile(const QString& documentId, const DocumentExportRequest& request,
                                   std::function<void(bool, const QString&)> completion)
{
    Q_UNUSED(documentId);
    Q_UNUSED(request);
    if (completion)
        completion(false, QStringLiteral("MultiDocumentHost not implemented."));
}

CadCommandResult MultiDocumentHost::executeCommand(const QString& documentId, const QString& commandId,
                                                   const QVariantMap& params)
{
    Q_UNUSED(documentId);
    Q_UNUSED(commandId);
    Q_UNUSED(params);
    return {};
}

void MultiDocumentHost::setLifecycleCallbacks(DocumentLifecycleCallbacks callbacks)
{
    m_callbacks = std::move(callbacks);
}
} // namespace CadUi
