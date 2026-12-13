# AprilX 逐文档场景隔离设计

- 日期：2026-12-11
- 状态：方案已选 A；逐文档场景域主体已实施，完整测试矩阵、April 兼容回归和真实桌面验收尚未完成
- 2026-12-13 接口复核：已确认第 12 节的身份解析、端口形状、异步关闭、测试接缝与命令归属；实施状态以第 0.1 节和实施计划为准
- 范围：AprilX Phase 2b-2（客户层多文档）
- 关联：`UiShell/customers/AprilX/README.md` 的 Phase 2b 第 2 条

## 0.1 最新实施状态（2026-12-13）

已落地的主体包括：显式 documentId 命令路由与持久化命令明确降级；每文档 2D/3D 场景、
选择、图层、编辑撤销、总线、导入导出和算法 runner；关闭/视口重建区分、任务与同步操作
释放闸门、应用退出编排；活动观察者重挂；3D 内容 dirty 收口。

截至本次实测，`AprilXLogicTests` 16 项、`AprilXSceneDomainTests` 23 项全部通过，
共享算法生命周期回归 15 项通过；April Debug 主程序构建及 5 项 UiShell profile 测试通过。
新增桩测试已覆盖 A/B 算法结果 applier、3D Undo/ClearSelection 来源路由、激光启动/预览取数和
全局加工状态；真实桌面已验证 A/B 切换、干净/脏文档关闭、最后文档空态与退出，并修复关闭过滤器
因 `bindRuntime` 早于宿主窗口挂载而未安装的问题。真实 DXF/图层映射、完整选择/按钮状态、
真实 3D 与多视口工具路由、多份脏文档逐个确认、算法/导出进行中关闭和 UiE2E 仍未全部验收；
`BUILD_HARDWARE=OFF` 不代表硬件加工已验证。详细勾选与数字以
`.trae/documents/aprilx-scene-domain-implementation_plan.md` 为准。

## 0. 实施前基线（2026-12-13，保留用于对照）

本节记录 `origin/main` 的 `bf3398e8` 与本地场景/属性改动合并后的实施前状态；
第 1～11 节保留选定方案，其中“尚未达到”等描述仅适用于该基线，不代表当前状态。

已具备：

- 新增 `DocumentSceneStore`，按会话 id 保存 `DocumentSceneContext`。
- 2D 视口创建时使用该会话自己的 `SceneManager`、`SceneEditService`、
  `SelectionService`、`LayerManager`、`SceneDocument2D` 和 `OperationBus`。
- `CadSceneBindingPort` 的场景树、属性、选择、显隐、锁定、重命名和属性写回
  优先读取活动文档的 2D 上下文；活动文档切换时重挂 2D 场景观察者。
- 3D 文档在 store 中留有独立 `SceneManager3D` 槽位，但视口仍使用根工厂的
  共享 3D 场景与服务，因此不构成 3D 场景隔离。

尚未达到本方案目标：

- 没有每文档 `UndoRedoManager`，当前 `SceneEditService` 以空撤销指针构造；
  可撤销编辑、撤销状态刷新和独立撤销栈均未完成。
- `layerBridge2D` 尚未创建/接线；每文档 `OperationBus` 尚未注册命令，
  `CadCommandPort` 仍使用根总线和根 `ImportService`，菜单编辑、算法和导入
  不能据此视为已按文档路由。
- 每文档 `ImportService`、`HardwareProfileManager`、算法 runner、
  `FillGeometryUpdater` 重绑和 `ViewportActionHub` 激活路由尚未接入。
- `CadDocumentViewportFactory::destroyViewport` 在找到适配器和未找到适配器两条路径上
  都会调用 `m_sceneStore.remove`。因此维度切换导致页面重建时也会销毁原 2D 场景，
  与“同一文档切换维度后内容仍在”的目标冲突；后续需区分“视口重建”和“文档关闭”。
- 文档关闭仍先移除会话再发 `documentClosed`，中心视图无法按 id 找到会话时
  直接删除页面，真实工厂的 `destroyViewport` 不一定执行；此时场景上下文可能残留，
  工厂 map 中的适配器也可能失去与控件的正常析构配对。
- 关闭活动文档后，若新旧活动索引相同，`DocumentManager` 不发 `activeChanged`；
  只监听激活信号的 registry/端口接收不到切换。当前桥接还监听 `documentClosed`，
  会执行一次刷新，因此可能掩盖该信号缺口。
- 活动文档没有上下文，或上下文缺少所需 2D 服务时，多处读取/写操作仍回退根服务；
  这是当前兼容路径，不是最终的严格路由。
- 3D 子域、相机、选择、撤销、监视器和命令总线仍共享根服务；2D/3D 导入隔离、
  场景隔离自检和逐文档 dirty 标记尚未完成。

因此，当前只能表述为“2D 视口与场景/属性面板的最小数据隔离”，
不能表述为“每个文档拥有完整、可撤销、可导入且命令隔离的场景域”。
后续实施顺序仍以第 8 节为准，其中关闭/视口生命周期和活动信号应先于
命令与导入路由收口。

## 1. 意图与为什么

AprilX 现在是多文档工作台，但所有文档共用 `ApplicationCompositionRoot` 里唯一一套
`SceneManager / SceneEditService / UndoRedoManager / LayerManager / SelectionService /
OperationBus`。`DefaultViewportFactory` 只是把这套服务重复注入到每个文档视口，因此：

- 新建/切换文档看到的是同一份场景；
- 撤销、图层、选择、3D 场景也全文档共享；
- `file.new` 实际是清空共享场景；
- 多标签的价值只剩标签/工具/维度组织，没有数据隔离。

本次要把“文档”变成场景的所有者：每个文档默认拥有独立的 2D 场景和独立的 3D 场景，
切换标签只切换“当前活动场景域”，不搬数据、不重建服务栈。

## 2. 目标 / 非目标 / 反目标

### 目标

1. 每个 `DocumentSession` 拥有独立场景域：2D 内容、3D 内容、撤销栈、图层、选择、
   2D 工具/算法、3D 相机与编辑状态互不影响。
2. 切换标签不丢内容、不丢撤销、不误把命令落到别的文档。
3. 新建/关闭文档不影响其他文档；关闭后其场景域完整释放。
4. 场景树、属性面板、命令端口、导入都跟随当前活动文档。
5. 不改变 April（C++ Widgets 客户）现有的单场景生产行为。

### 非目标

1. 不做文件保存/打开/导出的逐文档接入（AprilX 当前只暴露了导入命令；保存/导出后续阶段）。
2. 不做激光硬件执行：`ILaserProcessPort` + `NullLaserProcessPort` 保持原样。
3. 不做 2D↔3D 模型互转/同步；一个文档的 2D 场景与 3D 场景仍各自独立。
4. 不做文档落盘/跨进程恢复；场景域只活在本次应用会话内。
5. 不重构 April 的 `ApplicationCompositionRoot` 服务栈语义。

