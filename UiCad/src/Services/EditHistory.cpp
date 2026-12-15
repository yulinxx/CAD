#include "Services/EditHistory.h"

#include <utility>

namespace CadUi
{
EditHistory::EditHistory(StateCallback canUndo, StateCallback canRedo,
                         ActionCallback undo, ActionCallback redo,
                         QObject* notifier)
    : m_canUndo(std::move(canUndo))
    , m_canRedo(std::move(canRedo))
    , m_undo(std::move(undo))
    , m_redo(std::move(redo))
    , m_notifier(notifier)
{
}

bool EditHistory::canUndo() const
{
    return m_canUndo();
}

bool EditHistory::canRedo() const
{
    return m_canRedo();
}

void EditHistory::undo()
{
    m_undo();
}

void EditHistory::redo()
{
    m_redo();
}

QObject* EditHistory::changeNotifier()
{
    return m_notifier;
}
} // namespace CadUi
