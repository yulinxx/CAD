#include "UiCad/Client/SceneTreeDataSource.h"

#include "UiCad/Document.h"
#include "UiCad/Kit/SceneTreePanel.h"
#include "UiCad/Services.h"

#include <QVector>

#include <cstddef>
#include <cstdint>

namespace CadUi
{
namespace
{
// 2D 数据源：拓扑 + 行元数据 + 群组懒加载，增量只处理纯新增。
class Source2D final : public SceneTreeDataSource
{
public:
    Source2D(ISceneTree2D& tree, IDocumentChangeStream* changes)
        : m_tree(tree)
        , m_changes(changes)
    {
        syncRevisions();
    }

    bool isValid() const override
    {
        return m_tree.isAvailable();
    }

    void refresh(SceneTreePanel& panel) override
    {
        refreshGuarded(panel, {});
    }

    void refreshGuarded(SceneTreePanel& panel, const std::function<bool()>& isAlive) override
    {
        if (!m_tree.isAvailable())
            return;

        ISceneTree2D* tree = &m_tree;
        panel.setMode2D(tree->buildTopology(),
            [tree, isAlive](qint64 id, bool isGroup) {
                if (isAlive && !isAlive())
                    return SceneTreeRowMeta2D{};
                return tree->rowMeta(SceneTreeRow2D{ id, isGroup });
            },
            [tree, isAlive](qint64 groupId) {
                if (isAlive && !isAlive())
                    return QVector<SceneTreeRow2D>{};
                return tree->groupMembers(static_cast<EntityId>(groupId));
            });

        syncRevisions();
    }

    bool applyIncremental(SceneTreePanel& panel) override
    {
        if (!m_tree.isAvailable())
            return true;

        if (m_tree.topologyRevision() != m_topologyRevision)
            return false;

        DocumentChangeSet changes;
        if (!m_changes || !m_changes->readChanges(m_cursor, changes))
        {
            m_cursor = m_changes ? m_changes->currentRevision() : 0;
            return false;
        }
        m_cursor = changes.toRevision;

        if (changes.changes.empty())
        {
            return m_tree.entityCount() == m_entityCount
                && m_tree.structureRevision() == m_structureRevision;
        }

        bool treeRelevant = false;
        for (const DocumentChange& change : changes.changes)
        {
            if (hasDocumentChangeKind(change.kinds, DocumentChangeKind::Added)
                || hasDocumentChangeKind(change.kinds, DocumentChangeKind::Removed)
                || hasDocumentChangeKind(change.kinds, DocumentChangeKind::StructureChanged)
                || hasDocumentChangeKind(change.kinds, DocumentChangeKind::LayerChanged)
                || hasDocumentChangeKind(change.kinds, DocumentChangeKind::VisibilityChanged)
                || hasDocumentChangeKind(change.kinds, DocumentChangeKind::LockChanged))
            {
                treeRelevant = true;
                break;
            }
        }
        if (!treeRelevant)
            return true;

        QVector<SceneTreeRow2D> added;
        added.reserve(static_cast<int>(changes.changes.size()));
        bool fullRefresh = false;
        for (const DocumentChange& change : changes.changes)
        {
            // Added 位会随图元记录并集累积（可见性/图层等变更后仍带着 Added），
            // 不能只看"有 Added"就判定纯新增；必须整条记录只有 Added 才是真正的新行。
            const bool pureAdd = change.kinds == DocumentChangeKind::Added;
            if (!pureAdd || !m_tree.hasEntity(static_cast<EntityId>(change.entityId)))
            {
                fullRefresh = true;
                break;
            }
            added.append(SceneTreeRow2D{ static_cast<qint64>(change.entityId), false });
        }

        if (fullRefresh)
            return false;

        if (!added.isEmpty())
            panel.appendTopLevelRows(added);

        syncRevisions();
        return true;
    }

private:
    void syncRevisions()
    {
        if (!m_tree.isAvailable())
            return;
        m_cursor = m_changes ? m_changes->currentRevision() : 0;
        m_entityCount = m_tree.entityCount();
        m_structureRevision = m_tree.structureRevision();
        m_topologyRevision = m_tree.topologyRevision();
    }

    ISceneTree2D& m_tree;
    IDocumentChangeStream* m_changes = nullptr;

    std::uint64_t m_cursor = 0;
    std::size_t m_entityCount = 0;
    std::uint64_t m_structureRevision = 0;
    std::uint64_t m_topologyRevision = 0;
};

// 3D 数据源：整树重建；场景可用性由 ISceneTree3D 现取判定。
class Source3D final : public SceneTreeDataSource
{
public:
    explicit Source3D(ISceneTree3D& tree)
        : m_tree(tree)
    {
    }

    bool isValid() const override
    {
        return m_tree.isAvailable();
    }

    void refresh(SceneTreePanel& panel) override
    {
        panel.setMode3D(m_tree.isAvailable() ? m_tree.buildModel() : SceneTreeModel3D{});
    }

private:
    ISceneTree3D& m_tree;
};
} // namespace

std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource2D(Services& services)
{
    return std::make_unique<Source2D>(services.sceneTree2D(), services.documents().changeStream());
}

std::unique_ptr<SceneTreeDataSource> makeSceneTreeDataSource3D(Services& services)
{
    return std::make_unique<Source3D>(services.sceneTree3D());
}
} // namespace CadUi
