# UiShell 框架迁移（SampleFrame 风格，低耦合 + 算法/UI 分离）

> 状态说明（2026-12-21）　状态：历史（迁移前证据/计划记录）　维护：架构组
>
> 本文保留为迁移前证据/计划记录；其中旧路径（如 `Main/Src/UI`、`Workbench*`、`UiServices` 等）与旧类名仅代表当时状态。
> 现行架构与落位以 [当前架构总览](../01-当前架构/当前架构总览.md)、[框架现状与修理计划](../01-当前架构/框架现状与修理计划.md)、[UiCad迁移路径对照](../01-当前架构/UiCad迁移路径对照.md)、[UiShell/MIGRATION.md](../../UiShell/MIGRATION.md) 为准。


> **状态唯一事实源：`UiShell/MIGRATION.md`（本文只做摘要，不再维护另一套状态）。**
> **2026-12-12 当前结构**：`Main` 不再产出 `AprilUi` / `AprilCore` 静态库；
> `Main/Src/UI` 与 `Composition` / `Startup` 源码编入当前客户库（`Ui<客户>`），
> `Main` 只保留 `CadApplication` 能力库；客户为 `April` 与 `AprilX`（QML）。
> 下文 §2 的 `AprilUi` / `AprilCore` 是迁移过程的历史名称。
> **客户层共用**：`customers/_shared/ports`（`CadPorts`）是 April 与 AprilX 共用的
> CAD 视口/结果落库实现；客户目录只保留面板、组合根与桥接接线。
> M0–M6 已完成；M3 启动崩溃已修；2D 交互/菜单/快捷键已由 `UiE2E` 真实 GUI 回归覆盖，
> 3D 视口已接 `SceneDocument3D` / `CameraController3D`，属性面板/场景树随视口切换 2D/3D 数据源。
> M5 数据化（brand/关于框/六套主题/默认语言/外置资源）已完成；M6 把 `April` 生产入口切到
> UiShell `AppBootstrap`，旧 UI 生产路径已移除；当前树未保留 `Main/Src/UI/Test/LegacyUI/`.
> Step 0 基线（2026-11-28）：`UI_CUSTOMER=April` 下 configure / build / `UiTst|UiLayerCheck` 全绿，
> `April` 与 `AprilShell`（最小 profile）均可进入事件循环；一键门禁 `UiShell/ci/ui-shell-baseline.sh` 与 staged 打包冒烟均通过。
> **2026-12-01（真实窗口，macOS cocoa / Metal Apple M5）复跑完整 baseline：全目标构建 +
> `UiTst|UiLayerCheck` 28/28 + `UiE2E` + 冒烟通过；完整 profile 在真实窗口下 `MetalSurface` 正常创建；
> 修复 `ruler.svg` 缺失；见 `UiShell/MIGRATION.md` §0.5.1 / §6.1。**
> **2026-12-01 收尾：3D 入口接通文档/相机、About 改用 `ui.json` 的 `brand` 段、
> `UiE2E` 增至 25 个场景；见 `UiShell/MIGRATION.md` §6.2。**
> **2026-12-02：3D 属性面板/场景树改接 `SceneEditService3D` / `SelectionService3D` /
> `SceneTreeBuilder3D`，并接通 gizmo/变换绑定；切换视口不再残留 2D 数据；见
> `UiShell/MIGRATION.md` §6.3。**
> 全量 `ctest`：M6 时 4881/4891 通过；10 个失败位于未触碰的 SY/Raster/CAM/Hardware 路径，
> 与用户 WIP 子模块一致，需单独复位验证（本轮未重跑全量 ctest）。
> 命令、产物与启动崩溃根因见 `UiShell/MIGRATION.md` §0.5。
> 2026-11-28 回归补齐：菜单顺序、14 语言/短码别名、语言命令单次分发、
> 通用中心视图刷新、状态栏坐标、左侧工具栏工具激活、原生捏合手势均已补自动化测试；
> `ctest -R "UiTst|UiLayerCheck"` 现为 40/40。全目标构建在 M6 时曾被用户 WIP 的 Engine/2D 阻塞，
> 不改动 WIP，详见 `UiShell/MIGRATION.md` §M6 后续回归修复与自动化；2026-12-01 真实窗口环境实跑全目标构建通过。

## 1. 分层（已成立 + `UiLayerCheck` 守卫）

```
UiContract ← UiShell ← UiDialogs ← customers ← main
```

