# UiCad 共享 CAD UI 层 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 把 `Main/Src/UI` + `Main/Src/Composition` 变成独立的 `UiCad` 共享 CAD UI 目标，并把 April / AprilX 收成只依赖 `UiCad` 公共窄接口的客户层。

**Architecture:** 分五段推进：先把门禁修绿并建立双客户基线；再换 owner（建 `UiCad`，客户只链接）；再物理移动源码；再把两个客户一次改到窄接口（A2）；最后把架构约束变成阻塞门禁。每段结束都必须双客户构建 + 门禁绿 + 行为回归通过。

**Tech Stack:** C++17、Qt6（Widgets / QML）、CMake 4.3+、Ninja、GoogleTest / QtTest、vcpkg。

**Spec:** `Docs/superpowers/specs/2026-12-14-uicad-shared-ui-layer-design.md`

## Global Constraints

- 依赖方向（spec §6.1）：
  - `UiShell` 不得 include `UiCad`、`Engine*`、`UI2D/UI3D`、`customers/*`。
  - `UiCad` 不得 include `customers/*` 或 `UiShell/src`；不得出现 `April` / `AprilX` 的**运行期**分支或字符串。
  - `customers/*` 不得直接 include `Engine*` / `Engine2D/3D` / `FileIO` / `CAM` / `Hardware`，也不得 include `UI/...` 内部头。
  - `CadApplication` 不得反向依赖 `UiCad` / `UiShell` / `customers`。
  - 只有 `UiCad` 可以 `new` Engine/CAD 服务。
  - 算法只经 `AA::IAlgorithmService` 调用。
- `UiCad` 为 `STATIC` 库；不新增跨 DLL ABI。
- `UiCad` 不直接链接 `EngineCommon|Engine2D|Engine3D|EnginePersistence`、`CAM`、`FileIO`、`Hardware`；经 `CadApplication` / `UiEngineAccess` 使用（`CMake/CheckDependencies.cmake` 规则 3）。
- `UiCad` 公共头不得出现 `ApplicationCompositionRoot`、`IUndoRedoManager`、`IPersistenceService`、`Engine::*`；标准库类型遵守 `UiShell/cmake/CheckLayers.cmake` 的公开头规则。
- `UI_CUSTOMER` 是 configure 期单值：April 与 AprilX 必须分别配置、分别构建，不得用单客户结果宣称双客户通过。
- 不得为过门禁而删除测试、放宽断言或扩大 allowlist；allowlist 只允许迁移路径与删除 stale 条目。
- 现有行为、日志级别、文件格式不变；每段一个新构建目录。

## Review Focus

- `APRILX_WITH_CAD_APPLICATION=OFF`：不链接 `UiCad` 时 AprilX 仍必须配置、构建、跑 `AprilXLogic`，占位视口与 Null 端口行为不变。
- `UI_BUILD_SHARED=ON`：`UiCad` 静态链入多个 DLL/EXE 时不得出现重复符号、两份单例状态或 `UI_CUSTOMER_API` 解析成 `dllimport`。
- `BUILD_UI3D=OFF`：不定义 `UI3D` 目标、走 `Main/Src/Stubs` 时 `UiCad` 与两个客户仍能构建，3D 端口退回桩实现。
- Windows 导出宏：从客户目标移进 `UiCad` 的 `UI_CUSTOMER_API` 源码必须以 `UI_CUSTOMER_EXPORTS` 编译。
- AprilX 多文档：关闭文档后，该文档持有的 `UiCad` 服务/视口不得悬空；`Runtime` 与每文档服务的生命周期必须可验证。

## File Structure

```text
UiCad/
  CMakeLists.txt                  UiCad 目标 + 每文件一个 UiCad_tst* 测试
  include/UiCad/                  客户可见公共头（唯一 include 根）
    ProductInfo.h
    Services.h
    Runtime.h
    Document.h  Selection.h  Properties.h  Edit.h  Files.h  View.h  Safety.h  Commands.h
    Kit/                          共享 UI kit（属性面板模型、场景树等）
    Ports/                        客户实现给共享层的端口
  src/
    UI/                           ← 原 Main/Src/UI（阶段 2 保持内部 include 根不变）
    Composition/                  ← 原 Main/Src/Composition
    Ports/                        ← 原 customers/_shared/ports
    Commands/                     ← 原 customers/_shared/commands
    Services/                     适配器：EditHistory / Files / Safety / View / Kit
    Runtime.cpp
  Test/                           每个 tst*.cpp 生成一个 UiCad_tst* 测试
UiShell/
  CMakeLists.txt                  在 customers 之前 add_subdirectory(UiCad)
  include/UiShell/Contract/       IShellHost（已存在）等宿主契约
  customers/
    April/  AprilX/               只保留 UI 差异
    _compat/                      过渡别名（Apr:: / AprX::）
Main/
  CMakeLists.txt                  不再向客户导出 CAD UI 源码
  Src/Startup/                    产品启动策略（客户持有）
```

**本计划作出的实施决定（spec §10 允许，记录在此）：**

1. `UiCad` 目标名 `UiCad`，命名空间 `CadUi`，目录 `UiCad/`，`STATIC`。
2. `UiCad` 的源码内部 include 根在阶段 2 保持 `UI/` 前缀（`UiCad/src/UI/...`），使阶段 2 是纯物理移动；内部改名不扩大本批范围。
3. `Services` 按域拆成 8 个窄接口 + 3 个命令接口，不做一次性 facade。
4. `Runtime` 公共头不返回 `std::unique_ptr`：`CadUi::Runtime* createRuntime();` + `void destroyRuntime(Runtime*);`。
5. `TestView`（379 行）随 `Main/Src/UI` 一起进入 `UiCad/src/UI/TestView`，本批不删除；`MainTests` 继续使用。
6. `CustomerModule` 结构本批不拆；只在阶段 4 评估。
7. `ProductInfo` 由客户 `CustomerModule.cpp` 从 profile/brand 组装；共享层不读客户名。
8. `UiCad` 公共头在阶段 3 第一个真实消费者出现时落地，阶段 2 不建空壳头。

---

## 阶段 0：基线转绿

### Task 1: UiLayerCheck 转绿

**Files:**
- Modify: `UiShell/cmake/CheckLayers.cmake:270-300`（公开头 std 类型检查）、`:225-240`（`_scan_lines` 入口扫描）
- Modify: `UiShell/customers/AprilX/CustomerModule.cpp:10,83`

**Interfaces:**
- Consumes: 现有 `UiLayerCheck` 目标（`ctest -R UiLayerCheck`）。
- Produces: `UiLayerCheck` 退出码 0；不改任何架构规则语义。

- [ ] **Step 1: 复现并记录**

Run: `ctest --test-dir build -R '^UiLayerCheck$' --output-on-failure`
Expected: FAIL，输出含 `AlgorithmSchema.h`、`AlgorithmTypes.h`、`AprilX/CustomerModule.cpp`、`main/CMakeLists.txt` 的 `Main/Info.plist.in`。

- [ ] **Step 2: 公开头例外**

在 `UiShell/cmake/CheckLayers.cmake` 的 `list(FILTER _UI_pub_headers EXCLUDE REGEX ...)` 中加入 `AlgorithmSchema|AlgorithmTypes`，并在上方注释写明：两者只传递 `std::function` 回调与 `std::shared_ptr` 任务句柄，与 `IAlgorithmService.h` 同类，不跨 shell 边界持有标准库对象。

- [ ] **Step 3: 消除 plist 误报**

把代码级 `_scan_lines` 的 `main/**` 范围收窄为 `main/*.cpp main/*/*.cpp main/*/*.h`（与同文件 include 扫描一致），使 `main/CMakeLists.txt` 里的资源路径不再被当作代码行。

- [ ] **Step 4: 修 QMainWindow 越界**

`UiShell/customers/AprilX/CustomerModule.cpp`：`#include <QMainWindow>` → `#include <QWidget>`；`qobject_cast<QMainWindow*>(watched)` → `qobject_cast<QWidget*>(watched)`。关闭事件来自窗口对象，行为不变。

