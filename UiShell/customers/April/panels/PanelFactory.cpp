#include "PanelFactory.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QPoint>
#include <QJsonArray>
#include <QJsonValue>
#include <QList>
#include <QPointer>
#include <QSizePolicy>
#include <QStringList>
#include <QTimer>
#include <QToolBar>
#include <QVector>

#include "UiShell/Contract/IShellHost.h"

// ---- AprilUi / UI2D 旧界面部件（Main/Src/UI/Widgets + UI/2D）----
#include "UI/Command/CommandSurfaceFlags.h"      // Cmd::hasSurface
#include "SceneTreePanel.h"         // SceneTreePanel
#include "PropertiesPanelWidget.h"        // PropertiesPanelWidget
#include "DrawToolBarWidget.h"              // UiShell 原生绘图工具栏
#include "UI2D/Operation/CommandCatalog.h"       // LeftToolbar / TopToolbar 命令表面
#include "UI2D/StatusBar/StatusBar.h"            // StatusBar
#include "UI2D/ToolBar/RightToolBar.h"           // 右侧图层色块条
#include "UI2D/ToolBar/TopToolBar.h"             // TopToolBar

namespace
{
    constexpr const char* kToolNameProperty = "toolName";
    constexpr const char* kSeparatorCommand = "separator";

    // profile 的 props.commands 允许字符串与对象两种写法；对象用 commandId/id 取命令名。
    QString commandIdOf(const QJsonValue& value)
    {
        if (value.isString())
            return value.toString();
        if (!value.isObject())
            return QString();

        const QJsonObject object = value.toObject();
        if (object.value(QStringLiteral("separator")).toBool(false))
            return QString::fromLatin1(kSeparatorCommand);

        const QString commandId = object.value(QStringLiteral("commandId")).toString();
        return commandId.isEmpty() ? object.value(QStringLiteral("id")).toString() : commandId;
    }

    QStringList commandsFromArray(const QJsonArray& configured)
    {
        QStringList commands;
        for (const QJsonValue& value : configured)
        {
            const QString commandId = commandIdOf(value);
            if (!commandId.isEmpty())
                commands.append(commandId);
        }
        return commands;
    }

    // 顶部工具栏命令顺序由 April profile 声明；老 profile 没写时回退到 2D 命令目录的
    // TopToolbar 表面，避免工具栏恢复后仍是空的。
    QStringList topToolbarCommands(const QJsonObject& props)
    {
        QStringList commands = commandsFromArray(props.value(QStringLiteral("commands")).toArray());
        if (!commands.isEmpty())
            return commands;

        for (const CommandEntry2D& entry : CommandCatalog::commands())
        {
            if (entry.shortcutId && Cmd::hasSurface(entry.surfaces, CommandSurface2DValues::TopToolbar))
                commands.append(QString::fromUtf8(entry.shortcutId));
        }
        return commands;
    }

    // 3D 命令集只从 profile 读；老 profile 缺 commands3D 时沿用 2D 集，保持旧行为。
    QStringList topToolbarCommands3D(const QJsonObject& props, const QStringList& fallback)
    {
        const QStringList commands =
            commandsFromArray(props.value(QStringLiteral("commands3D")).toArray());
        return commands.isEmpty() ? fallback : commands;
    }

    // 把命令 id 解析成外壳动作池里的 QAction；分隔符用 nullptr 表示。
    QVector<QAction*> resolveTopToolBarActions(const QStringList& commands, AA::IShellHost* host)
    {
        QVector<QAction*> actions;
        if (!host)
            return actions;
        for (const QString& commandId : commands)
        {
            if (commandId == QLatin1String(kSeparatorCommand))
            {
                actions.append(nullptr);
                continue;
            }
            if (QAction* action = host->commandAction(commandId))
                actions.append(action);
        }
        return actions;
    }

