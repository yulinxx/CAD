#pragma once

// 3D 命令（撤销/重做/全选/清选）的落库适配器：实现 AA::IResultApplier（4b）。
// UI/操作层只发意图 + submit；本应用层适配器执行，UI 不直接撤销/改选择。

#include "UiShell/Contract/IResultApplier.h"
#include "UiShell/Export.h"

namespace Eg { class SceneManager3D; }
class UndoRedoManager3D;

namespace CadPorts
{
    enum class SceneCommand3D
    {
        Undo,
        Redo,
        SelectAll,
        ClearSelection
    };

    class UI_CUSTOMER_API SceneCommand3DResultApplier : public AA::IResultApplier
    {
    public:
        SceneCommand3DResultApplier(SceneCommand3D command, UndoRedoManager3D* undoManager, Eg::SceneManager3D* sceneManager)
            : m_command(command), m_undoManager(undoManager), m_sceneManager(sceneManager) {}

        AA::ApplyOutcome apply(const AA::AlgorithmResult& result, const AA::ApplyContext& context) override;
        void discard(const AA::AlgorithmResult& result) override;

    private:
        SceneCommand3D m_command;
        UndoRedoManager3D* m_undoManager = nullptr;
        Eg::SceneManager3D* m_sceneManager = nullptr;
    };
}  // namespace CadPorts

#include "CadPortsAliases.h"
