#include "DrawnEntity2DResultApplier.h"

#include <string>

#include "Engine2D/Edit/SceneEditService.h"

namespace Apr
{
    AA::ApplyOutcome DrawnEntity2DResultApplier::apply(const AA::AlgorithmResult& result,
                                                       const AA::ApplyContext& context)
    {
        AA::ApplyOutcome outcome;

        const auto* submission = dynamic_cast<const AprEntitySubmission*>(&result);
        if (!m_sceneEdit || !submission || !submission->entity)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("no scene or submitted entity");
            return outcome;
        }

        const std::string description = context.sourceCommandId.isEmpty()
            ? std::string("Draw")
            : context.sourceCommandId.toStdString();
        m_sceneEdit->addEntityFromPointer(submission->entity, description);
        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void DrawnEntity2DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 提交未应用的临时图元由调用方负责；本适配器不改文档。
    }
}  // namespace Apr
