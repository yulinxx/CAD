#pragma once

#include <functional>
#include <memory>

#include "UiShell/Contract/WidgetFactory.h"        // AA::ICenterViewProvider
#include "UiShell/Export.h"
#include "UiCad/Ports/ICadViewport.h"                    // Apr::ICadViewport + Apr::IViewportFactory

namespace Apr
{
    // 客户层中央视图：实现 AA::ICenterViewProvider，复用现有 RenderViewport2D / Viewport3D。
    // 只经 ports（CadPorts::IViewportFactory / CadPorts::ICadViewport）与算法层通信，
    // 不持有 Qt 部件之外的 UI 服务或引擎对象。
    enum class ViewportKind
    {
        TwoD,    ///< RenderViewport2D
        ThreeD   ///< Viewport3D + RenderWidget3DAdapter（需 BUILD_UI3D）
    };

    class AprilWorkbench : public AA::ICenterViewProvider, public CadPorts::ICadViewportProvider
    {
    public:
        AprilWorkbench();
        ~AprilWorkbench() override;

        // ---------------- AA::ICenterViewProvider ----------------
        QWidget* createCenterView(QWidget* parent) override;

        // ---------------- 视口形态 ----------------
        void setViewportKind(ViewportKind kind);
        ViewportKind kind() const { return m_kind; }

        // ---------------- 低耦合 port ----------------
        // UI 只走 CadPorts::IViewportFactory + CadPorts::ICadViewport；不持有/不暴露 RenderViewport2D/Viewport3D/SceneDocument2D/OperationBus 给 UiShell。
        void setViewportFactory(CadPorts::IViewportFactory* factory);

        // 坐标反馈下沉点：客户面板（状态栏）注册 sink，workbench 把它装到当前/后续视口。
        // 外壳与旧视口都不需要知道状态栏的存在。
        using PositionSink = std::function<void(double, double)>;
        void setPositionSink(PositionSink sink);

        // 三维坐标下沉点：3D 视口报的是世界点（Y 轴向上），2D 视口不实现。
        // 与二维 sink 分开：状态栏对两者的显示维度与文案不同，混用一个就得分叉。
        using Position3DSink = CadPorts::ICadViewport::Position3DCallback;
        void setPosition3DSink(Position3DSink sink);

        // 活动工具回写：面板先注册回调，workbench 负责装到当前/后续视口。
        void setActiveToolCallback(CadPorts::ICadViewport::ActiveToolCallback callback);

        // 平移（Pan）模式变化回写；工具栏选择/移动复合按钮据此同步。
        void setPanModeChangedCallback(CadPorts::ICadViewport::PanModeChangedCallback callback);

        // 选中数量下沉点：状态栏注册 sink，workbench 把它装到当前/后续视口。
        using SelectionCountSink = CadPorts::ICadViewport::SelectionCountCallback;
        void setSelectionCountSink(SelectionCountSink sink);

        // 选中集变化下沉点：3D 视口的选择变化经这里回到面板/场景树。
        using SelectionChangedSink = CadPorts::ICadViewport::SelectionChangedCallback;
        void setSelectionChangedSink(SelectionChangedSink sink);

        // 视口形态变化通知：客户层据此切换属性面板/场景树的数据源。
        using ViewportKindCallback = std::function<void(ViewportKind)>;
        void setViewportKindCallback(ViewportKindCallback callback);

        CadPorts::ICadViewport* cadViewport() const override;   ///< 最近 createCenterView 产出的 port（不暴露 raw 旧视口）

    protected:
        QWidget* createCenterView2D(QWidget* parent);
        QWidget* createCenterView3D(QWidget* parent);

    private:
        void attachViewportCallbacks();

        ViewportKind m_kind = ViewportKind::TwoD;
        CadPorts::IViewportFactory* m_viewportFactory = nullptr;
        PositionSink m_positionSink;
        Position3DSink m_position3DSink;
        CadPorts::ICadViewport::ActiveToolCallback m_activeToolCallback;
        CadPorts::ICadViewport::PanModeChangedCallback m_panModeChangedCallback;
        SelectionCountSink m_selectionCountSink;
        SelectionChangedSink m_selectionChangedSink;
        ViewportKindCallback m_viewportKindCallback;
        // 单 owner：每次重建中心视图时替换旧适配器，避免 port 泄漏与回调指向旧视口。
        std::unique_ptr<CadPorts::ICadViewport> m_cadViewport;
    };
}  // namespace Apr
