# UI 交互流程

> 状态说明（2026-12-21）　状态：现行（流程骨架保留，旧入口已定向标注）　维护：架构组
>
> **2026-12-21 现状**：旧 `Workbench2D/3D`、`UiStateBridge2D`、`UiWorkbench`、`WorkbenchWindow`、`UiConfigLoader`、
> `UiLayoutBuilder`、`UiPanelRegistry` 已移除。现行入口为 `UiShell/main` + `AppBootstrap` + `ProfilePipeline` +
> `MenuController` + 客户 `AprilWorkbench`/面板工厂；命令状态经 `CadUi::CommandStateBridge`；视口输入经
> `UiCad/src/UI/Render/ViewportInputRouter` / `RenderViewport2D` / `UiViewport3D`。下文旧类名/旧路径按此映射理解。


> **文档定位**：本文是「2D / 3D 界面加载、交互、切换」的总索引与流程图集合。
> 当你需要排查「界面为什么没加载」「2D 切 3D 发生了什么」「用户点一下按钮走哪条链路」时，
> 先翻到最后一节【问题 → 看哪张图】，再到对应章节比对流程图。
>
> **核心约定（贯穿全文）**：所有 UI 入口（菜单 / 工具栏 / 右键 / 快捷键 / Gizmo / 面板）最终都汇合到
> `CommandCatalog / CommandCatalog3D → OperationBus::run(OperationId)`，UI 层只负责「入口、交互、状态同步」，不承载业务真相。
>
> 相关细节文档：`UI定制.md`、`命令与状态流.md`、`顶部工具栏架构定义.md`、`左侧工具栏架构定义.md`、`右侧工具栏架构定义.md`、`状态栏架构定义.md`、`属性面板架构定义.md`、`场景树架构定义.md`。
>
> 菜单没有独立文档：菜单由配置驱动构建，入口是 `Main/Src/UI/Workbench/WorkbenchMenuManager`，
> 点击后经同目录的 `MenuDispatcher` 转成 `OperationId`，再交给 `OperationBus`。

---

## 0. 一图总览（先建立心智模型）

```mermaid
flowchart TB
    subgraph 启动期["① 软件启动 / 加载期"]
        App["ApplicationCompositionRoot<br/>注册 OperationBus 操作 + 工具"]
        WB["WorkbenchWindow 创建"]
        Load["UiConfigurationManager<br/>加载 configs/&lt;clientId&gt;.json<br/>(继承 base.json)"]
        App --> WB --> Load
    end

    subgraph 装配期["② 工作台装配期（以 2D 为例）"]
        Attach["Workbench2D::attachToWindow()"]
        Menu["WorkbenchMenuManager<br/>buildMenus() 菜单栏"]
        Top["TopToolBar 顶部工具栏"]
        Left["DrawToolBarWidget 左侧绘图栏<br/>（中枢工具 QAction 的展示壳）"]
        Right["RightToolBar 右侧栏"]
        Status["mountStatusBar(StatusBar)"]
        Docks["buildDockAreasFromConfig()<br/>场景树 Dock + 属性面板 Dock"]
        Attach --> Menu --> Top --> Left --> Right --> Status --> Docks
    end

    subgraph 运行期["③ 运行期（用户交互）"]
        Click["用户点击 / 鼠标 / 键盘"]
        Dispatch["统一分发链<br/>OperationBus::run(OperationId)"]
        Biz["业务服务 / 场景 / 文档 / 渲染"]
        Sync["状态回流<br/>状态栏 / 面板 / 视口刷新"]
        Click --> Dispatch --> Biz --> Sync
        Sync -.反馈.-> Click
    end

    Load --> Attach
    切换["View → Switch to 3D/2D<br/>触发工作台切换"] -.重新走装配期.-> Attach
```

**如何使用本文**：
- 想看「启动时菜单/工具栏怎么来的」→ 第 1、2、3、4 节
- 想看「用户点一下走哪条路」→ 第 2.2、3.2、3.3、5.2 节
- 想看「2D 切 3D 发生什么」→ 第 6 节
- 想看「所有入口最终怎么汇合」→ 第 7 节

---

## 1. 软件启动 → 界面加载总流程

> 描述从进程启动到主界面（菜单栏 / 工具栏 / 状态栏 / 面板）全部就绪的完整链路。

