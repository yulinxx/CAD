#include <QtTest>

#include "Services/LayerService.h"
#include "Composition/ApplicationCompositionRoot.h"

class TstLayerService : public QObject
{
    Q_OBJECT
private slots:
    void currentLayerIdMatchesRoot();
    void setCurrentLayerWithInvalidIdFails();
    void applyLayerActivationWithoutSelection();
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

QTEST_MAIN(TstLayerService)
#include "tstLayerService.moc"
