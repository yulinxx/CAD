#pragma once

#include <QHash>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "UiCad/SceneTree.h"

class ApplicationCompositionRoot;

namespace CadUi
{
// 2D 场景树能力实现：内部包装 SceneManager/LayerManager/SceneTreeBuilder2D。
// 每次调用现取 root 的 Engine 对象，不缓存指针；观察者随首个/末个订阅者挂接/注销。
class SceneTreeSource2D final : public ISceneTree2D, public ISceneTreeEvents2D
{
public:
    explicit SceneTreeSource2D(ApplicationCompositionRoot& root);
    ~SceneTreeSource2D() override;

    // ISceneTree2D
    bool isAvailable() const override;
    std::uint64_t topologyRevision() const override;
    std::uint64_t structureRevision() const override;
    std::size_t entityCount() const override;
    bool hasEntity(EntityId id) const override;
    SceneTreeTopology2D buildTopology() const override;
    SceneTreeRowMeta2D rowMeta(const SceneTreeRow2D& row) const override;
    QVector<SceneTreeRow2D> groupMembers(EntityId groupId) const override;
    void setVisible(EntityId target, bool visible) override;

    // ISceneTreeEvents2D
    std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) override;

private:
    class SceneObserver;
    class Subscription;
    friend class SceneObserver;
    friend class Subscription;

    void unsubscribe(int id);
    void notifyChanged();
    void attachObserverIfNeeded();
    void detachObserverIfNeeded();

    ApplicationCompositionRoot& m_root;
    QHash<int, std::function<void()>> m_handlers;
    int m_nextId{ 1 };
    std::unique_ptr<SceneObserver> m_observer;
};
} // namespace CadUi