- **`UiShell` 核心**（`UiShell/include/UiShell`, `UiShell/src`, `UiShell/dialogs`, `UiShell/main`, `UiShell/cmake`）
  **不** include/引用 `Main/Src`, `Main/`, `Composition/`, `ApplicationCompositionRoot`, `AppBootstrapper`,
  `AprilCore`, `AprilUi`, `UiWorkbench`, `MainApp`。`UiShell` 不知道 customer；**无 `if(customer==...)`**。
  守卫：`UiShell/cmake/CheckLayers.cmake` + ctest `UiLayerCheck`。
- **`customers/April`（`UiApril`）** 是唯一允许耦合 CAD 算法/旧 UI 的层。

## 2. `AprilShell` / `April` / `AprilCore` / `AprilUi`

```
UiShell::AppBootstrap + UiShell::MainWindow + UiShell::ShellRuntime   ← AprilShell
customers/April (UiApril)
customers/April ──> UiContract + UiDialogs + UiShell
customers/April ──> AprilUi + AprilCore (+ Engine*)     // 仅 customer 层
AprilShell (薄 EXE) ──> UiShell + UiApril (+ UiDialogs)
April (Main EXE) ──> UiShell/main + AprilUi + AprilCore + AprilShellStartup  // M6 已切换
AprilCore ──x──> UiShell                                 // 算法不依赖 UI
```

- **`AprilCore`**：`Main/Src/**` 非 UI + 不含 `main.cpp`（`Composition/Import/Export/Persistence/Hardware/Runtime/Bootstrap/Common/Platform/CAM/License/Vision`）。**不链 `UiShell`**。
- **`AprilUi`**：`Main/Src/UI/**` 中的生产 UI 实现；通过 adapters 复用 `RenderViewport2D` / `Viewport3D` 等现有视口。
  旧 `WorkbenchWindow` / `Workbench2D` / `Workbench3D` 已移出生产；生产源与 qrc 过滤 `/Test/`。
- **`AprilShell`**：`UiShell::AppBootstrap`（无产品专属钩子）。
- **`April`**：M6 起同样由 `UiShell/main` 的 `AppBootstrap` 启动，`APR_PRODUCT_STARTUP=1`
  时调用 `AprilShellStartup` 的产品前置逻辑；旧的 `AppBootstrapper`/`CADApplicationEntry`/`CADApplicationRuntime` 已删除。

## 3. 算法/UI 分离 + 低耦合（ports & adapters）

**UI（`UiShell`/`customers/April`）不直接持有/改算法对象。**

- `Apr::ICadViewport` + `Apr::IViewportFactory`
  - `Apr::RenderViewport2DAdapter`：`AprilUi::RenderViewport2D` 藏后，只在 `.cpp` include；UI 意图 `resetView/zoomToSelection/setDrawingEnabled/setMeasureMode/setActiveTool`；算法注入留 adapter。
  - `Apr::Viewport3DAdapter`：`Viewport3D + RenderWidget3DAdapter` 藏后（`BUILD_UI3D`）。
  - `Apr::AprilWorkbench::createCenterView2D/3D` 走 `IViewportFactory` + `widget()`；**不** `new RenderViewport2D/Viewport3D`；旧视口藏在 adapter 中，不再持有 raw 指针。
- `Apr::IViewportServices` + `Apr::CompositionRootAdapter`
  - 只保留 `hasSceneDocument2D/hasOperationBus/hasUiServices` 三个接线就绪查询；
  - 从 `AprilCore::ApplicationCompositionRoot` 适配，`wireCompositionRoot()` 直接询问 adapter；
  `UiShell` 不见 `ApplicationCompositionRoot`/`SceneDocument2D`/`OperationBus`。
- **命令**：`Apr::Commands : AA::ICommandCatalog + AA::ICommandInvoker + AA::ICommandState`
  - `setSink(Apr::ICommandSink*)`；生产实现为 `OperationCommandSink`（主题/语言/关于框/工作台切换走 `IShellRuntime`，2D 命令走 `CommandCatalog`/`OperationRouting`/`OperationBus`）；
  - `invoke/invokeWithArgs -> ICommandSink::dispatch -> OperationBus`；`UiShell` 只见 `AA::ICommand*`。
  - `Apr::attachCommandSink(Commands&, ICommandSink*)`；`Apr::attachCompositionRoot(...)` 可选 `ApplicationCompositionRoot::instance()`。
  - `AppBootstrap` 通过 `IHostWindow` 在创建客户模块前发布宿主 `QMainWindow`；运行时改由 `IRuntimeBinding` 显式回绑。
- `AprilWorkbench`（`customers/April`，`AA::ICenterViewProvider`）只持有 factory / port，不持有 UI 服务；**`UiShell` core 不见**。

## 4. M3/M4 视口与旧 UI 界面

