#include "RenderViewport2DAdapter.h"
#include "DrawnEntity2DResultApplier.h"

#include <utility>

#include <QContextMenuEvent>
#include <QWidget>

// ---- AprilUi 旧视口：只在 adapter 内部 include ----
#include "UI/Render/RenderViewport2D.h"
#include "UI/Documents/SceneDocument2D.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI/Services/SelectionService.h"
#include "UI/Services/ViewportActionHub.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"

namespace CadPorts
{
    RenderViewport2DAdapter::RenderViewport2DAdapter(QWidget* parent)
    {
        m_lifetimeGuard = std::make_unique<QObject>();
        m_vp = new RenderViewport2D(parent);
        QObject::connect(m_vp, &QObject::destroyed, m_lifetimeGuard.get(), [this]() {
            // 视口先于适配器销毁：撤销中枢登记并把指针置空，回调连接由 Qt 自动断开。
            if (m_actionHub && m_actionHub->viewport() == m_vp)
                m_actionHub->clearViewport();
            m_vp = nullptr;
            m_activeToolConnection = QMetaObject::Connection();
            m_panModeChangedConnection = QMetaObject::Connection();
            m_selectionCountConnection = QMetaObject::Connection();
        });
    }

    RenderViewport2DAdapter::~RenderViewport2DAdapter()
    {
        // 适配器可能先于视口销毁（workbench 重建）；先断开所有携带 this 的连接，
        // 再撤销中枢登记，避免视口后续发信号命中悬空回调。
        QObject::disconnect(m_entitySubmitConnection);
        QObject::disconnect(m_activeToolConnection);
        QObject::disconnect(m_panModeChangedConnection);
        QObject::disconnect(m_selectionCountConnection);
        QObject::disconnect(m_layerVisibilityConnection);
        QObject::disconnect(m_layerOrderConnection);
        QObject::disconnect(m_layerRemovedConnection);
        QObject::disconnect(m_contextMenuConnection);
        if (m_vp)
            m_vp->setPositionCallback({});
        // 视口由父控件管理，析构时可能还活着；先撤销登记，避免中枢指向旧视口。
        if (m_actionHub && m_vp && m_actionHub->viewport() == m_vp)
            m_actionHub->clearViewport();
    }

    QWidget* RenderViewport2DAdapter::widget() { return m_vp; }

    void RenderViewport2DAdapter::makeActive()
    {
        if (m_actionHub && m_vp)
            m_actionHub->setViewport(m_vp);
    }

    void RenderViewport2DAdapter::setPositionCallback(PositionCallback callback)
    {
        if (m_vp)
            m_vp->setPositionCallback(std::move(callback));
    }
    void RenderViewport2DAdapter::setActiveToolCallback(ActiveToolCallback callback)
    {
        m_activeToolCallback = std::move(callback);
        if (m_activeToolConnection)
            QObject::disconnect(m_activeToolConnection);
        m_activeToolConnection = QMetaObject::Connection();

        if (m_vp && m_activeToolCallback)
        {
            // 按值捕获回调，避免 adapter 先于视口销毁后 lambda 里出现悬空 this。
            ActiveToolCallback callback = m_activeToolCallback;
            m_activeToolConnection = QObject::connect(
                m_vp, &RenderViewport2D::activeToolChanged, m_vp,
                [callback = std::move(callback)](const QString& toolName) {
                    if (callback)
                        callback(toolName);
                });
        }
    }

    void RenderViewport2DAdapter::setPanModeChangedCallback(PanModeChangedCallback callback)
    {
        m_panModeChangedCallback = std::move(callback);
        if (m_panModeChangedConnection)
            QObject::disconnect(m_panModeChangedConnection);
        m_panModeChangedConnection = QMetaObject::Connection();

        if (m_vp && m_panModeChangedCallback)
        {
            // 按值捕获回调，避免 adapter 先于视口销毁后 lambda 里出现悬空 this。
            PanModeChangedCallback callback = m_panModeChangedCallback;
            m_panModeChangedConnection = QObject::connect(
                m_vp, &RenderViewport2D::panModeChanged, m_vp,
                [callback = std::move(callback)](bool enabled) {
                    if (callback)
                        callback(enabled);
                });
        }
    }

    void RenderViewport2DAdapter::setSelectionCountCallback(SelectionCountCallback callback)
    {
        m_selectionCountCallback = std::move(callback);
        if (m_selectionCountConnection)
            QObject::disconnect(m_selectionCountConnection);
        m_selectionCountConnection = QMetaObject::Connection();

        if (!m_vp || !m_selectionCountCallback)
            return;

        auto pushCount = [this]() {
            if (!m_selectionCountCallback || !m_vp)
                return;
            int count = 0;
            if (ISelectionService* selection = m_vp->selectionService())
            {
                selection->visitSelectedIds(
                    [](const char*, void* context) { ++*static_cast<int*>(context); }, &count);
            }
            m_selectionCountCallback(count);
        };
        m_selectionCountConnection =
            QObject::connect(m_vp, &RenderViewport2D::selectionChanged, m_vp, pushCount);
        // 面板可能晚于选择发生才创建：注册时先补一次当前值。
        pushCount();
    }

