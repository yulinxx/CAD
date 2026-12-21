#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include <QVector>

#include "UiCad/Kit/SceneTreeModel2D.h"
#include "UiCad/Kit/SceneTreeModel3D.h"
#include "UiCad/Ports/EntityId.h"

namespace CadUi
{
class ISceneTreeSubscription
{
public:
    virtual ~ISceneTreeSubscription() = default;
};

// 2D 场景树能力（只读查询 + 显隐写）。
// 实现：UiCad/src/Client/SceneTree/SceneTreeSource2D.{h,cpp}（内部包装 SceneManager/LayerManager/SceneTreeBuilder2D）。
class ISceneTree2D
{
public:
    virtual ~ISceneTree2D() = default;

    // 2D 场景是否可用；未装配时 false，其余查询返回空值。
    virtual bool isAvailable() const = 0;

    // 增量合并判据（等价旧 SceneManager::groupManager().topologyRevision() / structureRevision() /
    // getEntityCount() / findEntityById(id) != nullptr）。
    virtual std::uint64_t topologyRevision() const = 0;
    virtual std::uint64_t structureRevision() const = 0;
    virtual std::size_t entityCount() const = 0;
    virtual bool hasEntity(EntityId id) const = 0;

    // 全量拓扑 / 单行元 / 群组成员（纯值返回，客户不见 SceneTreeBuilder2D）。
    virtual SceneTreeTopology2D buildTopology() const = 0;
    virtual SceneTreeRowMeta2D rowMeta(const SceneTreeRow2D& row) const = 0;
    virtual QVector<SceneTreeRow2D> groupMembers(EntityId groupId) const = 0;

    // 显隐切换（可撤销）：target 为图元或群组 id；群组由实现展开为全体成员。
    virtual void setVisible(EntityId target, bool visible) = 0;
};

// 2D 场景变更订阅（等价旧 SceneManager 观察者 onSceneChanged，优先级 SceneTree）。
class ISceneTreeEvents2D
{
public:
    virtual ~ISceneTreeEvents2D() = default;
    // handler 为空返回 nullptr；返回句柄析构即退订；可多订阅。
    virtual std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) = 0;
};

// 3D 场景树增量变更（引擎变更流的中性化表达，公共头不出现引擎类型）。
enum class SceneTreeChangeType3D : std::uint8_t
{
    Added,
    Removed,
    Updated,
};

struct SceneTreeChange3D
{
    qint64 entityId = 0;
    SceneTreeChangeType3D type = SceneTreeChangeType3D::Updated;
};

struct SceneTreeChangeSet3D
{
    std::uint64_t fromRevision = 0;
    std::uint64_t toRevision = 0;
    QVector<SceneTreeChange3D> changes;
};

// 3D 场景树能力：整树重建 + 修订号/变更流增量。BUILD_UI3D 关闭时 isAvailable()==false。
class ISceneTree3D
{
public:
    virtual ~ISceneTree3D() = default;
    virtual bool isAvailable() const = 0;
    virtual SceneTreeModel3D buildModel() const = 0;
    // 单节点构建（增量追加/更新用）；实体不存在时返回空节点（id 为空）。
    virtual SceneTreeNode3D buildNode(EntityId id) const = 0;
    // 结构修订号：只在图元增删时推进（显隐/锁定/几何不推进）。
    virtual std::uint64_t structureRevision() const = 0;
    // 变更流当前修订号。
    virtual std::uint64_t currentRevision() const = 0;
    virtual std::size_t entityCount() const = 0;
    virtual bool hasEntity(EntityId id) const = 0;
    // 读取 fromRevision 之后的变更；false 表示 cursor 过旧或场景重置，
    // 调用方必须改用 buildModel() 全量重建。
    virtual bool readChanges(std::uint64_t fromRevision, SceneTreeChangeSet3D& output) const = 0;
    // 显隐切换（可撤销）：target 为 3D 图元 id。
    virtual void setVisible(EntityId target, bool visible) = 0;
};

// 3D 场景变更订阅（SceneMonitor3D::sceneChanged）。
class ISceneTreeEvents3D
{
public:
    virtual ~ISceneTreeEvents3D() = default;
    virtual std::unique_ptr<ISceneTreeSubscription> subscribeChanged(std::function<void()> handler) = 0;
};
}
