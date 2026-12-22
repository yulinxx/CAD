/**
 * @file RenderViewport2D.cpp
 * @brief 基于 Renderx 的 2D 渲染视口实现
 *
 * 输入路由委托给 ViewportInputRouter（P5 大文件收口）。
 */
#include "RenderViewport2D.h"

#include <QPointer>

#include <chrono>

#include "RenderWidget.h"
#include "SceneRefreshCoordinator.h"
#include "ViewportInputRouter.h"
#include "SceneDocument2D.h"
#include "UI/Services/ISelectionService.h"

#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"

#include "UI2D/DrawTools/ToolManager.h"
#include "UI2D/DrawTools/ToolContext.h"
#include "UI2D/DrawTools/SelectTool.h"
#include "UI2D/ViewWidget/ToolInitializer.h"
#include "UI2D/ViewWidget/ViewRenderCoordinator.h"

#include "UI2D/Dlg/EntityPropertiesDialog2D.h"

#include "UI/CursorManager.h"
#include "UI/CursorRole.h"
#include "UI/CanvasThemeHelper.h"
#include "UI/ThemeManager.h"

#include <QGuiApplication>
#include <QScreen>
#include <QVBoxLayout>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QContextMenuEvent>
#include <QCursor>

#include "Log/AprLogger.h"
#include <QTimer>

namespace
{
    /// UiShell 的皮肤 id → UICommon 的 AppTheme。
    /// 两套主题系统各自独立（UiShell 只管外壳样式，UICommon 管控件配色），
    /// 这里做唯一一次映射，避免画布自己再猜一套字符串。
    AppTheme appThemeFromShellId(const QString& themeId)
    {
        const QString id = themeId.trimmed().toLower();
        if (id == QLatin1String("dark"))
            return AppTheme::Dark;
        if (id == QLatin1String("blue"))
            return AppTheme::Blue;
        if (id == QLatin1String("slate"))
            return AppTheme::Slate;
        if (id == QLatin1String("high_contrast") || id == QLatin1String("highcontrast"))
            return AppTheme::HighContrast;
        if (id == QLatin1String("system"))
            return AppTheme::System;
        if (id == QLatin1String("default"))
            return AppTheme::Default;
        return AppTheme::Light;
    }
}  // namespace

// ---- RenderViewport2D 实现 ----

RenderViewport2D::RenderViewport2D(QWidget* parent)
    : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAutoFillBackground(false);
    // 视口最小尺寸保底 480×360（OpenGL 渲染可用下限），上限按屏幕 35%×40% 自适应，
    // 避免 1366×768 小屏上 640×480 硬锁占掉大半可用区域
    {
        QScreen* screen = QGuiApplication::primaryScreen();
        if (screen)
        {
            const QRect av = screen->availableGeometry();
            const int minW = qMin(480, static_cast<int>(av.width() * 0.35));
            const int minH = qMin(360, static_cast<int>(av.height() * 0.40));
            setMinimumSize(minW, minH);
        }
        else
        {
            setMinimumSize(480, 360);
        }
    }

    initRenderWidget();

    // 视口可能晚于皮肤切换创建（例如先切主题再打开文档），此时 HostContext 的
    // 那次推送已经过去。ThemeController::apply 把当前皮肤记在 QApplication 上，
    // 这里补读一次；之后的切换仍由 setHostContext 推送。
    if (QCoreApplication* app = QCoreApplication::instance())
    {
        const QString shellThemeId = app->property("UiShellThemeId").toString();
        if (!shellThemeId.isEmpty() && m_renderWidget)
        {
            const AppTheme shellTheme = appThemeFromShellId(shellThemeId);
            const auto isDarkCanvas = [](AppTheme theme) {
                return QColor(CanvasThemePalette::forTheme(theme).tableOuter).lightness() < 128;
            };
            // 两套主题系统（UiShell / UICommon）可能各说各话：深色优先，
            // 避免真正的暗色界面被另一边的浅色状态覆盖；浅色切换由 HostContext 显式生效。
            if (isDarkCanvas(shellTheme) || !isDarkCanvas(TM->currentTheme()))
            {
                m_renderWidget->setCanvasTheme(shellTheme);
            }
        }
    }

    // 刷新协调器：封装四级刷新策略与增量渲染管线
    m_refreshCoordinator = std::make_unique<SceneRefreshCoordinator>(this);
    m_refreshCoordinator->setRenderWidget(m_renderWidget);
    m_refreshCoordinator->setPerfMonitorEnabled(true);

    // P5: 观察者注册收敛到 SceneRefreshCoordinator，视口通过信号同步工具状态
    QObject::connect(m_refreshCoordinator.get(), &SceneRefreshCoordinator::selectionChanged, this, [this]() {
        syncSelectionDetails();
    });

    // 选中态几何被改动（拖动/对齐/镜像/缩放）：只需要按当前场景重建轮廓与手柄，
    // 不走 syncSelectionDetails —— 那条路还会再发视口的 selectionChanged，
    // 把属性面板重建与场景树的选择重设一起带上，拖动时每步都做一遍。
    QObject::connect(m_refreshCoordinator.get(), &SceneRefreshCoordinator::selectionOutlineInvalidated, this, [this]() {
        syncSelectionToolState();
    });

    // 初始相机状态：台面中心 (600,400)，可见范围 (0,0)~(1200,800)
    m_camera.panOffset = QPointF(-600.0f, -400.0f);

    // 选中集包围盒查询器（zoom_selection 等视图操作用；场景/选择服务在 setDocument/setSelectionService 注入）
    m_selector = std::make_unique<ViewportSelector>(nullptr, nullptr);

    // 输入路由器（P5 大文件收口：从 RenderViewport2D 中抽取事件分发逻辑）
    m_inputRouter = std::make_unique<ViewportInputRouter>(this);
    wireInputRouter();

    // 网格+对象捕捉管理器：引擎层纯计算门面，场景接入见 setDocument()
    m_gridSnapManager = std::make_unique<GridSnapManager>();
    m_inputRouter->setSnapPositionCallback([this](const QPointF& p) {
        return applySnap(p);
    });

    // 光标管理：目标必须是鼠标下的 RenderWidget（子控件），不是外层视口
    m_cursorManager = std::make_unique<UI::CursorManager>();
    m_cursorManager->setTargetWidget(m_renderWidget);
}

