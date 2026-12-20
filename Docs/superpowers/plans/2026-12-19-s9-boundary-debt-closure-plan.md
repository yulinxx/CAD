# S9 边界债务收口 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 清零 `Tools/ui_boundary_allowlist.txt` 中 3 条客户层 S9 债务（April 拖放过滤器、AprilX 导入直连 QFileDialog/activeWindow），把文件对话框与拖放收口到 shell 机制。

**Architecture:** 两条独立管线共用一次接线改造：(1) UiDialogs 新增 `dialog.file.open` 默认对话框工厂，客户经 `IShellRuntime::openDialog` 取路径；(2) 契约新增 `AA::IFileDropHandler`，UiShell 新增 `DropEventRouter`（全应用唯一事件过滤器）由 `ShellRuntime` 持有，客户改 `setDropHandler` 注册。门禁脚本同步编码两条路径作用域，最后删 allowlist 3 行。

**Tech Stack:** C++17 / Qt 6.12 / CMake GLOB 构建 / QtTest（GUI 目标 offscreen）/ Python 门禁脚本

**Spec:** `Docs/superpowers/specs/2026-12-19-s9-boundary-debt-closure-design.md`（已批准；本计划与其冲突时以设计文档为准）

## Global Constraints

- 契约层 `IFileDropHandler` 只含 Qt GUI 类型；UiShell 不依赖 UiCad（依赖方向 UiShell←customers←UiCad）。
- 路由器不判断扩展名/mime：accept/ignore 一律由 handler 方法内部完成；DragLeave 恒返回 false。
- 对话框父窗口：客户一律传 `nullptr`，由 `ShellRuntime::openDialog` 回退 shell 窗口；客户代码不得出现 `QApplication::activeWindow()`。
- 常量集中在 `UiDialogs/FileDialogs.h`（`AA::filedialog`）：`kFileOpenDlgId="dialog.file.open"`、`Param::Title/Filter/InitialDir`、`Result::FilePath="filePath"`。
- 零 CMake 改动：UiShell src、dialogs、customers 均为 GLOB 自动收集；**测试目标**必须 `msUiAddTest` 显式注册，`GUI` 标志才链接 Widgets 并设 offscreen。
- `kUiApiVersion` 4→5，并同步 README 版本口径一行（IShellHost 扩方法惯例）。
- 门禁脚本改动与功能代码同任务提交，绝不留中间红态。
- 提交信息中文 + conventional 前缀（仓库惯例）。

## Review Focus

1. **QOpenGLWidget 子窗口不冒泡**：过滤器必须是 QApplication 级（不能退化成窗口级）；由真实窗口手工冒烟兜底（offscreen 无法验证）。
2. **handler 撤下/析构后不得再被转发**：`setDropHandler(nullptr)` 与 ShellRuntime 析构 reset 两条路径都要有测试。
3. **工厂未注册**：`openDialog` 返回 Cancelled；AprilX 侧 lambda 把"非 Accepted"一律映射为空串，不得崩溃。
4. **未注入回调的漏接线**：端口 `qWarning` + 返回 false（未处理），不得伪装成"用户取消"。
5. **`PanelHost` 窄转发器漏转发 `setDropHandler`**：面板经窄宿主注册时会静默 no-op，需转发断言。

---

## Task 1: 文件对话框工厂与默认注册

**Files:**
- Create: `UiShell/dialogs/include/UiDialogs/FileDialogs.h`
- Create: `UiShell/dialogs/src/FileDialogFactory.cpp`
- Modify: `UiShell/main/Launcher/AppBootstrap.cpp:103-105` 区域
- Modify: `Tools/check_ui_boundaries.py`（Rule 加 `paths`/`exclude_paths` 字段；`direct_dialog` 加 `exclude_paths=("UiShell/dialogs/**",)`）
- Test: `UiShell/tests/unit/Dialogs/tstFileDialog.cpp` + 注册

**Interfaces:**
- Produces: `AA::filedialog::kFileOpenDlgId`、`AA::filedialog::Param::{Title,Filter,InitialDir}`、`AA::filedialog::Result::FilePath`、`class AA::filedialog::FileDialogFactory final : public AA::IDialogFactory`（仅 `openDialog` 覆盖）。

- [x] **Step 1: 写失败测试** `UiShell/tests/unit/Dialogs/tstFileDialog.cpp`（镜像 `tstAboutDialog.cpp` 的 QTimer 关闭手法）：

