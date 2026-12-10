#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION
#include "SceneCommand3DResultApplier.h"

#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"

namespace AprX
{
    AA::ApplyOutcome SceneCommand3DResultApplier::apply(const AA::AlgorithmResult& /*result*/,
                                                        const AA::ApplyContext& /*context*/)
    {
        AA::ApplyOutcome outcome;
        outcome.status = AA::ApplyStatus::Failed;

        switch (m_command)
        {
        case SceneCommand3D::Undo:
        case SceneCommand3D::Redo:
        {
            if (!m_undoManager)
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("no_undo_manager");
                outcome.errorMessage = QStringLiteral("undo manager unavailable");
                return outcome;
            }

            const bool isUndo = (m_command == SceneCommand3D::Undo);
            const bool available = isUndo ? m_undoManager->canUndo() : m_undoManager->canRedo();
            if (!available)
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = isUndo ? QStringLiteral("nothing_to_undo")
                                           : QStringLiteral("nothing_to_redo");
                outcome.errorMessage = isUndo ? QStringLiteral("undo stack is empty")
                                              : QStringLiteral("redo stack is empty");
                return outcome;
            }

            if (isUndo)
                m_undoManager->undo();
            else
                m_undoManager->redo();
            break;
        }

        case SceneCommand3D::SelectAll:
        case SceneCommand3D::ClearSelection:
            if (!m_sceneManager)
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("no_scene");
                outcome.errorMessage = QStringLiteral("3D scene unavailable");
                return outcome;
            }

            if (m_command == SceneCommand3D::SelectAll)
                m_sceneManager->selectAll();
            else
                m_sceneManager->clearSelection();
            break;
        }

        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void SceneCommand3DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 纯命令无临时产物；不触碰文档。
    }
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