- **2D** `RenderViewport2D`（`QWidget`+`UI::IViewportHost`）；`ViewportKind::TwoD`。
- **3D** `Viewport3D`（头文件 `UiViewport3D.h`，类 `Viewport3D`，**非 `UiViewport3D`**）+ `RenderWidget3DAdapter`；`ViewportKind::ThreeD`；`BUILD_UI3D`。
- **旧界面部件进 `UiShell`**：`Apr::PanelFactory : AA::IWidgetFactory` `factory="april.panel"`：
  `drawTools/tools→DrawToolBarWidget`（左侧绘图工具栏，绑定外壳 QAction），
  `editToolbar→TopToolBar`（顶部编辑工具栏，命令顺序来自 `props.commands`），
  `scene→SceneTreePanel`, `inspector→PropertiesPanelWidget`, `status→StatusBar`, 未识别→空 `QWidget`。
  `ui.json.window.nativeMenuBar=true` 让 macOS 使用屏幕顶部原生菜单栏；`props.kind` 可显式指定面板类型。
  macOS 27+ 由 `aprilShellAfterBootstrap()` 调 `ensureMacMenuImagesVisible()` 显式打开
  `NSMenuItem.preferredImageVisibility`，补回原生菜单项图标。
   `ui.json` 顶层 `order` 固定菜单顺序；`UiTstCustomerProfile` 锁定 file/edit/view/draw/modify/algorithm/laser/help。
- `ui.json` `regions` + `panels` + `menus`；`areas[].orientation` 可选 `horizontal` / `vertical`，
  覆盖区域默认方向；April 的 `left.main` 用 `horizontal` 让左侧工具栏与场景树横向并排。
  `configs/base.json` `menus`(8)→`UiShell MenuNodeSpec` **8 menus / 184 个 id**（`type action→command`, `command→commandId`, `label→titleKey`, `icon→iconKey`, `separator`, `submenu`），已覆盖 `base.json` 全部 id。
- `Apr::Commands::addCommandsFromProfile()` 从 ui.json 递归登记 `type=command` 节点到目录，`AssemblyPlanner` 才不会把菜单当未知命令剔除；`UiTstAprilMenuCatalog` 校验随附 profile 的每个菜单命令都可被 `find()`。
- 外置 `--profile` 走契约 `AA::ICommandProfileRegistrar`：`ProfilePipeline::loadFromJson()` 在规划前调用，四套客户 `Commands` 均实现（April 复用上述函数，其余继承 `CommandTable` 默认实现）；新菜单命令无需重编即可入目录，`UiTstProfileCommands` 校验有/无钩子的诊断差异与幂等性。
- `PanelCreateRequest`/`ShellServices`/`UiTranslations`/`UiDeploy`；`UiCustomerProfile` `ui.json`+`assets` 外置。

## 5. 当前不成立（未完成）

- **`AprilShell` 完整 profile + offscreen** 仍会崩在 `MetalSurface`：offscreen 无原生窗口，属环境限制；最小 profile 冒烟已通过。原“profile 加载后立即崩溃”的真因（栈上 adapter 悬空）已修，见 `MIGRATION.md` §0.5。
  2026-12-01 真实窗口（cocoa）下完整 profile 进入事件循环、`MetalSurface` 正常创建，见 `MIGRATION.md` §0.5.1。
- **M3 运行时** 2D 绘图/选择/变换/撤销已由 `UiE2E` 在真实窗口环境验收。
- `Apr::IViewportServices` 已收敛为三个就绪查询；`ICadViewport::bindServices` 链因无读者删除。
- `AprilWorkbench` 只保存 `IViewportFactory` / `ICadViewport` 两个 port；组合根与 adapter 由 `ModuleParts.wiring` 持有；不返回 raw 旧视口。
- **M4** 菜单转换、目录登记与外置 profile 同步已完成（unknown-command 警告为 0）；菜单/工具栏/面板/快捷键同一命令路径已由 `UiE2E` 验证；生产命令出口已改为 `OperationCommandSink`，不再依赖 `UiWorkbench`.
- **M5** 数据化已做：`ui.json` 可选 `brand`（产品名/组织/图标/默认皮肤/默认语言/关于框字段）、
  外置 `styles/` 与 `translations/` 叠加、相对资源按 profile 目录解析、`UiDeployProfile` 一并部署；
  六套主题由 `ThemeCatalog` + 薄差异 QSS 提供。旧生产路径的品牌硬编码随 M6 移出。
