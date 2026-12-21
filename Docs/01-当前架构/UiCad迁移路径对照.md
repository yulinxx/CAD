# UiCad 迁移路径对照

> 状态说明（2026-12-21）　状态：现行　维护：架构组　复核：旧路径 → 当前路径对照
>
> 本文只做「旧路径 → 当前路径」的查表，避免历史文档里的 `Main/Src/*` 路径被误读为仍在生产的目录。
> 当前架构与迁移状态分别以 [框架现状与修理计划](框架现状与修理计划.md) 与 [UiShell/MIGRATION.md](../../UiShell/MIGRATION.md) 为准。
> 约定：表中「旧路径」是 2026-12 之前文档中的写法；指向已删除文件的旧路径保留为纯文本证据（不伪造链接），不再对应任何当前文件。

## 1. UI 三层与代码归属

```text
UiShell（产品无关宿主：契约层 / Shell 运行时 / UiDialogs / customers/<客户>）
   └── UiCad（共享 CAD UI 静态库：原 Main/Src/UI + Composition + Startup）
          └── customers/April · customers/AprilX（客户面板、组合根与桥接接线）
Main（CadApplication 能力库：Runtime / Export / Import / Persistence / Hardware / Vision / CAM / License / Stubs）
```

## 2. 目录级映射

| 旧路径 | 当前路径 | 说明 |
|---|---|---|
| `Main/Src/UI/Adapters/` | `UiCad/src/UI/Adapters/` | 1:1 |
| `Main/Src/UI/Documents/` | `UiCad/src/UI/Documents/` | 1:1 |
| `Main/Src/UI/Render/` | `UiCad/src/UI/Render/` | 1:1（`RenderViewport2D`、`SceneRefreshCoordinator`、`RenderSubmitScheduler` 等） |
| `Main/Src/UI/Safety/` | `UiCad/src/UI/Safety/` | 1:1 |
| `Main/Src/UI/Services/` | `UiCad/src/UI/Services/` | 1:1（含 `UiFeatureGate.{h,cpp}`） |
| `Main/Src/UI/Test/` | `UiCad/src/UI/Test/` | 1:1 |
| `Main/Src/UI/TestView/` | `UiCad/src/UI/TestView/` | 1:1 |
| `Main/Src/Composition/` | `UiCad/src/Composition/` | 26 个文件 1:1 |
| `Main/Src/Startup/AprilShellStartup.*` | `UiCad/src/Startup/ProductStartup.*` | 改名（`AprilShellStartup` → `ProductStartup`） |
| `Main/Src/Common/AppInitializer.*` | `UiCad/src/Common/AppInitializer.*` | 1:1 |
| `Main/Src/Common/CrashHandlerBootstrap.*` | `UiCad/src/Common/CrashHandlerBootstrap.*` | 1:1 |
| `Main/Src/Common/BuildConfig.h.in`、`VersionInfo.h.in` | 位置不变 | 构建生成头仍在 `Main/BuildConfig.h` / `Main/VersionInfo.h` |
| `Main/Src/License/` | 位置不变 | `LicenseDialog` 留在 `Main/Src/License/` |
| `Main/Src/Stubs/` | 位置不变 | 见 §4 |

## 3. 已删除的旧子树与幸存去向

以下旧子树已随旧 UI 生产路径删除，旧文档中的路径只作历史证据（保留纯文本，不生成链接）：

| 已删除旧路径 | 文档引用量（约） | 现状 |
|---|---:|---|
| `Main/Src/UI/Workbench/` | 84 | 已删除；旧 `WorkbenchWindow` / `Workbench3D` 不再存在，壳/工作台职责由 `UiShell` 与 `UiCad/src/UI/` 承担 |
| `Main/Src/UI/ClientConfig/` | 82 | 已删除；`UiConfigSelfCheck` 当前无对应实现，配置加载职责在 `UiCad/src/UI/Services/` 等新结构 |
| `Main/Src/UI/Widgets/` | 16 | 已删除；面板/控件迁入 `UiCad/src/Client/` 与 `UiCad/include/UiCad/Kit/` |
| `Main/Src/UI/Interaction/` | 5 | 已删除；交互与拖放适配在 `UiCad/src/Client/`、`UiCad/include/UiCad/Client/` 与 `UiCad/src/UI/` |
| `Main/Src/Bootstrap/` | — | 已删除；`AppBootstrapper` 不再存在，宿主启动由 `UiShell/main/` 的 `AppBootstrap` / `StartupSession` 承担 |
| `Main/Src/RenderCore/` | — | 已删除；GPU 侧在 `Renderx/`，宿主侧场景刷新在 `UiCad/src/UI/Render/` |
| `Main/Src/Adapter/` | — | 已删除；端口适配在 `UiCad/ports/` 与 `UiShell/customers/` |
| `Main/Src/App/` | — | 已删除；客户 EXE 入口在 `UiShell/main/` 与 `UiShell/customers/` |

