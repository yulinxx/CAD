# Main → UiShell 迁移计划

> **状态唯一事实源：本文。** `Docs/01-当前架构/UiShell框架迁移.md` 只做摘要并回指本文。
>
> 当前状态（2026-12-08 更新）：M0–M6 已完成。M0–M4 的框架/脚手架（契约层、shell 运行时、
> `UiDialogs`、客户库、ports & adapters、命令适配）已落地；M3 修掉了栈上 adapter 悬空导致的
> 启动崩溃；M5 数据化已完成（profile 驱动品牌/关于框/六套主题/默认语言/外置资源）；
> M6 已把 `April` 生产入口切到 UiShell `AppBootstrap`，旧 UI 生产路径已移除；
> 当前树未保留 `UiCad/src/UI/Test/LegacyUI/`.
> 2026-12-01 在真实窗口环境（macOS / cocoa / Metal Apple M5）跑通完整 Step 0 baseline：
> 全目标构建 + `UiTst|UiLayerCheck` **28/28** + `UiE2E` + 冒烟，详见 §0.5.1；
> **M3/M4 自动化交互级验收已覆盖**：`UiE2E` 包含 2D 绘图、选择、变换、撤销，
> 菜单 / 工具栏 / 面板按钮 / 快捷键统一命令路径。
> 2026-12-01 收尾：3D 入口已接 `SceneDocument3D` / `CameraController3D`（`UiApril` 随
> `BUILD_UI3D` 打开编译开关），About 品牌参数改由 `ui.json` 的 `brand` 段提供，
> `UiE2E` 新增 3D 切换场景（共 25 个），详见 §6.2。
> **2026-12-08 当前复验**：`UiTst|UiLayerCheck` **40/40** + `UiE2E` + `AprilShell` smoke；
> 本次同时修复 `GroupModelTest.DocumentTransactionUndoDeleteRestoresGroupMembership`, `Engine2DTests`
> **1535 passed + 1 skipped**。全量 `UiShell` 迁移范围仍是 M0–M6；M7–M10 为独立设计草案。
> `SampleFrame/` 是只读参考工程，任何改动都不落到该目录。
>
> **2026-12-15 当前结构**：共享 CAD UI 由 `UiCad` 静态库持有（原 `Main/Src/UI` +
> `UiCad/src/Composition` + `UiCad/ports` / `UiCad/commands`），客户库（`Ui<客户>`）
> 只链接一份 `UiCad`；`UiShell` 是产品无关宿主，`Main` 只保留 `CadApplication` 能力库。
> 三层：`UiShell`（宿主）→ `UiCad`（共享 CAD UI）→ `customers/<id>`（UI 差异）。
> 公共头入口在 `UiCad/include/UiCad/`（`ProductInfo.h`、`Edit.h`、`Services.h`、`Runtime.h`、
> 领域头与 `Kit/*`、`Ports/*`）；新增客户 = `customers/<id>` + `ui.json` + 面板。
> 下文 M1–M6 中出现的 `AprilUi` / `AprilCore` 名称属于迁移过程的历史记录；
> M7–M10 仍是设计草案，见 `Docs/01-当前架构/UiShell框架迁移-M7-M10设计.md`。
>
> **2026-12-19 客户侧收口补漏**：删除 AprilX 三个 S3 空壳转发源（`ports/DocumentSceneStore.cpp` /
> `DocumentExportBinding.cpp` / `DocumentOperationBindings.cpp`，实现早已在 UiCad），
> `CustomerModule` / `CadComposition` / 测试中的 `AprX::` 别名用法改直 `CadUi::`；
> 清理 April/AprilX 注释中的旧框架措辞（AprilUi/AprilCore/旧框架自建菜单等）；
> 修正 `CMake/DeployQt.cmake` macOS `-qmldir` 选项内嵌双引号导致 cpack 失败的打包缺陷；
> 客户构建预设统一为大写开头的 `April` / `AprilX`（构建目录 `build-April*`）。
> 5 个 S3 别名转发头因 `CheckLayers` 内部头配额与公共接口缺口暂保留，最终移除见
> `Docs/superpowers/plans/2026-12-19-aprilx-s3-alias-layer-removal.md`；
> 客户侧 3 条 S9 边界债务收口见 `2026-12-19-s9-boundary-debt-closure.md`。
>
> **2026-12-20 S9 收口完成 + B2 端口读点收口**：文件对话框收口——UiDialogs 新增
> `dialog.file.open` 默认工厂，AprilX 导入无路径时经 `IShellRuntime::openDialog` 取路径
> （父窗口由 shell 解析）；拖放收口——契约新增 `AA::IFileDropHandler`/`setDropHandler`，
> UiShell `DropEventRouter` 持全应用唯一拖放过滤器，April/AprilX 注册契约适配器，
> `CadUi::FileDropHandler` 不再自装事件过滤器（S9 allowlist 客户条目清零）。
> B2 批次：端口 `setSceneStore`/`setConnected` 全删，改走公共窄接口 `UiCad::IActiveSceneAccess`
> （不透明句柄 `ActiveSceneHandle`），单测改注入桩。任务 A（S3 别名头移除）方向已落锤为
> 窄接口/façade，剩余项见其计划文档；`kUiApiVersion` 升至 5。验证：AprilX 106/106、
> April 116/116 全量 ctest；boundary/profile/layer 门禁通过；cpack dmg+zip 生成。
> 真实窗口冒烟清单见 `2026-12-19-s9-boundary-debt-closure-plan.md` 执行结果段（已通过；同场景已补 UiE2E 自动化 e2e28/e2e29）。
>
> **2026-12-21 P3/B1d：激光 startJob 去 Engine 化（cap→0）**：公共头 `UiCad/Laser.h` 取代
> `UiCad/Ports/LaserProcess.h`，新增 `LaserJobRequest{documentId, spec}`；`ILaserJobService::startJob`
> 与 `compileLaserPreview` 改按 `documentId` 由 UiCad 内部（`MultiDocService`）解析场景/图层，
> 公共头 `Eg::` cap 清零；`Services::laserJobs()` 改返回指针；B2 引入的 `ActiveSceneHandle`
> 类型擦除代价（`void*`）在激光链路消除；AprilX 端口/测试同步切换。
> `UiTstFileDialog` 探针改为事件驱动 + 看门狗兜底，消除偶发 300s 挂起。
> 验证：AprilX 106/106、April 116/116、boundary `--strict`、layer/profile/公共头探针全绿。
>
> **后续（同日）**：新增 `AprilXUiE2E` 真实窗口 E2E（AprilX 客户模块经 shell 装配启动，
> 断言初始文档页宿主真实 `RenderViewport2D`，并验证双视口下工具命令只落在活动文档视口）；
> AprilX 全量 107/107。
>
> **2026-12-12 客户层收敛**：`customers/April` 与 `customers/AprilX` 原本各有一份
> 约 1.9k 行的 CAD 端口实现（视口适配器 / 算法结果落库 / 视口 3D 服务），差异只有
> 命名空间。当时曾统一为 `customers/_shared/ports`（`CadPorts` 命名空间）单一实现，
> 两个客户都经 `msUiAddSharedCadPorts()` 编译它；客户目录只保留本客户的面板、
> 组合根与桥接接线。`Apr::` / `AprX::` 名称通过 `CadPortsAliases.h` 的命名空间别名
> 继续可用，新代码建议直接写 `CadPorts::`。
>
> **更正（2026-12-19）**：上述 `customers/_shared/ports` / `msUiAddSharedCadPorts()` /
> `CadPortsAliases.h` 是中途形态，随后随共享层整体并入 `UiCad` 而取消（见
> `acd2dea2 refactor(ui): consolidate UiCad shared layer and tighten customer boundaries`）。
> 当前树的实际形态：`CadPorts` 命名空间的共享端口实现在 `UiCad/ports/` 与
> `UiCad/include/UiCad/Ports/`，`customers/` 下只有各客户自己的面板、组合根与桥接接线，
> 不存在 `customers/_shared/` 目录。
>
> **2026-12-12 M7–M10 门禁 A/B 落地**：新增 `Tools/check_ui_boundaries.py`
> （禁止项扫描 + `Tools/ui_boundary_allowlist.txt` 债务登记）与
> `Tools/check_ui_profile.py`（与 `ProfileParser`/`ProfileValidator` 对齐的
> ui.json 校验，含源与部署副本 SHA-256 比对），注册为 ctest
> `UiBoundaryCheck` / `UiProfileCheck` / `UiProfileDeployedCheck`，并接入
> `ui-shell-baseline.sh`。UI JSON v3 与其余 M7–M10 行为仍是设计草案，见
> `Docs/01-当前架构/UiShell框架迁移-M7-M10设计.md`。
>
> 目标是把现有 `Main` 的 UI 外壳改成 SampleFrame 的架构：`UiContract` 契约层 +
> `UiShell` 运行时 + `UiDialogs` 共享对话框 + `customers/<产品>` 客户库 + 薄 EXE。

