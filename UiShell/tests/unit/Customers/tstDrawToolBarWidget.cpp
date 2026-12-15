#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QToolButton>

#include "panels/DrawToolBarWidget.h"

namespace
{
    QAction* makeTool(const QString& name, const QString& toolName)
    {
        auto* action = new QAction(name, nullptr);
        action->setCheckable(true);
        action->setProperty("toolName", toolName);
        return action;
    }

    QToolButton* compositeButton(Apr::DrawToolBarWidget& bar)
    {
        const auto buttons = bar.findChildren<QToolButton*>();
        for (QToolButton* button : buttons)
        {
            if (button->objectName() != QStringLiteral("selectPanModeToggle"))
                return button;
        }
        return nullptr;
    }
}  // namespace

class DrawToolBarWidgetTest : public QObject
{
    Q_OBJECT

private slots:
    void buildsButtonsPerAction();
    void highlightFollowsSelectActionCheckedState();
    void panModeUsesPanActionAndKeepsSelectHighlight();
    void uncheckedSelectActionClearsHighlight();
    void selectPanToggleCallbacksWired();
    void modeToggleButtonOverlapsIconNotSideBySide();
    void defaultIsSelectClickTogglesPan();
    void clickWhenSelectActionUncheckedSelectsWithoutTogglingPan();
    void menuPanFromOtherToolSelectsThenEnablesPan();
};

void DrawToolBarWidgetTest::buildsButtonsPerAction()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    QAction* line = makeTool(QStringLiteral("Line"), QStringLiteral("LineTool"));
    bar.setToolActions({ select, line });

    const auto buttons = bar.findChildren<QToolButton*>();
    QCOMPARE(buttons.size(), 2);
    delete select;
    delete line;
}

// 高亮的唯一事实源是 selectAction 的勾选态：动作被菜单/快捷键/视口回写改变时，
// 复合按钮必须自行同步，不需要外部再注入工具名。
void DrawToolBarWidgetTest::highlightFollowsSelectActionCheckedState()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bar.setPanModeToggleCallback([]() {});
    bar.setIsPanModeCallback([]() { return false; });
    select->setChecked(true);
    bar.setToolActions({ select });

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);
    QVERIFY(main->isChecked());

    select->setChecked(false);
    QVERIFY(!main->isChecked());

    select->setChecked(true);
    QVERIFY(main->isChecked());

    delete select;
}

void DrawToolBarWidgetTest::panModeUsesPanActionAndKeepsSelectHighlight()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bar.setPanModeToggleCallback([]() {});
    bar.setIsPanModeCallback([]() { return true; });
    select->setChecked(true);
    bar.setToolActions({ select });
    bar.updateHighlight();

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);
    QVERIFY(main->isChecked());
    delete select;
}

void DrawToolBarWidgetTest::uncheckedSelectActionClearsHighlight()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    QAction* line = makeTool(QStringLiteral("Line"), QStringLiteral("LineTool"));
    bar.setPanModeToggleCallback([]() {});
    bar.setIsPanModeCallback([]() { return false; });
    select->setChecked(false);
    line->setChecked(true);
    bar.setToolActions({ select, line });

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);
    QVERIFY(!main->isChecked());
    delete select;
    delete line;
}

void DrawToolBarWidgetTest::selectPanToggleCallbacksWired()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    int panToggles = 0;
    bar.setPanModeToggleCallback([&panToggles]() { ++panToggles; });
    bar.setIsPanModeCallback([]() { return false; });
    select->setChecked(true);
    bar.setToolActions({ select });

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);
    main->click();
    QTRY_COMPARE(panToggles, 1);
    delete select;
}

