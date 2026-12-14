# April / AprilX CAD 命令执行收敛设计

- 日期：2026-12-14
- 状态：已获用户批准（方案 B）
- 范围：UiShell 客户层、共享 CAD 客户源码、与该接缝直接相关的 UI2D 菜单路由
- 关联审查：候选 02，收敛 April/AprilX 的 2D/3D 命令映射

## 1. 背景与意图

April 的 `OperationCommandSink` 与 AprilX 的 `CadCommandPort` 各自维护近似的 CAD 命令执行流程：查询 3D 目录、检查 handler、按 menuId 做 2D 参数富化、回退到 operationId、直接执行 bus，以及重复的 12 条导入描述。

git blame 证实 AprilX 的导入表来自 `f8ee87d2`，复制自 April 在 `de816ed8` 已有的实现。两份代码随后因单文档与多文档目标不同而产生了不同的前置校验和回退规则。

本设计要加深的是**单次 CAD 命令的解析、参数富化、执行与结果分类**，不是再增加一个统管所有产品命令的总线。

### 为什么现在做

- 同一命令的 menuId 与 operationId 两条执行路径分散在两个客户中，参数富化容易在复制时漂移。
- `OperationRouting::dispatch()` 的 bool 只表示找到菜单映射；总线执行结果被丢弃，调用方却把它当作已处理。
- April 的命令出口没有直接单元测试；AprilX 虽有文档域集成测试，但没有覆盖目录解析和执行结果。
- 多文档隔离仍在演进，继续复制命令路径会增加文档命令接错 bus 的概率。

## 2. 目标与非目标

### 目标

1. 2D/3D 目录查询、menuId 优先、裸 operation 执行和结果分类只有一份共享实现。
2. 两个客户继续决定命令落到哪个文档、哪个 bus，以及未命中后是否尝试 3D 或导入。
3. 共享结果能够区分：
   - 目录未映射；
   - 缺少 bus 或 handler；
   - 已交给对话框路径；
   - 异步已启动；
   - 执行成功；
   - 执行失败或被总线拒绝；
   - 用户取消。
4. 保留现有用户可见行为、回退顺序、日志级别和“命令是否停止继续回退”的判定。
5. 用真实 `OperationBus` / `OperationBus3D` 和测试 operation 覆盖关键路径，不使用只验证模拟调用顺序的空壳测试。
6. 不新增静态库；共享源码按现有方式编入 April、AprilX 客户目标和对应测试。

### 非目标

- 不合并 `CommandCatalog` 与 `CommandCatalog3D`，不合并 `OperationId`、`OperationId3D`、`OperationBus` 与 `OperationBus3D`。
- 不改变 shell、theme、language、about、laser、document、tool、export 命令的上层归属。
- 不统一 `FileOperationRegistry` 与客户层导入表，也不把文件对话框改成动态读取器过滤器。
- 不修复“菜单映射存在但 handler 缺失时仍停止回退”的疑似静默无操作；该行为若需修改，应另立缺陷批次。
- 不修改命令启用态、`queryState`、QML 刷新机制或快捷键目录。
- 不重构 `DocumentSceneStore`、文档生命周期、视口工厂或算法 apply 路径。
- 不新增用户错误提示，不统一错误码文案，不改变既有取消语义。
- 不处理当前未跟踪的 `示例框架/` 或其他在途改动。

## 3. 约束

- 遵循现有 DLL 边界：UI2D 与 UI3D 不互相依赖，`UICommon` 不反向依赖 UI2D/UI3D。
- 共享代码只能依赖两个客户都已使用的 UI2D/UI3D 公共类型；3D 部分继续由 `BUILD_UI3D` 隔离。
- 客户特有类型不得进入共享执行模块，包括 `DocumentSceneStore`、`DocumentManager`、`AprilXCommandSink`、`ImportService` 的具体装配和 shell runtime。
- 代码字符串、日志、断言与异常文本使用英文；注释使用中文，不删除现有相关注释。
- 不通过放宽断言、跳过测试或提高基线让验证通过。
- 实施和验证不得复用已有构建目录；如本次执行构建，使用全新的独立测试构建目录。
- 本设计的代码基线为主仓 `4559e2fb`、UI 子模块 `95a1867b`；实施前若相关文件出现新的在途改动，先核对差异，不得覆盖他人修改。

## 4. 方案比较

### A. 只提取导入表

