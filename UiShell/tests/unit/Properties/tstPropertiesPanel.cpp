/**
 * @file tstPropertiesPanel.cpp
 * @brief 属性面板（PropertyInspectorWidget + PropertiesPanelWidget 宿主）UI 行为测试
 *
 * 覆盖：
 *   - 空态不产生属性行
 *   - 单选展示字段、对象头与可编辑状态
 *   - 常显编辑器：Enter 提交、Esc 取消
 *   - 多选混合值显示破折号
 *   - 分组默认展开、可点击收起/展开
 *   - 锁定态字段可见但编辑器禁用
 *   - 侧栏宿主复用统一清单
 */
#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QToolButton>

#include <memory>

#include "UI/Dlg/IPropertyEditTarget.h"
#include "UI/Widgets/PropertyInspectorWidget.h"
#include "PropertiesPanelWidget.h"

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

    PropertyModel singleModel()
    {
        PropertyModel model;
        model.typeName = QStringLiteral("Line");
        model.hasSelection = true;
        model.items << makeItem(QStringLiteral("General"),
                           QStringLiteral("Name"),
                           QStringLiteral("Line 27"),
                           true,
                           PropertyEditType::Text)
                    << makeItem(QStringLiteral("General"),
                           QStringLiteral("Type"),
                           QStringLiteral("Line"),
                           false,
                           PropertyEditType::ReadOnly)
                    << makeItem(QStringLiteral("Geometry"),
                           QStringLiteral("Total Length"),
                           QStringLiteral("200.000"),
                           false,
                           PropertyEditType::Number)
                    << makeItem(QStringLiteral("Layer"),
                           QStringLiteral("Layer Name"),
                           QStringLiteral("Layer 0"),
                           false,
                           PropertyEditType::ReadOnly);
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

    QLineEdit* lineEditor(PropertyInspectorWidget& widget, const QString& name)
    {
        return qobject_cast<QLineEdit*>(widget.editorFor(name));
    }

    QLabel* readOnlyValue(PropertyInspectorWidget& widget, const QString& name)
    {
        return qobject_cast<QLabel*>(widget.editorFor(name));
    }

    QWidget* sectionBody(PropertyInspectorWidget& widget, const QString& category)
    {
        return widget.findChild<QWidget*>(QStringLiteral("PropertySectionBody::") + category);
    }

    QToolButton* sectionHeader(PropertyInspectorWidget& widget, const QString& category)
    {
        return widget.findChild<QToolButton*>(QStringLiteral("PropertySection::") + category);
    }
}  // namespace

class TestPropertiesPanel : public QObject
{
    Q_OBJECT

private slots:
    void emptyStateHasNoRows();
    void singleSelectionShowsFields();
    void inlineEditCommits();
    void numberEditorCommits();
    void hostRefreshDuringCommitKeepsPanelAlive();
    void escapeCancelsInlineEdit();
    void multiSelectionShowsMixedValue();
    void sectionsExpandedByDefaultAndCollapsible();
    void lockedKeepsValuesVisibleButDisablesEditors();
    void panelHostUsesSharedInspector();
    void panelEmptyState();
    void diagnosticAlignment();
};

void TestPropertiesPanel::emptyStateHasNoRows()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();
    QCoreApplication::processEvents();

    widget.setPropertyModel(PropertyModel());

    QVERIFY(widget.editorFor(QStringLiteral("Name")) == nullptr);
    auto* emptyPage = widget.findChild<QWidget*>(QStringLiteral("PropertyInspectorEmptyPage"));
    QVERIFY(emptyPage);
    QVERIFY(emptyPage->isVisibleTo(&widget));
}

void TestPropertiesPanel::singleSelectionShowsFields()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    auto* nameEdit = lineEditor(widget, QStringLiteral("Name"));
    QVERIFY(nameEdit);
    QCOMPARE(nameEdit->text(), QStringLiteral("Line 27"));
    QVERIFY(nameEdit->isEnabled());

    auto* title = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorTitle"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("Line"));

    auto* badge = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorBadge"));
    QVERIFY(badge);
    QCOMPARE(badge->text(), QStringLiteral("Editable"));

    QVERIFY(sectionHeader(widget, QStringLiteral("General")));
    QVERIFY(sectionHeader(widget, QStringLiteral("Geometry")));

    auto* typeValue = readOnlyValue(widget, QStringLiteral("Type"));
    QVERIFY(typeValue);
    QCOMPARE(typeValue->text(), QStringLiteral("Line"));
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

    auto* editor = lineEditor(widget, QStringLiteral("Name"));
    QVERIFY(editor);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("Renamed"));
    QTest::keyClick(editor, Qt::Key_Return);

    QTRY_COMPARE(target->editCount, 1);
    QCOMPARE(target->lastValue.toString(), QStringLiteral("Renamed"));
    QTRY_COMPARE(spy.count(), 1);
}

