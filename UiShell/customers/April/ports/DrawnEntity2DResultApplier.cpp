#include "DrawnEntity2DResultApplier.h"

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "Engine2D/Core/DocumentTransaction.h"
#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"

namespace Apr
{
    namespace
    {
        // 汇总提交意图里的图元。entity 在前，entities 在后；按指针去重，
        // 避免同一临时对象被重复 clone 成两份图元。
        std::vector<Eg::AprEntity*> collectEntities(const AprEntitySubmission& submission)
        {
            std::vector<Eg::AprEntity*> result;
            std::unordered_set<const Eg::AprEntity*> seen;

            auto append = [&result, &seen](Eg::AprEntity* entity) {
                if (!seen.insert(entity).second)
                    return;
                result.push_back(entity);
            };

            if (submission.entity)
                append(submission.entity);
            for (Eg::AprEntity* entity : submission.entities)
                append(entity);

            return result;
        }

        // 与 SceneEditService::addEntityFromPointer 的图层语义保持一致：
        // 复制/粘贴保留原图层（原图层存在时），新建图元分配到当前图层。
        // 图层分配发生在事务提交成功之后，不影响事务的原子性。
        void assignLayers(Eg::SceneManager& scene,
            LayerManager* layerManager,
            const Eg::DocumentTransaction& transaction)
        {
            if (!layerManager)
                return;

            for (const Eg::EntityChange& change : transaction.changes())
            {
                if (change.type != Eg::ChangeType::Add)
                    continue;

                Eg::AprEntity* added = scene.findAprEntityById(change.entityId);
                if (!added)
                    continue;

                const int sourceLayerId = added->layerId();
                const bool keepSourceLayer = sourceLayerId > 0 && layerManager->hasLayer(sourceLayerId);
                if (!keepSourceLayer)
                    layerManager->assignEntityToCurrentLayer(added);
            }
        }
    }  // namespace

    AA::ApplyOutcome DrawnEntity2DResultApplier::apply(const AA::AlgorithmResult& result,
                                                       const AA::ApplyContext& context)
    {
        AA::ApplyOutcome outcome;
        outcome.status = AA::ApplyStatus::Failed;

        const auto* submission = dynamic_cast<const AprEntitySubmission*>(&result);
        if (!m_sceneEdit || !submission)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("no scene edit service or submitted entity");
            return outcome;
        }

        Eg::SceneManager* scene = m_sceneEdit->sceneManager();
        if (!scene)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_scene");
            outcome.errorMessage = QStringLiteral("scene edit service has no scene");
            return outcome;
        }

        const std::vector<Eg::AprEntity*> entities = collectEntities(*submission);
        if (entities.empty())
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("no entity to apply");
            return outcome;
        }

        // 提交前先做完整校验：任何一个空图元都让整批失败，且此刻尚未创建事务，
        // 所以场景与撤销栈保持零改动。
        for (const Eg::AprEntity* entity : entities)
        {
            if (!entity)
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("null_entity");
                outcome.errorMessage = QStringLiteral("submission contains a null entity");
                return outcome;
            }
        }

        const std::string description = context.sourceCommandId.isEmpty()
            ? std::string("Draw")
            : context.sourceCommandId.toStdString();

        // 暂存阶段：DocumentTransaction 只记录变更，不落库。
        Eg::DocumentTransaction transaction(*scene, m_sceneEdit->undoManager());
        transaction.setDescription(description);
        transaction.begin();

        for (Eg::AprEntity* entity : entities)
        {
            std::unique_ptr<Eg::AprEntity> clone(entity->clone());
            if (!clone)
            {
                // 不显式调用 rollback()：它在 Engine2D 的导出收敛清单里被隐藏。
                // 事务析构时（isActive）会在 Engine2D 内部完成回滚。
                outcome.status = AA::ApplyStatus::Failed;
                outcome.errorCode = QStringLiteral("clone_failed");
                outcome.errorMessage = QStringLiteral("failed to clone submitted entity");
                return outcome;
            }

            // 与 addEntityFromPointer 对齐：保留原 ID；ID 非法 / 与场景撞号时
            // 交给事务重新分配（置 0），而不是让整批提交失败。
            clone->id = entity->id;
            if (clone->id > 0 && scene->findAprEntityById(clone->id))
                clone->id = 0;

            transaction.addEntity(std::move(clone));
        }

        if (!transaction.hasChanges())
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_entity");
            outcome.errorMessage = QStringLiteral("transaction has no staged change");
            return outcome;
        }

        // 提交阶段：全部变更一次落地，只压一条撤销记录。
        // commit 校验失败时会自行 rollback，场景保持提交前状态。
        if (!transaction.commit())
        {
            outcome.status = AA::ApplyStatus::Failed;
            outcome.errorCode = QStringLiteral("commit_failed");
            outcome.errorMessage = QStringLiteral("document transaction commit failed and was rolled back");
            return outcome;
        }

        assignLayers(*scene, m_sceneEdit->layerManager(), transaction);

        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void DrawnEntity2DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 提交未应用的临时图元由调用方负责；本适配器不改文档。
    }
}  // namespace Apr