```cpp
class FileDialogTest : public QObject
{
    Q_OBJECT
private slots:
    void paramsMapToDialogProperties();      // title/filter/initialDir 反映到 QFileDialog
    void acceptReturnsSelectedPath();        // Accepted → data["filePath"]
    void cancelIsRejectedWithoutPath();      // 取消 → Rejected，无 filePath
    void emptyParamsFallBackToAllFiles();    // 空 params → 不崩，过滤器非空
};
```

断言要点：`QTest::qWait`/`QTimer::singleShot` 遍历 `QApplication::topLevelWidgets()` 找到 `QFileDialog` 后先断言属性再 `accept()`/`reject()`。

- [x] **Step 2: 运行确认失败** `ctest --test-dir build-AprilX -R FileDialog --output-on-failure` → FAIL（目标未注册/文件不存在）。

- [x] **Step 3: 实现**：`FileDialogs.h` 声明常量与工厂类（对齐 `AboutDialogs.h` 的组织）；`FileDialogFactory.cpp` 直接构造 `QFileDialog`：设 `DontUseNativeDialog`，非空 title → `setWindowTitle`，非空 filter → `setNameFilter`（空 → `tr("All Files (*)")`），非空 initialDir → `setDirectoryUrl`，`exec()`；Accepted 且 `selectedFiles()` 非空 → `result.status=Accepted; result.data.insert(Result::FilePath, first)`，否则 `status=Rejected`。

- [x] **Step 4: 默认注册** `AppBootstrap.cpp`：about 注册两行之后加
`static AA::filedialog::FileDialogFactory kDefaultFileOpen; m_dlgReg->registerFactory(AA::filedialog::kFileOpenDlgId, &kDefaultFileOpen);`

- [x] **Step 5: 门禁豁免**：`check_ui_boundaries.py` 的 `Rule` dataclass 加 `paths: tuple = ()` 与 `exclude_paths: tuple = ()`；`scan()` 命中规则前按 fnmatch 过滤；`direct_dialog` 设 `exclude_paths=("UiShell/dialogs/**",)`。运行 `python3 Tools/check_ui_boundaries.py --report-all` 确认无新违规。

- [x] **Step 6: 注册测试目标并跑绿**：`UiShell/tests/CMakeLists.txt` 仿 AboutDialog 块加
`msUiAddTest(NAME FileDialog SOURCES unit/Dialogs/tstFileDialog.cpp LIBS ${UI_DIALOGS_TARGET} LABELS unit GUI)`。
`ctest -R FileDialog` PASS。

- [x] **Step 7: Commit** `feat(ui-dialogs): 新增 dialog.file.open 默认文件对话框工厂`

## Task 2: drop 契约 + DropEventRouter + ShellRuntime 装配

**Files:**
- Create: `UiShell/include/UiShell/Contract/IFileDropHandler.h`
- Create: `UiShell/src/Assembly/Runtime/DropEventRouter.h` / `.cpp`
- Modify: `UiShell/include/UiShell/Contract/IShellHost.h`、`UiShell/src/Assembly/Runtime/ShellRuntime.{h,cpp}`、`UiShell/include/UiShell/Contract/IApiObject.h`（4→5）、`UiShell/README.md`（版本口径）、`Tools/check_ui_boundaries.py`（`drop_event_filter` 设 `paths=("UiShell/customers/**",)`）
- Test: `UiShell/tests/unit/Assembly/tstDropEventRouter.cpp` + 注册

**Interfaces:**
- Produces: `AA::IFileDropHandler`（4 个纯虚，签名见设计 §3.2.1）；`AA::IShellHost::setDropHandler(IFileDropHandler*)` 默认空实现；`DropEventRouter::setHandler(IFileDropHandler*)` / `handler()` / `eventFilter` 转发；`ShellRuntime::setDropHandler` 覆盖；具体类访问器 `DropEventRouter& ShellRuntime::dropRouter()`（不上接口，`info()` 先例）。
- Consumes: Task 1 的门禁 `paths` 字段。

- [x] **Step 1: 写失败测试** `tstDropEventRouter.cpp`（GUI 目标）：

```cpp
void passthroughWithoutHandler();      // 无 handler：DragEnter/Drop 返回 false，事件原样
void handlerConsumesSupportedDrop();   // handler 返回 true → 过滤器 true；DragLeave 恒 false
void stopForwardingAfterReset();       // setHandler(nullptr) 后不再转发
void nonDragEventsPassThrough();       // QEvent::MouseMove 等返回 false
void handlerIsNotOwned();              // 路由器析构不 delete handler
```