## 0. 策略：绞杀者，不推倒重来

现有 `UI + Main` 约 16.5 万行，直接删除重写的风险不可控。采用并行迁移：

1. 新外壳 `UiShell/` 先作为根工程子目录存在，旧 `April` 应用保持可运行；
2. 每迁移一块，就在新外壳里替换掉一块旧实现；
3. 全部功能对齐后，`April` 入口改为链接新外壳（M6 已完成）；旧 UI 生产副本已移除。
   当前树未保留 `UiCad/src/UI/Test/LegacyUI/`；`MainTests` 编译当前生产源与现有测试。

回滚方式：`-DBUILD_UI_SHELL=OFF` 回到未启用新外壳的构建形态；M6 后的完整生产回退需要恢复
   旧入口源文件与旧 UI 生产路径（均已删除，需从版本历史恢复）。

## 0.5 Step 0 基线（已验证，2026-11-27）

本节的命令是后续每个里程碑的**固定验收底线**；任何提交都必须保持它们全绿。
`UI_CUSTOMER=April` 显式指定是为了避免沿用旧缓存；当前 `UiShell/cmake/UiProjectDefaults.cmake`
的 `UI_CUSTOMER` 默认值本身就是 `April`，`UiShell/customers/` 下目前只有 `April` 一个客户
（SampleFrame 自带的 MantiSoft/GoodLaser/TyvokStudio 仍留在只读 `SampleFrame/customers/`）。
不指定 `UI_CUSTOMER=April` 在旧的 `MantiSoft` 默认配置下根本不会生成 `AprilShell` / `UiApril` 目标，
保留显式传参即可。

一键脚本（已固化进 `.github/workflows/ui-shell-baseline.yml`；脚本放在
`UiShell/ci/`，因为仓库的 `scripts/` 被 `.gitignore` 排除，放那里 CI 取不到）：

```bash
bash UiShell/ci/ui-shell-baseline.sh       # BUILD_DIR / BUILD_TYPE 可覆盖
```

等价的展开步骤：

```bash
cd <repo>
cmake -S . -B build -G Ninja -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=April -DBUILD_TESTS=ON
cmake --build build --target AprilShell UiApril AprilUi AprilCore April
cmake --build build               # 测试目标也要跟上配置变化，否则指纹用例会读到旧宿主值
ctest --test-dir build -R "UiTst|UiLayerCheck" --output-on-failure
python3 UiShell/ci/ui-shell-smoke.py
```

本机（macOS / Qt 6.12.0 / AppleClang 21 / arm64 / Release）实测结果：

| 项 | 结果 |
| --- | --- |
| configure（依赖方向审计 + UI→Engine include ratchet） | 通过 |
| `ninja AprilShell UiApril AprilUi AprilCore April` | 通过；产物 `build/bin_Qt6/shell/Release/AprilShell`、`libUiShell.dylib`、`libUiApril.dylib` |
| `ctest -R "UiTst|UiLayerCheck"` | **28/28 通过**（27 个 `UiTst*` + `UiLayerCheck`；另有独立 `UiE2E` 一项，不在本正则内） |
| 旧 `April`（`QT_QPA_PLATFORM=offscreen`） | 进入事件循环，未退出 |
| `AprilShell` 最小 profile 冒烟（`--profile=`，无 CenterView） | **通过**：进入事件循环；同时验证 `--profile` 命令行优先级 |
| `AprilShell` 完整 `ui.json`（offscreen） | 仍会崩在 `MetalSurface` 创建：offscreen 平台没有原生窗口，属环境限制，不是 UiShell 代码缺陷；offscreen 不能用于此项验收 |
| `AprilShell` 完整 `ui.json`（真实窗口，`QT_QPA_PLATFORM=cocoa`） | **通过**：进入事件循环，`MetalSurface` 正常创建（2026-12-01 复验，Apple M5）；见 §0.5.1 |
| `SampleFrame/` 只读 | 无 tracked 文件，且全目录 SHA-256 快照前后一致（456 个文件） |

Step 0 为使 April 满足共享集成测试契约，在 `customers/April/CustomerModule.cpp`
注册了共享默认 `dialog.about` / `dialog.sample.params` 工厂，并登记 `sample.run`
命令元数据；**不新增 CAD 功能、不改 shell 核心**。M3 运行时修复见 §3。

`AprilShell` 原先“profile 加载后立即崩溃”的**根因已定位并修复**：
`wireCompositionRoot()` 曾在栈上构造 `CompositionRootAdapter` 并把它（连同内部的
`DefaultViewportFactory`）注入 `AprilWorkbench`；函数返回后这些指针悬空，第一次
创建视口即跳到非法地址。现在 adapter 由 `ModuleParts.wiring` 长期持有，
`AprilWorkbench` 当时只经 `IViewportServices` / `ICadViewport::bindServices` 使用抽象视图，
不接触 `ApplicationCompositionRoot` 或具体算法对象（该注入链已在后续清理中删除，
适配查询留在 `CompositionRootAdapter`）。

全新的空 build 目录当前会卡在 vcpkg baseline（`versions/baseline.json` 在本地 vcpkg
提交中缺失），因此基线验收使用已配置好的 `build/`；该环境问题单独处理，不要误判为框架回归。

### 0.5.1 真实窗口环境复验（2026-12-01，macOS arm64 / Qt 6.12.0 / AppleClang / Metal Apple M5）

在**真实窗口**（`QT_QPA_PLATFORM=cocoa`，非 offscreen）下复跑：

1. `BUILD_DIR=build bash UiShell/ci/ui-shell-baseline.sh` 完整通过：configure →
   `AprilShell UiApril AprilUi AprilCore April` → **全目标构建** → `UiTst|UiLayerCheck` **28/28** → 冒烟 → `UiShell Step 0 baseline OK`；
   （先前文档称全目标构建被用户 WIP 阻塞，本次实跑通过；用户 WIP 仍在，未触碰；未重跑全量 `ctest`，§M6 末尾记录的 9~10 个无关失败不代表已消失。）
2. `ctest -R UiE2E` 通过。
3. 真实窗口冒烟（临时 runner，不改仓库；baseline 自带 `ui-shell-smoke.py` 默认仍走 offscreen，
   现可用 `SMOKE_QT_QPA_PLATFORM=cocoa` 覆盖，见 `UiShell/ci/ui-shell-smoke.py`）：
   - `AprilShell` + 最小 profile → 事件循环到达，无崩溃；
   - `AprilShell` + **完整 April profile** → 事件循环到达，**`MetalSurface` 正常创建**（此前仅 offscreen 崩，真实窗口不崩）；
   - 生产 `April.app` → 事件循环到达；`[Renderx] [metal] device ready: Apple M5`、24/24 管线、
     `createSurface`、`RenderWidget backend=Metal`、19 工具初始化、命令/场景接线完成、授权 trial 正常。
4. **真实人机交互级验收**（M3 2D 绘图/选择/变换/撤销；M4 菜单点击/快捷键同一命令路径）：已由真实窗口 `UiE2E` 自动化覆盖，见 §6.2。
5. 本轮修复的遗留问题见 §M6 末尾 2026-12-01 条目（`ruler.svg` 缺失等）。

## 1. M0 已完成的内容

