#include "SceneCommand3DResultApplier.h"

#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"

namespace Apr
{
    AA::ApplyOutcome SceneCommand3DResultApplier::apply(const AA::AlgorithmResult& /*result*/,
                                                        const AA::ApplyContext& /*context*/)
    {
        AA::ApplyOutcome outcome;

        switch (m_command)
        {
        case SceneCommand3D::Undo:
            if (m_undoManager) m_undoManager->undo();
            break;
        case SceneCommand3D::Redo:
            if (m_undoManager) m_undoManager->redo();
            break;
        case SceneCommand3D::SelectAll:
            if (m_sceneManager) m_sceneManager->selectAll();
            break;
        case SceneCommand3D::ClearSelection:
            if (m_sceneManager) m_sceneManager->clearSelection();
            break;
        }

        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void SceneCommand3DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 纯命令无临时产物；不触碰文档。
    }
}  // namespace Apr
