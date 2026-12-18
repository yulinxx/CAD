#include "Services/EditHistory.h"

#include <utility>

namespace CadUi
{
EditHistory::EditHistory(StateCallback canUndo, StateCallback canRedo,
                         ActionCallback undo, ActionCallback redo,
                         SubscribeCallback subscribe)
    : m_canUndo(std::move(canUndo))
    , m_canRedo(std::move(canRedo))
    , m_undo(std::move(undo))
    , m_redo(std::move(redo))
    , m_subscribe(std::move(subscribe))
{
}

bool EditHistory::canUndo() const
{
    return m_canUndo ? m_canUndo() : false;
}

bool EditHistory::canRedo() const
{
    return m_canRedo ? m_canRedo() : false;
}

void EditHistory::undo()
{
    if (m_undo)
        m_undo();
}

void EditHistory::redo()
{
    if (m_redo)
        m_redo();
}

std::unique_ptr<IEditHistorySubscription> EditHistory::subscribeChanged(std::function<void()> handler)
{
    if (!handler)
        return {};
    return m_subscribe ? m_subscribe(std::move(handler)) : nullptr;
}
} // namespace CadUi