### 反目标

以下任何一种结果都算失败，即使功能“看起来能用”：

- 两个文档仍能通过任何菜单/算法命令间接读写同一份场景；
- 活动文档切换后，属性面板或场景树短暂显示另一个文档的数据；
- 文档关闭后仍有视口/命令/观察者持有其场景指针（悬空访问）；
- 为了让多文档工作而复制/分叉 `ApplicationCompositionRoot` 的设备、设置、持久化等全局服务。

## 3. 约束

- 所有场景/服务/视口对象都在 GUI 线程创建、访问、销毁；命令只能在主线程派发。
- AprilX 是客户层；`CadApplication` 是静态库，现有 Main/Engine 服务可以直接组合，
  但本次**不修改** Engine2D/Engine3D/UI2D/UI3D 的既有类语义。
- 窄端口不变：QML 仍只通过 `AprilXBridge` / `ISceneBindingPort` / `ICadCommandPort` 访问。
- `file.import_*` 只导入当前活动文档；`file.new` / `doc.new_*` 仍由 `AprilXCommandSink` 处理。
- 构建配置不变：`-DUI_CUSTOMER=AprilX`、`-DAPRILX_WITH_CAD_APPLICATION=ON`。
- 对 Main 的改动限制在“增加只读访问器/复用回调接线”，不改变 April 已有服务的行为。

## 4. 现状（关键事实）

- `ApplicationCompositionRoot` 构造唯一一套 2D/3D 场景与编辑服务（`m_sceneManager`、
  `m_sceneManager3D`、`m_sceneEditService`、`m_undoRedoManager`、`m_layerManager`、
  `m_selectionService`、`m_operationBus`、`m_document2D` 等），并注册一套命令。
- `SceneDocument2D` 只是 `SceneEditService*` 的外观，不拥有场景。
- `CadDocumentViewportFactory` 为每个会话创建一个视口适配器，但都绑定同一套根服务。
- `DefaultViewportFactory` 自己持有 `Viewport3DServices m_services3D`；2D 与 3D 服务都是
  “注入指针”，但 3D 服务对象归工厂所有，因此目前一个客户层只能有一套 3D 栈。
- 3D 侧的 `AprX::Viewport3DServices` 已经是“按场景实例化”的完整包：
  它自行创建 `SceneDocument3D`、相机、`SceneEditService3D`、`UndoRedoManager3D`、
  `SelectionService3D`、`SceneMonitor3D`、`DocumentManager3D`、`OperationBus3D`，
  只借用外部传入的 `Eg::SceneManager3D*`。
- `RenderViewport2D::setDocument()` 已支持换文档并自动重建场景上下文/选择/观察者，
  但 `RenderViewport2DAdapter` 目前只在创建时注入一次。
- `Eg::FillGeometryUpdater` 是进程级单例，只能绑定一份场景，切换文档时必须重绑。
- `ViewportActionHub` 是进程级“当前 2D 视口”中枢；当前 `bindViewportActionHub()` 一调用
  就把该视口设为活动视口，因此后台标签创建视口时会抢走菜单视图命令的落点。
- 根 `ImportService` 支持 `setSceneManager / setSceneManager3D / setEditService /
  setSceneEditService3D / setLayerManager / setRefreshCoordinator`，具备按文档配置的条件。
- 根 `ImportService` 的全局回调由 `ImportExportServiceSetup` 接：
  忙状态/状态提示、最近文件、导入文档持久化；视口适配/工作台切换回调在 AprilX 目前未接。
- `AlgorithmApplicationService` 不持有场景；`AlgorithmRunner` 才持有场景/编辑/图层指针，
  因此可共享一个算法服务、按文档创建 runner。
- `DocumentManager::closeDocument` 当前先移除会话并 `session->deleteLater()`，再发
  `documentClosed(id)`；`MultiDocCenterView::destroyPage` 用 `documentById()` 找会话，
  找不到时直接 `delete page`，因此真实视口工厂的 `destroyViewport` 不会被调用，
  `CadDocumentViewportFactory::m_viewports` 会残留到退出。
- `DocumentManager::closeDocument` 关闭激活文档后，如果新激活文档与旧活动文档的**索引相同**
  （关闭首个/中间标签），不会发 `activeChanged`，只发被关闭文档的 `documentChanged`。
- `UiShell` 的文档创建顺序：`CadWiring`/`CadDocumentViewportFactory` 先建好并接线，
  默认 2D 文档在最后才创建；`AprilXBridge` 在 `setDocumentManager()` 时就连了
  `documentCreated/activeChanged`，`MultiDocCenterView` 更晚才连接并创建页面。

## 5. 方案对比（已选 A）

### A. 每文档一个场景域（选中）

每个文档一个 `DocumentSceneContext`，内部按维度懒创建 3D 子域；视口、命令、
场景面板都路由到“活动上下文”。设备、设置、持久化等仍全局共享。

- 优点：真实隔离（内容/撤销/图层/选择/3D 相机），不改 April 的生产服务栈，
  上下文生命周期跟文档走，删除文档即可整体释放。
- 代价：每文档一套场景级服务与命令注册；文件/激光命令需要与文档级命令分流；
  上下文/视口/全局观察者的销毁顺序要精确设计。

### B. 共享服务栈 + 激活时重绑（未选）

保留唯一服务对象，给 `SceneEditService/SelectionService/LayerManager/AlgorithmRunner`
增加 `rebind(scene, undo, layer)`，切换时换内部指针，图层状态用快照交换。

- 优点：只有一条总线、一套注册表。
- 不选原因：要改 Engine2D/UI3D/Main 里与 April 共用的类；`LayerManager` 状态交换、
  `FillGeometryUpdater`/观察者重挂、3D 服务重绑都有隐蔽悬空风险，回归面明显大于 A。

### C. 切换时序列化/恢复共享场景（未选）

- 不选原因：当前没有完整场景序列化（只有渲染快照和加工用 `.apr` 快照），撤销/图层/
  相机状态也保不住；切换成本和精度风险都高。

## 6. 选定设计

### 6.1 组件

新增（建议放在 `UiShell/customers/AprilX/composition/`，源文件由客户库自动收集）：

- `DocumentSceneRegistry`：`QObject`，`documentId -> DocumentSceneContext` 的所有者，
  监听 `DocumentManager` 完成激活/关闭/延迟销毁；对 UI 暴露 `activeContextChanged()`。
