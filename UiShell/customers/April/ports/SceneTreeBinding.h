#pragma once

#include <QObject>
#include <QPointer>

#include <memory>

#include "UiShell/Export.h"

class QTimer;
class QWidget;

namespace AA
{
    class IShellRuntime;
}  // namespace AA

namespace CadUi
{
    class Services;
    class CompositionPorts;   // UiCad 内部迁移窄口；只在 .cpp include
}  // namespace CadUi

namespace Eg
{
    class SceneManager;
}  // namespace Eg

class LayerManager;

namespace Apr
{
class SceneTreePanel;

    class CompositionRootAdapter;
    class SceneTreeDataSource;

    // Bridges the shell-owned SceneTreePanel to the current scene (2D or 3D).
    // The panel itself stays UI-only: this adapter supplies topology/model,
    // row metadata, lazy group children and scene-change invalidation.
    class UI_CUSTOMER_API SceneTreeBinding final : public QObject
    {
    public:
        explicit SceneTreeBinding(QObject* parent = nullptr);
        ~SceneTreeBinding() override;

        // 生产装配：按 Services 的可用性创建 2D/3D 数据源。
        // 2D 场景缺失时仍可 attach（3D-only），只要 3D 数据源可用。
        void attach(CadUi::Services* services,
                    CompositionRootAdapter* adapter,
                    AA::IShellRuntime* runtime);

        // 显式注入按工作台的数据源（测试与上层装配共用）。
        void attach(std::unique_ptr<SceneTreeDataSource> source2D,
                    std::unique_ptr<SceneTreeDataSource> source3D,
                    AA::IShellRuntime* runtime);

        void detach();

        // 视口形态：3D 时改为消费 SceneTreeBuilder3D 的模型，并订阅 3D 场景变更。
        void setThreeD(bool is3D);

    private:
        void attachPanel(AA::IShellRuntime* runtime);
        void refresh();
        void refresh3D();
        void applyIncremental();
        void scheduleRefresh();
        SceneTreePanel* findPanel(AA::IShellRuntime* runtime) const;

        CadUi::CompositionPorts* m_ports = nullptr;
        CompositionRootAdapter* m_adapter = nullptr;
        QPointer<SceneTreePanel> m_panel;
        QTimer* m_refreshTimer = nullptr;

        std::unique_ptr<SceneTreeDataSource> m_source2D;
        std::unique_ptr<SceneTreeDataSource> m_source3D;

        Eg::SceneManager* m_scene = nullptr;
        LayerManager* m_layers = nullptr;
        bool m_threeD = false;
    };
}  // namespace Apr
