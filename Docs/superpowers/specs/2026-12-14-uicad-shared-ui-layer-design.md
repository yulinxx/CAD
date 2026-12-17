# UiCad：共享 CAD UI 层与客户定制接缝设计

- 日期：2026-12-14
- 状态：待用户批准
- 范围：UiShell 宿主、Main 共享 CAD UI、customers/April、customers/AprilX、构建与门禁
- 关联：
  - 2026-12-14 架构审查（低耦合 / LSP / SOLID）
  - `Docs/superpowers/specs/2026-12-14-april-aprilx-command-routing-design.md`（已批准）
  - `Docs/01-当前架构/UI定制.md` §8
  - `Docs/架构/UI算法分离与客户定制指南.md`
- 选定方案：A（共享 CAD UI 库 + 编译期客户模块）

## 1. 背景与意图

目标是**一套软件内核，多个客户 UI 版本**：算法、CAM、文件格式、场景编辑能力完全相同；客户差异只在 UI 布局、面板、交互入口和产品工作流。April 是 Widgets 单视口生产端，AprilX 是 QML 多文档 + 激光工作流，它们是同一内核的两个客户定制，不是两套产品内核。

当前 UI 层已经有正确的方向，但共享与客户之间的缝没有切干净：

| 层 | 位置 | 生产代码规模 | 现状 |
|---|---|---:|---|
| 通用外壳 | `UiShell/src` + `UiShell/include` | 5.8k 行 | 产品无关，profile 驱动窗口/区域/菜单/主题 |
| 共享 CAD UI | `Main/Src/UI` + `Main/Src/Composition` | 13.9k 行 | **没有独立 target**，通过 `CAD_CUSTOMER_UI_SOURCES` 编进当前客户库 |
| 共享 CAD 端口 | `UiShell/customers/_shared` | 2.4k 行 | 已共用视口适配器、命令执行、算法结果落库 |
| 客户 UI | `customers/April` / `customers/AprilX` | 6.3k / 6.1k 行 | 面板、QML、组合根、产品工作流 |

主要问题不是“代码重复”，而是**owner 不清**：

1. 共享 CAD UI 由“当前客户”持有，谁都不能独立测试它，也不能保证它不写客户分支。
2. 两个客户各自复制 `ApplicationCompositionRoot` 的接线（`April/CustomerModule.cpp:242-247`、`AprilX/CustomerModule.cpp:338`、`AprilX/composition/CadComposition.h`）。
3. 客户目录直接 include Engine，门禁无法把“客户不碰算法”变成可执行规则。
4. 共享层里还有硬编码的 April 品牌字符串（`Main/Src/UI/Services/FileDialogService.cpp:93,98`、`Main/Src/UI/Safety/EmergencyStopController.cpp:20-41`、`Main/Src/Composition/FileOperationRegistry.cpp:562`、`Main/Src/Composition/ViewCaptureService.cpp:46`），第二个客户会直接看到错误品牌。
5. `Main/CMakeLists.txt:133-156` 用源码清单把 UI/Composition 分给客户，`UI_CUSTOMER` 又在 configure 期二选一；新增客户只能继续复制这套接线。

本设计要把“共享 CAD UI”变成一个真正的模块，把客户层压到只写 UI 差异。

## 2. 目标

1. 新增 `UiCad` 目标，作为**唯一**共享 CAD UI 层，拥有场景文档、选择、属性、命令注册/执行、撤销、导入导出、视口适配和标准 CAD 组合根。
2. `UiShell` 保持产品无关：不得 include `UiCad`、Engine、UI2D/UI3D 或 `customers/*`。
3. `customers/April` 与 `customers/AprilX` 只保留本客户的 UI：面板、QML、`ui.json`、命令映射、产品工作流（多文档/激光等）。
4. 标准 CAD 组合根只存在一份；客户不再各自 `new ApplicationCompositionRoot` 或复制装配顺序。
5. 客户层不再直接 include `Engine*` / `FileIO` / `CAM` / `Hardware`；需要 CAD 能力时走 `UiCad` 的窄接口。存量 April 的 `UI2D/UI3D` 控件依赖保留，但不得新增 Engine 直接依赖。
6. 共享层不再出现 `April` / `AprilX` 产品分支；品牌、文件过滤器、截图目录等从 profile/brand 或客户注入的 `ProductInfo` 读取。
7. 新增客户 = 新增 `customers/<id>/` + `ui.json` + 面板实现；不需要改 `UiCad` 或 `UiShell` 核心。
8. 两个客户都能在各自构建配置下编译、通过门禁和现有测试；行为不变。

