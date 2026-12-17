#pragma once

#include <functional>

#include "UiCad/Edit.h"

class QObject;

namespace CadUi
{
// 基于回调后端的 IEditHistory 适配器：把引擎/文档侧的撤销状态与操作
// 以回调形式转成客户可见的窄接口。
class EditHistory final : public IEditHistory
{
public:
    using StateCallback = std::function<bool()>;
    using ActionCallback = std::function<void()>;

    EditHistory(StateCallback canUndo, StateCallback canRedo,
                ActionCallback undo, ActionCallback redo,
                QObject* notifier);

    bool canUndo() const override;
    bool canRedo() const override;
    void undo() override;
    void redo() override;
    QObject* changeNotifier() override;

private:
    StateCallback m_canUndo;
    StateCallback m_canRedo;
    ActionCallback m_undo;
    ActionCallback m_redo;
    QObject* m_notifier;
};
} // namespace CadUi