| 项 | 结果 |
| --- | --- |
| 新子系统 | `UiShell/`（源码来自 SampleFrame，构建脚本已适配根工程） |
| 根工程接入 | `CMakeLists.txt` 新增 `BUILD_UI_SHELL`，默认 `ON` |
| 产物 | `build/bin_Qt6/shell/Release/MantiSoft`、`libUiShell.dylib`、`libUiMantiSoft.dylib`（M0 当时默认客户为 MantiSoft；现默认 `UI_CUSTOMER=April`，产物为 `AprilShell` + `libUiApril`，见 §0.5） |
| 测试 | M0 当时 24 个 Qt Test + `UiLayerCheck`，共 25 项全部通过（现已增至 `UiTst|UiLayerCheck` 28/28，见 §0.5） |
| 旧应用 | `April` 目标未改动；configure 的依赖方向审计仍通过 |

### 移植时修掉的三个问题

1. **CMake 子目录化**：不再调用 `project()`、不再加载 `../configure.cmake`，
   Qt/编译器/vcpkg 全部继承根工程；输出落到 `bin_Qt6/shell`。
2. **生成文件不在源码树**：`UiVsSourceGroup` 先过滤，再 `source_group(TREE)`，
   避免 `UiCustomerProfile` 生成的 `.qrc` 触发 configure 失败。
3. **跨 dylib RTTI**：根工程全局 `-fvisibility=hidden` 会让纯头文件接口的
   `dynamic_cast<IFoo*>` 在 macOS/Linux 上静默失败。外壳子目录改为
   `default` 可见性，导出面仍由 `Export.h` 控制。

## 2. 目标架构映射

| 旧实现 | 新实现 | 备注 |
| --- | --- | --- |
| `Main/main.cpp` + `Runtime/CADApplicationEntry` | `UiShell/main/main.cpp` + `AppBootstrap` | 薄入口 |
| `UiCad/src/UI/Workbench/WorkbenchWindow` | `customers/April` 的 `ICenterViewProvider` | 中央视图 |
| `UiCad/src/UI/Workbench/Workbench2D/3D` | `customers/April` 的中央视图实现 | 逐步搬迁 |
| `UiCad/src/UI/Services/UiServices` | `UiShell` 的 `ShellServices` + 客户持有 | 服务注入 |
| `UiCad/src/UI/ClientConfig/*.json` | `customers/April/ui.json` | profile 流水线 |
| `UiCad/src/UI/ClientConfig/UiBrandManager` | `ui.json` 的 `titleBar`/主题/资源 | 品牌数据化 |
| `UiCad/src/Composition/*Registry` | 客户 `ICommandCatalog` / `ICommandInvoker` | 命令表 |
| `UiCad/src/UI/Workbench/WorkbenchMenuManager` | `UiShell` 的 `MenuController` | 菜单 |
| `UI/Common/Src/Dlg/*` | `UiDialogs` 或客户对话框工厂 | 对话框 |
| `UI/Common/Src/ThemeManager` | `UiShell` 的 `ThemeController` + QSS | 主题 |
| `Main/Src/Runtime/LicensingBootstrap` | 客户模块 `createCustomerModule()` 前 | 授权 |

## 3. 里程碑

### M1：把现有 CAD UI 提取成库（已完成，2026-11-27）

目标：让新外壳能链接现有工作台，而不是重写。

**做法**（`Main/CMakeLists.txt`）：

- 从收集到的 `MAIN_APP_SOURCES`（已做 Test/Raster/CAM 过滤）里把
  `UiCad/src/UI/**` 切出 `APRIL_UI_SOURCES`，其余保留 `MAIN_APP_SOURCES`；
  切分前的完整列表保存为 `MAIN_ALL_SOURCES`，供 `MainTests` 仍然整体编译。
- 新增 `AprilUi` **STATIC** 库，源码为 `UiCad/src/UI/**`（已排除 `Test/`）。
- `April` 可执行目标改为：非 UI 源码 + 链接 `AprilUi`；`main.cpp` 不变。
- `April` 与 `AprilUi` 共用 `april_apply_app_target_settings()`，include、宏、
  链接依赖完全一致，避免编出 ABI 不一致的实现。
- `MainTests` 维持原样（编译全部源码，不链接 `AprilUi`），避免 UI 符号两份。

**已处理的坑**：

- **Q_OBJECT 头只能属于一个目标**：`ExampleCustomPanel.h` / `Workbench3D.h`
  从 `April` 移到 `AprilUi` 的源码，否则 moc 产物重复定义。
- **`Q_INIT_RESOURCE` / qrc**：qrc 仍只编进 `April` 与 `MainTests`；
  `AprilUi` 关闭 `AUTORCC`，资源在进程内共享，不需要重复注册。
- **Unity build**：`AprilUi` 与 `April` 分成两个 target 会重新分批；
  已确认 `-Werror` 下干净编译。
- **RTTI / 可见性**：`AprilUi` 设 `CXX_VISIBILITY_PRESET default`，与 `April` 一致。
- **`MainTests` 源集合**改用拆分前的 `MAIN_ALL_SOURCES`。

**验收（在临时 stash 掉无关的 `Engine` 子模块 WIP 后，用已提交的 Engine 状态验证）**：

1. `cmake -S . -B build` 配置成功；
2. `ninja April` / `cmake --build build --target April` **exit 0**，`AprilUi` 产出 `libAprilUi.a`；
3. `ninja MainTests` **exit 0**；`MainTests --gtest_filter='ViewportInputRegressionTest.*'` **28/28**；
4. `ctest -R "UiTst|UiLayerCheck"` **25/25**；
5. `April` 可启动（offscreen，正常初始化 DB / 语言 / 许可 / UI）；
   `nm -C April` 能看到 `WorkbenchWindow::*` 等 `AprilUi` 符号；
6. `Engine` 子模块 WIP 已 `stash pop` 恢复原样。

**注**：`MainTests` 仍编译全部源码（含 M6 起位于测试专用目录的旧 UI），未切到链接 `AprilUi`（见 §3 M6）。


### M2：建立 `customers/April` 客户模块（已完成，2026-11-27）

**做法**：

- `UiShell/customers/April/`：
  - `CustomerModule.cpp`：`createCustomerModule()` + `customerBuildFingerprint()`；
    `strId=april`、`strDisplayName=April`、`strProfilePath=:/UiApril/profile/ui.json`；
    `Q_INIT_RESOURCE(UiAprilProfile)`（静态链接兜底）；`centerView` 指向本客户实现。
  - `panels/PanelFactory.*`：`CenterView : AA::ICenterViewProvider`，M2 返回空 `QWidget`；
    **M3** 改为返回现有 CAD 工作台/视口宿主。
  - `ui.json`：version 2 最小集（titlebar / menubar / CenterView / StatusBar）。
- `UiProjectDefaults.cmake`：`UI_CUSTOMER` 增加 `April`；`UI_CUSTOMER_TARGET=UiApril`；
  customer 目录 `customers/April`；宿主 EXE 用 **`AprilShell`**（避免与 `Main` 的 `April` 目标冲突；M6 已同时把 `April` 生产入口切到同一 `AppBootstrap` 流程）。
- `UiApril`（`msUiAddCustomerLibrary`）链接 `AprilUi`（`if(TARGET AprilUi)`）。

**暂未做（后续里程碑）**：

- `commands/Commands.*`：`ICommandCatalog` / `ICommandInvoker` → 现有命令表（**M4 已完成**，见 §3）。
- `ui.json` 由 `configs/base.json` + `april.json` 转换（**M4 已完成**：8 菜单覆盖 base.json 全部 id；`panels` 仍为空，属 M5）。
- `assets/`、`translations/`（**M5**）。
- 完整资源注册：`AprilUi` 里的 `:/configs/...` 等 CAD 资源在 `April` 可执行目标注册；
  `AprilShell` 的 profile/translations/运行时资源在 **M6** 由 `UiShell/CMakeLists.txt` 的
  `AprilRuntimeDeploy ALL` 统一部署（M2 空中央视图不依赖它们，当时已可构建/启动）。
- 完整 exe 替换（**M6 已完成**）。

**验收（临时 stash `Engine` WIP，用已提交 Engine 状态；验证后已 `stash pop` 恢复 50 文件）**：