```mermaid
sequenceDiagram
    participant Main as main()
    participant Root as ApplicationCompositionRoot
    participant Win as WorkbenchWindow
    participant Cfg as UiConfigurationManager
    participant WB2D as Workbench2D
    participant Mgr as WorkbenchMenuManager
    participant Lay as WorkbenchLayoutManager
    participant SV as 各业务服务

    Main->>Root: 构造组合根
    Root->>Root: OperationBus 注册所有 OperationId<br/>(Core/File/Pending 注册表)
    Root->>Root: ToolInitializer::registerAllTools()
    Root->>Win: 创建主窗口
    Win->>Cfg: applyConfiguration(/configs/&lt;clientId&gt;.json)
    Cfg->>Cfg: 解析 + 继承合并（extends base）
    Cfg-->>Win: UiConfigData（menus/toolBars/docks/shortcuts）
    Win->>WB2D: attachToWindow()（默认 2D 工作台）
    WB2D->>Mgr: buildMenus()（配置驱动）
    WB2D->>Win: 挂载 TopToolBar / LeftToolBar / RightToolBar
    WB2D->>Win: mountStatusBar(StatusBar)
    WB2D->>Lay: buildDockAreasFromConfig()
    Lay->>SV: 注册面板工厂 UiPanelRegistry
    Lay->>Win: 创建 SceneTreePanel / PropertiesPanel Dock
    Win-->>Main: 主界面就绪，进入事件循环
```

**关键点**
1. 菜单「顺序 / 分组 / 文案」全部来自 JSON 配置，代码不重建菜单树。
2. 配置驱动是**唯一**路径：菜单 / 工具栏 / Dock / 状态栏 / 右键菜单全部由 JSON 生成，
   硬编码 Dock 骨架与 `APR_ENABLE_CONFIG_DRIVEN_UI` 宏已删除。
3. 客户 ID 由 `UiClientContext` **运行时**解析
   （override > `APR_CLIENT_ID` 环境变量 > `QSettings Client/Id` > `april`），
   换客户不需要重新编译，一份二进制服务全部客户。
4. JSON 里带 `feature` 的项会先过 `UiFeatureGate`（注册码 `features` 授权），
   未授权项**不创建**。

---

## 2. 菜单栏：加载与点击

### 2.1 菜单加载流程（配置驱动为主路径）

```mermaid
flowchart TD
    Start["应用启动 / 工作台切换"] --> Build["WorkbenchMenuManager::buildMenus()"]
    Build --> Rebuild["rebuildMenusFromConfig()"]
    Rebuild --> Resolve["确定 clientId<br/>（UiClientContext 运行时解析，缺省 april）"]
    Resolve --> Apply["UiConfigurationManager::shared()<br/>加载 :/configs/&lt;clientId&gt;.json"]
    Apply --> Inherit{"配置声明 extends ?"}
    Inherit -- "是（如 april → base）" --> Parent["递归先加载父配置 base.json"]
    Parent --> Merge["按 id 合并：子覆盖父同名，新 id 追加"]
    Inherit -- "否" --> Direct["直接使用当前配置"]
    Merge --> Filter["filterMenusForWorkbench()<br/>按『当前工作台 + 命令是否注册』双重过滤"]
    Direct --> Filter
    Filter --> Layout["UiLayoutBuilder::buildMenus()<br/>按配置顺序创建 QMenu / QAction"]
    Layout --> Bind["UiLayoutBuilder::bindAction()<br/>设置文本/图标/快捷键/commandId"]
    Bind --> Check{"命令已注册？<br/>isCommandRegistered()"}
    Check -- "已注册" --> Enable["启用并连接<br/>triggered → MenuDispatcher::dispatch"]
    Check -- "未注册" --> Disable["保留菜单项（禁用态）并提示<br/>命令可用后自动点亮"]
    Enable --> Done["菜单栏呈现"]
    Disable --> Done
```

**关键点**
- 配置驱动是唯一路径。连 `april.json` 都加载失败时只打一条 `APR_ERRORF`
  并**不建任何菜单**；原来的 `buildLegacyMenus()` 静态兜底已于 2026-08-26 删除。
- 命令未注册的菜单项仍保留在菜单上（禁用态），避免结构与文档漂移。
- 带 `feature` 且未授权的项**不创建**（与「禁用态」不同）。
- 顶层菜单顺序固定：`File → Edit → View → Draw → Algorithm → Laser → Vision → Help`。


