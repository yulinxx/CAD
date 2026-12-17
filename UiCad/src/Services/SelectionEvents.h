#pragma once

#include <QHash>
#include <QObject>

#include <functional>
#include <memory>

#include "UiCad/Selection.h"

namespace CadUi
{
class SelectionEvents final : public ISelectionEvents
{
public:
    std::unique_ptr<ISelectionSubscription> subscribeSelectionChanged(std::function<void()> handler) override;
    void notifySelectionChanged() override;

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

    friend class Subscription;
    void unsubscribe(int id);

    QHash<int, std::function<void()>> m_handlers;
    int m_nextId{ 1 };
};
} // namespace CadUi
