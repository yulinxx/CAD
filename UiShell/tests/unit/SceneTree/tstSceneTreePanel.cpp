/**
 * @file tstSceneTreePanel.cpp
 * @brief 场景树面板 Vis 列回归：可见状态呈现、勾选绘制与点击切换。
 *
 * 覆盖两层：
 *   - 模型契约：Vis 列必须暴露 Qt::CheckStateRole，且取值等于图元实际可见状态；
 *   - 控件行为：Vis 列必须真实绘制勾选指示器（列内像素随状态变化），
 *     且点击指示器会发出显隐请求（宿主据此改场景并重绘画布）。
 *
 * 背景：Qt 的 macOS 样式不为条目视图绘制勾选框（PE_IndicatorItemViewItemCheck 无输出），
 * 面板改为自绘指示器；本用例锁定“列内确有内容且随状态变化”，防止再次退化。
 */

#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QAbstractItemModel>
#include <QHeaderView>
#include <QImage>
#include <QTreeView>

#include "UI/Documents/SceneTreeModel2D.h"
#include "UI/Documents/SceneTreeModel3D.h"
#include "SceneTreePanel.h"

namespace
{
    constexpr int kVisRole = Qt::UserRole + 2;

    /// 两行扁平拓扑：行 0 的可见状态由用例控制，行 1 固定不可见。
    SceneTreeTopology2D flatTopology()
    {
        SceneTreeTopology2D topo;
        topo.topLevel = { SceneTreeRow2D{ 1, false }, SceneTreeRow2D{ 2, false } };
        return topo;
    }

    SceneTreeRowMeta2D rowMeta(qint64 id, bool firstRowVisible)
    {
        SceneTreeRowMeta2D meta;
        meta.displayName = QStringLiteral("Entity-%1").arg(id);
        meta.typeName = QStringLiteral("Line");
        meta.visible = (id == 1) ? firstRowVisible : false;
        return meta;
    }

    /// 单元格内与背景色差异明显的像素数（判定“列内是否有可感知内容”）。
    int nonBackgroundPixels(const QImage& image, const QRect& rect, const QColor& background)
    {
        const QRect clipped = rect.intersected(image.rect());
        int count = 0;
        for (int y = clipped.top(); y <= clipped.bottom(); ++y)
        {
            for (int x = clipped.left(); x <= clipped.right(); ++x)
            {
                const QColor pixel = image.pixelColor(x, y);
                const int delta = qAbs(pixel.red() - background.red())
                    + qAbs(pixel.green() - background.green())
                    + qAbs(pixel.blue() - background.blue());
                if (delta > 24)
                {
                    ++count;
                }
            }
        }
        return count;
    }

    QPoint indicatorCenter(const QTreeView& view, const QModelIndex& index)
    {
        const QRect cell = view.visualRect(index);
        // 指示器由委托画在单元格左侧（左内边距 6）。
        return QPoint(cell.left() + 12, cell.center().y());
    }
}  // namespace

class SceneTreePanelTest final : public QObject
{
    Q_OBJECT

private slots:
    void visColumnExposesCheckState2D();
    void visColumnExposesCheckState3D();
    void visColumnRendersCheckState2D();
    void visColumnRendersCheckState3D();
    void visColumnRendersEveryRow3D();
    void clickingIndicatorRequestsVisibility2D();
    void clickingIndicatorRequestsVisibility3D();
};

void SceneTreePanelTest::visColumnExposesCheckState2D()
{
    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode2D(flatTopology(), [](qint64 id, bool /*isGroup*/) { return rowMeta(id, true); },
        [](qint64 /*groupId*/) { return QVector<SceneTreeRow2D>{}; });

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model != nullptr);

    QCOMPARE(model->columnCount(), 3);
    QCOMPARE(model->headerData(0, Qt::Horizontal, Qt::DisplayRole).toString(), QStringLiteral("Vis"));
    QCOMPARE(model->rowCount(), 2);

    const QModelIndex row0 = model->index(0, 0);
    const QModelIndex row1 = model->index(1, 0);
    QVERIFY(row0.isValid() && row1.isValid());

    // Vis 列必须等于图元实际可见状态。
    QVERIFY(row0.data(Qt::CheckStateRole).isValid());
    QCOMPARE(row0.data(Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Checked));
    QCOMPARE(row1.data(Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Unchecked));
    QCOMPARE(row0.data(kVisRole).toBool(), true);
    QCOMPARE(row1.data(kVisRole).toBool(), false);

    // 必须可勾选，且列宽可见。
    QVERIFY(model->flags(row0) & Qt::ItemIsUserCheckable);
    QVERIFY(model->flags(row1) & Qt::ItemIsUserCheckable);
    QVERIFY(view->columnWidth(0) > 0);
}

