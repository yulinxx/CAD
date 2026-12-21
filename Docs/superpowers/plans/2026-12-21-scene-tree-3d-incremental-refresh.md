# 3D 场景树增量刷新实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 3D 场景树消费 `SceneManager3D` 的修订日志做增量刷新，只在不可增量时回退整树重建。

**Architecture:** 公共中性变更类型（`UiCad/SceneTree.h`）+ 面板增量原语（`SceneTreePanel`）+ `Source3D::applyIncremental` 应用变更、失败回退；`SceneTreeBinding` 3D 分支先增量后全量。

**Tech Stack:** C++ / Qt（QStandardItemModel）、CMake/Ninja、QtTest。

**Spec:** `Docs/superpowers/specs/2026-12-21-scene-tree-3d-incremental-refresh-design.md`

## Global Constraints

- 公共头 `UiCad/SceneTree.h` 不得出现 `Eg::`/引擎类型（`UiCadPublicHeaders` 门禁）。
- 增量结果必须与整树重建一致；增量失败必须回退全量，不得静默保留旧树。
- 不碰 `UI`/`Engine` 子模块脏改动；不改 2D 路径与 QML。
- 构建目录沿用 `build-April` / `build-AprilX`。

## Review Focus

- **变更记录 kind 并集**（Added 后又 Visibility）：期望不重复 append、不丢更新；测试：`FakeTree3D` 脚本化 Added 后 Updated。
- **cursor 过旧/场景重置**：期望回退全量而非部分应用；测试：`readChanges` 返回 false → `applyIncremental` 返回 false。
- **行数与场景不一致**（漏应用）：期望检测并回退；测试：`entityCount()` 与应用后推算不一致 → false。
- **移除优先于追加**（同记录含 Removed）：期望行被删除；测试：Removed 映射。
- **面板 3D 行更新后视图数据同步**（dataChanged 但底层 item 未改）：期望视图显示新名称；测试：更新后 `index(0,1).data()`。

---

### Task 1: 公共中性类型 + ISceneTree3D 扩展 + 面板原语 + 实现者同步

**Files:**
- Modify: `UiCad/include/UiCad/SceneTree.h`
- Modify: `UiCad/include/UiCad/Kit/SceneTreePanel.h`
- Modify: `UiCad/src/Client/SceneTree/SceneTreePanel.cpp`
- Modify: `UiCad/src/Services/NullServices.h`
- Test: `UiCad/Test/tstSceneTreeSource.cpp`

**Interfaces:**
- Produces（供 Task 2/3 使用）:
  - `CadUi::SceneTreeChangeType3D { Added, Removed, Updated }`
  - `CadUi::SceneTreeChange3D { qint64 entityId; SceneTreeChangeType3D type; }`
  - `CadUi::SceneTreeChangeSet3D { std::uint64_t fromRevision, toRevision; QVector<SceneTreeChange3D> changes; }`
  - `ISceneTree3D::buildNode(EntityId) -> SceneTreeNode3D`
  - `ISceneTree3D::structureRevision() -> std::uint64_t`
  - `ISceneTree3D::currentRevision() -> std::uint64_t`
  - `ISceneTree3D::entityCount() -> std::size_t`
  - `ISceneTree3D::hasEntity(EntityId) -> bool`
  - `ISceneTree3D::readChanges(std::uint64_t from, SceneTreeChangeSet3D& out) -> bool`
  - `SceneTreePanel::removeTopLevelNodes(const QVector<qint64>& ids)`
  - `SceneTreePanel::updateTopLevelNodes(const QList<SceneTreeNode3D>& nodes)`

- [ ] **Step 1: 扩展 `UiCad/SceneTree.h`**

按设计文档 §公共接口加入 enum/struct 与新虚函数（`ISceneTree3D` 原有 `isAvailable/buildModel/setVisible` 保留）。注释说明 `readChanges` 返回 false 的语义。

- [ ] **Step 2: 面板头 + 实现**