### 2.2 菜单点击逻辑（用户点击 → 执行）

```mermaid
flowchart LR
    Click["用户点击菜单项"] --> Trigger["QAction::triggered"]
    Trigger --> Log["记录日志<br/>[Menu] trigger text=... command=..."]
    Trigger --> Dispatch["MenuDispatcher::dispatch(commandId)"]
    Dispatch --> Switch{"窗口级命令？<br/>view.switch_to_* / theme.* / language.* / help.about"}
    Switch -- "是" --> WB["主窗口直接处理<br/>（见第 6 节工作台切换）"]
    Switch -- "否" --> HasWB{"存在当前工作台 ?"}
    HasWB -- "是" --> WB2["workbench->dispatchCommand(commandId)"]
    HasWB -- "否" --> Warn["APR_WARNF 告警，命令不执行"]
    WB2 --> Catalog["2D: CommandCatalog / 3D: CommandCatalog3D<br/>commandId → OperationId"]
    Catalog --> Enrich["OperationRouting::enrichParams<br/>补 angle / mode / unit 等参数"]
    Enrich --> Run["OperationBus::run(OperationId, params, source)"]
```

> 「无工作台时退回 `OperationBus::run(opId)`」的旁路已随 `dispatchCommandSafely`
> 一起删除：它绕过 `enrichParams`，会丢掉旋转 angle / 对齐 mode / 单位 unit。


---

## 3. 工具栏：加载与点击

> 三套工具栏分工：**顶部**=全局高频入口；**左侧**=绘图/创建型入口；**右侧**=辅助/上下文入口。三者都与菜单同源（`CommandCatalog`）。

### 3.1 工具栏加载流程

```mermaid
flowchart TD
    Attach["工作台 attachToWindow()"] --> Top["创建 TopToolBar<br/>视图/文件/模式/加工快捷"]
    Attach --> Hub["配置 CommandActionHub<br/>rebuildAllActions() 建好全部 QAction"]
    Attach --> Right["创建 RightToolBar<br/>上下文辅助入口"]
    Top --> Bind["UiLayoutBuilder 从 CommandCatalog<br/>填充 action（与菜单同源）"]
    Hub --> Left["创建 DrawToolBarWidget（左侧绘图面板）<br/>setToolActions(中枢的工具 QAction)"]
    Right --> Bind
    Left --> Install["UiStateBridge2D::install()<br/>attachToWindow 末尾集中挂载触发源"]
    Bind --> Install
    Install --> Sync["工具栏按钮启用态<br/>随 选择集 + 锁定态（图层锁/图元锁）<br/>+ 剪贴板 + 撤销栈 + 工具状态 同步"]
```

按钮启用态不是各处自行判断，而是单点驱动：五路状态变化 → `Workbench2D::refreshCommandUiState()` → 命令 UI 快照 → `Cmd::satisfy()`。完整链路见 `命令与状态流.md` 6.3。

> 左侧绘图面板不走 JSON 布局，而是 C++ 面板 + 中枢 QAction：`Workbench2D::buildDrawToolActions()`
> 按命令目录顺序 + `CommandSurface2D::LeftToolbar` 过滤取 `CommandActionHub::toolAction()`，
> 交给 `DrawToolBarWidget::setToolActions()`。**必须在 `rebuildAllActions()` 之后创建** ——
> 面板只是中枢 QAction 的壳，早于它创建就一个按钮都拿不到。面板挂在左侧 `QToolBar`
> （objectName `DrawToolBar`）或 Dock 上，由 `PanelHostStyle` 决定，启动时打
> `[Workbench2D] Draw tool panel built: tools=18 host=ToolBar`。


### 3.2 顶部 / 右侧工具栏点击（命令型，一步到位）

```mermaid
flowchart LR
    Click["点击 Top/Right 按钮"] --> ID["Command ID"]
    ID --> Dispatch["OperationBus::run(OperationId)<br/>/ MenuDispatcher::dispatch"]
    Dispatch --> Exec["视图 / 文档 / 工艺服务执行"]
    Exec --> Refresh["状态栏 + 视口刷新"]
```

> 顶部工具栏按钮「只做一件事」：触发一个命令；不直连几何内核、不直改文档、不直操渲染（见 `顶部工具栏架构定义.md`）。

按钮**构建期**还有一段解析链（与上面的触发期链路区分）：

