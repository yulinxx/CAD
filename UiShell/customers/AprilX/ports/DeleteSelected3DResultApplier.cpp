#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif
#if APRILX_WITH_CAD_APPLICATION
#include "DeleteSelected3DResultApplier.h"

#include <vector>

#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "UI3D/Edit/SceneEditService3D.h"

namespace AprX
{
    namespace
    {
        // 当前选择集里非空的图元指针（按值拷贝：删除会回写选择集）。
        std::vector<Eg::AprMeshEntity*> selectedEntities(Eg::SceneManager3D& scene)
        {
            std::vector<Eg::AprMeshEntity*> result;
            for (Eg::AprMeshEntity* entity : scene.selectionManager().getSelectedEntities())
            {
                if (entity)
                    result.push_back(entity);
            }
            return result;
        }

        int presentCount(Eg::SceneManager3D& scene, const std::vector<Eg::EntityId>& ids)
        {
            int present = 0;
            for (Eg::EntityId id : ids)
            {
                if (scene.findMeshById(id))
                    ++present;
            }
            return present;
        }
    }  // namespace

    AA::ApplyOutcome DeleteSelected3DResultApplier::apply(const AA::AlgorithmResult& /*result*/,
                                                          const AA::ApplyContext& /*context*/)
    {
        AA::ApplyOutcome outcome;
        outcome.status = AA::ApplyStatus::Failed;

        // 删除必须经可撤销的编辑服务，否则无法保证「一条撤销记录」与失败回滚。
        if (!m_sceneEdit)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_edit_service");
            outcome.errorMessage = QStringLiteral("3D edit service unavailable");
            return outcome;
        }

        Eg::SceneManager3D* scene = m_sceneEdit->sceneManager();
        if (!scene)
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_scene");
            outcome.errorMessage = QStringLiteral("3D edit service has no scene");
            return outcome;
        }

        // 暂存/校验阶段：不改文档。空选择与锁定选择都整批拒绝，
        // 与 SceneEditService3D::deleteEntities 的锁定语义一致。
        const std::vector<Eg::AprMeshEntity*> selected = selectedEntities(*scene);
        if (selected.empty())
        {
            outcome.status = AA::ApplyStatus::Rejected;
            outcome.errorCode = QStringLiteral("no_selection");
            outcome.errorMessage = QStringLiteral("nothing selected to delete");
            return outcome;
        }

        std::vector<Eg::EntityId> ids;
        ids.reserve(selected.size());
        for (const Eg::AprMeshEntity* entity : selected)
        {
            if (entity->locked())
            {
                outcome.status = AA::ApplyStatus::Rejected;
                outcome.errorCode = QStringLiteral("locked");
                outcome.errorMessage = QStringLiteral("selection contains locked entities");
                return outcome;
            }
            ids.push_back(entity->id);
        }

        // 执行阶段：deleteEntities 内部整批提取并只压一条撤销命令。
        m_sceneEdit->deleteEntities(ids);

        // 入口校验：全部目标必须真的消失；否则回滚已发生的部分删除。
        const int remaining = presentCount(*scene, ids);
        if (remaining > 0)
        {
            const bool partiallyDeleted = remaining < static_cast<int>(ids.size());
            if (partiallyDeleted && m_sceneEdit->undoManager() && m_sceneEdit->undoManager()->canUndo())
            {
                m_sceneEdit->undoManager()->undo();
            }

            outcome.status = AA::ApplyStatus::Failed;
            outcome.errorCode = QStringLiteral("delete_not_applied");
            outcome.errorMessage = partiallyDeleted
                ? QStringLiteral("partial delete rolled back")
                : QStringLiteral("delete rejected by edit service");
            return outcome;
        }

        // 删除成功后清空选择，避免 UI 继续持有已释放图元的指针。
        scene->selectionManager().clearSelection();

        outcome.status = AA::ApplyStatus::Applied;
        return outcome;
    }

    void DeleteSelected3DResultApplier::discard(const AA::AlgorithmResult& /*result*/)
    {
        // 删除意图无临时产物。
    }
}  // namespace AprX
#endif  // APRILX_WITH_CAD_APPLICATION
