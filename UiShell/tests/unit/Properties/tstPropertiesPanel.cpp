/**
 * @file tstPropertiesPanel.cpp
 * @brief 属性面板（PropertyInspectorWidget + PropertiesPanelWidget 宿主）UI 行为测试
 *
 * 覆盖：
 *   - 空态不产生属性行
 *   - 单选展示字段、对象头与编辑态徽标
 *   - 行内编辑提交到 IPropertyEditTarget
 *   - Esc 取消不提交
 *   - 多选混合值显示破折号
 *   - 只读分组默认折叠、点击展开
 *   - 锁定态禁用编辑
 *   - 侧栏宿主复用统一清单
 */
#include <QtTest/QtTest>

#include <QLabel>
#include <QLineEdit>
#include <QTreeWidget>
#include <QTreeWidgetItem>

#include <memory>

#include "UI/Dlg/IPropertyEditTarget.h"
#include "UI/Widgets/PropertyInspectorWidget.h"
#include "PropertiesPanelWidget.h"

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

    QTreeWidgetItem* findSection(QTreeWidget* tree, const QString& label)
    {
        for (int i = 0; i < tree->topLevelItemCount(); ++i)
        {
            QTreeWidgetItem* item = tree->topLevelItem(i);
            if (item->childCount() > 0 && item->text(0).contains(label, Qt::CaseInsensitive))
            {
                return item;
            }
        }
        return nullptr;
    }

    PropertyModel singleModel()
    {
        PropertyModel model;
        model.typeName = QStringLiteral("Line");
        model.hasSelection = true;
        model.items << makeItem(QStringLiteral("General"), QStringLiteral("Name"), QStringLiteral("Line 27"), true,
                          PropertyEditType::Text)
                    << makeItem(QStringLiteral("General"), QStringLiteral("Type"), QStringLiteral("Line"), false,
                           PropertyEditType::ReadOnly)
                    << makeItem(QStringLiteral("Geometry"), QStringLiteral("Total Length"),
                           QStringLiteral("200.000"), false, PropertyEditType::Number)
                    << makeItem(QStringLiteral("Layer"), QStringLiteral("Layer Name"), QStringLiteral("Layer 0"),
                           false, PropertyEditType::ReadOnly);
        return model;
    }

    class FakeEditTarget final : public IPropertyEditTarget
    {
    public:
        bool editValue(const PropertyItem& item, const QVariant& value) override
        {
            ++editCount;
            lastItem = item;
            lastValue = value;
            return acceptEdits;
        }

        bool editPointAt(const PropertyItem& item, int index, const QPointF& point) override
        {
            ++pointEditCount;
            lastItem = item;
            lastIndex = index;
            lastPoint = point;
            return acceptEdits;
        }

        QPointF pointAt(const PropertyItem&, int) const override
        {
            return QPointF();
        }

        int editCount{ 0 };
        int pointEditCount{ 0 };
        int lastIndex{ -1 };
        QPointF lastPoint;
        PropertyItem lastItem;
        QVariant lastValue;
        bool acceptEdits{ true };
    };

    QLineEdit* inlineEditor(QTreeWidget* tree)
    {
        return tree->findChild<QLineEdit*>();
    }
}  // namespace

class TestPropertiesPanel : public QObject
{
    Q_OBJECT

private slots:
    void emptyStateHasNoRows();
    void singleSelectionShowsFields();
    void inlineEditCommits();
    void escapeCancelsInlineEdit();
    void multiSelectionShowsMixedValue();
    void readOnlySectionCollapsedByDefault();
    void lockedDisablesInlineEdit();
    void panelHostUsesSharedInspector();
    void panelEmptyState();
};

void TestPropertiesPanel::emptyStateHasNoRows()
{
    PropertyInspectorWidget widget;
    widget.resize(320, 480);
    widget.show();
    QCoreApplication::processEvents();

    PropertyModel model;
    widget.setPropertyModel(model);

    QCOMPARE(widget.treeWidget()->topLevelItemCount(), 0);
    QVERIFY(findItem(widget.treeWidget(), QStringLiteral("Name")) == nullptr);
    auto* emptyIcon = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorEmptyIcon"));
    QVERIFY(emptyIcon);
    QVERIFY(emptyIcon->isVisibleTo(&widget));
}

void TestPropertiesPanel::singleSelectionShowsFields()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    auto* tree = widget.treeWidget();
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);
    QCOMPARE(nameItem->text(1), QStringLiteral("Line 27"));
    QVERIFY(nameItem->flags() & Qt::ItemIsEditable);

    auto* title = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorTitle"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("Line"));

    auto* badge = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorBadge"));
    QVERIFY(badge);
    QCOMPARE(badge->text(), QStringLiteral("Editable"));

    QVERIFY(findSection(tree, QStringLiteral("General")));
    QVERIFY(findSection(tree, QStringLiteral("Geometry")));
}