```mermaid
flowchart LR
    Ctx["ToolBarContext 注册的 actionId<br/>如 edit.align_left"] --> Resolve["CommandCatalog::menuIdForCommandId()"]
    Resolve --> Hub["TopToolBar::resolveHubAction()<br/>取 Hub 托管的同一个 QAction"]
    Resolve -.解析落空.-> Fallback["createUnmanagedAction()<br/>占位项禁用 / 其余打告警"]
```

复用 Hub 的 QAction 是启用态联动的前提。一旦走到 `createUnmanagedAction()`，该按钮的 `enabled` 就固定为配置里的静态值，不再随选择/锁定变化 —— 这正是 6 个对齐按钮曾长期失效的机制。

### 3.3 左侧工具栏点击（绘图工具型，进入交互式流程）

> 左侧绘图按钮走 **ToolManager + ITool** 路径（区别于普通命令），会激活工具并接管视口鼠标输入。
> 按钮本身只是中枢 QAction 的壳（`QToolButton::setDefaultAction`），点击即 trigger 该 QAction，
> 与菜单 / 右键菜单共用同一条派发链。

```mermaid
flowchart TD
    Click["点击左侧绘图按钮<br/>（QToolButton，defaultAction = 中枢工具 QAction）"] --> Trig["QAction::triggered<br/>source = LeftToolbar（读按钮的 operationSource 属性）"]
    Trig --> Run["OperationBus::run(Tool_XXX, {}, source)"]
    Run --> Lambda["LambdaOperation<br/>(registerPendingToolOperations 注册)"]
    Lambda --> SetTool["ToolManager::setActiveTool(toolName)"]
    SetTool --> Viewport["视口进入工具捕获模式"]
    Viewport --> Press["鼠标 Press → ITool::onMousePress"]
    Press --> Move["鼠标 Move → onMouseMove（预览）"]
    Move --> Release["鼠标 Release → onMouseRelease"]
    Release --> Emit["emitEntity()<br/>→ SceneEditService::addEntityFromPointer()"]
    Emit --> Scene["SceneManager 落库 + 渲染刷新"]
    Scene --> State["ToolContext / 命令阶段流转"]
    State --> Idle["完成 → 回到 Idle<br/>（或保持工具继续画）"]
    Idle -.活动工具变化.-> Back["RenderViewport2D::activeToolChanged<br/>→ CommandActionHub::setActiveToolAction()<br/>→ QActionGroup 单点维护勾选高亮"]
```

> 勾选高亮的坑：`setActiveToolAction()` 内**不能**用 `QSignalBlocker`。`QActionGroup` 的互斥依赖
> `QAction::changed`，屏蔽信号会让上一个按钮保持高亮，出现两个按钮同时亮；`setChecked()` 本身
> 不发 `triggered`，不会回环派发。


**鼠标事件优先级**（`RenderViewport2D::mousePressEvent`）：
1. 中键 → 平移
2. 左键 + 平移模式 → 平移
3. **左键 + ToolManager 活动工具 → 转发到 ITool（当前实际路径）**
4. 左键 + Selector → 选择

> 注：历史文档中的 `IInteractionDispatcher` 命令转发层已删除（整层空转、零生产调用）。

---

## 4. 状态栏（2D / 3D）挂载与刷新

> 状态栏是「反馈面」不是「入口」：订阅状态中心，不推导业务。2D / 3D 各自拥有独立状态栏类，切换时由 Workbench 负责创建/销毁。

> **现状更正（2026-12）**：UiShell / April 客户路径下 2D 与 3D **共用同一个 `StatusBar` 实例**
> （`ui.json` 的 `status` 面板对两个 workbench 都可见），不再各建一个类。坐标因此分成两条
> 并列回调：2D 走 `PositionCallback(x, y)`，3D 走 `Position3DCallback(x, y, z, valid)`，
> 由 `Viewport3DAdapter` 二选一转发。取值规则与完整数据链见
> 《状态栏架构定义.md》§11.7。下面的流程图描述的是旧 Workbench2D/3D 路径，仅供理解历史分层。

### 4.1 状态栏挂载 / 卸载流程

