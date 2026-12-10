# UI、算法与客户定制分层

## 目标

当前工程采用示例框架的“外壳 + 客户模块 + 端口 + 组合根”方式组织应用：

```text
ui.json / 客户自定义控件
            │  CustomerModule / IWidgetFactory / ICommand*
            ▼
UiShell：窗口、区域、菜单、主题、语言、面板生命周期
            │  HostContext / IAlgorithmService / IResultApplier
            ▼
ApplicationCompositionRoot：服务装配、端口适配、事务与通知
            │
            ▼
Engine / CAM / FileIO：领域模型与纯算法
```

Shell 不应该知道 `SceneManager`、`SceneEditService`、`UndoRedoManager` 或具体
客户控件；算法也不应该包含 `QWidget`、`QDialog` 或直接修改场景。

## 算法调用约定

UI 只依赖 `UiShell/Contract/IAlgorithmService.h`：

1. 以 `AlgorithmRequest` 的值类型提交稳定的 `algorithmId`、文档 id、实体 id、参数和文档修订号。
2. 算法实现在线程池中计算，产出可序列化的 `AlgorithmResult`。
3. 应用层实现 `IResultApplier`，在 UI 线程校验修订号后，以事务方式写入文档、压入一次撤销记录并通知视图。
4. UI 只消费进度和完成回调；取消是合作式的，不能强杀工作线程。

因此，新增“套料算法”不需要改 Shell；新增客户 UI 也不需要改算法实现。客户模块
通过 `CustomerModule::algorithmService` 注入服务，Shell 只把它透传到面板的
`HostContext`。

## 新增客户的最小步骤

客户只需实现：

- 一个 `IWidgetFactory`，按面板 id 创建 QWidget/QML 容器；
- 一个 `ICommandCatalog/ICommandInvoker/ICommandState`，把命令映射到算法服务或应用端口；
- 一个客户自己的 `IAlgorithmService` 实现，或复用已有实现并注册算法；
- 一份 `ui.json`，声明区域、面板、菜单、工作台过滤和主题。

不要在面板中 include Engine 头文件，也不要让面板持有组合根。需要场景编辑时，
新增一个窄端口并由 `CompositionRootAdapter` 实现。

## SOLID 对应关系

- 单一职责：Shell 只装 UI，算法只计算，Applier 只落库，Adapter 只翻译边界。
- 开闭原则：新增客户、面板、命令、算法使用注册表和工厂，不修改 Shell 核心。
- 里氏替换：客户只实现 `IWidgetFactory`、`ICommand*`、`IAlgorithmService` 等契约。
- 依赖倒置：高层 Shell 依赖 Contract；具体 Qt 控件和 Engine 类型留在客户/适配层。
- 接口隔离：面板使用 `HostContext` 和窄端口，不拿完整组合根。
- 迪米特法则：面板只认识 host、context 和自己的 service，不穿透到场景对象。
- 合成复用：客户通过组合 `PanelFactory`、`AprilWorkbench`、Adapter 和 Service 完成功能，避免继承 Shell 内部实现。

## 生命周期规则

`CustomerModule::owner` 持有客户部件；`algorithmService` 的生命周期覆盖面板和
中心视图。ShellRuntime 销毁前由宿主解除客户运行时绑定。异步回调必须带 UI
生命周期守卫，避免窗口销毁后回调访问悬空控件。