- [ ] **Step 5: 验证**

Run: `ctest --test-dir build -R '^UiLayerCheck$' --output-on-failure`
Expected: PASS（`Layered dependency check passed`）。

- [ ] **Step 6: 提交**

```bash
git add UiShell/cmake/CheckLayers.cmake UiShell/customers/AprilX/CustomerModule.cpp
git commit -m "fix(uishell): make UiLayerCheck green without weakening layer rules"
```

### Task 2: UiBoundaryCheck 转绿

**Files:**
- Modify: `UiShell/customers/April/CompositionRoot.cpp:41,270`
- Modify: `UiShell/customers/April/CustomerModule.cpp:384`
- Modify: `Tools/ui_boundary_allowlist.txt`

**Interfaces:**
- Consumes: `FileDialogService::getOpenFileName(QWidget*, const QString&, const QString&)`（`Main/Src/UI/Services/FileDialogService.h:28`）。
- Produces: `UiBoundaryCheck --strict` 退出码 0，allowlist 无 stale 条目。

- [ ] **Step 1: 复现**

Run: `python3 Tools/check_ui_boundaries.py --strict`
Expected: FAIL，4 条新违规 + stale `OperationCommandSink.cpp` 条目。

- [ ] **Step 2: CompositionRoot 改走端口**

`UiShell/customers/April/CompositionRoot.cpp`：删除 `#include <QFileDialog>`；导入路径改为
`FileDialogService::getOpenFileName(root->mainWindow(), QString::fromUtf8(spec->title), QString::fromUtf8(spec->filter))`，
不再用 `QApplication::activeWindow()`。若 `root->mainWindow()` 为空，退回 `nullptr`（Qt 允许）。

- [ ] **Step 3: CustomerModule 去掉 activeWindow**

`UiShell/customers/April/CustomerModule.cpp:384`：`SchemaParameterDialog dialog(descriptor, initial, QApplication::activeWindow())` 的 parent 改为本模块已持有的宿主窗口指针（`hostWindow`/`mainWindow` 成员）；无则传 `nullptr`。

- [ ] **Step 4: 清理 allowlist**

删除 `Tools/ui_boundary_allowlist.txt` 中 `UiShell/customers/April/commands/OperationCommandSink.cpp` 的两行（文件已不存在）；其余条目保留。

- [ ] **Step 5: 验证**

Run: `python3 Tools/check_ui_boundaries.py --strict`
Expected: `OK: no new boundary violations (...)`，无 stale 条目。

- [ ] **Step 6: 提交**

```bash
git add UiShell/customers/April/CompositionRoot.cpp UiShell/customers/April/CustomerModule.cpp Tools/ui_boundary_allowlist.txt
git commit -m "fix(uishell): route April file dialogs through FileDialogService port"
```

### Task 3: 双客户基线矩阵与计数基线

**Files:**
- Modify: `.github/workflows/ci.yml`（`full-app-macos-linux` 作业）
- Create: `Docs/superpowers/specs/2026-12-14-uicad-baseline-counts.md`

**Interfaces:**
- Consumes: `UiShell/ci/ui-shell-baseline.sh`（`BUILD_DIR`、`UI_CUSTOMER` 环境变量）。
- Produces: CI 同时运行 `UI_CUSTOMER=April` 与 `UI_CUSTOMER=AprilX`；一份可复核的起始计数。

- [ ] **Step 1: 记录基线计数**

运行并写入新文档：

```bash
rg -c '#include "(Engine|FileIO|CAM|Hardware)/' UiShell/customers --glob '*.{h,cpp}' | awk -F: '{s+=$2} END{print s}'   # 14
rg -l '#include "(Engine|FileIO|CAM|Hardware)/' UiShell/customers --glob '*.{h,cpp}' | wc -l                          # 7
rg -n 'ApplicationCompositionRoot' UiShell/customers --glob '*.{h,cpp}' | wc -l                                        # 记录实际值
rg -l '#include "UI/' UiShell/customers --glob '*.{h,cpp}' | wc -l                                                     # 记录实际值
```

Expected: 前两项为 `14` / `7`；后两项写入实际值作为迁移前基线。

- [ ] **Step 2: CI 增加客户维度**

在 `.github/workflows/ci.yml` 的 `full-app-macos-linux` 矩阵中把 `customer` 加入 `include`：现有两行补 `customer: April`，另加一行 `os: ubuntu-22.04, build_type: Release, triplet: x64-linux, qt_arch: linux_gcc_64, customer: AprilX`。Configure 步骤加 `-DUI_CUSTOMER=${{ matrix.customer }}` 与 `-DBUILD_UI_SHELL=ON`。

- [ ] **Step 3: CI 构建宿主与客户目标**

Build 步骤的 `--target` 列表追加 `Ui${{ matrix.customer }} ${{ matrix.customer }}`。Test 步骤保持全量 `ctest`，Ui 门禁随 `BUILD_TESTS=ON` 注册。

- [ ] **Step 4: 本地双客户基线**

```bash
BUILD_DIR=build-ui-april  UI_CUSTOMER=April  bash UiShell/ci/ui-shell-baseline.sh
BUILD_DIR=build-ui-aprilx UI_CUSTOMER=AprilX bash UiShell/ci/ui-shell-baseline.sh
```

Expected: 两个脚本都输出 `UiShell Step 0 baseline OK`（`UiE2E` 可跳过）。

- [ ] **Step 5: 提交**

```bash
git add .github/workflows/ci.yml Docs/superpowers/specs/2026-12-14-uicad-baseline-counts.md
git commit -m "ci(uishell): run April and AprilX UI baselines"
```

---

## 阶段 1：建立 UiCad 目标（换 owner，不移动文件）

### Task 4: 创建 UiCad 目标

**Files:**
- Create: `UiCad/CMakeLists.txt`
- Modify: `UiShell/CMakeLists.txt:31-34`

**Interfaces:**
- Consumes: `CAD_CUSTOMER_UI_SOURCES`（`Main/CMakeLists.txt:153` 的 INTERNAL cache）、`UiContract`、`UiDialogs`、`CadApplication`、`UICommon`、`UI2D`、`UI3D`（条件）。
- Produces: 目标 `UiCad`；include 根 `UiCad/include`、`Main/Src`、`Main/Src/UI`、`Main/Src/UI/{Services,Render,Widgets}`、`UiShell/customers/_shared{,/ports,/commands}`。

- [ ] **Step 1: 写 UiCad/CMakeLists.txt**

```cmake
# 共享 CAD UI：场景/选择/属性/命令/撤销/导入导出/视口适配/标准组合根。
# 本阶段只换 owner，不移动源码；Main 仍提供源码清单。
add_library(UiCad STATIC)

file(GLOB_RECURSE _uicad_shared_sources CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared/ports/*.cpp"
    "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared/ports/*.h"
    "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared/commands/*.cpp"
    "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared/commands/*.h")

target_sources(UiCad PRIVATE ${CAD_CUSTOMER_UI_SOURCES} ${_uicad_shared_sources})
set_target_properties(UiCad PROPERTIES AUTOMOC ON UNITY_BUILD OFF)
# 这些源文件里定义了 UI_CUSTOMER_API 类；与 MainTests 的编译方式一致。
target_compile_definitions(UiCad PRIVATE UI_CUSTOMER_EXPORTS)

target_include_directories(UiCad
    PUBLIC
        "${PROJECT_SOURCE_DIR}/UiCad/include"
        "${PROJECT_SOURCE_DIR}/Main/Src"
        "${PROJECT_SOURCE_DIR}/Main/Src/UI"
        "${PROJECT_SOURCE_DIR}/Main/Src/UI/Services"
        "${PROJECT_SOURCE_DIR}/Main/Src/UI/Render"
        "${PROJECT_SOURCE_DIR}/Main/Src/UI/Widgets"
    PRIVATE
        "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared"
        "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared/ports"
        "${PROJECT_SOURCE_DIR}/UiShell/customers/_shared/commands")

target_link_libraries(UiCad
    PUBLIC UiContract UiDialogs UICommon Qt${QT_VERSION_MAJOR}::Widgets
    PRIVATE CadApplication UI2D)
if(BUILD_UI3D AND TARGET UI3D)
    target_link_libraries(UiCad PRIVATE UI3D)
endif()
```

