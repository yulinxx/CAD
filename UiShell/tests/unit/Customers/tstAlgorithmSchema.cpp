#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QSpinBox>

#include "algorithm/ArrayAlgorithmSlice.h"
#include "UiDialogs/SchemaParameterDialog.h"

class AlgorithmSchemaTest : public QObject
{
    Q_OBJECT

private slots:
    void catalogContainsArray();
    void defaultsAndLegacyTypeAreAccepted();
    void invalidValuesHaveStableCodes();
    void dialogSwitchesVisibleFields();
    void dialogRejectsInvalidCombination();
};

void AlgorithmSchemaTest::catalogContainsArray()
{
    const AA::AlgorithmDescriptor descriptor = Apr::createArrayAlgorithmDescriptor();
    AA::AlgorithmCatalog catalog;
    catalog.add(descriptor);

    QVERIFY(catalog.contains(Apr::kArrayAlgorithmId));
    QCOMPARE(catalog.descriptor(Apr::kArrayAlgorithmId).fields.size(), 12);
    QVERIFY(!catalog.contains(QStringLiteral("missing")));
    QVERIFY(catalog.descriptor(QStringLiteral("missing")).id.isEmpty());

    const AA::AlgorithmValidationResult result = catalog.validate(Apr::kArrayAlgorithmId, {});
    QVERIFY(result.valid);
    QCOMPARE(result.values.value(QStringLiteral("rows")).toInt(), 3);
    QCOMPARE(result.values.value(QStringLiteral("cols")).toInt(), 3);
    QCOMPARE(result.values.value(QStringLiteral("count")).toInt(), 6);
    QCOMPARE(result.values.value(QStringLiteral("angle")).toDouble(), 360.0);
}

void AlgorithmSchemaTest::defaultsAndLegacyTypeAreAccepted()
{
    const AA::AlgorithmDescriptor descriptor = Apr::createArrayAlgorithmDescriptor();
    Eg::ArrayParams params;
    QString errorCode;
    QString errorMessage;
    QVERIFY(Apr::parseArrayParams(descriptor, {}, &params, &errorCode, &errorMessage));
    QCOMPARE(params.type, Eg::ArrayType::Rectangular);
    QCOMPARE(params.rows, 3);
    QCOMPARE(params.cols, 3);
    QCOMPARE(params.rowSpacing, 10.0);
    QCOMPARE(params.colSpacing, 10.0);
    QCOMPARE(params.radius, 50.0);
    QCOMPARE(params.clockwise, true);
    QCOMPARE(params.centerSpecified, false);

    QVERIFY(Apr::parseArrayParams(descriptor, {
        { QStringLiteral("rowSpacing"), 12.5 },
        { QStringLiteral("colSpacing"), -7.25 }
    }, &params, &errorCode, &errorMessage));
    QCOMPARE(params.rows, 3);
    QCOMPARE(params.cols, 3);
    QCOMPARE(params.rowSpacing, 12.5);
    QCOMPARE(params.colSpacing, -7.25);

    QJsonObject circular{
        { QStringLiteral("type"), QStringLiteral("circular") },
        { QStringLiteral("count"), 8 },
        { QStringLiteral("angle"), 180.0 },
        { QStringLiteral("radius"), 64.0 },
        { QStringLiteral("clockwise"), false },
        { QStringLiteral("centerSpecified"), true },
        { QStringLiteral("centerX"), 12.5 },
        { QStringLiteral("centerY"), -7.0 }
    };
    QVERIFY(Apr::parseArrayParams(descriptor, circular, &params, &errorCode, &errorMessage));
    QCOMPARE(params.type, Eg::ArrayType::Circular);
    QCOMPARE(params.count, 8);
    QCOMPARE(params.angle, 180.0);
    QCOMPARE(params.radius, 64.0);
    QCOMPARE(params.clockwise, false);
    QCOMPARE(params.centerSpecified, true);
    QCOMPARE(params.center.x(), 12.5);
    QCOMPARE(params.center.y(), -7.0);

    QVERIFY(Apr::parseArrayParams(descriptor,
        { { QStringLiteral("type"), 1 } }, &params, &errorCode, &errorMessage));
    QCOMPARE(params.type, Eg::ArrayType::Circular);
}

void AlgorithmSchemaTest::invalidValuesHaveStableCodes()
{
    const AA::AlgorithmDescriptor descriptor = Apr::createArrayAlgorithmDescriptor();
    struct Case
    {
        QJsonObject input;
        const char* code;
    };
    const Case cases[] = {
        { { { QStringLiteral("rows"), QStringLiteral("3") } }, "invalid_type" },
        { { { QStringLiteral("rows"), 0 } }, "out_of_range" },
        { { { QStringLiteral("cols"), 1001 } }, "out_of_range" },
        { { { QStringLiteral("type"), QStringLiteral("hexagonal") } }, "unknown_enum" },
        { { { QStringLiteral("rows"), 1 }, { QStringLiteral("cols"), 1 } }, "invalid_combination" },
        { { { QStringLiteral("type"), QStringLiteral("circular") },
            { QStringLiteral("count"), 1 } }, "out_of_range" }
    };

    for (const Case& test : cases)
    {
        Eg::ArrayParams params;
        QString code;
        QString message;
        QVERIFY2(!Apr::parseArrayParams(descriptor, test.input, &params, &code, &message), test.code);
        QCOMPARE(code, QString::fromLatin1(test.code));
    }
}