// 需求1：小切换按钮与图标重叠，不并排占位；不再用 Qt MenuButtonPopup 侧边箭头。
void DrawToolBarWidgetTest::modeToggleButtonOverlapsIconNotSideBySide()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bar.setPanModeToggleCallback([]() {});
    bar.setIsPanModeCallback([]() { return false; });
    select->setChecked(true);
    bar.setToolActions({ select });

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);

    QToolButton* toggle = main->findChild<QToolButton*>(QStringLiteral("selectPanModeToggle"));
    QVERIFY(toggle != nullptr);
    QCOMPARE(toggle->parentWidget(), main);          // 子控件叠在主按钮上
    QVERIFY(main->menu() == nullptr);                // 不再用 Qt 侧边菜单箭头（MenuButtonPopup）

    bar.show();
    bar.resize(200, 200);
    QCoreApplication::processEvents();
    // 小按钮在主按钮内部右下角，与图标重叠，不并排扩展宽度
    QVERIFY(toggle->geometry().left() >= 0);
    QVERIFY(toggle->geometry().right() <= main->width());
    QVERIFY(toggle->geometry().bottom() <= main->height());
    QVERIFY(toggle->geometry().right() > main->width() / 2);
    QVERIFY(toggle->geometry().bottom() > main->height() / 2);

    delete select;
}

// 需求2：默认选择；点击复合按钮在选择/移动之间切换（平移态不影响 Select 工具高亮）。
void DrawToolBarWidgetTest::defaultIsSelectClickTogglesPan()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bool pan = false;
    int toggles = 0;
    bar.setPanModeToggleCallback([&pan, &toggles]() { pan = !pan; ++toggles; });
    bar.setIsPanModeCallback([&pan]() { return pan; });
    select->setChecked(true);                   // 默认选择
    bar.setToolActions({ select });

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);
    QVERIFY(main->isChecked());                 // 默认选择高亮

    main->click();                              // 点击 -> 移动
    QCOMPARE(toggles, 1);
    QVERIFY(pan);
    QCoreApplication::processEvents();
    QVERIFY(main->isChecked());                 // 平移态仍属于选择工具，保持高亮

    main->click();                              // 点击 -> 选择
    QCOMPARE(toggles, 2);
    QVERIFY(!pan);
    QVERIFY(main->isChecked());

    delete select;
}

// 从其他工具切回复合按钮：只恢复选择工具并高亮，不切换选择/移动态。
void DrawToolBarWidgetTest::clickWhenSelectActionUncheckedSelectsWithoutTogglingPan()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    QAction* line = makeTool(QStringLiteral("Line"), QStringLiteral("LineTool"));
    QActionGroup group(nullptr);
    group.setExclusive(true);
    group.addAction(select);
    group.addAction(line);
    line->setChecked(true);                     // 当前在画线工具

    int panToggles = 0;
    bar.setPanModeToggleCallback([&panToggles]() { ++panToggles; });
    bar.setIsPanModeCallback([]() { return false; });
    bar.setToolActions({ select, line });

    QToolButton* main = compositeButton(bar);
    QVERIFY(main);
    QVERIFY(!main->isChecked());

    main->click();                              // 应回到 Select，而不是切换平移
    QCOMPARE(panToggles, 0);
    QVERIFY(select->isChecked());
    QVERIFY(!line->isChecked());
    QVERIFY(main->isChecked());

    delete select;
    delete line;
}

// 复合按钮下拉菜单选 Pan：应先把活动工具切回 Select，再开启平移（否则平移不会真正生效）。
void DrawToolBarWidgetTest::menuPanFromOtherToolSelectsThenEnablesPan()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    QAction* line = makeTool(QStringLiteral("Line"), QStringLiteral("LineTool"));
    QActionGroup group(nullptr);
    group.setExclusive(true);
    group.addAction(select);
    group.addAction(line);
    line->setChecked(true);

    bool pan = false;
    bar.setPanModeToggleCallback([&pan]() { pan = !pan; });
    bar.setIsPanModeCallback([&pan]() { return pan; });
    bar.setToolActions({ select, line });

    QMenu* menu = bar.findChild<QMenu*>();
    QVERIFY(menu != nullptr);
    QCOMPARE(menu->actions().size(), 2);
    menu->actions().at(1)->trigger();           // Pan

    QVERIFY(select->isChecked());
    QVERIFY(!line->isChecked());
    QVERIFY(pan);
    QVERIFY(compositeButton(bar)->isChecked());

    delete select;
    delete line;
}

QTEST_MAIN(DrawToolBarWidgetTest)
#include "tstDrawToolBarWidget.moc"
