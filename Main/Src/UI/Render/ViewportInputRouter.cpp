/**
 * @file ViewportInputRouter.cpp
 * @brief 2D 视口输入路由实现 — 事件分发、平移、键盘处理
 *
 * P5 大文件收口 (2026-07-30)
 */
#include "ViewportInputRouter.h"
#include "RenderWidget.h"
#include "UI/Render/Camera2D.h"
#include "ViewportNavigation2D.h"
#include "SceneRefreshCoordinator.h"
#include "UI/Services/ISelectionService.h"
#include "SceneDocument2D.h"

#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"

#include "UI2D/DrawTools/ToolManager.h"
#include "UI2D/DrawTools/ITool.h"

#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QInputMethodEvent>
#include <QContextMenuEvent>
#include <QNativeGestureEvent>
#include <QVariant>
#include <QRectF>
#include <QApplication>
#include <QElapsedTimer>
#include <cmath>
#include "Log/AprLogger.h"

// ---- ViewportInputRouter 实现 ----

ViewportInputRouter::ViewportInputRouter(QObject* parent)
    : QObject(parent)
{
}

ViewportInputRouter::~ViewportInputRouter() = default;

// ---- 依赖注入 ----

void ViewportInputRouter::setRenderWidget(RenderWidget* widget)
{
    m_renderWidget = widget;
    m_navigation.setRenderWidget(widget);

    // 注入输入法查询处理器：RenderWidget 的 inputMethodQuery 委托至此
    // 覆盖 Windows/IM、macOS/NSTextInputClient、Linux/IBus-Fcitx 需要的全部查询
    if (widget)
    {
        widget->setInputMethodQueryHandler([this](Qt::InputMethodQuery query) -> QVariant {
            switch (query)
            {
            case Qt::ImEnabled:
                return true;
            case Qt::ImCursorRectangle:
                return inputMethodCursorRect();
            case Qt::ImFont:
                if (m_toolManager && m_toolManager->getActiveTool())
                {
                    const QFont f = m_toolManager->getActiveTool()->inputMethodFont();
                    if (!f.family().isEmpty())
                    {
                        return f;
                    }
                }
                return QVariant();
            case Qt::ImSurroundingText:
                if (m_toolManager && m_toolManager->getActiveTool())
                {
                    return m_toolManager->getActiveTool()->inputMethodSurroundingText();
                }
                return QVariant();
            case Qt::ImCursorPosition:
                if (m_toolManager && m_toolManager->getActiveTool())
                {
                    const int pos = m_toolManager->getActiveTool()->inputMethodCursorPos();
                    if (pos >= 0)
                    {
                        return pos;
                    }
                }
                return QVariant();
            case Qt::ImAnchorPosition:
                if (m_toolManager && m_toolManager->getActiveTool())
                {
                    const int pos = m_toolManager->getActiveTool()->inputMethodAnchorPos();
                    if (pos >= 0)
                    {
                        return pos;
                    }
                }
                return QVariant();
            default:
                return QVariant();
            }
        });

        // 注入输入法事件处理器：中文组字/上屏事件从 RenderWidget 转发至活动工具。
        // 这是 IME 生效的关键链路（不覆写 inputMethodEvent 则事件被 Qt 丢弃）。
        widget->setInputMethodEventHandler([this](QInputMethodEvent* event) -> bool {
            return handleInputMethodEvent(event);
        });
    }
}

void ViewportInputRouter::setCamera(Camera2D* camera)
{
    m_camera = camera;
    m_navigation.setCamera(camera);
}

void ViewportInputRouter::setToolManager(ToolManager* tm)
{
    m_toolManager = tm;
}

void ViewportInputRouter::setSelectionService(ISelectionService* service)
{
    m_selectionService = service;
}

void ViewportInputRouter::setOperationBus(OperationBus* bus)
{
    m_operationBus = bus;
}

void ViewportInputRouter::setDocument(SceneDocument2D* document)
{
    m_document = document;
}

void ViewportInputRouter::setRefreshCoordinator(SceneRefreshCoordinator* coordinator)
{
    m_refreshCoordinator = coordinator;
}

void ViewportInputRouter::setPositionCallback(std::function<void(double, double)> callback)
{
    m_positionCallback = std::move(callback);
}

