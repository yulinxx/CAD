# UiShell 框架迁移 M7–M10 设计（S0）

> 现行说明（2026-12-21）：M0–M6 已完成，原 `Main/Src/UI` 已迁移到 `UiCad/src/UI`；本文违规清单中的 `Main/Src/UI/...` 旧路径仅是设计时的证据，`UiConfigSelfCheck` 已移除（现行配置校验见 `Tools/check_ui_profile.py` 与 `UiShell/src/Model/Profile/ProfileValidator.cpp`）。

> 状态：设计草案（门禁 A/B 已实现）　范围：S0，只定义契约、违规清单与门禁，不含实现
>
> updated: 2026-12-12
>
> 关联：[UiShell 框架迁移](UiShell框架迁移.md)。M0–M6 已完成；本文定义 M7–M10 的 UI JSON schema、UI/算法端口、现状违规清单和 CI 门禁。
>
> **实现状态**：§1.11 / §4.3 的 A、B、D 已落地（`Tools/check_ui_boundaries.py`、
> `Tools/check_ui_profile.py`、`Tools/ui_boundary_allowlist.txt`、ctest 门禁与 baseline 接入，
> 见 `UiShell/MIGRATION.md` §6.4）；UI JSON v3、C++ 契约测试与各阶段违规收口仍未实现。
> 本文不修改任何代码；后续阶段按 [M7–M10 阶段清单](#7-m7m10-映射)推进。

## 0. 目标与边界

S0 要解决三个“先定规矩”的问题：

1. **配置先定形**：面板、工具栏、菜单的 2D/3D 维度、布局和校验语义先写清楚，避免各阶段继续用客户代码硬编码。
2. **端口先定边界**：UI 只提交算法任务、只接收结果；算法层不持有 UI/场景/撤销栈；落库、入栈、刷新由应用层统一执行。
3. **门禁先定规则**：把当前直连、直接弹窗、`activeWindow`、事件过滤器、UI 直接删源图元等列为可核对债务，逐条绑定阶段和 CI 检查。

**不在本文范围**：接口实现、schema 迁移代码、脚本实现、LegacyUI 删除。它们分别属于 S1–S11。

## 1. UI JSON schema 草案（v3）

### 1.1 设计原则

- **profile 是唯一事实源**：面板可见性、工具栏命令、菜单工作台过滤都应能从 `ui.json` 读出，客户代码不再用 `setThreeD()` 硬编码 `drawTools/layers` 的隐藏。
- **增量兼容**：v3 只增加可选字段，不删除 v2 字段；v2 profile 继续可加载。
- **2D/3D 同 schema**：不新增“3D 专用 schema”，只增加 `workbenches` 维度。
- **严格 CI、宽容运行**：CI 对未知/非法值报错；运行时对可恢复问题降级并记录日志，严重错误阻止启动。
- **UI 不解释业务**：`props` 仍是面板工厂私有参数，schema 只校验通用布局与引用，不解释算法参数。

### 1.2 v3 顶层结构

```json
{
  "version": 3,
  "profileId": "april",
  "workbenches": [
    { "id": "2D", "titleKey": "2D", "order": 10, "default": true },
    { "id": "3D", "titleKey": "3D", "order": 20 }
  ],
  "regions": [],
  "panels": [],
  "toolbars": [],
  "menus": [],
  "contextMenus": []
}
```

字段说明：

| 字段 | 必填 | 说明 |
| --- | --- | --- |
| `version` | 是 | v3 为 `3`；当前代码为 `2`，见 `UiShell/src/Model/Profile/ProfileSchema.h` |
| `profileId` | 是 | 客户/产品唯一标识，现有校验已要求非空 |
| `workbenches` | 否 | 工作台定义；缺省等价于 `2D`、`3D` 两个内置 id |
| `regions` | 是 | 区域与子区域；沿用 v2 结构 |
| `panels` | 是 | 面板；新增 `workbenches` 与 `layout` |
| `toolbars` | 否 | 一等工具栏；v2 的面板式工具栏继续兼容 |
| `menus` | 是 | 菜单树；节点级 `workbenches` 已存在 |
| `contextMenus` | 否 | 右键菜单；与 `menus` 共用节点解析 |

`WorkbenchSpec`：

```json
{
  "id": "3D",
  "titleKey": "3D",
  "order": 20,
  "default": false
}
```

约束：

- `id` 非空；按不区分大小写唯一（现有菜单过滤使用 `compare(..., Qt::CaseInsensitive)`）。
- `default` 最多一个；缺省取 `order` 最小者。
- 工作台 id 建议固定为 `2D`、`3D`；新增工作台必须同时提供面板/工具栏/菜单数据，否则 CI 报“空工作台”。

### 1.3 `workbenches` 维度语义

`workbenches` 可出现在：

- 顶层 `workbenches`（定义合法 id）
- `panels[].workbenches`
- `toolbars[].workbenches`
- `menus` / `contextMenus` 的任意节点

统一语义：

| 写法 | 含义 |
| --- | --- |
| 字段缺失 | 全部工作台可见；菜单节点继承父节点 |
| `[]` | 全部工作台可见；菜单节点继承父节点 |
| `["2D"]` | 仅 2D |
| `["2D","3D"]` | 两个工作台均可见 |

补充规则：

- 菜单子节点的有效集合 = 自身集合 ∩ 父节点有效集合；子节点不能比父节点更宽。否则 CI 报错，运行时按交集处理并告警。
- 未知工作台 id：运行时告警并视为不可见；CI 严格模式报错。
- 重复 id：去重并告警；CI 严格模式报错。
- 切换工作台只改变可见性/过滤结果，不重建整棵面板树；需要重建的控件由面板工厂自行处理生命周期。

### 1.4 面板（panels）

在现有 `PanelSpec` 基础上新增两个可选字段：

```json
{
  "id": "drawTools",
  "factory": "april.panel",
  "area": "left.main",
  "order": 5,
  "workbenches": ["2D"],
  "defaultVisible": true,
  "preferredWidth": 40,
  "preferredHeight": 0,
  "requiredFeatures": [],
  "layout": {
    "stretch": 0,
    "dock": { "movable": false, "floatable": false, "closable": false },
    "collapsed": false,
    "minWidth": 0,
    "minHeight": 0
  },
  "props": { "kind": "drawTools" }
}
```

字段约束：

| 字段 | 缺省 | 非法值处理 |
| --- | --- | --- |
| `id` | 无 | 缺失/重复：启动错误（现有语义） |
| `factory` | 无 | 缺失：启动错误 |
| `area` | 无 | 缺失/引用不存在：启动错误 |
| `order` | `100` | 非整数：回退 100 + 告警；负数：夹到 0 + 告警 |
| `workbenches` | 全部 | 未知 id：运行时隐藏 + 告警；CI 报错 |
| `defaultVisible` | `true` | 非布尔：按 true + 告警 |
| `preferredWidth/Height` | `0` | 负数：0 + 告警；超过 10000：夹到 10000 + 告警 |
| `layout.stretch` | `0` | 超出 0–10：夹取 + 告警 |
| `layout.dock` | 见下 | 非 Dock 区域使用：忽略 + 告警；CI 报错 |
| `layout.collapsed` | `false` | 非 Dock 面板使用：忽略 + 告警 |
| `layout.minWidth/minHeight` | `0` | 负数：0 + 告警 |

`dock` 默认值：

- `LeftDock`、`RightDock`、`Bottom` 面板：`movable=true`、`floatable=true`、`closable=true`。
- 工具条/图层条等固定入口可在 profile 显式设 `false`；现有 `RightToolBar` 的 `setMovable(false)` 等硬编码由 profile 接管。
- `CenterView`、`TitleBar`、`MenuBar` 不允许 `dock`；出现即告警（CI 报错）。

面板 id 全局唯一；同一面板需要 2D/3D 两套实现时使用不同 id + 各自 `workbenches`，不要复用同一个 id 做条件分支。

### 1.5 工具栏（toolbars）

v3 新增一等 `toolbars`，用于承载“命令条”，不再把命令列表塞进 `props`：

```json
{
  "id": "top.edit",
  "area": "top.toolbar",
  "order": 5,
  "workbenches": ["2D"],
  "defaultVisible": true,
  "items": [
    "edit.undo",
    "edit.redo",
    "separator",
    { "commandId": "edit.align_left", "titleKey": "Align Left" },
    "edit.select_all"
  ]
}
```

字段约束：

| 字段 | 缺省 | 非法值处理 |
| --- | --- | --- |
| `id` | 无 | 缺失/重复：启动错误 |
| `area` | 无 | 缺失/不存在：启动错误 |
| `order` | `100` | 同面板 |
| `workbenches` | 全部 | 同面板 |
| `items` | 空数组 | 空工具栏：CI 告警 |
| item 字符串 | — | 必须是已注册命令 id；未知命令：运行时禁用/隐藏 + 告警；CI 报错 |
| item `"separator"` | — | 连续分隔符/首尾分隔符：CI 告警并折叠 |
| item 对象 | — | `commandId` 必填；`titleKey/iconKey/checkable` 可选 |

v2 兼容：

- v2 的 `panels[].props.kind = "topToolbar"`、`props.commands`、`props.commands3D` 继续读取，内部映射为一个合成 toolbar。
- 新 profile 应使用 `toolbars`；v2 字段在 M10 后仍可加载，但不再新增能力。

左侧/右侧工具条如果本身是面板控件（`DrawToolBarWidget`、`RightToolBar`），仍走 `panels`；顶部命令条走 `toolbars`。两者都支持 `workbenches`。

### 1.6 菜单与右键菜单

现有 `menus` / `contextMenus` 节点已支持 `workbenches`，v3 明确为正式契约：

```json
{
  "id": "view.switch_to_3d",
  "type": "command",
  "commandId": "view.switch_to_3d",
  "titleKey": "Switch to 3D",
  "workbenches": ["2D"]
}
```

规则：

- 子菜单节点上的 `workbenches` 作用于整棵子树；子节点可进一步收窄，但不能放宽。
- `contextMenus` 与 `menus` 使用同一套解析/过滤逻辑。
- 菜单引用的命令必须在对应工作台的命令目录中可解析；2D 走 `CommandCatalog`，3D 走 `CommandCatalog3D`。
- 某些命令可能同时存在于两个目录；若只允许一个工作台，必须在节点上声明 `workbenches`，不要依赖目录差异。

### 1.7 布局语义

统一由 `regions` + `panels[].area` + `panels[].order` + `panels[].layout` 描述：

| 维度 | 来源 | 说明 |
| --- | --- | --- |
| 区域 | `regions[].id` / `regions[].type` | 固定类型：TitleBar、MenuBar、TopBar、LeftDock、CenterView、RightDock、StatusBar |
| 子区域 | `regions[].areas[].id` | 面板通过 `area` 引用 |
| 顺序 | `order` | 升序；相同 order 按 `id` 字典序稳定排序 |
| 尺寸 | `preferredWidth/Height` | 0 表示由区域决定；夹取 0–10000 |
| 伸缩 | `layout.stretch` | 0–10；同一区域内按比例分配剩余空间 |
| 停靠 | `layout.dock` | 仅 Dock 面板有效 |
| 折叠 | `layout.collapsed` | 仅 Dock 面板有效；初始折叠 |
| 可见 | `defaultVisible` + `workbenches` | 两者都满足才显示 |

### 1.8 缺省与非法值校验语义

运行时与 CI 分级：

- **启动错误**：结构错误、必填缺失、引用不存在的区域/面板、版本不支持。现有 `ProfileValidator` 已有部分语义，见 `UiShell/src/Model/Profile/ProfileValidator.cpp`。
- **启动告警**：未知字段、可夹取的数值、未知工作台、空工具栏、非法 dock/collapse 组合。
- **CI 错误**：所有启动告警中属于“配置写错”的项，以及命令不可解析、工作台引用不存在、源/部署副本不一致。
- **CI 告警**：风格问题（连续分隔符、空菜单组、未使用工作台）。

关键判定表：

| 场景 | 运行时 | CI |
| --- | --- | --- |
| `version` 缺失/非整数 | 启动错误 | 失败 |
| `version > 3` | 启动错误（提示用新版打开） | 失败 |
| `version = 2` | 加载，告警“建议升级 v3” | 通过（M10 前） |
| 顶层未知字段 | 告警并忽略 | 告警 |
| 面板/工具栏未知字段 | 告警并忽略 | 失败 |
| `workbenches` 含未知 id | 该项隐藏 + 告警 | 失败 |
| `workbenches` 重复 id | 去重 + 告警 | 失败 |
| 菜单子节点放宽父节点 | 按交集处理 + 告警 | 失败 |
| 面板/工具栏引用未知区域 | 启动错误 | 失败 |
| 面板 id 重复 | 启动错误 | 失败 |
| 工具栏引用未知命令 | 该项禁用/隐藏 + 告警 | 失败 |
| `order` 非法 | 回退 100 + 告警 | 失败 |
| 尺寸/伸缩越界 | 夹取 + 告警 | 失败 |
| 非 Dock 使用 `dock/collapsed` | 忽略 + 告警 | 失败 |
| 源 `ui.json` 与部署副本不一致 | 启动告警（允许站点定制） | 失败（仓库交付物） |

### 1.9 版本号与兼容策略

当前代码版本为 **2**（`UiShell/src/Model/Profile/ProfileSchema.h`）。v3 迁移策略：

- **v3 是增量版本**：新增 `workbenches`、`toolbars`、`panels[].workbenches`、`panels[].layout`。
- **v2 继续支持**：v2 profile 按以下映射加载：
  - 无顶层 `workbenches` → 内置 `2D`、`3D`。
  - 面板无 `workbenches` → 全部工作台。
  - 无 `toolbars` → 读取 `props.kind=topToolbar` 的 `props.commands/commands3D`，生成合成 toolbar。
  - 无 `layout` → 使用现有 `preferredWidth/Height` 与硬编码 dock 行为（过渡期）。
- **v1 及更早**：启动错误（现有语义）。
- **v4 及更新**：启动错误，提示“profile was written for a newer version”。
- **弃用窗口**：M10 完成前 v2 全部能力可用；M10 后 v2 仍可加载但记录“建议升级”，下一个大版本再移除。
- **不自动改写**：profile 可能由站点维护，加载过程不写回文件；后续可提供独立 `--profile-upgrade` 工具，但不属于 S0。

### 1.10 启动校验

现有启动路径：

1. `StartupSession` 优先读 `--profile`，否则 `ProfileLocator` 先找 `appDir/profile/ui.json`，再回退内嵌 qrc。见 `UiShell/main/Launcher/ProfileLocator.cpp`、`StartupSession.cpp`。
2. `ShellRuntime::loadFromFile` 解析并装配；错误弹框并阻止启动，告警只写日志。见 `UiShell/src/Assembly/Runtime/ShellRuntime.cpp`。

v3 增加：

- 启动日志固定输出：`profile path`、`source (argument/appDir/embedded)`、`schema version`、`SHA-256`、`error/warning count`。
- 新增 `--profile-check`：只加载/校验/打印诊断，退出码 0（通过）或 2（错误），不创建主窗口。CI 与现场排障共用。
- CMake 在配置期计算源 `ui.json` 的 SHA-256，生成 `UI_PROFILE_SHA256` 编译常量；启动时比较实际加载文件：
  - 外置文件 hash 不同：告警“deployed profile differs from build”，允许站点定制；
  - CI 严格模式：视为失败。
- v2 加载时额外输出一条“legacy schema v2”告警，提示迁移 v3。

### 1.11 CI 校验

新增两个独立检查，避免“运行时能开、CI 看不出”：

#### A. `Tools/check_ui_profile.py --strict`

职责：

- 解析并校验所有受管 profile：
  - `UiShell/customers/April/ui.json`
  - `UiShell/customers/AprilX/ui.json`
  - `UiShell/tests/fixtures/customers/*/ui.json`
  - `SampleFrame/customers/*/ui.json`（只读参考；本地存在时用 `--include-samples` 纳入，
    CI 不依赖该目录）
- 结构校验：版本、必填、类型、数值范围、未知字段、重复 id、区域引用。
- 交叉校验：
  - `workbenches` 引用必须存在；每个工作台至少有一个可见面板/工具栏/菜单入口。
  - 面板/工具栏 `area` 必须存在且类型匹配。
  - 菜单/工具栏命令必须在对应工作台目录中可解析（2D/3D 分开）。
  - 菜单父子 `workbenches` 不得放宽。
  - 面板/工具栏 `workbenches` 与顶层定义一致。
- 交付一致性：
  - 源 `UiShell/customers/April/ui.json` 与构建产物 `profile/ui.json` 的 SHA-256 必须一致。
  - 若 CI 执行 `cmake --install`，再比较安装树中的 `profile/ui.json`。
- 退出码：0 通过；1 校验失败；2 参数/文件缺失。

#### B. C++ `UiProfileContractTest`

职责：

- 直接复用 `ProfileParser`、`ProfileValidator`、`AssemblyPlanner` 与命令目录，避免 Python 与 C++ 两套判定漂移。
- 用例：
  - v2/v3 解析与兼容映射。
  - `workbenches` 缺省/空/未知/重复。
  - 面板/工具栏布局字段夹取。
  - 菜单父子工作台交集。
  - 命令解析：2D/3D 分别校验。
- 注册进 `ctest`，与 `UiTst*` 一起跑。

#### C. 接入现有基线

`UiShell/ci/ui-shell-baseline.sh` 当前执行 configure/build/`ctest -R "UiTst|UiLayerCheck"`/冒烟。v3 后追加：

```bash
python3 Tools/check_ui_profile.py --strict \
  --profile UiShell/customers/April/ui.json \
  --deployed "$BUILD_DIR/bin_Qt6/Release/profile/ui.json"
```

然后才跑 `ctest`。CI 工作流 `.github/workflows/ui-shell-baseline.yml` 已调用该脚本，无需新增 job。

#### D. 源与部署副本一致性

现状：

- `UiShell/CMakeLists.txt` 用 `copy_if_different` 把源 `ui.json` 复制到 `$<TARGET_FILE_DIR:April>/profile/ui.json`。
- 根 `CMakeLists.txt` 安装时再复制 bundle 内的 `profile/`。

风险：构建目录/安装树可能保留旧副本。v3 门禁：

- 构建后比较源文件与 `build/.../profile/ui.json` 的 SHA-256。
- 若执行安装，比较源文件与安装树副本。
- 启动时记录加载路径与 hash；外置定制允许不同，但 CI 对仓库交付物零容忍。
- `SampleFrame/` 是只读参考，不参与部署，但必须通过 schema/命令校验。

### 1.12 v3 示例（2D/3D）

```json
{
  "version": 3,
  "profileId": "april",
  "workbenches": [
    { "id": "2D", "titleKey": "2D", "order": 10, "default": true },
    { "id": "3D", "titleKey": "3D", "order": 20 }
  ],
  "panels": [
    { "id": "drawTools", "factory": "april.panel", "area": "left.main", "order": 5, "workbenches": ["2D"] },
    { "id": "layers", "factory": "april.panel", "area": "right.main", "order": 5, "workbenches": ["2D"] },
    { "id": "scene", "factory": "april.panel", "area": "left.main", "order": 10, "workbenches": ["2D", "3D"] },
    { "id": "inspector", "factory": "april.panel", "area": "right.main", "order": 10, "workbenches": ["2D", "3D"] },
    { "id": "status", "factory": "april.panel", "area": "bottom.main", "order": 10, "workbenches": ["2D", "3D"] }
  ],
  "toolbars": [
    { "id": "top.edit", "area": "top.toolbar", "order": 5, "workbenches": ["2D"], "items": ["edit.undo", "edit.redo", "separator", "edit.align_left"] },
    { "id": "top.edit3d", "area": "top.toolbar", "order": 5, "workbenches": ["3D"], "items": ["edit.select_all", "edit.clear_selection", "edit.delete"] }
  ],
  "menus": [
    {
      "id": "view",
      "type": "submenu",
      "titleKey": "View",
      "children": [
        { "id": "view.switch_to_3d", "type": "command", "commandId": "view.switch_to_3d", "workbenches": ["2D"] },
        { "id": "view.switch_to_2d", "type": "command", "commandId": "view.switch_to_2d", "workbenches": ["3D"] }
      ]
    }
  ]
}
```

---

## 2. UI 与算法的端口设计

### 2.1 边界原则

调用链固定为：

```text
UI 命令
  → IAlgorithmService::submit(AlgorithmRequest)
  → 算法层（纯计算，不碰 UI/场景）
  → AlgorithmProgress / AlgorithmResult
  → IResultApplier::apply(result, context)
  → 文档/撤销栈/持久化
  → 场景通知
  → UI 通过现有端口刷新
```

禁止两条捷径：

- UI 直接调用算法实现或直接改场景。
- 算法层直接拿 `SceneDocument` / `SceneEditService` / `UndoRedoManager` / 面板指针。

### 2.2 `IAlgorithmService`

建议接口（C++，允许使用项目现有 QtCore 值类型，不允许 QtWidgets/QtGui/QObject 信号）：

```cpp
namespace Apr::Ports
{
    using AlgorithmTaskId = QString;

    struct AlgorithmRequest
    {
        QString taskId;                 // 调用方生成；同一时刻不得重复
        QString algorithmId;            // "2d.offset" / "3d.boolean.fuse"
        QString workbenchId;            // "2D" / "3D"
        QString documentId;             // 目标文档
        QStringList inputEntityIds;     // 输入图元稳定 id；不传裸指针
        QJsonObject params;             // 已校验的参数
    };

    enum class AlgorithmState
    {
        Queued,
        Running,
        Succeeded,
        Failed,
        Cancelled
    };

    struct AlgorithmProgress
    {
        QString taskId;
        int percent = 0;                // 0..100，单调不减
        QString stage;                  // 可翻译的阶段 key
    };

    struct AlgorithmResult
    {
        QString taskId;
        AlgorithmState state = AlgorithmState::Failed;
        QJsonObject payload;            // 可序列化结果；不持有场景对象
        QString errorCode;
        QString errorMessage;
    };

    class IAlgorithmTask
    {
    public:
        virtual ~IAlgorithmTask() = default;
        virtual AlgorithmTaskId id() const = 0;
        virtual void cancel() = 0;
    };

    class IAlgorithmService
    {
    public:
        using ProgressHandler = std::function<void(const AlgorithmProgress&)>;
        using FinishedHandler = std::function<void(AlgorithmResult)>;

        virtual ~IAlgorithmService() = default;

        // 返回任务句柄；回调由实现保证在 UI 线程投递，且最终恰好调用一次 onFinished。
        virtual std::shared_ptr<IAlgorithmTask> submit(
            const AlgorithmRequest& request,
            ProgressHandler onProgress,
            FinishedHandler onFinished) = 0;
    };
}
```

语义：

- `submit` 只做参数校验、排队和线程调度；不得在调用线程同步跑长算法。
- `algorithmId` 是稳定注册键，由算法注册表解析；UI 不 include 具体算法头。
- `payload` 是结果值，不是场景对象、不是 `QWidget`、不是 `AprEntity*`。
- 进度 0–100 单调；取消后允许不再发进度，但必须最终发一次 `Cancelled`。
- 任务句柄失效/重复取消必须安全；`cancel` 不等待线程结束。
- 回调在 UI 线程执行；若 UI 对象已销毁，服务侧必须丢弃回调（弱引用/生命周期令牌）。

### 2.3 `IResultApplier`

```cpp
namespace Apr::Ports
{
    struct ApplyContext
    {
        QString workbenchId;            // "2D" / "3D"
        QString documentId;
        quint64 expectedRevision = 0;   // 提交任务时的文档修订号
        QString sourceCommandId;        // 用于撤销命令描述/日志
    };

    enum class ApplyStatus
    {
        Applied,
        Stale,                          // 文档已变，拒绝应用
        Rejected,                       // 锁定/权限/参数不合法
        Failed                          // 落库/撤销/通知失败
    };

    struct ApplyOutcome
    {
        ApplyStatus status = ApplyStatus::Failed;
        QString errorCode;
        QString errorMessage;
    };

    class IResultApplier
    {
    public:
        virtual ~IResultApplier() = default;

        // 成功结果：落库 + 入撤销栈 + 标记脏 + 通知场景/视图。
        // 必须在 UI/主线程调用；同一 taskId 重复调用不得重复应用。
        virtual ApplyOutcome apply(const AlgorithmResult& result,
                                   const ApplyContext& context) = 0;

        // 失败/取消：清理临时产物，不修改文档。
        virtual void discard(const AlgorithmResult& result) = 0;
    };
}
```

职责边界：

| 步骤 | `IResultApplier` | UI | 算法 |
| --- | --- | --- | --- |
| 校验文档修订号 | 是 | 否 | 否 |
| 写入文档/场景 | 是（通过 SceneEditService/Repository） | 否 | 否 |
| 入撤销栈 | 是（一次用户操作一条命令） | 否 | 否 |
| 标记脏/持久化 | 是 | 否 | 否 |
| 刷新视图 | 通过场景通知，UI 订阅 | 订阅刷新 | 否 |
| 展示进度/错误 | 否 | 是 | 只产生状态 |

关键约束：

- `apply` 必须原子：落库失败不得留下半更新场景；实现可用事务/暂存对象/回滚。
- `expectedRevision` 不匹配返回 `Stale`，由 UI 提示“文档已变化，请重试”，不得强行应用。
- 同一 `taskId` 重复 `apply` 返回 `Rejected`（或幂等 `Applied`，二选一并在实现中固定），不得重复入栈。
- `discard` 不触碰文档，只清理算法临时文件/缓存。
- `IResultApplier` 属于应用/组合层，可持有文档与撤销管理器；不属于 UI，也不属于算法。

### 2.4 算法层不得持有的对象

算法层（`IAlgorithmService` 实现及算法实现）禁止持有：

- `QWidget` / `QObject` / `QAction` / `QMenu` / `QAbstractItemModel` / `QPixmap` 等 UI 对象。
- `AA::IShellRuntime`、`IRegionContainer`、任何面板/工具栏/视口指针。
- `SceneDocument2D`、`SceneDocument3D`、`SceneManager`、`SceneManager3D`。
- `SceneEditService`、`SceneEditService3D`、`UndoRedoManager`、`UndoRedoManager3D`。
- `LayerManager`、`SelectionService`、`OperationBus`、`CommandCatalog`。
- `ApplicationCompositionRoot`、Repository、数据库连接、全局单例。
- 图元裸指针（`AprEntity*`、`AprMeshEntity*`）；只接收稳定 id 和值类型参数。

允许：纯值类型、几何/网格数据、只读输入快照、日志器（无 UI 依赖）。若算法需要读场景，由调用方在提交前把必要数据快照进 `params`/输入结构，而不是把场景指针传进去。

### 2.5 UI 层禁止事项

- 不直接调用 `SceneEditService::deleteEntities/deleteSelected`、`SceneDocument::removeEntity`、`addEntityFromPointer`。
- 不直接调用 `LayerManager::assignEntityToCurrentLayer`、`setCurrentLayer`（应经端口/命令）。
- 不直接 `showDialog`、`QFileDialog`、`QMessageBox`；统一走 `IShellRuntime::openDialog` 或对话框端口。
- 不用 `QApplication::activeWindow()` 取父窗口；父窗口由 shell/调用方传入。
- 不安装应用级事件过滤器兜底拖放；由 shell drop target 接管。
- 不 include `LegacyUI` / `WorkbenchWindow` / `Workbench2D` / `Workbench3D`。

### 2.6 两个示例

**2D 偏移**

1. UI 命令 `edit.offset` → `AlgorithmRequest{algorithmId:"2d.offset", inputEntityIds, params}`。
2. 算法层只读输入快照，输出新几何 `payload`。
3. `IResultApplier::apply` 通过 `SceneEditService` 添加图元、入撤销栈、通知场景。
4. 场景树/属性/视口按现有订阅刷新。

**3D 布尔 Fuse**

1. UI 命令 `model.boolean_fuse` → `AlgorithmRequest{algorithmId:"3d.boolean.fuse", inputEntityIds, params}`。
2. 算法层输出网格/B-Rep 结果值。
3. `IResultApplier::apply` 更新 `SceneDocument3D`、入 3D 撤销栈、标记脏、通知 `SceneMonitor3D`。
4. 3D 视口与场景树刷新。

---

## 3. 现状违规清单

> 路径均为当前工作区实际文件；行号会随提交漂移，定位时以符号名为准。
> “归属阶段”对应 S0 之后的实现阶段。
>
> 2026-12-12 注：视口适配层与结果落库实现已合并到 `UiShell/customers/_shared/ports/`
> （`CadPorts` 命名空间），表中第 5、13 条的 `customers/April/ports/...` 路径应读作
> `customers/_shared/ports/...`；其余客户私有接线仍在 `customers/April/ports/`。

| # | 违规 | 位置 | 类别 | 归属阶段 | 收口方向 |
| --- | --- | --- | --- | --- | --- |
| 1 | LegacyUI 已从当前树移除；`MainTests` 编译当前生产源与现有测试，无 LegacyUI 源/include 段 | `Main/CMakeLists.txt`；当前无 `Main/Src/UI/Test/LegacyUI/` | 已清理，待 S11 终检 | S11 | 终检仓库内 `LegacyUI` 零命中 |
| 2 | 旧 2D 工作台直接从场景树删除源图元 | `Main/Src/UI/Test/LegacyUI/UI/Workbench/Workbench2D.cpp` `deleteSceneTreeSelection`（约 L1954）→ `SceneEditService::deleteEntities` | UI 直接删源图元 | S8/S11 | 删除旧控件路径；新路径只发命令，经 `IResultApplier` |
| 3 | 旧 3D 工作台直接从场景树删除源图元，服务缺失时还走 `deleteEntitiesDirect` | `Main/Src/UI/Test/LegacyUI/UI/Workbench/Workbench3D.cpp` `deleteSceneTreeSelection3D`（约 L1634） | UI 直接删源图元 | S8/S11 | 同上；禁止 `deleteEntitiesDirect` 回退 |
| 4 | `SceneTreePanel` 自建右键菜单与 `deleteRequested`，自带删除入口 | `Main/Src/UI/Widgets/UiSceneTreePanel.cpp` 菜单构建约 L846–L886 | 旧控件/直连 | S8 | 替换控件；删除信号与内部菜单，只保留宿主菜单回调 |
| 5 | 2D 视口适配器把 `entitySubmitRequested` 直接接到 `SceneEditService::addEntityFromPointer` | `UiShell/customers/April/ports/RenderViewport2DAdapter.cpp` L93–L115 | 直连服务/UI 改源 | S2/S9 | 改为提交算法/命令，结果由 `IResultApplier` 落库 |
| 6 | 场景树 Vis 勾选直接调用 `SceneEditService(3D)::setEntitiesVisible` | `UiShell/customers/April/ports/SceneTreeBinding.cpp` L161–L205 | 直连服务/UI 改源 | S3/S9 | 改为命令/端口，经 `IResultApplier` |
| 7 | 图层管理器由适配器直接 `LayerManagerDialog::showDialog` | `UiShell/customers/April/ports/CompositionRootAdapter.cpp` L355–L363 | 直接 showDialog | S9 | 注册 UiShell 对话框工厂，走 `IShellRuntime::openDialog` |
| 8 | 2D 视口直接 `EntityPropertiesDialog2D::showDialog` | `UiCad/src/UI/Render/RenderViewport2D.cpp` L492 | 直接 showDialog | S8/S9 | 属性对话框走 shell 对话框端口，或由属性面板承载 |
| 9 | 导入命令用 `QFileDialog::getOpenFileName` + `QApplication::activeWindow()` | `UiShell/customers/April/commands/OperationCommandSink.cpp` L89–L90 | activeWindow/直接 dialog | S9 | 使用 shell 提供的文件对话框端口与父窗口 |
| 10 | 拖放导入安装应用级事件过滤器 | `UiShell/customers/April/ports/FileDropHandler.cpp` `installAppEventFilter`（L85）；`CustomerModule.cpp` L205 | 事件过滤器兜底 | S9 | 由 shell 主窗口 drop target 接管；保留解析器作为纯逻辑 |
| 11 | 拖放导入进度用 `QApplication::activeWindow()` 作父窗口 | `UiShell/customers/April/ports/FileDropHandler.cpp` L266 | activeWindow | S9 | 由 shell 传入父窗口/进度对话框端口 |
| 12 | 组合根直接取 `AA::hostMainWindow()` 设主窗口 | `UiShell/customers/April/CompositionRoot.cpp` L271–L272 | 窗口直连 | S9 | 由客户模块拿 `IShellRuntime`/宿主端口，不取全局窗口 |
| 13 | 3D 操作 lambda 直接 `SceneEditService3D::deleteSelected` / `SceneManager3D::deleteSelected` | `UiShell/customers/April/ports/Viewport3DServices.cpp` L123–L134 | UI/操作层直接删源 | S4/S9 | 统一走 `IResultApplier`，操作只发意图 |
| 14 | 客户面板工厂直接 include 旧 UI 控件 | `UiShell/customers/April/panels/PanelFactory.cpp` L19–L27 | 旧控件 | S8 | 替换为 UiShell/AprilUi 新控件 |
| 15 | 客户模块 `dynamic_cast<DefaultViewportFactory*>` 后直接装右键回调 | `UiShell/customers/April/CustomerModule.cpp` L154–L167 | 直连具体实现 | S9 | 通过 `IViewportFactory`/上下文菜单端口 |
| 16 | `saveCurrentWorkbenchSettings()` 退化为空实现 | `UiCad/src/Composition/ApplicationCompositionRoot.cpp` L644–L648 | 旧职责残留 | S10 | 由工作区快照服务接管 |
| 17 | 适配器直接调用图层服务/选择服务 | `UiShell/customers/April/ports/CompositionRootAdapter.cpp` L315–L353 | 直连服务（适配层） | S9 | 保留窄接口，但把 UI 意图与落库分离 |
| 18 | 拖放处理器直接调用 `SceneManager`/`LayerManager` | `UiShell/customers/April/ports/FileDropHandler.cpp` L328–L347 | 直连服务 | S9 | 改为导入任务 + `IResultApplier` |

> 说明：适配器/组合层持有引擎服务本身不违规；违规点是 **UI 控件或客户面板** 直接改源、直接弹窗、直接取窗口。表中标注“适配层”的条目属于边界收敛，不是立即删除。

---

## 4. 门禁规则

### 4.1 生产代码禁止项

适用路径：

- `UiShell/src/**`
- `UiShell/include/**`
- `UiShell/main/**`
- `UiShell/customers/**`
- `Main/Src/**` 中非测试、非 `LegacyUI` 的生产代码

禁止：

1. `LegacyUI` 路径/include；`WorkbenchWindow`、`Workbench2D`、`Workbench3D`、`UiWorkbench`、`UiShellHost` 的生产引用。
2. `QApplication::activeWindow()`。
3. 直接 `showDialog(`、`QFileDialog`、`QMessageBox`（启动错误处理除外）。
4. `installAppEventFilter` 用于拖放兜底。
5. UI/面板直接调用 `deleteEntities`、`deleteSelected`、`removeEntity`、`addEntityFromPointer`、`setEntitiesVisible`、`assignEntityToCurrentLayer`。
6. 客户面板直接 `#include "UI/Widgets/..."` 旧控件（S8 后生效）。
7. 客户模块 `dynamic_cast` 到具体 `DefaultViewportFactory` 或其他具体适配器。
8. 生产代码直接引用 `LegacyUI` 的测试夹具或旧配置类（`UiConfigSelfCheck` 等，已随旧 UI 层移除）。

### 4.2 允许的例外

- `UiShell/main/Launcher/StartupSession.cpp`：启动失败的 `QMessageBox::critical`。
- `UiShell/src/Assembly/Runtime/ShellRuntime.cpp`：`openDialog` 统一入口。
- `UiShell/dialogs/**`：对话框实现本身。
- 适配器/组合层持有 `SceneEditService`、`SceneManager`、`LayerManager`、`UndoRedoManager`：允许作为依赖注入，但不得把指针交给 UI 控件；落库/入栈应集中在 `IResultApplier`。
- `Main/Src/UI/Test/LegacyUI/**`：S11 前豁免，S11 后删除。

### 4.3 CI 检查方式

#### A. 边界扫描 `Tools/check_ui_boundaries.py`

- 按路径 + 正则扫描禁止项。
- 维护 `Tools/ui_boundary_allowlist.txt`：当前已存在、待阶段收口的条目，格式 `path|rule|owner|stage|reason`。
- 默认只报“新增违规”；allowlist 中的条目在对应阶段完成后删除，最终 S11 清空。
- 退出码：有新增违规 → 1；否则 0。

规则示例：

```text
rule legacy_ui        : (LegacyUI|WorkbenchWindow|Workbench2D|Workbench3D|UiWorkbench)
rule active_window    : QApplication::activeWindow
rule direct_dialog    : ((::|->|\.)\s*showDialog\s*\(|QFileDialog|QMessageBox)
rule drop_event_filter: installAppEventFilter
rule ui_mutates_scene : ((->|\.)\s*(deleteEntities|deleteSelected|removeEntity|addEntityFromPointer|setEntitiesVisible)\s*\()
rule old_widget       : #include\s+"UI/Widgets/
```

扫描范围限定新架构落点（`UiShell/**` 与 `Main/Src/{UI,Composition,Startup,Runtime,License,Common}`），
旧 `UI/**` 工具库、测试夹具与 `SampleFrame/` 不参与；扫描前剥离注释，字符串字面量仍计入。

#### B. profile 检查 `Tools/check_ui_profile.py --strict`

见 §1.11；与边界扫描分开，便于定位是“配置错”还是“代码违规”。

#### C. C++ 契约测试

- `UiProfileContractTest`：schema/装配/命令解析。
- `UiViewportContractTest`：S2 后补 `ICadViewport` 能力与回调。
- `UiDirectWiringGuardTest`：S9 后补端口调用边界。

#### D. 接入现有基线

已通过 ctest 注册，`UiShell/ci/ui-shell-baseline.sh` 在构建后按名称过滤执行：

```text
UiBoundaryCheck          -> python3 Tools/check_ui_boundaries.py --strict
UiProfileCheck           -> python3 Tools/check_ui_profile.py --strict
UiProfileDeployedCheck   -> python3 Tools/check_ui_profile.py --strict \
                              --profile UiShell/customers/<customer>/ui.json \
                              --deployed <exe>/profile/ui.json
```

`UiProfileDeployedCheck` 只在当前客户有 `ui.json` 时注册，使用生成表达式取
`$<TARGET_FILE_DIR:${UI_CUSTOMER}>/profile/ui.json`，因此切换 `UI_CUSTOMER` 后无需改脚本。
顺序仍是 build 后、`ctest` 内执行；CI 工作流已调用 baseline，无需新增 job。

#### E. 门禁分级与还债

- **S0–S2**：`legacy_ui` 硬失败（当前生产为零）；`active_window`/`direct_dialog`/`drop_event_filter`/`old_widget` 用 allowlist 记录现有债务，只阻止新增。
- **S8**：清空 `old_widget` allowlist。
- **S9**：清空 `active_window`/`direct_dialog`/`drop_event_filter`/`ui_mutates_scene` 的生产债务。
- **S11**：清空 `legacy_ui` 测试豁免；仓库内 `LegacyUI` 零命中。

### 4.4 基线必须保持

每个阶段合并前至少保持：

- `ctest -R "UiTst|UiLayerCheck"`：28/28。
- `MainTests --gtest_filter=WorkbenchSwitchResidueTest.*`：17/17（S11 前）。
- `UiE2E`：在真实 GUI runner 跑 `e2e01`–`e2e25`，重点 `e2e25SwitchTo3D`。
- 生产 `rg "LegacyUI|WorkbenchWindow|Workbench3D"`：零命中。

---

## 5. S0 验收

- 本文档已加入 `Docs/00-索引与总览/文档总览.md`，索引可查。
- 文档包含：v3 schema 草案、缺省/非法值语义、版本兼容、启动/CI 校验、源/部署一致性、`IAlgorithmService`/`IResultApplier` 签名与边界、违规清单、门禁规则。
- 违规清单每一条都有文件位置和归属阶段。
- 门禁规则明确“硬失败 / allowlist / 清空阶段”。
- 本轮不修改代码；后续 S1 从 `PanelSpec.workbenches` 开始实现。

## 6. 待拍板项

1. v3 `toolbars` 是否完全取代 v2 的 `panels[].props.kind=topToolbar`，还是长期并存。
2. `workbenches` id 是否强制大写（`2D`/`3D`），还是允许客户自定义大小写。
3. 算法服务是否允许使用 QtCore 值类型（本文假设允许，禁止 QtWidgets/QtGui）。
4. 工作区快照是否保存选择集和相机状态，还是只保存布局。
5. 设备面板/急停浮层在 3D 工作台是否始终可见，还是按 profile 配置。

## 7. M7–M10 映射

| 里程碑 | 阶段 | 内容 |
| --- | --- | --- |
| M7 | S1–S3 | 面板 workbench、`ICadViewport` 契约、场景树解耦 |
| M8 | S4–S7 | 3D 工具栏/右键、3D 群组、急停浮层、设备面板 |
| M9 | S8–S10 | 旧控件替换、直连收口、工作区快照 |
| M10 | S11–S12 | 17 个必迁用例、LegacyUI 下线、文档收口 |