```mermaid
flowchart TD
    A2["Workbench2D::attachToWindow()"] --> B2["创建 StatusBar 实例"]
    B2 --> M2["window.mountStatusBar(statusBar2D)"]
    M2 --> C2["连接 viewport positionCallback<br/>→ statusBar2D->setPositionText()"]

    A3["Workbench3D::attachToWindow()"] --> B3["创建 StatusBar3D 实例"]
    B3 --> M3["window.mountStatusBar(statusBar3D)"]
    M3 --> C3["连接 renderWidget sigCursorWorldPosition<br/>→ setPositionText()<br/>连接 sigSelectionChanged → setSelectionInfo()"]

    Clear["clearWorkbenchContent()（切换前）"] --> U["window.unmountStatusBar()<br/>移除旧 widget，不 delete"]
    U --> Keep["保留 workbenchLabel / busyLabel（框架级，稳定）"]
```

### 4.2 状态回流（文档 / 视口 → 状态栏）

```mermaid
flowchart LR
    Evt["鼠标移动 / 选择变化 / 工具切换<br/>命令开始结束 / 文件加载 / 设备状态"] --> Center["状态中心 / 文档信号"]
    Center --> Bar["StatusBar 刷新"]
    Bar --> Show["命令提示 / 坐标 / 选择数<br/>加工状态 / 系统消息"]
```

---

## 5. 停靠面板（场景树 / 属性面板）加载与交互

> 面板通过 `UiPanelRegistry` 工厂创建，可定制 / 可缺失，不影响算法层与数据层。

### 5.1 面板加载流程

```mermaid
flowchart TD
    Dock["buildDockAreasFromConfig()"] --> Reg["UiPanelRegistry::registerPanel()<br/>SceneTreePanel / PropertiesPanel 工厂"]
    Reg --> Build["UiLayoutBuilder::buildDocks(docks)"]
    Build --> Widget["创建 Dock Widget 并挂到窗口"]
    Widget --> Data["面板消费纯数据模型<br/>(SceneTreeModel / PropertyModel)"]
    Data --> Signal["面板发出选择/可见性/重命名信号<br/>业务逻辑不感知 UI"]
```

> 未注册的 `widgetType` 会降级为占位 `QWidget` 并 `APR_WARNF` 告警（不会崩）。

### 5.2 属性面板编辑交互（用户改属性 → 入撤销栈）

```mermaid
flowchart TD
    Sel["选中图元（视口/操作）"] --> Bind["Workbench2D::refreshPropertiesPanel()<br/>解析选中 id → 创建编辑会话"]
    Bind --> Model["EntityPropertyModel2D::build() → PropertyModel"]
    Model --> Render["PropertiesPanelWidget 渲染"]
    Render --> Edit["用户双击值列内联编辑"]
    Edit --> Target["IPropertyEditTarget::editValue/editPointAt"]
    Target --> Snap["SceneEditService::captureSnapshots（修改前）"]
    Snap --> Set["IPropertyProvider setter 修改图元"]
    Set --> Push["pushExecutedChange 入撤销栈<br/>（场景当前即修改后态）"]
    Push --> Rebuild["sigPropertyEdited → 重建模型刷新面板"]
```

**刷新触发时机**：视口选择变化 / 撤销重做栈变化 / 导入完成 / 属性被编辑后。
**指针安全**：编辑会话只保存图元 **id**，每次按 id 重新解析，避免撤销后悬空指针。

---

## 6. 2D ⇄ 3D 工作台切换流程

> 切换工作台时，**整组 UI 重新装配**：菜单重建、工具栏重建、状态栏替换、面板替换。目标是只更新内容、不残留旧工作台来源标记。

```mermaid
flowchart TD
    Trigger["用户点击 View → Switch to 3D / 2D"] --> Dispatch["MenuDispatcher 识别<br/>view.switch_to_3d / view.switch_to_2d"]
    Dispatch --> TW["WorkbenchWindow::triggerWorkbench(目标)"]
    TW --> Clear["clearWorkbenchContent()"]
    Clear --> UnmountSB["unmountStatusBar()（移除旧状态栏 widget）"]
    Clear --> UnmountDock["卸载旧 Dock / 面板"]
    Clear --> ClearMenu["清理旧工作台菜单/工具栏/面板来源标记"]
    Clear --> Attach["目标 Workbench::attachToWindow()"]
    Attach --> BMenu["重建菜单（filterMenusForWorkbench 按新工作台过滤）"]
    Attach --> BTool["重建 Top/Left/Right 工具栏"]
    Attach --> BSB["mountStatusBar(新状态栏)"]
    Attach --> BDock["重建场景树 / 属性面板 Dock"]
    BDock --> Ready["新工作台就绪，进入事件循环"]
```