RenderViewport2D::~RenderViewport2D()
{
    *m_alive = false;

    // 生命周期：先断开输入路由对工具管理器的裸指针，避免析构期/释放期回调触达。
    if (m_inputRouter)
    {
        m_inputRouter->setToolManager(nullptr);
    }

    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->stop();
    }
    // P5: 观察者注销由 SceneRefreshCoordinator 析构时自动处理
}

void RenderViewport2D::setHostContext(const AA::HostContext& context)
{
    if (m_renderWidget)
    {
        m_renderWidget->setCanvasTheme(appThemeFromShellId(context.strThemeId));
    }
}

void RenderViewport2D::releaseGLResources()
{
    if (!m_renderWidget)
    {
        return;
    }

    // 1) 先停外部刷新来源，避免释放期间还有刷新请求命中已失效的 Runtime。
    //    控件内部的动画定时器由 RenderWidget::releaseGLResources 自己停——
    //    谁拥有重绘来源，谁负责关掉它。
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->stop();
    }

    // 2) 释放 GL 资源。上下文的当前性由 RenderWidget 自己保证（只有它知道自己的
    //    QOpenGLContext），这里不包 makeCurrent。
    m_renderWidget->releaseGLResources();

    // 释放后 m_session 已失效，RenderWidget::renderFrame 会在入口直接返回，
    // 因此后续 setCentralWidget(nullptr) → hide() 触发的绘制事件都是空操作。
    // 这里刻意不做 layout()->removeWidget() + setParent(nullptr)：
    // 该手法是为规避「hide() 期间访问失效 native handle」而加的，但真因是
    // GL 删除没有当前上下文（已由 RenderWidget 内部修正）。把子控件摘成
    // 孤立顶层有两个副作用：本视口析构时不会级联删除它（每次工作台切换泄漏
    // 一个 RenderWidget），且该孤立控件仍会继续收到定时器与绘制事件。
}

void RenderViewport2D::wireInputRouter()
{
    if (!m_inputRouter)
    {
        return;
    }

    m_inputRouter->setRenderWidget(m_renderWidget);
    m_inputRouter->setCamera(&m_camera);
    m_inputRouter->setDocument(m_document);
    m_inputRouter->setRefreshCoordinator(m_refreshCoordinator.get());
    syncInputRouterCallbacks();
}

void RenderViewport2D::syncInputRouterCallbacks()
{
    if (!m_inputRouter)
    {
        return;
    }

    m_inputRouter->setPositionCallback(m_positionCallback);
    m_inputRouter->setStatusCallback(m_statusCallback);
    // 缩放/平移后提交新相机矩阵并触发重绘
    m_inputRouter->setCameraChangedCallback([this]() {
        applyCameraToWidget();
        if (m_refreshCoordinator)
        {
            m_refreshCoordinator->requestRepaint();
        }
    });
    // 回车键缩放到选中图元范围
    m_inputRouter->setZoomToSelectionCallback([this]() {
        zoomToSelection();
    });
    // ESC 在平移态退出平移：切回选择态并广播 panModeChanged(false)（选择/移动状态同步工具栏）。
    m_inputRouter->setPanModeExitCallback([this]() {
        setPanModeEnabled(false);
    });
}

void RenderViewport2D::initRenderWidget()
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_renderWidget = new RenderWidget(this);
    m_renderWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    m_renderWidget->setMouseTracking(true);
    // RenderWidget 是原生窗口（GL 分支是 QOpenGLWidget、Metal 分支是带
    // WA_NativeWindow 的 QWidget），鼠标事件不会冒泡到父控件，
    // 通过事件过滤器将鼠标事件从 RenderWidget 转发到 RenderViewport2D 处理
    m_renderWidget->installEventFilter(this);
    layout->addWidget(m_renderWidget);
}