- `DocumentSceneContext`：一个文档的场景域，组合 2D/3D 两个子域与一个
  `DefaultViewportFactory`；提供当前视口登记、导入服务、`ensure3D()`。
- `DocumentScene2DContext`：2D 场景级服务包（每个文档 eager 创建）。
- `DocumentScene3DContext`：3D 场景级服务包（懒创建，内部包 `Viewport3DServices`）。

修改：

- `CadDocumentViewportFactory`：按会话从 registry 取上下文，创建/销毁视口时通知上下文；
  不再持有一个全局 `DefaultViewportFactory`。
- `DefaultViewportFactory`：去掉自己持有 `Viewport3DServices` 的所有权，改为借用
  `Viewport3DServices*`；每个上下文一个实例。
- `CadCommandPort`：按活动文档路由到对应 `OperationBus`/`OperationBus3D`，导入用该文档的
  `ImportService`；不再回退到根总线执行场景命令。
- `CadSceneBindingPort`：绑定 registry，活动文档变化、维度变化、3D 子域创建时重挂
  2D 观察者与 3D 监视器连接；保留现有 `ISceneBindingPort` 的场景读写接口。
- `April` 的 `CompositionRootAdapter`：AprilX 不再复制该适配器；如需“活动上下文外观”，
  在 AprilX 组合层新增轻量路由，内部从 registry 取场景级服务，不再直接访问根的
  `sceneEditService/document2D/layerManager/...`，也不持有全局视口工厂。
- `ICadViewport`：增加默认空实现的 `makeActive()`；只有 2D 适配器需要更新
  `ViewportActionHub`。
- `RenderViewport2DAdapter`：`bindViewportActionHub()` 只保存中枢，不立即抢占；
  `makeActive()` 才把当前视口写入中枢；增加 `SceneRefreshCoordinator* refreshCoordinator()`。
- `IDocumentViewportFactory` / `MultiDocCenterView`：销毁接口改为按 `documentId` 而不是
  `DocumentSession*`，保证 `documentClosed` 后仍能走真实工厂析构适配器。
- `DocumentManager`：关闭后只要活动文档身份变化（包括索引不变）就发 `activeChanged`。
- `Viewport3DAdapter`：析构时清空其 `OperationBus3D::context().renderWidget`。
- `CadComposition` / `CustomerModule`：构建 registry，按上下文接线；默认文档创建时机不变。
- `ApplicationCompositionRoot`：新增 `configureDocumentImportService(ImportService&)`，
  把根 `ImportService` 当前使用的全局接线（dispatcher、忙状态/状态提示、最近文件、
  导入文档持久化）复用到每文档导入服务；不改变 April 根服务的行为。
- `AprilXBridge`：保持现有刷新入口；活动切换由 registry 直接监听 `DocumentManager`，
  不依赖桥接初始化顺序。
- README：Phase 2b 第 2 条改为已落地，并写明边界（保存/导出未接）。

### 6.2 2D 子域内容

**每个文档都 eager 创建 2D 子域**，即使文档初始是 3D。原因：导入服务、`LayerManager`、
原生 `.apr` 的图层/工艺恢复以及属性面板都依赖它；空 2D 场景成本很小，换来激活/导入路径
没有“缺 2D 子域”的分支。3D 子域才懒创建。

`DocumentScene2DContext` 拥有（声明顺序即析构顺序的反序，保证借用者先释放）：

```text
Eg::SceneManager
HardwareProfileManager                 // 每文档独立；LayerManager 注入它
UndoRedoManager(scene)
SceneEditService(scene, undo)          // setLayerManager(layers)
LayerManager(scene)
LayerEditService(layers, undo, scene)
SelectionService(scene)
QtLayerManagerBridge                   // 构造后 layerManager.addObserver；析构前 remove
SceneDocument2D(edit)
AlgorithmRunner(root->algorithmService(), scene, edit, layerEdit, unit, mainWindow)
OperationBus                           // 每文档一条
UndoRedoBusBridge(undo, bus)           // 把 UndoRedoManager 的状态变化转发到本总线
```

`UndoRedoBusBridge` 复刻 `ApplicationCompositionRoot.cpp` 里的 `UndoRedoObserverBridge`
（该类当前是根 .cpp 的局部类）：每文档的撤销管理器状态变化必须发到本文档总线，
否则上下文档的撤销/重做按钮不会刷新。桥接对象在 `UndoRedoManager` 之前析构，
析构时从撤销管理器移除观察者。

命令注册：上下文创建后用 `CoreOperationRegistry` 把“编辑/算法/视图/帮助”操作注册到本
上下文总线。`CoreOperationRegistry` 只在注册期存在，注册完即可释放；注册表捕获的
`SceneEditService/UndoRedoManager/LayerEditService/AlgorithmRunner` 都是本上下文的实例。
`EntityClipboard` 使用根的全局实例（允许跨文档复制粘贴），粘贴时经当前文档的编辑服务写入。

说明：`HelpOperationRegistry`、`ViewOperationRegistry` 会随每文档重复注册；它们是轻量
命令对象，且视图命令本来就应落到活动视口。`help.about` 等外壳命令在
`AprilXCommandSink` 上游已被拦截，不依赖总线。

### 6.3 3D 子域内容

`DocumentScene3DContext` 拥有：

```text
Eg::SceneManager3D
AprX::Viewport3DServices(scene3D)      // 已包含文档/相机/编辑/选择/撤销/监视器/3D 总线
```

`Viewport3DServices` 的既有行为不变；每个文档的 3D 视口创建时把本上下文
`OperationBus3D::context().renderWidget` 指向该视口的渲染桥（现有适配器已做），
因此活动文档的 3D 命令不会落到别的文档。3D 适配器析构时必须把该字段清空。

3D 子域按需创建（第一次需要 3D 视口、3D 数据、3D 命令或 3D 导入时）。创建后
`DocumentSceneContext` 把 `sceneManager3D / sceneEditService3D` 补进本上下文
`ImportService`，并通知 `CadSceneBindingPort` 连接 `SceneMonitor3D`。

### 6.4 所有权与生命周期

```text
CadWiring
├─ ownedRoot / root
├─ DocumentSceneRegistry          // 声明在 scenePort 之前、root 之后
│  ├─ DocumentSceneContext(doc A) // 2D eager / 3D lazy
│  ├─ DocumentSceneContext(doc B)
│  └─ ...
└─ CadSceneBindingPort            // 借用 root + registry；声明在 registry 之后
```

- `CadWiring` 成员声明顺序：`ownedRoot`、`registry`、视口工厂/路由对象。逆序析构时
  端口与路由先注销观察者，registry 再销毁上下文，root 最后销毁。
