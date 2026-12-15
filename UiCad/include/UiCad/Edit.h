#pragma once

class QObject;

namespace CadUi
{
// 撤销/重做窄接口：只暴露状态、操作与变更通知源，
// 不暴露引擎的 IUndoRedoManager。
class IEditHistory
{
public:
    virtual ~IEditHistory() = default;

    virtual bool canUndo() const = 0;
    virtual bool canRedo() const = 0;
    virtual void undo() = 0;
    virtual void redo() = 0;
    virtual QObject* changeNotifier() = 0;
};
} // namespace CadUi
