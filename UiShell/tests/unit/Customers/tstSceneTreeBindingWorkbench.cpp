/**
 * @file tstSceneTreeBindingWorkbench.cpp
 * @brief 场景树绑定按工作台解耦回归（S3）。
 *
 * 迁移后绑定只消费 SceneTreeDataSource + CadUi::SceneTreePanel：
 *  - 3D-only 时无需 2D 文档即可刷新；
 *  - 2D/3D 切换只改变刷新路径；
 *  - 3D 数据源失效（等价视口服务销毁）后场景树仍安全存活并可恢复。
 */

#include <QtTest/QtTest>

#include <QAbstractItemModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QTreeView>
#include <QWidget>

#include <memory>

#include "TestHelpers.h"
#include "UiShell/Assembly/IRegionContainer.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"

#include "UiCad/Kit/SceneTreePanel.h"
#include "UiCad/Client/SceneTreeBinding.h"
#include "UiCad/Client/SceneTreeDataSource.h"

namespace
{
class SceneTreePanelFactory final : public AA::IWidgetFactory
{
public:
    QWidget* create(const AA::PanelCreateRequest& info) override
    {
        auto* panel = new CadUi::SceneTreePanel();
        panel->setObjectName(info.strPanelId);
        return panel;
    }
};

QByteArray sceneProfileJson()
{
    const QJsonArray regions{
        QJsonObject{ { QStringLiteral("id"), QStringLiteral("right") },
            { QStringLiteral("type"), QStringLiteral("RightDock") } }
    };
    const QJsonArray panels{
        QJsonObject{ { QStringLiteral("id"), QStringLiteral("scene") },
            { QStringLiteral("factory"), QStringLiteral("test.scene") },
            { QStringLiteral("area"), QStringLiteral("right.main") },
            { QStringLiteral("defaultVisible"), true } }
    };
    return AA::test::makeProfileJson(QStringLiteral("scene.tree"), regions,
        QJsonObject(), QJsonArray(), panels);
}

struct Fixture
{
    SceneTreePanelFactory factory;
    AA::test::FakeWidgetFactoryRegistry registry;
    AA::test::FakeCenterViewProvider center;
    AA::ApiPtr<AA::IShellRuntime> runtime;
    CadUi::SceneTreePanel* panel = nullptr;

    Fixture()
    {
        registry.registerFactory(QStringLiteral("test.scene"), &factory);
        AA::ShellServices services;
        services.widgetReg = &registry;
        services.centerView = &center;
        runtime = AA::test::buildRuntime(sceneProfileJson(), services);
        AA::IRegionContainer* container = runtime
            ? runtime->regionContainerForPanel(QStringLiteral("scene"))
            : nullptr;
        if (container)
            panel = qobject_cast<CadUi::SceneTreePanel*>(container->panelWidget(QStringLiteral("scene")));
    }

    QAbstractItemModel* model() const
    {
        auto* view = panel ? panel->findChild<QTreeView*>() : nullptr;
        return view ? view->model() : nullptr;
    }
};

SceneTreeModel3D makeOneNodeModel()
{
    SceneTreeNode3D node;
    node.id = QStringLiteral("mesh-1");
    node.displayName = QStringLiteral("Body");
    node.typeName = QStringLiteral("Mesh");

    SceneTreeModel3D model;
    model.nodes.append(node);
    model.totalCount = 1;
    return model;
}

class Static3DSource final : public CadUi::SceneTreeDataSource
{
public:
    bool isValid() const override { return m_valid; }

    void refresh(CadUi::SceneTreePanel& panel) override
    {
        ++refreshes;
        panel.setMode3D(m_valid ? makeOneNodeModel() : SceneTreeModel3D{});
    }

    void setValid(bool valid) { m_valid = valid; }

    int refreshes = 0;

private:
    bool m_valid = true;
};

class CountingSource final : public CadUi::SceneTreeDataSource
{
public:
    bool isValid() const override { return m_valid; }

    void refresh(CadUi::SceneTreePanel&) override { ++refreshes; }

