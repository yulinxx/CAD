#include "Client/SceneTree/SceneTreeSource3D.h"

#include "../../../ports/DefaultViewportFactory.h"
#include "../../../ports/Viewport3DServices.h"
#include "UI/Documents/SceneTreeBuilder3D.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Service/SceneMonitor3D.h"
#endif

#include <QMetaObject>

#include <utility>
#include <vector>

namespace CadUi
{
class SceneTreeSource3D::Subscription final : public ISceneTreeSubscription
{
public:
    Subscription(SceneTreeSource3D* owner, int id, QMetaObject::Connection connection)
        : m_owner(owner)
        , m_id(id)
        , m_connection(connection)
    {
    }

    ~Subscription() override
    {
        if (m_connection)
            QObject::disconnect(m_connection);
        if (m_owner)
            m_owner->unsubscribe(m_id);
    }

private:
    SceneTreeSource3D* m_owner{ nullptr };
    int m_id{ 0 };
    QMetaObject::Connection m_connection;
};

SceneTreeSource3D::SceneTreeSource3D(CadPorts::DefaultViewportFactory& factory)
    : m_factory(factory)
{
}

SceneTreeSource3D::~SceneTreeSource3D() = default;

bool SceneTreeSource3D::isAvailable() const
{
#if BUILD_UI3D
    return m_factory.services3D().sceneManager() != nullptr;
#else
    return false;
#endif
}

SceneTreeNode3D SceneTreeSource3D::buildNode(EntityId id) const
{
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    if (!scene)
        return {};
    Eg::AprMeshEntity* mesh = scene->findMeshById(static_cast<Eg::EntityId>(id));
    if (!mesh)
        return {};
    // 选中集合一次构建，避免逐节点 O(N) 扫描。
    const QSet<QString> selected = SceneTreeBuilder3D::selectedIds(scene);
    return SceneTreeBuilder3D::buildMeshNode(mesh, selected.contains(QString::number(static_cast<qint64>(id))));
#else
    (void)id;
    return {};
#endif
}

std::uint64_t SceneTreeSource3D::structureRevision() const
{
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    return scene ? static_cast<std::uint64_t>(scene->structureRevision()) : 0;
#else
    return 0;
#endif
}

std::uint64_t SceneTreeSource3D::currentRevision() const
{
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    return scene ? static_cast<std::uint64_t>(scene->currentRevision()) : 0;
#else
    return 0;
#endif
}

std::size_t SceneTreeSource3D::entityCount() const
{
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    return scene ? scene->getEntityCount() : 0;
#else
    return 0;
#endif
}

bool SceneTreeSource3D::hasEntity(EntityId id) const
{
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    return scene && scene->findEntityById(static_cast<Eg::EntityId>(id)) != nullptr;
#else
    (void)id;
    return false;
#endif
}

bool SceneTreeSource3D::readChanges(std::uint64_t fromRevision, SceneTreeChangeSet3D& output) const
{
    output = SceneTreeChangeSet3D{};
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    if (!scene)
        return false;
    Eg::SceneChangeSet engineSet;
    if (!scene->readChanges(fromRevision, engineSet))
        return false;
    output.fromRevision = static_cast<std::uint64_t>(engineSet.fromRevision);
    output.toRevision = static_cast<std::uint64_t>(engineSet.toRevision);
    output.changes.reserve(static_cast<int>(engineSet.changes.size()));
    for (const Eg::SceneChange& change : engineSet.changes)
    {
        SceneTreeChange3D out;
        out.entityId = static_cast<qint64>(change.entityId);
        // 同一记录可能并集累积多个 kind：移除优先，其次新增，其余按内容更新。
        const auto kinds = static_cast<std::uint32_t>(change.kinds);
        const auto has = [kinds](Eg::SceneChangeKind kind) {
            return (kinds & static_cast<std::uint32_t>(kind)) != 0;
        };
        if (has(Eg::SceneChangeKind::Removed))
            out.type = SceneTreeChangeType3D::Removed;
        else if (has(Eg::SceneChangeKind::Added))
            out.type = SceneTreeChangeType3D::Added;
        else
            out.type = SceneTreeChangeType3D::Updated;
        output.changes.append(out);
    }
    return true;
#else
    (void)fromRevision;
    return false;
#endif
}

SceneTreeModel3D SceneTreeSource3D::buildModel() const
{
#if BUILD_UI3D
    Eg::SceneManager3D* scene = m_factory.services3D().sceneManager();
    return scene ? SceneTreeBuilder3D::build(scene) : SceneTreeModel3D{};
#else
    return SceneTreeModel3D{};
#endif
}

void SceneTreeSource3D::setVisible(EntityId target, bool visible)
{
#if BUILD_UI3D
    if (SceneEditService3D* edit = m_factory.services3D().sceneEditService())
    {
        const std::vector<Eg::EntityId> ids{ static_cast<Eg::EntityId>(target) };
        edit->setEntitiesVisible(ids, visible);
    }
#else
    (void)target;
    (void)visible;
#endif
}

std::unique_ptr<ISceneTreeSubscription> SceneTreeSource3D::subscribeChanged(std::function<void()> handler)
{
    if (!handler)
        return {};
#if BUILD_UI3D
    SceneMonitor3D* monitor = m_factory.services3D().sceneMonitor();
    if (!monitor)
        return nullptr;
    const int id = m_nextId++;
    m_handlers.insert(id, std::move(handler));
    // 以 monitor 为上下文：monitor 销毁时连接自动断开，不会回调到已释放的源。
    QMetaObject::Connection connection = QObject::connect(monitor, &SceneMonitor3D::sceneChanged, monitor,
        [this]() {
            const auto handlers = m_handlers.values();
            for (const auto& cb : handlers)
            {
                if (cb)
                    cb();
            }
        });
    return std::make_unique<Subscription>(this, id, connection);
#else
    return nullptr;
#endif
}

void SceneTreeSource3D::unsubscribe(int id)
{
    m_handlers.remove(id);
}
} // namespace CadUi
