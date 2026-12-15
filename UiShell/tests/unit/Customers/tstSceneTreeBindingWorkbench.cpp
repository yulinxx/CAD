/**
 * @file tstSceneTreeBindingWorkbench.cpp
 * @brief 场景树绑定按工作台解耦回归（S3）。
 *
 * 覆盖：
 *  - 没有 2D 文档时仍能 attach 并按 3D 场景刷新；
 *  - 2D/3D 切换只改变刷新路径，不重复订阅观察者；
 *  - 3D 视口服务（监视器）销毁后，树仍可安全存活和刷新。
 */

#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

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

#include "Engine3D/AprEntity/AprMeshEntity.h"
#include "Engine3D/Edit/SceneWriteGateway3D.h"
#include "Engine3D/SceneManager3D.h"
#include "panels/SceneTreePanel.h"
#include "UI3D/Service/SceneMonitor3D.h"

#include "ports/SceneTreeBinding.h"
#include "ports/SceneTreeDataSource.h"

namespace
{
    class SceneTreePanelFactory final : public AA::IWidgetFactory
    {
    public:
        QWidget* create(const AA::PanelCreateRequest& info) override
        {
            auto* panel = new Apr::SceneTreePanel();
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
        Apr::SceneTreePanel* panel = nullptr;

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
                panel = qobject_cast<Apr::SceneTreePanel*>(container->panelWidget(QStringLiteral("scene")));
        }

        QAbstractItemModel* model() const
        {
            auto* view = panel ? panel->findChild<QTreeView*>() : nullptr;
            return view ? view->model() : nullptr;
        }
    };

    std::unique_ptr<Eg::AprMeshEntity> makeTriangleMesh(const char* name)
    {
        auto mesh = std::make_unique<Eg::AprMeshEntity>(name);
        mesh->vertices = { { 0.f, 0.f, 0.f }, { 1.f, 0.f, 0.f }, { 0.f, 1.f, 0.f } };
        mesh->normals = mesh->vertices;
        return mesh;
    }

    // 订阅计数替身：只关心绑定层是否重复订阅，不依赖真实场景。
    // 计数放在数据源外部，绑定 detach 销毁数据源后仍可断言。
    struct CountingState
    {
        int subscribes = 0;
        int unsubscribes = 0;
        int refreshes = 0;
        int incrementalRefreshes = 0;
    };

    class CountingSource final : public Apr::SceneTreeDataSource
    {
    public:
        explicit CountingSource(CountingState& state)
            : m_state(state)
        {
        }

        bool isValid() const override { return true; }

        void subscribe() override { ++m_state.subscribes; }
        void unsubscribe() override { ++m_state.unsubscribes; }

        void refresh(Apr::SceneTreePanel&) override { ++m_state.refreshes; }

        bool applyIncremental(Apr::SceneTreePanel&) override
        {
            ++m_state.incrementalRefreshes;
            return true;
        }

        void emitChanged() { notifyChanged(); }

    private:
        CountingState& m_state;
    };
}  // namespace

class SceneTreeBindingWorkbenchTest final : public QObject
{
    Q_OBJECT

private slots:
    void threeDOnlyAttachRefreshesWithoutTwoD();
    void switchingWorkbenchesKeepsSingleSubscription();
    void survivesThreeDMonitorDestruction();
};

void SceneTreeBindingWorkbenchTest::threeDOnlyAttachRefreshesWithoutTwoD()
{
    Fixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY2(fixture.runtime->lastError().isEmpty(), qPrintable(fixture.runtime->lastError()));
    QVERIFY(fixture.panel);

    Eg::SceneManager3D scene;
    Eg::SceneWriteGateway3D::addEntity(scene, makeTriangleMesh("Body"));

    SceneMonitor3D monitor;
    monitor.watch(&scene);

    Apr::SceneTreeBinding binding;
    binding.setThreeD(true);
    // 没有 ApplicationCompositionRoot / 2D 文档：只注入 3D 数据源也必须可用。
    binding.attach(nullptr, Apr::makeSceneTreeDataSource3D(&scene, &monitor), fixture.runtime.get());

    QTRY_VERIFY(fixture.panel->mode() == Apr::SceneTreePanel::Mode::Mode3D);
    QAbstractItemModel* model = fixture.model();
    QVERIFY(model);
    QTRY_COMPARE(model->rowCount(), 1);
    QCOMPARE(model->index(0, 1).data().toString(), QStringLiteral("Body"));

    binding.detach();
}