    QWidget* createDrawToolBar(const AA::PanelCreateRequest& info, Apr::AprilWorkbench* workbench)
    {
        auto* bar = new Apr::DrawToolBarWidget(info.parent);
        bar->setObjectName(QStringLiteral("panel:") + info.strPanelId);
        // LeftDock 垂直堆叠里所有面板 stretch=1；工具条应按内容高度收缩，把空间留给场景树。
        bar->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

        // 高亮的唯一状态源是共享命令动作的勾选态：菜单 / 工具栏 / 右键 / 面板看到同一份。
        QVector<QAction*> actions;
        QPointer<QAction> panAction;
        QPointer<QAction> selectAction;
        if (info.host)
        {
            panAction = info.host->commandAction(QStringLiteral("view.pan"));
            selectAction = info.host->commandAction(QStringLiteral("tool.select"));

            for (const CommandEntry2D& entry : CommandCatalog::commands())
            {
                if (!entry.shortcutId || !entry.toolName)
                    continue;
                if (!Cmd::hasSurface(entry.surfaces, CommandSurface2DValues::LeftToolbar))
                    continue;

                QAction* action = info.host->commandAction(QString::fromUtf8(entry.shortcutId));
                if (!action)
                    continue;

                // DrawToolBarWidget 靠 toolName 识别 Select/Pan，并同步活动工具高亮。
                action->setProperty(kToolNameProperty, QString::fromUtf8(entry.toolName));
                actions.append(action);
            }
        }

        // April profile 没有给工具命令标 checkable，按钮按下去只有瞬时 :pressed。
        // 这里按 LeftToolbar 表面补齐勾选态，并用互斥组保证同时只有一个工具高亮。
        auto* toolGroup = new QActionGroup(bar);
        toolGroup->setExclusive(true);
        for (QAction* action : actions)
        {
            action->setCheckable(true);
            toolGroup->addAction(action);
        }
        if (selectAction)
        {
            selectAction->setCheckable(true);
            selectAction->setChecked(true);
        }
        if (panAction)
            panAction->setCheckable(true);

        // Pan 不在工具互斥组里，切到 Pan 必须清掉工具勾选态，否则会双高亮。
        auto clearToolChecks = [actions]() {
            for (QAction* action : actions)
            {
                if (action)
                    action->setChecked(false);
            }
        };

        bar->setIsPanModeCallback([panAction]() {
            return panAction && panAction->isChecked();
        });
        bar->setPanModeToggleCallback([bar, host = info.host, panAction, selectAction, clearToolChecks]() {
            // 选择/移动状态只由本复合按钮改变：这里走视口的 view.pan 切换平移态，
            // 平移态与具体绘图工具正交，不影响、也不被其他工具栏按钮改变。
            const bool enterPan = !(panAction && panAction->isChecked());
            if (host)
                host->invoke(QStringLiteral("view.pan"));  // 视口切换平移并广播 panModeChanged
            // panAction 勾选态由视口 panModeChanged 同步；此处按目标态兜底，保证即时一致。
            if (panAction)
                panAction->setChecked(enterPan);
            if (selectAction)
                selectAction->setChecked(!enterPan);
            if (enterPan)
                clearToolChecks();
            // 平移态与活动工具正交：不改 m_currentToolName（活动工具保持 SelectTool/其他工具），
            // 复合按钮高亮由 widget 依据 Pan 态统一计算。
            bar->updateHighlight();
            return true;
        });

        for (QAction* action : actions)
        {
            QObject::connect(action, &QAction::triggered, bar, [bar, action, panAction, selectAction]() {
                // 选择/移动状态要保持不变：点击其他工具栏按钮不改变平移/选择态，
                // 也不清除复合按钮的勾选；仅同步当前工具名。
                Q_UNUSED(panAction);
                if (selectAction && action != selectAction.data())
                    selectAction->setChecked(false);
                bar->setCurrentToolName(action->property(kToolNameProperty).toString());
            });
        }

        if (panAction)
        {
            QObject::connect(panAction.data(), &QAction::triggered, bar,
                [bar, panAction, selectAction, clearToolChecks]() {
                    if (panAction)
                        panAction->setChecked(true);
                    if (selectAction)
                        selectAction->setChecked(false);
                    clearToolChecks();
                    // 平移态与活动工具正交，不改活动工具名。
                    bar->updateHighlight();
                });
        }

        // 视口侧的工具切换（Esc 退回 SelectTool、工具内部自动切换）不走 QAction::triggered，
        // 用 activeToolChanged 回写工具栏，避免按钮高亮停在旧工具上。
        if (workbench)
        {
            QPointer<Apr::DrawToolBarWidget> weakBar = bar;
            workbench->setActiveToolCallback(
                [weakBar, actions, panAction, selectAction](const QString& toolName) {
                    if (!weakBar)
                        return;
                    // 选择/移动状态与具体工具正交：切换工具不改变平移态（panAction 不动），
                    // 平移态由视口 panModeChanged 单独同步。
                    Q_UNUSED(panAction);
                    if (selectAction)
                        selectAction->setChecked(toolName == QStringLiteral("SelectTool"));
                    const bool isPan = (toolName == QStringLiteral("PanTool"));
                    bool matched = false;
                    for (QAction* action : actions)
                    {
                        if (!action)
                            continue;
                        if (!isPan && action->property(kToolNameProperty).toString() == toolName)
                        {
                            action->setChecked(true);
                            matched = true;
                            break;
                        }
                    }
                    if (isPan || !matched)
                    {
                        for (QAction* action : actions)
                        {
                            if (action)
                                action->setChecked(false);
                        }
                    }
                    weakBar->setCurrentToolName(toolName);
                });

            // 平移态变化同步复合按钮：panAction 勾选态 + 图标/高亮；与工具切换独立。
            workbench->setPanModeChangedCallback(
                [weakBar, panAction](bool enabled) {
                    if (panAction)
                        panAction->setChecked(enabled);
                    if (weakBar)
                        weakBar->updateHighlight();
                });
        }

        bar->setCurrentToolName(QStringLiteral("SelectTool"));
        bar->setToolActions(actions);
        return bar;
    }

}  // namespace