## 3. 非目标与反目标

### 非目标

- 不做运行期客户插件（方案 B）；不引入 ABI 稳定的客户 DLL 加载。
- 不做纯 JSON/QML 数据化客户包（方案 C）；本批仍允许客户写 C++ 面板。
- 不合并 2D/3D `CommandCatalog`、`OperationBus`，不重写算法，不改变文件格式。
- 不重构 `DocumentSceneStore`、AprilX 多文档生命周期、激光状态机；它们留在客户层，只把调用的 CAD 能力换成 `UiCad` 接口。
- 不清理 `UI2D/UI3D` 公共头里既有的 Engine 类型泄漏；那是另一批（架构审查 C2/C3）。本批只冻结直接 include。
- 不新增第二个共享命令执行总线；已批准的 `CadCommandExecution` 设计继续有效。

### 反目标

- 如果完成后客户目录仍能直接 `#include "Engine/..."`，本设计失败。
- 如果 `UiCad` 里出现 `April` / `AprilX` 分支，本设计失败。
- 如果两个客户仍需各自复制 `ApplicationCompositionRoot` 的装配顺序，本设计失败。
- 如果为了过门禁而放宽断言、删除测试或扩大 allowlist，本设计失败。

## 4. 约束与既有决策

1. **命令路由设计已批准**：`2026-12-14-april-aprilx-command-routing-design.md` 明确该批“不新增静态库，共享源码按现有方式编入客户目标”。本设计不推翻它；本设计是它之后的**owner 迁移**。命令执行模块仍不单独建库，只是随 `UiCad` 一起编译。实施顺序建议：命令路由批次先落地或先冻结其源文件清单，再做 `UiCad` 提取。
2. **UI 定制文档的方向**：`Docs/01-当前架构/UI定制.md` §8 已记录“每客户独立仓库 + 插件 DLL”作为长期方向；本设计只做 A，不否定 B，B 仍是后续选项。
3. **构建形态**：`UI_CUSTOMER` 是 configure 期单值（`UiShell/cmake/UiProjectDefaults.cmake:58`）。A 下每个客户一个构建/安装包；CI 用矩阵覆盖 April 与 AprilX。
4. **技术栈**：C++17、Qt6、CMake 4.3+；沿用现有 DLL 边界与导出宏，本批 `UiCad` 先做 STATIC，不新增跨 DLL ABI。
5. **门禁现状**：`UiLayerCheck` 与 `UiBoundaryCheck` 当前是红的（18 条 / 4 条）。阶段 0 必须先建立可信绿基线，否则无法判断迁移回归。
6. **不改他人工作区**：当前工作区有未提交改动（`UiShell/customers/AprilX/...`、`Main/Src/CAM/...` 等）。实施时以最新工作区为准，不覆盖未提交修改。

## 5. 方案比较

### A. 共享 CAD UI 库 + 编译期客户模块（已选）

- `UiCad` 作为共享 CAD UI 目标；`UiShell` 是通用宿主；每个客户一个构建/安装包。
- 优点：改动可控、无 ABI/插件复杂度、April 的 Widgets 与 AprilX 的 QML 都能保留；共享层第一次有独立依赖边界和测试面。
- 缺点：新增客户仍要编译；一个安装包不能切换客户。

### B. 共享 CAD UI + 运行期客户插件

- 一个宿主 EXE，按配置/许可证加载 `Ui<Customer>` DLL。
- 优点：一个安装包服务多客户。
- 缺点：`CustomerModule` 现在是裸指针 + `QList/QString`，跨 DLL 需要 ABI 稳定、版本握手、Qt 插件生命周期；风险和工作量明显更大。

### C. 共享 CAD UI + 数据化客户包

- 客户差异只放 `ui.json` + QML + 主题/图标/翻译。
- 优点：最适合数十个只换 UI 的客户。
- 缺点：April 的 Widgets 面板和深交互逻辑无法纯数据表达；需要稳定的 QML/JS 客户 API。