- **M6** 已切：`April`→`UiShell/main` + `AprilShellStartup`；旧 UI 生产路径已移除；
  当前树未保留 `Main/Src/UI/Test/LegacyUI/`.
  `UiFeatureGate` 生产头在 `UI/Services/`；
  部署由 `UiShell/CMakeLists.txt` 的 `AprilRuntimeDeploy ALL` 承接，
  安装树同时带上 `UiShell`/`UiApril` 动态库与 `profile/`。
- **M6 回归自动化**：中心视图刷新收敛到 `IShellRuntime::refreshCenterView()`，由 `OperationCommandSink`
  单一 owner 调用；状态栏 sink 经 `AprilWorkbench` → `ICadViewport::setPositionCallback()` 接线；
  左侧工具栏经客户层 `DrawToolSwitchRegistry` → `OperationBus` → 视口 `setActiveTool()`；
  14 语言 + 短码 alias + profile 命令单次分发均有断言。新增用例全部并入既有测试二进制，
  `ctest -R "UiTst|UiLayerCheck"` 保持全绿；2026-12-08 当前复验 **40/40**。
- `AprilUi`↔`AprilCore` 的边界仍由客户层 port/adapter 管理；旧 `Main::AppBootstrapper` 已删；`April` 仍可运行。
- `Engine` 子模块 WIP + GeometryContext 补丁未提交。

## 5.1 命令状态与右键统一（已并入提交；交互级验收仍待真实会话）

> 细节仍以 `UiShell/MIGRATION.md` 为准；本节只摘要。

- `CommandStatus` 增加 `bVisible`，`CommandTable::visibleWhen()` 与 enabled/checked 共用状态源；
  `CommandActions` 统一同步 text/icon/enabled/checked/visible，菜单、工具栏、右键、面板同一组 QAction。
- profile 顶层 `contextMenus` 与 `menus` 共用节点语法和未知命令过滤；`MenuController` 复用命令动作池建右键菜单。
- 通用右键入口 `IShellHost::showContextMenu()` / `IShellRuntime::createContextMenu()`（带默认实现，兼容旧宿主）；
  生产 `SceneTreePanel` 经 `setContextMenuHandler()` 只上报坐标，April `PanelFactory` 绑定到 `"sceneTree"` 上下文。
- 内置语言 / 皮肤动作优先复用共享命令，未登记时保留旧直连回退。
- 新增 `AA::IRuntimeBinding` + `CustomerModule::runtimeBinding`：AppBootstrap 创建运行时后显式回绑，
  `OperationCommandSink` 不再查全局运行时；`ActiveRuntime.h` 已删除；公开布局变化使 `kUiApiVersion` 升至 4。
- 属性面板经客户层 `Apr::IPropertyPanelServices` 注入算法产物（`PropertyModel` + 编辑目标），
  场景树只上报选中 id；面板不再自建数据。2D/3D 由 `CompositionRootAdapter::setThreeD` 切换：
  3D 走 `EntityPropertyEditSession3D` + `SelectionService3D`，场景树走 `SceneTreeBuilder3D`。
- 左侧工具栏 Pan/Select 高亮改由共享 QAction 勾选态驱动，不再在控件上复制本地状态。
- 清理 `AprilWorkbench` 中无调用方的 getter 与 `ShellServices` 镜像，中央视图只保留 ports 接线；
  删除重复的 `Apr::CadServices` 接口、`AA::ActiveRuntime` 全局与已无调用方的 `UiLayoutService`。
- 新增断言并入 `UiTstCommandTable` / `UiTstAssemblyPlanner` / `UiTstInteraction`，不新增测试二进制。
- WIP 阻塞解除后已跑 baseline（25/25 + AprilShell 冒烟）、打包冒烟（PASSED）与全量 ctest；
  全量 ctest 的 9 个失败均在未改动的 CAM / SY / Raster / ProcessingJob 路径，与 M6 无关。
- 2026-12-01 真实窗口环境复跑完整 baseline（28/28 + `UiE2E` + 全目标构建 + 真实窗口冒烟）通过，见 `UiShell/MIGRATION.md` §0.5.1。
- 2026-12-08 当前复验：**40/40 + `UiE2E` + `AprilShell` smoke**；`Engine2DTests` **1535 passed + 1 skipped**。

## 6. `UiShell` 之外的旧文档

`UI分层与职责边界.md`、`UI-Engine解耦迁移方案.md`、`UI定制.md`、`耦合性分析.md`、`DLL制作标准与现状.md`、`白标与多客户插件化方案.md`
描述 `Main/Src/UI` + `UI/2D/3D/Common` 的旧实现现状。**`April` 生产入口已切到 `UiShell`；
旧 UI 生产路径已移除，当前树未保留 `Main/Src/UI/Test/LegacyUI/`; `UiShell` core 仍不耦合 `Main`.**