void TestPropertiesPanel::numberEditorCommits()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);

    PropertyModel model;
    model.typeName = QStringLiteral("Circle");
    model.hasSelection = true;
    model.items << makeItem(
        QStringLiteral("Geometry"), QStringLiteral("Radius"), QStringLiteral("10.0000"), true, PropertyEditType::Number);
    widget.setPropertyModel(model);

    auto* spin = qobject_cast<QDoubleSpinBox*>(widget.editorFor(QStringLiteral("Radius")));
    QVERIFY(spin);
    auto* line = spin->findChild<QLineEdit*>();
    QVERIFY(line);
    line->selectAll();
    QTest::keyClicks(line, QStringLiteral("12.5"));
    QTest::keyClick(line, Qt::Key_Return);

    QTRY_COMPARE(target->editCount, 1);
    QCOMPARE(target->lastValue.toDouble(), 12.5);
}

void TestPropertiesPanel::hostRefreshDuringCommitKeepsPanelAlive()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    // 模拟侧栏宿主：编辑成功后立刻用场景模型重建面板。
    QObject::connect(&widget, &PropertyInspectorWidget::sigPropertyEdited, &widget, [&widget]() {
        widget.setPropertyModel(singleModel());
    });

    auto* editor = lineEditor(widget, QStringLiteral("Name"));
    QVERIFY(editor);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("HostRefresh"));
    QTest::keyClick(editor, Qt::Key_Return);

    QTRY_COMPARE(target->editCount, 1);
    QTest::qWait(20);

    QVERIFY(widget.editorFor(QStringLiteral("Name")) != nullptr);
    QVERIFY(widget.isVisible());
}

void TestPropertiesPanel::escapeCancelsInlineEdit()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());

    auto* editor = lineEditor(widget, QStringLiteral("Name"));
    QVERIFY(editor);
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("ShouldNotApply"));
    QTest::keyClick(editor, Qt::Key_Escape);

    QCOMPARE(target->editCount, 0);
    QCOMPARE(editor->text(), QStringLiteral("Line 27"));
}

void TestPropertiesPanel::multiSelectionShowsMixedValue()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    PropertyModel model;
    model.typeName = QStringLiteral("Multiple Selection");
    model.hasSelection = true;
    model.items
        << makeItem(
               QStringLiteral("General"), QStringLiteral("Name"), QStringLiteral("—"), false, PropertyEditType::ReadOnly)
        << makeItem(
               QStringLiteral("General"), QStringLiteral("Type"), QStringLiteral("—"), false, PropertyEditType::ReadOnly)
        << makeItem(QStringLiteral("Selection"),
               QStringLiteral("Count"),
               QStringLiteral("2"),
               false,
               PropertyEditType::ReadOnly);
    widget.setPropertyModel(model);

    auto* nameValue = readOnlyValue(widget, QStringLiteral("Name"));
    QVERIFY(nameValue);
    QCOMPARE(nameValue->text(), QStringLiteral("—"));
    QCOMPARE(widget.propertyModel().typeName, QStringLiteral("Multiple Selection"));

    auto* title = widget.findChild<QLabel*>(QStringLiteral("PropertyInspectorTitle"));
    QVERIFY(title);
    QCOMPARE(title->text(), QStringLiteral("Multiple Selection"));
}

void TestPropertiesPanel::sectionsExpandedByDefaultAndCollapsible()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();
    QCoreApplication::processEvents();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());
    QCoreApplication::processEvents();

    auto* generalBody = sectionBody(widget, QStringLiteral("General"));
    auto* layerBody = sectionBody(widget, QStringLiteral("Layer"));
    QVERIFY(generalBody);
    QVERIFY(layerBody);
    QVERIFY(generalBody->isVisibleTo(&widget));
    QVERIFY(layerBody->isVisibleTo(&widget));

    auto* layerHeader = sectionHeader(widget, QStringLiteral("Layer"));
    QVERIFY(layerHeader);
    QTest::mouseClick(layerHeader, Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(!layerBody->isVisibleTo(&widget));

    QTest::mouseClick(layerHeader, Qt::LeftButton);
    QCoreApplication::processEvents();
    QVERIFY(layerBody->isVisibleTo(&widget));
}

