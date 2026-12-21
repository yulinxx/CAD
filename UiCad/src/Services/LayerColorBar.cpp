#include "UiCad/Kit/Layers.h"

#include "Services/CadServices.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "UiCad/Layers.h"
#include "UiCad/Services.h"

#include "UI2D/ToolBar/RightToolBar.h"

#include <QApplication>
#include <QPointer>
#include <QTimer>

#include <memory>

namespace CadUi
{
QWidget* createLayerColorBar(QWidget* parent, Services& services)
{
    auto* bar = new RightToolBar(parent);
    ILayerService& layers = services.layers();

    // 图层管理器/桥是 UiCad 内部实现细节：客户只通过 ILayerService 驱动动作。
    if (auto* cadServices = dynamic_cast<CadServices*>(&services))
    {
        ApplicationCompositionRoot& root = cadServices->root();
        bar->setLayerManager(root.layerManager(), root.layerManagerBridge());
    }

    // 单击色块立即切当前层；双击间隔内到达的第二次点击/双击会作废延迟的整层激活动作。
    auto clickSequence = std::make_shared<int>(0);
    QObject::connect(bar, &RightToolBar::sigLayerSelected, bar,
        [&layers, clickSequence, bar](int layerId) {
            layers.setCurrentLayer(layerId);
            const int sequence = ++(*clickSequence);
            QPointer<RightToolBar> alive(bar);
            QTimer::singleShot(QApplication::doubleClickInterval(), bar,
                [&layers, clickSequence, sequence, layerId, alive]() {
                    if (!alive || sequence != *clickSequence)
                        return;
                    layers.applyLayerActivation(layerId);
                });
        });

    QObject::connect(bar, &RightToolBar::sigLayerDoubleClicked, bar,
        [&layers, clickSequence, bar](int) {
            ++(*clickSequence);
            layers.openLayerManager(bar->window());
        });

    return bar;
}
}  // namespace CadUi
