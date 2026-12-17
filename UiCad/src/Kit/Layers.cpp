#include "UiCad/Kit/Layers.h"

#include <QApplication>
#include <QPointer>
#include <QTimer>

#include "Services/CadServices.h"
#include "UI2D/ToolBar/RightToolBar.h"
#include "UiCad/Services.h"

namespace CadUi
{
QWidget* createLayerColorBar(QWidget* parent, Services& services)
{
    auto* bar = new RightToolBar(parent);
    bar->setObjectName(QStringLiteral("cadui.layerColorBar"));
    bar->setMovable(false);
    bar->setFloatable(false);

    // P1 过渡期：图层色块条仍基于 UI2D RightToolBar，需要底层管理器/桥接。
    // 通过 UiCad 内部实现获取，不向公共接口泄露 Engine/UI2D 类型。
    auto* impl = dynamic_cast<CadServices*>(&services);
    if (!impl)
    {
        bar->setLayerManager(nullptr, nullptr);
        return bar;
    }

    bar->setLayerManager(impl->layerManager(), impl->layerManagerBridge());

    auto clickSequence = std::make_shared<int>(0);
    QObject::connect(bar, &RightToolBar::sigLayerSelected, bar,
        [impl, bar, clickSequence](int layerId) {
            if (!impl)
                return;
            impl->layers().setCurrentLayer(layerId);

            // 双击会在间隔内再次触发单击：延迟执行选中/移动，双击或切换色块时失效。
            const int sequence = ++(*clickSequence);
            QPointer<RightToolBar> alive(bar);
            QTimer::singleShot(QApplication::doubleClickInterval(), bar,
                [impl, layerId, sequence, alive, clickSequence]() {
                    if (!alive || sequence != *clickSequence)
                        return;
                    impl->layers().applyLayerActivation(layerId);
                });
        });

    QObject::connect(bar, &RightToolBar::sigLayerDoubleClicked, bar,
        [impl, bar, clickSequence](int) {
            ++(*clickSequence);
            if (!impl)
                return;
            impl->layers().openLayerManager(bar->window());
        });

    return bar;
}
} // namespace CadUi