void TestPropertiesPanel::lockedKeepsValuesVisibleButDisablesEditors()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();

    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setLocked(true);
    widget.setPropertyModel(singleModel());

    auto* editor = lineEditor(widget, QStringLiteral("Name"));
    QVERIFY(editor);
    QCOMPARE(editor->text(), QStringLiteral("Line 27"));
    QVERIFY(!editor->isEnabled());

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

    auto* inspector = panel.findChild<PropertyInspectorWidget*>();
    QVERIFY(inspector);

    auto* nameEdit = lineEditor(*inspector, QStringLiteral("Name"));
    QVERIFY(nameEdit);
    QCOMPARE(nameEdit->text(), QStringLiteral("Line 27"));

    // 兼容旧回归基线的顶层 Object 行
    auto* objectValue = readOnlyValue(*inspector, QStringLiteral("Object"));
    QVERIFY(objectValue);
    QCOMPARE(objectValue->text(), QStringLiteral("Line"));
}

void TestPropertiesPanel::panelEmptyState()
{
    Apr::PropertiesPanelWidget panel;
    panel.resize(340, 560);
    panel.show();

    panel.setPropertyModel(PropertyModel());

    auto* inspector = panel.findChild<PropertyInspectorWidget*>();
    QVERIFY(inspector);
    QVERIFY(inspector->editorFor(QStringLiteral("Name")) == nullptr);
}

void TestPropertiesPanel::diagnosticAlignment()
{
    PropertyInspectorWidget widget;
    widget.resize(360, 560);
    widget.show();
    auto target = std::make_shared<FakeEditTarget>();
    widget.setEditTarget(target);
    widget.setPropertyModel(singleModel());
    QCoreApplication::processEvents();

    const auto dump = [&widget](const char* tag) {
        qInfo("---- %s", tag);
        for (const QString& cat : { QStringLiteral("General"), QStringLiteral("Geometry"), QStringLiteral("Layer") })
        {
            auto* header = sectionHeader(widget, cat);
            if (!header)
            {
                continue;
            }
            auto* body = sectionBody(widget, cat);
            qInfo("header[%s] x=%d w=%d text='%s' visible=%d bodyVisible=%d", qPrintable(cat),
                header->mapTo(&widget, QPoint(0, 0)).x(), header->width(), qPrintable(header->text()),
                header->isVisibleTo(&widget), body && body->isVisibleTo(&widget));
            auto* title = widget.findChild<QLabel*>(QStringLiteral("PropertySectionTitle::") + cat);
            auto* arrow = widget.findChild<QLabel*>(QStringLiteral("PropertySectionArrow::") + cat);
            if (title && arrow)
            {
                qInfo("  title[%s] x=%d text='%s'  arrow[%s] x=%d", qPrintable(cat),
                    title->mapTo(&widget, QPoint(0, 0)).x(), qPrintable(title->text()), qPrintable(arrow->text()),
                    arrow->mapTo(&widget, QPoint(0, 0)).x());
            }
        }
        for (const QString& name : { QStringLiteral("Name"), QStringLiteral("Type"),
                 QStringLiteral("Total Length"), QStringLiteral("Layer Name") })
        {
            auto* label = widget.findChild<QLabel*>(QStringLiteral("PropertyLabel::") + name);
            if (label)
            {
                qInfo("label[%s] x=%d w=%d", qPrintable(name), label->mapTo(&widget, QPoint(0, 0)).x(), label->width());
            }
        }
    };

    dump("expanded");
    QTest::mouseClick(sectionHeader(widget, QStringLiteral("Geometry")), Qt::LeftButton);
    QCoreApplication::processEvents();
    dump("collapsed geometry");
    widget.grab().save(QStringLiteral("/tmp/pi_alignment.png"));
}

QTEST_MAIN(TestPropertiesPanel)
#include "tstPropertiesPanel.moc"
