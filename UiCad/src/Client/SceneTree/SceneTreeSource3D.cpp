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