void TestPropertiesPanel::inlineEditCommits()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    QSignalSpy spy(&widget, &PropertyInspectorWidget::sigPropertyEdited);

    auto* tree = widget.treeWidget();
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);

    tree->setCurrentItem(nameItem, 1);
    tree->editItem(nameItem, 1);
    QLineEdit* editor = nullptr;
    QTRY_VERIFY((editor = inlineEditor(tree)) != nullptr);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("Renamed"));
    QTest::keyClick(editor, Qt::Key_Return);

    QTRY_COMPARE(target->editCount, 1);
    QCOMPARE(target->lastValue.toString(), QStringLiteral("Renamed"));
    QTRY_COMPARE(spy.count(), 1);
}

void TestPropertiesPanel::escapeCancelsInlineEdit()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    auto* tree = widget.treeWidget();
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
    QCOMPARE(nameItem->text(1), QStringLiteral("Line 27"));
}

void TestPropertiesPanel::multiSelectionShowsMixedValue()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    PropertyModel model;
    model.typeName = QStringLiteral("Multiple Selection");
    model.hasSelection = true;
    model.items << makeItem(QStringLiteral("General"), QStringLiteral("Name"), QStringLiteral("—"), false,
                      PropertyEditType::ReadOnly)
                << makeItem(QStringLiteral("General"), QStringLiteral("Type"), QStringLiteral("—"), false,
                       PropertyEditType::ReadOnly)
                << makeItem(QStringLiteral("Selection"), QStringLiteral("Count"), QStringLiteral("2"), false,
                       PropertyEditType::ReadOnly);
    widget.setPropertyModel(model);

    auto* tree = widget.treeWidget();
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);
    QCOMPARE(nameItem->text(1), QStringLiteral("—"));
    QCOMPARE(widget.propertyModel().typeName, QStringLiteral("Multiple Selection"));

    auto* title = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorTitle"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("Multiple Selection"));
}

void TestPropertiesPanel::readOnlySectionCollapsedByDefault()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    auto* tree = widget.treeWidget();
    QTreeWidgetItem* general = findSection(tree, QStringLiteral("General"));
    QTreeWidgetItem* layer = findSection(tree, QStringLiteral("Layer"));
    QVERIFY(general);
    QVERIFY(layer);
    QVERIFY(general->isExpanded());
    QVERIFY(!layer->isExpanded());

    tree->scrollToItem(layer);
    const QRect rect = tree->visualItemRect(layer);
    QVERIFY(rect.isValid());
    QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::NoModifier, rect.center());
    QTRY_VERIFY(layer->isExpanded());
}

void TestPropertiesPanel::lockedDisablesInlineEdit()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setLocked(true);
    widget.setPropertyModel(singleModel());

    auto* tree = widget.treeWidget();
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);
    QVERIFY(!(nameItem->flags() & Qt::ItemIsEditable));

    tree->editItem(nameItem, 1);
    QTest::qWait(30);
    QVERIFY(inlineEditor(tree) == nullptr);

    auto* badge = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorBadge"));
    QVERIFY(badge);
    QCOMPARE(badge->text(), QStringLiteral("Locked"));
}

void TestPropertiesPanel::panelHostUsesSharedInspector()
{
    Apr::PropertiesPanelWidget panel;
    panel.resize(340, 560);
    panel.show();

    auto target = std::make_shared<FakeEditTarget>();
    panel.setEditTarget(target);
    panel.setPropertyModel(singleModel());

    auto* tree = panel.findChild<QTreeWidget*>();
    QVERIFY(tree);
    QTreeWidgetItem* nameItem = findItem(tree, QStringLiteral("Name"));
    QVERIFY(nameItem);
    QCOMPARE(nameItem->text(1), QStringLiteral("Line 27"));

    // 兼容旧回归基线的顶层 Object 行
    QVERIFY(findItem(tree, QStringLiteral("Object")) != nullptr);
}

void TestPropertiesPanel::panelEmptyState()
{
    Apr::PropertiesPanelWidget panel;
    panel.resize(340, 560);
    panel.show();

    panel.setPropertyModel(PropertyModel());

    auto* tree = panel.findChild<QTreeWidget*>();
    QVERIFY(tree);
    QCOMPARE(tree->topLevelItemCount(), 0);
    QVERIFY(findItem(tree, QStringLiteral("Name")) == nullptr);
}

QTEST_MAIN(TestPropertiesPanel)
#include "tstPropertiesPanel.moc"