- `DocumentSceneContext` 内声明顺序：2D 子域、3D 子域、`DefaultViewportFactory`。
  逆序析构时工厂先释放（它只是借用服务的指针），再释放 3D/2D 服务。
- `ModuleParts` 现有顺序已经保证 `centerView`、`cadViewportFactory` 先于 `cadWiring`
  析构；不要调整成相反顺序。
- 创建：`contextFor(documentId)` 懒创建；`CadDocumentViewportFactory::createViewport`
  和活动端口查询都会调用。创建失败（组合根未建成/3D 关闭）返回 null；
  该维度视口回退占位面，行为诚实降级。
- 激活：`registry.activate(documentId)` 幂等；只切换“活动指针”，不搬场景数据。
- 关闭：`DocumentManager::documentClosed` 到达时，视口工厂先按 id 销毁适配器/控件；
  registry 只把上下文标记为“待销毁”，用 `QTimer::singleShot(0, registry, ...)`
  延迟到当前信号链结束后销毁，避免上下文先于视口析构。
- 退出：registry 析构时先 `FillGeometryUpdater::detach()`、清空 `ViewportActionHub`，
  再销毁所有上下文；待销毁定时器以 registry 为 context，自动取消。

`DocumentManager::closeDocument` 需要两处配套：

1. `documentClosed(id)` 之后，只要活动身份变化（关闭的是活动文档，或关闭后无文档），
   就发 `activeChanged(m_activeIndex)`，即使新旧索引相同；仅关闭活动文档之后的非活动文档
   才保留 `documentChanged(id)`。
2. 视口销毁接口改为 `destroyViewport(const QString& documentId, QWidget*)`，
   `MultiDocCenterView` 不再依赖 `documentById()` 能查到已移除的会话。

### 6.5 激活与路由流程

触发集合：

- `DocumentManager::activeChanged` → registry 激活当前文档（创建/切换/关闭后统一走这里）。
- `DocumentManager::documentCreated` → 视口创建时 `contextFor` 懒创建上下文；若该文档已是
  活动文档，`createViewport` 末尾调用 `makeActive()`。
- `DocumentManager::documentChanged`（活动文档）→ 维度切换时视口重建；端口/桥接各自刷新。
- `CadDocumentViewportFactory::createViewport` → 若文档是活动文档，调用
  `context->setViewport(viewport)` + `viewport->makeActive()`；后台文档只登记，不抢中枢。
- 3D 子域创建 → registry 发 `activeContextChanged`（或独立 `context3DReady`），端口重挂监视器。

切标签时：

1. `DocumentManager::activeChanged` 由 registry 直接接收（不依赖 bridge 的连接顺序）。
2. registry：`FillGeometryUpdater::detach()`；若新上下文存在，`initialize(scene2D, layers, edit2D)`
   并只注入一次 `setDeferredDispatcher(QTimer::singleShot(0, ...))`。
3. registry 清空 `ViewportActionHub`，再调用新上下文 2D 视口的 `makeActive()`；
   若新文档是 3D 或视口尚未创建，中枢保持空。
4. registry 发 `activeContextChanged`。
5. `CadSceneBindingPort`（或新增的轻量活动上下文路由）把选择观察者从旧 2D 场景移到新场景。
6. 端口重挂 2D `SceneObserver` 与 3D `SceneMonitor3D` 连接，再发一次变更通知。
7. `AprilXBridge` 重新读端口，场景树/属性面板显示新文档。

命令路由（`CadCommandPort`）：

- 从 `cadParams.documentId` 取上下文；缺省用 registry 的活动上下文；
- 按 `kind` 选该上下文的 2D/3D 总线；
- 3D 命令到达时先 `context->ensure3D()`；3D 子域未建成则视为未连接；
- `tool.*` 仍直达该文档视口；
- 文件导入用该上下文的 `ImportService`；
- **不再回退到根总线**执行场景命令；文件新建/关闭/维度切换仍由 `AprilXCommandSink` 处理；
- 无活动文档或上下文创建失败时返回 false，由 sink 报“CAD engine not connected”。

### 6.6 导入

`DocumentSceneContext` 持有每文档 `ImportService`（QObject，生命周期跟上下文）：

- 构造时 `setDispatcher(root->importDispatcher())`，并调用
  `ApplicationCompositionRoot` 提供的全局回调接线（忙状态/状态提示、最近文件、
  导入文档持久化），复用根服务同一套实现；
- `setSceneManager(scene2D)`、`setEditService(edit2D)`、`setLayerManager(layers)`；
- 2D 视口创建后 `setRefreshCoordinator(adapter->refreshCoordinator())`；视口销毁前清空，
  避免协调器先于导入服务销毁；
- `ensure3D()` 后补 `setSceneManager3D`、`setSceneEditService3D`；
- `setViewportFitCallback`：导入完成后对该上下文的活动视口调用 `zoomToSelection()`
  （2D/3D 都支持；3D 即 fitAll）；
- `setWorkbenchSwitchCallback`：若导入结果要求切换工作台，排到事件循环后对本文档
  `setKind(2D/3D)`；切到 3D 前先 `ensure3D()`。这与 April 的导入行为对齐。
- 树/属性刷新不单独接回调：场景 notifier 会驱动 `CadSceneBindingPort`；
  `setCurrentDocumentPathCallback` 不接（保存/导出是后续阶段）。

`CadCommandPort::tryDispatchImport` 改用活动上下文对应的导入服务。3D 格式
（`file.import_model/step/obj/stl` 等）在导入前调用 `context->ensure3D()`，确保
`ImportService` 能拿到 3D 场景。导入仍按现有 `ImportOptions` 追加到该文档，不新建文档。

### 6.7 全局共享项

| 服务 | 归属 | 原因 |
|---|---|---|
| `ApplicationCompositionRoot` | AprilX 组合根 | 设备/设置/持久化/窗口等进程级唯一 |
| `UiStateCenter` / `UnitManager` / `ViewportActionHub` | 根 | 跨文档 UI 状态与视图命令落点 |
| `EntityClipboard` | 根 | 允许跨文档复制粘贴 |
| `AlgorithmApplicationService` | 根 | 无场景状态；每文档只建 `AlgorithmRunner` |
| `ImportDispatcher` / `ExportDispatcher` | 根 | 读写器注册表与文档无关 |
| `RecentFileService` / `PersistenceService` | 根 | 全局记录/持久化 |
| `DeviceHost` / 加工 / 急停 / 激光端口 | 根 | 设备级唯一；激光仍空实现 |
| 设置、最近文件、许可 | 根 | 全局 |

`HardwareProfileManager` **不共享**：每文档一个，随 `DocumentScene2DContext` 存活，
注入该文档的 `LayerManager`，使 `.apr` 原生工艺 Profile 与图层参数不会跨文档串用。