`SceneTreePanel.h` 声明两个方法。`SceneTreePanel.cpp`：
- `SceneTreeTableModel3D` 增加 `removeTopLevelNodes(const QVector<qint64>& ids)`（按 `m_nodeMap` 定位、`removeRow`、维护 map）与 `updateTopLevelNodes(const QList<SceneTreeNode3D>& nodes)`（按 id 重写行内各列数据）。
- `SceneTreePanel` 两个转发方法：更新后调用 `refreshRows(ids)`（3D 分支）。

- [ ] **Step 3: 同步实现者**

`NullServices.h` 的 `NullSceneTree3D`：新增方法返回空/0/false；`tstSceneTreeSource.cpp` 的 `FakeTree3D`：新增方法返回可配置值（默认空）。

- [ ] **Step 4: 构建并跑既有测试**

Run: `cd build-AprilX && ninja UiCad_tstSceneTreeSource`（确切目标名以 `ninja -t targets` 为准）
Expected: 编译通过；既有 4 个用例通过。

- [ ] **Step 5: Commit**

```bash
git add UiCad/include/UiCad/SceneTree.h UiCad/include/UiCad/Kit/SceneTreePanel.h UiCad/src/Client/SceneTree/SceneTreePanel.cpp UiCad/src/Services/NullServices.h UiCad/Test/tstSceneTreeSource.cpp
git commit -m "feat(uicad): 3D 场景树公共增量接口与面板原语"
```

---

### Task 2: SceneTreeSource3D 包装引擎修订与变更流

**Files:**
- Modify: `UiCad/src/Client/SceneTree/SceneTreeSource3D.h`
- Modify: `UiCad/src/Client/SceneTree/SceneTreeSource3D.cpp`

**Interfaces:**
- Consumes: Task 1 的公共类型；`Eg::SceneManager3D::{findEntityById, findMeshById, structureRevision, currentRevision, readChanges, getEntityCount}`。
- Produces: `SceneTreeSource3D` 完整实现 `ISceneTree3D`。

- [ ] **Step 1: 实现各方法**

- `buildNode(id)`：`findMeshById` + `SceneTreeBuilder3D::buildMeshNode(mesh, selected)`；selected 用一次性 `selectedIds(scene)` 集合（一次构建，避免每节点 O(N)）。
- `structureRevision/currentRevision/entityCount`：直接转发引擎。
- `hasEntity(id)`：`findEntityById(id) != nullptr`。
- `readChanges(from, out)`：调引擎 `readChanges`，把 `Eg::SceneChangeSet` 映射为中性类型（Removed 置位 → Removed；否则 Added → Added；否则 Updated），`fromRevision/toRevision` 同步。

- [ ] **Step 2: 构建**

Run: `cd build-AprilX && ninja UiCad`
Expected: 编译通过（含公共头探针）。

- [ ] **Step 3: Commit**

```bash
git add UiCad/src/Client/SceneTree/SceneTreeSource3D.h UiCad/src/Client/SceneTree/SceneTreeSource3D.cpp
git commit -m "feat(uicad): SceneTreeSource3D 包装引擎修订日志与变更流"
```

---

### Task 3: Source3D 增量应用 + Binding 3D 分支

**Files:**
- Modify: `UiCad/src/Client/SceneTree/SceneTreeDataSource.cpp`
- Modify: `UiCad/src/Client/SceneTree/SceneTreeBinding.cpp`
- Test: `UiCad/Test/tstSceneTreeSource.cpp`

**Interfaces:**
- Consumes: Task 1/2 的接口。
- Produces: `Source3D::applyIncremental(SceneTreePanel&) -> bool`。

- [ ] **Step 1: 失败测试（先写）**