Eg::SceneManager* RenderViewport2D::sceneManager() const
{
    return static_cast<Eg::SceneManager*>(m_sceneContext);
}

// 对世界坐标应用吸附（图元/网格/起点），并刷新捕捉指示器。
// 捕捉由引擎层 GridSnapManager::snap() 完成（内部 SnapEngine 纯计算，无 UI 依赖）。
// 优化：快速移动时跳过捕捉计算，提升性能
QPointF RenderViewport2D::applySnap(const QPointF& worldPos) const
{
    if (!m_gridSnapManager)
    {
        return worldPos;
    }

    // 同步视图缩放：捕捉半径以像素声明，需换算为世界单位，保证屏幕捕捉范围恒定
    double pixelToWorldScale = 1.0;
    if (m_renderWidget)
    {
        const float s = m_renderWidget->pixelToWorldScale();
        if (s > 0.0f)
        {
            pixelToWorldScale = static_cast<double>(s);
        }
    }
    m_gridSnapManager->setPixelToWorldScale(pixelToWorldScale);

    // 性能优化：快速移动时跳过捕捉
    // 阈值同样以像素衡量，换算成世界单位后再比较，避免缩放时误判
    const double dx = worldPos.x() - m_lastSnapMousePos.x();
    const double dy = worldPos.y() - m_lastSnapMousePos.y();
    const double distSq = dx * dx + dy * dy;
    const double thresholdWorld = kFastMoveSnapThresholdPx * pixelToWorldScale;

    // 如果移动距离超过阈值，认为在快速移动，跳过捕捉
    // 这可以大大减少鼠标快速移动时的性能开销
    if (distSq > thresholdWorld * thresholdWorld)
    {
        // 更新位置记录，但不进行捕捉
        m_lastSnapMousePos = worldPos;
        m_lastSnapTime = std::chrono::steady_clock::now();

        // 隐藏捕捉指示器
        if (m_renderCoordinator)
        {
            m_renderCoordinator->setSnapIndicator(Ut::Vec2d(worldPos.x(), worldPos.y()), false, SnapEngine::Snap_None);
        }

        // 未命中捕捉：恢复光标
        m_snapCursorHidden = false;
        syncCursorRole();

        return worldPos;
    }

    const Ut::Vec2d src(worldPos.x(), worldPos.y());
    const auto output = m_gridSnapManager->snap(src);

    // 更新捕捉位置记录
    m_lastSnapMousePos = worldPos;
    m_lastSnapTime = std::chrono::steady_clock::now();

    const bool didSnap = (output.pos.x() != src.x()) || (output.pos.y() != src.y());
    if (m_renderCoordinator)
    {
        m_renderCoordinator->setSnapIndicator(output.pos, didSnap, output.snapType);
    }

    // 捕捉命中时隐藏光标，避免挡住捕捉标记；未命中恢复当前工具光标
    // 只有捕捉到图元时才隐藏光标，捕捉到网格时不隐藏（网格捕捉是辅助性的，不需要隐藏光标）
    m_snapCursorHidden = didSnap && (output.snapType != SnapEngine::Snap_Grid);
    syncCursorRole();

    return QPointF(output.pos.x(), output.pos.y());
}

// 光标合成：平移态 > 工具角色；捕捉命中时整体隐藏
void RenderViewport2D::syncCursorRole() const
{
    if (!m_cursorManager)
    {
        return;
    }

    UI::CursorRole role = UI::CursorRole::Default;
    bool panning = false;
    if (m_inputRouter && m_inputRouter->isPanning())
    {
        role = UI::CursorRole::Panning;
        panning = true;
    }
    else if (m_inputRouter && m_inputRouter->panInterceptsInput())
    {
        // 真正会被平移拦截时才显示手型；绘图工具激活时恢复绘图光标。
        role = UI::CursorRole::Pan;
        panning = true;
    }
    else if (m_toolManager)
    {
        if (const ITool* tool = m_toolManager->getActiveTool())
        {
            role = tool->cursorRole();
        }
    }

    m_cursorManager->setRole(role);
    // 平移时不隐藏（手型要可见）；其余情况捕捉命中即隐藏，避免挡住捕捉标记
    m_cursorManager->setHidden(m_snapCursorHidden && !panning);
}

// ---- 外部接口实现 ----

void RenderViewport2D::setStatusCallback(std::function<void(const QString&)> callback)
{
    m_statusCallback = std::move(callback);
    if (m_inputRouter)
    {
        syncInputRouterCallbacks();
    }
}

void RenderViewport2D::setCommandStageCallback(std::function<void(const QString&)> callback)
{
    m_commandStageCallback = std::move(callback);
}

void RenderViewport2D::setPositionCallback(std::function<void(double, double)> callback)
{
    m_positionCallback = std::move(callback);
    if (m_inputRouter)
    {
        syncInputRouterCallbacks();
    }
}