namespace Apr
{
    QWidget* PanelFactory::create(const AA::PanelCreateRequest& info)
    {
        QWidget* parent = info.parent;
        const QString id = info.strPanelId;
        const QString kind = info.props.value(QStringLiteral("kind")).toString();

        // 左侧绘图工具栏：2D 专属，由 ui.json 的 workbenches 过滤。
        if (kind == QLatin1String("drawTools") || id == QLatin1String("draw")
            || id == QLatin1String("drawTools") || id == QLatin1String("leftToolbar")
            || id == QLatin1String("left.toolbar") || id == QLatin1String("tools"))
        {
            return createDrawToolBar(info, m_workbench);
        }

        // 顶部编辑工具栏：旧面板 id "editToolbar" 与新 kind 都走这里。
        if (kind == QLatin1String("topToolbar") || id == QLatin1String("editToolbar")
            || id == QLatin1String("topToolbar"))
        {
            return createTopToolBar(info);
        }

        // 右侧图层色块条（旧 UI2D RightToolBar）：纯视图，只渲染色块并上报点击。
        // 切当前层 / 选整层 / 把选中移到该层 / 打开图层管理器由图层端口背后的组合根执行。
        if (kind == QLatin1String("layers") || id == QLatin1String("layers")
            || id == QLatin1String("layerTools") || id == QLatin1String("right.layers")
            || id == QLatin1String("rightToolBar"))
        {
            auto* bar = new RightToolBar(parent);
            bar->setObjectName(QStringLiteral("panel:") + id);
            // 色块条是固定位置的图层入口：禁止拖动/浮动，避免被拖走后右侧只剩空白。
            bar->setMovable(false);
            bar->setFloatable(false);

            if (m_layerServices)
            {
                bar->setLayerManager(m_layerServices->layerManager(), m_layerServices->layerManagerBridge());

                QObject::connect(bar, &RightToolBar::sigLayerSelected, bar, [this, bar](int layerId) {
                    if (!m_layerServices)
                        return;
                    // 单击立即切换当前层（轻量，不受锁定限制）。
                    m_layerServices->setCurrentLayer(layerId);

                    // 双击会在双击间隔内再到达一次：选中/移动延迟执行，
                    // 期间发生双击或又点了别的色块时，序号变化即作废本次动作。
                    const int sequence = ++m_layerClickSequence;
                    QPointer<RightToolBar> alive(bar);
                    QTimer::singleShot(QApplication::doubleClickInterval(), bar,
                        [this, layerId, sequence, alive]() {
                            if (!alive || sequence != m_layerClickSequence || !m_layerServices)
                                return;
                            m_layerServices->applyLayerActivation(layerId);
                        });
                });

                // 双击色块：取消挂起的单击动作，打开图层管理器。
                QObject::connect(bar, &RightToolBar::sigLayerDoubleClicked, bar, [this, bar](int) {
                    ++m_layerClickSequence;
                    if (m_layerServices)
                        m_layerServices->openLayerManager(bar->window());
                });
            }
            else
            {
                // 未注入服务时保持空色块条，避免显示过期图层。
                bar->setLayerManager(nullptr, nullptr);
            }
            return bar;
        }

        // 场景树：右键只报告上下文与坐标，菜单项 / 状态由外壳按 profile 命令统一构建。
        // 控件不再自己 new QAction，也不直接连业务信号；旧框架的自建菜单仅在无 host 时保留。
        if (id == QLatin1String("scene") || id == QLatin1String("sceneTree") || id == QLatin1String("sceneTreePanel"))
        {
            auto* tree = new Apr::SceneTreePanel(parent);
            tree->setObjectName(QStringLiteral("panel:") + id);
            tree->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
            if (info.host)
            {
                tree->setContextMenuHandler([host = info.host, tree](const QPoint& globalPos) {
                    host->showContextMenu(QStringLiteral("sceneTree"), globalPos, tree);
                });
            }

            // 场景树只把点选结果写回选择集；属性面板由统一选择通知刷新，
            // 与视口点选、图层条程序化选择共用同一条链路。
            QObject::connect(tree, &Apr::SceneTreePanel::selectionChanged, tree,
                [this](const QStringList& ids) {
                    if (m_selectionServices)
                        m_selectionServices->setSelectedEntityIds(ids);
                });
            m_sceneTreePanel = tree;
            // 面板可能晚于选择模型创建：先用当前选择补齐，避免树上高亮为空。
            if (m_selectionServices)
            {
                const QStringList current = m_selectionServices->selectedEntityIds();
                tree->setSelectedIds(QSet<QString>(current.begin(), current.end()));
            }
            return tree;
        }

        // 旧属性面板
        if (id == QLatin1String("inspector") || id == QLatin1String("properties"))
        {
            auto* props = new PropertiesPanelWidget(parent);
            props->setObjectName(QStringLiteral("panel:") + id);
            props->setWorkbenchMode(m_threeD ? PropertiesPanelWidget::WorkbenchMode::ThreeD
                                             : PropertiesPanelWidget::WorkbenchMode::TwoD);
            m_propertiesPanel = props;
            // 编辑成功后模型可能包含派生字段（长度/包围盒等），立即按场景重建一次；
            // PropertyInspectorWidget 内部会延迟到当前编辑器信号返回后再重建。
            QObject::connect(props, &PropertiesPanelWidget::sigPropertyEdited, props,
                [this]() { refreshPropertiesPanel(true); });
            // 面板可能晚于场景树创建：用当前选择集补齐，避免空面板一直停留。
            refreshPropertiesPanel();
            return props;
        }

        // 旧状态栏（UI2D）：坐标 sink 由客户 workbench 持有，视口刷新后仍然有效。
        if (id == QLatin1String("status"))
        {
            auto* bar = new StatusBar(parent);
            bar->setObjectName(QStringLiteral("panel:") + id);
            if (m_workbench)
            {
                QPointer<StatusBar> weakBar = bar;
                m_workbench->setPositionSink([weakBar](double x, double y) {
                    if (StatusBar* statusBar = weakBar.data())
                        statusBar->setPositionValues(x, y, QStringLiteral("mm"), true);
                });
                // 3D 工作台共用同一个状态栏实例：切到 3D 后视口报的是三维世界点，
                // 走 3D 通道才能显示成 (x, y, z)；只接二维 sink 会把 z 丢掉，
                // 位置栏退回「(x, y) mm」这种在三维里没有意义的读数。
                m_workbench->setPosition3DSink([weakBar](double x, double y, double z, bool valid) {
                    if (StatusBar* statusBar = weakBar.data())
                        statusBar->setPositionValues3D(x, y, z, valid);
                });
                // 选中数量来自视口选择变化；与坐标 sink 一样由 workbench 负责装到当前/后续视口。
                m_workbench->setSelectionCountSink([weakBar](int count) {
                    if (StatusBar* statusBar = weakBar.data())
                        statusBar->setSelectionCount(count);
                });
            }
            return bar;
        }

        // 未识别 panelId：空占位
        auto* placeholder = new QWidget(parent);
        placeholder->setObjectName(QStringLiteral("panel:") + id);
        return placeholder;
    }

