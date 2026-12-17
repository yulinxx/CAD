# P1–P3 协调约束与统一口径

- 日期：2026-12-17
- 状态：执行前必读（与 P1、P2、P3 三份计划配套）
- 作用：固定统计口径、基线数字、跨计划权威接口、构建/验证基线，避免三份计划互相打架或按错误基线验收。

## 1. 统计口径（所有计划统一使用）

| 口径 | 定义 | 命令 |
|---|---|---|
| 生产代码 | 排除 `tests/` 目录 | `find <dir> -type f ... -not -path '*/tests/*'` |
| 客户 LOC | 统计 `.h/.cpp`；客户 UI 总量同时含 `.qml` | 见 §2 的分解表 |
| 公共头 `../` | 去注释前按行统计 include 行数；同时记录文件数 | `grep -rn '#include "\.\./' UiCad/include/UiCad` |
| `UI/` 转发 | **去注释后**匹配 `#include "UI/`（与 `CheckPublicHeaders.cmake` 同口径） | 见 §2.3 脚本 |
| `Eg::` | 门禁口径 = 去注释后匹配；裸文本 = 含注释 | 见 §2.4 |
| Engine 直连 | 客户生产代码（排除 tests）匹配 `#include "(Engine|Engine2D|Engine3D|EngineCommon|FileIO|CAM|Hardware)/"` | `grep -rnE ... UiShell/customers --include='*.h' --include='*.cpp' \| grep -v /tests/` |

## 2. 真实基线（2026-12-17 复核）

### 2.1 客户 LOC 分解（生产代码，排除 tests）

**April：7,923 行（`.h/.cpp`）**

| 分组 | 行数 | 说明 |
|---|---:|---|
| `panels/` | 3,261 | Widgets 面板 |
| `ports/` | 2,564 | 适配/接线（P1 后进 UiCad，P2 删除） |
| `(root)` | 859 | `CompositionRoot.h/cpp` 438 + `CustomerModule.cpp` 421 |
| `algorithm/` | 816 | 阵列算法纵切片（P1 迁入 UiCad） |
| `commands/` | 423 | 命令映射 + `OperationCommandSink` |

**AprilX：7,517 行（`.h/.cpp/.qml`，含 1,550 行 QML）**

| 分组 | 行数 | 说明 |
|---|---:|---|
| `ports/` | 2,701 | 场景仓库/视口工厂/场景绑定/命令端口等（P1 迁入 UiCad，P2 收薄至 ≤ 300） |
| `resources/` | 1,550 | QML 面板（`resources/qml/**`） |
| `model/` | 796 | `DocumentManager/DocumentSession/DocumentLifecycle` |
| `bridge/` | 628 | `AprilXBridge`（QML 数据桥） |
| `commands/` | 476 | 命令映射 + `AprilXCommandSink` |
| `(root)` | 466 | `CustomerModule.cpp` |
| `laser/` | 317 | `LaserJobController` 状态机 |
| `panels/` | 255 | `MultiDocCenterView.*`（**不含 QML**） |
| `qml/` | 190 | QML 目录内的 C++ 支撑文件 |
| `composition/` | 138 | `CadComposition.h/cpp`（P2 删除） |

> 口径提醒：`panels/` 只有 255 行；1,550 行 QML 在 `resources/qml/`。April 没有 `composition/` 目录，`(root)` 859 = `CompositionRoot.*` + `CustomerModule.cpp`。

### 2.2 后门与 Engine 依赖

- `CompositionPorts`：**20 个方法**（13 getter + 3 回调 setter + 4 服务 getter）；客户 **16 个文件 / 34 处引用 / 11 处 `dynamic_cast`**。
- 客户 Engine2D/3D 直连：**12 个文件 / 51 条**（逐文件计数与 P1 §2.2 表一致）。
- `UiShell/cmake/CheckLayers.cmake` 存在 `_customer_engine_debt`（12 项）与 `_customer_engine_debt_caps`（总量上限 52，实测 51）。

### 2.3 公共头

- 公共头总数：**38**（`UiCad/include/UiCad/**/*.h`）。
- 相对转发：**23 个文件 / 27 行** `#include "../`。
- `UI/` 转发（去注释口径）：当前真实值 **7 个文件 / 14 行**：
  `Commands.h=3`、`Properties.h=1`、`Selection.h=1`、`Services.h=1`、`View.h=1`、`Kit/Properties.h=3`、`Kit/Widgets.h=4`。
  注意：`CheckPublicHeaders.cmake` 的 `_ui_forward_caps` 当前仍是 11 个文件 / 26 行（含 `Document.h`、`Safety.h`、`Kit/SceneTree.h`、`Kit/Render.h` 等陈旧条目，且 `Services.h=3` 大于实际 1），P3 WP1 必须以真实值 14 重设基线。

