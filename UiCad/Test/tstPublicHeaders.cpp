#include <QtTest>

// 公共头必须自包含：按域逐个 include（更严格的“单独成 TU”由
// CMake 里的 UiCadPublicHeaderProbes 对象库保证）。
#include "UiCad/Document.h"
#include "UiCad/View.h"
#include "UiCad/Safety.h"
#include "UiCad/Commands.h"
#include "UiCad/Properties.h"
#include "UiCad/Kit/Properties.h"
#include "UiCad/Kit/SceneTree.h"
#include "UiCad/Ports/LaserProcess.h"
#include "UiCad/ProductInfo.h"
#include "UiCad/Services.h"
#include "UiCad/Runtime.h"

class TstPublicHeaders : public QObject { Q_OBJECT
private slots:
    void aggregateIsComplete();
};

void TstPublicHeaders::aggregateIsComplete()
{
    CadUi::ProductInfo info;
    info.applicationName = QStringLiteral("X");
    QCOMPARE(info.applicationName, QStringLiteral("X"));
}
QTEST_MAIN(TstPublicHeaders)
#include "tstPublicHeaders.moc"
