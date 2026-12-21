# AprilX 定制端（QML 界面）

AprilX 是与 `customers/April` 并列的第二个 UiShell 客户：同一个宿主（UiShell）、
同一套命令契约、同一份 CAD 能力路线，区别只在界面实现技术——

| | April（现有） | AprilX（本目录） |
|---|---|---|
| 界面技术 | C++ Widgets 面板 | **QML 面板**（中心标签条/视口占位也是 QML） |
| 中心视图 | 单视口，2D/3D 全局切换、重建控件 | **多文档**：每文档独立视口槽，2D/3D 按文档切换 |
| 命令出口 | `OperationCommandSink` → UiCad `ICommandExecutor` | `AprilXCommandSink` → 文档管理器 / 激光控制器 / UiCad 端口 |
| 链接能力库 | UiCad（领域/应用依赖由 UiCad 传递提供） | 默认链接 UiCad 取同一套服务（`APRILX_WITH_CAD_APPLICATION=ON`），关闭时回退占位模式 |

切换定制端：配置时 `-DUI_CUSTOMER=AprilX`（默认仍是 April，不选不影响现有生产构建）。
产物为 `AprilX` EXE + `UiAprilX`/`UiShell` DLL，与 April 同一部署路径。

## 现在回答你的问题：软件现在可以做定制端开发了吗？

可以，而且框架已经预留好了：`UiShell/CMakeLists.txt` 只按 `UI_CUSTOMER` 选择
`customers/<名字>/` 一个目录建库，宿主 (`UiShell/main`)、面板装配、菜单、主题/语言
全部走通用契约（`UiShell/Contract/*`）。新增客户的最小步骤就是新增一个目录 +
实现 `AA::createCustomerModule()` + 一份 `ui.json`，宿主零改动。AprilX 就是活样例。

## 目录与分层（UI / 逻辑 / 算法分离）

```
AprilX/
├─ CustomerModule.cpp        组合根：唯一把具体类接到端口上的地方（DIP 落点）
├─ ui.json                   窗口装配（区域/面板/菜单），改界面布局不改代码
├─ model/                    文档模型（纯逻辑，无控件、无 QML、无外壳）
│   ├─ DocumentKind.h        2D/3D 枚举与字符串互转
│   ├─ DocumentSession       单文档状态（标题/维度/脏标志/工具/路径）
│   └─ DocumentManager       多文档集合 + DocumentListModel（QML 模型源）
├─ laser/                    加工状态机（纯逻辑）
│   ├─ LaserParams.h         参数值对象（功率/速度/遍数/焦点/气辅）
│   └─ LaserJobController    Idle→Running⇄Paused→Stopped / Error 锁存
├─ ports/                    窄端口（接口隔离）：每个端口只有一件事
│   ├─ IDocumentViewportFactory   为会话造/毁视口控件（占位面 / CadDocumentViewportFactory）
│   ├─ ILaserProcessPort          加工/预览/急停（Null 或 CadLaserProcessPort）
│   ├─ ICadCommandPort            edit/tool/view/file/algo/model 命令（Null / CadCommandPort）
│   ├─ ICommandSink               命令分发 + 是否登记
│   └─ Document* 别名壳            多文档核心已迁入 UiCad/src/MultiDoc，此处保留 using 兼容名
├─ composition/              CadComposition：借 Runtime.services() 经 UiCad 端口注入工厂/端口
├─ commands/                 命令目录（从 ui.json 登记）与路由分流
├─ bridge/                   AprilXBridge：QML 门面（BFF），见下
├─ panels/                   MultiDocCenterView：标签条 + 每文档视口堆叠
├─ qml/                      QmlPanelWidget/Factory：把 profile 的 props.qml 装进停靠区
└─ resources/qml/            全部面板界面（.qml）+ 主题/共享控件 + qrc
```

依赖方向（单向，禁止反向）：

```
resources/qml/*.qml ──► AprilXBridge ──► DocumentManager / LaserJobController / AA::ICommandInvoker
MultiDocCenterView  ──► DocumentManager 信号 + IDocumentViewportFactory
AprilXCommandSink   ──► DocumentManager / LaserJobController / ILaserProcessPort / ICadCommandPort / IShellRuntime
CustomerModule      ──► 全部具体类（只在此处 new 与注入）
```

QML 侧的“知道”被收窄到桥接一层：`aprilx.documents`（模型角色 docId/title/kind/dirty/active）、
`aprilx.active*`、`aprilx.laser.*`（控制器属性）、invokable 方法（new/close/activate/switch 小写命令分发）。
QML 不接触 DocumentSession 对象、不发信号给 C++ 内部类、不读文件——要扩属性先扩桥接（ISP）。

## 多文档与 2D/3D 设计

