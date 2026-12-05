/**
 * @file tstPropertiesDialog.cpp
 * @brief 双击属性对话框 UI 行为测试
 *
 * 覆盖：
 *   - 单栏清单，不再存在批量 Apply 编辑区
 *   - 常显编辑器：Enter 提交到 IPropertyEditTarget
 *   - Esc 取消不提交
 */
#include <QtTest/QtTest>

#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

#include <memory>

#include "UI/Dlg/EntityPropertiesDialogBase.h"
#include "UI/Dlg/IPropertyEditTarget.h"
#include "UI/Dlg/IPropertyProvider.h"
#include "UI/Widgets/PropertyInspectorWidget.h"

namespace
{
    PropertyItem makeItem(
        const QString& category, const QString& name, const QString& value, bool editable, PropertyEditType type)
    {
        PropertyItem item;
        item.category = category;
        item.name = name;
        item.value = value;
        item.editable = editable;
        item.editType = type;
        return item;
    }

    QLineEdit* lineEditor(PropertyInspectorWidget* inspector, const QString& name)
    {
        return inspector ? qobject_cast<QLineEdit*>(inspector->editorFor(name)) : nullptr;
    }

    class FakeEditTarget final : public IPropertyEditTarget
    {
    public:
        bool editValue(const PropertyItem& item, const QVariant& value) override
        {
            ++editCount;
            lastItem = item;
            lastValue = value;
            return true;
        }

        bool editPointAt(const PropertyItem&, int, const QPointF&) override
        {
            ++pointEditCount;
            return true;
        }

        QPointF pointAt(const PropertyItem&, int) const override
        {
            return QPointF();
        }

        int editCount{ 0 };
        int pointEditCount{ 0 };
        PropertyItem lastItem;
        QVariant lastValue;
    };

    class FakeProvider final : public IPropertyProvider
    {
    public:
        QString entityTypeName() const override
        {
            return QStringLiteral("Line");
        }

        QList<PropertyItem> collectProperties() const override
        {
            return { makeItem(QStringLiteral("General"),
                         QStringLiteral("Name"),
                         QStringLiteral("Line 27"),
                         true,
                         PropertyEditType::Text),
                makeItem(QStringLiteral("General"),
                    QStringLiteral("Type"),
                    QStringLiteral("Line"),
                    false,
                    PropertyEditType::ReadOnly),
                makeItem(QStringLiteral("Layer"),
                    QStringLiteral("Layer Name"),
                    QStringLiteral("Layer 0"),
                    false,
                    PropertyEditType::ReadOnly) };
        }
    };
}  // namespace

class TestPropertiesDialog : public QObject
{
    Q_OBJECT

private slots:
    void hasNoBatchApply();
    void inlineEditCommits();
    void escapeCancels();
};

void TestPropertiesDialog::hasNoBatchApply()
{
    EntityPropertiesDialogBase dialog;
    dialog.setProvider(std::make_unique<FakeProvider>());
    dialog.setEditTarget(std::make_shared<FakeEditTarget>());
    dialog.show();
    QCoreApplication::processEvents();

    auto* inspector = dialog.findChild<PropertyInspectorWidget*>();
    QVERIFY(inspector);
    QVERIFY(lineEditor(inspector, QStringLiteral("Name")));

    bool hasApply = false;
    bool hasClose = false;
    for (QPushButton* button : dialog.findChildren<QPushButton*>())
    {
        if (button->text().contains(QStringLiteral("Apply")))
        {
            hasApply = true;
        }
        if (button->text().contains(QStringLiteral("Close")))
        {
            hasClose = true;
        }
    }
    QVERIFY(!hasApply);
    QVERIFY(hasClose);
}

void TestPropertiesDialog::inlineEditCommits()
{
    EntityPropertiesDialogBase dialog;
    dialog.setProvider(std::make_unique<FakeProvider>());
    auto target = std::make_shared<FakeEditTarget>();
    dialog.setEditTarget(target);
    dialog.show();
    QCoreApplication::processEvents();

    auto* inspector = dialog.findChild<PropertyInspectorWidget*>();
    QVERIFY(inspector);
    auto* editor = lineEditor(inspector, QStringLiteral("Name"));
    QVERIFY(editor);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("DialogEdit"));
    QTest::keyClick(editor, Qt::Key_Return);

    QTRY_COMPARE(target->editCount, 1);
    QCOMPARE(target->lastValue.toString(), QStringLiteral("DialogEdit"));
}

void TestPropertiesDialog::escapeCancels()
{
    EntityPropertiesDialogBase dialog;
    dialog.setProvider(std::make_unique<FakeProvider>());
    auto target = std::make_shared<FakeEditTarget>();
    dialog.setEditTarget(target);
    dialog.show();
    QCoreApplication::processEvents();

    auto* inspector = dialog.findChild<PropertyInspectorWidget*>();
    QVERIFY(inspector);
    auto* editor = lineEditor(inspector, QStringLiteral("Name"));
    QVERIFY(editor);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("ShouldNotApply"));
    QTest::keyClick(editor, Qt::Key_Escape);

    QCOMPARE(target->editCount, 0);
    QCOMPARE(editor->text(), QStringLiteral("Line 27"));
}

QTEST_MAIN(TestPropertiesDialog)
#include "tstPropertiesDialog.moc"
