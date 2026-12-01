/**
 * @file tstPropertiesDialog.cpp
 * @brief 双击属性对话框 UI 行为测试
 *
 * 覆盖：
 *   - 单栏清单，不再存在批量 Apply 编辑区
 *   - 行内编辑即时提交到 IPropertyEditTarget
 *   - Esc 取消不提交
 */
#include <QtTest/QtTest>

#include <QLineEdit>
#include <QPushButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <memory>

#include "UI/Dlg/EntityPropertiesDialogBase.h"
#include "UI/Dlg/IPropertyEditTarget.h"
#include "UI/Dlg/IPropertyProvider.h"

namespace
{
    PropertyItem makeItem(const QString& category, const QString& name, const QString& value, bool editable,
        PropertyEditType type)
    {
        PropertyItem item;
        item.category = category;
        item.name = name;
        item.value = value;
        item.editable = editable;
        item.editType = type;
        return item;
    }

    QTreeWidgetItem* findItem(QTreeWidgetItem* parent, const QString& name)
    {
        for (int i = 0; i < parent->childCount(); ++i)
        {
            QTreeWidgetItem* child = parent->child(i);
            if (child->text(0) == name)
            {
                return child;
            }
            if (QTreeWidgetItem* nested = findItem(child, name))
            {
                return nested;
            }
        }
        return nullptr;
    }

    QTreeWidgetItem* findItem(QTreeWidget* tree, const QString& name)
    {
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            QTreeWidgetItem* top = tree->topLevelItem(i);
            if (top->text(0) == name)
            {
                return top;
            }
            if (QTreeWidgetItem* nested = findItem(top, name))
            {
                return nested;
            }
        }
        return nullptr;
    }

    QLineEdit* inlineEditor(QTreeWidget* tree)
    {
        return tree->findChild<QLineEdit*>();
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
            return { makeItem(QStringLiteral("General"), QStringLiteral("Name"), QStringLiteral("Line 27"), true,
                         PropertyEditType::Text),
                makeItem(QStringLiteral("General"), QStringLiteral("Type"), QStringLiteral("Line"), false,
                    PropertyEditType::ReadOnly),
                makeItem(QStringLiteral("Layer"), QStringLiteral("Layer Name"), QStringLiteral("Layer 0"), false,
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

    auto* tree = dialog.findChild<QTreeWidget*>();
    QVERIFY(tree);
    QVERIFY(findItem(tree, QStringLiteral("Name")));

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

    auto* tree = dialog.findChild<QTreeWidget*>();
    QVERIFY(tree);
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);

    tree->setCurrentItem(nameItem, 1);
    tree->editItem(nameItem, 1);
    QLineEdit* editor = nullptr;
    QTRY_VERIFY((editor = inlineEditor(tree)) != nullptr);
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

    auto* tree = dialog.findChild<QTreeWidget*>();
    QVERIFY(tree);
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);

    tree->setCurrentItem(nameItem, 1);
    tree->editItem(nameItem, 1);
    QLineEdit* editor = nullptr;
    QTRY_VERIFY((editor = inlineEditor(tree)) != nullptr);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("ShouldNotApply"));
    QTest::keyClick(editor, Qt::Key_Escape);

    QTRY_VERIFY(inlineEditor(tree) == nullptr);
    QCOMPARE(target->editCount, 0);
}

QTEST_MAIN(TestPropertiesDialog)
#include "tstPropertiesDialog.moc"
