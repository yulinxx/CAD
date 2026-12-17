#include "Services/SelectionEvents.h"

namespace CadUi
{
SelectionEvents::Subscription::Subscription(SelectionEvents* owner, int id)
    : m_owner(owner)
    , m_id(id)
{
}

SelectionEvents::Subscription::~Subscription()
{
    if (m_owner)
        m_owner->unsubscribe(m_id);
}

std::unique_ptr<ISelectionSubscription> SelectionEvents::subscribeSelectionChanged(std::function<void()> handler)
{
    if (!handler)
        return {};
    const int id = m_nextId++;
    m_handlers.insert(id, std::move(handler));
    return std::make_unique<Subscription>(this, id);
}

void SelectionEvents::notifySelectionChanged()
{
    const auto handlers = m_handlers.values();
    for (const auto& handler : handlers)
    {
        if (handler)
            handler();
    }
}

void SelectionEvents::unsubscribe(int id)
{
    m_handlers.remove(id);
}

void SelectionEvents::attachToScene(Eg::SceneManager* scene)
{
    if (!scene || m_scene)
        return;
    m_scene = scene;
    m_sceneObserver = std::make_shared<SceneSelectionObserver>(this);
    scene->addObserver(m_sceneObserver.get());
}

SelectionEvents::~SelectionEvents()
{
    if (m_scene && m_sceneObserver)
        m_scene->removeObserver(m_sceneObserver.get());
}

} // namespace CadUi