优点是改动最小；缺点是只消除 12 条数据重复，执行顺序、结果语义和测试缺口仍在。不能实现本候选的主要收益。

### B. 共享单次执行模块，客户保留目标与回退策略（已选）

共享模块负责“对给定 bus 执行一个 commandId”，客户负责“给定哪个 bus、失败后下一步做什么”。

该方案把真正重复的部分集中，同时保留 April 单文档和 AprilX 多文档的本质差异。共享模块可直接用真实总线测试，不需要 QML、主窗口或模态文件对话框。

### C. 全量统一 CAD 命令分发器

将文档解析、2D/3D 选择、导入导出、工具、持久化、提示和回退全部放入一个分发器。需要大量开关和回调，会耦合两个客户的生命周期策略，形成接口接近实现复杂度的浅模块。本次不采用。

## 5. 选定设计

### 5.1 模块位置与职责

新增 `UiShell/customers/_shared/commands/CadCommandExecution.h/.cpp`，命名空间使用 `CadPorts` 或现有共享层命名空间约定。它不是新的端口接口，也不是新的服务对象；优先提供无状态入口，避免再引入生命周期和 setter 装配。

共享模块拥有：

1. 12 条导入命令的唯一描述表及查询；
2. 2D commandId → menuId / operationId 的解析；
3. 3D commandId → operationId 的解析与 handler 检查；
4. 对给定 bus 的单次执行；
5. 将路由路径、是否找到 handler、总线结果和异步状态归类为统一结果。

共享模块不拥有：

- 当前文档、活动工作台或当前视口；
- 导入对话框与 `ImportService`；
- 失败后的 3D / 导入 / 未知命令回退；
- shell 命令和产品命令；
- 命令注册与启用态。

构建上扩展当前 `msUiAddSharedCadPorts` 所代表的“共享 CAD 客户源码”收集范围。若函数名因此不再准确，可仅做必要重命名并更新现有两个调用点，不增加新的库或第三套构建函数。AprilX 文档域测试的手工源文件列表同步加入新实现。

### 5.2 结果模型

结果由两条独立信息组成，避免一个 bool 再次承担所有含义：

- **路由路径**：未映射、menuId 路径、裸 operation 路径、3D operation 路径、对话框路径。
- **执行情况**：未运行、缺少 bus/handler、已启动、成功、失败、取消，以及可取得的 `Cmd::OperationResultBase` 摘要。

“目录已映射”和“handler 存在”必须可区分；“执行失败”不能被转换成“未映射”。异步 `OperationPhase::Started` 必须保持为已启动，不能当作同步成功后再次结算。

执行归类按固定顺序进行：缺 bus/handler → `canceled()` → `Started` → 原始 success/failure。结果按值复制 `success/message/phase/flags/errorCode` 等公共摘要，不保存总线或 operation 指针。

`canExecute=false` 仍沿用现有总线结果，归为失败/拒绝，不通过解析错误字符串另造分类。对话框回调现有 bool 的完整成功语义不足，因此只记录“对话框路径及其返回值”，不得推断具体操作已经成功。

### 5.3 UI2D 路由的必要调整

现有 `OperationRouting::dispatch()` 在菜单映射存在时，无论 `bus->run()` 成功与否都返回 true，并丢弃 `OperationResult`。为满足结果模型，需要增加一个**不破坏现有四参数入口**的详细结果入口：

- 原 `dispatch(menuId, bus, source, params)` 保留原签名和原 bool 语义，内部复用详细入口；
- 新入口额外提供路由与执行结果，供共享客户代码使用；
- 参数富化仍只在现有 `OperationRouting.cpp` 的一处维护，不复制 `booleanOp`、angle、mode、unit 规则；
- 未注册 operation 仍按旧路径调用 `bus->run()`，保留原有日志、`operationCompleted` 与返回 true 的行为；详细结果只是在旁边标明 `NoHandler`。

`OperationRoutingBase` 当前同样丢弃 `run` 的返回值并恒返回 true，因此需要给它增加可选结果出口或详细版函数；旧 `dispatchFromCatalog` / `dispatchFromMenu` 签名和 bool 语义保持为包装，原日志不重复、不改变。现有参数播种与富化测试必须全部通过。

### 5.4 两个客户如何使用

#### April

保留以下高层顺序，只替换单次查询和执行：