void RenderViewport2D::syncStatusMode(const QString& text)
{
    if (m_statusCallback)
    {
        m_statusCallback(text);
    }
}

void RenderViewport2D::syncCommandStage(const QString& text)
{
    if (m_commandStageCallback)
    {
        m_commandStageCallback(text);
    }
}

void RenderViewport2D::syncSelectionToolState()
{
    if (!m_toolManager)
    {
        return;
    }

    auto* selectTool = dynamic_cast<SelectTool*>(m_toolManager->getActiveTool());
    if (selectTool)
    {
        selectTool->syncSelectionFromScene();
    }
}

void RenderViewport2D::setDocument(SceneDocument2D* document)
{
    APR_DEBUGF(
        "[RenderViewport2D] Setting document: %p -> %p", static_cast<void*>(m_document), static_cast<void*>(document));
    m_document = document;

    // 缓存 SceneManager 指针，避免析构时通过 m_document 访问已释放内存
    // SceneDocument2D 不暴露 sceneManager()，渲染桥接层通过
    // 编辑服务外观获取场景对象
    if (m_document && m_document->editService())
    {
        m_sceneContext = m_document->sceneContext();
    }
    else
    {
        m_sceneContext = nullptr;
    }

    // 同步选择控制器
    if (m_selector)
    {
        m_selector->setSceneContext(m_sceneContext);
    }

    // P5: 观察者注册收敛到 SceneRefreshCoordinator::setSceneContext
    // 该方法自动从旧场景注销、向新场景注册
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->setSceneContext(m_sceneContext);
    }

    // 输入路由器同步文档
    if (m_inputRouter)
    {
        m_inputRouter->setDocument(m_document);
    }

    // 捕捉管理器接入场景：对象捕捉从 SceneManager 提取候选图元。
    // 优先使用场景空间索引按捕捉半径做区域查询，无索引时 SnapEngine 自动回退全量遍历。
    if (m_gridSnapManager)
    {
        m_gridSnapManager->setSceneContext(m_sceneContext);
        if (m_sceneContext)
        {
            m_gridSnapManager->setSpatialQueryCallback([ctx = m_sceneContext](const Ut::BBox2d& box) {
                // 捕捉走 queryByBoxForSnap：拖动热路径上每帧都查，不能在这里补齐
                // 被延后的空间索引（否则拖动期的 N 次索引操作会被拉回来）。
                // 2D 路径唯一实现是 SceneManager；hidden visibility 下不用 dynamic_cast。
                auto* sm = static_cast<Eg::SceneManager*>(ctx);
                return sm ? sm->queryByBoxForSnap(box) : std::vector<Eg::AprEntity*>{};
            });
        }
        else
        {
            m_gridSnapManager->setSpatialQueryCallback(nullptr);
        }
    }

    // 初始刷新 - 新文档需要全量 gather，不能用增量路径
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->requestFullRefresh();
    }
}

void RenderViewport2D::setSelectionService(ISelectionService* service)
{
    m_selectionService = service;
    if (m_selector)
    {
        m_selector->setSelectionService(service);
    }
    if (m_inputRouter)
    {
        m_inputRouter->setSelectionService(service);
    }
}

void RenderViewport2D::setOperationBus(OperationBus* bus)
{
    m_operationBus = bus;
    if (m_inputRouter)
    {
        m_inputRouter->setOperationBus(bus);
    }
}

void RenderViewport2D::setLayerManager(LayerManager* manager)
{
    m_layerManager = manager;
}