**选择 A**：先把共享层和客户层的缝切开。A 的接口设计要为 C 留出“客户只提供数据/QML”的路径，但不在本批实现 B/C。

## 6. 选定设计

### 6.1 目标结构

```text
UiShell/                 通用外壳：窗口/区域/菜单/主题/语言/profile
  include/UiShell/Contract/
  src/

UiCad/                   共享 CAD UI（新）
  include/UiCad/         客户与测试可用的公共接口
  src/                   场景文档、选择、属性、命令、撤销、导入导出
  src/Composition/       标准 CAD 组合根（唯一 new 引擎服务的地方）
  ports/                 视口适配器、场景绑定、结果落库等共享端口
  commands/              共享命令执行（CadCommandExecution）
  Test/                  UiCad 自身测试

customers/
  April/                 Widgets 单视口：ui.json + 面板 + 命令映射
  AprilX/                QML 多文档 + 激光：ui.json + QML + 命令映射
  <future>/              只写 UI 差异，不改 UiCad/UiShell
```

依赖方向：

```mermaid
flowchart TB
    CUST["customers/April · AprilX · future"]
    SHELL["UiShell（通用外壳）"]
    CADUI["UiCad（共享 CAD UI）"]
    APP["CadApplication（非 UI 应用服务）"]
    ENGINE["Engine / CAM / FileIO / Render"]

    CUST --> SHELL
    CUST --> CADUI
    CADUI --> APP
    APP --> ENGINE
    SHELL -. "只依赖 UiContract，不依赖 UiCad" .-> CADUI
```

规则：

1. `UiShell` 不得 include `UiCad`、`Engine*`、`UI2D/UI3D`、`customers/*`。
2. `UiCad` 不得 include `customers/*`、`UiShell/src`，不得出现 `April` / `AprilX` 分支。
3. `customers/*` 不得直接 include `Engine*` / `Engine2D/3D` / `FileIO` / `CAM` / `Hardware`；只能依赖 `UiCad` 公共接口、`UiShell/Contract` 和 Qt。
4. `CadApplication` 不得反向依赖 `UiCad` / `UiShell` / `customers`。
5. 只有 `UiCad` 可以 `new` Engine/CAD 服务；客户通过 `UiCad` 的 `Services` 取能力。
6. 算法调用只经过 `AA::IAlgorithmService`；客户不直接调用 Engine 算法。

### 6.2 模块职责

**UiShell（不变）**

- 窗口框架、区域、Dock、菜单树、主题、语言、profile 解析、面板生命周期。
- 只认识 `UiShell/Contract/*`；不认识具体 CAD 服务。
- 继续使用 `AA::CustomerModule` 作为客户装配描述，但不再让客户把 CAD 组合根塞进 Shell。

**UiCad（新）**

- 拥有 `Main/Src/UI` + `Main/Src/Composition` 的职责：
  - 2D/3D 场景文档、选择、属性模型、场景树数据源；
  - 命令注册表、OperationBus、撤销/重做、导入导出；
  - 视口适配器、渲染视口创建、算法结果落库；
  - 标准 CAD 组合根：`ApplicationCompositionRoot` 及 operation registries。
- 提供客户可用的窄接口（见 6.3），隐藏 `ApplicationCompositionRoot` 和 Engine 具体类型。
- 提供 `CadUi::ProductInfo`（应用名、组织、文件过滤器名、截图目录、品牌字段），不再硬编码 April。

**Customer（April / AprilX / future）**

- `ui.json`：区域、面板、菜单/工具栏、主题、语言。
- 面板/控件：April 的 Widgets 面板，AprilX 的 QML 面板与 `QmlPanelFactory`。
- 命令映射：本客户的 `ICommandCatalog` / `ICommandInvoker` / `ICommandSink`。
- 产品工作流：April 的单文档/单视口；AprilX 的多文档、`DocumentSceneStore`、激光状态机。
- 组合根只负责：创建 `CadUi::Runtime`、注入本客户的面板工厂/命令出口/产品端口、把 `CadUi::Services` 交给面板。

### 6.3 客户接缝

