# S9 边界债务收口设计：文件对话框端口化 + shell drop target

- 日期：2026-12-19
- 状态：待评审（builder-check 意见已并入）
- 关联任务：`Docs/superpowers/plans/2026-12-19-s9-boundary-debt-closure.md`
- 关联规则：`Docs/01-当前架构/UiShell框架迁移-M7-M10设计.md` §2.5（UI 层禁止事项）/§4.2（允许的例外）

## 1. 背景与目标

`Tools/ui_boundary_allowlist.txt` 中客户层仅剩 3 条 S9 债务：

| # | 文件 | 规则 | 现状 |
|---|---|---|---|
| 1 | `UiShell/customers/April/CustomerModule.cpp` | `drop_event_filter` | 客户模块直接调 `CadUi::FileDropHandler::installAppEventFilter()` 装应用级事件过滤器兜底拖放 |
| 2 | `UiShell/customers/AprilX/ports/CadCommandPort.cpp` | `direct_dialog` | 导入无路径时直连 `QFileDialog::getOpenFileName` |
| 3 | 同上 | `active_window` | 对话框父窗口取 `QApplication::activeWindow()` |

目标态（M7–M10 设计 §2.5 已定）：不直连 `QFileDialog`/`QApplication::activeWindow()`，统一走
`IShellRuntime::openDialog` 或对话框端口；不装应用级事件过滤器兜底拖放，由 shell drop target 接管；
父窗口由 shell/调用方传入。

**非目标**：AprilX 的 QML 拖放导入（当前不存在拖放入口，不在债内）；导出/保存对话框（本次只做导入需要的
file-open）；`UiCad/src/Client/FileDrop/FileDropHandler.cpp:196` 的 `activeWindow`（UiCad/src/Client 不在
门禁扫描根内，属共享层，与本次无关——注意区分"allowlist 3 行清零"与"全仓库 activeWindow 残留清零"，
本次只承诺前者）。

## 2. 现状勘察结论（事实，已经 builder-check 复核）

- 对话框机制完整：`AA::IShellHost::openDialog(dialogId, parent, params)` → `ShellRuntime::openDialog`
  （`ShellRuntime.cpp:429-433`，parent 为空时回退 `m_shellView->window()`）→ `DialogController::openResult`
  → 注册表找工厂 → `IDialogFactory::openDialog(parent, resolveParams(params))`。
  边界情形：`attachWindow` 之前 `shell()->window()` 为空，回退也是空父窗口——原生对话框无父窗口弹出，
  可接受；运行期导入场景都在 attach 之后，无碍。
- 默认只注册 `dialog.about`（`AppBootstrap.cpp:103-105`）；UiDialogs 只有 About/SchemaParameter 两类，
  **无文件对话框**；dialogId 无集中常量头（先例：`AA::about::kAboutDlgId` 随工厂头
  `UiDialogs/AboutDialogs.h` 发布）。
- April 导入已合规：`OperationCommandSink.cpp:89-94` 走 `files().dispatchImportCommand(commandId, nullptr)`
  → `FilesAdapter` → `CadServices` 回调（`CadServices.cpp:639-659`，父窗口 nullptr 透传）→
  `FileDialogService`。注意：当前链路父窗口实际是 **nullptr**，组合根 `mainWindow()` 只用于 runtime.build，
  与导入对话框无关（旧计划文档的设计文字与此不符，以实现为准）。AprilX 缺的是这条链路的客户侧等价物。
- 拖放：UiShell 内**文件拖放四类事件**（DragEnter/Move/Leave/Drop、setAcceptDrops）零命中
  （标题栏有无关的窗口拖动逻辑，不在本设计范围）；`FileDropHandler`（UiCad/Client）是共享实现，
  装 app 级过滤器有真实技术理由（QOpenGLWidget 原生子窗口不冒泡）。**shell 侧 drop target 尚不存在**，需新建。
- `installAppEventFilter` 全仓库生产命中仅两处：April 客户调用 + FileDropHandler 自身定义；测试零引用。
- 门禁扫描根含整个 `UiShell` 与 `UiCad/src/{UI,Composition,Startup,Common}`、`UiCad/{ports,commands}`、
  `UiCad/src/Services`、`Main/Src/{Runtime,License,Common}`；**`UiCad/src/Client` 不在扫描根**。
  规则无路径作用域字段（见 §3.3）。
- 测试设施：对话框链路有 `tstDialogRegistry`/`tstInteraction`（fake 工厂 + `createDialogRegistry()`）
  与 `tstModalDialog`；测试目标在 `UiShell/tests/CMakeLists.txt` **逐目标显式注册**（`msUiAddTest`，
  `GUI` 标志控制 Widgets 链接与 offscreen 平台）；`tstDialogRegistry` 用 `QTEST_GUILESS_MAIN`。

