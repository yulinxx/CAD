#include <QtTest>

#include <QApplication>
#include <QDialog>
#include <QMainWindow>
#include <QPushButton>
#include <QTimer>

#include <memory>

#include "Services/LayerService.h"
#include "Composition/ApplicationCompositionRoot.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "UI2D/Edit/QtLayerManagerBridge.h"
#include "UI2D/ToolBar/RightToolBar.h"
#include "UiCad/Kit/Layers.h"
#include "UiCad/ProductInfo.h"
#include "UiCad/Runtime.h"
#include "UiCad/Services.h"

namespace
{
using RuntimePtr = std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)>;

RuntimePtr makeRuntime()
{
    return RuntimePtr(CadUi::createRuntime(), &CadUi::destroyRuntime);
}

CadUi::ProductInfo testProductInfo()
{
    CadUi::ProductInfo info;
    info.applicationName = QStringLiteral("UiCadLayerTest");
    info.organizationName = QStringLiteral("UiCadLayerTest");
    info.fileFilterName = QStringLiteral("UiCad Test File");
    info.screenshotsSubdir = QStringLiteral("UiCadLayerTest/Screenshots");
    return info;
}

int swatchCount(const RightToolBar* bar)
{
    return bar->findChildren<QPushButton*>(QStringLiteral("LayerSwatchButton")).size();
}
}  // namespace

class TstLayerService : public QObject
{
    Q_OBJECT
private slots:
    void currentLayerIdMatchesRoot();
    void setCurrentLayerWithInvalidIdFails();
    void applyLayerActivationWithoutSelection();
    void subscribeChangedFansOutThreeSignals();
    void colorBarBuildsSwatchesAndSwitchesCurrentLayer();
    void openLayerManagerRoutesThroughOperationBus();
};

void TstLayerService::currentLayerIdMatchesRoot()
{
    ApplicationCompositionRoot root;
    CadUi::LayerService service(root);
    QCOMPARE(service.currentLayerId(), root.layerManager() ? root.layerManager()->currentLayerId() : -1);
}

void TstLayerService::setCurrentLayerWithInvalidIdFails()
{
    ApplicationCompositionRoot root;
    CadUi::LayerService service(root);
    QVERIFY(!service.setCurrentLayer(-1));
}

void TstLayerService::applyLayerActivationWithoutSelection()
{
    ApplicationCompositionRoot root;
    CadUi::LayerService service(root);
    // 无选中：激活层应选中该层全部图元（无效层 id 返回空集合，行为保持安全）。
    const bool ok = service.applyLayerActivation(-1);
    QVERIFY(ok);
}

void TstLayerService::subscribeChangedFansOutThreeSignals()
{
    ApplicationCompositionRoot root;
    CadUi::LayerService service(root);
    QtLayerManagerBridge* bridge = root.layerManagerBridge();
    QVERIFY(bridge);

    int notifications = 0;
    auto subscription = service.subscribeChanged([&] { ++notifications; });
    QVERIFY(subscription);

    bridge->onLayerChanged(1);
    bridge->onLayerVisibilityChanged(1, false);
    bridge->onLayerRemoved(1);
    QCOMPARE(notifications, 3);

    subscription.reset();
    bridge->onLayerChanged(1);
    QCOMPARE(notifications, 3);
}

void TstLayerService::colorBarBuildsSwatchesAndSwitchesCurrentLayer()
{
    QMainWindow window;
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);
    QVERIFY(runtime->build(&window, testProductInfo()));
    CadUi::Services& services = runtime->services();

    auto* root = ApplicationCompositionRoot::instance();
    QVERIFY(root);
    LayerManager* layers = root->layerManager();
    QVERIFY(layers);

    std::unique_ptr<QWidget> colorBar(CadUi::createLayerColorBar(&window, services));
    QVERIFY(colorBar);
    auto* bar = qobject_cast<RightToolBar*>(colorBar.get());
    QVERIFY(bar);
    const int initialCount = swatchCount(bar);
    QVERIFY(initialCount >= 1);
    QCOMPARE(initialCount, static_cast<int>(layers->getAllLayerIds().size()));

    const int newLayer = layers->createLayer("LayerColorBarTest");
    QVERIFY(newLayer >= 0);
    QCoreApplication::processEvents();
    QCOMPARE(swatchCount(bar), initialCount + 1);

    // 点击新图层色块立即切换当前层（整层激活动作异步延后，不阻塞同步断言）。
    QPushButton* target = nullptr;
    for (QPushButton* button : bar->findChildren<QPushButton*>(QStringLiteral("LayerSwatchButton")))
    {
        if (button->property("layerId").toInt() == newLayer)
        {
            target = button;
            break;
        }
    }
    QVERIFY(target);
    QVERIFY(layers->setCurrentLayer(0) || layers->currentLayerId() == 0);
    target->click();
    QCOMPARE(layers->currentLayerId(), newLayer);

    colorBar.reset();
    runtime->shutdown();
}

void TstLayerService::openLayerManagerRoutesThroughOperationBus()
{
    QMainWindow window;
    RuntimePtr runtime = makeRuntime();
    QVERIFY(runtime);
    QVERIFY(runtime->build(&window, testProductInfo()));
    CadUi::Services& services = runtime->services();

    bool sawDialog = false;
    QTimer closer;
    closer.setInterval(10);
    QObject::connect(&closer, &QTimer::timeout, [&]() {
        if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
        {
            sawDialog = true;
            closer.stop();
            dialog->reject();
        }
    });
    closer.start();
    // 兜底：任何意外卡住都能在超时后关闭模态框，避免测试进程挂死。
    QTimer watchdog;
    watchdog.setSingleShot(true);
    QObject::connect(&watchdog, &QTimer::timeout, []() {
        for (QWidget* widget : QApplication::topLevelWidgets())
        {
            if (auto* dialog = qobject_cast<QDialog*>(widget))
                dialog->reject();
        }
    });
    watchdog.start(3000);

    services.layers().openLayerManager(&window);
    closer.stop();
    watchdog.stop();
    QVERIFY(sawDialog);
    runtime->shutdown();
}

QTEST_MAIN(TstLayerService)
#include "tstLayerService.moc"