void ViewportInputRouter::setStatusCallback(std::function<void(const QString&)> callback)
{
    m_statusCallback = std::move(callback);
}

void ViewportInputRouter::setSnapPositionCallback(std::function<QPointF(const QPointF&)> callback)
{
    m_snapPositionCallback = std::move(callback);
}

void ViewportInputRouter::setZoomToSelectionCallback(std::function<void()> callback)
{
    m_zoomToSelectionCallback = std::move(callback);
}

void ViewportInputRouter::setPanModeExitCallback(std::function<void()> callback)
{
    m_panModeExitCallback = std::move(callback);
}

bool ViewportInputRouter::panInterceptsInput() const
{
    if (!m_panModeEnabled)
    {
        return false;
    }
    // 仅在选择工具下平移才拦截输入；绘图工具激活时保留平移态但不阻断绘制，
    // 平移态由绘图按钮/Esc 之外的途径改变，切回选择工具时仍维持原来的选择/移动状态。
    const QString activeTool = m_toolManager ? m_toolManager->getActiveToolName() : QString();
    return activeTool.isEmpty() || activeTool == QStringLiteral("SelectTool");
}

void ViewportInputRouter::setCameraChangedCallback(std::function<void()> callback)
{
    m_navigation.setCameraChangedCallback(std::move(callback));
}

// ---- 事件过滤器 ----

bool ViewportInputRouter::eventFilter(QObject* obj, QEvent* event)
{
    if (obj != m_renderWidget || !m_renderWidget)
    {
        return QObject::eventFilter(obj, event);
    }

    switch (event->type())
    {
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseButtonPress:
    case QEvent::MouseMove:
    case QEvent::MouseButtonRelease:
    {
        // RenderWidget 的事件已经处于自身坐标系，直接按视口本地坐标处理即可
        switch (event->type())
        {
        case QEvent::MouseButtonDblClick:
            handleMouseDoubleClick(static_cast<QMouseEvent*>(event));
            break;
        case QEvent::MouseButtonPress:
            handleMousePress(static_cast<QMouseEvent*>(event));
            // 鼠标按下时把键盘焦点交给渲染控件：QOpenGLWidget 不会自动获得键盘焦点，
            // 否则 Delete/Esc/Ctrl+A 等按键事件无法送达，导致选择图形后无法用删除键删除。
            // 若焦点已位于渲染控件内部的文本编辑浮层等子控件，则不夺取，避免打断输入。
            if (m_renderWidget)
            {
                QWidget* fw = QApplication::focusWidget();
                if (fw == nullptr || !m_renderWidget->isAncestorOf(fw))
                {
                    m_renderWidget->setFocus(Qt::MouseFocusReason);
                }
            }
            break;
        case QEvent::MouseMove:
            handleMouseMove(static_cast<QMouseEvent*>(event));
            break;
        case QEvent::MouseButtonRelease:
            handleMouseRelease(static_cast<QMouseEvent*>(event));
            break;
        default:
            break;
        }
        return true;
    }
    case QEvent::Wheel:
    {
        auto* we = static_cast<QWheelEvent*>(event);
        handleWheel(we);
        return true;
    }
    case QEvent::NativeGesture:
    {
        // macOS 触控板捏合以 NativeGesture 形式送达（非 Ctrl+Wheel），跨平台统一在此转缩放。
        auto* ge = static_cast<QNativeGestureEvent*>(event);
        handleNativeGesture(ge);
        return true;
    }
    case QEvent::KeyPress:
    {
        auto* ke = static_cast<QKeyEvent*>(event);
        handleKeyPress(ke);
        return true;
    }
    case QEvent::KeyRelease:
    {
        auto* ke = static_cast<QKeyEvent*>(event);
        handleKeyRelease(ke);
        return true;
    }
    case QEvent::InputMethod:
    {
        auto* ime = static_cast<QInputMethodEvent*>(event);
        // 输入法事件：活动工具消费则拦截，否则忽略交由系统默认（无效果）
        return handleInputMethodEvent(ime);
    }
    case QEvent::ContextMenu:
    {
        auto* ce = static_cast<QContextMenuEvent*>(event);
        handleContextMenu(ce);
        return true;
    }
    default:
        break;
    }

    return QObject::eventFilter(obj, event);
}