`FakeTree3D` 增加脚本化状态：`QHash<qint64, SceneTreeNode3D> nodes`、`QVector<SceneTreeChange3D> pendingChanges`、`bool readChangesFails`、`std::uint64_t structureRevisionValue/currentRevisionValue`、`int entityCountValue`。测试：
```cpp
void threeDIncrementalAppliesChanges()
{
    FakeServices services;
    auto source3D = CadUi::makeSceneTreeDataSource3D(services);
    CadUi::SceneTreePanel panel;
    source3D->refresh(panel);
    auto* view = panel.findChild<QTreeView*>();
    QCOMPARE(view->model()->rowCount(), 1);

    // Updated：行内容更新
    services.tree3D().nodes.insert(1, nodeWithName(QStringLiteral("Renamed")));
    services.tree3D().pendingChanges = { { 1, CadUi::SceneTreeChangeType3D::Updated } };
    services.tree3D().entityCountValue = 1;
    QVERIFY(source3D->applyIncremental(panel));
    QCOMPARE(view->model()->index(0, 1).data().toString(), QStringLiteral("Renamed"));

    // Added：追加行（同记录再带 Updated 不重复 append）
    services.tree3D().nodes.insert(2, nodeWithName(QStringLiteral("Second")));
    services.tree3D().pendingChanges = { { 2, CadUi::SceneTreeChangeType3D::Added } };
    services.tree3D().entityCountValue = 2;
    QVERIFY(source3D->applyIncremental(panel));
    QCOMPARE(view->model()->rowCount(), 2);

    // Removed：删除行
    services.tree3D().pendingChanges = { { 1, CadUi::SceneTreeChangeType3D::Removed } };
    services.tree3D().entityCountValue = 1;
    QVERIFY(source3D->applyIncremental(panel));
    QCOMPARE(view->model()->rowCount(), 1);
}

void threeDIncrementalFallsBackToFullRefresh()
{
    // cursor 过旧
    // 计数不一致
}
```

- [ ] **Step 2: 运行确认失败**

Run: `./bin_Qt6/shell/Release/UiCad_tstSceneTreeSource`（在 build-AprilX）
Expected: FAIL（`applyIncremental` 默认返回 false / 方法缺失）。

- [ ] **Step 3: 实现**

- `Source3D` 增加成员 `cursor/structureRevision/entityCount` 与 `applyIncremental`：
  1. `!isAvailable()` → true。
  2. `readChanges(cursor, set)` 失败 → false。
  3. 空集合：`entityCount == 上次 && structureRevision == 上次` → true，否则 false。
  4. 逐条收集：Removed → ids；Added → `buildNode` 节点；Updated → `buildNode` 节点（id 不在树中时按 Added 并去重）。
  5. `panel.removeTopLevelNodes(removed)`、`panel.appendTopLevelNodes(added)`、`panel.updateTopLevelNodes(updated)`。
  6. 推算行数（上次 + 追加 − 移除）与 `entityCount()` 不一致 → false。
  7. 同步 cursor/计数/修订号，返回 true。
- `SceneTreeBinding::applyIncremental` 3D 分支：`if (m_threeD) { if (!m_source3D || !m_source3D->applyIncremental(*m_panel)) refresh3D(); return; }`

- [ ] **Step 4: 运行确认通过**

Run: 同上
Expected: 全部用例 PASS。

- [ ] **Step 5: Commit**

```bash
git add UiCad/src/Client/SceneTree/SceneTreeDataSource.cpp UiCad/src/Client/SceneTree/SceneTreeBinding.cpp UiCad/Test/tstSceneTreeSource.cpp
git commit -m "feat(uicad): 3D 场景树增量刷新（变更流应用，失败回退整树）"
```

---

### Task 4: 全量验证与文档收口

**Files:**
- Modify: `UiShell/MIGRATION.md`（§6.3「仍未做：3D 场景树的增量刷新」改为已完成说明）

- [ ] **Step 1: 两树全量**

Run: `cd build-AprilX && ninja && ctest`
Expected: 全部通过。
Run: `cd build-April && ninja && ctest`
Expected: 全部通过（含 `UiE2E`）。

- [ ] **Step 2: 门禁**

Run: `python3 Tools/check_ui_boundaries.py --strict`
Expected: OK。
Run（两树）：`ctest -R "UiLayerCheck|UiBoundaryCheck|UiProfile|UiCadPublicHeaders"`
Expected: 全部通过。

- [ ] **Step 3: 文档**

`UiShell/MIGRATION.md` §6.3 的「仍未做：3D 场景树的增量刷新；当前 3D 场景变更整树重建」改为：已实现增量刷新（修订日志 + 变更流，失败回退整树），并注明测试。

- [ ] **Step 4: Commit 并推送**

```bash
git add UiShell/MIGRATION.md
git commit -m "docs(migration): 3D 场景树增量刷新已完成"
git push origin main
```
