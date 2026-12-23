#include "AlgorithmSnapshot2D.h"

namespace CadUi
{
void ComputeSnapshot2D::clear()
{
    snapshot = Eg::SceneSnapshot{};
    sourceIds.clear();
}

std::vector<Eg::AprEntity*> ComputeSnapshot2D::entities() const
{
    std::vector<Eg::AprEntity*> out;
    out.reserve(sourceIds.size());
    for (Eg::EntityId id : sourceIds)
    {
        const Eg::RenderEntitySnapshot* entry = snapshot.find(id);
        if (entry && entry->owned)
            out.push_back(entry->owned.get());
    }
    return out;
}

bool captureComputeSnapshot2D(Eg::SceneManager* scene, const std::vector<Eg::AprEntity*>& selected,
    ComputeSnapshot2D& out, QString& error)
{
    out.clear();
    if (!scene || selected.empty())
        return true;

    // 只请求选中的图元：变更集作为 captureSnapshot 的读取范围。
    Eg::SceneChangeSet changes;
    changes.fromRevision = 0;
    changes.toRevision = scene->currentRevision();
    changes.changes.reserve(selected.size());
    for (const Eg::AprEntity* entity : selected)
    {
        Eg::SceneChange change;
        change.entityId = entity->id;
        change.kinds = Eg::SceneChangeKind::GeometryChanged;
        change.revision = changes.toRevision;
        changes.changes.push_back(change);
    }

    if (!scene->captureSnapshot(changes, out.snapshot))
    {
        error = QStringLiteral("Failed to snapshot the selected entities for background computation.");
        return false;
    }

    out.sourceIds.reserve(selected.size());
    for (Eg::AprEntity* entity : selected)
    {
        const Eg::RenderEntitySnapshot* entry = out.snapshot.find(entity->id);
        if (!entry || !entry->owned)
            continue;
        entry->owned->id = entity->id;
        out.sourceIds.push_back(entity->id);
    }
    return true;
}
} // namespace CadUi