void RenderViewport2D::initializeTools()
{
    if (!m_renderWidget || !m_sceneContext)
    {
        return;
    }

    m_toolManager = std::make_unique<ToolManager>();

    // 创建渲染协调器（唯一持有，用于覆盖层/捕捉指示器）
    m_renderCoordinator = std::make_unique<Ui2D::ViewRenderCoordinator>();
    m_renderCoordinator->setRenderWidget(m_renderWidget);
    auto* coordinator = m_renderCoordinator.get();

    // 注册所有工具。
    // 额外注入场景编辑服务（Gizmo 变换 Undo）、图层管理器（锁定图层过滤）、
    // 重置视图回调（空格键）、网格+对象捕捉管理器等选择工具所需的依赖。
    ToolContext2D ctx;
    ctx.sceneContext = m_sceneContext;
    ctx.renderWidget = m_renderWidget;
    ctx.renderCoordinator = coordinator;
    ctx.onStatusMessage = [this](const QString& msg) {
        updateStatus(msg);
    };
    ctx.sceneEditService = m_document ? m_document->editService() : nullptr;
    ctx.layerManager = m_layerManager;
    ctx.onResetView = [this]() {
        zoomToFit();
    };
    ctx.onEntityDoubleClick = [this](Eg::AprEntity* entity) {
        if (entity)
        {
            // 传入 editService：对话框就地编辑走 EntityPropertyEditSession2D（与侧栏同一撤销语义）
            EntityPropertiesDialog2D::showDialog(this, entity, m_document ? m_document->editService() : nullptr);
        }
    };
    ctx.gridSnapManager = m_gridSnapManager.get();
    ctx.operationBus = m_operationBus;
    ctx.panViewByPixels = [this](double dxPx, double dyPx) {
        // 工具侧按**逻辑**像素表达平移意图，相机吃的是物理像素：DPR 换算在这里做一次，
        // 免得每个工具各自去查 devicePixelRatio。
        if (!m_inputRouter || !m_renderWidget)
        {
            return;
        }
        const double dpr = static_cast<double>(m_renderWidget->devicePixelRatio());
        m_inputRouter->panViewByPhysicalPixels(dxPx * dpr, dyPx * dpr);
    };
    ctx.onDragBegin = [this]() {
        // 拖动开始时，临时显示选中图元的原图形（覆盖"选中时隐藏原图"设置）
        if (m_refreshCoordinator)
        {
            m_refreshCoordinator->setForceShowSelectedDuringDrag(true);
        }
    };
    ctx.onDragEnd = [this]() {
        // 拖动结束时，恢复"选中时隐藏原图"设置
        if (m_refreshCoordinator)
        {
            m_refreshCoordinator->setForceShowSelectedDuringDrag(false);
        }
    };
    ToolInitializer::registerAllTools(*m_toolManager, ctx);

    // P1: 通过信号通知上层提交图元，视口不直接持有编辑服务
    m_toolManager->setEntityCallbackForAllTools([this](Eg::AprEntity* e) {
        if (e)
        {
            emit entitySubmitRequested(e);
        }
    });

    // 设置工具切换回调
    m_toolManager->setSwitchToolCallbackForAllTools([this](const QString& name) {
        setActiveTool(name);
    });

    // 注册图元编辑器
    ToolInitializer::registerAllEditors();

    // 输入路由器同步工具管理器
    if (m_inputRouter)
    {
        m_inputRouter->setToolManager(m_toolManager.get());
    }

    updateStatus(tr("2D tools initialized"));
}

bool RenderViewport2D::setActiveTool(const QString& toolName)
{
    if (!m_toolManager)
    {
        return false;
    }

    bool ok = m_toolManager->setActiveTool(toolName);
    if (ok)
    {
        updateStatus(tr("2D tool: %1").arg(toolName));
        // 切换工具时重置捕捉光标隐藏状态，避免之前捕捉命中导致光标无法恢复
        m_snapCursorHidden = false;
        // 选择/移动记忆与活动工具正交：绘图工具激活时挂起平移，
        // 切回选择工具时恢复原来的选择/移动状态；光标随之切换。
        applyPanToRouter();
        syncCursorRole();
        // 通知上层（如绘图工具栏）同步活动工具状态
        emit activeToolChanged(toolName);
    }
    else
    {
        APR_WARNF("[RenderViewport2D] Failed to set active tool: %s", qPrintable(toolName));
    }
    return ok;
}

QString RenderViewport2D::activeToolName() const
{
    if (!m_toolManager)
    {
        return QString();
    }
    return m_toolManager->getActiveToolName();
}

ToolManager* RenderViewport2D::toolManager() const
{
    return m_toolManager.get();
}

bool RenderViewport2D::handleEscapeRequest()
{
    return m_inputRouter ? m_inputRouter->handleEscapeRequest() : false;
}

bool RenderViewport2D::handleStepBackRequest()
{
    return m_inputRouter ? m_inputRouter->handleStepBackRequest() : false;
}

bool RenderViewport2D::handleTextDeleteRequest(bool forward)
{
    return m_inputRouter ? m_inputRouter->handleTextDeleteRequest(forward) : false;
}

bool RenderViewport2D::handleTextUndoRequest(bool redo)
{
    return m_inputRouter ? m_inputRouter->handleTextUndoRequest(redo) : false;
}

void RenderViewport2D::resetView()
{
    // 相机重置到默认台面范围，视口只负责传视口尺寸和提交矩阵。
    // 标尺是覆盖在视口左/上的 HUD（RulerLayer 用物理像素绘制），台面必须
    // 在扣除标尺后的可视区里居中，否则左侧留白被标尺吃掉、右侧偏多。
    QSizeF physSize = physicalViewportSize();
    float insetLeft = 0.0f;
    float insetTop = 0.0f;
    if (m_renderWidget && m_renderWidget->sceneEnvironment())
    {
        const auto& env = *m_renderWidget->sceneEnvironment();
        const auto& ruler = env.settings();
        // 与 physicalViewportSize() 同源取 dpr，保证 inset 与视口尺寸单位一致（物理像素）
        const float dpr = static_cast<float>(m_renderWidget->devicePixelRatio());
        if (ruler.leftRuler.visible)
            insetLeft = static_cast<float>(ruler.leftRuler.thicknessPx) * dpr;
        if (ruler.topRuler.visible)
            insetTop = static_cast<float>(ruler.topRuler.thicknessPx) * dpr;
    }
    m_camera.resetToDefaultWithInsets(static_cast<float>(physSize.width()),
        static_cast<float>(physSize.height()), insetLeft, insetTop);
    applyCameraToWidget();
    updateStatus(tr("2D view reset"));
}