本批不重写 `AA::CustomerModule`，但把 CAD 能力从它里面“降下去”：

```cpp
namespace CadUi
{
    struct ProductInfo
    {
        QString applicationName;   // 替代硬编码 "April"
        QString organizationName;
        QString fileFilterName;    // 例如 "April 2D File"
        QString screenshotsSubdir; // 例如 "April/Screenshots"
    };

    class Services
    {
    public:
        virtual ~Services() = default;

        virtual AA::ICommandCatalog* commandCatalog() = 0;
        virtual AA::ICommandInvoker* commandInvoker() = 0;
        virtual AA::ICommandState* commandState() = 0;

        virtual ISelectionService* selection() = 0;
        virtual IUndoRedoManager* undoRedo() = 0;
        virtual IViewportFactory* viewportFactory() = 0;

        virtual IImportService* importService() = 0;
        virtual IExportService* exportService() = 0;

        virtual AA::IAlgorithmService* algorithmService() = 0;
        virtual IResultApplier* resultApplier() = 0;

        // 客户产品工作流需要的窄能力，按需增加；不暴露 ApplicationCompositionRoot。
    };

    class Runtime
    {
    public:
        static std::unique_ptr<Runtime> create();
        virtual ~Runtime() = default;

        virtual bool build(QMainWindow* hostWindow, const ProductInfo& info) = 0;
        virtual void attachShellRuntime(AA::IShellRuntime* shell) = 0;
        virtual Services& services() = 0;
        virtual void shutdown() = 0;
    };
}
```

说明：

- 具体接口名/方法可在实施时调整；关键是**客户只见 `Services`，不见 `ApplicationCompositionRoot` / `ApplicationCompositionRoot::instance()`**。
- `Runtime` 由客户 `CustomerModule.cpp` 创建并挂在 `CustomerModule::owner` 上；`build()` 在宿主窗口可用后调用，`shutdown()` 在客户销毁前调用。
- AprilX 的 `DocumentSceneStore` 仍然在客户层，按文档持有 `UiCad` 服务；`UiCad` 不感知多文档。
- 现有 `AA::CustomerModule` 的 `algorithmService` / `cmdCatalog` / `cmdInvoker` 字段由客户从 `Services` 填入，Shell 的消费方式不变。
- `Services` 的公共头不得出现 `Engine*` / `ApplicationCompositionRoot*`；只允许 `UiContract`、`UI/Common` 窄接口和 Qt 值类型。

### 6.4 构建与目标

- 新目录 `UiCad/`，新目标 `UiCad`，初始 `STATIC`。
- `UiCad` 链接：
  - `PUBLIC`：`UiContract`（`UiShell/Export.h`、契约）、`UiDialogs`（共享对话框，按现有静态库用法）、Qt Widgets/Core/Gui。
  - `PRIVATE`：`CadApplication`、`UICommon`、`UI2D`、`UI3D`（`BUILD_UI3D` 时）、`Engine*`、`FileIO`、`CAM`、`Log`、`Utility`。
- `customers/April` / `customers/AprilX` 链接 `UiCad`，不再调用 `msUiAddSharedCadPorts()`，不再把 `Main/Src/UI` / `Main/Src/Composition` 编进客户库。
- `Main/CMakeLists.txt` 的源码分区改为：
  - `CAD_APPLICATION_SOURCES`：`CadApplication`（不变）。
  - `CAD_UICAD_SOURCES`：`Main/Src/UI` + `Main/Src/Composition`（迁移期由 `UiCad` 目标消费，最终物理移动到 `UiCad/`）。
  - `CAD_CUSTOMER_BOOTSTRAP_SOURCES`：`Main/Src/Startup`、`Main/Src/Common/AppInitializer.cpp`、`CrashHandlerBootstrap.cpp`（仍归客户，因为启动/许可/产品名是产品差异）。
- CMake 顺序：`Main` 定义 `CadApplication` → `UiShell` 定义 `UiContract`/`UiShell` → `UiCad`（在 `customers/*` 之前）→ 客户。
- `UiCad` 先 STATIC，避免新增 DLL 导出面；`UI_BUILD_SHARED` 下客户 DLL/EXE 各自静态链入一份，不跨模块共享单例。若未来需要 B，再把 `UiCad` 提为 SHARED。
- 现有测试：
  - `MainTests` 以及 `AprilXSceneDomainTests` 中手工编译的 `Main/Src/UI` / `Composition` 源码改为链接 `UiCad`，删除重复源清单。
  - `UiCad` 新增最小测试目标，验证它能不依赖 `UiShell`/`customers` 独立链接（可用现有服务做冒烟）。