    void RenderViewport2DAdapter::resetView() { if (m_vp) m_vp->resetView(); }
    void RenderViewport2DAdapter::zoomToSelection() { if (m_vp) m_vp->zoomToSelection(); }
    bool RenderViewport2DAdapter::setDrawingEnabled(bool enabled)
    {
        if (!m_vp)
            return false;
        m_vp->setDrawingEnabled(enabled);
        return true;
    }
    bool RenderViewport2DAdapter::setMeasureMode(bool enabled)
    {
        if (!m_vp)
            return false;
        m_vp->setMeasureMode(enabled);
        return true;
    }
    bool RenderViewport2DAdapter::setActiveTool(const QString& toolName) { return m_vp ? m_vp->setActiveTool(toolName) : false; }

    void RenderViewport2DAdapter::setSceneDocument2D(::SceneDocument2D* document)
    {
        if (!m_vp)
            return;

        m_vp->setDocument(document);

        // 视口只负责把工具生成的图元以信号送出；M6 生产路径没有旧 Workbench2D，
        // 这里补上缺失的接收端，否则绘制结果永远进不了 SceneManager。
        if (m_entitySubmitConnection)
            QObject::disconnect(m_entitySubmitConnection);
        m_entitySubmitConnection = QMetaObject::Connection();

        SceneEditService* edit = document ? document->editService() : nullptr;
        if (edit)
        {
            m_entitySubmitConnection = QObject::connect(
                m_vp, &RenderViewport2D::entitySubmitRequested, m_vp, [edit](Eg::AprEntity* entity) {
                    if (!entity)
                        return;
                    // 收口：视口只发“提交图元”意图，经 IResultApplier 落库，不直接改源。
                    CadPorts::DrawnEntity2DResultApplier applier(edit);
                    CadPorts::AprEntitySubmission submission;
                    submission.state = AA::AlgorithmState::Succeeded;
                    submission.entity = CadPorts::AprEntitySubmission::fromEntity(*entity);
                    AA::ApplyContext ctx;
                    ctx.workbenchId = QStringLiteral("2D");
                    ctx.sourceCommandId = QStringLiteral("Draw");
                    applier.apply(submission, ctx);
                });
        }
    }
    void RenderViewport2DAdapter::setOperationBus(::OperationBus* bus) { if (m_vp) m_vp->setOperationBus(bus); }
    void RenderViewport2DAdapter::setSelectionService(::ISelectionService* service) { if (m_vp) m_vp->setSelectionService(service); }
    void RenderViewport2DAdapter::setLayerManager(::LayerManager* manager) { if (m_vp) m_vp->setLayerManager(manager); }

    void RenderViewport2DAdapter::setLayerManagerBridge(::QtLayerManagerBridge* bridge)
    {
        if (m_layerBridge == bridge)
            return;

        QObject::disconnect(m_layerVisibilityConnection);
        QObject::disconnect(m_layerOrderConnection);
        QObject::disconnect(m_layerRemovedConnection);
        m_layerVisibilityConnection = QMetaObject::Connection();
        m_layerOrderConnection = QMetaObject::Connection();
        m_layerRemovedConnection = QMetaObject::Connection();

        m_layerBridge = bridge;
        if (!m_vp || !m_layerBridge)
            return;

        // 上下文对象用 m_vp：视口先销毁时 Qt 自动断开，不会回调悬空指针。
        m_layerVisibilityConnection = QObject::connect(
            m_layerBridge, &QtLayerManagerBridge::sigLayerVisibilityChanged, m_vp,
            [vp = m_vp](int layerId, bool visible) {
                vp->applyLayerVisibilityChanged(layerId, visible);
            });
        m_layerOrderConnection = QObject::connect(
            m_layerBridge, &QtLayerManagerBridge::sigLayerOrderChanged, m_vp,
            [vp = m_vp]() { vp->requestFullRefresh(); });
        // 删除图层会改变剩余图层的绘制序号（z-order），同样只能靠全量重建纠正。
        m_layerRemovedConnection = QObject::connect(
            m_layerBridge, &QtLayerManagerBridge::sigLayerRemoved, m_vp,
            [vp = m_vp](int) { vp->requestFullRefresh(); });
    }
    void RenderViewport2DAdapter::initializeTools() { if (m_vp) m_vp->initializeTools(); }

    void RenderViewport2DAdapter::bindViewportActionHub(::ViewportActionHub* hub)
    {
        if (m_actionHubGuard)
            QObject::disconnect(m_actionHubGuard);
        m_actionHubGuard = QMetaObject::Connection();

        m_actionHub = hub;
        if (!m_actionHub)
            return;

        // 仅保存中枢；后台文档创建视口时不能立即抢走活动视图命令。

        // 中枢归组合根所有，可能先于工作台/适配器析构。直接比较裸指针会在
        // 这种情况下读已释放对象；改为监听 destroyed 把指针清空。
        m_actionHubGuard = QObject::connect(
            m_actionHub, &QObject::destroyed, m_lifetimeGuard.get(), [this]() {
                m_actionHub = nullptr;
                m_actionHubGuard = QMetaObject::Connection();
            });
    }

    void RenderViewport2DAdapter::setContextMenuHandler(std::function<void(const QPoint&)> handler)
    {
        m_contextMenuHandler = std::move(handler);
        if (m_contextMenuConnection)
            QObject::disconnect(m_contextMenuConnection);
        m_contextMenuConnection = QMetaObject::Connection();
        if (!m_vp)
            return;

        m_contextMenuConnection = QObject::connect(
            m_vp, &RenderViewport2D::contextMenuRequested, m_vp,
            [this](QContextMenuEvent* event) {
                if (event && m_contextMenuHandler)
                    m_contextMenuHandler(event->globalPos());
            });
    }

    RenderViewport2D* RenderViewport2DAdapter::raw() const { return m_vp; }
}  // namespace CadPorts