## 3. 方案（已选定）

### 3.1 文件打开对话框收口（B-1 方案 1：shell 对话框注册表路线）

1. **UiDialogs 新增文件对话框**：`dialogs/include/UiDialogs/FileDialogs.h` 声明
   `AA::filedialog::kFileOpenDlgId = "dialog.file.open"`、参数键 `AA::filedialog::Param::Title/Filter/InitialDir`、
   结果键 `AA::filedialog::Result::FilePath`（常量组织对齐 `AA::about::kAboutDlgId` + `DialogParam` 先例）；
   `dialogs/src/FileDialogFactory.{h,cpp}`（样板同 `AboutDialogFactory`）。工厂直接构造 `QFileDialog`
   （不单设 FileDialog 类，YAGNI），并固定 `QFileDialog::DontUseNativeDialog` 选项——offscreen 可测、
   且与 shell 对话框皮肤化方向一致。
   - params：`title` / `filter` / 可选 `initialDir`（经 `DialogController::resolveParams` 做翻译与品牌注入）。
   - 结果三态语义：Accepted → `data["filePath"]` 为选中路径；Rejected（用户取消）/ Cancelled（工厂未注册，
     ShellRuntime 写 lastMessage）→ 无路径。**调用方只把 Accepted 当成功**，其余一律按"未选择"处理。
2. **默认注册**：`AppBootstrap` 在 about 旁注册 `kFileOpenDlgId`；客户可用同一 dialogId 注册覆盖
   （注册表语义：后注册覆盖先注册，`tstDialogRegistry` 已覆盖）。
3. **端口接线**：`CadCommandPort` 新增
   `void setImportDialogCallback(std::function<QString(const QString& title, const QString& filter)> cb)`；
   `tryDispatchImport` 弹框处改为 `m_importDialog ? m_importDialog(spec->title, spec->filter) : QString()`。
   - **两条入口都经过它**：`dispatch()` 在 `file.import*` 无 filePath（L109-111）与 Unmapped 回退
     （L113-118，filePath 可能非空）都会进 `tryDispatchImport`，回调对两者一致生效。
   - **未注入回调的默认语义（有意选择）**：`qWarning` 提示未接线并返回 false（未处理），**不**把"未接线"
     伪装成"用户取消"。生产由 CustomerModule 在 runtime 可用后必注入；测试沿用 `setImportDispatcher` 桩
     （短路在弹框之前，不受影响）。
   - 端口移除 `QFileDialog`/`QApplication` include。
4. **CustomerModule 注入实现**：在 `bindRuntime`（runtime 可用之后）注入 lambda：
   `runtime->openDialog(kFileOpenDlgId, nullptr, {{Param::Title,...},{Param::Filter,...}})`，
   Accepted 时返回 `result.data.value(Result::FilePath).toString()`，否则空串。
   - 父窗口传 `nullptr`：由 `ShellRuntime` 回退 shell 窗口——"父窗口由 shell 传入"由此满足，
     `active_window` 债随实现一并消失（仅指本债；见 §1 非目标的残留区分）。
   - 空路径语义沿用现状（取消当已处理，返回 true）。
   - AprilX 注入点落在 `#if APRILX_WITH_CAD_APPLICATION` 守卫内（整个 CadCommandPort 接线都在其中）。

### 3.2 拖放收口（B-2 方案 1：shell 拥有 drop target）

1. **契约新增** `UiShell/include/UiShell/Contract/IFileDropHandler.h`：
   ```cpp
   namespace AA {
   class IFileDropHandler {
   public:
       virtual ~IFileDropHandler() = default;
       virtual bool handleDragEnter(QDragEnterEvent* event) = 0;
       virtual bool handleDragMove(QDragMoveEvent* event) = 0;
       virtual void handleDragLeave(QDragLeaveEvent* event) = 0;
       virtual bool handleDrop(QDropEvent* event) = 0;
   };
   }
   ```
   （纯 Qt GUI 类型，与契约层既有 QWidget/QPoint 先例一致；无 CAD/UiCad 依赖。）
2. **宿主注册点**：`AA::IShellHost` 增加 `virtual void setDropHandler(IFileDropHandler* handler) {}`
   （默认空实现，兼容既有实现/fake——与 `IShellHost::showContextMenu` 的兼容默认实现同一惯例；
   `createContextMenu`/`overlayHost` 是 IShellRuntime 上的先例，不混用）。
   - 影响面穷举：`ShellRuntime`（实现）、`ShellRuntime::PanelHost`（窄转发器，**一并加转发**，
     否则面板经窄宿主注册时静默 no-op）、测试 fake `ActionHost`/`StubShellHost`（吃默认实现，零改动）。
   - **契约版本**：`kUiApiVersion` 4→5（README 记载的惯例：IShellHost 扩方法要进版本说明），
     同步在 README 版本口径与 MIGRATION.md 记一行；指纹测试只断言字符串含当前值，自动适应。
   - `IShellRuntime : IShellHost`，客户经 `runtime->setDropHandler(...)` 调用天然成立。
