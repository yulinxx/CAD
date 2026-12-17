#pragma once

#include "UiCad/MultiDocument.h"

class ApplicationCompositionRoot;

namespace CadUi
{
// P1 骨架：SceneBinding 真实类型落在 UiCad/src/MultiDoc。
// 当前实现为空占位，后续 WP3 将把 AprilX CadSceneBindingPort 逻辑迁入。
class SceneBindingService final : public ISceneBinding
{
public:
    explicit SceneBindingService(ApplicationCompositionRoot& root);

    void setChangeHandler(ChangeHandler handler) override;
    void refresh() override;

    QVariantList sceneItems(const QString& documentId) const override;
    QVariantList propertyItems(const QString& documentId) const override;
    int selectedCount(const QString& documentId) const override;
    QString selectionSummary(const QString& documentId) const override;

    bool select(const QString& documentId, const QString& entityId, bool additive) override;
    bool setVisible(const QString& documentId, const QString& entityId, bool visible) override;
    bool setLocked(const QString& documentId, const QString& entityId, bool locked) override;
    bool rename(const QString& documentId, const QString& entityId, const QString& name) override;
    bool setProperty(const QString& documentId, const QString& name, const QVariant& value) override;

private:
    ApplicationCompositionRoot& m_root;
    ChangeHandler m_changeHandler;
};
} // namespace CadUi
