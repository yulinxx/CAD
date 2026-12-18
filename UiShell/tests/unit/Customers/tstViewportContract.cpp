#include <QtTest/QtTest>

#include <QAction>
#include <QPointer>
#include <QWidget>

#include <memory>
#include <vector>

#include "UiCad/Runtime.h"
#include "UiCad/Services.h"

#include "Services/EditHistory.h"
#include "panels/AprilWorkbench.h"
#include "UiCad/Client/PanelServices.h"
#include "../../../../UiCad/ports/DefaultViewportFactory.h"
#include "UiCad/Ports/ICadViewport.h"
#include "../../../../UiCad/ports/RenderViewport2DAdapter.h"
#include "../../../../UiCad/ports/Viewport3DAdapter.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI/Render/UiViewport3D.h"
#endif

using namespace Apr;

namespace
{
    // CadPorts::ICadViewport 替身：记录每次注册，便于验证视口重建后回调是否重挂到新实例。
    struct FakeViewportState
    {
        bool threeD = false;
        int alive = 0;
        int positionBindings = 0;
        int activeToolBindings = 0;
        int selectionCountBindings = 0;
        int selectionChangedBindings = 0;
        CadPorts::ICadViewport::PositionCallback position;
        CadPorts::ICadViewport::ActiveToolCallback activeTool;
        CadPorts::ICadViewport::SelectionCountCallback selectionCount;
        CadPorts::ICadViewport::SelectionChangedCallback selectionChanged;

        void emitPosition(double x, double y)
        {
            if (position)
                position(x, y);
        }
        void emitSelectionCount(int count)
        {
            if (selectionCount)
                selectionCount(count);
        }
        void emitSelectionChanged()
        {
            if (selectionChanged)
                selectionChanged();
        }
    };

    class FakeViewport final : public CadPorts::ICadViewport
    {
    public:
        FakeViewport(bool threeD, QWidget* parent, FakeViewportState* state)
            : m_threeD(threeD), m_state(state)
        {
            m_state->threeD = threeD;
            ++m_state->alive;
            m_widget = new QWidget(parent);
        }

        ~FakeViewport() override { --m_state->alive; }

        QWidget* widget() override { return m_widget; }

        void setPositionCallback(PositionCallback callback) override
        {
            m_state->position = std::move(callback);
            ++m_state->positionBindings;
        }

        void setActiveToolCallback(ActiveToolCallback callback) override
        {
            m_state->activeTool = std::move(callback);
            ++m_state->activeToolBindings;
        }

        void setSelectionCountCallback(SelectionCountCallback callback) override
        {
            m_state->selectionCount = std::move(callback);
            ++m_state->selectionCountBindings;
            if (m_state->selectionCount)
                m_state->selectionCount(0);
        }

        void setSelectionChangedCallback(SelectionChangedCallback callback) override
        {
            m_state->selectionChanged = std::move(callback);
            ++m_state->selectionChangedBindings;
        }

        bool supportsDrawing() const override { return !m_threeD; }
        bool supportsMeasure() const override { return !m_threeD; }
        bool supportsActiveTool() const override { return !m_threeD; }

        void resetView() override {}
        void zoomToSelection() override {}
        bool setDrawingEnabled(bool) override { return !m_threeD; }
        bool setMeasureMode(bool) override { return !m_threeD; }
        bool setActiveTool(const QString&) override { return !m_threeD; }

    private:
        bool m_threeD = false;
        FakeViewportState* m_state = nullptr;
        QPointer<QWidget> m_widget;
    };

    class FakeViewportFactory final : public CadPorts::IViewportFactory
    {
    public:
        std::unique_ptr<CadPorts::ICadViewport> create2D(QWidget* parent) override { return create(false, parent); }
        std::unique_ptr<CadPorts::ICadViewport> create3D(QWidget* parent) override { return create(true, parent); }

        FakeViewportState& last() { return *m_states.back(); }

        int aliveCount() const
        {
            int count = 0;
            for (const auto& state : m_states)
                count += state->alive;
            return count;
        }

    private:
        std::unique_ptr<CadPorts::ICadViewport> create(bool threeD, QWidget* parent)
        {
            auto state = std::make_unique<FakeViewportState>();
            m_states.push_back(std::move(state));
            return std::make_unique<FakeViewport>(threeD, parent, m_states.back().get());
        }

        std::vector<std::unique_ptr<FakeViewportState>> m_states;
    };
}  // namespace

// 契约回归：2D 支持绘图/测量/活动工具，3D 显式报告不支持（能力查询与意图下发一致），
// 坐标与选中数量回调在注册后立即可用，视口控件销毁后适配器不再解引用它。
class UiViewportContractTest : public QObject
{
    Q_OBJECT

private slots:
    void realAdaptersReportCapabilities();
    void borrowedThreeDServicesReachCreatedViewport();
    void workbenchRebindsCallbacksAcrossKindSwitches();
    void nullServicesKeepAprilPortsSafe();
};