void SceneTreePanelTest::visColumnExposesCheckState3D()
{
    SceneTreeModel3D data;
    SceneTreeNode3D visibleNode;
    visibleNode.id = QStringLiteral("11");
    visibleNode.displayName = QStringLiteral("Mesh-A");
    visibleNode.typeName = QStringLiteral("Mesh");
    visibleNode.visible = true;
    SceneTreeNode3D hiddenNode;
    hiddenNode.id = QStringLiteral("12");
    hiddenNode.displayName = QStringLiteral("Mesh-B");
    hiddenNode.typeName = QStringLiteral("Mesh");
    hiddenNode.visible = false;
    data.nodes = { visibleNode, hiddenNode };

    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode3D(data);

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model != nullptr);
    QCOMPARE(model->rowCount(), 2);

    const QModelIndex row0 = model->index(0, 0);
    const QModelIndex row1 = model->index(1, 0);
    QCOMPARE(row0.data(Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Checked));
    QCOMPARE(row1.data(Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Unchecked));
    QVERIFY(model->flags(row0) & Qt::ItemIsUserCheckable);
    QVERIFY(view->columnWidth(0) > 0);
}

void SceneTreePanelTest::visColumnRendersCheckState2D()
{
    bool firstRowVisible = true;
    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode2D(flatTopology(),
        [&firstRowVisible](qint64 id, bool /*isGroup*/) { return rowMeta(id, firstRowVisible); },
        [](qint64 /*groupId*/) { return QVector<SceneTreeRow2D>{}; });
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model);

    // 行 0 无子节点，Vis 列内不该有展开箭头：列内像素只可能来自勾选指示器。
    const QModelIndex index = model->index(0, 0);
    const QRect cell = view->visualRect(index);
    QVERIFY2(cell.isValid() && cell.width() > 0, "Vis column cell has no visible rect");

    const QColor background = view->viewport()->palette().color(QPalette::Base);
    const QImage checkedShot = view->viewport()->grab().toImage();
    QVERIFY2(nonBackgroundPixels(checkedShot, cell, background) > 0,
        "Vis column is blank: no check indicator was painted");

    // 切换为不可见：同一格必须随之重绘（勾选框从选中变为未选中）。
    firstRowVisible = false;
    QVERIFY(model->setData(index, Qt::Unchecked, Qt::CheckStateRole));
    const QImage uncheckedShot = view->viewport()->grab().toImage();
    QVERIFY2(checkedShot.copy(cell) != uncheckedShot.copy(cell),
        "Vis column did not repaint after the visibility state changed");
}

void SceneTreePanelTest::visColumnRendersCheckState3D()
{
    SceneTreeModel3D data;
    SceneTreeNode3D node;
    node.id = QStringLiteral("21");
    node.displayName = QStringLiteral("Mesh-A");
    node.typeName = QStringLiteral("Mesh");
    node.visible = true;
    data.nodes = { node };

    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode3D(data);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model);

    const QModelIndex index = model->index(0, 0);
    const QRect cell = view->visualRect(index);
    QVERIFY2(cell.isValid() && cell.width() > 0, "Vis column cell has no visible rect");

    const QColor background = view->viewport()->palette().color(QPalette::Base);
    const QImage checkedShot = view->viewport()->grab().toImage();
    QVERIFY2(nonBackgroundPixels(checkedShot, cell, background) > 0,
        "Vis column is blank: no check indicator was painted");

    QVERIFY(model->setData(index, Qt::Unchecked, Qt::CheckStateRole));
    const QImage uncheckedShot = view->viewport()->grab().toImage();
    QVERIFY2(checkedShot.copy(cell) != uncheckedShot.copy(cell),
        "Vis column did not repaint after the visibility state changed");
}

