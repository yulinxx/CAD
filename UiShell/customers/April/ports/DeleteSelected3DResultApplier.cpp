#include "DeleteSelected3DResultApplier.h"

#include "Engine3D/SceneManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"

namespace Apr
{
    AA::ApplyOutcome DeleteSelected3DResultApplier::apply(const AA::AlgorithmResult& /*result*/,
                                                          const AA::ApplyContext& /*context*/)
    {
        AA::ApplyOutcome outcome;

        if (m_sceneEdit)
        {
            m_sceneEdit->deleteSelected();
        }
        else if (m_sceneManager)
        {
            m_sceneManager->deleteSelected();
        }
        else
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_scene");
            outcome.errorMessage = QStringLiteral("no 3D scene available to delete");
            return outcome;
        }

        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void DeleteSelected3DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 删除意图无临时产物。
    }
}  // namespace Apr