    QWidget* PanelFactory::createTopToolBar(const AA::PanelCreateRequest& info)
    {
        auto* bar = new TopToolBar(info.parent);
        bar->setObjectName(QStringLiteral("panel:") + info.strPanelId);

        // 同一个工具栏控件承载两套命令：创建时都解析好，切模式只换展示，不重建控件。
        const QStringList commands2D = topToolbarCommands(info.props);
        const QStringList commands3D = topToolbarCommands3D(info.props, commands2D);
        m_topToolBarActions2D = resolveTopToolBarActions(commands2D, info.host);
        m_topToolBarActions3D = resolveTopToolBarActions(commands3D, info.host);
        m_topToolBarPanel = bar;
        rebuildTopToolBar();
        return bar;
    }

    void PanelFactory::rebuildTopToolBar()
    {
        if (!m_topToolBarPanel)
            return;

        // 只摘掉工具栏展示，不销毁外壳命令动作池里的共享 QAction。
        const QList<QAction*> installed = m_topToolBarPanel->actions();
        for (QAction* action : installed)
            m_topToolBarPanel->removeAction(action);

        const QVector<QAction*>& actions = m_threeD ? m_topToolBarActions3D : m_topToolBarActions2D;
        for (QAction* action : actions)
        {
            if (action)
                m_topToolBarPanel->addAction(action);
            else
                m_topToolBarPanel->addSeparator();
        }
    }