void UiViewportContractTest::realAdaptersReportCapabilities()
{
    {
        CadPorts::RenderViewport2DAdapter adapter(nullptr);
        QVERIFY(adapter.supportsDrawing());
        QVERIFY(adapter.supportsMeasure());
        QVERIFY(adapter.supportsActiveTool());
        QVERIFY(adapter.setDrawingEnabled(true));
        QVERIFY(adapter.setMeasureMode(true));

        int countCalls = 0;
        int lastCount = -1;
        adapter.setSelectionCountCallback([&](int count) {
            ++countCalls;
            lastCount = count;
        });
        QCOMPARE(countCalls, 1);   // 注册即补一次当前值
        QCOMPARE(lastCount, 0);

        adapter.setPositionCallback([](double, double) {});
        adapter.setActiveToolCallback([](const QString&) {});

        QWidget* widget = adapter.widget();
        QVERIFY(widget);
        delete widget;   // 模拟外壳重建中心视图
        QCOMPARE(adapter.widget(), nullptr);
        QVERIFY(!adapter.setDrawingEnabled(true));
        QVERIFY(!adapter.setMeasureMode(true));
        QVERIFY(!adapter.setActiveTool(QStringLiteral("LineTool")));
    }

#if BUILD_UI3D
    {
        CadPorts::Viewport3DAdapter adapter(nullptr);
        QVERIFY(!adapter.supportsDrawing());
        QVERIFY(!adapter.supportsMeasure());
        QVERIFY(!adapter.supportsActiveTool());
        QVERIFY(!adapter.setDrawingEnabled(true));
        QVERIFY(!adapter.setMeasureMode(true));
        QVERIFY(!adapter.setActiveTool(QStringLiteral("LineTool")));

        int countCalls = 0;
        adapter.setSelectionCountCallback([&](int) { ++countCalls; });
        QCOMPARE(countCalls, 1);

        // 能转发的能力允许注册；没有渲染控件时注册也不会崩溃。
        adapter.setPositionCallback([](double, double) {});
        adapter.setSelectionChangedCallback([]() {});

        QWidget* widget = adapter.widget();
        QVERIFY(widget);
        delete widget;
        QCOMPARE(adapter.widget(), nullptr);
    }
#endif
}

void UiViewportContractTest::borrowedThreeDServicesReachCreatedViewport()
{
#if BUILD_UI3D
    Eg::SceneManager3D scene;
    CadPorts::Viewport3DServices services(&scene);
    QVERIFY(services.isValid());

    CadPorts::DefaultViewportFactory factory;
    factory.setServices3D(&services);
    std::unique_ptr<CadPorts::ICadViewport> viewport = factory.create3D(nullptr);
    QVERIFY(viewport);
    auto* adapter = dynamic_cast<CadPorts::Viewport3DAdapter*>(viewport.get());
    QVERIFY(adapter);
    QVERIFY(adapter->raw());
    QCOMPARE(adapter->raw()->sceneManager(), &scene);
    QVERIFY(adapter->hasBoundRenderWidget());

    // 适配器先解绑服务，再回收没有父控件的隐藏 Viewport3D。
    QWidget* widget = adapter->widget();
    viewport.reset();
    delete widget;
#endif
}