1. `cmake -S . -B build -DUI_CUSTOMER=April` 配置成功，`customer : April`；
2. `ninja UiApril` **exit 0** → `libUiApril.dylib`（链接 `AprilUi`）；
3. `ninja AprilShell` **exit 0** → `AprilShell`（新外壳 + 空中央视图，profile 外置到 `<exe>/profile/ui.json`）；
4. `AprilShell` offscreen 启动，加载 `UiAprilProfile`；
5. `Engine` 子模块 WIP 已恢复。

**注**：M1 里 `AprilUi` 已链接；M2 只验证 `UiApril` 可链接 `AprilUi`，CAD 视口/命令/资源在 M3/M4/M5 接入。

### M3：视口接入（已完成；自动化交互级验收见 `UiE2E`）

**做法**（`UiShell/customers/April`）：

- 新增 `panels/AprilWorkbench.{h,cpp}`：
  - `AprilWorkbench : AA::ICenterViewProvider`；
  - `createCenterView()` → `createCenterView2D` / `createCenterView3D`：
    - **2D**：返回现有 `RenderViewport2D`（`UiCad/src/UI/Render/RenderViewport2D.h`，`AprilUi`），
      注入 `setDocument` / `setSelectionService` / `setOperationBus` / `setLayerManager`，
      再 `initializeTools()`；`objectName=center.view`；
    - **3D**：返回现有 `Viewport3D`（`UiCad/src/UI/Render/UiViewport3D.h`，**类名是 `Viewport3D`，不是 `UiViewport3D`**），
      `setRenderer(std::make_unique<RenderWidget3DAdapter>())`、`setSceneDocument`、`setCameraController`、`initialize()`；
      未开 `BUILD_UI3D` 时保留调用点、退回空中央视图；
  - `ViewportKind { TwoD, ThreeD }`；
  - 视口所需服务由 `customers/April` 持有并注入：
    `UiServices`（七分组装配容器，`setUiServices` 同步 `workbench()`）、`WorkbenchServices`、
    `SceneDocument2D`、`SceneDocument3D`、`UiStateCenter`、`OperationBus`、`ISelectionService`、`LayerManager`、`CameraController3D`；
  - 与 `UiShell` 的 `AA::ShellServices` 互转：`populateShellServices()` / `applyShellServices()`；
  - 不重写工作台，复用 `AprilUi` 现有实现。
- `PanelFactory.h`：`CenterView : public AprilWorkbench`（M2 空 `QWidget` 已替换为 M3 视口宿主）。
- `CustomerModule.cpp`：`module.centerView` 指向 `CenterView`（即 `AprilWorkbench`）。
- `Main/CMakeLists.txt`：`AprilUi` 的 include 目录与 `UICommon/UI2D/Engine*/Engine3D` 链接改 `PUBLIC`，
  供 `customers/April` `#include "UI/..."`。

**真实 API 名（不重新发明）**：`RenderViewport2D`（`QWidget` + `UI::IViewportHost`）、`Viewport3D`、
`RenderWidget3DAdapter`、`UiServices`、`WorkbenchServices`、`SceneDocument2D`、`UiStateCenter`、`OperationBus`、`ISelectionService`。

**暂未做 / 本轮不保证**：

- **编译**：Step 0 已在当前 `Engine` 工作区状态下实测 `ninja AprilShell UiApril AprilUi AprilCore April` 通过；此项从“未验证”关闭。
- **启动崩溃**：已修复（adapter 生命周期，见 §0.5）；最小 profile 冒烟进入事件循环。
- **组合根**：`ApplicationCompositionRoot` 在 `UiCad/src/Composition`（不在 `AprilUi` 内）。
  `attachCompositionRoot()` 现在把 adapter / viewportFactory 交给 `ModuleParts.wiring` 持有，
  `wireCompositionRoot()` 经 `IViewportServices` 就绪查询并把 `SceneDocument2D` /
  `OperationBus` / `ISelectionService` / `LayerManager` 转发给 `DefaultViewportFactory`；
  不再有栈上悬空指针。
- **资源注册**：`AprilUi` 的 `:/configs/...` 等在 `April` 可执行目标注册；`AprilShell` 的
  profile/translations/运行时资源由 M6 的 `AprilRuntimeDeploy ALL` 部署。
- **验收**：`UiE2E` 覆盖 2D 绘图、选择、变换、撤销重做；真实窗口下通过。offscreen 无法创建 `MetalSurface`，不能作为此项验收环境。
- **`--profile`**：`StartupSession` 现支持 `--profile <path>` / `--profile=<path>`，显式路径优先且不存在即失败，冒烟脚本依赖该约定。

**注**：原 M3 文本写 `UiViewport3D`，实际类为 `Viewport3D`（头文件 `UiViewport3D.h`）。

### M4：菜单、工具栏、命令、快捷键（已完成；自动化运行时验收见 `UiE2E`）

**做法**（`UiShell/customers/April`）：

- 新增 `commands/Commands.{h,cpp}`：`Apr::Commands : AA::ICommandCatalog + AA::ICommandInvoker + AA::ICommandState`
  - `find()`；`invoke()` → `ICommandSink::dispatch(commandId, {})`；
    `invokeWithArgs()` → `dispatch(commandId, QJsonObject→QVariantMap)`（透传/补齐，不整体覆盖）；
  - `queryState()` → `isCommandRegistered` → `bEnabled`；`addCommand(AA::CommandView)`；`setSink()`；
  - **不重写命令系统**，复用 `CommandCatalog` / `OperationRouting` / `OperationBus` / `OperationRegistry`。
    M6 后生产路径不再经过旧 `IUiCommandDispatcher`。
- `CustomerModule.cpp`：`ModuleParts` 持有 `Commands commands`；`module.cmdCatalog/cmdInvoker/cmdState = &parts->commands`。
- `AprilWorkbench::applyShellServices` / `populateShellServices` 曾转发 `cmdCatalog/cmdInvoker/cmdState`
  （该 ShellServices 镜像层已在后续清理中删除，命令由 `Apr::Commands` 直接提供）。
- **菜单转换已完成**：`customers/April/ui.json` 的 8 个菜单覆盖 `configs/base.json` 的全部 184 个 id
  （`action→command`，`command→commandId`，`label→titleKey`，`icon→iconKey`，保留 `separator`/`submenu`）。
- **目录登记**：`Commands::addCommandsFromProfile()` 从客户 profile 的 `menus` 递归登记所有
  `type=command` 节点；`createCustomerModule()` 读取内嵌 ui.json 调用它。否则 `AssemblyPlanner`
  会把菜单命令当“未知命令”剔除。新增 `UiTstAprilMenuCatalog` 单测校验嵌套菜单、元数据、
  去重，以及**随附 ui.json 的每个菜单命令都能在目录里找到**；实测完整 profile 启动
  的 unknown-command 警告为 0。
- **外置 profile 同步**：契约新增可选 `AA::ICommandProfileRegistrar`，`ProfilePipeline::loadFromJson()`
  在规划前调用它；四套客户的 `Commands` 均已实现（April 复用 `addCommandsFromProfile()`，
  其余继承 `CommandTable` 的默认实现）。因此 `--profile` 指向的站点 ui.json 即使引入新命令 id，
  目录也会在加载时补齐，无需重编或改客户代码。新增 `UiTstProfileCommands` 验证“有/无登记钩子”
  的装配诊断差异、元数据与幂等性；端到端用外置 profile 启动 `AprilShell`（offscreen + 最小 profile）
  实测 unknown-command 警告为 0。

**已完成补充**：

- M6 后命令出口改为 `ICommandSink` / `OperationCommandSink`：主题、语言、`help.about`、
  `view.switch_to_*` 走 `IShellRuntime`，2D 命令走 `CommandCatalog` / `OperationRouting` /
  `OperationBus`；不再依赖 `UiShellHost` / `UiWorkbench`，`UiApril` 可单独构建与链接。
- 菜单点击 / 工具栏 / 面板按钮 / 快捷键“走同一条命令路径”的**运行时验收**已由 `UiE2E`
  在真实窗口环境覆盖；offscreen 下完整 profile 会崩在 `MetalSurface`，不能作为此项验收环境。

### M5：品牌、主题、i18n、部署（数据化完成）