// ---- 事件处理器 ----

void ViewportInputRouter::handleMousePress(QMouseEvent* event)
{
    QPointF worldPos;
    QPoint widgetPos;
    QPoint physWidgetPos;
    if (!mouseEventToWorld(event, worldPos, widgetPos, physWidgetPos))
    {
        return;
    }

    if (handlePanMousePress(physWidgetPos, event))
    {
        return;
    }

    if (dispatchMousePressToInput(worldPos, event))
    {
        return;
    }

    event->ignore();
}

void ViewportInputRouter::handleMouseMove(QMouseEvent* event)
{
    QPointF worldPos;
    QPoint widgetPos;
    QPoint physWidgetPos;
    if (!mouseEventToWorld(event, worldPos, widgetPos, physWidgetPos))
    {
        return;
    }

    // 记录最近鼠标世界坐标，供粘贴等操作作为锚点（即使之后鼠标移出视口）
    m_lastCursorWorldPos = worldPos;
    m_hasCursorPos = true;

    if (m_positionCallback)
    {
        m_positionCallback(worldPos.x(), worldPos.y());
    }

    // 空格按住时：任意鼠标/触控板单指移动即进入临时平移（无需按下按键）。
    // 触控板单指移动是纯移动事件（无按键），与 AutoCAD "按住空格拖动" 手感一致。
    if (m_spaceHeld && !m_panning)
    {
        m_panning = true;
        m_spacePanned = true;
        m_navigation.beginPan(physWidgetPos);
    }

    if (handlePanMouseMove(physWidgetPos, event))
    {
        return;
    }

    if (dispatchMouseMoveToInput(worldPos, event))
    {
        return;
    }

    event->ignore();
}

void ViewportInputRouter::handleMouseRelease(QMouseEvent* event)
{
    QPointF worldPos;
    QPoint widgetPos;
    QPoint physWidgetPos;
    if (!mouseEventToWorld(event, worldPos, widgetPos, physWidgetPos))
    {
        return;
    }

    if (handlePanMouseRelease(event))
    {
        return;
    }

    if (dispatchMouseReleaseToInput(worldPos, event))
    {
        return;
    }

    event->ignore();
}

void ViewportInputRouter::handleMouseDoubleClick(QMouseEvent* event)
{
    if (!m_renderWidget || !event)
    {
        return;
    }

    QPointF worldPos;
    if (!tryWidgetToWorld(event->pos().toPointF(), worldPos))
    {
        return;
    }

    if (event->button() == Qt::LeftButton)
    {
        if (m_toolManager && m_toolManager->getActiveTool())
        {
            m_toolManager->getActiveTool()->onMouseDoubleClick(applySnap(worldPos), event);
            event->accept();
            return;
        }
    }

    event->ignore();
}

void ViewportInputRouter::handleWheel(QWheelEvent* event)
{
    if (!m_renderWidget || !m_camera || !event)
    {
        return;
    }

    // 先给活动工具：参数类工具用 Ctrl+滚轮 调自己的绘图参数（多边形边数、
    // NURBS 权重…），工具自己判断修饰键，消费了就不再走导航。
    //
    // 不能反过来（先导航后工具）：classifyWheel 对「无滚动阶段」的鼠标滚轮
    // 一律判缩放且不看修饰键，所以只要导航先手，Ctrl+滚轮 永远变成缩放，
    // 工具的 onWheel 一次都不会被调到 —— 「Ctrl+滚轮 改边数」就是这么失效的。
    if (m_toolManager)
    {
        if (auto* tool = m_toolManager->getActiveTool())
        {
            const QPointF worldPos = widgetToWorld(event->position());
            if (tool->onWheel(worldPos, event))
            {
                event->accept();
                return;
            }
        }
    }

    // 共享导航控制器统一处理滚轮/触控板手势 → 相机变化
    m_navigation.handleWheel(event);
    event->accept();
}