// 2D → 3D → 2D → 3D：每次重建都换新适配器，回调必须重挂到新实例；
// 旧适配器随重建销毁，最终 workbench 析构后不残留。
void UiViewportContractTest::workbenchRebindsCallbacksAcrossKindSwitches()
{
#if BUILD_UI3D
    FakeViewportFactory factory;
    {
        AprilWorkbench workbench;
        workbench.setViewportFactory(&factory);

        int positionCalls = 0;
        double lastX = 0.0;
        double lastY = 0.0;
        int activeToolCalls = 0;
        int selectionCountCalls = 0;
        int lastSelectionCount = -1;
        int selectionChangedCalls = 0;

        workbench.setPositionSink([&](double x, double y) {
            ++positionCalls;
            lastX = x;
            lastY = y;
        });
        workbench.setActiveToolCallback([&](const QString&) { ++activeToolCalls; });
        workbench.setSelectionCountSink([&](int count) {
            ++selectionCountCalls;
            lastSelectionCount = count;
        });
        workbench.setSelectionChangedSink([&]() { ++selectionChangedCalls; });

        QWidget host;

        // ---- 2D ----
        workbench.setViewportKind(ViewportKind::TwoD);
        QWidget* widget2D = workbench.createCenterView(&host);
        QVERIFY(widget2D);
        FakeViewportState& first2D = factory.last();
        QVERIFY(!first2D.threeD);
        QCOMPARE(first2D.positionBindings, 1);
        QCOMPARE(first2D.activeToolBindings, 1);
        QCOMPARE(first2D.selectionCountBindings, 1);
        QCOMPARE(first2D.selectionChangedBindings, 1);
        QCOMPARE(selectionCountCalls, 1);   // 2D 注册即回调当前选中数

        first2D.emitPosition(3.0, 4.0);
        QCOMPARE(positionCalls, 1);
        QCOMPARE(lastX, 3.0);
        QCOMPARE(lastY, 4.0);
        first2D.emitSelectionChanged();
        QCOMPARE(selectionChangedCalls, 1);

        // ---- 切 3D：旧控件先被外壳销毁，再创建新视口 ----
        delete widget2D;
        workbench.setViewportKind(ViewportKind::ThreeD);
        QWidget* widget3D = workbench.createCenterView(&host);
        QVERIFY(widget3D);
        FakeViewportState& first3D = factory.last();
        QVERIFY(first3D.threeD);
        QCOMPARE(factory.aliveCount(), 1);   // 旧适配器已随重建销毁
        QCOMPARE(first3D.positionBindings, 1);
        QCOMPARE(first3D.activeToolBindings, 0);   // 3D 不支持活动工具，不注册空实现
        QCOMPARE(first3D.selectionCountBindings, 1);
        QCOMPARE(first3D.selectionChangedBindings, 1);
        QCOMPARE(selectionCountCalls, 2);

        // ---- 切回 2D ----
        delete widget3D;
        workbench.setViewportKind(ViewportKind::TwoD);
        QWidget* widget2DAgain = workbench.createCenterView(&host);
        QVERIFY(widget2DAgain);
        FakeViewportState& second2D = factory.last();
        QVERIFY(!second2D.threeD);
        QCOMPARE(factory.aliveCount(), 1);
        QCOMPARE(second2D.positionBindings, 1);
        QCOMPARE(second2D.activeToolBindings, 1);
        QCOMPARE(second2D.selectionCountBindings, 1);
        QCOMPARE(second2D.selectionChangedBindings, 1);

        // ---- 再切 3D：再次重挂，旧回调不会串到新视口 ----
        delete widget2DAgain;
        workbench.setViewportKind(ViewportKind::ThreeD);
        QWidget* widget3DAgain = workbench.createCenterView(&host);
        QVERIFY(widget3DAgain);
        FakeViewportState& second3D = factory.last();
        QVERIFY(second3D.threeD);
        QCOMPARE(factory.aliveCount(), 1);
        QCOMPARE(second3D.positionBindings, 1);
        QCOMPARE(second3D.activeToolBindings, 0);
        QCOMPARE(second3D.selectionCountBindings, 1);
        QCOMPARE(second3D.selectionChangedBindings, 1);

        const int positionCallsBefore = positionCalls;
        second3D.emitPosition(10.0, 20.0);
        QCOMPARE(positionCalls, positionCallsBefore + 1);
        QCOMPARE(lastX, 10.0);
        QCOMPARE(lastY, 20.0);
        second3D.emitSelectionCount(7);
        QCOMPARE(lastSelectionCount, 7);

        delete widget3DAgain;
    }
    // workbench 析构后不应残留适配器。
    QCOMPARE(factory.aliveCount(), 0);
#else
    QSKIP("BUILD_UI3D=OFF: 3D viewport is not compiled; skip the 2D/3D lifecycle case");
#endif
}

// 未装配的 Runtime 返回 NullServices：April 的端口适配层必须容忍空服务，
// 且 IEditHistory 的状态必须驱动菜单动作的可用性。
void UiViewportContractTest::nullServicesKeepAprilPortsSafe()
{
    CadUi::Runtime* runtime = CadUi::createRuntime();
    QVERIFY(runtime);

    // build() 之前 services() 是 NullServices：引用始终有效。
    CadUi::Services& services = runtime->services();
    {
        AprilWorkbench workbench;
        workbench.setViewportFactory(&services.view().viewportFactory());

        QVERIFY(!services.view().isAvailable());

        auto property = CadUi::createPropertyPanelAdapter(services);
        const PropertyModel model = property->buildPropertyModel({});
        QVERIFY(!model.hasSelection);
        QVERIFY(!property->createEditTarget({}));

        auto selection = CadUi::createSelectionPanelAdapter(services);
        std::unique_ptr<CadUi::ISelectionSubscription> subscription = selection->subscribeSelectionChanged([] {});
        Q_UNUSED(subscription);
        QVERIFY(selection->selectedEntityIds().isEmpty());
        selection->setSelectedEntityIds({});
        selection->notifySelectionChanged();

        auto layer = CadUi::createLayerPanelAdapter(services);
        layer->setCurrentLayer(0);
        layer->applyLayerActivation(0);
    }
    CadUi::destroyRuntime(runtime);

    // history().canUndo() 与菜单动作可用性一一对应（QAction 状态由历史状态同步）。
    bool canUndo = false;
    CadUi::EditHistory history(
        [&] { return canUndo; },
        [] { return false; },
        [] {},
        [] {},
        nullptr);

    QAction undoAction;
    const auto syncAction = [&] { undoAction.setEnabled(history.canUndo()); };
    syncAction();
    QVERIFY(!undoAction.isEnabled());
    canUndo = true;
    syncAction();
    QVERIFY(undoAction.isEnabled());
}

QTEST_MAIN(UiViewportContractTest)

#include "tstViewportContract.moc"