**切换一致性要求**
- 顶层分类不变：`File / Edit / View / Draw / Algorithm / Laser / Vision / Help`
- 构建方式一致（`UiLayoutBuilder`）、图标策略一致（自动从 `CommandCatalog` 读取）、日志策略一致
- 命令执行链一致（`OperationBus`）
- 差异只体现在：命令目录不同、工作台可见性不同、部分菜单项不同

---

## 7. 统一命令分发链（所有入口的汇合点）

> 无论用户从哪个 UI 表面发起操作，最终都汇合到同一条链。排查「点了没反应」时，从汇合点往下追。

```mermaid
flowchart TD
    subgraph 入口["UI 入口（同源 commandId）"]
        M["菜单 Menu"]
        T["工具栏 Toolbar<br/>(Top/Left/Right)"]
        C["右键 ContextMenu"]
        S["快捷键 Shortcut"]
        G["Gizmo(3D)"]
        P["面板/对话框 Dialog"]
    end

    M --> D["MenuDispatcher / 各来源 dispatch"]
    T --> D
    C --> D
    S --> D
    G --> D
    P --> D

    D --> Cat["CommandCatalog(2D) / CommandCatalog3D(3D)<br/>commandId → OperationId"]
    Cat --> Bus["OperationBus::run(OperationId, params, source)"]
    Bus --> Reg{"操作已注册？"}
    Reg -- "否" --> Warn["APR_WARNF 告警，命令不执行"]
    Reg -- "是" --> Exec["LambdaOperation / ParamLambdaOperation<br/>调用捕获的业务服务"]
    Exec --> Phase["canExecute → execute<br/>preview → commit → cancel"]
    Phase --> Undo["SceneEditService 入撤销栈"]
    Undo --> Refresh["刷新视图 + 状态栏 + 面板"]
```

**命令来源枚举**（`Cmd::OperationSource`）：`Menu / ContextMenu / TopToolbar / LeftToolbar / RightToolbar / Toolbar / Shortcut / Keyboard / Gizmo / DrawTool / Dialog / Plugin / Script`。

**边界检查清单**
- [ ] 命令是否注册到 `OperationBus`？
- [ ] 是否经 `CommandCatalog` 映射到 `OperationId`？
- [ ] 图元修改是否走 `SceneEditService`（2D）/ `SceneEditService3D`（3D）单一入口（否则绕过撤销栈）？
- [ ] 是否记录统一日志？

---

## 8. 问题 → 看哪张图（快速定位索引）

| 现象 / 问题 | 优先看 | 章节 |
|---|---|---|
| 启动时界面（菜单/工具栏/面板）怎么来的 | 启动总流程 | 第 1 节 |
| 菜单顺序不对 / 某菜单项缺失 / 客户定制菜单 | 菜单加载流程 | 第 2.1 节 |
| 点了菜单没反应 / 走哪条执行链 | 菜单点击逻辑 | 第 2.2 节 |
| 顶部/右侧按钮点了没生效 | 工具栏点击（命令型） | 第 3.2 节 |
| 点左侧绘图按钮后鼠标画不出图元 | 左侧工具栏（ToolManager 路径） | 第 3.3 节 |
| 状态栏不显示坐标 / 选择数 | 状态栏挂载与回流 | 第 4 节 |
| 场景树 / 属性面板没出现 / 定制面板 | 面板加载流程 | 第 5.1 节 |
| 改属性没入撤销栈 / 撤销后异常 | 属性面板编辑交互 | 第 5.2 节 |
| 2D 切 3D 残留旧菜单 / 面板 / 状态栏 | 工作台切换流程 | 第 6 节 |
| 任何入口点了之后的统一去向 | 统一命令分发链 | 第 7 节 |
| 换客户的 UI 怎么配 | `UI定制.md` + 第 1 节 clientId 说明 | 第 1 节 |

---

## 9. 相关文件速查