// 跨平台滚轮/触控板手势分类：
//  - 无滚动阶段（普通鼠标滚轮，macOS 上鼠标滚轮也带像素增量）→ 一律缩放，
//    不改变既有鼠标操作（无论是否带 Ctrl/Shift）
//  - 触控板（带滚动阶段 ScrollBegin/ScrollUpdate/ScrollMomentum/ScrollEnd）：
//      * Ctrl = 捏合缩放
//      * Shift = 水平平移
//      * 其余 = 平移（双指拖动）
ViewportInputRouter::WheelGestureType ViewportInputRouter::classifyWheel(
    const QPoint& angleDelta, const QPointF& pixelDelta, Qt::KeyboardModifiers modifiers, Qt::ScrollPhase phase)
{
    // 转发到共享导航控制器的唯一实现（枚举值一一对应）
    return static_cast<WheelGestureType>(ViewportNavigation2D::classifyWheel(angleDelta, pixelDelta, modifiers, phase));
}

void ViewportInputRouter::handleNativeGesture(QNativeGestureEvent* event)
{
    if (!m_renderWidget || !m_camera || !event)
    {
        return;
    }

    // 共享导航控制器统一处理 macOS 触控板捏合缩放
    m_navigation.handleNativeGesture(event);
    event->accept();
}

void ViewportInputRouter::handleKeyPress(QKeyEvent* event)
{
    if (!event)
    {
        return;
    }

    // 空格：绘图态 / 文字编辑态 = 交给工具，空闲态 = 导航（按住拖动临时平移 /
    // 单独按释放 = 单击重置视图，双击500ms内缩放到选中图元）。
    //
    // 绘制中必须立即派发给工具，不能进「临时平移」态：mouseMove 里
    // 「空格按住 + 任意移动」就会置 m_spacePanned=true（触控板单指移动也算），
    // 手放在鼠标上按空格几乎必然产生一次移动事件，于是释放时的确认被判成导航
    // 而丢掉 —— 表现就是「绘制中按空格没反应」。
    //
    // 文字编辑态同理，而且更严重：即使侥幸走到释放分支，那里合成的按下事件
    // 不带 text()，TextEditTool 的可打印字符分支拿不到 " "，敲空格永远插不进去。
    if (event->key() == Qt::Key_Space)
    {
        if (event->isAutoRepeat())
        {
            event->accept();
            return;
        }

        ITool* active = m_toolManager ? m_toolManager->getActiveTool() : nullptr;
        const bool toolOwnsSpace = active && (active->isDrawingActive() || active->isTextInputActive());
        if (toolOwnsSpace)
        {
            if (handleKeyPressDispatch(event))
            {
                return;
            }
            event->accept();
            return;
        }

        m_spaceHeld = true;
        m_spacePanned = false;
        event->accept();
        return;
    }

    if (handleKeyPressDispatch(event))
    {
        return;
    }

    event->ignore();
}

void ViewportInputRouter::handleKeyRelease(QKeyEvent* event)
{
    if (!event)
    {
        return;
    }

    // 处理空格键
    if (event->key() == Qt::Key_Space)
    {
        const bool wasHeld = m_spaceHeld;
        const bool wasSpacePanned = m_spacePanned;  // 记住移动状态
        m_spaceHeld = false;

        // 空格键释放时，强制结束临时平移状态
        if (m_panning)
        {
            m_panning = false;
            m_spacePanned = false;
            m_navigation.endPan();
        }

        // 检查是否是双击空格（500ms内）缩放到选中图元
        if (wasHeld && !wasSpacePanned)
        {
            // 双击空格检测
            if (m_spaceTapTimer.isValid() && m_spaceTapTimer.elapsed() < kDoubleSpaceInterval)
            {
                // 双击空格 → 缩放到选中图元
                if (m_zoomToSelectionCallback)
                {
                    m_zoomToSelectionCallback();
                }
                m_spaceTapTimer.invalidate();
                event->accept();
                return;
            }
            // 第一次单击空格 → 记录时间并触发重置视图
            m_spaceTapTimer.start();

            // 触发原有确认/重置语义
            QKeyEvent spacePress(QEvent::KeyPress, Qt::Key_Space, event->modifiers());
            if (handleKeyPressDispatch(&spacePress))
            {
                event->accept();
                return;
            }
        }

        event->accept();
        return;
    }
}

// ---- 输入法（IME） ----

