#pragma once

#include <QPointer>
#include <QToolBar>
#include <QVector>

#include "AprilWorkbench.h"

#include "UiShell/Contract/WidgetFactory.h"   // AA::IWidgetFactory / AA::PanelCreateRequest
#include "PropertiesPanelWidget.h"           // UiShell 原生属性面板（面板只消费数据模型）
#include "UiCad/Client/PanelServices.h"       // CadUi::IPropertyPanel/ILayerPanel/ISelectionPanel

class QAction;

namespace CadUi
{
    class SceneTreePanel;
}

namespace Apr
{
    // M2/M3：April 客户的中央视图。
    // 继承 M3 的 AprilWorkbench：把现有 CAD 工作台/视口框架移植到 UiShell。
    // createCenterView 返回现有 RenderViewport2D / Viewport3D 宿主。
    class CenterView : public AprilWorkbench
    {
    };

    // 把“旧 UI 的界面部分”放进 UiShell 新框架：
    // 实现 AA::IWidgetFactory，按 panelId 产出现有旧界面部件（AprilUi / UI2D），
    // 而不是重写一个新的。factoryId = "april.panel"。
    //
    // panelId 约定（与 ui.json regions/areas 对应；旧 Workbench2D 用同名面板）：
    //   drawTools / tools -> DrawToolBarWidget     （左侧绘图工具栏，绑定 shell QAction）
    //   editToolbar       -> TopToolBar            （顶部编辑工具栏，2D/3D 命令来自 props.commands / props.commands3D）
    //   scene             -> SceneTreePanel        （旧场景树；service 注入后 setMode2D/3D）
    //   inspector         -> PropertiesPanelWidget （旧属性面板）
    //   layers            -> RightToolBar           （旧右侧图层色块条，数据源来自图层端口）
    //   status            -> StatusBar             （旧状态栏，UI2D）
    // props.kind 是显式的面板类型，优先于 panelId 的历史映射。
    // 未识别 panelId：返回空 QWidget 占位。
    class PanelFactory : public AA::IWidgetFactory
    {
    public:
        QWidget* create(const AA::PanelCreateRequest& info) override;

        // 状态栏需要视口坐标反馈；由客户模块注入 workbench，工厂只负责建控件并注册 sink。
        void setWorkbench(AprilWorkbench* workbench) { m_workbench = workbench; }

        // 属性面板由 UiCad 面板适配器供给 PropertyModel / IPropertyEditTarget。
        void setPropertyServices(CadUi::IPropertyPanel* services) { m_propertyServices = services; }

        // 图层面板的切层/激活动作由 UiCad 面板适配器提供；面板只渲染色块并上报点击。
        void setLayerServices(CadUi::ILayerPanel* services) { m_layerServices = services; }

        // 选择模型：场景树写回选择集，属性面板订阅统一选择变更通知刷新。
        void setSelectionServices(CadUi::ISelectionPanel* services);

        // 视口形态：属性面板在 2D/3D 之间切换数据源与工作台模式。
        void setThreeD(bool is3D);

        // 供客户面板/子工厂复用的算法端口；不暴露 AprilCore 的具体算法类。
        AA::IAlgorithmService* algorithmService() const { return m_algorithmService; }

    private:
        QWidget* createTopToolBar(const AA::PanelCreateRequest& info);
        void rebuildTopToolBar();
        void refreshPropertiesPanel(bool force = false);

        AprilWorkbench* m_workbench = nullptr;
        CadUi::IPropertyPanel* m_propertyServices = nullptr;
        CadUi::ILayerPanel* m_layerServices = nullptr;
        CadUi::ISelectionPanel* m_selectionServices = nullptr;
        AA::IAlgorithmService* m_algorithmService = nullptr;
        std::unique_ptr<CadUi::ISelectionSubscription> m_selectionSubscription;
        QPointer<PropertiesPanelWidget> m_propertiesPanel;
        // 场景树同样订阅统一选择通知：视口/程序化选择要反选到树上。
        QPointer<CadUi::SceneTreePanel> m_sceneTreePanel;
        // 顶部工具栏是同一个控件：保存 2D/3D 两套动作，切模式时重建（含分隔符，nullptr 表示分隔符）。
        QPointer<QToolBar> m_topToolBarPanel;
        QVector<QAction*> m_topToolBarActions2D;
        QVector<QAction*> m_topToolBarActions3D;
        // 单击延迟动作的序号：双击或后续单击会作废前一次挂起的动作。
        int m_layerClickSequence = 0;
        bool m_threeD = false;
        QStringList m_lastPropertyIds;
    };
}  // namespace Apr