- **品牌元数据**：profile 新增可选 `brand` 段（`product` / `organization` / `icon` / `theme` /
  `language` / `copyright` / `website` / `email` / `license` / `logo`）；`ProfileParser` 校验类型
  并忽略未知字段，`ProfilePipeline::brand()` 暴露给运行时。`ShellRuntime` 在加载后应用：
  `product` 覆盖窗口标题、`organization` 写 `QCoreApplication`、`icon` 设置窗口图标；
  品牌字段同时转成 `ShellServices::brandParams`，`DialogController` 用它填充关于框等共享对话框
  （显式 dialog binding 优先）。未声明 `brand` 时完全沿用客户模块与命令行设置。
- **相对资源**：`titleBar.icon` / `brand.icon` / `brand.logo` 的相对路径按 `ui.json` 所在目录解析
  （`:/...` 与绝对路径原样保留）；自绘标题栏与顶层窗口用同一解析结果。
- **主题**：`ThemeController::apply()` 叠加三层：框架 `:/UiShell/styles/`、客户 qrc、
  `<profileDir>/styles/`；`ShellServices::strStyleDir` 由 `loadFromFile()` 填充。六套皮肤
  `light` / `dark` / `blue` / `slate` / `high_contrast` / `system` 全部可用：后四套是薄差异层，
  经 `ThemeCatalog::baseId()` 先套 `light`/`dark` 基础 QSS，保留 `msuiRole`/`msuiSeries` 契约；
  三处内置主题菜单统一遍历 `ThemeCatalog::entries()`。
- **i18n**：显式 `--lang` 仍优先（`AppBootstrap` 在客户模块加载前安装）；未指定 `--lang` 时
  用 `brand.language` 走 `ShellRuntime::switchLanguage()`，并可读取 `<profileDir>/translations/`。
  六个主题菜单文案用 `QT_TRANSLATE_NOOP` 登记并补入 6 种语言的 `.ts`。
- **部署**：`UiDeployProfile()` 除 `ui.json` + `assets/` 外，客户目录自带的 `styles/`、
  `translations/` 也复制到 `<exe>/profile/`。
- **验收**：`UiTstProfileLoader` 覆盖 brand 解析（含非法类型），`UiTstInteraction` 覆盖外置
  标题/图标/皮肤、关于框品牌参数覆盖优先级、六套皮肤全部可应用；端到端用临时 profile
  （含 `assets/` + `styles/`）启动 `AprilShell`（offscreen + 最小 profile），事件循环正常、
  unknown-command 告警 0。
- **旧 UI 硬编码**：`WorkbenchWindow.cpp` 等无需再抄进 UiShell；M6 已把它们移出生产路径；
  当前树未保留 `LegacyUI` 测试专用副本。旧 `UICommon` 的六套 QSS 未逐字搬入，UiShell 用的是等价的薄差异层。

### M6：切换入口，旧 UI 生产路径删除（已完成，2026-11-28）

- **生产入口**：`April` 目标改用 `UiShell/main/main.cpp` 的 `AppBootstrap`，定义
  `APR_PRODUCT_STARTUP=1` 以调用 `AprilShellStartup` 中的产品专属前置逻辑（OpenGL/macOS、CLI、
  初始化、资源、崩溃处理、授权、退出保存、关停）；`AprilShell` 仍是不带产品钩子的薄 EXE。
  旧的 `main.cpp`、`AppBootstrapper.*`、`CADApplicationEntry.cpp`、`CADApplicationRuntime.*` 已删除。
- **宿主注入**：`AppBootstrap` 在创建客户模块前通过 `IHostWindow` 发布宿主 `QMainWindow`；
  当时 `ShellRuntime` 通过 `IActiveRuntime` 发布当前运行时（现改为 `IRuntimeBinding` 显式回绑）。
  `ApplicationCompositionRoot` 去掉 `UiShellHost` 成员，改为消费主窗口；`OperationRegistrar`
  已从 `m_root.mainWindow()` 取窗口。
- **命令出口**：`OperationCommandSink`（轻量接口 `ICommandSink`）替代 `IUiCommandDispatcher`，
  使独立菜单目录测试仍只需编译 `Commands.cpp`。当时的
  `CompositionRootAdapter::dispatchOperation()` 也委托给该 sink（方法已在 port 收敛时删除）。
- **旧 UI 下线**：`UI/ClientConfig`、`UI/Workbench`、`UiShellHost`、`DevicePanel` 等旧实现/头文件
  已从生产路径移除；当前树未保留 `UiCad/src/UI/Test/LegacyUI/`. 生产源集合和 qrc 过滤 `/Test/`；
  `MainTests` 使用当前 `MAIN_ALL_SOURCES` + 现有测试，不加入 LegacyUI 源码。
- **服务边界**：生产 `UiFeatureGate` 移到 `UiCad/src/UI/Services/`，测试侧保留兼容头；
  `LicensingBootstrap.cpp` 改用新 include。
- **部署**：根 CMake 的部署调用因目标目录限制改由 `UiShell/CMakeLists.txt` 的
  `AprilRuntimeDeploy ALL` 承接，随 `April` 部署 profile/translations/运行时资源；安装规则
  同步安装 `UiShell`/`UiApril` 动态库与 `profile/`，避免装出来的 `April` 缺库或缺 ui.json。
- **April 工具栏/菜单栏回归修复**：`ui.json` 显式声明 `drawTools`（`left.main`）与
  `editToolbar`（`top.toolbar`），并开启 `window.nativeMenuBar` 让 macOS 使用屏幕顶部原生
  菜单栏。`Apr::PanelFactory` 从 2D 命令目录与 `props.commands` 取外壳 QAction，装配
  `DrawToolBarWidget` / `TopToolBar`；Select/Pan 切换经 `IShellHost::invoke` 回派。
  macOS 27+ 的 AppKit 默认隐藏 `NSMenuItem.image`，生产 April 在 `aprilShellAfterBootstrap()`
  调用 `ensureMacMenuImagesVisible()` 恢复原生菜单图标（旧路径原在测试专用的
  `WorkbenchMenuManager` 中调用）。`UiTstCustomerProfile` 覆盖该 profile 配置，
  `SampleFrame/` 仍未修改。

### M6 后续回归修复与自动化（2026-11-28）

本轮把生产 April 切换到新外壳后逐项暴露的问题都补上了回归测试，避免只能靠人工逐项点验：

- **左侧布局**：`areas[].orientation` 可覆盖区域默认方向；April 的 `left.main` 设为
  `horizontal`，让 `drawTools` 与 `scene` 横向并排（工具栏仍是竖向图标条），其他客户沿用默认。
  `UiTstCustomerProfile` / `UiTstAssemblyPlanner` 锁定解析与计划结果，`UiTstInteraction`
  断言区域实际布局方向。
- **菜单顺序**：April profile 顶层菜单显式写 `order`（file/edit/view/draw/modify/algorithm/laser/help），
  不再靠 id 字母序。`UiTstCustomerProfile` 断言完整顺序，顺序漂移直接失败。
- **语言**：内置语言扩到 14 种，`normalizeLanguageId()` 覆盖短码、连字符与地区变体；
  历史 `<Module>_<short>.qm` 作为别名补装，`m_loadedFiles` 防止重复 translator。
  profile 命令动作带 `msui.profileCommand` 标记，`MenuController` 跳过内置直连，
  一条 `language.*` 命令只分发一次。`UiTstTranslation` 覆盖 14 语言、短码别名、重复安装；
  `UiTstInteraction` 用计数 listener 锁定单次分发。显式 `--lang` 仍优先于 `brand.language`。
- **2D/3D 中心视图**：新增通用 `AA::IShellRuntime::refreshCenterView()`，外壳负责重建中心控件；
  客户侧只通过窄接口改 `AprilWorkbench::setViewportKind()`。单一 owner 是
  `OperationCommandSink`：先改客户状态，再请外壳重建一次，避免组合根与命令出口重复刷新。
  `UiTstInteraction` 用可计数 `FakeCenterViewProvider` 验证重建前后旧控件被替换。
- **状态栏坐标**：`PanelFactory` 把 `StatusBar` 的 sink 注册到 `AprilWorkbench`，
  workbench 在每次视口创建后把 sink 装到 `Apr::ICadViewport::setPositionCallback()`。
  `MainTests` 用生产 `AprilWorkbench` + 窄 port 替身验证 sink 到达视口，另从
  `RenderWidget` 发真实 `QMouseEvent`，验证事件过滤器 → 世界坐标回调整条链路。
