#pragma once

#include <QObject>
#include <QPointer>

#include <cstddef>
#include <cstdint>
#include <memory>

class QTimer;
class QWidget;
class SceneTreePanel;
class ApplicationCompositionRoot;

namespace AA
{
    class IShellRuntime;
}  // namespace AA

namespace Eg
{
    class SceneManager;
}  // namespace Eg

class LayerManager;

namespace Apr
{
    // Bridges the shell-owned SceneTreePanel to the 2D composition root.
    // The panel itself stays UI-only: this adapter supplies topology, row
    // metadata, lazy group children and scene-change invalidation.
    class SceneTreeBinding final : public QObject
    {
    public:
        explicit SceneTreeBinding(QObject* parent = nullptr);
        ~SceneTreeBinding() override;

        void attach(ApplicationCompositionRoot* root, AA::IShellRuntime* runtime);
        void detach();

    private:
        class Observer;

        void attachPanel(AA::IShellRuntime* runtime);
        void refresh();
        void applyIncremental();
        void scheduleRefresh();
        SceneTreePanel* findPanel(AA::IShellRuntime* runtime) const;

        ApplicationCompositionRoot* m_root = nullptr;
        QPointer<SceneTreePanel> m_panel;
        QTimer* m_refreshTimer = nullptr;
        std::unique_ptr<Observer> m_observer;

        Eg::SceneManager* m_scene = nullptr;
        LayerManager* m_layers = nullptr;

        std::uint64_t m_cursor = 0;
        std::size_t m_entityCount = 0;
        std::uint64_t m_structureRevision = 0;
        std::uint64_t m_topologyRevision = 0;
    };
}  // namespace Apr
