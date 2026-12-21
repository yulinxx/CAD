#pragma once

#include <QHash>

#include <functional>
#include <memory>

#include "UiCad/SceneTree.h"

namespace CadPorts
{
class DefaultViewportFactory;
}

namespace CadUi
{
// 3D 场景树能力实现：包装 DefaultViewportFactory::services3D() 的
// sceneManager()/sceneMonitor()/sceneEditService()；按调用现取，不缓存 3D 指针
// （Viewport3DServices::setSceneManager() 会整体重建 3D 服务）。
class SceneTreeSource3D final : public ISceneTree3D, public ISceneTreeEvents3D
{
public:
    explicit SceneTreeSource3D(CadPorts::DefaultViewportFactory& factory);
    ~SceneTreeSource3D() override;

    // ISceneTree3D
    bool isAvailable() const override;
    SceneTreeModel3D buildModel() const override;
    SceneTreeNode3D buildNode(EntityId id) const override;
    std::uint64_t structureRevision() const override;
    std::uint64_t currentRevision() const override;
    std::size_t entityCount() const override;
    bool hasEntity(EntityId id) const override;
    bool readChanges(std::uint64_t fromRevision, SceneTreeChangeSet3D& output) const override;
    void setVisible(EntityId target, bool visible) override;

    // ISceneTreeEvents3D
    std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) override;

private:
    class Subscription;
    friend class Subscription;

    void unsubscribe(int id);

    CadPorts::DefaultViewportFactory& m_factory;
    QHash<int, std::function<void()>> m_handlers;
    int m_nextId{ 1 };
};
} // namespace CadUi