### 6.8 降级与错误

- 根未建成：`registry.contextFor` 返回 null，视口回退 `PlaceholderViewportFactory`，
  `sceneAvailable=false`，命令端口返回未连接；不伪造空场景。
- 2D 子域创建失败：记录错误，该文档视口回退占位面；3D 子域不受影响。
- 3D 子域创建失败：该文档的 3D 视口回退占位面；2D 编辑不受影响。
- 活动文档关闭后没有文档：`FillGeometryUpdater::detach()`，`ViewportActionHub::clearViewport()`，
  场景端口返回空快照。
- 导入失败保持现有日志/返回语义；不切换到别的文档。

### 6.9 明确的边界

- AprilX 的根组合根仍会被 `build()` 一次，其自带的根场景/总线保留但不再作为文档画布；
  根总线上的 `file.*`/激光注册不参与文档编辑。这样无需改 Main 的构建流程，也不会让
  April 的单场景行为变复杂。
- 逐文档 dirty 标记暂不接入（AprilX 尚未暴露保存命令；当前关闭提示依赖会话 dirty，
  与本次场景隔离正交）。README 会如实标注。
- 2D/3D 仍是两份场景；`view.switch_to_3d` 只切换显示维度，不做模型转换。
- 目标共享的依然是根的单例；文件保存/导出、打开、文档路径持久化留到后续阶段。

## 7. 测试与验收

### 单元/逻辑测试

- `DocumentManager` 关闭行为（现有 `AprilXLogicTests`）：
  - 关闭活动首个/中间文档，索引不变也必须发 `activeChanged`；
  - 关闭最后一个文档发 `activeChanged(-1)`；
  - 关闭活动文档之后的非活动文档不发 `activeChanged`。
- 现有 `AprilXLogic.bridgeSceneFlow` 继续通过；新增“活动文档切换后端口读到新快照”的
  端口替身测试。

### CAD 集成自检（建议新增）

在 `createCustomerModule` 中检查 `--self-test-scene-isolation`，bootstrap 后执行：

1. 创建 2D 文档 A、B；
2. 分别通过两个上下文的 `SceneEditService` 添加一条线；
3. 断言 A/B 场景实体数各为 1、互相不可见；
4. 在 B 上撤销，断言 A 不受影响；
5. 关闭 A，断言 B 仍可读；
6. 退出码 0/非 0。

该自检走真实 `SceneManager/SceneEditService/UndoRedo`，不需要 QML 操作；与
`--smoke-exit-ms` 共用真实桌面启动条件。自检函数直接放在 `composition/` 内，
通过 `ModuleParts`/`CadWiring` 的引用访问 registry。

### 手工冒烟

1. 新建 2D 文档 A，画一条线；新建 B，确认 B 为空；
2. 在 B 画一个圆；切回 A，确认只有线，撤销只撤销 A 的操作；
3. A→3D 维度切换再切回，A 的 2D 内容仍在；
4. 关闭 A（含关闭首个/中间标签），B 内容/撤销仍正常；
5. 导入 DXF 到 A，确认不进入 B；
6. 全部关闭后无崩溃，`FillGeometryUpdater` 无残留日志，`ViewportActionHub` 不指向已销毁视口。

### 构建与运行

```powershell
cmake -S . -B build-aprilx -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTS=ON -DUI_CUSTOMER=AprilX
cmake --build build-aprilx --target UiAprilX AprilX AprilXLogicTests -j 8
ctest --test-dir build-aprilx -R AprilXLogic --output-on-failure
$env:APRILX_SKIP_LICENSE_GATE="1"
.\build-aprilx\bin_Qt6\shell\Release\AprilX.exe --smoke-exit-ms=8000
```

## 8. 实施拆分（批准后）

1. **文档关闭与视口销毁基础**：`IDocumentViewportFactory` 按 id 销毁；
   `DocumentManager` 活动信号修正；`Viewport3DAdapter` 清 bus 指针；
   `RenderViewport2DAdapter` 的 `makeActive` 与 refresh coordinator 访问器。
2. **上下文骨架**：`DocumentScene2DContext`、`DocumentScene3DContext`、
   `DocumentSceneContext`、`DocumentSceneRegistry`；先不接 UI，保证编译与基本生命周期。
3. **视口与激活**：`CadDocumentViewportFactory` 接 registry；registry 监听
   `DocumentManager`；`FillGeometryUpdater`/`ViewportActionHub` 重绑；
   `DefaultViewportFactory` 改成借用 3D 服务。
4. **命令与导入**：`CadCommandPort` 路由到活动上下文；每文档 `ImportService`
   与全局回调接线；每文档 `OperationBus` 注册；3D 格式导入前 ensure3D。
5. **面板与端口**：AprilX 增加活动上下文路由（如确有必要）；
   `CadSceneBindingPort` 观测者重挂；端口/bridge 切换刷新。
6. **测试/文档**：`DocumentManager` 逻辑测试、场景隔离自检、README 更新、冒烟。

每一步保持可编译、可回退；第 3、4 步之间不允许出现“命令改写根场景而视口显示文档场景”
的中间状态。

## 9. 风险与缓解

| 风险 | 缓解 |
|---|---|
| 关闭文档时工厂收不到 `destroyViewport` | 销毁接口改按 documentId；`MultiDocCenterView` 不再查已移除会话 |
| 上下文先于视口销毁 → 视口持悬空服务 | registry 延迟销毁；工厂 `destroyViewport` 先析构适配器再通知上下文；中心视图退出先销毁视口 |
| 关闭活动首个/中间文档后端口仍指旧场景 | `DocumentManager` 活动身份变化即发 `activeChanged`；registry 激活新上下文 |
| `ViewportActionHub` 指向后台或已销毁视口 | 创建时不抢占，`makeActive()` 才登记；适配器析构清空；激活时先 clear 再 makeActive |
| 3D 总线 `renderWidget` 串文档/悬空 | 3D 总线每文档一条；适配器析构清空；禁止共享 `Viewport3DServices` |
| 两个 `DefaultViewportFactory` 各造一套 3D 栈 | 工厂改为借用上下文 `Viewport3DServices*`；每上下文一个工厂 |
| 旧 2D 选择观察者未注销 | registry 激活时适配器先 remove 再 add；上下文销毁前端口先解绑 |
| `FillGeometryUpdater` 单例残留旧场景 | 激活/关闭统一 `detach()+initialize()+setDeferredDispatcher`；退出时 detach |
| 3D 文档没有导入/图层服务 | 2D 子域 eager 创建；`ImportService` 归上下文，3D 子域创建后补 3D 场景指针 |
| 原生 `.apr` Profile 跨文档串用 | `HardwareProfileManager` 每文档一个并注入该文档 `LayerManager` |
| 每文档重复注册命令变慢/泄漏 | `CoreOperationRegistry` 注册后即释放；总线与命令随上下文销毁；仅文档级命令，数量可控 |
| 误把文件命令落到根场景 | `CadCommandPort` 只接受文档级命令；不向根总线回退；`file.new/close` 由 sink 拦截 |
| 属性面板读旧文档 | registry 先 `activate` 再发端口刷新；端口查询时按活动上下文解析 |