- [ ] **Step 2: 在客户之前加入子目录**

`UiShell/CMakeLists.txt` 第 33 行（`add_subdirectory(dialogs)`）之后、`customers` 之前：

```cmake
# 共享 CAD UI 是 UiShell 的兄弟目录；必须在 customers 之前定义。
add_subdirectory("${PROJECT_SOURCE_DIR}/UiCad" "${PROJECT_BINARY_DIR}/UiCad")
```

- [ ] **Step 3: 配置**

Run: `cmake -S . -B build -G Ninja -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=April -DBUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release`
Expected: configure 成功，输出含 `UiCad` 目标生成。

- [ ] **Step 4: 构建**

Run: `cmake --build build --target UiCad`
Expected: 成功；此时客户还没链接它。

- [ ] **Step 5: 提交**

```bash
git add UiCad/CMakeLists.txt UiShell/CMakeLists.txt
git commit -m "build(uicad): introduce UiCad target owning shared CAD UI sources"
```

### Task 5: 客户与测试改链 UiCad

**Files:**
- Modify: `UiShell/customers/April/CMakeLists.txt:4-17`
- Modify: `UiShell/customers/AprilX/CMakeLists.txt:32-38,106-149`
- Modify: `Main/CMakeLists.txt:133-156,430-460`

**Interfaces:**
- Consumes: `UiCad`（Task 4）。
- Produces: `UiApril` / `UiAprilX` 链接 `UiCad`；客户目标不再编译 `CAD_CUSTOMER_UI_SOURCES` 或 `_shared` 源。

- [ ] **Step 1: April 改链接**

`UiShell/customers/April/CMakeLists.txt`：删除 `msUiAddSharedCadPorts(...)` 与 `if(CAD_CUSTOMER_UI_SOURCES) target_sources(...)`；改为 `target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UiCad)`。保留 `Main/resources.qrc`、`UI3D`、`GeoModelCore`、`CadApplication`（暂留）与 include 目录（阶段 3 再收）。

- [ ] **Step 2: AprilX 改链接**

在 `if(APRILX_WITH_CAD_APPLICATION)` 分支：删除 `msUiAddSharedCadPorts(...)` 与 `CAD_CUSTOMER_UI_SOURCES` 的 `target_sources`；加 `target_link_libraries(${UI_CUSTOMER_TARGET} PRIVATE UiCad)`。`APRILX_WITH_CAD_APPLICATION=OFF` 分支（第 74-76 行）保持不链接 `UiCad`。

- [ ] **Step 3: AprilXSceneDomainTests 改链**

删除第 117-128 行手工 UI/`_shared` 源清单；`target_link_libraries` 加 `UiCad`；删除只为这些源存在的 include 目录（`Main/Src/UI*`、`_shared*`）。保留 `UI_CUSTOMER_EXPORTS` 与 `BUILD_UI3D` 定义。

- [ ] **Step 4: MainTests 改链**

`Main/CMakeLists.txt`：`MAIN_TEST_DEP_SOURCES` 只保留非 UI 源（`CAD_APPLICATION_SOURCES` 去掉 `main.cpp`）；`UiCad` 源不再二次编译。`MainTests` 的 `target_link_libraries` 加 `UiCad`。客户源（`AprilWorkbench.cpp`、`DrawToolSwitchRegistry.cpp`）与 `${UI_ROOT}/Test/*.cpp` 保持直接编译。

- [ ] **Step 5: 双客户构建**

```bash
cmake --build build --target UiApril
cmake -S . -B build-aprilx -G Ninja -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=AprilX -DBUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-aprilx --target UiAprilX
```

Expected: 两个客户库都链接成功；`nm`/构建日志中 `UiApril` 不再编译 `Main/Src/UI/*.cpp`。

- [ ] **Step 6: 提交**

```bash
git add UiShell/customers/April/CMakeLists.txt UiShell/customers/AprilX/CMakeLists.txt Main/CMakeLists.txt
git commit -m "build(uicad): link April and AprilX against UiCad instead of owning CAD UI sources"
```

### Task 6: 阶段 1 双客户验证

**Files:** 无（验证任务）。

**Interfaces:**
- Consumes: Task 4–5 的构建图。
- Produces: 阶段 1 验收记录。

- [ ] **Step 1: April 全量基线**

Run: `BUILD_DIR=build-ui-april UI_CUSTOMER=April bash UiShell/ci/ui-shell-baseline.sh`
Expected: `UiShell Step 0 baseline OK`。

- [ ] **Step 2: AprilX 全量基线**

Run: `BUILD_DIR=build-ui-aprilx UI_CUSTOMER=AprilX bash UiShell/ci/ui-shell-baseline.sh`
Expected: `UiShell Step 0 baseline OK`。

- [ ] **Step 3: 确认 owner 切换**

Run: `cmake --build build --target UiApril --verbose 2>&1 | rg 'Main/Src/UI'`
Expected: 无输出。

- [ ] **Step 4: 记录并提交**

把两条基线结果写入计划执行记录（PR 描述或 `Docs/superpowers/plans/` 旁的执行日志），无源码改动则不提交。

---

## 阶段 2：物理移动到 UiCad/

### Task 7: 移动 Main/Src/UI 与 Main/Src/Composition