- **左侧工具栏**：客户层 `DrawToolSwitchRegistry` 从 `CommandCatalog` 的 LeftToolbar 面取
  `OperationId`，注册到 `OperationBus`，执行时把 `toolName` 交给当前视口。
  `MainTests` 直接编译生产 registry / workbench，断言每个 LeftToolbar 命令都能激活对应工具；
  原有按钮点击 → QAction → LeftToolbar 来源测试继续保留。
- **触控板捏合**：除直接测 `ViewportInputRouter::handleNativeGesture()` 的数学外，新增从
  `RenderWidget` 投递真实 `QNativeGestureEvent` 的用例，锁定事件过滤器安装与原生手势分支。

这些回归全部并入既有测试二进制（`UiTstCustomerProfile` / `UiTstTranslation` /
`UiTstInteraction` / `MainTests`），不新增 M5 测试目标；`ctest -R "UiTst|UiLayerCheck"`
仍保持全绿（M6 时 25/25，现 28/28）。`SampleFrame/` SHA-256 快照未改。

- **验收（M6 提交时）**：`BUILD_DIR=build bash UiShell/ci/ui-shell-baseline.sh` 通过（25/25
  层检/单测 + `AprilShell smoke OK`）；`cmake --build build` 全目标构建通过；
  `Tools/package_smoke_test.py` 的 staged 安装/运行/升级/卸载冒烟通过。当时默认
  `-DUI_CUSTOMER=MantiSoft` 不生成 `AprilShell` / `UiApril`（现默认 `UI_CUSTOMER=April`，见 §0.5）。
  全量 `ctest` 为 4881/4891 通过；10 个失败集中在 SY 格式注册、Raster/CAM 运动规划与 Hardware 加工链路径（M6 未触碰）。
- **当前工作区复验**：`ctest -R "UiTst|UiLayerCheck"` 为 28/28；本轮 `MainTests` 新增的
  4 条生产接线用例全部通过。M6 时全目标构建曾被用户 WIP 阻塞（Engine/2D 缺
  `Engine2D/Geometry/Geo2DEdit.h`、`IPropertySink::addInt/addBool`、`Vec::sqrLength`），
  按约定不修改这些 WIP；2026-12-01 真实窗口环境实跑完整 baseline（含全目标构建）通过，见 §0.5.1；
  打包冒烟 `Tools/package_smoke_test.py` 为 M6 时记录，本轮未重跑。

### 命令状态与右键统一（已并入提交；交互级验收仍待真实会话）

本轮继续做“菜单 / 工具栏 / 右键 / 面板统一走命令”的基础设施，仍保持 core 不认识客户：

- `AA::CommandStatus` 增加 `bVisible`，`CommandTable::visibleWhen()` 把它纳入同一状态源；
  `CommandActions` 统一同步 text/icon/enabled/checked/visible。客户 `Apr::Commands::queryState()`
  不再无条件写 `bChecked=false`，避免覆盖 checkable 命令的勾选态。
- profile 新增顶层 `contextMenus`：与 `menus` 共用 `MenuNodeSpec` 语法、未知命令过滤和顺序规则。
  `AssemblyPlanner` 产出 `AssemblyInfo::contextMenus`（id → 节点树），
  `MenuController::buildContextMenu()` 复用命令动作池建 `QMenu`，不再由控件自建 QAction。
- `IShellHost::showContextMenu(contextMenuId, globalPos, anchor)` + `IShellRuntime::createContextMenu()`
  是通用右键入口（都给了默认实现，兼容已有宿主）。`ShellRuntime::PanelHost` 原样转发；
  生产 `SceneTreePanel` 通过 `setContextMenuHandler()` 只上报上下文与坐标，
  April `PanelFactory` 把它绑到 `showContextMenu("sceneTree", ...)`。未注入 handler 时保留旧自建菜单，
  用于尚未绑定宿主的调用方兼容；不依赖 `LegacyUI`.
- 内置语言 / 皮肤菜单优先复用 `language.<id>` / `theme.<id>` 共享命令动作；
  目录未登记时回退到旧直连动作，避免破坏仍使用 `builtin` 节点的旧 profile。
- `Apr::Commands::addCommandsFromProfile()` 同时从 `contextMenus` 登记命令，
  保证右键专属命令不会被规划器过滤。
- 新增 `AA::IRuntimeBinding` + `CustomerModule::runtimeBinding`：宿主创建运行时后显式回绑，
  `Apr::OperationCommandSink` 不再依赖进程级全局运行时（原 `AA::activeRuntime()` 已删除）；析构前清空缓存。
- `PanelFactory` 的 Pan/Select 高亮不再写入控件本地属性，改由 `view.pan` / `tool.select`
  共享 `QAction` 的勾选态驱动；`CommandActions::refresh()` 保留该勾选态，四入口同步。
- 用例并入既有二进制：`UiTstCommandTable`（visible 状态源）、`UiTstAssemblyPlanner`
  （右键命令过滤）、`UiTstInteraction`（右键与菜单 / 工具栏共享同一 QAction）。未新增测试目标。

- 新增客户层窄端口 `Apr::IPropertyPanelServices`：`CompositionRootAdapter` 用 2D 属性会话生成
  `PropertyModel` / `IPropertyEditTarget`；`SceneTreePanel::selectionChanged` 只上报选中 id，
  `PanelFactory` 把算法产物注入 `PropertiesPanelWidget`。面板与场景树都不接触引擎、SceneEditService 或撤销实现。
- 清理客户层遗留的无调用方接线：`AprilWorkbench` 删掉 `viewportKind()` / `viewportFactory()` /
  `serviceFactory()` / `centerWidget()` 与 `ShellServices` 镜像（`applyShellServices` / `populateShellServices`
  及其字段），`CompositionRoot` 不再调用 `setServiceFactory()`；
  `ports/ICadServiceFactory.h` 删掉重复的 `CadServices` 接口。
  中央视图现在只通过 ports 工作，头文件也不再拖入 `UiServices` / `UiStateCenter`。
- port 层继续收敛：`ICadViewport::bindServices` / `RenderViewport2DAdapter::services()` /
  `AprilWorkbench::bindViewportServices()` 均无读者，连同字段一起删除；
  `IViewportServices` 只保留 `hasSceneDocument2D/hasOperationBus/hasUiServices` 三个就绪查询，
  `CompositionRootAdapter` 同步删掉未使用的 `canUndo/canRedo/undo/redo/dispatchOperation`
  与 `setCommandSink`；`ICadServiceFactory.h` 整个删除，`viewportFactory()` 成为 adapter 直接访问器。
- `AA::ActiveRuntime.h` 与 `setActiveRuntime/activeRuntime` 删除（显式 `IRuntimeBinding` 后已无读者）。
- `UiLayoutService` 从 `ApplicationCompositionRoot` 移除：M6 后窗口布局由外壳负责，
  组合根不再持有布局服务；服务文件本身也删除（`WorkbenchWindow` 测试代码不再需要它）。

**验证状态**：WIP 阻塞解除后已跑 `BUILD_DIR=build bash UiShell/ci/ui-shell-baseline.sh`
（全目标构建、`UiTst|UiLayerCheck` 25/25、AprilShell 冒烟）和
`python3 Tools/package_smoke_test.py --build-dir build --qt-dir "$HOME/Qt/6.12.0/macos"`（PASSED）。
全量 `ctest --test-dir build -j 4` 共 9 个失败，均在未改动的 CAM / SY / Raster / ProcessingJob
路径（实体类型枚举计数、`.sy` 格式识别、光栅加工路径与机床行程限制），与 M6 无关。
2026-12-01 真实窗口环境复跑完整 baseline（28/28 + `UiE2E` + 全目标构建 + 真实窗口冒烟）通过，见 §0.5.1。
用户 WIP（Engine 子模块、include ratchet 等）仍未提交，本轮未触碰。
3D 视口已接 `SceneDocument3D` + `CameraController3D`（见 §6.2），不再切到空占位；
属性面板/场景树随视口在 2D/3D 数据源之间切换（见 §6.3），3D 选中不再残留 2D 内容。