void AlgorithmSchemaTest::dialogSwitchesVisibleFields()
{
    const AA::AlgorithmDescriptor descriptor = Apr::createArrayAlgorithmDescriptor();
    UiDialogs::SchemaParameterDialog dialog(descriptor);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    auto* typeCombo = dialog.findChild<QComboBox*>(QStringLiteral("schemaEditor_type"));
    auto* rows = dialog.findChild<QSpinBox*>(QStringLiteral("schemaEditor_rows"));
    auto* cols = dialog.findChild<QSpinBox*>(QStringLiteral("schemaEditor_cols"));
    auto* count = dialog.findChild<QSpinBox*>(QStringLiteral("schemaEditor_count"));
    auto* centerX = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("schemaEditor_centerX"));
    auto* specifyCenter = dialog.findChild<QCheckBox*>(QStringLiteral("schemaEditor_centerSpecified"));
    QVERIFY(typeCombo);
    QVERIFY(rows);
    QVERIFY(cols);
    QVERIFY(count);
    QVERIFY(centerX);
    QVERIFY(specifyCenter);

    QCOMPARE(typeCombo->currentData().toString(), QStringLiteral("rectangular"));
    QVERIFY(rows->isVisible());
    QVERIFY(cols->isVisible());
    QVERIFY(!count->isVisible());
    QVERIFY(!centerX->isVisible());

    rows->setValue(2);
    cols->setValue(4);
    typeCombo->setCurrentIndex(typeCombo->findData(QStringLiteral("circular")));
    QCoreApplication::processEvents();
    QVERIFY(!rows->isVisible());
    QVERIFY(!cols->isVisible());
    QVERIFY(count->isVisible());
    QVERIFY(!centerX->isVisible());

    auto* centerY = dialog.findChild<QDoubleSpinBox*>(QStringLiteral("schemaEditor_centerY"));
    QVERIFY(centerY);
    specifyCenter->setChecked(true);
    QCoreApplication::processEvents();
    QVERIFY(centerX->isVisible());
    QVERIFY(centerY->isVisible());
    centerX->setValue(12.5);

    typeCombo->setCurrentIndex(typeCombo->findData(QStringLiteral("rectangular")));
    QCoreApplication::processEvents();
    QVERIFY(!specifyCenter->isVisible());
    QVERIFY(!centerX->isVisible());
    QVERIFY(!centerY->isVisible());

    typeCombo->setCurrentIndex(typeCombo->findData(QStringLiteral("circular")));
    QCoreApplication::processEvents();
    QVERIFY(specifyCenter->isVisible());
    QVERIFY(centerX->isVisible());
    QVERIFY(centerY->isVisible());

    dialog.accept();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    const QJsonObject accepted = dialog.values();
    QCOMPARE(accepted.value(QStringLiteral("type")).toString(), QStringLiteral("circular"));
    QCOMPARE(accepted.value(QStringLiteral("count")).toInt(), 6);
    QCOMPARE(accepted.value(QStringLiteral("centerX")).toDouble(), 12.5);
}

void AlgorithmSchemaTest::dialogRejectsInvalidCombination()
{
    const AA::AlgorithmDescriptor descriptor = Apr::createArrayAlgorithmDescriptor();
    UiDialogs::SchemaParameterDialog dialog(descriptor);
    auto* typeCombo = dialog.findChild<QComboBox*>(QStringLiteral("schemaEditor_type"));
    auto* rows = dialog.findChild<QSpinBox*>(QStringLiteral("schemaEditor_rows"));
    auto* cols = dialog.findChild<QSpinBox*>(QStringLiteral("schemaEditor_cols"));
    auto* error = dialog.findChild<QLabel*>(QStringLiteral("schemaError"));
    QVERIFY(typeCombo && rows && cols && error);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));

    typeCombo->setCurrentIndex(typeCombo->findData(QStringLiteral("rectangular")));
    rows->setValue(1);
    cols->setValue(1);
    dialog.accept();
    QVERIFY(dialog.isVisible());
    QVERIFY(error->isVisible());
    QVERIFY(error->text().contains(QStringLiteral("more than one position")));

    cols->setValue(2);
    dialog.accept();
    QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
    QCOMPARE(dialog.values().value(QStringLiteral("rows")).toInt(), 1);
    QCOMPARE(dialog.values().value(QStringLiteral("cols")).toInt(), 2);
}

QTEST_MAIN(AlgorithmSchemaTest)
#include "tstAlgorithmSchema.moc"