bool ViewportInputRouter::handleInputMethodEvent(QInputMethodEvent* event)
{
    if (!m_toolManager)
    {
        return false;
    }
    auto* tool = m_toolManager->getActiveTool();
    if (!tool)
    {
        return false;
    }
    const bool consumed = tool->onInputMethodEvent(event);
    if (consumed)
    {
        APR_DEBUG("[ViewportInputRouter] IME event consumed by active tool");
    }
    return consumed;
}

QRectF ViewportInputRouter::inputMethodCursorRect() const
{
    if (!m_toolManager)
    {
        return QRectF();
    }
    auto* tool = m_toolManager->getActiveTool();
    if (!tool)
    {
        return QRectF();
    }
    const QRectF worldRect = tool->caretWorldRect();
    if (worldRect.isEmpty() || !m_camera || !m_renderWidget)
    {
        return QRectF();
    }

    const float vpW = physicalViewportSize().width();
    const float vpH = physicalViewportSize().height();
    if (vpW <= 0 || vpH <= 0)
    {
        return QRectF();
    }

    // 世界坐标 → NDC（相机视图矩阵）→ 逻辑像素（Widget 本地坐标）
    const Render::Mat3f vm = m_camera->viewMatrix(vpW, vpH);
    const float lw = static_cast<float>(m_renderWidget->width());
    const float lh = static_cast<float>(m_renderWidget->height());
    const auto toScreen = [&vm, lw, lh](const QPointF& w) -> QPointF {
        const float ndcX =
            vm.at(0, 0) * static_cast<float>(w.x()) + vm.at(0, 1) * static_cast<float>(w.y()) + vm.at(0, 2);
        const float ndcY =
            vm.at(1, 0) * static_cast<float>(w.x()) + vm.at(1, 1) * static_cast<float>(w.y()) + vm.at(1, 2);
        return QPointF((ndcX * 0.5f + 0.5f) * lw, (1.0f - (ndcY * 0.5f + 0.5f)) * lh);
    };

    const QPointF tl = toScreen(worldRect.topLeft());
    const QPointF br = toScreen(worldRect.bottomRight());
    return QRectF(tl, br).normalized();
}

void ViewportInputRouter::handleContextMenu(QContextMenuEvent* event)
{
    // 交互分发器的 begin/submit/cancel 当前无生产调用方，hasActiveCommand() 恒 false。
    // 取消语义已在各工具层 (SelectionTool/DrawTools) 的 onMousePress/onMouseMove 中实现。
    // 注：RenderWidget 是原生窗口，本过滤器吞掉其 ContextMenu 后，NSEvent 仍会沿
    // NSView 响应链落到父控件 RenderViewport2D::contextMenuEvent —— 菜单实际由那条
    // 路径弹出，是否抑制由 consumeContextMenuSuppression() 联动裁决。
    event->ignore();
}

bool ViewportInputRouter::consumeContextMenuSuppression()
{
    const bool suppressedByPress = m_contextMenuSuppressed;
    m_contextMenuSuppressed = false;
    if (suppressedByPress)
    {
        return true;
    }

    // 兜底：若 contextMenuEvent 先于本次右键的 MousePress 到达（平台时序差异），
    // 闩锁尚未置上；此时活动工具仍是绘图工具（非选择工具）时，右键语义同样是
    // 取消/退出，不弹菜单。调用方仅对 reason()==QContextMenuEvent::Mouse 的事件
    // 进入本函数——键盘 Menu 键的语义是「为当前选中弹菜单」，与工具态无关，直接放行。
    if (m_toolManager)
    {
        const QString activeTool = m_toolManager->getActiveToolName();
        if (!activeTool.isEmpty() && activeTool != QStringLiteral("SelectTool"))
        {
            return true;
        }
    }
    return false;
}

// ---- 坐标转换 ----

QSizeF ViewportInputRouter::physicalViewportSize() const
{
    return m_navigation.physicalViewportSize();
}

QPointF ViewportInputRouter::widgetToWorld(QPointF widgetLocalPos) const
{
    QPointF worldPos;
    tryWidgetToWorld(widgetLocalPos, worldPos);
    return worldPos;
}