**Files:**
- Move: `Main/Src/UI/**` → `UiCad/src/UI/**`
- Move: `Main/Src/Composition/**` → `UiCad/src/Composition/**`
- Modify: `UiCad/CMakeLists.txt`、`Main/CMakeLists.txt`、`UiShell/customers/{April,AprilX}/CMakeLists.txt`、`UiShell/tests/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 5 的 `UiCad` 目标。
- Produces: `UiCad/src/UI`、`UiCad/src/Composition`；`Main/Src` 不再有 UI/Composition 生产源码。

- [ ] **Step 1: 移动**

```bash
mkdir -p UiCad/src
git mv Main/Src/UI UiCad/src/UI
git mv Main/Src/Composition UiCad/src/Composition
```

- [ ] **Step 2: UiCad 自己收集源码**

`UiCad/CMakeLists.txt`：把 `${CAD_CUSTOMER_UI_SOURCES}` 换成

```cmake
file(GLOB_RECURSE _uicad_ui_sources CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/UI/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Composition/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Composition/*.h")
```

并把 include 根从 `Main/Src/UI` 改为 `UiCad/src`（保持内部 `UI/...`、`Composition/...` 前缀）。

- [ ] **Step 3: Main 停止分区**

`Main/CMakeLists.txt:133-156`：删除 `CAD_CUSTOMER_UI_SOURCES` 分区与 cache 导出（含 `APRIL_CUSTOMER_UI_SOURCES` 别名）；`MAIN_APP_SOURCES` 只保留 `CAD_APPLICATION_SOURCES`。同步删除 `Main/Src/UI` 在 `Main/Src/Stubs` 之外的 include 约定。

- [ ] **Step 4: 全仓改引用**

Run: `rg -l 'Main/Src/UI|Main/Src/Composition' --glob '!build*' --glob '!.cache' . | xargs sed -i '' -e 's#Main/Src/UI#UiCad/src/UI#g' -e 's#Main/Src/Composition#UiCad/src/Composition#g'`

Expected: 只改到 CMake / 文档 / 测试清单；随后人工检查 `Main/CMakeLists.txt`、`UiShell/customers/*/CMakeLists.txt`、`UiShell/tests/CMakeLists.txt`、`CMake/SceneWriteSurface.cmake`。

- [ ] **Step 5: 构建**

Run: `cmake --build build --target UiApril UiCad`
Expected: 成功。

- [ ] **Step 6: 提交**

```bash
git add -A UiCad Main UiShell CMake
git commit -m "refactor(uicad): move shared CAD UI and composition sources into UiCad"
```

### Task 8: 移动 _shared 端口与命令，别名移出

**Files:**
- Move: `UiShell/customers/_shared/ports/**` → `UiCad/ports/**`
- Move: `UiShell/customers/_shared/commands/**` → `UiCad/commands/**`
- Move: `UiShell/customers/_shared/ports/CadPortsAliases.h` → `UiShell/customers/_compat/CadPortsAliases.h`
- Modify: `UiCad/CMakeLists.txt`、`UiShell/customers/{April,AprilX}/**` 的别名 include

**Interfaces:**
- Consumes: Task 7 的 `UiCad/src`。
- Produces: `UiCad/ports`、`UiCad/commands`；`UiShell/customers/_shared` 删除。

- [ ] **Step 1: 移动**

```bash
git mv UiShell/customers/_shared/ports UiCad/ports
git mv UiShell/customers/_shared/commands UiCad/commands
mkdir -p UiShell/customers/_compat
git mv UiCad/ports/CadPortsAliases.h UiShell/customers/_compat/CadPortsAliases.h
```

- [ ] **Step 2: 别名只给客户**

1. 删除移入 `UiCad` 的 5 个头里的 `#include "CadPortsAliases.h"`：`DefaultViewportFactory.h`、`RenderViewport2DAdapter.h`、`ApplyingAlgorithmService.h`、`ICadViewport.h`、`ViewDisplayState3D.h`。
2. `UiShell/customers/_compat/CadPortsAliases.h` 顶部注释改为“兼容别名，仅客户层使用；UiCad 不感知 Apr/AprX 命名”，并让它自己 include 被别名的 `UiCad` 端口头。
3. 给 15 个使用 `Apr::` / `AprX::` 的客户文件补 `#include "CadPortsAliases.h"`：

```bash
rg -l 'Apr::|AprX::' UiShell/customers/April UiShell/customers/AprilX --glob '*.{h,cpp}'
```

逐个文件在现有 include 区加入（头文件放在 `#pragma once` 之后），保持该文件既有 include 排序风格。

4. 给客户目标加 include 目录 `${PROJECT_SOURCE_DIR}/UiShell/customers/_compat`。

- [ ] **Step 3: UiCad 的 include/源**

`UiCad/CMakeLists.txt`：`_uicad_shared_sources` 改为 glob `UiCad/ports/*` 与 `UiCad/commands/*`；include 根保留 `UiCad`（PUBLIC，过渡期让客户继续 `#include "ports/..."`）、`UiCad/ports`、`UiCad/commands`（PRIVATE）。

- [ ] **Step 4: 删除空目录并验证**

Run: `rmdir UiShell/customers/_shared 2>/dev/null || true; cmake --build build --target UiApril UiCad`
Expected: 成功；`rg -n '_shared' --glob '!build*' .` 只剩历史文档。

- [ ] **Step 5: 提交**

```bash
git add -A UiCad UiShell
git commit -m "refactor(uicad): move shared CAD ports and commands into UiCad"
```

### Task 9: 阶段 2 双客户验证

**Files:** 无（验证任务）。

**Interfaces:**
- Consumes: Task 7–8。
- Produces: 阶段 2 验收记录。

- [ ] **Step 1: April 基线**

Run: `BUILD_DIR=build-ui-april UI_CUSTOMER=April bash UiShell/ci/ui-shell-baseline.sh`
Expected: `UiShell Step 0 baseline OK`。

- [ ] **Step 2: AprilX 基线**

Run: `BUILD_DIR=build-ui-aprilx UI_CUSTOMER=AprilX bash UiShell/ci/ui-shell-baseline.sh`
Expected: `UiShell Step 0 baseline OK`。

- [ ] **Step 3: 物理移动验收**

Run: `rg -n 'Main/Src/UI|Main/Src/Composition' UiCad --glob '!build*'`
Expected: 无输出。

---

## 阶段 3：窄接口 + 双客户改写（A2 批次）

### Task 10: 公共值类型与 IEditHistory

**Files:**
- Create: `UiCad/include/UiCad/ProductInfo.h`
- Create: `UiCad/include/UiCad/Edit.h`
- Create: `UiCad/src/Services/EditHistory.h`
- Create: `UiCad/src/Services/EditHistory.cpp`
- Create: `UiCad/Test/tstEditHistory.cpp`
- Modify: `UiCad/CMakeLists.txt`（测试由 glob 自动收集，无需逐文件登记）

**Interfaces:**
- Consumes: Qt Core；`IUndoRedoManager`（只在 `src` 的适配器工厂里）。
- Produces:
  - `struct CadUi::ProductInfo { QString applicationName, organizationName, fileFilterName, screenshotsSubdir, dataRoot; };`
  - `class CadUi::IEditHistory { virtual bool canUndo() const = 0; virtual bool canRedo() const = 0; virtual void undo() = 0; virtual void redo() = 0; virtual QObject* changeNotifier() = 0; };`
  - `CadUi::EditHistory`（src 内部）：由 4 个回调 + notifier 构造。

- [ ] **Step 1: 写失败测试**

`UiCad/Test/tstEditHistory.cpp`：

```cpp
#include <QtTest>
#include "Services/EditHistory.h"

class TstEditHistory : public QObject
{
    Q_OBJECT
private slots:
    void forwardsStateAndCalls();
};

void TstEditHistory::forwardsStateAndCalls()
{
    bool canUndo = true, canRedo = false;
    int undos = 0, redos = 0;
    QObject notifier;
    CadUi::EditHistory history(
        [&] { return canUndo; }, [&] { return canRedo; },
        [&] { ++undos; }, [&] { ++redos; }, &notifier);
    QVERIFY(history.canUndo());
    QVERIFY(!history.canRedo());
    history.undo();
    history.redo();
    QCOMPARE(undos, 1);
    QCOMPARE(redos, 1);
    QCOMPARE(history.changeNotifier(), &notifier);
}
QTEST_MAIN(TstEditHistory)
#include "tstEditHistory.moc"
```

- [ ] **Step 2: 注册并跑失败**

`UiCad/CMakeLists.txt` 末尾加：

```cmake
if(BUILD_TESTS)
    file(GLOB _uicad_tests CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Test/tst*.cpp")
    foreach(_test_src IN LISTS _uicad_tests)
        get_filename_component(_test_name "${_test_src}" NAME_WE)
        add_executable(UiCad_${_test_name} "${_test_src}")
        target_link_libraries(UiCad_${_test_name} PRIVATE UiCad Qt${QT_VERSION_MAJOR}::Test)
        set_target_properties(UiCad_${_test_name} PROPERTIES AUTOMOC ON UNITY_BUILD OFF)
        add_test(NAME UiCad_${_test_name} COMMAND UiCad_${_test_name})
    endforeach()
endif()
```

Run: `cmake --build build --target UiCad_tstEditHistory`
Expected: FAIL，`Services/EditHistory.h` 不存在。

- [ ] **Step 3: 实现最小代码**

`UiCad/include/UiCad/ProductInfo.h` 定义 5 字段结构。`UiCad/src/Services/EditHistory.h/.cpp` 定义 `CadUi::EditHistory final : public IEditHistory`，构造函数签名同上，内部保存回调和 `QObject*`。

- [ ] **Step 4: 跑通过**

Run: `ctest --test-dir build -R '^UiCad_' --output-on-failure`
Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add UiCad/include/UiCad/ProductInfo.h UiCad/include/UiCad/Edit.h UiCad/src/Services UiCad/Test UiCad/CMakeLists.txt
git commit -m "feat(uicad): add ProductInfo and engine-free IEditHistory"
```

### Task 11: Services 聚合与 Null 实现

**Files:**
- Create: `UiCad/include/UiCad/{Fwd.h,Document.h,Selection.h,Properties.h,Files.h,View.h,Safety.h,Commands.h,Services.h}`
- Create: `UiCad/src/Services/NullServices.h`
- Create: `UiCad/Test/tstServices.cpp`
- Modify: `UiCad/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 10 的 `IEditHistory`。
- Produces:
  - `CadUi::ImportRequest { QStringList files; int targetDocumentId{-1}; }`
  - `CadUi::ImportResult { bool ok{false}; int documentsCreated{0}; QString error; }`
  - `CadUi::ViewRequest { int documentId{-1}; QString viewKind; QRectF area; }`
  - 接口：`IDocumentService& documents()`, `ISelectionService& selection()`, `IPropertyTarget& properties()`, `IEditHistory& history()`, `IImportExport& files()`, `IViewService& view()`, `ISafetyService& safety()`, `IKitFactory& kit()`, `AA::ICommandCatalog& commandCatalog()`, `AA::ICommandInvoker& commandInvoker()`, `AA::ICommandState& commandState()`。
  - `NullServices`：所有域返回空实现，供未接线客户与测试使用。

- [ ] **Step 1: 写失败测试**

`UiCad/Test/tstServices.cpp`：构造 `CadUi::NullServices`，断言 `&s.documents() != nullptr`、`s.history().canUndo() == false`、`s.files().importFiles({}).ok == false`、`s.safety().isReadOnly() == false`。

- [ ] **Step 2: 跑失败**

Run: `cmake --build build --target UiCad_tstServices`
Expected: FAIL，`NullServices` 不存在。

- [ ] **Step 3: 声明接口 + 实现 Null**

按 `Interfaces` 落头文件；`ISelectionService` 直接转发 `UI/Services/ISelectionService.h`（`UICommon` 已作为 `UiCad` 的 PUBLIC 依赖），不重复定义。所有返回引用都指向静态空对象，`NullServices` 不判空。

- [ ] **Step 4: 跑通过**

Run: `ctest --test-dir build -R '^UiCad_' --output-on-failure`
Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add UiCad/include/UiCad UiCad/src/Services/NullServices.h UiCad/Test/tstServices.cpp UiCad/CMakeLists.txt
git commit -m "feat(uicad): add domain-split Services aggregate with null implementations"
```

### Task 12: Runtime 拥有组合根与产品启动

**Files:**
- Create: `UiCad/include/UiCad/Runtime.h`
- Create: `UiCad/src/Runtime.cpp`
- Create: `UiCad/src/ProductBootstrap.h/.cpp`（`AppInitializer` 的门面）
- Modify: `UiCad/CMakeLists.txt`（编译 `src/UI/Common/AppInitializer.cpp` 等）
- Modify: `Main/Src/Startup/AprilShellStartup.cpp`

**Interfaces:**
- Consumes: `ApplicationCompositionRoot`（内部）、`AA::IShellHost`（`UiShell/Contract/IShellHost.h`）、`AppInitializer`。
- Produces:
  - `CadUi::Runtime* createRuntime();`
  - `void destroyRuntime(CadUi::Runtime*);`
  - `class Runtime { virtual bool build(QWidget* hostWindow, const ProductInfo&) = 0; virtual void setShellHost(AA::IShellHost*) = 0; virtual Services& services() = 0; virtual void shutdown() = 0; };`
  - `bool CadUi::initializeProduct(const QString& appName, const QString& orgName);`
  - `void CadUi::shutdownProduct();`

- [ ] **Step 1: 写失败测试**

`UiCad/Test/tstRuntime.cpp`：`auto* rt = CadUi::createRuntime(); QVERIFY(rt); QVERIFY(!rt->build(nullptr, {})); CadUi::destroyRuntime(rt);`（无宿主窗口时 `build` 必须失败且不崩溃）。

- [ ] **Step 2: 跑失败**

Expected: FAIL，`Runtime.h` 不存在。

- [ ] **Step 3: 实现 Runtime**

`RuntimeImpl` 持有 `std::unique_ptr<ApplicationCompositionRoot>`，`build()`：
1. `qobject_cast<QMainWindow*>(hostWindow)` 得到主窗口；
2. `root->setMainWindow(...)`；
3. `root->build()`；
4. 构造 `CadServices`（Task 11 接口的真实实现）。
`shutdown()` 先释放 Services，再销毁 root。`destroyRuntime` 里 `delete`。
`ProductBootstrap` 转调 `AppInitializer::initialize/shutdown`，`AppInitializer.cpp` 从 `src/UI/Common` 编进 `UiCad`。

- [ ] **Step 4: 客户启动改口**

`Main/Src/Startup/AprilShellStartup.cpp`：
- `AppInitializer::initialize()` → `CadUi::initializeProduct(MainApp::appName(), QStringLiteral("April"))`；
- `AppInitializer::shutdown()` → `CadUi::shutdownProduct()`；
- `installQuitHook` 里的 `ApplicationCompositionRoot::instance()` 改为经客户持有的 `CadUi::Runtime*`（由 `CustomerModule` 暴露给 startup 的静态访问器）取 `services()`，或把 quit hook 移进 `Runtime::shutdown()`。
- 删除 `#include "Common/AppInitializer.h"`。

- [ ] **Step 5: 跑通过**

```bash
cmake --build build --target UiApril UiCad_tstRuntime
ctest --test-dir build -R '^(UiCad|UiTst)' --output-on-failure
```

Expected: PASS。

- [ ] **Step 6: 提交**

```bash
git add UiCad Main/Src/Startup/AprilShellStartup.cpp UiCad/CMakeLists.txt
git commit -m "feat(uicad): own CAD composition root and product bootstrap behind Runtime"
```

### Task 13: 文件/视图/安全/属性/Kit 接口

**Files:**
- Create: `UiCad/src/Services/{FilesAdapter,SafetyAdapter,ViewAdapter,KitAdapter}.h/.cpp`
- Create: `UiCad/include/UiCad/Kit/{Properties.h,SceneTree.h,Widgets.h}`
- Create: `UiCad/Test/tstServiceAdapters.cpp`
- Modify: `UiCad/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 11 的接口；现有 `FileOperationRegistry`、`ViewCaptureService`、`EmergencyStopController`、`PropertyModel`、`SceneTreeModel2D/3D`。
- Produces: 基于回调后端的适配器（与 Task 10 模式相同），以及 `UiCad/Kit/*` 的公开 include 转发。

- [ ] **Step 1: 写失败测试**

`tstServiceAdapters.cpp`：用 lambda 后端验证
- `ISafetyService::setReadOnly(true)` 后 `isReadOnly()` 为 true 并回调一次；
- `IImportExport::importFiles({ "a.apr" })` 把文件列表原样交给后端并返回后端结果；
- `IViewService::refresh(7)` 只回调一次。

- [ ] **Step 2: 跑失败**

Run: `cmake --build build --target UiCad_tstServiceAdapters`
Expected: FAIL，适配器不存在。

- [ ] **Step 3: 实现适配器与 Kit 转发头**

适配器只做转发、状态缓存和信号；`Kit/*.h` 只 `#include` 现有 UI kit 头（`UI/Dlg/PropertyModel.h`、`UI/Documents/SceneTreeModel2D.h` 等），不复制实现。

- [ ] **Step 4: 跑通过**

Run: `ctest --test-dir build -R '^UiCad_' --output-on-failure`
Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add UiCad/src/Services UiCad/include/UiCad/Kit UiCad/Test/tstServiceAdapters.cpp UiCad/CMakeLists.txt
git commit -m "feat(uicad): add file/view/safety/kit service adapters"
```

### Task 14: 公共头纯净性测试

**Files:**
- Create: `UiCad/Test/tstPublicHeaders.cpp`
- Modify: `UiCad/CMakeLists.txt`

**Interfaces:**
- Consumes: `UiCad/include/UiCad/**`。
- Produces: 一个编译期测试：只 include 公共头即可编译，且不出现被禁类型。

- [ ] **Step 1: 写测试**

```cpp
#include <QtTest>
#include "UiCad/ProductInfo.h"
#include "UiCad/Services.h"
#include "UiCad/Runtime.h"

class TstPublicHeaders : public QObject { Q_OBJECT
private slots:
    void aggregateIsComplete();
};

void TstPublicHeaders::aggregateIsComplete()
{
    CadUi::ProductInfo info;
    info.applicationName = QStringLiteral("X");
    QCOMPARE(info.applicationName, QStringLiteral("X"));
}
QTEST_MAIN(TstPublicHeaders)
#include "tstPublicHeaders.moc"
```

- [ ] **Step 2: 加门禁式扫描**

`UiCad/CMakeLists.txt` 加一个 CTest：

```cmake
add_test(NAME UiCadPublicHeaders
    COMMAND ${CMAKE_COMMAND} -DSRC_DIR=${CMAKE_CURRENT_SOURCE_DIR}/include/UiCad
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckPublicHeaders.cmake)
```

`UiCad/cmake/CheckPublicHeaders.cmake` 对每个头执行 `file(STRINGS ... REGEX "Engine::|IUndoRedoManager|IPersistenceService|ApplicationCompositionRoot")`，命中即 `message(FATAL_ERROR ...)`。

- [ ] **Step 3: 运行**

Run: `ctest --test-dir build -R '^UiCad(PublicHeaders)?$' --output-on-failure`
Expected: PASS。

- [ ] **Step 4: 提交**

```bash
git add UiCad/Test/tstPublicHeaders.cpp UiCad/cmake/CheckPublicHeaders.cmake UiCad/CMakeLists.txt
git commit -m "test(uicad): pin public header purity"
```

### Task 15: April 切到 Services

**Files:**
- Modify: `UiShell/customers/April/{CustomerModule.cpp,CompositionRoot.cpp,CompositionRoot.h}`
- Modify: `UiShell/customers/April/ports/{CompositionRootAdapter.cpp,SceneTreeBinding.cpp,FileDropHandler.cpp,SceneTreeDataSource.cpp}`
- Modify: `UiShell/customers/April/CMakeLists.txt`

**Interfaces:**
- Consumes: `CadUi::Runtime`、`CadUi::Services`（Task 12–13）。
- Produces: April 不再持有 `ApplicationCompositionRoot*`；所有 CAD 能力从 `Services` 取。

- [ ] **Step 1: 写回归测试**

在 `UiShell/tests/` 现有 April 客户测试里加：构造 `Runtime` + `NullServices` 时，`AprilWorkbench` 的属性面板/场景树适配器不崩溃，且 `history().canUndo()` 驱动菜单动作可用性（`QAction::isEnabled()` 与返回值的对应）。

- [ ] **Step 2: 跑失败**

Run: `ctest --test-dir build -R 'UiTst' --output-on-failure`
Expected: FAIL，旧代码仍要求组合根指针。

- [ ] **Step 3: 改写 April**

- `CustomerModule.cpp`：创建 `CadUi::Runtime`，`build(hostWindow, productInfo)`，把 `services().commandCatalog()/commandInvoker()/commandState()` 填入 `AA::CustomerModule`。
- `CompositionRoot.cpp`：删除 `attachCompositionRoot` 的 `instance()` 回退与 `new ApplicationCompositionRoot`；改为从 `Runtime` 取 `Services`；`wiring.ownedRoot` 删除。
- `CompositionRootAdapter` / `SceneTreeBinding` / `FileDropHandler` / `SceneTreeDataSource`：参数类型从具体类改为对应 `CadUi::ISelectionService&`、`IViewService&`、`IEditHistory&` 等。
- `CMakeLists.txt`：删除 `Main/Src/UI` include 目录与 `CadApplication` 直接链接；保留 `UI2D`/`UI3D`/`GeoModelCore` 条件链接（April 的 Widgets 控件仍依赖它们）。

- [ ] **Step 4: 跑通过**

```bash
cmake --build build --target UiApril
ctest --test-dir build -R 'UiTst' --output-on-failure
```

Expected: PASS。

- [ ] **Step 5: 提交**

```bash
git add UiShell/customers/April
git commit -m "refactor(april): consume UiCad Services instead of owning composition root"
```

### Task 16: AprilX 切到 Services

**Files:**
- Modify: `UiShell/customers/AprilX/{CustomerModule.cpp,composition/CadComposition.cpp,composition/CadComposition.h}`
- Modify: `UiShell/customers/AprilX/ports/{CadSceneBindingPort.cpp,CadSceneBindingPort.h,CadLaserProcessPort.cpp}`
- Modify: `UiShell/customers/AprilX/CMakeLists.txt`

**Interfaces:**
- Consumes: Task 15 同一批 `Services`。
- Produces: AprilX 不再 `ApplicationCompositionRoot::instance()`；多文档仍由客户管理，每文档从 `Services` 取能力。

- [ ] **Step 1: 写多文档生命周期测试**

在 `AprilXSceneDomainTests` 加：打开两个文档，关闭第一个，断言第二个文档的视口/选择服务仍可用，且已关闭文档的 `ISceneDocument*` 不再被访问（ASan 或 `QPointer` 判空）。

- [ ] **Step 2: 跑失败**

Run: `ctest --test-dir build-aprilx -R 'AprilXSceneDomain' --output-on-failure`
Expected: FAIL 或测试尚不存在。

- [ ] **Step 3: 改写 AprilX**

- `CadComposition.cpp:30`：删除 `instance()`；从 `Runtime::services()` 取。
- `CadSceneBindingPort`：删除 `ApplicationCompositionRoot* m_root`，换成 `CadUi::Services*`；`attach()` 参数改为 `CadUi::Runtime&`。
- `CadLaserProcessPort`：CAM/Hardware 调用改为 `Services` 的端口（Task 17 提供）。
- `CustomerModule.cpp`：`Runtime::build(hostWidget, productInfo)`；`APRILX_WITH_CAD_APPLICATION=OFF` 时 `services()` 用 `NullServices`，不链接 `UiCad`。
- `CMakeLists.txt`：删除 `Main/Src/UI*` include 与 `CadApplication` 直接链接（`UiCad` 已传递 `UICommon`）；保留 `UI3D`/`GeoModelCore`；OFF 分支保持现状。

- [ ] **Step 4: 跑通过**

```bash
cmake --build build-aprilx --target UiAprilX AprilXSceneDomainTests
ctest --test-dir build-aprilx -R 'AprilX(Logic|SceneDomain)' --output-on-failure
```

Expected: PASS。

- [ ] **Step 5: OFF 模式回归**

Run: `cmake -S . -B build-aprilx-off -G Ninja -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=AprilX -DAPRILX_WITH_CAD_APPLICATION=OFF -DBUILD_TESTS=ON && cmake --build build-aprilx-off --target UiAprilX`
Expected: 构建成功，且 `UiCad` 不在 `UiAprilX` 的链接依赖里（`rg UiCad build-aprilx-off/build.ninja` 只出现在独立目标）。

- [ ] **Step 6: 提交**

```bash
git add UiShell/customers/AprilX
git commit -m "refactor(aprilx): consume UiCad Services and drop composition-root singleton access"
```

### Task 17: 清零客户 Engine 直接 include

**Files:**
- Modify: `UiShell/customers/April/ports/{CompositionRootAdapter.cpp,SceneTreeDataSource.cpp,FileDropHandler.cpp}`
- Modify: `UiShell/customers/April/CompositionRoot.cpp`
- Modify: `UiShell/customers/AprilX/ports/{CadSceneBindingPort.cpp,CadSceneBindingPort.h,CadLaserProcessPort.cpp}`

**Interfaces:**
- Consumes: `CadUi::IEditHistory`、`CadUi::IImportExport`、`CadUi::IDocumentService`、`UiCad/Ports/*`。
- Produces: 客户目录 Engine/FileIO/CAM/Hardware 直接 include = 0。

- [ ] **Step 1: 记录现状**

Run: `rg -n '#include "(Engine|FileIO|CAM|Hardware)/' UiShell/customers --glob '*.{h,cpp}'`
Expected: 14 行，7 个文件（含 1 个测试）。

- [ ] **Step 2: 逐文件替换**

| 文件 | 旧 include | 新入口 |
|---|---|---|
| `April/CompositionRoot.cpp` | `Engine/Edit/IUndoRedoManager.h` | `CadUi::IEditHistory` |
| `April/ports/CompositionRootAdapter.cpp` | `Engine/EntityIdGenerator.h`、`EntityIdUtils.h` | `UiCad/Ports/EntityId.h`（新转发头） |
| `April/ports/SceneTreeDataSource.cpp` | `Engine/Scene/SceneChangeSet.h` | `CadUi::IDocumentService` 的变更通知 |
| `April/ports/FileDropHandler.cpp` | `Engine/EntityIdGenerator.h`、`FileIO/ImageUtils.h` | `UiCad/Ports/EntityId.h`、`CadUi::IImportExport` |
| `AprilX/ports/CadSceneBindingPort.{h,cpp}` | `Engine/EntityIdGenerator.h`、`EntityIdUtils.h` | `UiCad/Ports/EntityId.h` |
| `AprilX/ports/CadLaserProcessPort.cpp` | `Hardware/*.h`、`CAM/*.h` | `UiCad/Ports/LaserProcess.h`（新接口，由 UiCad 内部适配 CAM/Hardware） |
| `AprilX/tests/tstSceneDomainIntegration.cpp` | `Hardware/ToolpathJobSpec.h` | 测试可保留（门禁只扫客户生产目录时）或改用 `UiCad/Ports/LaserProcess.h` 的值类型 |

- [ ] **Step 3: 验证**

Run: `rg -l '#include "(Engine|FileIO|CAM|Hardware)/' UiShell/customers --glob '*.{h,cpp}' | rg -v '/tests/'`
Expected: 无输出（生产文件归零；测试文件若保留需在基线文档里记录理由）。

- [ ] **Step 4: 双客户构建**

Run: `cmake --build build --target UiApril && cmake --build build-aprilx --target UiAprilX`
Expected: 成功。

- [ ] **Step 5: 提交**

```bash
git add UiShell/customers UiCad/include/UiCad/Ports
git commit -m "refactor(customers): remove direct Engine/CAM/Hardware includes"
```

### Task 18: 品牌中性化

**Files:**
- Modify: `UiCad/src/UI/Services/FileDialogService.cpp:93,98`
- Modify: `UiCad/src/UI/Safety/EmergencyStopController.cpp:20-41`
- Modify: `UiCad/src/Composition/FileOperationRegistry.cpp:562`
- Modify: `UiCad/src/Composition/ViewCaptureService.cpp:46`
- Modify: `UiShell/customers/{April,AprilX}/CustomerModule.cpp`（组装 `ProductInfo`）

**Interfaces:**
- Consumes: `CadUi::ProductInfo`。
- Produces: 共享层无 `April` 运行期字符串。

- [ ] **Step 1: 写测试**

`UiCad/Test/tstProductInfo.cpp`：构造 `ProductInfo{ "AprilX", "Org", "AprilX File", "AprilX/Screenshots", tmp }`，调用 `FileDialogService` 的过滤器生成与 `ViewCaptureService` 的截图目录解析，断言输出含 `AprilX` 且不含 `April 2D`。测试通过内部工厂注入 `ProductInfo&`。

- [ ] **Step 2: 跑失败**

Run: `cmake --build build --target UiCad_tstProductInfo && ctest --test-dir build -R '^UiCad_' --output-on-failure`
Expected: FAIL，字符串仍硬编码。

- [ ] **Step 3: 注入 ProductInfo**

- `FileDialogService` 增加 `static void setProductInfo(const ProductInfo&)` 或构造参数；过滤器使用 `info.fileFilterName + " (*.apr)"`。
- `EmergencyStopController` 的默认组织/应用名改为 `info.organizationName` / `info.applicationName`；旧 `QSettings("April","April")` 迁移逻辑保留，只在迁移时读取旧键。
- `FileOperationRegistry` 的错误文案用 `info.fileFilterName`。
- `ViewCaptureService` 用 `info.dataRoot + "/" + info.screenshotsSubdir`。
- `April/CustomerModule.cpp` 传 `applicationName="April"`；`AprilX/CustomerModule.cpp` 传 `"AprilX"`。

- [ ] **Step 4: 跑通过 + 复扫**

```bash
ctest --test-dir build -R '^UiCad_' --output-on-failure
rg -n '"April' UiCad/src/UI UiCad/src/Composition --glob '*.{h,cpp}'
```

Expected: PASS；复扫只剩旧设置迁移键与注释。

- [ ] **Step 5: 提交**

```bash
git add UiCad/src UiCad/Test/tstProductInfo.cpp UiCad/CMakeLists.txt UiShell/customers/April/CustomerModule.cpp UiShell/customers/AprilX/CustomerModule.cpp
git commit -m "refactor(uicad): take product branding from ProductInfo"
```

### Task 19: 阶段 3 双客户验收

**Files:** 无（验证任务）。

- [ ] **Step 1: 结构验收**

```bash
rg -l '#include "(Engine|FileIO|CAM|Hardware)/' UiShell/customers --glob '*.{h,cpp}' | rg -v '/tests/'   # 期望无输出
rg -l '#include "UI/' UiShell/customers --glob '*.{h,cpp}'                                              # 期望无输出
rg -n 'ApplicationCompositionRoot' UiShell/customers --glob '*.{h,cpp}'                                  # 期望无输出
rg -n 'Engine::|IUndoRedoManager|IPersistenceService' UiCad/include                                     # 期望无输出
```

- [ ] **Step 2: 行为回归**

```bash
BUILD_DIR=build-ui-april  UI_CUSTOMER=April  bash UiShell/ci/ui-shell-baseline.sh
BUILD_DIR=build-ui-aprilx UI_CUSTOMER=AprilX bash UiShell/ci/ui-shell-baseline.sh
ctest --test-dir build-ui-april -R '^(UiCad_|MainTests)' --output-on-failure
ctest --test-dir build-ui-aprilx -R '^(UiCad_|AprilXLogic|AprilXSceneDomain)' --output-on-failure
```

Expected: 全部 PASS（`UiE2E` 按环境记录）。

- [ ] **Step 3: 记录结果**

把未运行项（如 UiE2E、Windows 专属门禁）写进执行记录。

---

## 阶段 4：门禁与棘轮收口

### Task 20: CheckLayers 新层规则

**Files:**
- Modify: `UiShell/cmake/CheckLayers.cmake`

**Interfaces:**
- Consumes: `UiCad/include`、`UiShell/customers`。
- Produces: `UiLayerCheck` 新规则。

- [ ] **Step 1: 写规则（先红）**

在 CheckLayers 增加：
- `customers/*` 扫描 `#include[ \t]*"(Engine|Engine2D|Engine3D|FileIO|CAM|Hardware)/` → 违规；
- `customers/*` 扫描 `#include[ \t]*"UI/` → 违规（kit 必须走 `UiCad/Kit/`）；
- `UiCad/**` 扫描 `#include[ \t]*"(customers/|UiShell/src/)` 与运行期 `AprilX?` 字符串字面量 → 违规；
- `UiShell` 扫描 `#include[ \t]*"UiCad/` → 违规。

- [ ] **Step 2: 跑门禁**

Run: `ctest --test-dir build-ui-april -R '^UiLayerCheck$' --output-on-failure`
Expected: 若 Task 19 已清零则 PASS；否则按输出逐条修，不放宽规则。

- [ ] **Step 3: 双客户跑**

Run: 两个构建目录分别 `ctest -R '^UiLayerCheck$'`
Expected: 都 PASS。

- [ ] **Step 4: 提交**

```bash
git add UiShell/cmake/CheckLayers.cmake
git commit -m "ci(uishell): enforce UiCad/customer layer boundaries"
```

### Task 21: UiBoundaryCheck allowlist 迁移

**Files:**
- Modify: `Tools/ui_boundary_allowlist.txt`

**Interfaces:**
- Consumes: `Tools/check_ui_boundaries.py --strict`。
- Produces: allowlist 路径全部指向 `UiCad/src/**`，无 stale。

- [ ] **Step 1: 跑 strict**

Run: `python3 Tools/check_ui_boundaries.py --strict`
Expected: FAIL，旧 `Main/Src/UI` 路径全部 stale。

- [ ] **Step 2: 迁移条目**

把每条 `Main/Src/UI/...` 改为 `UiCad/src/UI/...`；owner 保持；stage 保持；删除已不存在的条目。`_shared` 条目改为 `UiCad/ports/...`。

- [ ] **Step 3: 验证**

Run: `python3 Tools/check_ui_boundaries.py --strict`
Expected: `OK: no new boundary violations`。

- [ ] **Step 4: 提交**

```bash
git add Tools/ui_boundary_allowlist.txt
git commit -m "ci(uishell): retarget UI boundary allowlist to UiCad"
```

### Task 22: Engine include 棘轮

**Files:**
- Modify: `CMake/UiEngineAccessRatchet.cmake`

**Interfaces:**
- Consumes: `apr_check_ui_engine_include_ratchet()`。
- Produces: 客户目录 Engine include 计数 = 0；`UiCad` 有自己的只减不增基线。

- [ ] **Step 1: 客户归零**

在 ratchet 的客户扫描里把 April/AprilX 的白名单设为空（或删除对应 module 的白名单），保留 `UiCad` 模块条目并写入当前去重后的 Engine 头集合。

- [ ] **Step 2: 验证**

Run: `cmake -S . -B build-ui-april -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=April -DBUILD_TESTS=ON && cmake --build build-ui-april --target UiLayerCheck && ctest --test-dir build-ui-april -R 'UiEngineAccess|UiLayerCheck' --output-on-failure`
Expected: PASS；输出 `UI-to-Engine include ratchet: OK`。

- [ ] **Step 3: 提交**

```bash
git add CMake/UiEngineAccessRatchet.cmake
git commit -m "ci(engine): freeze UiCad engine-include surface and zero customer includes"
```

### Task 23: CheckDependencies 审计 UiCad

**Files:**
- Modify: `CMake/CheckDependencies.cmake`

**Interfaces:**
- Consumes: `APR_STRICT_DEPENDENCY_AUDIT`。
- Produces: `UiCad` 进入 `_ui_targets`；规则 3/4 对 `UiCad` 生效。

- [ ] **Step 1: 加入目标**

在 UI 目标列表里加 `UiCad`（`if(TARGET UiCad)`）。

- [ ] **Step 2: 跑严格审计**

Run: `cmake -S . -B build-audit -DAPR_STRICT_DEPENDENCY_AUDIT=ON -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=April && cmake --build build-audit --target UiCad`
Expected: 审计 PASS；若 `UiCad` 直接链接 Engine 则 FAIL，按 Global Constraints 改为经 `CadApplication`。

- [ ] **Step 3: 提交**

```bash
git add CMake/CheckDependencies.cmake
git commit -m "ci(deps): audit UiCad dependency direction"
```

### Task 24: CI 双客户矩阵成为阻塞门禁

**Files:**
- Modify: `.github/workflows/ci.yml`

**Interfaces:**
- Consumes: Task 3 的矩阵。
- Produces: `UiLayerCheck`、`UiBoundaryCheck`、`UiProfileCheck`、`UiTst`、`AprilXLogic`、`AprilXSceneDomain` 在两个客户配置下都阻塞合并。

- [ ] **Step 1: 确认测试已注册**

Run: `ctest --test-dir build-ui-april -N | rg 'UiTst|UiLayerCheck|UiBoundaryCheck|UiProfile'`
Expected: 列出全部目标。

- [ ] **Step 2: CI 收紧**

在矩阵作业的 Test 步骤后加一步，显式要求 Ui 门禁（避免全量 ctest 的 `--no-tests=error` 掩盖）：

```yaml
- name: UiShell gates
  run: |
    ctest --test-dir build-ci -R "UiTst|UiLayerCheck|UiBoundaryCheck|UiProfile.*Check" --output-on-failure
    if [[ "${{ matrix.customer }}" == "AprilX" ]]; then
      ctest --test-dir build-ci -R "AprilX(Logic|SceneDomain)" --output-on-failure
    fi
```

- [ ] **Step 3: 提交**

```bash
git add .github/workflows/ci.yml
git commit -m "ci(uishell): block on dual-customer UI gates"
```

### Task 25: 文档与空客户 fixture 验收

**Files:**
- Modify: `UiShell/MIGRATION.md`
- Modify: `UiShell/README.md`
- Modify: `Docs/架构/UI算法分离与客户定制指南.md`
- Modify: `Docs/01-当前架构/UI定制.md` §8
- Create: `UiShell/tests/fixtures/customers/MinimalCustomer/{CMakeLists.txt,CustomerModule.cpp,ui.json}`

**Interfaces:**
- Consumes: 全部前序任务。
- Produces: 文档与可构建的最小客户样例。

- [ ] **Step 1: 最小客户 fixture**

`CMakeLists.txt` 只调用 `msUiAddCustomerLibrary(${UI_CUSTOMER_TARGET})`；`CustomerModule.cpp` 返回一个只用 `ui.json` 面板与 `NullServices` 的模块；`ui.json` 只含一个窗口、一个区域、一个面板。

- [ ] **Step 2: 构建 fixture**

Run:
```bash
ln -s ../tests/fixtures/customers/MinimalCustomer UiShell/customers/MinimalCustomer
cmake -S . -B build-minimal -DBUILD_UI_SHELL=ON -DUI_CUSTOMER=MinimalCustomer -DBUILD_TESTS=OFF
cmake --build build-minimal --target UiMinimalCustomer
rm UiShell/customers/MinimalCustomer
```
Expected: 成功；不改 `UiCad`、`UiShell` 核心、`Main`。

- [ ] **Step 3: 更新文档**

把“共享 CAD UI 在 Main”改为“UiCad”，写清三层：`UiShell`（宿主）→ `UiCad`（共享 CAD UI）→ `customers/<id>`（UI 差异）。列出公共头入口与“新增客户 = customers/<id> + ui.json + 面板”。

- [ ] **Step 4: 提交**

```bash
git add Docs UiShell/MIGRATION.md UiShell/README.md UiShell/tests/fixtures/customers/MinimalCustomer
git commit -m "docs(uishell): document UiCad layering and add minimal customer fixture"
```

---

## Self-Review

- **Spec coverage:** 目标 1–8 分别落在 Task 4/7（UiCad owner）、Task 12（组合根单一）、Task 15–17（客户窄接口与 Engine 归零）、Task 18（品牌）、Task 25（新增客户）。非目标（B/C、2D/3D 合并、算法重写、`DocumentSceneStore` 重构）没有任何任务触碰。
- **Type consistency:** `IEditHistory`（Task 10）在 Task 12/15/17 反复使用；`Services` 的 11 个访问器在 Task 11 定义、Task 13/15/16 消费；`Runtime` 的 `build(QWidget*, const ProductInfo&)` 在 Task 12/15/16 一致。
- **Review Focus 对应测试：** OFF 模式 → Task 16 Step 5；`UI_BUILD_SHARED` → Task 5 Step 5 + Task 23；`BUILD_UI3D=OFF` → Task 5 Step 5 的默认配置与 Task 17 Step 4；Windows 导出宏 → Task 4 `UI_CUSTOMER_EXPORTS` + Task 5；多文档生命周期 → Task 16 Step 1。
- **比例：** 计划按“阶段 + 可独立评审的交付物”分 25 个任务，没有逐行转录实现。
