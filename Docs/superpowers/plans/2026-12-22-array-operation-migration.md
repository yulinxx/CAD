# Array 操作路径迁移实施计划

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 删除 `Algo_Array`/`Edit_Array` 的旧 runner 路径与 `ArrayProcessor`，阵列统一走新算法服务，applier 按文档解析。

**Architecture:** 逐文档 `ArrayResultApplier` + 操作入口经 `ArrayCommandController`（参数对话框/选择捕获/提交）统一提交到 `AA::IAlgorithmService`。

**Tech Stack:** C++ / Qt、CMake/Ninja、QtTest。

**Spec:** `Docs/superpowers/specs/2026-12-22-array-operation-migration-design.md`

## Global Constraints

- 公共头纯净（`UiCadPublicHeaders`）；不碰 `UI`/`Engine` 子模块既有脏改动。
- April 阵列行为不回归：`UiTstArrayAlgorithmSlice`、`UiTstArrayCommandInterceptor` 必须继续通过。
- 每次提交独立构建测试；两树（`build-April`、`build-AprilX`）全量。

## Review Focus

- **落错文档**：A 文档提交不得落到 B；测试：两文档各提交，断言各自场景。
- **无 applier 时静默成功**：解析分派漏了 `2d.array` 会「成功但没写」；测试：操作提交后场景实体数增加。
- **参数为空**：操作无显式参数时必须能弹表单而不是失败；测试：拦截器/对话框单元测试。
- **撤销边界**：阵列 + 群组一条撤销；测试：apply 后 undo 一次全回退。
- **修订号来源**：请求修订号必须取目标文档场景，否则恒 Stale；测试：提交后 result 为 Succeeded。

---

### Task 1: 逐文档 Array applier 与解析分派

**Files:**
- Modify: `UiCad/src/MultiDoc/DocumentSceneStore.h`（Context 增加 `arrayApplier`）
- Modify: `UiCad/src/MultiDoc/DocumentSceneStore.cpp`（ensure2D 创建）
- Modify: `UiCad/src/MultiDoc/MultiDocService.h/.cpp`（`documentArrayApplier2D`）
- Modify: `UiCad/src/Services/CadServices.cpp`（resolver 按 algorithmId 分派）
- Test: `UiShell/customers/AprilX/tests/tstSceneDomainIntegration.cpp`

- [ ] **Step 1: 写失败测试**：建 A/B 两文档上下文，`CadUi::MultiDocService` 经 `documentArrayApplier2D` 返回各自非空且不同的 applier。
- [ ] **Step 2: 跑测试确认失败**（方法不存在）。
- [ ] **Step 3: 实现**：Context 成员 + ensure2D 创建 + 访问器 + resolver：
```cpp
if (algorithmId == Apr::kArrayAlgorithmId)
{
    if (!documentId.isEmpty())
        if (AA::IResultApplier* a = multiDoc.documentArrayApplier2D(documentId)) return a;
    return nullptr;  // 根场景由 April 的装配方另行注册
}
```
- [ ] **Step 4: 跑测试确认通过**。

### Task 2: compute 全局注册与操作入口迁移

**Files:**
- Modify: `UiCad/src/Services/CadServices.cpp`（`services.algorithms().registerContextCompute(Apr::kArrayAlgorithmId, &Apr::computeArray)`）
- Modify: `UiCad/src/Composition/AlgorithmOperationRegistry.cpp`
- Modify: `UiCad/src/Composition/EditOperationRegistry.cpp`
- Test: `UiShell/tests/unit/Customers/tstArrayAlgorithmSlice.cpp`

- [ ] **Step 1: 写失败测试**：`Algo_Array` 操作经 `AlgorithmOperationRegistry` 注册后执行（有 host 时），断言请求提交到新服务（可用 RecordingApplier 或真实场景断言实体增加）。
- [ ] **Step 2: 跑测试确认失败**。
- [ ] **Step 3: 实现** `Algo_Array`：
```cpp
registerMigrated(OperationId::Algo_Array, [=](std::function<void(const AA::AlgorithmResult&)> done) {
    QJsonObject values = QJsonObject::fromVariantMap(explicitParams);
    if (values.isEmpty())
    {
        UiDialogs::SchemaParameterDialog dialog(Apr::createArrayAlgorithmDescriptor(), {}, parentWidget);
        if (dialog.exec() != QDialog::Accepted) return;
        values = dialog.values();
    }
    Apr::ArrayCommandController controller(host, scene);
    controller.setStatusSink(QCoreApplication::instance(), [bus](const QString& m, bool e) { if (bus) bus->notifyOperationCompleted(OperationId::Algo_Array, !e, m); });
    controller.submit(values);  // 内部弹出
});
```
`Edit_Array` 改为同一提交函数（不再 `runForOperation`）。
- [ ] **Step 4: 跑测试确认通过**；April 全量通过。

### Task 3: 删除 April 装配与 ArrayProcessor

**Files:**
- Modify: `UiShell/customers/April/CustomerModule.cpp`（移除 `arrayAlgorithm` 装配/hook）
- Delete: `UI/2D/Src/Option/ArrayProcessor.{h,cpp}`（及注册）
- Modify: `UI/2D/AlgorithmTaskRegistration2D.cpp`（移除 registerArrayHandler）
- Test: `UI/2D/Test/AlgorithmHandlerContractTests.cpp`（移除 Array2D）

- [ ] **Step 1: 删除并用例同步**。
- [ ] **Step 2: 构建两树**：`ninja` 全量通过。
- [ ] **Step 3: 两树全量测试** 通过后 Commit。

### Task 4: 验证与文档

- [ ] 两树 `ctest`、`boundary --strict`、`UiLayerCheck|UiBoundaryCheck|UiProfile|UiCadPublicHeaders`。
- [ ] 更新 4g 计划文档执行记录；Commit + Push。

## 执行记录（2026-12-22）

- Array 落库逐文档化：`DocumentSceneContext::arrayApplier` + `MultiDocService::documentArrayApplier2D`；解析器按 algorithmId 分派（根路径回退 `AlgorithmHost::m_rootArrayApplier`）。
- `Algo_Array` / `Edit_Array` 统一经 `ArrayCommandController` 提交新服务（无显式参数时弹 `SchemaParameterDialog`）；`EditOperationRegistry` 的旧注册删除。
- `ArrayProcessor` 与其注册、契约测试用例删除；`April` 的 `ArrayAlgorithmImpl` 命令路径保留。
- 验证：April 121/121（UiE2E 一次瞬态失败、重跑通过）、AprilX 112/112；`UiTstArrayAlgorithmSlice` 12/12、`UiTstArrayCommandInterceptor` 8/8。