### 6.5 门禁与棘轮

阶段 4 把架构约束变成可执行门禁：

1. `UiShell/cmake/CheckLayers.cmake`：
   - 新增 `UiCad` 层规则：`customers/*` 不得直接 include `Engine*` / `FileIO` / `CAM` / `Hardware`；
   - `UiCad` 不得 include `customers/*`，不得出现 `April` / `AprilX` 产品名；
   - `UiShell` 不得 include `UiCad` / Engine。
2. `Tools/check_ui_boundaries.py`：
   - 扫描范围加入 `UiCad/**`；
   - allowlist 从旧的 `Main/Src/...` / `UiShell/customers/April/commands/OperationCommandSink.cpp` 路径迁移到新位置；
   - 删除 stale 条目，保持 `--strict` 绿。
3. `CMake/UiEngineAccessRatchet.cmake`：
   - 客户目录的 Engine 直接 include 计数冻结为 0（April 存量先按文件白名单过渡，逐文件归零）；
   - `UiCad` 成为新的计数对象，设基线后只减不增；
   - `CMake/CheckDependencies.cmake` 的目标审计范围加入 `UiCad`，确保链接方向也被检查。
4. CI：
   - 新增 `UI_CUSTOMER=April` 与 `UI_CUSTOMER=AprilX` 两个构建/测试矩阵；
   - 两个配置都跑 `UiLayerCheck`、`UiBoundaryCheck`、`UiProfileCheck`、`UiTst`、`AprilXLogic`/`AprilXSceneDomain`（适用时）；
   - 不再用单客户结果宣称双客户通过。

### 6.6 品牌与产品信息中性化

共享层不得硬编码 April：

- `Main/Src/UI/Services/FileDialogService.cpp:93,98` 的 `"April 2D File"` / `"April Files"` → `ProductInfo::fileFilterName`。
- `Main/Src/UI/Safety/EmergencyStopController.cpp:20-41` 的默认组织/应用名与旧 `QSettings("April","April")` → `ProductInfo`；旧设置迁移逻辑保留，但键名可配置。
- `Main/Src/Composition/FileOperationRegistry.cpp:562` 的 `"Only April 2D files..."` → 品牌参数。
- `Main/Src/Composition/ViewCaptureService.cpp:46` 的 `"April/Screenshots"` → `ProductInfo::screenshotsSubdir`。

`ProductInfo` 由客户的 `CustomerModule.cpp` 从 `ui.json` 的 `brand` 段或 profile 读取后传入 `CadUi::Runtime::build()`。AprilX 不再显示 April 品牌。

## 7. 迁移阶段

每个阶段独立可合并、可回滚；每阶段结束都必须双客户构建 + 门禁绿。

### 阶段 0：基线转绿（必须先做）

1. 修 `UiLayerCheck`：
   - `AlgorithmSchema.h` / `AlgorithmTypes.h` 的 `std::function` / `std::shared_ptr`：二选一——加进 `CheckLayers.cmake` 的显式例外并写明“仅传递函数对象/智能指针”，或把回调/载荷移到 adapter。不要留着红。
   - `main/CMakeLists.txt` 的 `Main/Info.plist.in` 误报：修规则或排除非源码行。
   - `AprilX/CustomerModule.cpp` 的 `#include <QMainWindow>`：若客户层允许 QMainWindow，加入规则白名单；否则改为窄接口。
2. 修 `UiBoundaryCheck` 的 4 条：把 `QFileDialog` / `activeWindow` 移到 `IFileDialogService` 端口，或把 allowlist 路径更新到当前文件并记录 owner/stage。
3. 加 CI 双客户矩阵，确保基线是“两个客户都绿”。
4. 产出一份当前 `rg` 计数基线：客户目录 Engine include 数、`ApplicationCompositionRoot` 引用数、`UiCad` 目标不存在。