**已知低耦合例外（显式登记，避免被误认为已完成）**：

- `customers/April` 可见 `AA::IShellRuntime` / `AA::ICommand*`（Assembly 窄契约），
  `UiLayerCheck` 目前只扫描 `customers/*/CustomerModule.cpp`，未覆盖 `commands/` 与 `panels/`。
- `OperationCommandSink` 已改为显式注入：`CustomerModule::runtimeBinding` 由 April
  `ModuleParts` 实现，`AppBootstrap` 在创建运行时后回绑、析构前清空；
  客户命令出口不再查全局运行时；`ActiveRuntime.h` 与 `setActiveRuntime/activeRuntime`
  已随最后读者一起删除。因 `CustomerModule` 公开布局变化，`kUiApiVersion` 升至 4。
- 通用 `main` 保留 `APR_PRODUCT_STARTUP` 产品 hook（`AprilShellStartup`），
  由编译开关控制，非 `if (customer == ...)` 分支。
- `MenuPresenter` / `IMenuPresenter` 已删除（无生产 / 测试调用方），
  唯一菜单实现是 `MenuController`；`kUiApiVersion=4` 会让旧二进制指纹校验失败，不会误链接。

## 4. 验收标准（每个里程碑都要满足）

1. `cmake -S . -B build -DBUILD_UI_SHELL=ON` 配置成功；
2. `ctest --test-dir build -R "UiTst|UiLayerCheck"` 全绿；
3. `April` 仍可构建、启动（M6 后与新外壳共用 `AppBootstrap`）；
4. 新外壳的 `UiLayerCheck` 不出现越界 include；
5. 不引入客户分支（`if (customer == ...)`）。

## 5. 风险与对策

| 风险 | 对策 |
| --- | --- |
| 提取 `AprilUi` 引发重复符号 / 静态初始化顺序 | 先只提取 UI 子集，逐目录加入；用 `nm` 检查重复符号 |
| 视口依赖 `UiServices` 的 16 个指针 | 先注入最小集合，其余按接口拆分（与 `UiServices收口计划` 联动） |
| 跨 dylib 类型擦除（`dynamic_cast`） | 契约接口保持纯头文件；非 Windows 用 default 可见性 |
| 新旧两套菜单/命令短期并存 | 以 `ui.json` 为唯一事实源，旧 `configs/*.json` 只读兼容 |
| 一次改动过大无法回滚 | 每个里程碑独立可构建、可测试；`BUILD_UI_SHELL=OFF` 即回滚 |

## 5.1 低耦合 + 算法/UI 分离（当前状态）

- `UiShell` core + `UiLayerCheck`：产品无关宿主，不依赖 `Main/April*`；共享 CAD UI 在 `UiCad`，customer 只承载 UI 差异 `customers/<X>`。
- `UiContract` 纯接口；`UiShell` 不知道 customer；`UiCad` 已按共享层收口，但仍保留旧 April 设置的迁移逻辑（如急停的 QSettings）。
- `AprilCore`(算法) 不链 `UiShell`；UI 经 `AA::ICommand*` + `Apr::ICadViewport` + `Apr::IViewportServices` + `OperationBus`/`SceneDocument2D` 契约，不直接改 `SceneManager`。
- `Apr::IViewportFactory` + `Apr::RenderViewport2DAdapter`(2D) + `Apr::Viewport3DAdapter`(3D) + `Apr::CompositionRootAdapter`；旧 `RenderViewport2D`/`Viewport3D`/`ApplicationCompositionRoot` 关进 adapter。
- `customers/April` 仍持有 ports/wiring，并直接 include Engine 头（如 `ports/SceneTreeBinding.cpp`、`CompositionRoot.cpp`），`CMakeLists.txt` 仍加 `UiCad/src/UI/*` 内部 include 根；共享 CAD UI 在 `UiCad`，其公共头的 Engine/FileIO/CAM/Hardware include 为零并受 `UiCadPublicHeaders` 门禁约束。`UiShell` 不见具体客户。
- `AprilShell` 与 M6 后的 `April` 都不依赖 `Main::AppBootstrapper`（已删除）。
- `AprilWorkbench` customer 层持有服务用于适配；M3/M4 自动化**交互级**验收已由 `UiE2E` 覆盖，
  真实窗口验证启动 + Metal + 绘图/选择/变换/撤销 + 命令入口（2026-12-08 当前复验）。

同步 `Docs/01-当前架构/UiShell框架迁移.md`。

## 6. 本轮未做的事

- 生产路径未搬入旧 `UICommon` 的 QSS 原文；UiShell 使用数据化 profile 与等价的薄差异层。
  **决策（2026-12-22）：不搬**——数据化 profile + 薄差异层是既定方向，逐字搬 QSS 原文会与
  profile 驱动机制冲突且无行为收益；此项以「有意不做」关闭。
- M7–M10 的行为/schema 尚未实现；门禁 A/B 已于 2026-12-12 落地（见 §0 与设计文档 §4.3），
  `UiShell框架迁移-M7-M10设计.md` 其余内容仍为设计草案；
- 未修改 `SampleFrame/`，未触碰用户 WIP（`.gitignore`、`Tools/`、小写子模块、`Docs/00-*`、`Docs/06-*`、
  `Engine`/`UI` 子模块已有改动）。

## 6.1 2026-12-01 问题修复与文档同步

**问题修复**：

1. **缺图标 `ruler.svg`**：`View_Measure`（`UI/2D/Src/Operation/CommandCatalog.cpp`，在 `UI` 子模块内）与
   `UiShell/customers/April/ui.json` 的 `view.measure` 引用 `:/ui/common/Icons/Actions/ruler.svg`，
   但仓库无此文件、`UI/Common/Resources/ui_common.qrc` 未注册 → `qt.svg` 告警（不崩溃）。
   新增 `UI/Common/Resources/Icons/Actions/ruler.svg`（24×24、stroke=currentColor，与 `UI/Common/Resources/Icons/Actions/*` 风格一致）
   并在 `ui_common.qrc` 注册；重建后 `AprilShell` 完整 profile 与生产 `April.app` 真实窗口启动**无 `ruler.svg` / `qt.svg` 告警**。
   （改动落在 `UI` 子模块内，未提交子模块，未覆盖用户 WIP。）
2. **baseline 冒烟不能真实窗口**：`UiShell/ci/ui-shell-smoke.py` 原硬编码 `QT_QPA_PLATFORM=offscreen`；
   改为默认仍 `offscreen`，可用 `SMOKE_QT_QPA_PLATFORM=cocoa`（等）显式覆盖；不影响既有 CI。
   真实窗口验收见 §0.5.1。`SampleFrame/` 未改。
3. **`dialog.about` overridden**：`DialogRegistry: dialog id 'dialog.about' overridden (later factory replaces earlier)`
   为既定“客户工厂覆盖共享默认”语义，良性，**不改**。
4. **offscreen 完整 profile 崩 `MetalSurface`**：环境限制；真实窗口（cocoa）下完整 profile 通过，见 §0.5 行 `AprilShell 完整 ui.json（真实窗口…）`。
5. **授权 `License_Check` 失败回退 Trial**、**`Vision coords.json` 缺失跳过标定**：环境/运行数据，与框架迁移无关，**不改**。

**文档同步**（本轮纠正的过期表述）：

- `UiShell` 默认客户 `MantiSoft` → 现 `UiProjectDefaults.cmake` 默认 `UI_CUSTOMER=April`；`UiShell/customers/` 仅 `April`（§0.5、§M0）；
- `UiTst|UiLayerCheck` 数量 25/25 → **28/28**（新增 `UiTstSceneTreePanel` / `UiTstPropertiesPanel` / `UiTstPropertiesDialog` / `UiTstCommandTable` 等；另 `UiE2E` 独立，M6 时 25 → 今 28）；
- “命令状态与右键统一（进行中，未提交）” → 已并入提交；交互级验收仍待真实会话；
- “全目标构建被用户 WIP 阻塞” → M6 时记录；2026-12-01 真实窗口实跑完整 baseline（含全目标构建）通过，WIP 未复位未触碰、全量 `ctest` 无关失败口径不变；
- 头部状态日期更新；§0.5 增加 §0.5.1 真实窗口复验记录。
- 同步 `Docs/01-当前架构/UiShell框架迁移.md`。