void RenderViewport2D::setCameraState(const Camera2D& camera)
{
    // 只恢复状态，不触发 fit / reset 之类的副作用。
    // 视口刚 attach 时物理尺寸通常还是 0（布局尚未发生），applyCameraToWidget
    // 会直接返回 —— 状态留在 m_camera 里，等 resizeEvent → updateViewMatrix 再应用。
    m_camera = camera;
    applyCameraToWidget();
}

void RenderViewport2D::zoomToFit()
{
    // 无文档或空场景时回退到默认视图
    if (!m_document || !sceneManager())
    {
        resetView();
        return;
    }

    auto bbox = sceneManager()->sceneBBox2D();
    if (!bbox.isValid())
    {
        resetView();
        return;
    }

    // 相机编排逻辑已下沉到 Camera2D::zoomToBBox
    QSizeF physSize = physicalViewportSize();
    m_camera.zoomToBBox(static_cast<float>(physSize.width()),
        static_cast<float>(physSize.height()),
        static_cast<float>(bbox.minPt.x()),
        static_cast<float>(bbox.minPt.y()),
        static_cast<float>(bbox.maxPt.x()),
        static_cast<float>(bbox.maxPt.y()));
    applyCameraToWidget();
    updateStatus(tr("2D zoom extents"));
}

void RenderViewport2D::zoomToSelection()
{
    // BBox 计算已下沉到 ViewportSelector::selectionBBox
    if (!m_selector)
    {
        updateStatus(tr("No selection service"));
        return;
    }

    auto bboxOpt = m_selector->selectionBBox();
    if (!bboxOpt)
    {
        // 没有选中图元时，重置视图（与空格键行为一致）
        zoomToFit();
        return;
    }

    // 相机编排逻辑已下沉到 Camera2D::zoomToBBox
    QSizeF physSize = physicalViewportSize();
    m_camera.zoomToBBox(static_cast<float>(physSize.width()),
        static_cast<float>(physSize.height()),
        static_cast<float>(bboxOpt->minPt.x()),
        static_cast<float>(bboxOpt->minPt.y()),
        static_cast<float>(bboxOpt->maxPt.x()),
        static_cast<float>(bboxOpt->maxPt.y()));
    applyCameraToWidget();
    updateStatus(tr("2D zoom to selection"));
}

void RenderViewport2D::zoomIn()
{
    QSizeF physSize = physicalViewportSize();
    float vpW = static_cast<float>(physSize.width());
    float vpH = static_cast<float>(physSize.height());
    if (vpW <= 0 || vpH <= 0)
    {
        return;
    }
    // 以视口中心为锚点放大
    m_camera.zoomAtCenter(1.25f, vpW, vpH);
    applyCameraToWidget();
}

void RenderViewport2D::zoomOut()
{
    QSizeF physSize = physicalViewportSize();
    float vpW = static_cast<float>(physSize.width());
    float vpH = static_cast<float>(physSize.height());
    if (vpW <= 0 || vpH <= 0)
    {
        return;
    }
    // 以视口中心为锚点缩小
    m_camera.zoomAtCenter(1.0f / 1.25f, vpW, vpH);
    applyCameraToWidget();
}

void RenderViewport2D::setPanModeEnabled(bool enabled)
{
    // 记录用户选择的基础态（选择 / 移动）；与活动工具正交，不被点击其他工具改变。
    m_rememberedPanMode = enabled;
    // 切换模式时重置捕捉光标隐藏状态，避免之前捕捉命中导致光标无法恢复
    m_snapCursorHidden = false;
    updateStatus(enabled ? tr("2D pan mode") : tr("2D select mode"));
    // 真正下发到输入路由的平移态由 applyPanToRouter 统一计算并广播。
    applyPanToRouter();
    syncCursorRole();
}

void RenderViewport2D::applyPanToRouter()
{
    if (!m_inputRouter)
    {
        return;
    }

    // 选择/移动状态与活动工具正交：移动态记忆不被其他工具改变；
    // 真正拦截输入由输入路由 panInterceptsInput()（仅选择工具下平移）决定。
    const bool prev = m_inputRouter->isPanModeEnabled();
    if (prev == m_rememberedPanMode)
    {
        // 状态未变也要按当前工具重算光标与交互（绘图工具激活时恢复绘图光标，不吃掉输入）。
        syncCursorRole();
        return;
    }
    m_inputRouter->setPanModeEnabled(m_rememberedPanMode);
    // 发出 Pan 模式变化信号，供工具栏更新图标（选择/移动态）
    emit panModeChanged(m_rememberedPanMode);
    syncCursorRole();
}

bool RenderViewport2D::isPanModeEnabled() const
{
    return m_inputRouter ? m_inputRouter->isPanModeEnabled() : false;
}