bool ViewportInputRouter::tryWidgetToWorld(QPointF widgetLocalPos, QPointF& worldPos) const
{
    if (!m_renderWidget || !m_camera)
    {
        return false;
    }
    return m_navigation.tryWidgetToWorld(widgetLocalPos, worldPos);
}

bool ViewportInputRouter::mouseEventToWorld(
    QMouseEvent* event, QPointF& worldPos, QPoint& widgetPos, QPoint& physWidgetPos) const
{
    if (!m_renderWidget || !m_camera || !event)
    {
        return false;
    }

    widgetPos = event->pos();
    // 一次换算：event->position() 是浮点逻辑像素，乘 DPR 后只截断一次。
    // 旧写法先 int(widgetPos) 再乘 DPR，HiDPI 下最多偏 1 物理像素。
    const QPointF physF = event->position() * m_renderWidget->devicePixelRatio();
    physWidgetPos = QPoint(static_cast<int>(physF.x()), static_cast<int>(physF.y()));
    // (0,0) 是合法世界坐标（例如把原点平移到光标下），不能用 isNull() 当失败。
    return m_navigation.tryPhysicalToWorld(physWidgetPos, worldPos);
}

// ---- 鼠标事件分发 ----

bool ViewportInputRouter::dispatchToActiveTool(
    const QPointF& worldPos, QMouseEvent* event, bool (ITool::*handler)(const QPointF&, QMouseEvent*))
{
    if (!m_toolManager)
    {
        return false;
    }

    auto* tool = m_toolManager->getActiveTool();
    if (!tool)
    {
        return false;
    }

    (tool->*handler)(applySnap(worldPos), event);
    event->accept();
    return true;
}

// 对世界坐标统一应用吸附（图元/网格/起点）。无回调或未命中时返回原坐标。
QPointF ViewportInputRouter::applySnap(const QPointF& worldPos) const
{
    if (!m_snapPositionCallback)
    {
        return worldPos;
    }
    return m_snapPositionCallback(worldPos);
}

bool ViewportInputRouter::dispatchMousePressToInput(const QPointF& worldPos, QMouseEvent* event)
{
    // 右键：取消当前图元（绘制态）或退出工具（空闲态），与 ESC 语义一致
    if (event->button() == Qt::RightButton)
    {
        return dispatchRightButtonPressToInput(worldPos, event);
    }

    // 平移态只在选择工具下拦截输入；panInterceptsInput() 已由 handlePanMousePress 先消费平移。
    // 绘图工具激活时保留平移态但仍放行绘制输入，平移态在切回选择工具后仍然有效。
    if (event->button() != Qt::LeftButton)
    {
        return false;
    }

    // 交互分发器的 begin/submit/cancel 当前无生产调用方，hasActiveCommand() 恒 false。
    // 直接分发给活动工具。

    if (dispatchToActiveTool(worldPos, event, &ITool::onMousePress))
    {
        return true;
    }

    // 没有兜底分支：SelectTool 常驻激活，dispatchToActiveTool 一定消费左键按下，
    // 点选/框选全部在工具层完成，视口层不再做第二套拾取。
    return false;
}

// 右键分发：绘制态交给活动工具取消当前图元；空闲态退出工具并切回选择工具（与 ESC 一致）。
// 文档约定（绘图交互 §4.4/§5.5）：右键 = Esc；双击/空格/Enter = 确认；Backspace = 回退。
bool ViewportInputRouter::dispatchRightButtonPressToInput(const QPointF& worldPos, QMouseEvent* event)
{
    // 闩锁按本次按下重算：上一次右键若未被 contextMenuEvent 消费（时序/平台差异），
    // 不允许残留到下一次右键误抑菜单。
    m_contextMenuSuppressed = false;

    if (m_panModeEnabled)
    {
        return false;
    }

    // 交互分发器的 begin/submit/cancel 当前无生产调用方，hasActiveCommand() 恒 false。
    // 绘制态取消已在各工具 onMousePress/onMouseMove 中实现。

    if (m_toolManager)
    {
        auto* tool = m_toolManager->getActiveTool();
        if (tool)
        {
            // 绘制态：BaseTool::onMousePress 处理右键取消当前图元，返回 true 表示已消费
            if (tool->onMousePress(worldPos, event))
            {
                m_contextMenuSuppressed = true;
                event->accept();
                return true;
            }

            // 空闲态：与 ESC 一致，退出当前绘图工具并切回选择工具
            const QString activeTool = m_toolManager->getActiveToolName();
            if (!activeTool.isEmpty() && activeTool != QStringLiteral("SelectTool"))
            {
                m_toolManager->cancelCurrentTool();
                if (m_operationBus)
                {
                    m_operationBus->run(OperationId::Tool_Select, {}, OperationSource::ContextMenu);
                }
                m_contextMenuSuppressed = true;
                event->accept();
                return true;
            }
        }
    }

    // SelectTool 空闲态右键：不消费，保留给右键菜单/后续处理
    return false;
}