## 10. 已定决策

- 采用方案 A，不做 B/C。
- 2D 子域每个文档 eager 创建；3D 子域懒创建。
- 跨文档复制粘贴保留（共享 clipboard）。
- 每文档一条 2D/3D 命令总线；文件/激光/外壳命令不复制。
- 导入进当前文档；保存/导出与 dirty 标记留到后续阶段。
- 删除 `CadComposition` 对“单一 `DefaultViewportFactory` 服务注入”的依赖；
  改由每个 `DocumentSceneContext` 自己持有视口工厂。
- 视口销毁接口按 documentId；`DocumentManager` 关闭后活动身份变化必发 `activeChanged`。
- 每文档 `HardwareProfileManager`；全局只共享 recent/persistence/import dispatcher。

## 11. 留给实现者的决定

- 上下文/子上下文类是否拆成独立 .h/.cpp，还是合并在两个文件里（按可读性决定）。
- `DocumentSceneRegistry` 的活动切换信号命名与是否暴露给测试替身。
- 自检参数的开关名和是否默认编入 Release（建议永远编入，仅调试参数）。
- 是否新增 AprilX 私有的活动上下文外观；当前 AprilX 已使用 `CadSceneBindingPort`
  直接读取根服务，不再持有此前的 `CompositionRootAdapter` 副本。选择订阅和
  `PropertyModel` 生成可继续留在该端口内，避免为外观再引入一层转发。
- 全局导入回调接线放在 `ApplicationCompositionRoot` 的新方法里，还是由
  `CadComposition` 读取 recent/persistence 后自行组装（建议前者，避免 AprilX 知道
  持久化细节）。

## 12. 2026-12-13 接口与职责复核（本轮已确认）

本节是对第 6～10 节的收敛与修订；如有冲突，以本节为准。复核时工作区已有
Bridge 快照缓存、QML 属性面板、导出符号和 UI 子模块异步算法等在途改动。
实施前必须保留这些改动并重新核对 diff，不得回退或改写无关的
`UI/Common`、`UI/2D/Src/Algorithm` 后台任务工作。

### 12.1 不新增活动身份副本

- `DocumentManager` 仍是活动文档 id、文档存在性、维度、dirty 和 filePath 的唯一所有者。
- `DocumentSceneRegistry`（本节称 Host）不保存第二份 `m_activeDocumentId`。
  `activeContext()` 每次通过窄身份源实时查询；显式 `contextFor(documentId)` 用于命令、
  导入、加工和关闭路径。
- Host 依赖极小的 `IDocumentIdentitySource`（活动 id、是否存在、是否 3D），
  不直接依赖 QML、控件或具体 `DocumentManager`。组合层可由 `DocumentManager`
  实现/适配该接口。
- `contextFor(id)` 只为仍存在且未进入 closing 的文档创建或返回 context；
  unknown/closing id 返回 null，迟到命令不得把已关闭场景重新建回来。
- 2D 仍 eager，3D 仍 lazy；`activeContext()` 不隐式创建 3D 子域。

### 12.2 Context 是服务包，不是行为大 Facade

- Host 负责解析、创建、失效、激活重绑和延迟释放。
- `DocumentSceneContext` 负责完整拥有并按正确顺序装配 2D/3D 服务、导入/导出、
  `AlgorithmRunner`、命令注册器和每文档视口工厂；只暴露引擎服务访问器。
- `CadSceneBindingPort` 继续负责引擎实体/属性模型到 `QVariant` 的转换；
  `CadCommandPort` 继续负责 commandId 到操作/导入/视口动作的映射。
  不把 `sceneItems()`、`setProperty()`、`dispatch()` 或 QML 模型塞进 context。
- 不向 context 传整个 `ApplicationCompositionRoot*`。组合根在启动时构造
  `SceneDomainSharedDeps`，只放进程级非场景依赖：
  `ImportDispatcher`、`AlgorithmApplicationService`、`UnitManager`、`EntityClipboard`、
  `UiStateCenter`、`ViewportActionHub`、主窗口、可选 `ViewCaptureService` 及必要回调。
  root 的 `sceneManager/sceneEditService/selectionService/layerManager/importService`
  不得作为 AprilX 文档 context 的默认值或回退。
- `DocumentScene2DContext` 除第 6.2 节所列对象外，还明确拥有
  `LayerEditService`、`QtLayerManagerBridge`、`HardwareProfileManager`、
  `ImportService`、`ExportService` 和所需命令注册器。
- `DocumentScene3DContext` 拥有独立 `SceneManager3D` 与懒建的
  `Viewport3DServices`；`DefaultViewportFactory` 只借用 3D 服务包，
  April 现有的单场景工厂持有方式不变。

### 12.3 场景端口去掉第二份活动状态

`ISceneBindingPort` 改为内部经 Host 解析活动文档和维度，不再由 Bridge 推送
`activeDocumentId/isThreeD`，也不在每个查询/操作上传 `threeD`：

```text
isConnected / setChangeHandler
sceneItems / propertyItems / selectedCount / selectionSummary
select / setVisible / setLocked / rename / setProperty
refresh
```

`isConnected()` 在无活动文档、活动 context 不可用或所需维度子域未创建时返回 false；
查询返回空快照，写操作返回失败。Bridge 保留当前在途改动中的 QVariantList 快照缓存，
只在文档创建/激活/关闭/维度变化及端口变更通知后重新拉取，避免 QML 读取期间反复扫描场景。
`NullSceneBindingPort` 与 `FakeScenePort` 同步实现新接口，QML 属性名不变。

`CadCommandPort` 与加工启动仍接受显式 documentId，防止命令排队或弹窗期间活动标签变化后
误投到另一文档。

### 12.4 关闭与异步任务采用“先失效、后释放”

视口重建和文档关闭必须分开：

- `destroyViewport(documentId, page)` 只销毁适配器/控件并清空全局视口登记，
  **绝不删除 context**。维度切换、页面重建、临时隐藏均不得释放场景。
- 只有文档关闭能触发 context 释放；`MultiDocCenterView` 在 session 已移除后仍按
  documentId 调真实工厂，不再回查 `documentById` 后绕过工厂 delete。