void RenderViewport2D::setDrawingEnabled(bool enabled)
{
    syncCommandStage(enabled ? tr("Waiting for first point") : tr("Idle"));
    syncStatusMode(enabled ? tr("2D draw mode") : tr("2D select mode"));
}

void RenderViewport2D::setMeasureMode(bool enabled)
{
    syncCommandStage(enabled ? tr("Waiting for first point") : tr("Idle"));
    syncStatusMode(enabled ? tr("2D measure mode") : tr("2D select mode"));
}

// ---- 选择状态广播 ----

void RenderViewport2D::syncSelectionDetails()
{
    syncSelectionToolState();
    // 通知上层：选择状态已变化（覆盖绘制后自动选中、点选/框选、撤销等所有路径）
    emit selectionChanged();
}

QPointF RenderViewport2D::mapToScene(const QPoint& screenPos) const
{
    // P5 收口: 简化坐标转换，委托给 widgetToWorld
    QPoint widgetPos = screenPos;
    if (m_renderWidget)
    {
        widgetPos = m_renderWidget->mapFromParent(screenPos);
    }
    return widgetToWorld(widgetPos);
}

QPointF RenderViewport2D::mapGlobalToScene(const QPoint& globalPos) const
{
    if (!m_renderWidget)
    {
        return QPointF();
    }
    // 全局屏幕坐标 → RenderWidget 本地坐标（设备无关像素），再反算世界坐标
    const QPoint local = m_renderWidget->mapFromGlobal(globalPos);
    return widgetToWorld(local);
}

// ---- 事件处理（委托给 ViewportInputRouter） ----

void RenderViewport2D::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this]() {
        resetView();
        updateViewMatrix();

        // 注意：此处不能调用 m_refreshCoordinator->stop()。
        // stop() 会移除 SceneManager 观察者并将 m_sceneManager 置空，
        // 导致此后导入/绘制触发的场景变更通知无法到达刷新协调器，图元不显示。
        if (!m_document && m_renderWidget && m_renderWidget->isInitialized())
        {
            // 标记场景环境为脏，由 paintGL 在下一帧统一计算提交
            m_renderWidget->markSceneEnvDirty();
        }
        else if (m_document)
        {
            if (m_refreshCoordinator)
            {
                m_refreshCoordinator->requestFullRefresh();
            }
        }
    });
}

void RenderViewport2D::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    updateViewMatrix();
}

bool RenderViewport2D::eventFilter(QObject* obj, QEvent* event)
{
    const bool handled = m_inputRouter->eventFilter(obj, event);

    // 交互状态（平移中/工具拖拽）在事件派发中变化，派发后按最新状态刷新光标
    if (obj == m_renderWidget)
    {
        switch (event->type())
        {
        case QEvent::Enter:
        case QEvent::Leave:
        case QEvent::MouseMove:
        case QEvent::MouseButtonPress:
        case QEvent::MouseButtonRelease:
        case QEvent::Wheel:
            syncCursorRole();
            break;
        default:
            break;
        }
    }

    return handled;
}

void RenderViewport2D::mousePressEvent(QMouseEvent* event)
{
    if (m_inputRouter)
    {
        m_inputRouter->handleMousePress(event);
    }
}

void RenderViewport2D::mouseMoveEvent(QMouseEvent* event)
{
    if (m_inputRouter)
    {
        m_inputRouter->handleMouseMove(event);
    }
}

void RenderViewport2D::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_inputRouter)
    {
        m_inputRouter->handleMouseRelease(event);
    }
}

void RenderViewport2D::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (m_inputRouter)
    {
        m_inputRouter->handleMouseDoubleClick(event);
    }
}

void RenderViewport2D::wheelEvent(QWheelEvent* event)
{
    if (m_inputRouter)
    {
        m_inputRouter->handleWheel(event);
    }
    updateViewMatrix();
}

void RenderViewport2D::keyPressEvent(QKeyEvent* event)
{
    if (m_inputRouter)
    {
        m_inputRouter->handleKeyPress(event);
    }
}

void RenderViewport2D::contextMenuEvent(QContextMenuEvent* event)
{
    // 右键在绘图工具激活时语义 = Esc（取消当前图元/退出工具，由 ViewportInputRouter
    // 在 MousePress 中消费）。RenderWidget 是原生窗口：其 ContextMenu 事件被路由的
    // 事件过滤器吞掉后，NSEvent 仍沿 NSView 响应链落到本控件（同 RenderWidget3D
    // 构造注释所述平台差异），两条路径互相独立 —— 若不在这里联动拦截，取消绘图的
    // 右键会额外弹出菜单，其 Cut 首项会吃掉用户下一次本想继续绘图/拾取的点击，
    // 表现为「图形莫名消失」。键盘 Menu 键不受影响（reason 非 Mouse，直接放行）。
    if (m_inputRouter && event && event->reason() == QContextMenuEvent::Mouse &&
        m_inputRouter->consumeContextMenuSuppression())
    {
        event->accept();
        return;
    }
    emit contextMenuRequested(event);
}