| 关注点 | 文件 |
|---|---|
| 菜单管理 / 重建 / 工作台切换 | `Main/Src/UI/Workbench/WorkbenchMenuManager.cpp` |
| 菜单/工具栏/Dock/快捷键构建 | `Main/Src/UI/ClientConfig/UiLayoutBuilder.cpp` |
| 客户配置加载与回退 | `Main/Src/UI/ClientConfig/UiConfigurationManager.cpp` |
| 客户配置 JSON | `Main/Src/UI/ClientConfig/configs/{base,april,client_a}.json` |
| 2D 命令目录 | `UI/2D/Src/Operation/CommandCatalog.cpp` |
| 3D 命令目录 | `UI/3D/Src/Operation/CommandCatalog3D.cpp` |
| 统一命令调度 | `UI/2D/Include/UI2D/Operation/OperationBus.h` |
| 工具注册 / 映射 | `ApplicationCompositionRoot.cpp`、`ToolInitializer::registerAllTools()` |
| 2D 状态栏 | `UI/2D`（StatusBar） |
| 3D 状态栏 | `UI/3D`（StatusBar3D） |
| 属性面板（UI/算法/数据三层） | `Main/Src/UI/Widgets/UiPropertiesPanel`、`UI2D/Service/EntityPropertyModel2D`、`UI/Dlg/PropertyModel.h` |
| 面板注册表 | `Main/Src/UI/ClientConfig/UiPanelRegistry.cpp` |

---

## 10. 菜单定制加载与交互流程

> 本章聚焦"菜单可定制"这一能力：客户配置如何变成菜单、2D/3D 如何只显示各自格式、
> 定制菜单点击后如何执行，以及新增一个客户定制的完整流程。

### 10.1 定制菜单加载链路（配置 → 数据模型 → Qt 菜单）

```mermaid
flowchart TD
    Json["configs/&lt;clientId&gt;.json<br/>（继承 base.json）"] --> Load["UiConfigLoader::load()<br/>JSON → UiClientConfigBase 数据模型"]
    Load --> Validate["配置校验<br/>语法 / Schema / 命令 ID 注册检查"]
    Validate -- "失败" --> Fallback["回退默认配置（april）<br/>并记录警告"]
    Validate -- "成功" --> Manager["UiConfigurationManager::applyConfiguration()<br/>持有当前生效配置"]
    Manager --> Workbench["WorkbenchMenuManager::rebuildMenusFromConfig()"]
    Workbench --> Filter["filterMenusForWorkbench()<br/>按 workbenches 字段过滤 2D/3D"]
    Filter --> Builder["UiLayoutBuilder::buildMenus()<br/>数据模型 → QMenu/QAction 树"]
    Builder --> Bind["bindAction()<br/>文本/图标/快捷键/commandId"]
    Bind --> Check{"命令已注册？"}
    Check -- "是" --> Enable["启用 + 连接 triggered"]
    Check -- "否" --> Disable["禁用态保留（命令可用后自动点亮）"]
```

**数据模型核心字段**（`UiClientConfigBase`）

| 字段 | 含义 | 示例 |
|------|------|------|
| `type` | 节点类型 | `menu` / `submenu` / `action` / `separator` |
| `id` | 节点唯一 ID | `file.import_dxf` |
| `label` | 显示文本 | `DXF...` |
| `command` | 绑定的命令 ID | `file.import_dxf` |
| `icon` | 图标资源路径 | `:/ui/common/Icons/File/import.svg` |
| `tooltip` | 悬停提示（与 `label` 同一翻译链路，`WorkbenchMenuManager` 上下文） | `Import DXF` |
| `workbenches` | 可见工作台 | `["2D"]` / `["2D","3D"]` |
| `items` | 子节点（submenu） | `[...]` |

### 10.2 工作台过滤与格式隔离（2D/3D 各自格式）

菜单树中每个节点都带 `workbenches` 字段，`filterMenusForWorkbench()` 在构建时按当前工作台裁剪：

```
2D 工作台可见：  workbenches 含 "2D" 的节点
3D 工作台可见：  workbenches 含 "3D" 的节点
```

**File ▸ Import / Export 的格式隔离规则**（本次定制落地）：

| 菜单项 | 2D 工作台 | 3D 工作台 |
|--------|-----------|-----------|
| Open | 仅 `.apr` | 仅 `.apr3d` / `.apr3d` |
| Import ▸ All Supported... | 2D 全部支持格式集合 | 3D 全部支持格式集合 |
| Import ▸ 具体格式 | DXF / PLT / SVG / PDF / AI / UG / Image / STEP | OBJ / STL / STEP |
| Export ▸ 具体格式 | DXF / SVG / PLT / BMP / PNG | OBJ / STL / STEP |

> 原则：**Open 只打开本工作台保存的文档格式；Import/Export 只暴露本工作台支持的格式**。
> "All Supported..." 只是各格式项的集合入口，按扩展名自动路由到对应导入器。