- 关闭顺序：DocumentManager 移除会话并发出 closed/activeChanged → Host 将 id 标记为
  closing 并移出可解析集合 → 清空/重绑全局观察点 → 工厂按 id 拆视口 →
  取消该文档算法并等待任务计数归零 → 释放注册器、导入/runner、视口工厂、3D、2D。
- `QTimer::singleShot(0)` 只用于穿过当前关闭信号链，不能替代算法完成条件。
- context 维护 `closing`、视口拆除状态和进行中算法任务数；
  `canRelease()` 必须同时满足“视口已拆”和“算法任务数为 0”。
  若某文档从未创建视口，工厂或 Host 必须显式记录“无需等待视口”，不能永久待释放。
- 应用退出走同一 shutdown：先拒绝新任务、解绑端口/观察者和视口，再等待或安全收尾
  文档算法，随后销毁 context，最后才销毁 root 全局服务。不能仅靠 QObject 父子关系
  或成员逆序掩盖回调悬空。

### 12.5 AlgorithmRunner 增加最小任务生命周期接缝

允许修改 UI 子模块中当前未在途的 `UI/2D/Include/UI2D/Operation/AlgorithmRunner.h`
与 `UI/2D/Src/Operation/AlgorithmRunner.cpp`，但不得改写在途
`BackgroundAlgorithmTaskHandler` 或全局任务模型。

- 每文档 runner 在调用 `AlgorithmApplicationService::runAsync` 前发出/记录任务开始，
  在该调用的完成回调（含校验失败、同步退化、prepare 失败、取消和正常完成）中恰好一次
  发出/记录任务结束。
- 无 task mapping、algoService 为空等未调用 `runAsync` 的早退不计入任务数。
- 开始通知必须在调用前生效，结束通知必须能处理同一调用栈内的同步回调。
- 现有单 `CompletionCallback` 继续只承担 operationCompleted 补发；
  不把 `operationCompleted` 信号当作任务计数（一次派发可能有多次完成语义）。
- 每文档 context 将开始/结束接到自己的计数与释放闸门；不要求全局
  `AlgorithmApplicationService` 增加 documentId 或按文档查询任务。

### 12.6 dirty 与文件命令边界修订

第 6.9 节“逐文档 dirty 暂不接入”修订为：**本批接通真实场景 dirty 到对应 session**。

- 2D/3D 的 `SceneManager::isDirty()` 与 `setSceneChangedCallback` 已存在。
  每个维度的 dirty 变化只更新其所属 documentId 的 session，不经过根 `UiStateCenter`
  的全局“2D”探针；该探针仍服务 April。
- 本批不实现 `.apr` 打开、保存、另存为、最近文件、崩溃恢复和 filePath 持久化。
  `file.open/save/save_as/open_recent/new` 在 AprilX 中显式返回 unsupported 并提示，
  不得继续经根 FileOperationRegistry 清空/覆盖根场景。`doc.new_2d/3d` 与关闭确认不变。
- 导入、导出仍属于文档目标操作；导出可以只读使用活动 context，不引入 filePath 状态。

### 12.7 命令按显式所有权表分流

| 类别 | 目标 |
|---|---|
| 编辑、变换、选择、撤销/重做、算法、文档内视图 | 指定 documentId 的 2D/3D bus |
| 导入、导出 | 指定文档的 Import/ExportService |
| 激光启动、CAM 预览 | 指定文档的 2D SceneManager/LayerManager + 根设备/编译服务 |
| 激光暂停/恢复/停止/急停、设备与安全 | 根全局服务，不绑定文档 |
| 帮助、外壳、窗口、布局 | Shell/AprilXCommandSink 或根显式全局入口 |
| file.open/save/save_as/recent 等持久化 | 本批显式 unsupported |
| 未知 id、closing id、未登记命令、缺失维度服务 | 明确失败，不回退 root，不在 2D/3D 间猜测 |

`OperationRegistrar` 当前整包绑定 root，不能直接用于每文档总线。第一阶段复用
`CoreOperationRegistry` 中可参数化的 Edit/View/Algorithm 子注册器，或抽出不依赖 root 的
文档命令注册入口；不得把 File/Laser 注册表整包复制到每个文档。
若 `FileOperationRegistry` 用于导入/导出，必须只注册 import/export 子集，且其对象寿命
长于对应 bus（lambda 捕获 registry this）。context 的析构顺序必须是
**注册器 → 总线 → registry 捕获的服务**。

激光 `startJob` 已核实只在同步编译/启动阶段读取 scene/layers，启动后执行生成的运动计划，
不长期保留场景指针。因此加工启动/预览只需一个同步“场景使用中”计数或等价 RAII 闸门，
不需要把设备作业全程绑定到文档，也不阻止用户切换标签；关闭与启动在同一 GUI 线程串行，
不得在编译/预览途中释放 context。

### 12.8 测试接缝与量化验收

测试分两层，不给所有引擎服务提取 mock：

1. `AprilXLogicTests` 仅为 Host 的身份源和 context 生命周期闸门提供轻量假实现，覆盖：
   - 同 index 关闭/激活；unknown/closing id 不创建 context；
   - 视口重建不释放，文档关闭才释放；
   - 任务未结束不释放，同步完成回调不泄漏计数，结束后只释放一次；
   - 活动维度变化与活动 context 查询不保存第二份 activeId。
2. 真实 CAD 集成自检覆盖服务接线与隔离，至少包含：
   - A/B 实体、选择、图层、dirty、撤销/重做互不影响；
   - A 的导入/算法结果只进入 A，3D 命令与属性写回只进入 A 的 3D 子域；
   - A→B→A、2D→3D→2D 后内容与撤销历史保留；
   - 关闭首/中/末标签和关闭后迟到命令；
   - 未知/closing/不支持命令在根场景零写入；
   - 算法运行中关闭、取消、完成回调和退出顺序无悬空，释放计数可观察。

不允许以放宽断言、跳过用例或只测 FakeScenePort 代替真实 Cad* 路径。实施前先在全新构建目录
确认当前在途改动的可构建状态；若同一构建树存在并行全量构建/提交，则暂停相关构建与文件修改。

### 12.9 独立复核后的补充决策与实施约束

以下内容同样已确认；与前文冲突时以本节为准。

#### A. 同步操作期间禁止重入关闭

导入使用带嵌套 `QEventLoop` 的进度对话框，主界面仍可关闭文档；导出、CAM 启动/预览也在
GUI 调用栈内直接使用场景。故这些操作期间：

- `requestClose(documentId)` 必须在进入 DocumentManager 前检查 context 的
  `synchronousOperationDepth`，非 0 时拒绝关闭并提示“操作进行中，请等待完成”；