- **文档 = 会话**：每个文档有稳定 id 与独立的 kind（2D/3D）、标题、脏标志、活动工具、文件路径。
  标签页（`DocumentTabs.qml`）和左面板文档列表（`ScenePanel.qml`）是同一模型的两个视图，
  激活一个文档时另一个自动同步（都读模型的 active 角色）。
- **切换维度是文档级操作**：分段开关（顶部条/属性面板/占位面/视图菜单）统一发
  `view.switch_to_2d/3d`，命令出口只改该会话的 kind；中心视图监听到 kind 变化后
  **销毁旧视口、按新 kind 重建该文档的视口槽**，不影响其他文档，也不触发外壳级
  `refreshCenterView`。外壳的 workbench 过滤（菜单/面板可见性）随之按活动文档的 kind 同步。
- **关闭保护**：脏文档关闭时桥接置 `pendingCloseId`，左侧面板弹确认框，用户选 Discard 才真正关闭；
  关闭活动文档后自动激活邻位（后继优先），关完最后一个则中心区显示空态引导页。
- **中心视图渲染**：`CadDocumentViewportFactory` 为默认实现（`APRILX_WITH_CAD_APPLICATION=ON`），
  经 `services.multiDocument().createViewport()` 按会话 kind 建真实视口；未接 UiCad 时
  `PlaceholderViewportFactory` 回退占位面。标签、切换、关闭逻辑对两种实现一致。

## 界面布局（ui.json 驱动）

```
┌ TitleBar / MenuBar(原生菜单) ───────────────────────────────┐
│ TopToolBar(QML)：新建 | 2D/3D 分段 | 撤销重做 | 预览/启动    │
├──────┬──────────────┬──────────────────────┬────────────────┤
│ Draw │ ScenePanel   │ DocumentTabs (QML)   │ Inspector(QML) │
│ Tools│ 文档列表/场景 │ ┌──────────────────┐ │ 标题/维度/路径  │
│ (QML)│              │ │ 每文档视口槽      │ │ ────────────── │
│      │              │ │ (Phase2 渲染)     │ │ LaserPanel(QML)│
│      │              │ └──────────────────┘ │ 参数/启停/急停  │
├──────┴──────────────┴──────────────────────┴────────────────┤
│ StatusPanel(QML)：消息 | 光标XYZ | 工具 | 激光态 | 文档     │
└─────────────────────────────────────────────────────────────┘
```

原生菜单栏由外壳按 ui.json 构建（窗口框架层，不是面板）；停靠区与工具条全部是 QML 面板。
深/浅主题经 `msTheme` 上下文切换（`Theme.qml` 统一色板），语言切换经外壳
`setHostContext/retranslate` 回到面板宿主。

## 激光加工流（Phase 1 已实现的真实逻辑）

参数（功率/速度/遍数/焦点/气辅）在 `LaserParams` 里校验，控件改值经控制器钳位；
状态机迁移规则写在 `LaserJobController`，界面按钮可用性直接绑 `canStart/canPause/...`，
菜单命令与面板按钮共用同一命令 id（`laser.start_process` 等，与 April 菜单约定一致）。
急停语义独立于端口回执：先锁存 Error 态，必须手动「Clear Error」才回到 Ready。
Phase 1 端口是 `NullLaserProcessPort`：启动会进入 Error 并在状态栏说明“设备未连接”，
绝不假装已开始加工——Phase 2 的真实端口实现（CAM 编译 + Hardware）返回成功后，
同一状态机自然进入 Running，界面零改动。

## 原则对照（写代码时实际落在哪）

| 原则 | 落点 |
|---|---|
| 单一职责 | Manager 管文档集合、Controller 管激光状态、Sink 只管路由、Bridge 只管 QML 门面、工厂只管造控件 |
| 开闭原则 | 新面板 = ui.json 条目 + 一个 .qml；新视口/激光/CAD 实现 = 新端口实现类；新命令 = ui.json 节点 + sink 分流 |
| 里氏替换 | April/AprilX 在 `createCustomerModule` 契约下可互换；Null 端口与真实端口同契约可互换（且都诚实报告未连接） |
| 接口隔离 | 端口按消费者拆窄（视口工厂/激光/CAD 命令/命令出口互不感知），QML 只见桥接 |
| 依赖倒置 | Bridge/Sink/中心视图依赖抽象，`CustomerModule.cpp` 统一注入具体类 |
| 迪米特法则 | QML→Bridge→（模型/控制器）；中心视图→Manager 信号；无跨层直达对象 |
| 合成复用 | ModuleParts 组合各部件而非继承；共享按钮/滑杆/分区是 QML 组件合成；About 对话框复用 UiDialogs |

## Phase 2a 已落地（真实视口 + CAD 命令，`APRILX_WITH_CAD_APPLICATION=ON` 默认）

