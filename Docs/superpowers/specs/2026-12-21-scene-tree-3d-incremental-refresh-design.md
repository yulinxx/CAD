# 3D 场景树增量刷新设计

- 日期：2026-12-21
- 状态：待批准
- 范围：`UiCad/include/UiCad/SceneTree.h`、`UiCad/include/UiCad/Kit/SceneTreePanel.h`、`UiCad/src/Client/SceneTree/*`、`UiCad/Test/tstSceneTreeSource.cpp`

## 意图与原因

3D 场景树目前每次场景变更都整树重建（`SceneTreeBinding::applyIncremental` 在 3D 下直接 `refresh3D()` → `panel.setMode3D(buildModel())`），会丢展开/滚动状态并做 O(N) 重建。而引擎侧 `SceneManager3D` 已提供与 2D 同契约的修订日志（`structureRevision()`、`currentRevision()`、`readChanges(cursor, SceneChangeSet&)`，含 Added/Removed/Visibility/Lock/Geometry 记录），2D 路径也已用同一范式做增量。目标是让 3D 场景树消费该变更流，只更新受影响的行。

## 目标

1. `ISceneTree3D` 暴露修订号、变更读取与单节点构建，公共头保持零引擎类型。
2. `SceneTreePanel` 补齐 3D 增量原语：移除行、更新行内容（追加/刷新/显隐已有）。
3. `Source3D` 实现 `applyIncremental`：按变更集追加/移除/更新行；cursor 过旧或不一致时回退整树重建。
4. `SceneTreeBinding` 的 3D 分支先尝试增量，失败再 `refresh3D()`。
5. 单测覆盖：纯新增、移除、内容更新、cursor 过旧回退、结构修订不一致回退。

## 非目标

- 不改引擎（`SceneManager3D` 变更流已具备）。
- 不做选择态增量：选择变化不进入场景变更流，沿用现有 `setSelectedIds` 路径（已有）。
- 不改 2D 路径、不改 QML/客户层。
- 不做行排序变化（重命名排序等）的增量；结构变更按追加/移除处理，顺序与 `forEachEntity` 一致。

## 反目标（即使技术可行也算失败）

- 增量路径与整树重建结果不一致（漏行/重行/幽灵行）。
- 为了增量在公共头泄露 `Eg::`/`SceneChangeSet` 等引擎类型。
- 增量失败时静默不同步（必须回退全量，而不是留着旧树）。

## 约束

- 公共头纯净性门禁：`UiCad/SceneTree.h` 不得出现 `Eg::`/引擎类型（现有 `Eg::` cap 仅两个冻结头）。
- 面板为 `QStandardItemModel`（3D），行按 id 索引于 `m_nodeMap`；模型行序由 `forEachEntity` 顺序决定，新图元 append 在末尾。
- `readChanges` 在 cursor 过旧或场景重置时返回 false，调用方必须全量重建。
- 同一变更记录可能并集累积多个 kind（如 Added 后又 Visibility），消费方不能只看单个 bit。

## 方案

**A（已选）· 对齐 2D 范式**：公共中性变更类型 + 修订号；`SceneTreeSource3D` 包装引擎变更流；面板增量原语；`Source3D` 应用变更、失败回退。

**B · 仅结构修订号短路**：改动最小，但新增/删除仍整树，浪费已有细粒度变更流。

**C · Source 内部 diff**：每次仍整树 build，只省面板侧更新，收益最低。

## 已定的做法

### 公共接口（`UiCad/SceneTree.h`）

```cpp
enum class SceneTreeChangeType3D : std::uint8_t { Added, Removed, Updated };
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

class ISceneTree3D
{
public:
    virtual bool isAvailable() const = 0;
    virtual SceneTreeModel3D buildModel() const = 0;
    // 单节点（Added 追加 / Updated 更新用）；实体不存在返回空节点（id 为空）。
    virtual SceneTreeNode3D buildNode(EntityId id) const = 0;
    virtual std::uint64_t structureRevision() const = 0;
    virtual std::uint64_t currentRevision() const = 0;
    virtual std::size_t entityCount() const = 0;
    virtual bool hasEntity(EntityId id) const = 0;
    // cursor 过旧/场景重置返回 false，调用方必须全量重建。
    virtual bool readChanges(std::uint64_t fromRevision, SceneTreeChangeSet3D& output) const = 0;
    virtual void setVisible(EntityId target, bool visible) = 0;
};
```

### 面板原语（`UiCad/Kit/SceneTreePanel.h`）

- 已有：`appendTopLevelNodes`、`refreshRows(ids)`、`setRowsVisible`、`setSelectedIds`。
- 新增：`void removeTopLevelNodes(const QVector<qint64>& ids);`
- 新增：`void updateTopLevelNodes(const QList<SceneTreeNode3D>& nodes);`（按 id 替换行数据后 `refreshRows`）

### 映射与增量应用（`SceneTreeSource3D` / `Source3D`）

- 引擎 `SceneChange` → 中性类型：`Removed` 置位 → `Removed`（移除优先）；否则 `Added` 置位 → `Added`；否则 `Updated`。追加端按 id 去重（模型已有 `m_nodeMap` 去重）。
- `Source3D::applyIncremental`：
  1. `!isAvailable()` → true（保持现状）。
  2. `readChanges(cursor, set)` 失败 → false（全量）。
  3. 空变更集：`entityCount == 上次计数 && structureRevision == 上次修订` → true，否则 false。
  4. 逐条应用：Added → 收集节点批量 `appendTopLevelNodes`；Removed → 批量 `removeTopLevelNodes`；Updated → 收集节点批量 `updateTopLevelNodes`。
  5. 收尾校验：按 `上次计数 + 追加 - 移除` 推算的行数与 `entityCount()` 一致，否则 false。
  6. 同步 cursor/计数/修订号。
- `SceneTreeBinding::applyIncremental` 3D 分支：`m_source3D && m_source3D->applyIncremental(*m_panel)` 为 false 才 `refresh3D()`。

## 留给实施者

- `ISceneTree3D` 的所有实现者需同步：`SceneTreeSource3D`、`NullServices` 的 `NullSceneTree3D`、测试替身 `FakeTree3D`。
- `SceneTreeSource3D::buildNode` 的选中态来源（`SceneTreeBuilder3D::selectedIds` 或等价的单 id 查询；避免每节点 O(N) 扫描）。
- 面板 3D 模型 `removeTopLevelNodes`/`updateTopLevelNodes` 的具体实现（`m_nodeMap` 维护、`QStandardItem` 行删除与 `notifyRowsChanged`）。
- 测试替身 `FakeTree3D` 的扩展与具体断言数据。