1. shell 命令先行处理；
2. 3D 模式下优先尝试有 handler 的 3D operation；
3. 3D 模式未命中时仍只尝试导入并结束，不得落入隐藏 2D bus；
4. 2D bus 为空时保留现有的 3D 回退与导入路径；
5. menuId 非零时仍在调用菜单路由后立即结束，即使详细结果为 `NoHandler` 或失败；
6. operationId 未映射时保留 3D 回退、导入和未知命令日志；
7. 裸 operation 路径仍调用 bus，不额外增加 AprilX 式 handler 前置过滤。

#### AprilX

保留现有文档身份、closing、后台视图和工具命令前置闸门，以及：

1. 3D 文档只尝试本文档 3D bus；未命中后仅允许明确的导入回退，不落 2D；
2. menuId 非零时仍在调用菜单路由后返回“已处理”，不因详细结果改变回退；
3. operationId 未映射时才进入现有导入前缀判断；
4. 裸 operation 仍要求 handler 存在，缺失时返回 false；
5. `file.export`、持久化禁用、`tool.*` 的特殊顺序不变。

两个客户可以保留少量“未命中后怎么办”的代码；这些是策略差异，不是重复的目录执行实现。

### 5.5 导入描述

12 条命令的标题和过滤器只保留一份，供 April 的 `isShellHandledCommand` 与两个客户的直接导入回退共同查询。

本批不将这些描述替换为 `FileOperationRegistry` 的动态过滤器，因为两者当前的覆盖范围、调用时机和导入装配不同。也不改变“未知 `file.import_*` 命令不会凭空打开对话框”的现有行为。

## 6. 测试设计

### 6.1 共享执行模块单元测试

新增一个测试目标，直接编译共享实现并链接真实 UI2D；`BUILD_UI3D` 时加入 UI3D。测试使用真实 `OperationBus`，注册可记录参数和可配置结果的测试 operation。

最少覆盖以下场景：

| 编号 | 场景 | 硬断言 |
|---|---|---|
| C01 | 旋转菜单命令 | 走 menuId 路径，angle 富化为目录规定值，operation 执行一次 |
| C02 | 对齐菜单命令 | mode 富化正确，调用方已有参数按现行规则保留/覆盖 |
| C03 | 布尔菜单命令 | booleanOp 正确，避免退化为并集 |
| C04 | `2d.*` 直接命令 | menuId 旁路仍成立，不套用预设 angle，自定义参数到达 operation |
| C05 | 菜单映射但未注册 | 明确报告 NoHandler；旧入口仍返回 true；不执行任何 operation |
| C06 | operation 返回失败 | 归类为失败而不是未映射，不触发任何客户回退 |
| C07 | operation 带取消标志 | 归类为取消，不视为普通成功或失败 |
| C08 | 异步返回 Started | 保持 Started，不转换成同步成功 |
| C09 | 未映射命令 | 返回 Unmapped，bus 不执行，不打开导入框 |
| C10 | 3D 已注册命令 | 仅执行指定 3D operation并返回真实结果 |
| C11 | 3D 缺少 handler | 返回未执行/NoHandler，不调用 2D bus |
| C12 | 导入描述查询 | 12 条均唯一且标题/过滤器非空，未知命令和未知 `file.import_*` 返回空 |

C10/C11 仅在 `BUILD_UI3D=ON` 时编译执行；其余用例不得依赖 3D。

### 6.2 客户策略特征测试

April 侧直接编译现有 `OperationCommandSink.cpp` 到测试目标，避免未导出类导致 Windows 链接问题。测试目标参照 AprilX 域测试链接 `CadApplication`、`UI2D`、`UICommon`、`Log`，加入 April 客户目录、`UiShell` 与 `Main/Src` 包含路径；启用 UI3D 时增加 `UI3D` 与 `BUILD_UI3D=1`。`AboutDialogs.h` 只提供常量，`IShellRuntime` 在该编译单元中仅以指针使用，不需要为测试额外链接对话框实现或伪造 runtime。至少锁住：

- A01：2D 菜单命令只执行当前 2D bus；
- A02：3D 模式命中 3D handler 时不执行 2D；
- A03：3D 模式未命中时不执行隐藏 2D bus；
- A04：2D bus 为空时保留原有 3D 回退；
- A05：菜单路径即使失败/缺少 handler 也不继续执行 3D 或导入。