1. **真实渲染视口**：`CadDocumentViewportFactory` 按会话 kind 经 `services.multiDocument()`
   创建到对应多文档槽位；视图适配与 `DefaultViewportFactory`（RenderViewport2DAdapter/
   Viewport3DAdapter，连同 DrawnEntity/DeleteSelected/SceneCommand 应用器与
   ApplyingAlgorithmService）由 `UiCad/ports/` 统一持有，与 April 共用同一份实现。
   光标坐标与活动工具经回调回写桥接/会话。
   `CadComposition::buildAndWireCad` 借 `Runtime::build()` 产出的 `services()` 取能力并注入
   工厂/端口（组合根由 UiCad::Runtime 独占，客户不再构建 ApplicationCompositionRoot）。
   逐文档场景域的后续实现与验收边界见 Phase 2b 第 2 条；不能仅凭多标签界面认定真实桌面验收已经完成。
2. **CAD 命令与文件**：`CadCommandPort` 优先委托 `services.multiDocument().executeCommand()`
   分发（导入/导出分支与对话框兼容路径仍走端口）；与 April 共用 CommandCatalog 映射，
   `tool.*` 直达对应文档的视口适配器切换活动工具。桥接 `isCadConnected` 为真时菜单/工具栏的
   引擎命令自动解除置灰。
3. **启动策略**：复用共享 `ProductStartup` 启动三段（PostAppInit/AfterBootstrap 含许可闸门/Shutdown），
   与 April 相同入口。开发机跳过开关：`APRILX_SKIP_LICENSE_GATE=1`（默认关；AprilX 正式发布
   必须为本产品名签发许可证，April 的许可按应用名隔离不可复用）。
4. **两个实测坑（已修，勿回退）**：
   - 不做 QQuickWidget 预热：离屏预热控件（deleteLater 滞留）与真实 GL 视口上下文共存会启动崩溃；
     AprilX 的 QML 都在装配期创建，本不需要预热。
   - CAD 开启时强制 `QT_QUICK_BACKEND=software`（用户已设环境变量时尊重之）：
     默认 RHI 后端初始化后 RenderWidget 的 WGL 上下文建不起来（黑屏且无日志），
     opengl 后端同样不行；软件后端下 QML 面板（静态控件）与 GL 视口共存正常。
     代价是 QML 走 CPU 渲染，可接受。

## Phase 2b（进行中）

1. **场景树/属性绑定（已落地，最小可用）**：`ISceneBindingPort` 作为 QML 与引擎之间的窄端口，
   `CadSceneBindingPort` 薄适配到 `services.sceneBinding()`（多文档场景核心已迁入 `UiCad/src/MultiDoc`），
   经 `EntityPropertyEditSession2D/3D` 生成属性行，并支持点选、加选、显隐、锁定、重命名与属性写回。
   `AprilXBridge` 暴露 `sceneItems`/`propertyItems`/`selectionSummary` 及
   `sceneAvailable`/`selectedCount`/`selectedTypeName`；`ScenePanel.qml`/`InspectorPanel.qml`
   直接绑定同一份 `QVariantList` 快照，不维护重复模型。
   2D 场景观察者与 3D `SceneMonitor3D` 发变更通知，桥接重新拉取快照；端口不接收桥接的回环刷新调用。
   `NullSceneBindingPort` 在 CAD 未接线时保持诚实空态。单测 `AprilXLogic.bridgeSceneFlow`
   用替身端口验证模型填充、选择透传和属性行。
   当前限制：场景树 3D 节点只展开顶层；完整属性、相机和真实多视口矩阵仍需桌面验收。