M3/M4 自动化运行时验收已覆盖；M7–M10 需另行确认范围。

## 6.2 2026-12-01 3D 入口 / About 数据 / 门禁收尾

1. **3D 入口真正接线**：
   - `UiShell/customers/April/CMakeLists.txt` 在 `BUILD_UI3D=ON` 时给 `UiApril` 定义
     `BUILD_UI3D=1` 并链接 `UI3D`。此前客户库没拿到该宏，`AprilWorkbench::createCenterView3D`
     与 `Viewport3DAdapter` 整段被编译为空占位。
   - 新增 `ports/Viewport3DServices.{h,cpp}`：客户层持有 `SceneDocument3D`（借用组合根的
     `SceneManager3D`）与 `CameraController3D`，与 `DefaultViewportFactory` 同寿命。
   - `DefaultViewportFactory::create3D` 在创建 `Viewport3DAdapter` 后注入文档/相机；
     `Viewport3DAdapter` 不再调用 `initialize(nullptr)`（`setRenderer` 已用视口自身完成初始化）。
   - 结果：`view.switch_to_3d` 挂出真实 `Viewport3D`，渲染控件完成 `initialize`，相机可操作。
     属性面板/场景树的 3D 数据源随后在 §6.3 补齐。
2. **About 数据**：`customers/April/ui.json` 增加 `brand` 段（product / organization /
   copyright / website / email）。`ShellRuntime::applyBrand` 把它转成 `brandParams`，
   `DialogController` 在打开 `dialog.about` 时合并；不再只有版本号。
   `UiTstCustomerProfile` 增加 `aprilProfileCarriesBrandForAboutDialog` 守卫。
3. **回归网**：`UiE2E` 新增 `e2e25SwitchTo3D`（切 3D → 校验 `Viewport3D`/renderer ready → 切回 2D），
   真实 GUI 下 25 个场景通过。
4. **门禁**：`ui-shell-baseline.sh` 在 `UI_SHELL_RUN_E2E=1` 时追加真实 GUI `UiE2E`；
   CI 默认仍不跑（GitHub runner 无真实显示），但文档明确它是本机/专用 runner 的必跑项。

**本轮验证**：`UiTst|UiLayerCheck` 28/28；真实窗口 `UiE2E` 25 场景通过；
`AprilShell` 冒烟通过。

## 6.3 2026-12-02 3D 属性面板/场景树数据源切换

**问题**：切到 3D 后，共享属性面板和场景树仍消费 2D 数据源，显示切换前的 2D 选中内容。
根因不是 2D/3D 场景互相污染，而是迁移时只搬了 3D 视口，没有把 3D 选择/属性/场景树接线。

**修复**：

1. **3D 编辑栈**：`ports/Viewport3DServices` 在借用组合根 `SceneManager3D` 的基础上，
   增持 `UndoRedoManager3D` / `DocumentManager3D` / `SceneEditService3D` /
   `SelectionService3D` / `SceneMonitor3D`；与 `DefaultViewportFactory` 同寿命。
2. **数据源切换**：`CompositionRootAdapter::setThreeD` 记录当前视口形态，
   `buildPropertyModel` / `createEditTarget` / 选择读写按 2D/3D 分支；
   3D 走 `EntityPropertyEditSession3D` + `SelectionService3D`。
3. **选择通知**：3D 选择由渲染控件的 `sigSelectionChanged` 经
   `ICadViewport::setSelectionChangedCallback` 上报，适配层统一扇出到面板订阅者。
4. **场景树**：`SceneTreeBinding::setThreeD` 在 3D 时改用 `SceneTreeBuilder3D` 生成模型，
   订阅 `SceneMonitor3D::sceneChanged` 重建；3D 显隐走 `SceneEditService3D::setEntitiesVisible`。
5. **接线**：`AprilWorkbench` 增加视口形态/选择变化 sink；`CustomerModule` 在回调里同步
   adapter、属性面板和场景树；回调带存活令牌，避免客户模块销毁后访问悬空指针。
6. **gizmo/变换绑定**：`DefaultViewportFactory::create3D` 把渲染控件接到
   `SceneEditService3D::bindRenderWidget`，并安装 gizmo 撤销回调；
   服务不直接持有 `RenderWidget3D`，而是经一层转发桥访问，视口销毁时桥先置空、
   再从服务解绑，避免中央视图重建时回调命中已析构控件。

**回归**：`UiE2E::e2e25SwitchTo3D` 扩展为：2D 选中 → 切 3D（属性面板清空、场景树切 3D 模型、
编辑服务已绑定）→ 切回 2D（旧视口销毁、恢复 2D 数据）→ 再切 3D（重新绑定不崩溃）。
`UiTst|UiLayerCheck` 28/28、真实窗口 `UiE2E` 通过、`AprilShell` 冒烟通过。

**3D 场景树增量刷新（2026-12-21 已实现）**：3D 场景树消费 `SceneManager3D` 的修订日志
（`structureRevision`/`currentRevision`/`readChanges`），只追加/移除/更新受影响的行；
cursor 过旧、变更与场景计数不一致时回退整树重建。公共接口见 `UiCad/SceneTree.h` 的
`SceneTreeChangeSet3D`，面板原语为 `appendTopLevelNodes`/`removeTopLevelNodes`/
`updateTopLevelNodes`，测试见 `UiCad/Test/tstSceneTreeSource.cpp`。

## 6.4 2026-12-12 M7–M10 门禁 A/B

**范围**：只落地设计文档 §1.11 / §4.3 的两个离线检查，不改运行时 schema（v3 仍未实现）。

1. **`Tools/check_ui_boundaries.py`**
   - 规则：`legacy_ui` / `active_window` / `direct_dialog` / `drop_event_filter` /
     `ui_mutates_scene` / `old_widget`，按「路径 + 正则」扫描。
   - 扫描范围只含新架构落点：`UiShell/**` 与 `Main/Src/{UI,Composition,Startup,Runtime,License,Common}`；
     旧 `UI/**` 工具库、测试夹具、`SampleFrame/` 不参与。
   - 注释（`//`、`/* */`）先剥离，避免债务说明本身触发门禁；字符串字面量仍扫描。
   - `Tools/ui_boundary_allowlist.txt` 登记既有债务（`path|rule|owner|stage|reason`）；
     默认只报新增违规，`--strict` 额外检查失效条目，`--report-all` 输出债务全量清单。
2. **`Tools/check_ui_profile.py`**
   - 结构与上限严格跟随 `ProfileSchema.h`：version / regions / areas / panels /
     menus / contextMenus、自动 `<region>.main` 区域、菜单深度 16、节点总数 1024 等。
   - 交叉校验：panel 的 `area` 必须存在，id 不得重复，`workbenches` / `props` /
     `requiredCapabilities` 类型正确；未知顶层字段与缺失 CenterView 在 `--strict` 下失败。
   - `--profile <file>` 可指定单个 profile；`--deployed <file>` 额外比较源与构建产物的 SHA-256。
   - 默认校验 `April`、`AprilX` 与三套测试夹具；`--include-samples` 在本机存在时追加
     `SampleFrame/customers/*/ui.json`（只读参考）。
3. **ctest / baseline 接入**
   - `UiShell/cmake/UiChecks.cmake` 注册 `UiBoundaryCheck`、`UiProfileCheck`、
     `UiProfileDeployedCheck`（仅当当前客户有 `ui.json`），标签 `gate`。
   - `UiShell/ci/ui-shell-baseline.sh` 的 ctest 过滤改为
     `UiTst|UiLayerCheck|UiBoundaryCheck|UiProfile.*Check`，在构建后自动校验部署副本。

**验证**（本地 April 配置）：

```text
ctest -R "UiBoundaryCheck|UiProfile" -> 3/3 passed
python3 Tools/check_ui_profile.py --strict --include-samples -> 8/8 passed
```

**仍未做**：UI JSON v3（`workbenches` 顶层、`toolbars`、v2→v3 兼容映射）、
`UiProfileContractTest`、§4.1 表中依赖运行时行为的违规收口。