AprilX 侧扩展现有 `AprilXSceneDomainTests`，复用 `TestIdentity`、真实 `DocumentSceneStore` 和文档 bus。X01/X04 可直接使用现有两个文档上的 `edit.undo` 注册/观察方式，X05 使用未注册的裸 operation；不需要 QML、真实窗口或文件对话框。至少锁住：

- X01：命令使用 `documentId` 对应 bus，而不是活动文档或其他文档；
- X02：closing / 不存在文档仍被拒绝；
- X03：3D 未命中不落到隐藏 2D bus；
- X04：menuId 路径保持现有“调用后停止回退”的规则；
- X05：裸 operation 缺少 handler 时返回 false 且不执行。

所有测试必须验证执行次数、目标 bus、参数或返回值中的可观察事实，不能只验证“函数被调用”。

### 6.3 回归验证

实施完成后至少运行：

1. 新增共享执行测试；
2. April 策略测试与 AprilX 文档域测试（对应构建配置）；
3. `OperationRoutingBaseTests`、`BooleanRoutingTests`、`CommandCatalogContractTests`、`AprilMenuCatalog`；
4. 现有 `AprilXLogic`、`ApplyingAlgorithmService`、`ResultApplierTransaction`；
5. 可取得的相关 UiShell E2E 命令用例；若环境不能运行，必须明确列出未运行项及原因，不能声称通过。

若只配置了一个客户，另一个客户至少完成编译检查；无法构建时明确标记，不以单客户结果冒充双客户验证。

## 7. 量化验收与收口证据

本批不预设“净减多少行”的主观指标，验收使用可核对的结构数字：

以下调用点统计仅针对 `OperationCommandSink.cpp` 与 `CadCommandPort.cpp`，不含 `OperationBus` 自身、其他 UI 入口或测试：

- 导入描述表定义：**2 → 1**；
- 两个客户文件中直接 `runOperation3D` 调用点：**4 → 0**（April 3 处、AprilX 1 处）；
- 两个客户文件中直接 `OperationRouting::dispatch` 调用点：**2 → 0**（各 1 处）。

测试必须覆盖 C01–C12、A01–A05、X01–X05 的全部场景编号；允许参数化或拆分后产生更多测试函数，不以“恰好 22 个测试函数”作为验收。C10/C11 仅随 UI3D 执行，UI3D 关闭时必须明确报告为条件未启用，而不是静默省略后宣称全覆盖。

收口报告必须给出实际通过/失败/跳过数量、构建配置、全新构建目录，以及主仓和 `UI/` 子模块分别的 `git diff --numstat` 增删行、最终 gitlink 变化和剩余直接调用点计数。本批不要求提交。若实际数字未达到上述结构目标，不得宣称候选 02 已完成；若净增行且没有带来测试与结果语义收益，应重新评估抽象是否过浅。

## 8. 风险与缓解

| 风险 | 缓解 |
|---|---|
| 改变菜单路径的回退或重复执行 | 先写 A05/X04/C05，保留旧 bool 与控制流，再替换实现 |
| 为取得结果而改变通用模板，影响其他调用方 | 给 `OperationRoutingBase` 增加可选结果出口或详细版函数，旧入口保持兼容，并运行其现有契约测试 |
| April 与 AprilX 的细微差异被统一开关吞掉 | 共享模块只做单次执行；客户保留是否要求 handler、是否继续回退 |
| 多文档测试误连活动文档 | X01 使用两个文档并断言非目标文档执行次数为零 |
| 3D 条件编译导致另一配置失败 | 所有 3D 类型与测试用例置于 `BUILD_UI3D` 内，分别验证开/关配置 |
| 新共享源码漏进 AprilX 测试或客户目标 | 更新共享源码收集和手工测试源列表，并用两个客户配置验证 |
| 顺手修复静默无操作导致行为变化 | 只记录 NoHandler，不改变停止回退；另立问题处理 |

## 9. 留给实施阶段的决定

- 结果类型的具体 C++ 名称、枚举粒度和值传递方式；
- 详细路由入口是以额外重载还是结果结构体实现；
- 测试 operation 是否复用现有 lambda operation，或增加小型可配置测试实现；
- 新测试目标的名称与 CTest label；
- 为满足双客户编译所必需的 CMake 函数重命名或包含路径调整。

这些决定不得扩大第 2 节的范围，也不得改变已确定的行为契约。
