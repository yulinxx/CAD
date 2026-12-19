#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <QObject>
#include <QString>
#include <QVariantList>

#include "ISceneBindingPort.h"

namespace CadUi { class Runtime; class Services; class DocumentSceneStore; }
namespace AprX
{
// 薄适配：把 AprilX QML 场景绑定接口转发到 CadUi::ISceneBinding（按活动文档）。
class CadSceneBindingPort final : public QObject, public ISceneBindingPort
{
public:
    CadSceneBindingPort() = default;
    ~CadSceneBindingPort() override = default;

    void attach(CadUi::Runtime& runtime);
    void refreshActiveContext();
    void setSceneStore(CadUi::DocumentSceneStore* store) { m_store = store; }

    bool isConnected() const override;
    void setChangeHandler(ChangeHandler handler) override { m_onChanged = std::move(handler); }
    QVariantList sceneItems() const override;
    QVariantList propertyItems() const override;
    int selectedCount() const override;
    QString selectionSummary() const override;
    void select(const QString& id, bool additive) override;
    void setVisible(const QString& id, bool visible) override;
    void setLocked(const QString& id, bool locked) override;
    void rename(const QString& id, const QString& name) override;
    bool setProperty(const QString& name, const QVariant& value) override;
    void refresh() override;

private:
    QString activeDocumentId() const;
    void notifyChanged();

    CadUi::Services* m_services = nullptr;
    CadUi::DocumentSceneStore* m_store = nullptr; // 兼容旧装配入口；后续移除
    ChangeHandler m_onChanged;
};
}  // namespace AprX

#endif  // APRILX_WITH_CAD_APPLICATION