用 `QDragEnterEvent(QPointF(), Qt::CopyAction, new QMimeData with urls, QPointF(), Qt::NoButton)` 直接构造事件调 `router.eventFilter(nullptr, &e)` 断言。

- [x] **Step 2: 运行确认失败** `ctest -R DropEventRouter` → FAIL。

- [x] **Step 3: 实现契约与路由器**：`IFileDropHandler.h`（前向声明四种 Qt 事件类）；`DropEventRouter`：构造时 `if (QCoreApplication* app = QCoreApplication::instance()) app->installEventFilter(this);`（为空静默跳过，注释写明"ShellRuntime 只应在 GUI 线程构造"）；`eventFilter` 按 DragEnter/Move/Drop 转发并返回 handler 的 bool，DragLeave 调 `handleDragLeave` 后恒返回 false，default 返回 false；析构自动移除过滤器（QObject 语义）。

- [x] **Step 4: IShellHost 扩方法**：加 `virtual void setDropHandler(IFileDropHandler* handler) {}`（引用 `showContextMenu` 的兼容默认实现先例，含注释）；`PanelHost` 加转发；`ShellRuntime` 加 override（委托 `m_dropRouter.setHandler`）、成员 `DropEventRouter m_dropRouter;`、析构里 `m_dropRouter.setHandler(nullptr);`、`dropRouter()` 具体类访问器。

- [x] **Step 5: 版本口径**：`IApiObject.h` `kUiApiVersion = 5`；README 版本说明行补"5 起 IShellHost 增加 setDropHandler"。

- [x] **Step 6: 门禁收窄**：`drop_event_filter` 设 `paths=("UiShell/customers/**",)`；`check_ui_boundaries.py` 与 `--strict` 均通过。

- [x] **Step 7: 注册测试并跑绿**：`msUiAddTest(NAME DropEventRouter SOURCES unit/Assembly/tstDropEventRouter.cpp LIBS ${UI_SHELL_TARGET} LABELS unit GUI)`；`ctest -R DropEventRouter` PASS。

- [x] **Step 8: Commit** `feat(ui-shell): 契约增 IFileDropHandler/setDropHandler，ShellRuntime 装唯一 drop 过滤器`

## Task 3: April 拖放接线

**Files:**
- Create: `UiShell/customers/April/ports/FileDropHandlerAdapter.{h,cpp}`
- Modify: `UiShell/customers/April/CustomerModule.cpp`（删 `installAppEventFilter()` 调用；`bindRuntime` 两分支注册/撤下；成员声明）
- Test: `UiShell/tests/Integration/tstInteraction.cpp` 增用例

**Interfaces:**
- Consumes: Task 2 的 `AA::IFileDropHandler` / `IShellHost::setDropHandler`；既有 `CadUi::FileDropHandler`（四个 handle* 方法签名不变）。
- Produces: `FileDropHandlerAdapter`（转发四方法到 `CadUi::FileDropHandler&`）。

- [x] **Step 1: 写失败测试**：`tstInteraction` 增 `aprilRegistersFileDropHandler`——`createCustomerModule()` + `buildRuntime(...)`（TestHelpers 现有助手）构造真实 `ShellRuntime`；`dynamic_cast<ShellRuntime*>(runtime.get())->dropRouter()` 断言 `handler()==nullptr`；驱动 `module.runtimeBinding->bindRuntime(runtime.get())`（先例 `tstE2E.cpp:389`）后断言 `handler()` 非空；`bindRuntime(nullptr)` 后断言回到 nullptr。

- [x] **Step 2: 运行确认失败** `ctest -R UiTstInteraction` → FAIL。

- [x] **Step 3: 实现**：`FileDropHandlerAdapter` 四方法原样转发；`CustomerModule.cpp` 删 L254 `installAppEventFilter()`；`ModuleParts` 增成员 `FileDropHandlerAdapter dropAdapter{fileDropHandler};`（声明在 `fileDropHandler` 之后）；`bindRuntime` 非空分支加 `shellRuntime->setDropHandler(&dropAdapter);`，nullptr 分支加 `shellRuntime->setDropHandler(nullptr);`。

- [x] **Step 4: 跑绿**：`ctest -R UiTstInteraction` PASS；`grep -rn installAppEventFilter UiShell/customers` 为空。

- [x] **Step 5: Commit** `refactor(april): 拖放过滤器改注册 shell drop handler`

