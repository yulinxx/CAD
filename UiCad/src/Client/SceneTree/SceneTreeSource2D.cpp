#include "Client/SceneTree/SceneTreeSource2D.h"

#include "Composition/ApplicationCompositionRoot.h"
#include "UI/Documents/SceneTreeBuilder2D.h"

#include "Engine2D/AprEntity/AprGroup.h"
#include "Engine2D/Core/GroupManager.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Core/SceneNotifier.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"

#include <utility>
#include <vector>

namespace CadUi
{
class SceneTreeSource2D::Subscription final : public ISceneTreeSubscription
{
public:
    Subscription(SceneTreeSource2D* owner, int id)
        : m_owner(owner)
        , m_id(id)
    {
    }

    ~Subscription() override
    {
        if (m_owner)
            m_owner->unsubscribe(m_id);
    }

private:
    SceneTreeSource2D* m_owner{ nullptr };
    int m_id{ 0 };
};

// 观察者：优先级 SceneTree（派生数据最后刷新）。
class SceneTreeSource2D::SceneObserver final : public Eg::SceneNotifier::IObserver
{
public:
    explicit SceneObserver(SceneTreeSource2D& owner)
        : m_owner(owner)
    {
    }

    int observerPriority() const override
    {
        return Eg::ObserverPriority::SceneTree;
    }

    void onSceneChanged() override
    {
        m_owner.notifyChanged();
    }

private:
    SceneTreeSource2D& m_owner;
};

SceneTreeSource2D::SceneTreeSource2D(ApplicationCompositionRoot& root)
    : m_root(root)
{
}

SceneTreeSource2D::~SceneTreeSource2D()
{
    detachObserverIfNeeded();
}

bool SceneTreeSource2D::isAvailable() const
{
    SceneEditService* edit = m_root.sceneEditService();
    return edit != nullptr && edit->sceneManager() != nullptr;
}

std::uint64_t SceneTreeSource2D::topologyRevision() const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    return scene ? scene->groupManager().topologyRevision() : 0;
}

std::uint64_t SceneTreeSource2D::structureRevision() const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    return scene ? scene->structureRevision() : 0;
}

std::size_t SceneTreeSource2D::entityCount() const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    return scene ? static_cast<std::size_t>(scene->getEntityCount()) : 0;
}

bool SceneTreeSource2D::hasEntity(EntityId id) const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    return scene != nullptr && scene->findEntityById(static_cast<Eg::EntityId>(id)) != nullptr;
}

SceneTreeTopology2D SceneTreeSource2D::buildTopology() const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    return scene ? SceneTreeBuilder2D::buildTopology(scene) : SceneTreeTopology2D{};
}

SceneTreeRowMeta2D SceneTreeSource2D::rowMeta(const SceneTreeRow2D& row) const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    if (!scene)
        return SceneTreeRowMeta2D{};
    return SceneTreeBuilder2D::rowMeta(scene, m_root.layerManager(), row);
}

QVector<SceneTreeRow2D> SceneTreeSource2D::groupMembers(EntityId groupId) const
{
    Eg::SceneManager* scene = m_root.sceneManager();
    if (!scene)
        return {};
    return SceneTreeBuilder2D::groupMembers(scene, static_cast<qint64>(groupId));
}

void SceneTreeSource2D::setVisible(EntityId target, bool visible)
{
    Eg::SceneManager* scene = m_root.sceneManager();
    SceneEditService* edit = m_root.sceneEditService();
    if (!scene || !edit)
        return;

    std::vector<Eg::EntityId> targets;
    if (Eg::AprGroup* group = scene->groupManager().findGroup(static_cast<Eg::EntityId>(target)))
    {
        const std::vector<Eg::AprEntity*> members = group->flatten();
        targets.reserve(members.size());
        for (Eg::AprEntity* member : members)
        {
            if (member)
                targets.push_back(member->id);
        }
    }
    else
    {
        targets.push_back(static_cast<Eg::EntityId>(target));
    }
    if (!targets.empty())
        edit->setEntitiesVisible(targets, visible);
}

std::unique_ptr<ISceneTreeSubscription> SceneTreeSource2D::subscribeChanged(std::function<void()> handler)
{
    if (!handler)
        return {};
    if (!m_root.sceneManager())
        return nullptr;

    const int id = m_nextId++;
    m_handlers.insert(id, std::move(handler));
    attachObserverIfNeeded();
    return std::make_unique<Subscription>(this, id);
}

void SceneTreeSource2D::unsubscribe(int id)
{
    m_handlers.remove(id);
    if (m_handlers.isEmpty())
        detachObserverIfNeeded();
}

void SceneTreeSource2D::notifyChanged()
{
    const auto handlers = m_handlers.values();
    for (const auto& handler : handlers)
    {
        if (handler)
            handler();
    }
}

void SceneTreeSource2D::attachObserverIfNeeded()
{
    if (m_observer)
        return;
    Eg::SceneManager* scene = m_root.sceneManager();
    if (!scene)
        return;
    m_observer = std::make_unique<SceneObserver>(*this);
    scene->addObserver(m_observer.get());
}

void SceneTreeSource2D::detachObserverIfNeeded()
{
    if (!m_observer)
        return;
    if (Eg::SceneManager* scene = m_root.sceneManager())
        scene->removeObserver(m_observer.get());
    m_observer.reset();
}
} // namespace CadUi