- 应用退出/关闭整个窗口走同一前置检查，不能依赖 `QTimer(0)` 或异步释放拯救仍在返回的调用栈；
- 操作结束（包括失败、取消和异常）必须通过 RAII 递减计数；
- 算法异步任务不使用该同步锁，仍走 12.4 的延迟释放。

#### B. 导出按发起维度

- 2D 导出只收集本文档 2D 场景，3D 导出只收集本文档 3D 场景；不使用
  `ExportService::collectAllEntities()` 的默认合并行为。
- 需要在导出应用服务/收集入口显式传入维度；3D 导出前确保 3D 子域存在。
- 普通导出不得清除场景 dirty、写 currentDocumentId/filePath、加最近文件或触发
  “另存为保存成功”语义。`ExportService::postExportRecord` 是否保留文档历史记录，
  由实施时按“仅导出记录、不代表 .apr 已保存”明确接入；不得顺带更新 session.filePath。

#### C. 后台视图命令拒绝

显式 documentId 的数据命令可投递到后台 context；`view.fit/zoom/pan` 等经
`ViewportActionHub` 的视图命令必须校验目标 id 等于当前活动 id，且 kind 与当前维度一致。
不满足时返回明确的“background viewport is not active”，不抢焦点、不改后台相机。

#### D. dirty 只覆盖可持久化内容

- 计入：实体新增/删除/几何或属性修改、重命名、visible/locked、图层与工艺配置、
  导入、撤销/重做造成的内容变化。`.apr` proto 明确持久化实体和图层的 visible/locked。
- 不计入：选择、高亮、相机、缩放/平移、网格/捕捉、面板与工具状态、临时预览。
- 2D 以 `SceneManager::isDirty()` 为事实源；通过内容编辑/撤销/图层变化更新 session。
- 3D 的 `SceneManager3D::notifySceneChanged()` 不是内容 dirty 信号，
  `markDataChanged()` 也只使包围盒失效并发通知、不设置 `m_dirty`。
  必须在 3D 结构/几何/属性等真实内容写入或撤销重做处显式 `markDirty()`，
  不能把所有 monitor/sceneChanged 通知映射为 dirty。
- `SceneManager3D::setSceneChangedCallback` 是单槽且已由 `SceneMonitor3D::watch` 占用；
  dirty 观察必须复用 monitor 的变更信号并配合内容版本/显式标记，不得抢占该回调。
- 每个维度的 dirty 按“该维度是否有未保存内容”分别保存；session.dirty 为两维的 OR。
  本批没有保存入口，因此只允许内容变更和撤销/重做更新，不提供“导出后清 dirty”。

#### E. 不复用整包 FileOperationRegistry

`FileOperationRegistry::registerAll()` 会注册 New/Open/Save/Exit、恢复等行为，
`doImportByFormat/doImportFilePath/doExport` 又是私有方法，lambda 还捕获 registry this。
因此：

- 不从 `CoreOperationRegistry` 或 `OperationRegistrar` 整包借用 root 文件注册；
- 抽出独立的**文档导入/导出应用服务**（或等价的明确公共入口），直接使用每文档
  ImportService/ExportService、文件对话框和错误提示；commandId 映射与 AprilX 现有
  `CadCommandPort` 对齐；
- 该服务不调用 `resetDocumentState`、不注册持久化命令、不清 dirty、不写最近文件；
- 若保留任何 registry 形式，其寿命必须长于文档 bus，且只暴露 import/export 注册，
  不得调用现有 `registerAll()`。

#### F. 导入必须在网格落地前确保 3D

仅按文件扩展名判断不够：混合文件或 `import_all` 可能在解析后才知道含 mesh。
`ImportService` 当前在 `hasMeshEntities` 时直接解引用 `m_sceneManager3D`。
每文档导入接线必须在该写入点之前提供“需要 3D”回调，由 Host 在 GUI 线程同步
`ensure3D()` 并补设 scene/edit 指针；无法创建时明确失败且不得解引用空指针。
2D-only 文件不强制创建 3D 子域。第 6.6 节中“最近文件、导入文档持久化”等与
12.6 冲突的回调一律不接；只接全局 dispatcher、错误/忙状态和必要的视图适配。

#### G. 2D 与 3D 算法都有任务闸门

- `AlgorithmRunner3D` 同样需要任务开始/恰好一次结束通知；不能只改 `AlgorithmRunner`。
- 3D 命令需要每文档 `AlgorithmRunner3D`，并核实/注册其 handler。
  当前 3D handler 注册入口为 `AlgorithmTaskRegistration3D::registerAll`，
  不能假设根 CompositionRoot 已注册全部 3D 算法。
- 不把 `MainWindow3D::algorithmRunner()` 或根 3D 窗口的 runner 当作文档执行器。
- 同步完成可能在 `runAsync` 返回前把计数归零；此时**不得在原调用栈直接析构 runner/context**。
  释放只投递到事件循环，并在真正删除前复查 closing、generation、视口状态和计数。
  完成回调不得捕获将被删除的 runner `this`；所需状态用 context/generation 安全表达。

#### H. Host 事件顺序与重绑条件

- `DocumentManager::closeDocument` 先发 `documentClosed(id)`，后更新活动索引。
  Host 在 closed 阶段只把该 id 标记 closing、移出可解析表并启动拆除；
  必须允许内部 teardown 按 id 找到 closing context，不能套用“exists 才返回”的公开解析规则。
- 新的活动 context 重绑以修正后的 `activeChanged` 为准；`documentChanged` 也会由标题、
  dirty、工具等触发，维度重绑必须比较实际 kind，不能收到任意 documentChanged 就重建观察者。
- `ensure3D()` 完成后必须发出该 context 的 3D 就绪通知，场景端口才能补挂 monitor；
  若 3D 已存在则不重复连接。

#### I. 测试目标与可控异步条件

- 现有 `AprilXLogicTests` 不链接 CAD 实现。Host 的纯身份/关闭/计数逻辑可与 CAD 组装分离，
  继续留在该测试目标；真实 `DocumentSceneContext/Cad*` 必须放入链接 CAD 的集成测试目标
  或隔离自检，不能靠把 .cpp 直接塞进纯逻辑测试来制造“已覆盖”。
- “算法运行中关闭”必须使用可控测试 handler/屏障（测试专用，不改在途后台 handler），
  不得依赖真实嵌套/填充算法的耗时和 sleep 碰时序。
- 自检需要明确的退出码与结果输出，并验证 context 实际析构计数；只打印日志不算通过。
- 全新构建目录先验证在途代码；若当前在途改动本身不可构建，先报告客观失败，
  不得通过降低断言或跳过相关测试继续推进。
