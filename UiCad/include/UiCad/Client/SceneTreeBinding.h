#pragma once

#include <QObject>
#include <QPointer>

#include <memory>

#include "UiCad/SceneTree.h"

class QTimer;
class QWidget;

namespace AA
{
class IShellRuntime;
} // namespace AA

namespace CadUi
{
class SceneTreeDataSource;
class SceneTreePanel;
class Services;

// Bridges the shell-owned SceneTreePanel to the current scene (2D or 3D).
// The panel itself stays UI-only: this binding consumes Services domain
// interfaces for topology/model, row metadata, lazy group children,
// visibility writes and scene-change invalidation.
class SceneTreeBinding final : public QObject
{
    Q_OBJECT

public:
    explicit SceneTreeBinding(QObject* parent = nullptr);
    ~SceneTreeBinding() override;

    // 生产装配：按 Services 的可用性创建 2D/3D 数据源并订阅对应变更事件。
    // 2D 场景缺失时仍可 attach（3D-only），只要 3D 数据源可用。
    void attach(Services& services, AA::IShellRuntime* runtime);

    // 显式注入按工作台的数据源（测试与上层装配共用）。
    void attach(std::unique_ptr<SceneTreeDataSource> source2D,
                std::unique_ptr<SceneTreeDataSource> source3D,
                AA::IShellRuntime* runtime);

    void detach();

    // 视口形态：3D 时改为消费 ISceneTree3D 的模型。
    void setThreeD(bool is3D);

private:
    void startRefreshTimer(AA::IShellRuntime* runtime);
    void attachPanel(AA::IShellRuntime* runtime);
    void refresh();
    void refresh3D();
    void applyIncremental();
    void scheduleRefresh();
    SceneTreePanel* findPanel(AA::IShellRuntime* runtime) const;

    Services* m_services = nullptr;
    QPointer<SceneTreePanel> m_panel;
    QTimer* m_refreshTimer = nullptr;

    std::unique_ptr<SceneTreeDataSource> m_source2D;
    std::unique_ptr<SceneTreeDataSource> m_source3D;
    std::unique_ptr<ISceneTreeSubscription> m_events2D;
    std::unique_ptr<ISceneTreeSubscription> m_events3D;
    std::shared_ptr<bool> m_alive;

    bool m_threeD = false;
};
} // namespace CadUi
