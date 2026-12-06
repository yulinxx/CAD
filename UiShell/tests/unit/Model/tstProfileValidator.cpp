/**
 * @file tstProfileValidator.cpp
 * @brief ProfileValidator 单元测试：profile 模型跨字段一致性校验
 *
 * 覆盖 UiShell/src/Model/Profile/ProfileValidator.cpp 的全部分支。
 * 注意：Parser 负责 strId 唯一性与基础字段校验，本层只收集“最终状态”诊断。
 */
#include <QtTest/QtTest>

#include <QList>
#include <QString>

#include "Model/Profile/ProfileModel.h"
#include "Model/Profile/ProfileValidator.h"
#include "UiShell/Contract/Diagnostic.h"

using namespace AA;

namespace
{
    // 最小合法模型：profileId + 一个 CenterView 区域 + 一个子区域，无面板
    ProfileModel validModel()
    {
        ProfileModel model;
        model.strProfileId = QStringLiteral("test-profile");

        RegionSpec region;
        region.strId = QStringLiteral("center");
        region.type = RegionType::CenterView;

        PaneAreaSpec area;
        area.strId = QStringLiteral("main");
        region.paneAreas.append(area);

        model.regions.append(region);
        return model;
    }

    PanelSpec validPanel(const QString& id = QStringLiteral("panel"))
    {
        PanelSpec panel;
        panel.strId = id;
        panel.factory = QStringLiteral("SomeFactory");
        panel.paneAreaId = QStringLiteral("main");  // 指向 validModel 里的子区域
        return panel;
    }

    int countLevel(const QList<Diagnostic>& diagnostics, Diagnostic::Level level)
    {
        int n = 0;
        for (const Diagnostic& d : diagnostics)
        {
            if (d.level == level)
                ++n;
        }
        return n;
    }

    bool hasDiagnostic(const QList<Diagnostic>& diagnostics, Diagnostic::Level level, const QString& jsonPath)
    {
        for (const Diagnostic& d : diagnostics)
        {
            if (d.level == level && d.strJsonPath == jsonPath)
                return true;
        }
        return false;
    }
}  // namespace

class TstProfileValidator : public QObject
{
    Q_OBJECT

private slots:
    void validMinimalModel_producesNoDiagnostics();
    void validModelWithPanel_producesNoDiagnostics();

    void missingProfileId_isError();
    void noRegions_isErrorAndNoCenterViewWarning();
    void regionWithoutAreas_isError();
    void noCenterView_isWarningOnly();

    void panelIdRequired_isError();
    void duplicatePanelId_isError();
    void panelFactoryRequired_isError();
    void panelAreaRequired_isError();
    void panelUnknownArea_isError();
    void multiplePanelsInSameArea_areAllowed();
};

void TstProfileValidator::validMinimalModel_producesNoDiagnostics()
{
    const QList<Diagnostic> diagnostics = ProfileValidator::validate(validModel());
    QVERIFY2(diagnostics.isEmpty(), qPrintable(diagnostics.isEmpty() ? QString() : diagnostics.first().strMsg));
}

void TstProfileValidator::validModelWithPanel_producesNoDiagnostics()
{
    ProfileModel model = validModel();
    model.panels.append(validPanel());

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 0);
}

void TstProfileValidator::missingProfileId_isError()
{
    ProfileModel model = validModel();
    model.strProfileId.clear();

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().level, Diagnostic::Level::Error);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.profileId"));
}

void TstProfileValidator::noRegions_isErrorAndNoCenterViewWarning()
{
    ProfileModel model = validModel();
    model.regions.clear();

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    // error: at least one region is required
    QVERIFY(hasDiagnostic(diagnostics, Diagnostic::Level::Error, QStringLiteral("$.regions")));
    // warning: no CenterView region declared
    QVERIFY(hasDiagnostic(diagnostics, Diagnostic::Level::Warning, QStringLiteral("$.regions")));
    QCOMPARE(countLevel(diagnostics, Diagnostic::Level::Error), 1);
    QCOMPARE(countLevel(diagnostics, Diagnostic::Level::Warning), 1);
}

void TstProfileValidator::regionWithoutAreas_isError()
{
    ProfileModel model = validModel();
    model.regions.first().paneAreas.clear();  // 区域仍是 CenterView，保证 hasCenterView

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().level, Diagnostic::Level::Error);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.regions[0].areas"));
}

void TstProfileValidator::noCenterView_isWarningOnly()
{
    ProfileModel model = validModel();
    model.regions.first().type = RegionType::LeftDock;  // 不再有 CenterView

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().level, Diagnostic::Level::Warning);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.regions"));
    QCOMPARE(countLevel(diagnostics, Diagnostic::Level::Error), 0);
}

void TstProfileValidator::panelIdRequired_isError()
{
    ProfileModel model = validModel();
    PanelSpec panel = validPanel();
    panel.strId.clear();
    model.panels.append(panel);

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.panels[0].id"));
}

void TstProfileValidator::duplicatePanelId_isError()
{
    ProfileModel model = validModel();
    model.panels.append(validPanel(QStringLiteral("dup")));
    model.panels.append(validPanel(QStringLiteral("dup")));

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().level, Diagnostic::Level::Error);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.panels[1].id"));  // 第二次出现报错
}

void TstProfileValidator::panelFactoryRequired_isError()
{
    ProfileModel model = validModel();
    PanelSpec panel = validPanel();
    panel.factory.clear();
    model.panels.append(panel);

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.panels[0].factory"));
}

void TstProfileValidator::panelAreaRequired_isError()
{
    ProfileModel model = validModel();
    PanelSpec panel = validPanel();
    panel.paneAreaId.clear();
    model.panels.append(panel);

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.panels[0].area"));
}

void TstProfileValidator::panelUnknownArea_isError()
{
    ProfileModel model = validModel();
    PanelSpec panel = validPanel();
    panel.paneAreaId = QStringLiteral("no-such-area");
    model.panels.append(panel);

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 1);
    QCOMPARE(diagnostics.first().strJsonPath, QStringLiteral("$.panels[0].area"));
}

void TstProfileValidator::multiplePanelsInSameArea_areAllowed()
{
    ProfileModel model = validModel();
    model.panels.append(validPanel(QStringLiteral("a")));
    model.panels.append(validPanel(QStringLiteral("b")));

    const QList<Diagnostic> diagnostics = ProfileValidator::validate(model);
    QCOMPARE(diagnostics.size(), 0);
}

QTEST_GUILESS_MAIN(TstProfileValidator)
#include "tstProfileValidator.moc"
