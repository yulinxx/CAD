#include <QtTest>

#include "Services/NullServices.h"
#include "UiCad/Services.h"

class TstServices : public QObject
{
    Q_OBJECT
private slots:
    void nullServicesExposeEmptyDomains();
};

void TstServices::nullServicesExposeEmptyDomains()
{
    CadUi::NullServices services;

    QVERIFY(&services.documents());
    QCOMPARE(services.history().canUndo(), false);
    QCOMPARE(services.files().importFiles({}).ok, false);
    QCOMPARE(services.safety().isReadOnly(), false);
}

QTEST_MAIN(TstServices)
#include "tstServices.moc"