    void PanelFactory::setSelectionServices(ISelectionServices* services)
    {
        m_selectionServices = services;
        m_selectionSubscription.reset();
        if (!m_selectionServices)
            return;
        // 属性面板订阅统一选择通知：场景树/视口/程序化选择都经场景广播到达这里。
        m_selectionSubscription = m_selectionServices->subscribeSelectionChanged([this]() {
            refreshPropertiesPanel();
            // 场景树反向同步：视口点选、程序化选择都要落到树上。
            // setSelectedIds 内部屏蔽了 selectionModel 信号，不会回弹成写选择集。
            if (m_sceneTreePanel && m_selectionServices)
            {
                const QStringList ids = m_selectionServices->selectedEntityIds();
                m_sceneTreePanel->setSelectedIds(QSet<QString>(ids.begin(), ids.end()));
            }
        });
    }

    void PanelFactory::setThreeD(bool is3D)
    {
        m_threeD = is3D;
        rebuildTopToolBar();
        if (PropertiesPanelWidget* panel = m_propertiesPanel.data())
        {
            panel->setWorkbenchMode(is3D ? PropertiesPanelWidget::WorkbenchMode::ThreeD
                                         : PropertiesPanelWidget::WorkbenchMode::TwoD);
        }
        // 2D 专属面板（drawTools/layers）由 ui.json 的 workbenches 过滤，不再在此硬编码隐藏。
        // 视口切换后原选中集属于另一个场景：立即按当前数据源重建，避免显示过期 2D 内容。
        // 强制重建：3D 当前选中为空时 id 列表与旧缓存都为空，不强制会被去重逻辑跳过。
        refreshPropertiesPanel(true);
        if (m_sceneTreePanel && m_selectionServices)
        {
            const QStringList ids = m_selectionServices->selectedEntityIds();
            m_sceneTreePanel->setSelectedIds(QSet<QString>(ids.begin(), ids.end()));
        }
    }

    void PanelFactory::refreshPropertiesPanel(bool force)
    {
        PropertiesPanelWidget* panel = m_propertiesPanel.data();
        if (!panel || !m_propertyServices)
            return;

        // 每次选择变化都重建编辑会话：会话只持有图元 id，撤销后不会留下悬空指针。
        const QStringList ids = m_selectionServices ? m_selectionServices->selectedEntityIds() : QStringList{};
        if (!force && ids == m_lastPropertyIds)
            return;
        m_lastPropertyIds = ids;
        panel->setEditTarget(m_propertyServices->createEditTarget(ids));
        panel->setPropertyModel(m_propertyServices->buildPropertyModel(ids));
    }
}  // namespace Apr