**验收**：`UiLayerCheck` / `UiBoundaryCheck` / `UiProfileCheck` 全绿；April 与 AprilX 都能构建；记录未运行项（如 UiE2E）。

### 阶段 1：建立 `UiCad` 目标，不移动文件

1. 新增 `UiCad/CMakeLists.txt`，`add_library(UiCad STATIC ...)` 直接编译现有 `Main/Src/UI` + `Main/Src/Composition` + `UiShell/customers/_shared/{ports,commands}` 源文件。
2. `UiCad` 链接 `CadApplication`、`UiContract`、`UiDialogs`、Qt；`BUILD_UI3D` 时链接 `UI3D`。
3. `Main/CMakeLists.txt` 从 `CAD_CUSTOMER_UI_SOURCES` 中移除 UI/Composition；`customers/April` / `AprilX` 改为链接 `UiCad`。
4. 保持源码位置不变、include 路径不变；这一步只换 owner，不改行为。
5. 更新 `AprilXSceneDomainTests` 等手工源清单，改为链接 `UiCad`。

**验收**：双客户构建；现有测试与门禁通过；`nm`/`rg` 确认客户目标不再编译 UI/Composition 源。

### 阶段 2：物理移动到 `UiCad/`

1. `Main/Src/UI` → `UiCad/src/`；`Main/Src/Composition` → `UiCad/src/Composition/`。
2. `UiShell/customers/_shared/ports` → `UiCad/ports/`；`_shared/commands` → `UiCad/commands/`。
3. 建立 `UiCad/include/UiCad/` 公共头，只放客户需要的 `Services` / `Runtime` / `ProductInfo` / 窄接口；内部头留在 `src/`。
4. 更新 include 路径、`msUiAddSharedCadPorts` 调用点、测试源清单；删除 `_shared` 旧目录和兼容别名（或保留一个过渡期别名头）。
5. 物理移动单独提交，避免和行为变更混在一起。

**验收**：双客户构建；`rg 'Main/Src/UI|Main/Src/Composition' UiCad` 为空；客户目录不再引用旧路径。

### 阶段 3：收口标准组合根

1. 把 `ApplicationCompositionRoot` 的构建/注入顺序收进 `CadUi::Runtime`；删除客户层重复的 `attachCompositionRoot` / `buildAndWireCad` 装配逻辑。
2. April 的 `CompositionRootAdapter`、AprilX 的 `CadSceneBindingPort` / `CadLaserProcessPort` 改为从 `CadUi::Services` 取能力，不再持有 `ApplicationCompositionRoot*`。
3. 去掉生产路径对 `ApplicationCompositionRoot::instance()` 的依赖；`CadUi::Runtime` 持有实例，测试显式构造。
4. 硬编码 April 品牌改为 `ProductInfo`（6.6）。

**验收**：`rg 'ApplicationCompositionRoot' UiShell/customers` 只剩类型前置声明/无；两个客户行为一致；AprilX 显示自己的品牌。

### 阶段 4：门禁与棘轮收口

1. 加 6.5 的层规则、allowlist 迁移、ratchet 基线。
2. 客户目录 Engine 直接 include 归零；存量 April 暂时按文件白名单过渡，每个文件迁移后删除白名单。
3. CI 双客户矩阵成为阻塞门禁。
4. 更新 `UiShell/MIGRATION.md`、`UiShell/README.md`、`Docs/架构/UI算法分离与客户定制指南.md`，把“共享 CAD UI 在 Main”改为“UiCad”。

**验收**：新增一个空客户 fixture，只加 `customers/<id>/` + `ui.json`，不改 `UiCad`/`UiShell` 即可构建；双客户全绿。

## 8. 测试与验收

### 8.1 结构验收（可核对）

- `customers/April` 与 `customers/AprilX` 直接 `#include "Engine...` 数：迁移前 77（April 为主），迁移后 **0**；过渡期用文件白名单，白名单只减不增。
- 客户目录 `ApplicationCompositionRoot` 构造/持有：**0**。
- `UiCad` 之外 `new` Engine 服务的生产代码：**0**。
- `UiCad` 中 `April` / `AprilX` 产品分支：**0**。
- 新增客户 fixture 的构建：**1 个目录 + ui.json + 面板**，不改核心。