2. **逐文档场景隔离（主体已落地，验收仍在进行）**：多文档核心已迁入 `UiCad/src/MultiDoc`
   （客户侧 `DocumentSceneStore` 等仅保留 `using CadUi::*` 别名）；按稳定 documentId
   持有独立 2D/3D 场景、选择、图层、编辑与撤销服务、命令总线、导入导出绑定和算法 runner。
   `CadCommandPort` 按显式 documentId 路由，不再回退到根场景；`CadSceneBindingPort` 随活动
   文档和维度重挂观察者。关闭文档与临时销毁视口已区分，算法任务、同步导入导出和视口 detach
   共同延迟 Context 释放；应用退出也等待场景释放后再次放行主窗口关闭。
   - 文件新建、打开、保存、另存为和最近打开在 AprilX 中明确返回 unsupported；本批没有实现
     持久化恢复、文件对话框或格式过滤，不能把空 `filePath` 的命令调用视为完整文件流程。
   - 2D 导入已通过真实 `ImportDispatcher`/`ImportService` 验证目标文档隔离；mesh 导入可按需
     只给目标文档创建 3D 域，禁用 2D 回退失败时不会清空旧场景。真实 DXF、混合文件和图层
     映射仍待验证。
   - 2D/3D 导出只采集目标文档和当前维度，后台写盘使用主线程已克隆的图元；异步导出期间释放
     Context 后仍可完成一次写盘和一次 completion。导出不修改 dirty，也不写 recent/filePath。
   - 3D 内容 dirty 只由结构、几何和属性实际变更驱动，选择与相机不置脏；session dirty 为
     2D/3D dirty 的逻辑或。撤销回初始点不会自动清除 dirty，与现有 2D 语义一致。
   - 激光启动/预览从活动 Context 取 2D 场景与图层，暂停、继续、停止和急停保持全局；
     桩测试已覆盖 A/B 取数、预览来源、在制任务不随切换改源以及全局状态迁移。
     无 `BUILD_HARDWARE` 环境下未验证真实设备，不能把桩测试视为硬件加工验收。
   - 已验证 AprilXLogicTests 16 项、AprilXSceneDomainTests 23 项全部通过；其中新增测试覆盖
     A 后台算法结果在切到 B 后仍由 A 的 2D applier 落库，以及 3D Undo/ClearSelection 只作用于
     来源文档。共享算法生命周期回归 15 项通过，April 主程序构建及 5 项 UiShell profile 测试通过。
   - Windows 真实桌面已验证 A/B 标签切换后的页面 UUID、活动标题和场景树隔离，干净文档直接关闭、
     脏文档确认/取消/放弃、最后文档关闭后的空态及空态退出；关闭过滤器晚绑定宿主窗口的问题已修复。
     真实 3D 视口切换、真实多视口工具路由与 UiE2E（`AprilXUiE2E`，真实窗口）已补自动化；
     多份脏文档逐个确认与算法/导出进行中关闭由 AprilXLogic/SceneDomain 测试覆盖。
     真实硬件仍未验证，不能把桩测试视为硬件加工验收。
   完整方案与逐项状态见
   `Docs/superpowers/specs/2026-12-11-aprilx-per-document-scene-isolation-design.md` 第 12 节及
   `.trae/documents/aprilx-scene-domain-implementation_plan.md`（已随文档清理移出仓库）。
3. **激光执行（已接真实端口，能力待实测）**：`CadLaserProcessPort` 经 `ProcessingJobService`
   走 CAM 编译与 Hardware 下发，暂停/继续/停止/急停接到真实服务与 `DeviceHost`；
   `NullLaserProcessPort` 仅用于 CAD 未接线或无硬件构建。
   `previewJob` 执行与加工相同来源的 CAM 编译检查，**不会下发设备运动或启动加工作业**；气辅参数尚未进入 `ToolpathJobSpec`。
   硬件链路尚无本机实测结论，不能视为已验收。

## 构建与冒烟

```powershell
# 1) 配置（独立构建目录，避免动现有 April 的 build/）
cmake -S . -B build-aprilx -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=OFF -DUI_CUSTOMER=AprilX

# 2) 只构建 AprilX 客户库与 EXE
cmake --build build-aprilx --target AprilX UiAprilX -j 8

# 3) 冒烟（真实桌面 + 自动退出；开发机需跳过许可闸门，见上文 Phase 2a 第 3 条）
$env:APRILX_SKIP_LICENSE_GATE = "1"
.\build-aprilx\bin_Qt6\shell\Release\AprilX.exe --smoke-exit-ms=8000
# 关闭 CAD 接线（回到 Phase 1 占位模式）：
#   -DAPRILX_WITH_CAD_APPLICATION=OFF
```

QML 语法自查：`qmllint`（Qt 安装目录 bin 下）指向 `resources/qml/*.qml`；
桥接上下文属性（`aprilx`/`msTheme` 等）在静态检查时会被报 unknown，仅看 error 级别输出。

纯逻辑单测（`-DBUILD_TESTS=ON` 时构建，覆盖文档生命周期/激光状态机/桥接/命令登记）：

```powershell
cmake --build build-aprilx --target AprilXLogicTests
ctest --test-dir build-aprilx -R AprilXLogic --output-on-failure
```

注意：`--smoke-exit-ms` 的 offscreen 冒烟对 QML 面板不可靠（QQuickWidget 需要真实窗口平台，
与框架 CI 只用无 CenterView 最小 profile 的原因相同）；本机真实桌面上可直接运行 AprilX.exe 自查，
offscreen 仅适合不含 QML 客户的最小 profile。

## 与 April 的关系

两个定制端不是新旧替换关系：April 是 Widgets 生产端，AprilX 是 QML 演进端。
命令 id、菜单约定、主题/语言、对话框、图标资源全部共用同一套约定；
任何一端新增的命令目录条目会自动出现在另一端的 profile 规划中（若 profile 声明了它）。
端口层（DocumentManager / LaserJobController / 各 I*Port）是纯逻辑，
Phase 2 接真实引擎时，April 也可以直接 ingest 同一套会话/状态机——工厂与桥接按端不同，逻辑共用。