### 2.4 `Eg::` 与单例

- `Eg::`（门禁口径，去注释）：**2 个文件 / 5 处** = `Ports/LaserProcess.h=2` + `Ports/CompositionPorts.h=3`（后者 P1 删除）。
- `Eg::`（裸文本）：另有 4 行注释 = `Document.h:13` 1 行 + `Ports/EntityId.h:9,10,14` 3 行；P3 的 DoD 以门禁口径 0 为准，注释不强制但建议顺手改中性表述。
- `ApplicationCompositionRoot::instance()` 生产调用：**1 处调用**（`UiCad/src/Runtime.cpp:40`）+ **1 处定义**（`UiCad/src/Composition/ApplicationCompositionRoot.cpp:541`）；另 `Runtime.cpp:39` 为注释。无其他生产调用点。

## 3. 跨计划权威接口（避免双套 API）

### 3.1 多文档：`IMultiDocumentHost` 与 `ISceneBinding` 各管一段

**P1 就按以下分工定义，P2 只做公开化与迁移，不再包一层新接口：**

- `UiCad/MultiDocument.h` → `IMultiDocumentHost`（生命周期与执行）：
  - 文档：`createDocument/closeDocument/documentIds/activeDocumentId/activateDocument/isThreeD/setThreeD`；
  - 视口：`createViewport/destroyViewport/viewportForDocument/activateViewport`（`DocumentViewportCallbacks` 传光标/工具回写）；
  - 执行：`importFile/exportFile/executeCommand`；
  - 生命周期回调：`setLifecycleCallbacks(contextCreated/context3DReady/contextReleasing/activeChanged)`。
- `UiCad/MultiDocument.h` 同头（或 `UiCad/SceneBinding.h`）→ `ISceneBinding`（展示/属性/选择读写）：
  - `sceneItems/propertyItems/selectedCount/selectionSummary`；
  - `select/setVisible/setLocked/rename/setProperty/refresh`；
  - `setChangeHandler`。
- P2 的 `MultiDocumentCadClient::documents()` 返回 `IMultiDocumentHost&`，`sceneBinding()` 返回 `ISceneBinding&`；`ISceneBinding` 的实现即 P1 `UiCad/src/Client/SceneBinding` 迁入的 `CadSceneBindingPort` 核心。**`IMultiDocumentHost` 不再重复声明场景项/属性/选择方法。**

### 3.2 算法注册：`ArrayAlgorithm` 不绑定将被下线的 `ApplyingAlgorithmService` 公共头

- P1 新增干净公共头 `UiCad/Algorithms.h`：
  - `IAlgorithmHost`：由 `Services::algorithms()` 提供，内部持有/包装 `CadPorts::ApplyingAlgorithmService` 与 `AA::AlgorithmCatalog`；
  - 方法（示例）：`AA::IAlgorithmService& service()`、`AA::AlgorithmCatalog& catalog()`、`bool registerCompute(id, compute)`、`void setResultApplier(id, AA::IResultApplier*)`、`void setDocumentRevisionSource(id, AA::IDocumentRevisionSource*)`、`void setCallbackGuard(QObject*)`。
- `UiCad/ArrayAlgorithm.h` 只依赖 `Services&`、`AA::IShellRuntime*`、`QWidget*`、`QJsonObject` 等公开类型，**不出现 `CadPorts::ApplyingAlgorithmService`**：
  ```cpp
  namespace CadUi
  {
  class ArrayAlgorithmRegistration
  {
  public:
      virtual ~ArrayAlgorithmRegistration() = default;
      // 从 services.algorithms() 取算法宿主；命令拦截器通过 commandHook 注入产品命令出口。
      virtual bool attach(Services& services, AA::IShellRuntime* shell, QWidget* dialogParent,
                          ArrayCommandHook commandHook) = 0;
  };
  std::unique_ptr<ArrayAlgorithmRegistration> createArrayAlgorithm();
  }
  ```
- 这样 P3 把 `Ports/ApplyingAlgorithmService.h` 内部化时不需要再改 `ArrayAlgorithm.h`；`April` 不再自己 `new ApplyingAlgorithmService`。

### 3.3 命令 ID 与 AprilX OFF 模式

- P1 新增 `UiCad/include/UiCad/CommandIds.h`（纯函数/值枚举：`toolNameForCommandId`、`commandIdForToolName`、`isImportCommand`、`findImportCommandSpec` 等，无 Engine/Qt Widgets 依赖）与实现 `UiCad/commands/CommandIds.cpp`。
- `UiCad` 增加一个轻量 STATIC 目标 `UiCadCommandIds`（只含 `CommandIds.cpp`，不拉入 `UiCad` 主库）。
- AprilX 的 `APRILX_WITH_CAD_APPLICATION=OFF` 分支改为链接 `UiCadCommandIds`（或直接编译 `CommandIds.cpp`），**不再直接编译 `UiCad/commands/CadCommandExecution.cpp`，不再把 `UiCad/commands` 加进 include 路径**。`CadCommandExecution.{h,cpp}` 保留在 `UiCad/commands/` 内部。