旧文档中出现过、且当前仍有对应实现的单文件映射：

| 旧路径 | 当前路径 |
|---|---|
| `Main/Src/UI/ClientConfig/UiFeatureGate.{h,cpp}` | `UiCad/src/UI/Services/UiFeatureGate.{h,cpp}` |
| `Main/Src/UI/Workbench/FileDropHandler.h` | `UiCad/include/UiCad/Client/FileDropHandler.h` |
| `Main/Src/UI/Workbench/FileDropHandler.cpp` | `UiCad/src/Client/FileDrop/FileDropHandler.cpp` |
| `Main/Src/UI/Widgets/EmergencyStopOverlay.cpp` | `UiCad/src/Client/Safety/EmergencyStopOverlay.cpp`（头文件在 `UiCad/include/UiCad/Client/EmergencyStopOverlay.h`） |
| `Main/Src/UI/Documents/SceneTreeModel2D.h` | `UiCad/include/UiCad/Kit/SceneTreeModel2D.h` |
| `Camera2D`（原位于旧 UI 视口目录） | `UI/Common/Include/UI/Render/Camera2D.h` |
| `Main/Src/Common/AppInitializer.{h,cpp}` | `UiCad/src/Common/AppInitializer.{h,cpp}` |
| `Main/Src/Common/CrashHandlerBootstrap.cpp` | `UiCad/src/Common/CrashHandlerBootstrap.cpp` |
| `Main/Src/Startup/AprilShellStartup.{h,cpp}` | `UiCad/src/Startup/ProductStartup.{h,cpp}` |

新增（旧文档中不存在的）目录：`UiCad/src/Client/`、`UiCad/src/MultiDoc/`、`UiCad/src/Algorithms/`、`UiCad/src/Services/`、`UiCad/ports/`、`UiCad/commands/`、`UiCad/include/UiCad/{Client,Kit,Ports}/`。

> 2026-12-21 清理：`UiEngineAccess/Include/UiEngineAccess/{ContourFillParameters,IGeometryAlgorithm,PropertyContract}.h`
> 三个零消费者转发头已删除；需要这些类型时直接 include `Engine2D/...` 下对应原头。

## 3.1 已知遗留（本轮未改动子模块内部）

以下问题位于子模块或独立工程内部（本轮遵循「不改子模块内部」约定，仅登记，不改动）：

1. **`Raster/README.md` 失效文档链接**：`Raster/README.md:511` 指向不存在的 `Docs/09-Raster/Raster模块架构.md`（子模块内相对链接）。
2. **`UI/`、`Engine/` 注释中的旧路径**：部分源码头注释仍写 `Main/Src/UI` 旧路径，属子模块内部注释，未修改。
3. **重复 README**：7 个模块同时存在外层与内层两份 `README.md`——`Engraving`、`Log`、`Nesting`、`Network`、`Vision`、`CrashHandler`、`PythonHost`（子模块内容，本轮未合并）。

## 4. 同名桩头（Stubs，不是死代码）

- `Main/Src/Stubs/` 共 20 个前向声明桩（`UI/` 2 个 + `UI3D/` 18 个），在无 UI/3D 构建条件下提供与真实类**同名**的前置声明；桩内只有 `class X;` 一行。它们不是重复实现，也不应删除。
- `UI/3D/Test/Stub/UI3D/`、`UI/3D/Test/Stub/Engine3D/`、`UI/3D/Test/Stub/Render3D/` 是 3D 测试用的桩头，同样不是重复实现。

## 5. 路径引用处理约定

1. 指向**存在文件**的旧路径：改为当前真实路径（相对链接或行内代码）。
2. 指向**已删除文件**的旧路径：按 [渲染体系工业级完备性评审](../09-框架审查/渲染体系工业级完备性评审-2026-11-11.md) 既有约定保留纯文本 `文件:行` 证据，不生成假链接。
3. 历史审查快照（`Docs/09-框架审查/`）与 `Docs/superpowers/` 计划文档：结论与排期不重写，仅修复指向现存文件的失效链接。
4. 本对照表本身不列逐文件清单；需要确认单文件去向时以当前工作树 `find` / `git log --follow` 为准。