### 8.2 行为回归

- April：现有 `UiTst`、`MainTests`、`UiE2E`（25 场景，环境允许时）、`AprilShell` smoke。
- AprilX：`AprilXLogic` 16 项、`AprilXSceneDomain` 23 项、QML 冒烟/真实桌面验证（按 README 的未完成项如实报告）。
- 共享层：`UiCad` 最小链接/冒烟测试；`CadCommandExecution` 的 C01–C12、A01–A05、X01–X05 继续通过。
- 门禁：`UiLayerCheck`、`UiBoundaryCheck`、`UiProfileCheck`、`UiProfileDeployedCheck`、`UiExportCheck`（Windows）。
- 每个阶段使用全新构建目录，避免旧缓存掩盖问题；双客户分别构建，不用单客户结果冒充双客户。

### 8.3 性能与部署

- `UiCad` STATIC 不改变运行时部署形态；`UI_BUILD_SHARED` 下客户 DLL/EXE 仍按现有方式部署。
- 不新增运行期全局单例；`CadUi::Runtime` 的生命周期由客户 `owner` 管理。
- 构建时间允许上升（多一个静态目标），但不得通过关闭 unity/测试来换速度。

## 9. 风险与缓解

| 风险 | 缓解 |
|---|---|
| `UiCad` ↔ `UiShell` 循环依赖 | `UiCad` 只依赖 `UiContract`；宿主窗口用 `QMainWindow*` 注入，不 include `UiShell/src` |
| `UiCad` STATIC + `UiDialogs` STATIC 重复符号 | `UiCad` 作为唯一链接入口，`UiDialogs` 通过 `UiCad` PUBLIC/PRIVATE 传递；测试不重复编译 |
| 客户仍有 Engine 直接依赖（April 的 `CompositionRoot.cpp` 等） | 阶段 3 用 `Services` 窄接口替换；过渡期白名单逐文件归零 |
| 命令路由设计已批准“不新增静态库” | 本设计不重开该批；命令执行模块仍不单独建库，只随 `UiCad` 编译；实施顺序放在命令路由之后 |
| AprilX 多文档/激光逻辑被误迁进 `UiCad` | 明确留在客户层；`UiCad` 只提供单文档 CAD 服务与端口 |
| 硬编码品牌遗漏 | 6.6 列出 4 处已知点；阶段 4 用 `rg -n "April"` 复扫，客户可见文案由 `ProductInfo` 提供 |
| 门禁误报/allowlist 漂移 | 阶段 0 先修；allowlist 每次移动同步更新，`--strict` 检查 stale |
| 双客户 CI 时间翻倍 | 矩阵只跑必要目标；共享 `UiCad` 先编译一次（如构建缓存），不牺牲测试覆盖 |
| 物理移动导致 include 大面积改动 | 阶段 1 先换 owner 不移动；阶段 2 单独移动；每步双客户构建 |

## 10. 留待实施阶段的决定

- `UiCad` 目录/目标/命名空间最终命名（当前建议目录 `UiCad/`、目标 `UiCad`、命名空间 `CadUi`）。
- `UiCad` 公共头的最终接口粒度：`Services` 是否按命令/场景/文件/算法拆成 4 个窄接口，还是一次性 facade。
- `ApplicationCompositionRoot` 是整体搬入 `UiCad/src/Composition`，还是拆成 `UiCad` 内部实现 + 一个更薄的 `CadUiComposition`。
- `UiCad` 是 `STATIC` 起步还是直接 `SHARED`；本设计建议 `STATIC`，为 B 留后路。
- April 的 `UI2D/UI3D` 控件依赖在客户层保留到什么程度；是否需要为 April 单独保留一个 `UI2D` 白名单。
- `TestView`（`Main/Src/UI/TestView`，379 行）是留在 `UiCad`、迁到 April，还是删除。
- `CustomerModule` 是否在本批就拆成 `Command/View/Algorithm/Lifecycle` 四个子结构；本设计建议先不动，阶段 4 再评估。
- `UiCad` 测试目标的名称、CTest label、是否复用 `MainTests`。

这些决定不得扩大第 2 节的目标，也不得改变“客户只写 UI 差异、算法只经 `IAlgorithmService`”的边界。
