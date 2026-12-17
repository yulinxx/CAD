#pragma once

#include "UiCad/MultiDocument.h"

class ApplicationCompositionRoot;

namespace CadUi
{
// P1 骨架：多文档宿主真实类型落在 UiCad/src/MultiDoc。
// 当前实现为单根/空实现占位，后续 WP3 将把 AprilX DocumentSceneStore/ViewportFactory
// 逻辑迁入并在此完成接线。
class MultiDocumentHost final : public IMultiDocumentHost
{
public:
    explicit MultiDocumentHost(ApplicationCompositionRoot& root);

    QString createDocument() override;
    bool closeDocument(const QString& documentId) override;
    QStringList documentIds() const override;
    QString activeDocumentId() const override;
    bool activateDocument(const QString& documentId) override;
    bool isThreeD(const QString& documentId) const override;
    bool setThreeD(const QString& documentId, bool threeD) override;

    QWidget* createViewport(const QString& documentId, QWidget* parent,
                            const DocumentViewportCallbacks& callbacks) override;
    void destroyViewport(const QString& documentId, QWidget* viewport) override;
    CadPorts::ICadViewport* viewportForDocument(const QString& documentId) const override;
    void activateViewport(const QString& documentId) override;

    bool importFile(const QString& documentId, const QString& path, QString* error) override;
    void exportFile(const QString& documentId, const DocumentExportRequest& request,
                    std::function<void(bool, const QString&)> completion) override;
    CadCommandResult executeCommand(const QString& documentId, const QString& commandId,
                                    const QVariantMap& params) override;

    void setLifecycleCallbacks(DocumentLifecycleCallbacks callbacks) override;

private:
    ApplicationCompositionRoot& m_root;
    DocumentLifecycleCallbacks m_callbacks;
};
} // namespace CadUi