bool ViewportInputRouter::dispatchMouseMoveToInput(const QPointF& worldPos, QMouseEvent* event)
{
    // 交互分发器的 begin/submit/cancel 当前无生产调用方，hasActiveCommand() 恒 false。
    // 直接分发给活动工具。

    return dispatchToActiveTool(worldPos, event, &ITool::onMouseMove);
}

bool ViewportInputRouter::dispatchMouseReleaseToInput(const QPointF& worldPos, QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton)
    {
        return false;
    }

    // 交互分发器的 begin/submit/cancel 当前无生产调用方，hasActiveCommand() 恒 false。
    // 直接分发给活动工具。

    if (dispatchToActiveTool(worldPos, event, &ITool::onMouseRelease))
    {
        return true;
    }

    // 同 dispatchMousePressToInput：释放也没有视口层兜底，全部由活动工具消费。
    return false;
}

// ---- 平移处理 ----

bool ViewportInputRouter::handlePanMousePress(const QPoint& physWidgetPos, QMouseEvent* event)
{
    const bool middle = event->button() == Qt::MiddleButton;
    const bool panMode = event->button() == Qt::LeftButton && panInterceptsInput();
    // 按住空格 + 左键/单指拖动 = 临时平移
    const bool spacePan = event->button() == Qt::LeftButton && m_spaceHeld;
    if (middle || panMode || spacePan)
    {
        m_panning = true;
        if (spacePan)
        {
            m_spacePanned = true;
        }
        m_navigation.beginPan(physWidgetPos);
        event->accept();
        return true;
    }
    return false;
}

bool ViewportInputRouter::handlePanMouseMove(const QPoint& physWidgetPos, QMouseEvent* event)
{
    if (!m_panning || !m_camera)
    {
        return false;
    }

    // 共享导航控制器统一换算并触发相机变化回调
    m_navigation.updatePan(physWidgetPos);
    event->accept();
    return true;
}

bool ViewportInputRouter::handlePanMouseRelease(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton || (event->button() == Qt::LeftButton && m_panning))
    {
        m_panning = false;
        m_navigation.endPan();
        event->accept();
        return true;
    }
    return false;
}

// ---- 键盘事件分发 ----

bool ViewportInputRouter::handleToolKeyPress(QKeyEvent* event)
{
    if (!m_toolManager)
    {
        return false;
    }

    auto* tool = m_toolManager->getActiveTool();
    if (!tool)
    {
        return false;
    }

    if (tool->onKeyPress(event))
    {
        event->accept();
        return true;
    }
    return false;
}

bool ViewportInputRouter::handleKeyPressDispatch(QKeyEvent* event)
{
    // ESC 统一走 handleEscapeRequest，不让活动工具先把 ESC 吃掉。
    // 否则 SelectTool 会先清选择并消费，平移态无法退出、绘图工具无法退回原始选择/移动状态。
    if (event->key() == Qt::Key_Escape)
    {
        // 先做统一的 ESC 语义（取消当前绘制 → 退回选择工具 → 退出平移）。
        if (handleEscapeKeyPress(event))
        {
            return true;
        }
        // 本层未消费时，再交给活动工具处理其余 ESC 行为（如清空选择）。
        if (handleToolKeyPress(event))
        {
            return true;
        }
        return false;
    }

    if (handleToolKeyPress(event))
    {
        return true;
    }

    // Delete / Backspace 统一由工作台的窗口级 QShortcut（Qt::ApplicationShortcut）
    // 经 OperationBus 跑 Edit_Delete，按键在送达视口 widget 之前就被消费。
    // 与 3D 侧同一套约定（见 Workbench3D::setup3DDeleteShortcuts）：
    // 删除只允许有一条通路，多留一条就等于多一套选中集/锁定判定和一次重复删除的隐患。
    //
    // 绘图态「Delete = 回退上一个落点」也因此不能指望这条键盘路：那条语义由
    // handleStepBackRequest() 提供，同样由工作台的快捷键回调优先问一次视口。

    return handleEscapeKeyPress(event);
}