void SceneTreeBindingWorkbenchTest::switchingWorkbenchesKeepsSingleSubscription()
{
    Fixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.panel);

    CountingState twoDState;
    CountingState threeDState;
    auto source2D = std::make_unique<CountingSource>(twoDState);
    auto source3D = std::make_unique<CountingSource>(threeDState);
    CountingSource* twoD = source2D.get();

    Apr::SceneTreeBinding binding;
    binding.attach(std::move(source2D), std::move(source3D), fixture.runtime.get());

    QCOMPARE(twoDState.subscribes, 1);
    QCOMPARE(threeDState.subscribes, 1);
    QTRY_VERIFY(twoDState.refreshes >= 1);  // 面板已挂载并完成首次 2D 刷新

    for (int i = 0; i < 4; ++i)
    {
        binding.setThreeD(true);
        binding.setThreeD(false);
    }

    // 切换只改变刷新路径，观察者不得重复注册。
    QCOMPARE(twoDState.subscribes, 1);
    QCOMPARE(threeDState.subscribes, 1);
    QCOMPARE(twoDState.unsubscribes, 0);
    QCOMPARE(threeDState.unsubscribes, 0);

    const int threeDRefreshes = threeDState.refreshes;
    binding.setThreeD(true);
    QVERIFY(threeDState.refreshes > threeDRefreshes);

    const int twoDRefreshes = twoDState.refreshes;
    binding.setThreeD(false);
    QVERIFY(twoDState.refreshes > twoDRefreshes);

    // 场景变更走合并刷新：2D 数据源支持增量时不应升级为整树重建。
    twoD->emitChanged();
    QTRY_VERIFY(twoDState.incrementalRefreshes >= 1);

    binding.detach();
    QCOMPARE(twoDState.unsubscribes, 1);
    QCOMPARE(threeDState.unsubscribes, 1);
}

void SceneTreeBindingWorkbenchTest::survivesThreeDMonitorDestruction()
{
    Fixture fixture;
    QVERIFY(fixture.runtime);
    QVERIFY(fixture.panel);

    Eg::SceneManager3D scene;
    Eg::SceneWriteGateway3D::addEntity(scene, makeTriangleMesh("Body"));

    auto monitor = std::make_unique<SceneMonitor3D>();
    monitor->watch(&scene);

    Apr::SceneTreeBinding binding;
    binding.setThreeD(true);
    binding.attach(nullptr, Apr::makeSceneTreeDataSource3D(&scene, monitor.get()), fixture.runtime.get());

    QTRY_VERIFY(fixture.panel->mode() == Apr::SceneTreePanel::Mode::Mode3D);
    QAbstractItemModel* model = fixture.model();
    QVERIFY(model);
    QTRY_COMPARE(model->rowCount(), 1);

    // 模拟 3D 视口服务销毁：监视器没了，场景与树仍应安全存活。
    monitor.reset();

    binding.setThreeD(true);
    QCOMPARE(model->rowCount(), 1);

    // 没有 2D 数据源时切回 2D 也不得崩溃；切回 3D 后树仍可刷新。
    binding.setThreeD(false);
    binding.setThreeD(true);
    QTRY_VERIFY(fixture.panel->mode() == Apr::SceneTreePanel::Mode::Mode3D);
    QTRY_COMPARE(model->rowCount(), 1);

    binding.detach();
}

QTEST_MAIN(SceneTreeBindingWorkbenchTest)

#include "tstSceneTreeBindingWorkbench.moc"
