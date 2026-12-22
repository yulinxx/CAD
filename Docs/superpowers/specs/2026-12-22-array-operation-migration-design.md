# Array 操作路径迁移设计（4g 收尾）

- 日期：2026-12-22
- 状态：待批准
- 范围：`UiCad/src/Algorithms/Array/**`、`UiCad/src/Composition/{AlgorithmOperationRegistry,EditOperationRegistry}.cpp`、`UiCad/src/Services/CadServices.cpp`、`UiCad/src/MultiDoc/DocumentSceneStore.*`、`UiShell/customers/April/CustomerModule.cpp`、`UI/2D/Src/Option/ArrayProcessor.*`

## 意图与原因

阵列目前有两条并存入口：
1. **命令拦截器路径**（新服务）：`2d.array` 命令 → April 命令 sink 的 array hook → `ArrayCommandInterceptor` → `ArrayCommandController` → `AA::IAlgorithmService`。仅在 April 装配。
2. **旧操作路径**（旧协议）：`Algo_Array` 与 `Edit_Array` 操作 → `AlgorithmRunner` → `ArrayProcessor`（`IAlgorithmTaskHandler`）。

目标：删除第 2 条与 `ArrayProcessor`，让阵列只走新服务；切片装配改为逐文档（applier 指向目标文档的 `SceneEditService`），AprilX 同样可用。

## 目标

1. `Algo_Array` / `Edit_Array` 两个操作改经新服务提交（与命令拦截器同一套 compute/applier）。
2. `ArrayResultApplier` 与修订号按 `documentId` 解析到目标文档（不再绑根场景）。
3. 阵列装配从 April 客户模块移入 UiCad（CadServices/逐文档绑定），AprilX 一并启用。
4. 删除 `ArrayProcessor` 与其注册、旧 runner 入口。
5. 测试覆盖：操作入口提交、逐文档落库、参数对话框（无显式参数时）。

## 非目标

- 不改阵列算法本体（`computeArray`）与群组语义。
- 不改 `2d.array` 命令拦截器现有的参数表单行为。
- 不改 April 的 UI 菜单结构。

## 反目标

- 迁移后 April 的阵列菜单失效或阵列结果落到错误文档。
- 数组操作在 AprilX 变成"点了没反应"（无 applier/无 handler 却注册了操作）。
- 撤销语义变差（阵列 + 群组必须一条撤销）。

## 约束

- 公共头纯净；`UiCad` 不出现 `Eg::` 于公共头。
- 每批独立构建测试；两树全量。
- April 行为不回归（现有 `UiTstArrayAlgorithmSlice`、`UiTstArrayCommandInterceptor` 必须继续通过）。
- `UI` 子模块协同提交。

## 方案

**A（推荐）· 切片逐文档化 + 操作统一入口**
- compute 全局注册一次（`CadServices` ctor：`registerContextCompute("2d.array", computeArray)`）。
- `DocumentSceneContext` 增加 `arrayApplier`（`ArrayResultApplier(sceneEdit2D)`）；`MultiDocService::documentArrayApplier2D(id)`。
- `CadServices` 的 document applier resolver 按 `algorithmId` 分派：`2d.array` → 文档 arrayApplier；纯值批次 → entity2DApplier；其余 nullptr。
- `AlgorithmOperationRegistry` 的 `Algo_Array` lambda：取参数（显式 `params` 或弹 `SchemaParameterDialog`）→ 从目标场景捕获选择 → 构造 `AlgorithmRequest`（documentId / revision）→ `AlgorithmProgressHost` 提交。
- `Edit_Array` 改为直接复用同一提交函数（不再 runForOperation）。
- 删除 April 的 `ArrayAlgorithmImpl` 装配与 `ArrayProcessor`；拦截器路径可保留（命令层表单）或同批改为共用提交函数。

**B · 仅 April 内收口**
保留 April 装配与根场景 applier，只删 `ArrayProcessor` 并把操作改经拦截器。改动最小但违背逐文档目标，AprilX 仍无阵列。

**C · 声明阵列只属 April**
把阵列从 AprilX 明确移除，仅迁移 April 操作路径。

推荐 **A**。

## 已定的做法

- 参数来源：操作参数 `QVariantMap` 非空时直接使用；为空时弹 `SchemaParameterDialog`（与拦截器同一 descriptor）。
- 修订号：沿用 `documentRevision(documentId)` 解析；`ArrayCommandController` 的请求修订号改取目标文档场景（不再 `m_scene->currentRevision()` 的根场景）。
- 消息反馈：操作路径经 `OperationBus::notifyOperationCompleted` 汇报，不再依赖 shell 状态栏 sink。

## 留给实施者

- `ArrayAlgorithmImpl` 删除后，`ArrayCommandInterceptor` 的 dialog hook 由谁提供（April 命令 sink 的 hook 是否保留）。
- 逐文档 `arrayApplier` 与群组状态是否需要额外服务（`ArrayResultApplier` 只持有 `SceneEditService`，群组逻辑在其内部）。
- 测试：`UiTstArrayAlgorithmSlice`（纯计算/落库）、新增操作入口用例、AprilX 阵列可用性断言。