### 10.3 定制菜单的交互执行链

定制菜单项点击后与标准菜单完全同源，走统一命令分发链（第 7 节）：

```mermaid
flowchart LR
    Click["点击定制菜单项"] --> Trigger["QAction::triggered"]
    Trigger --> Dispatch["MenuDispatcher::dispatch(commandId)"]
    Dispatch --> WB["workbench->dispatchCommand(commandId)"]
    WB --> Catalog["CommandCatalog / CommandCatalog3D<br/>commandId → OperationId"]
    Catalog --> Bus["OperationBus::run(OperationId)"]
    Bus --> Handler["对应 Operation 处理器<br/>（FileOperationRegistry / FileOperations3D 等）"]
    Handler --> Dialog["QFileDialog 按格式过滤"]
    Handler --> Import["按扩展名路由到导入器<br/>（DXF→DxfParser / OBJ→ObjParser / STL→StlParser ...）"]
    Import --> Scene["SceneManager 落库 + 撤销栈 + 渲染刷新"]
```

**定制项新增时的三处对接**（缺一不可，否则菜单禁用或点击无效）：

| 对接点 | 文件 | 作用 |
|--------|------|------|
| ① 命令 ID → OperationId | `CommandCatalog.cpp`（2D）/ `CommandCatalog3D.cpp`（3D） | 菜单 commandId 可解析 |
| ② OperationId 枚举 | `UI/Common/Include/UI/Command/OperationId.h` | 统一操作 ID |
| ③ Operation 处理器 | `FileOperationRegistry.cpp`（2D）/ `FileOperations3D.cpp`（3D） | 真正执行业务 |

### 10.4 新增一个客户定制的完整流程

以"给客户 X 的 2D File 菜单去掉 PDF 导入、增加专属格式"为例：

```
第 1 步：创建 configs/client_x.json
        { "extends": "base",
          "menus": [ { "op": "remove", "id": "file.import_pdf" },
                     { "op": "insertAfter", "ref": "file.import_svg",
                       "items": [ { "type": "action", "id": "file.import_fbx",
                                    "label": "FBX...", "command": "file.import_fbx",
                                    "workbenches": ["2D"] } ] } ] }

第 2 步：若 FBX 是全新格式 → 三处对接
        ① CommandCatalog.cpp 加 { "file.import_fbx", OperationId::File_ImportFBX }
        ② OperationId.h 加 File_ImportFBX
        ③ FileOperationRegistry.cpp 注册 File_ImportFBX 处理器

第 3 步：把 client_x.json 加入 configs.qrc（新客户才需要）
        然后 cmake -S . -B build && cmake --build build --config Debug

第 4 步：运行时切到该客户（不需要重新编译换客户）
        $env:APR_CLIENT_ID = "client_x"; .\April.exe

第 5 步：CI 校验
        validate_configs.py（命令 ID 检查）+ 快照回归
```

**定制生效路径**：`client_x.json → UiConfigLoader → UiConfigurationManager → rebuildMenusFromConfig → UiLayoutBuilder → 菜单呈现`。
共享代码零改动，新增格式只需补三处对接点。

### 10.5 定制相关文件速查

| 关注点 | 文件 |
|---|---|
| 配置加载（JSON → 数据模型） | `Main/Src/UI/ClientConfig/UiConfigLoader.cpp` |
| 配置管理与回退 | `Main/Src/UI/ClientConfig/UiConfigurationManager.cpp` |
| 布局构建（模型 → Qt 菜单） | `Main/Src/UI/ClientConfig/UiLayoutBuilder.cpp` |
| 面板工厂注册 | `Main/Src/UI/ClientConfig/UiPanelRegistry.cpp` |
| 客户配置 JSON | `Main/Src/UI/ClientConfig/configs/{base,april,client_a}.json` |
| 2D 文件操作处理器 | `UiCad/src/Composition/FileOperationRegistry.cpp` |
| 3D 文件操作处理器 | `UI/3D/Src/Operation/FileOperations3D.cpp` |
| 2D 命令目录 | `UI/2D/Src/Operation/CommandCatalog.cpp` |
| 3D 命令目录 | `UI/3D/Src/Operation/CommandCatalog3D.cpp` |
| 统一操作 ID | `UI/Common/Include/UI/Command/OperationId.h` |