### 3.4 激光接口过渡

- 目标签名见 P3 §4.2（`LaserJobRequest{ documentId, spec }`）。
- 过渡策略：先加新重载 `startJob(const LaserJobRequest&, QString&)` 与 `compileLaserPreview(const QString& documentId, ...)`，旧签名保留并标 `[[deprecated]]` 一个提交周期；同步更新 `Services`/`NullServices`/`LaserJobService`/AprilX `CadLaserProcessPort`、`CadLaserJobTransport`、测试与 P2 客户端封装；旧签名调用点清零后删除旧重载与 `Eg::` 前向声明。

## 4. 构建与验证基线

- 固定使用现有两个配置目录（不新建默认目录）：
  - April：`build/` — `UI_CUSTOMER=April`、`CMAKE_BUILD_TYPE=Release`、`BUILD_TESTS=ON`、`BUILD_UI3D=ON`、`APRILX_WITH_CAD_APPLICATION=ON`；
  - AprilX：`build-aprilx/` — `UI_CUSTOMER=AprilX`、其余同上；
  - AprilX OFF 回归：`build-aprilx-off/` — `APRILX_WITH_CAD_APPLICATION=OFF`（仅在改动 AprilX CMake/OFF 路径时跑）。
- 开工前：`git status --short`；工作区已有未提交改动（`UiCad/src/UI/Render/SceneRefreshCoordinator.*`、`UiCad/src/UI/Test/ViewportRefreshRegressionTests.cpp`、`CMake/UiEngineAccessRatchet.cmake` 等）先提交到独立分支或 stash，计划内提交不得混入。
- 门禁基线（双目录均绿）：`UiLayerCheck`、`UiBoundaryCheck`、`UiProfileCheck`、`UiCadPublicHeaders`。
- 测试基线：April `UiTst*`、`UiCad_tst*`；AprilX `AprilXLogic`、`AprilXSceneDomain`、`UiCad_tst*`。

## 5. 模板与夹具规则

- `UiShell/customers/_template/` 就是可构建的最小客户（含 `CMakeLists.txt`、`ui.json`、`CustomerModule.cpp`、示例面板），**不再另建 `tests/fixtures/.../StandardCadFixture`**。
- 新客户验收：`cmake -DUI_CUSTOMER=_template ...` 能配置/构建/通过门禁与冒烟（脚本 `Tools/check-new-customer.sh`）。
- `_template` 视为真实客户目录：`CheckLayers.cmake` 与 `Tools/check_ui_boundaries.py` 的 `customers/*` 规则同样适用（不得 include Engine/内部路径），无需排除；`ui.json` 必须是完整合法 profile，确保 `UiProfileCheck` 在 `UI_CUSTOMER=_template` 下通过。

## 6. 公共头三层分类（P1 起即按此放文件，P3 用门禁固化）

| 分类 | 路径 | 允许 include | 门禁 |
|---|---|---|---|
| 领域契约 | `UiCad/include/UiCad/*.h`（含 `Layers.h`、`Algorithms.h`、`CommandIds.h`、`MultiDocument.h` 等） | 自有公共头、Qt、`UiShell/Contract/*`、白名单 UICommon 接口 | 禁 `../`、禁内部目录、禁实现/引擎类型 |
| Kit | `UiCad/include/UiCad/Kit/*.h` | 同上 + UICommon 公共头（`UI/...` 来自 `UI/Common/Include`，白名单只减不增） | 禁 `../`、禁内部目录 |
| Client | `UiCad/include/UiCad/Client/*.h` | 同领域契约 | 同领域契约 |
| 内部 | `UiCad/src/**`、`UiCad/ports/**`、`UiCad/commands/**` | 任意（可 include Engine/UI2D/UI3D） | 不得进入客户 include 路径 |

## 7. 依赖与顺序

```text
P1 WP0-WP1（契约/服务/CommandIds/Algorithms） ──> P1 WP2 April ──> P1 WP3 AprilX ──> P1 WP4 删白名单
        │                                                                 │
        ├──> P3 WP1 门禁棘轮（可立即并行）                                  │
        └──> P2 WP1 单文档客户端 ──> P2 WP3 April                          │
                     │                                                   │
                     └──> P2 WP2 多文档客户端 ──> P2 WP4 AprilX ──> P2 WP5 模板/CI ──> P2 WP6 文档
                                                                         │
P3 WP2/WP3/WP4/WP5（清理与去特例） <── P2 完成（Composition 头/客户 CMake 清零后收口）<──┘
```