3. **shell 侧路由器**：UiShell 新增 `DropEventRouter`（放 `UiShell/src/Assembly/Runtime/`，由
   `ShellRuntime` 持有；两目录均为 GLOB 自动收集，**零 CMake 改动**）：
   - 安装时机：ShellRuntime 构造期 eager 安装**唯一一个** `QApplication` 级事件过滤器；
     `QApplication::instance()` 为空时静默跳过（仿 `FileDropHandler.cpp:47-52` 的 guard），
     契约注明"ShellRuntime 只应在 GUI 线程构造"（现状所有 `createShellRuntime` 调用点均满足）。
   - 分发语义（精确）：路由器**只做转发**——DragEnter/Move/Drop 调 handler 对应方法并以其 bool 返回值
     作为过滤器结果（true=消费）；DragLeave 恒返回 false（与现有 FileDropHandler 对 Leave 的处理一致）。
     **accept/ignore 一律由 handler 方法内部完成**（现状 FileDropHandler::handleDragEnter/handleDrop
     内部自行 acceptProposedAction），路由器不判断扩展名/mime——"支持哪些文件"的知识留在客户侧
     FileDropHandler，shell 保持产品无关。
   - 生命周期：路由器只持有裸指针、逐事件判空，**不拥有** handler；`setDropHandler(nullptr)` 撤下；
     ShellRuntime 析构时 reset。生产时序恰好安全（AppBootstrap 先 reset shellRT 后 reset module），
     但按契约执行：客户 `bindRuntime(nullptr)` 拆线分支必须调 `setDropHandler(nullptr)`。
   - 观测缝：`DropEventRouter::handler()` 只读访问器（同 `ShellRuntime::info()` 先例，仅供测试与调试，
     不上 IShellHost/IShellRuntime 接口）；`ShellRuntime` 提供具体类访问器供集成测试断言注册状态。
4. **April 客户适配**：新建独立文件 `April/ports/FileDropHandlerAdapter.{h,cpp}`
   （`FileDropHandlerAdapter : AA::IFileDropHandler`，转发到客户持有的 `CadUi::FileDropHandler` 实例；
   独立文件是既定先例——`CommandStateBridgeRuntime` 就是为避免 CustomerModule.cpp 直接 include
   共享层头而设）。`CustomerModule.cpp` 删除 `installAppEventFilter()` 调用，改为在 `bindRuntime`
   非空分支 `runtime->setDropHandler(&adapter)`；`bindRuntime(nullptr)` 分支调 `setDropHandler(nullptr)`。
   - 时机说明：`createCustomerModule()` 执行时 runtime 必为 nullptr（`bindRuntime` 由 AppBootstrap
     之后回绑），所以注册必须挪进 `bindRuntime`——参照 AprilX `ApplicationCloseFilter`
     （`CustomerModule.cpp:74-107` + 167-191 的重试先例）。
   - 与既有窗口级过滤器不冲突：AprilX 的 `ApplicationCloseFilter` 装在宿主**窗口**上（Close 事件），
     与 app 级 drop 过滤器是不同层级，互不影响，不得误删。
5. **FileDropHandler 收敛**：`installAppEventFilter()`/`eventFilter()` 失去唯一生产读者后从
   `UiCad/include/UiCad/Client/FileDropHandler.h`/.cpp 删除（UiCad 公开面收敛；`CheckPublicHeaders`
   只查禁用词泄漏，无风险）。删除后跑 UiCadPublicHeaders + 全量 ctest。

### 3.3 门禁与登记调整

- `Tools/check_ui_boundaries.py`：`Rule` 增加 per-rule 路径作用域字段（默认全扫描根），两处使用：
  1. `drop_event_filter` 收窄到 `UiShell/customers/**`——规则原意是禁止**客户**装兜底过滤器；
     shell 拥有唯一过滤器是目标态（§3.2）。收窄后 UiShell/src 不再被该规则扫，这是有意的：
     代价是 shell 侧再装过滤器无人把守，用本设计"唯一过滤器"契约 + 测试约束。
  2. `direct_dialog`（与 `active_window` 无关）豁免 `UiShell/dialogs/**`——把 M7–M10 §4.2
     已声明的"对话框实现本身"例外编码进门禁（现状该例外只靠 allowlist 的 StartupSession 单条目先例，
     对话框库自身被扫到会直接违规，见风险 R1）。