bool ViewportInputRouter::handleEscapeKeyPress(QKeyEvent* event)
{
    if (event->key() != Qt::Key_Escape)
    {
        return false;
    }

    if (!handleEscapeRequest())
    {
        return false;
    }

    event->accept();
    return true;
}

bool ViewportInputRouter::handleEscapeRequest()
{
    if (!m_toolManager)
    {
        return false;
    }

    ITool* tool = m_toolManager->getActiveTool();
    const QString activeTool = m_toolManager->getActiveToolName();

    // 一级：绘制中 —— 只丢弃当前正在构造的图元，**留在当前绘图工具**，
    // 用户可以接着画下一个，不必回工具栏重新点一次。
    if (tool && tool->isDrawingActive())
    {
        tool->cancel();
        return true;
    }

    // 二级：绘图工具空闲 —— 退回选择工具。
    // 走 OperationBus：UI 入口 → Tool_Select → 视口激活选择工具
    // → activeToolChanged → 工具栏高亮同步（不要在这里直接 setActiveTool，
    // 否则左侧按钮的勾选态没人回写）。
    if (!activeTool.isEmpty() && activeTool != QStringLiteral("SelectTool"))
    {
        if (m_operationBus)
        {
            m_operationBus->run(OperationId::Tool_Select, {}, OperationSource::Keyboard);
        }
        return true;
    }

    // 三级：已在选择工具。
    // 选择/移动复合状态：若当前处于平移态（Pan），ESC 切回选择态，
    // 不再交给上层清空选择。平移态本身不改变已记忆的选择/移动状态来源，
    // 仅由本层在 ESC 时退出平移。绘图工具激活时由二级先退回选择工具，
    // 平移态随后单独 ESC 退出，与需求“平移按 ESC 切换至选择”一致。
    if (m_panModeEnabled)
    {
        if (m_panModeExitCallback)
        {
            m_panModeExitCallback();
        }
        else
        {
            m_panModeEnabled = false;
        }
        return true;
    }

    // 已在选择工具且非平移态 —— 本层不消费，交给上层清空选择。
    return false;
}

bool ViewportInputRouter::handleStepBackRequest()
{
    if (!m_toolManager)
    {
        return false;
    }

    ITool* tool = m_toolManager->getActiveTool();
    if (!tool || !tool->isDrawingActive())
    {
        return false;
    }

    // 绘制中的 Delete / Backspace 是「撤销上一个落点」，不是「删除选中图元」，
    // 也不是主 Undo 栈：样条 / NURBS / 多段线这类多次输入的图元，点错一个点
    // 不该被迫整条重画，更不该把之前提交的图元退掉。
    return tool->stepBackDrawing();
}

bool ViewportInputRouter::handleTextDeleteRequest(bool forward)
{
    if (!m_toolManager)
    {
        return false;
    }

    ITool* tool = m_toolManager->getActiveTool();
    if (!tool)
    {
        return false;
    }

    // 编辑态判据由工具自己给（TextEditTool::deleteTextAtCursor 内部查 m_editing），
    // 路由层不认识具体工具类型 —— 与 isDrawingActive / stepBackDrawing 同一套约定。
    return tool->deleteTextAtCursor(forward);
}

bool ViewportInputRouter::handleTextUndoRequest(bool redo)
{
    if (!m_toolManager)
    {
        return false;
    }

    ITool* tool = m_toolManager->getActiveTool();
    if (!tool)
    {
        return false;
    }

    // 同上：编辑态判据在工具手里。返回 true 表示这次 ⌘Z 用在了文字会话内，
    // 全局 Undo 不能再跑 —— 否则会把进入编辑之前的那条命令退掉。
    return tool->undoTextEdit(redo);
}