// ---- 内部方法 ----

QSizeF RenderViewport2D::physicalViewportSize() const
{
    // 委托给 ViewportInputRouter，消除重复实现
    return m_inputRouter ? m_inputRouter->physicalViewportSize() : QSizeF(0, 0);
}

QPointF RenderViewport2D::widgetToWorld(QPoint widgetLocalPos) const
{
    // 委托给 ViewportInputRouter，消除重复实现
    return m_inputRouter ? m_inputRouter->widgetToWorld(widgetLocalPos) : QPointF();
}

QPointF RenderViewport2D::pasteAnchorWorld() const
{
    // 优先使用最近记录的鼠标世界坐标（鼠标在视口内移动过），保证粘贴跟随鼠标；
    // 否则回退到当前光标位置（若在视口内），最后回退到视口中心。
    if (m_inputRouter && m_inputRouter->hasCursorPos())
    {
        return m_inputRouter->lastCursorWorldPos();
    }

    const QPoint cursorLocal = mapFromGlobal(QCursor::pos());
    const QRect viewRect = rect();
    const QPoint anchorPx = viewRect.contains(cursorLocal) ? cursorLocal : viewRect.center();
    return widgetToWorld(anchorPx);
}

QPointF RenderViewport2D::viewportCenterWorld() const
{
    const QRect viewRect = rect();
    const QPoint centerPx = viewRect.center();
    return widgetToWorld(centerPx);
}

void RenderViewport2D::updateViewMatrix()
{
    applyCameraToWidget();
}

void RenderViewport2D::applyCameraToWidget()
{
    if (!m_renderWidget)
    {
        return;
    }

    QSizeF physSize = physicalViewportSize();
    float vpW = static_cast<float>(physSize.width());
    float vpH = static_cast<float>(physSize.height());

    if (vpW <= 0 || vpH <= 0)
    {
        return;
    }

    // Camera2D 直接返回 Mat3f，视口只负责提交给渲染控件
    Render::Mat3f mat = m_camera.viewMatrix(vpW, vpH);
    m_renderWidget->setViewMatrix(mat);

    // 视图矩阵变化后标记场景环境为脏，由 paintGL 统一重算
    if (m_renderWidget->isInitialized())
    {
        m_renderWidget->markSceneEnvDirty();
    }

    // 选中轮廓的离散密度按像素给定，缩放跨过一定倍数后必须重建。
    // 只按倍数判定、不是每次相机变化都重建：平移与微小缩放不改变屏幕上的边长量级，
    // 而重建要把整个选中集重新离散一遍 —— 选中上万个图元时那是逐帧都做不起的。
    const float scale = m_renderWidget->pixelToWorldScale();
    if (scale > 0.0f)
    {
        constexpr float kRebuildRatio = 1.5f;
        const bool crossed = m_outlineScaleAtBuild <= 0.0f || scale > m_outlineScaleAtBuild * kRebuildRatio ||
            scale * kRebuildRatio < m_outlineScaleAtBuild;
        if (crossed)
        {
            m_outlineScaleAtBuild = scale;
            syncSelectionToolState();
        }
    }

    // 曲线 LOD：相机每次变化都交给协调器判断「是否该重新收集」—— 它内部按
    // 「缩放滞后（放大 1.3 倍升级 / 缩小 2 倍降级，中间留死区）+ 可视区域是否越出
    // 上次收集范围」判定，不需要重建时只做几次比较就返回。
    // 收集范围只有可视区域（含余量），所以「平移」也必须参与判定：否则搬进画面的
    // 图元会一直停在旧精度。判定状态（缩放基准、已收集矩形）都在协调器里统一维护。
    if (m_refreshCoordinator)
    {
        // 视口移出上次全量上传覆盖的范围时，新进入视野的非曲线图元需要
        // 重新全量装配；范围内只推进曲线 LOD。
        m_refreshCoordinator->requestViewportRefresh();
    }
}

// ---- 刷新策略委托（→ SceneRefreshCoordinator） ----

void RenderViewport2D::requestRepaint()
{
    // 纯视觉刷新
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->requestRepaint();
    }
}

void RenderViewport2D::requestLightRefresh()
{
    // 增量刷新
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->requestLightRefresh();
    }
}

void RenderViewport2D::requestFullRefresh()
{
    // 全量刷新
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->requestFullRefresh();
    }
}

void RenderViewport2D::applyLayerVisibilityChanged(int layerId, bool visible)
{
    if (m_refreshCoordinator)
    {
        m_refreshCoordinator->applyLayerVisibilityChanged(layerId, visible);
    }
}

// onSceneChanged / onSelectionChanged 统一由 SceneRefreshCoordinator（IObserver）处理
// 视口不直接实现 IObserver，通过 selectionChanged 信号同步工具状态

void RenderViewport2D::updateStatus(const QString& text)
{
    syncStatusMode(text);
}