## Task 4: AprilX 导入对话框接线

**Files:**
- Modify: `UiShell/customers/AprilX/ports/CadCommandPort.{h,cpp}`、`UiShell/customers/AprilX/CustomerModule.cpp`
- Test: `UiShell/customers/AprilX/tests/tstSceneDomainIntegration.cpp` 增用例

**Interfaces:**
- Consumes: Task 1 的 `AA::filedialog` 常量/工厂。
- Produces: `CadCommandPort::setImportDialogCallback(std::function<QString(const QString&, const QString&)>)`；`tryDispatchImport` 两条入口（无 filePath / Unmapped 回退）共用回调。

- [x] **Step 1: 写失败测试**：`tstSceneDomainIntegration` 增（镜像现有 `setImportDispatcher` 用例 L600-615 的构造方式）：
  - `importWithoutPathUsesInjectedDialogCallback`：回调返回路径 → 导入发生（沿用该用例的 store/context 夹具与计数断言）；回调返回空串 → 命令当"已处理"（返回 true）且不产生导入调用；
  - `importDialogCallbackUnwiredFailsLoud`：未注入回调 → `tryDispatchImport` 返回 false 且 `QTest::ignoreMessage(QtWarningMsg, ...)` 命中 qWarning。

- [x] **Step 2: 运行确认失败** `ctest -R AprilXSceneDomain` → FAIL（回调缝不存在）。

- [x] **Step 3: 实现端口**：`CadCommandPort.h` 加 `using ImportDialogCallback = std::function<QString(const QString&, const QString&)>;` + setter + 成员 `m_importDialog`；`CadCommandPort.cpp`：弹框处改为 `if (!m_importDialog) { qWarning().noquote() << "[AprilX/CadCommandPort] import dialog callback not wired"; return false; } const QString path = m_importDialog(spec->title, spec->filter);`；删 `#include <QFileDialog>` 与 `#include <QApplication>`（确认无其他使用）。

- [x] **Step 4: CustomerModule 注入**：`bindRuntime` 的 `#if APRILX_WITH_CAD_APPLICATION` 非空分支加
  `parts->cadPort.setImportDialogCallback([this](const QString& title, const QString& filter) { ... runtime->openDialog(AA::filedialog::kFileOpenDlgId, nullptr, {{Param::Title,title},{Param::Filter,filter}}) ... })`（Accepted→filePath，否则空串）；nullptr 分支 `setImportDialogCallback({})`；文件顶部加 `#include "UiDialogs/FileDialogs.h"`。

- [x] **Step 5: 跑绿**：`ctest -R AprilX` PASS；`grep -n "QFileDialog\|activeWindow" UiShell/customers/AprilX/ports/CadCommandPort.*` 为空。

- [x] **Step 6: Commit** `refactor(aprilx): 导入对话框改走 shell dialog.file.open 端口`

## Task 5: 债务登记清零

**Files:**
- Modify: `Tools/ui_boundary_allowlist.txt`（删 3 行）

- [x] **Step 1: 确认零命中**：`python3 Tools/check_ui_boundaries.py --report-all | grep -E "customers/(April|AprilX)"` 应只剩……为空（3 行对应违规已全部消失）；若仍有命中，回到对应任务修复，**不要**提前删行。
- [x] **Step 2: 删行**：allowlist 删 `April/CustomerModule.cpp|drop_event_filter` 与 `AprilX/ports/CadCommandPort.cpp|direct_dialog`、`|active_window` 三行。
- [x] **Step 3: 门禁验收**：`python3 Tools/check_ui_boundaries.py`（默认）与 `--strict` 均 OK（strict 会因 stale 条目失败，删行即验收）。
- [x] **Step 4: Commit** `test(gates): 清零客户层 S9 边界债务登记`

## Task 6: FileDropHandler 收敛 + 全量验证

**Files:**
- Modify: `UiCad/include/UiCad/Client/FileDropHandler.h`、`UiCad/src/Client/FileDrop/FileDropHandler.cpp`（删 `installAppEventFilter()`/`eventFilter()` 及其独有 include）