- `Tools/ui_boundary_allowlist.txt`：删除本任务 3 行（April drop_event_filter、AprilX direct_dialog、
  AprilX active_window）——`--strict` 会对 stale 条目失败，删行即验收的一部分。StartupSession 的
  keep 条目不动。

## 4. 取舍记录

- **对话框为什么放 UiDialogs 而不是 UiCad FileDialogService**：§2.5 规定对话框归 shell；
  `FileDialogService` 自身是共享层 S9 债，客户再依赖它等于债搬家。
- **为什么不在 `IMultiDocumentHost` 上扩 import-with-dialog**：对话框能力属 shell 域；且与 Task A
  （façade 收口）正交——Task A 把 `tryDispatchImport` 的 store-direct 路径改道
  `multiDocument().importFile(...)` 时，本设计注入的对话框回调保持可用。
- **shell 过滤器 vs 窗口级 acceptDrops**：QOpenGLWidget 原生子窗口不冒泡是装过滤器的原始理由，
  窗口级方案无法覆盖，故保留过滤器但归属 shell。
- **被排除的更便宜方案**：把 `installAppEventFilter()` 从 April 客户挪进 UiCad 组合根自装，
  可零新契约达成"客户零调用"，但过滤器归属 CAD 能力库而非产品无关外壳，违反 §2.5"由 shell drop target
  接管"的既定方向，故不取。

## 5. 影响面（文件级）

新增：`UiShell/dialogs/include/UiDialogs/FileDialogs.h`、`dialogs/src/FileDialogFactory.{h,cpp}`、
`UiShell/include/UiShell/Contract/IFileDropHandler.h`、
`UiShell/src/Assembly/Runtime/DropEventRouter.{h,cpp}`、`April/ports/FileDropHandlerAdapter.{h,cpp}`、
`UiShell/tests/unit/Dialogs/tstFileDialog.cpp`、`UiShell/tests/unit/Assembly/tstDropEventRouter.cpp`
（均需 `msUiAddTest` 显式注册）。

修改：`AppBootstrap.cpp`（注册）、`IShellHost.h`（setDropHandler）、`ShellRuntime.{h,cpp}`（持有路由器 +
PanelHost 转发 + 析构 reset）、`IApiObject.h`（kUiApiVersion 4→5）、`CadCommandPort.{h,cpp}`（回调缝 +
去 QFileDialog）、`AprilX/CustomerModule.cpp`（bindRuntime 注入回调）、`April/CustomerModule.cpp`
（注册适配替代过滤器 + bindRuntime 拆线）、`FileDropHandler.{h,cpp}`（删过滤器安装）、
`Tools/check_ui_boundaries.py`（规则作用域 + dialogs 豁免）、`Tools/ui_boundary_allowlist.txt`（删 3 行）、
README.md / MIGRATION.md（版本口径一行）。

## 6. 验证策略

- UiDialogs：`tstFileDialog`（params→过滤器/标题映射、取消→Rejected、Accepted→`data["filePath"]`）。
- UiShell：`tstDropEventRouter`（GUI 目标，offscreen：无 handler 透传、有 handler 消费语义、
  setDropHandler(nullptr) 后停止转发、非 url 拖放不拦截；构造期 QApplication 已存在，eager 安装路径覆盖）。
- 既有对话框链路（`tstDialogRegistry`/`tstInteraction`/`tstModalDialog`）与 April 导入用例
  （`tstOperationCommandSink`）不回归。
- AprilX：`setImportDialogCallback` 桩用例（沿用 `setImportDispatcher` 同款桩风格，覆盖
  无 filePath 主入口与 Unmapped 回退两条入口；未注入回调 → qWarning + 返回 false 的新语义）。
- 门禁：`check_ui_boundaries.py`（默认 + `--strict`）全绿；`grep -rn installAppEventFilter
  UiShell/customers UiCad` 为空；UiLayerCheck / UiProfileCheck 通过。
- 真实窗口手工冒烟一次（offscreen 无法验证拖放，按 MIGRATION.md §0.5.1 惯例）：cocoa 下拖文件入
  April 窗口触发导入；AprilX 菜单导入弹出原生文件对话框、取消/选中两路径正确。
- 打包：`cmake --preset AprilX && cpack -C Release` 通过（延续上轮基线）。

## 7. 风险与回退

- `IShellHost` 增虚函数：PanelHost 同步转发、fake 吃默认实现；kUiApiVersion 4→5 同步口径。
- 拖放回归集中在真实窗口环境（QOpenGLWidget 子窗口），offscreen 不覆盖；按 §6 手工冒烟兜底。
- 全部改动为接线层，单提交可 revert 回债态（行为不变）。
- 与 Task A（façade 收口）的接口：`tryDispatchImport` 结构不动，仅替换"路径从哪来"；
  Task A 后续把 store-direct 改道 `multiDocument().importFile(...)` 时本设计注入的回调节留可用。