void SceneTreePanelTest::visColumnRendersEveryRow3D()
{
    // 多行回归：macOS 上 PE_IndicatorCheckBox 曾忽略 rect，导致所有行的指示器叠在
    // 视图原点，只有第一行看起来有勾选框。这里逐行断言 Vis 列确有 ink。
    SceneTreeModel3D data;
    for (int i = 0; i < 4; ++i)
    {
        SceneTreeNode3D node;
        node.id = QString::number(100 + i);
        node.displayName = QStringLiteral("Mesh-%1").arg(i);
        node.typeName = QStringLiteral("Mesh");
        node.visible = (i % 2 == 0);  // 勾选/未勾选交替，两种状态都要画指示器
        data.nodes.append(node);
    }

    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode3D(data);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model != nullptr);
    QCOMPARE(model->rowCount(), int(data.nodes.size()));

    const QImage shot = view->viewport()->grab().toImage();
    const qreal dpr = shot.devicePixelRatio();
    const auto toPixels = [dpr](const QRect& logical) {
        return QRect(qRound(logical.x() * dpr), qRound(logical.y() * dpr),
            qRound(logical.width() * dpr), qRound(logical.height() * dpr));
    };

    for (int row = 0; row < model->rowCount(); ++row)
    {
        const QRect cell = view->visualRect(model->index(row, 0));
        QVERIFY2(cell.isValid() && cell.width() > 0,
            qPrintable(QStringLiteral("row %1 Vis cell has no visible rect").arg(row)));
        const QRect cellPixels = toPixels(cell).intersected(shot.rect());
        QVERIFY2(cellPixels.width() > 1 && cellPixels.height() > 1,
            qPrintable(QStringLiteral("row %1 Vis cell is outside the viewport").arg(row)));

        // 取本行 cell 右侧空白处作为背景色（隔行换色，不能统一用 palette Base）。
        const QColor background = shot.pixelColor(cellPixels.right() - 2, cellPixels.center().y());
        // 只在本行 cell 内取样：既要求有 ink，也保证 ink 落在本行 cell 内。
        QVERIFY2(nonBackgroundPixels(shot, cellPixels, background) > 0,
            qPrintable(QStringLiteral("row %1 Vis cell is blank: no check indicator was painted").arg(row)));
    }
}

void SceneTreePanelTest::clickingIndicatorRequestsVisibility2D()
{
    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode2D(flatTopology(), [](qint64 id, bool /*isGroup*/) { return rowMeta(id, true); },
        [](qint64 /*groupId*/) { return QVector<SceneTreeRow2D>{}; });
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model);

    QSignalSpy spy(&panel, &Apr::SceneTreePanel::visibilityToggled);

    // 点名称列不应触发显隐（命中区只在指示器上）。
    const QModelIndex nameIndex = model->index(0, 1);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, nameIndex.isValid()
            ? view->visualRect(nameIndex).center() : QPoint(120, 10));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 0, 500);

    // 点 Vis 列指示器：勾选（可见）切换为未勾选（隐藏）。
    const QModelIndex index = model->index(0, 0);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, indicatorCenter(*view, index));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    const QList<QVariant> args = spy.takeFirst();
    QCOMPARE(args.at(0).toString(), QStringLiteral("1"));
    QCOMPARE(args.at(1).toBool(), false);
}

void SceneTreePanelTest::clickingIndicatorRequestsVisibility3D()
{
    SceneTreeModel3D data;
    SceneTreeNode3D node;
    node.id = QStringLiteral("31");
    node.displayName = QStringLiteral("Mesh-A");
    node.typeName = QStringLiteral("Mesh");
    node.visible = true;
    data.nodes = { node };

    Apr::SceneTreePanel panel;
    panel.resize(360, 240);
    panel.setMode3D(data);
    panel.show();
    QVERIFY(QTest::qWaitForWindowExposed(&panel));

    auto* view = panel.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model);

    QSignalSpy spy(&panel, &Apr::SceneTreePanel::visibilityToggled);
    const QModelIndex index = model->index(0, 0);
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, indicatorCenter(*view, index));
    QTRY_COMPARE_WITH_TIMEOUT(spy.count(), 1, 2000);
    const QList<QVariant> args = spy.takeFirst();
    QCOMPARE(args.at(0).toString(), QStringLiteral("31"));
    QCOMPARE(args.at(1).toBool(), false);
    QCOMPARE(model->data(index, Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Unchecked));
}

QTEST_MAIN(SceneTreePanelTest)
#include "tstSceneTreePanel.moc"
