#include <QtTest/QtTest>

#include <QAction>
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
}

class DrawToolBarWidgetTest : public QObject
{
    Q_OBJECT

private slots:
    void buildsButtonsPerAction();
    void highlightsSelectTool();
    void panModeUsesPanActionAndHighlights();
    void nonSelectToolClearsSelectHighlight();
    void selectPanToggleCallbacksWired();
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

void DrawToolBarWidgetTest::highlightsSelectTool()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bar.setPanModeToggleCallback([]() { return false; });
    bar.setIsPanModeCallback([]() { return false; });
    bar.setToolActions({ select });
    bar.setCurrentToolName(QStringLiteral("SelectTool"));

    const auto buttons = bar.findChildren<QToolButton*>();
    QVERIFY(!buttons.isEmpty());
    QVERIFY(buttons.first()->isChecked());
    delete select;
}

void DrawToolBarWidgetTest::panModeUsesPanActionAndHighlights()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bar.setPanModeToggleCallback([]() { return true; });
    bar.setIsPanModeCallback([]() { return true; });
    bar.setToolActions({ select });
    bar.setCurrentToolName(QStringLiteral("SelectTool"));
    bar.updateHighlight();

    const auto buttons = bar.findChildren<QToolButton*>();
    QVERIFY(!buttons.isEmpty());
    QVERIFY(buttons.first()->isChecked());
    delete select;
}

void DrawToolBarWidgetTest::nonSelectToolClearsSelectHighlight()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    bar.setPanModeToggleCallback([]() { return false; });
    bar.setIsPanModeCallback([]() { return false; });
    bar.setToolActions({ select });
    bar.setCurrentToolName(QStringLiteral("LineTool"));

    const auto buttons = bar.findChildren<QToolButton*>();
    QVERIFY(!buttons.isEmpty());
    QVERIFY(!buttons.first()->isChecked());
    delete select;
}

void DrawToolBarWidgetTest::selectPanToggleCallbacksWired()
{
    Apr::DrawToolBarWidget bar;
    QAction* select = makeTool(QStringLiteral("Select"), QStringLiteral("SelectTool"));
    int panToggles = 0;
    bar.setPanModeToggleCallback([&panToggles]() { ++panToggles; return true; });
    bar.setIsPanModeCallback([]() { return false; });
    bar.setToolActions({ select });
    bar.setCurrentToolName(QStringLiteral("SelectTool"));

    const auto buttons = bar.findChildren<QToolButton*>();
    QVERIFY(!buttons.isEmpty());
    buttons.first()->click();
    QTRY_COMPARE(panToggles, 1);
    delete select;
}

QTEST_MAIN(DrawToolBarWidgetTest)
#include "tstDrawToolBarWidget.moc"
