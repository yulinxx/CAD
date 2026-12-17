#pragma once

#include <QHash>
#include <QObject>
#include <memory>

#include "UiCad/Selection.h"
#include "Engine2D/Core/SceneManager.h"

namespace CadUi
{
class SelectionEvents final : public ISelectionEvents
{
public:
    std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) override;
    void notifySelectionChanged() override;

    // 订阅 2D SceneNotifier 的选择变化广播：
    // SceneNotifier.onSelectionChanged() -> notifySelectionChanged()。
    // 传入 nullptr 或重复调用不会重复注册。
    void attachToScene(Eg::SceneManager* scene);

    ~SelectionEvents() override;

private:
    class Subscription final : public ISelectionSubscription
    {
    public:
        Subscription(SelectionEvents* owner, int id);
        ~Subscription() override;

    private:
        SelectionEvents* m_owner{ nullptr };
        int m_id{ 0 };
    };

    // 2D 场景选择变化的转发观察者；生命周期随 SelectionEvents 销毁。
    class SceneSelectionObserver final : public Eg::SceneNotifier::IObserver
    {
    public:
        explicit SceneSelectionObserver(SelectionEvents* owner)
            : m_owner(owner)
        {
        }

        void onSelectionChanged() override
        {
            m_owner->notifySelectionChanged();
        }

    private:
        SelectionEvents* m_owner{ nullptr };
    };

    friend class Subscription;
    void unsubscribe(int id);

    QHash<int, std::function<void()>> m_handlers;
    int m_nextId{ 1 };
    Eg::SceneManager* m_scene{ nullptr };
    std::shared_ptr<SceneSelectionObserver> m_sceneObserver;
};
} // namespace CadUi