    bool applyIncremental(CadUi::SceneTreePanel&) override
    {
        ++incrementalRefreshes;
        return true;
    }

    void setValid(bool valid) { m_valid = valid; }

    int refreshes = 0;
    int incrementalRefreshes = 0;

private:
    bool m_valid = true;
};
}  // namespace

class SceneTreeBindingWorkbenchTest final : public QObject
{
    Q_OBJECT

private slots:
    void threeDOnlyAttachRefreshesWithoutTwoD();
    void switchingWorkbenchesRefreshesCurrentSource();
    void survivesThreeDMonitorDestruction();
};

void SceneTreeBindingWorkbenchTest::threeDOnlyAttachRefreshesWithoutTwoD()
{
    Fixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY2(fixture.runtime->lastError().isEmpty(), qPrintable(fixture.runtime->lastError()));
    QVERIFY(fixture.panel);

    auto source = std::make_unique<Static3DSource>();
    CadUi::SceneTreeBinding binding;
    binding.setThreeD(true);
    // 没有 ApplicationCompositionRoot / 2D 文档：只注入 3D 数据源也必须可用。
    binding.attach(nullptr, std::move(source), fixture.runtime.get());

    QTRY_VERIFY(fixture.panel->mode() == CadUi::SceneTreePanel::Mode::Mode3D);
    QAbstractItemModel* model = fixture.model();
    QVERIFY(model);
    QTRY_COMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 1).data().toString(), QStringLiteral("Body"));

    binding.detach();
}

void SceneTreeBindingWorkbenchTest::switchingWorkbenchesRefreshesCurrentSource()
{
    Fixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.panel);

    auto source2D = std::make_unique<CountingSource>();
    auto source3D = std::make_unique<CountingSource>();
    CountingSource* twoD = source2D.get();
    CountingSource* threeD = source3D.get();

    CadUi::SceneTreeBinding binding;
    binding.attach(std::move(source2D), std::move(source3D), fixture.runtime.get());

    QTRY_VERIFY(twoD->refreshes >= 1);
    const int twoDRefreshes = twoD->refreshes;

    binding.setThreeD(true);
    QTRY_VERIFY(threeD->refreshes >= 1);
    const int threeDRefreshes = threeD->refreshes;

    // 同形态再次设置也应刷新；绑定不重复订阅，只走当前数据源。
    binding.setThreeD(true);
    QVERIFY(threeD->refreshes > threeDRefreshes);

    binding.setThreeD(false);
    QVERIFY(twoD->refreshes > twoDRefreshes);

    binding.detach();
    const int afterDetach = twoD->refreshes;
    binding.setThreeD(true);
    QCOMPARE(twoD->refreshes, afterDetach);
}

void SceneTreeBindingWorkbenchTest::survivesThreeDMonitorDestruction()
{
    Fixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.panel);

    auto source = std::make_unique<Static3DSource>();
    Static3DSource* sourcePtr = source.get();

    CadUi::SceneTreeBinding binding;
    binding.setThreeD(true);
    binding.attach(nullptr, std::move(source), fixture.runtime.get());

    QTRY_VERIFY(fixture.panel->mode() == CadUi::SceneTreePanel::Mode::Mode3D);
    QAbstractItemModel* model = fixture.model();
    QVERIFY(model);
    QTRY_COMPARE(model->rowCount(), 1);

    // 模拟 3D 视口服务销毁：数据源失效时树切换为空模型，不得崩溃。
    sourcePtr->setValid(false);
    binding.setThreeD(true);
    model = fixture.model();
    QVERIFY(model);
    QTRY_COMPARE(model->rowCount(), 0);

    // 视口服务恢复后同一绑定继续可用。
    sourcePtr->setValid(true);
    binding.setThreeD(true);
    model = fixture.model();
    QVERIFY(model);
    QTRY_COMPARE(model->rowCount(), 1);

    binding.detach();
}

QTEST_MAIN(SceneTreeBindingWorkbenchTest)

#include "tstSceneTreeBindingWorkbench.moc"