- [x] **Step 1: 删除**：两方法 + `m_appFilterInstalled` 成员 + 不再使用的 include（`QApplication` 等，编译警告为准）；确认全仓库 `installAppEventFilter` 生产命中为零（`UiCad/src/Client` 本就不在扫描根，但实现已无该方法）。
- [x] **Step 2: 回归**：`ninja UiAprilX AprilXLogicTests AprilXSceneDomainTests` + `ctest -R AprilX`（build-AprilX 树）。
- [x] **Step 3: April 侧验证**：`cmake --preset April`（冷构建树 build-April 不存在）→ `ninja UiApril` → `ctest -R "UiTst|UiLayerCheck"`。
- [x] **Step 4: 门禁全套**：`check_ui_boundaries.py`（默认+strict）、`UiLayerCheck`、`UiProfileCheck`、`UiProfileDeployedCheck` 全绿。
- [x] **Step 5: 打包**：`cd build-AprilX && /opt/homebrew/bin/cpack -C Release`，确认 dmg/zip 生成。
- [x] **Step 6: 真实窗口冒烟**（开发机手工，offscreen 不可替代）：cocoa 下拖文件入 April 窗口触发导入；AprilX 菜单导入弹出原生文件对话框，选中/取消两路径正确。
- [x] **Step 7: Commit** `refactor(uicad): FileDropHandler 移除自带过滤器安装（归属 shell）`

## Self-Review 记录

- Spec 覆盖：§3.1（对话框）→ T1+T4；§3.2（drop）→ T2+T3；§3.3（门禁/登记）→ T1/T2（作用域）+T5（删行）；§6 验证策略 → 各任务 Step + T6；§7 风险 → Review Focus。
- 类型一致：`setDropHandler(IFileDropHandler*)`、`setImportDialogCallback(std::function<QString(const QString&, const QString&)>)`、`AA::filedialog::kFileOpenDlgId` 全计划统一。
- 顺序约束：T3 依赖 T2（契约/路由器）；T4 依赖 T1（常量）；T5 必须最后于 T3/T4 之后；T6 最后。

## 执行结果（2026-12-20）

全部 6 个任务已提交：`0861fee9`（T1 对话框工厂）、`44bab4ed`（T2 drop 契约/路由器）、
`e931361e`（T3 April 拖放）、`14967531`（T4 AprilX 导入对话框）、`15c8baf2`（T5 债务清零）、
`854c6a97`（T6 FileDropHandler 收敛）。已随 `854c6a97` 推送 origin/main。

验证：AprilX 全量 ctest 106/106、April 全量 ctest 116/116；boundary 默认 + --strict /
UiLayerCheck / UiProfile 全绿；`installAppEventFilter` 全仓库零命中；cpack dmg+zip 生成。

### 已知 flaky（已定位根因，2026-12-20 修复）

此前"全新构建后首跑偶发失败、复跑即绿"的真身是 `UiTstFileDialog`：DialogProbe 的对话框
检索窗口只有 2s（200×10ms），并行 ctest 负载下 offscreen QFileDialog 出现慢于窗口 →
`exec()` 永不返回 → 300s 全局超时。已修复：检索窗口加宽到 30s、超时兜底 reject 放行
exec 并置 `timedOut` 显式失败。修复后 AprilX 并行全量连跑两次 106/106、April 116/116。
时间敏感候选用例（若后续仍有偶发再查）：`UICommonCommandKernelTests`（固定等待）、
`UiE2E`（唯一真 GUI 用例，CI 不跑）、`LicenseTests`（涉时钟）、`AsyncPipelineExecutorTests`。

### 真实窗口冒烟清单（✅ 全部通过，2026-12-20 用户在开发机验证）

启动参数：AprilX 本地联调需 `APRILX_SKIP_LICENSE_GATE=1`（正式发布走许可闸门）。
样例文件：`dist/smoke-assets/`（smoke-line.dxf / smoke-image.png / smoke-unsupported.txt）。

1. ✅ **April 拖放导入**（cocoa）：拖 `.dxf` 进 2D 视口内部（QOpenGLWidget 子窗口不冒泡场景）
   → 接受并导入；拖不支持的扩展名 → 不接受。
2. ✅ **AprilX 拖放导入**：拖 `.dxf`/位图 → 落入活动文档；位图按锚点导入。
3. ✅ **AprilX 导入对话框（选中路径）**：File → `file.import_dxf` → 弹出
   "Import DXF / DXF (*.dxf)" 对话框（挂在主窗口下）→ 选文件 → 导入成功。
4. ✅ **AprilX 导入对话框（取消路径）**：同上 → 取消 → 命令视为已处理、无导入、无报错。
5. ✅ **父窗口**：对话框均挂在宿主主窗口下，未独立漂浮。

后续：同场景已补 UiE2E 自动化（合成 drop + 驱动对话框选中/取消），一条命令可回归。
