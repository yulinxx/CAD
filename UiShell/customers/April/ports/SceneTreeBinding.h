#pragma once

#include <QObject>
#include <QPointer>

#include <cstddef>
#include <cstdint>
#include <memory>

class QTimer;
class QWidget;
class SceneTreePanel;
class SceneMonitor3D;
class ApplicationCompositionRoot;

namespace AA
{
    class IShellRuntime;
}  // namespace AA

namespace Eg
{
    class SceneManager;
    class SceneManager3D;
}  // namespace Eg

class LayerManager;

namespace Apr
{
    class CompositionRootAdapter;

    // Bridges the shell-owned SceneTreePanel to the current scene (2D or 3D).
    // The panel itself stays UI-only: this adapter supplies topology/model,
    // row metadata, lazy group children and scene-change invalidation.
    class SceneTreeBinding final : public QObject
    {
    public:
        explicit SceneTreeBinding(QObject* parent = nullptr);
        ~SceneTreeBinding() override;

        void attach(ApplicationCompositionRoot* root,
                    CompositionRootAdapter* adapter,
                    AA::IShellRuntime* runtime);
        void detach();

        // 视口形态：3D 时改为消费 SceneTreeBuilder3D 的模型，并订阅 3D 场景变更。
        void setThreeD(bool is3D);

    private:
        class Observer;

        void attachPanel(AA::IShellRuntime* runtime);
        void refresh();
        void refresh3D();
        void applyIncremental();
        void scheduleRefresh();
        void attach3DMonitor();
        void detach3DMonitor();
        SceneTreePanel* findPanel(AA::IShellRuntime* runtime) const;

        ApplicationCompositionRoot* m_root = nullptr;
        CompositionRootAdapter* m_adapter = nullptr;
        QPointer<SceneTreePanel> m_panel;
        QTimer* m_refreshTimer = nullptr;
        std::unique_ptr<Observer> m_observer;
        // 监视器归 Viewport3DServices 所有；这里只订阅它的 Qt 信号。
        SceneMonitor3D* m_monitor3D = nullptr;
        QMetaObject::Connection m_monitor3DConnection;

        Eg::SceneManager* m_scene = nullptr;
        Eg::SceneManager3D* m_scene3D = nullptr;
        LayerManager* m_layers = nullptr;

        std::uint64_t m_cursor = 0;
        std::size_t m_entityCount = 0;
        std::uint64_t m_structureRevision = 0;
        std::uint64_t m_topologyRevision = 0;
        bool m_threeD = false;
    };
}  // namespace Apr
