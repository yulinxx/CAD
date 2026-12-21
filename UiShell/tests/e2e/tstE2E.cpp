/**
 * @file tstE2E.cpp
 * @brief April 真实 GUI 回归网（M1）
 *
 * 约束：
 *   - 必须使用真实窗口（cocoa / xcb / windows），禁止 offscreen；无显示环境时明确失败。
 *   - 不修改生产行为；刷新计数是只读诊断接口。
 *   - 事件/计数驱动等待，不使用固定 sleep。
 *
 * 覆盖：拾取命中、坐标换算、缩放/平移、选择集、菜单命令、属性面板读写、渲染提交时序。
 * 基线：UI_E2E_BASELINE_DIR/april-baseline.json；设置 UI_E2E_UPDATE_BASELINE=1 可重录。
 */

#include <QtTest/QtTest>

#include <QAction>
#include <QToolBar>
#include <QAbstractItemModel>
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QModelIndex>
#include <QMouseEvent>
#include <QEvent>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QStringList>
#include <QTreeView>
#include <QVector>
#include <QWheelEvent>
#include <QWindow>

#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QMimeData>
#include <QTemporaryDir>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <vector>

#include "UiShell/Assembly/HostWindow.h"
#include "UiShell/Assembly/IShellRuntime.h"
#include "UiShell/Assembly/ShellServices.h"
#include "UiShell/Contract/CustomerModule.h"
#include "UiShell/Contract/DialogRegistry.h"
#include "UiShell/Contract/FeatureFlag.h"
#include "UiShell/Contract/IApiObject.h"
#include "UiShell/Contract/IRuntimeBinding.h"
#include "UiShell/Contract/WidgetFactory.h"
#include "UiDialogs/AboutDialogs.h"

#include "UI/Documents/SceneDocument2D.h"
#include "UI/Widgets/PropertyInspectorWidget.h"
#include "UI/Render/Camera2D.h"
#include "UI/Render/RenderViewport2D.h"
#include "UI/Render/SceneRefreshCoordinator.h"
#include "UI/Services/ISelectionService.h"
#include "UI2D/StatusBar/StatusBar.h"
#include "RenderWidget.h"

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Environment/SceneEnvironment.h"
#include "Engine2D/Interaction/GridSnapManager.h"
#include "Engine/AprEntity/AprEntity.h"
#include "Engine2D/AprEntity/AprLine.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine/Edit/IUndoRedoManager.h"
#include "UI/Documents/SceneTreeBuilder2D.h"
#include "UI2D/DrawTools/ITool.h"
#include "UI2D/DrawTools/ToolManager.h"
#include "Ut/Vec.h"
#include "Log/AprLogger.h"

#include "UiCad/Ports/ICadViewport.h"
#include "../../../UiCad/ports/RenderViewport2DAdapter.h"
#include "../../../UiCad/ports/Viewport3DAdapter.h"

#if BUILD_UI3D
#include "UI/Render/UiViewport3D.h"
#include "Engine3D/SceneManager3D.h"
#endif

using namespace AA;

namespace
{
    constexpr int kWaitMs = 10000;
    constexpr double kNumberTolerance = 1.0e-3;

    QString baselineFilePath()
    {
        return QString::fromUtf8(UI_E2E_BASELINE_DIR) + QStringLiteral("/april-baseline.json");
    }

    QString actualFilePath()
    {
        return QString::fromUtf8(UI_E2E_ACTUAL_DIR) + QStringLiteral("/e2e-actual.json");
    }

    QJsonObject readJsonObject(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
        {
            return {};
        }
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        return doc.isObject() ? doc.object() : QJsonObject{};
    }

    void writeJsonObject(const QString& path, const QJsonObject& object)
    {
        QDir().mkpath(QFileInfo(path).absolutePath());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        {
            return;
        }
        file.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    }

    QString compareJson(const QString& path, const QJsonValue& expected, const QJsonValue& actual)
    {
        if (expected.type() != actual.type())
        {
            return QStringLiteral("%1: type mismatch (expected %2, actual %3)")
                .arg(path)
                .arg(static_cast<int>(expected.type()))
                .arg(static_cast<int>(actual.type()));
        }

        if (expected.isObject())
        {
            const QJsonObject e = expected.toObject();
            const QJsonObject a = actual.toObject();
            for (const QString& key : e.keys())
            {
                if (!a.contains(key))
                {
                    return QStringLiteral("%1.%2: missing").arg(path, key);
                }
                const QString error = compareJson(path + QLatin1Char('.') + key, e.value(key), a.value(key));
                if (!error.isEmpty())
                {
                    return error;
                }
            }
            for (const QString& key : a.keys())
            {
                if (!e.contains(key))
                {
                    return QStringLiteral("%1.%2: unexpected").arg(path, key);
                }
            }
            return {};
        }

        if (expected.isArray())
        {
            const QJsonArray e = expected.toArray();
            const QJsonArray a = actual.toArray();
            if (e.size() != a.size())
            {
                return QStringLiteral("%1: array size mismatch (%2 vs %3)").arg(path).arg(e.size()).arg(a.size());
            }
            for (int i = 0; i < e.size(); ++i)
            {
                const QString error = compareJson(QStringLiteral("%1[%2]").arg(path).arg(i), e.at(i), a.at(i));
                if (!error.isEmpty())
                {
                    return error;
                }
            }
            return {};
        }

        if (expected.isDouble())
        {
            const double diff = std::fabs(expected.toDouble() - actual.toDouble());
            if (diff > kNumberTolerance)
            {
                return QStringLiteral("%1: numeric mismatch (expected %2, actual %3)")
                    .arg(path)
                    .arg(expected.toDouble(), 0, 'g', 12)
                    .arg(actual.toDouble(), 0, 'g', 12);
            }
            return {};
        }

        if (expected.isBool() && expected.toBool() != actual.toBool())
        {
            return QStringLiteral("%1: bool mismatch").arg(path);
        }

        if (expected.isString() && expected.toString() != actual.toString())
        {
            return QStringLiteral("%1: string mismatch (expected '%2', actual '%3')")
                .arg(path, expected.toString(), actual.toString());
        }

        return {};
    }

    bool menuContainsAction(const QMenu* menu, const QAction* action)
    {
        if (!menu)
        {
            return false;
        }
        for (const QAction* item : menu->actions())
        {
            if (item == action)
            {
                return true;
            }
            if (item->menu() && menuContainsAction(item->menu(), action))
            {
                return true;
            }
        }
        return false;
    }

    bool menuBarContainsAction(const QMenuBar* bar, const QAction* action)
    {
        if (!bar)
        {
            return false;
        }
        for (const QAction* item : bar->actions())
        {
            if (item == action)
            {
                return true;
            }
            if (item->menu() && menuContainsAction(item->menu(), action))
            {
                return true;
            }
        }
        return false;
    }

    void sendMouse(QWidget* widget, QEvent::Type type, const QPoint& local, Qt::MouseButton button,
                   Qt::MouseButtons buttons, Qt::KeyboardModifiers modifiers = Qt::NoModifier)
    {
        const QPoint global = widget->mapToGlobal(local);
        QMouseEvent event(type, QPointF(local), QPointF(global), button, buttons, modifiers);
        QApplication::sendEvent(widget, &event);
    }
}  // namespace

class E2ETest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void e2e01PickingHit();
    void e2e02CoordinateConversion();
    void e2e03ZoomAndPan();
    void e2e04SelectionSet();
    void e2e05MenuCommand();
    void e2e06PropertyPanelReadWrite();
    void e2e07RenderSubmitTiming();
    void e2e08WindowResize();
    void e2e09UndoRedoChain();
    void e2e10SceneScale();
    void e2e11EscapeCancelDraw();
    void e2e12RealCursorCoordinateMapping();
    void e2e13TreeIncrementalAndFullRefresh();
    void e2e15PickingBoundaries();
    void e2e16ZoomAnchorAndLimits();
    void e2e17PanScreenWorldConsistency();
    void e2e18BoxSelectionDirection();
    void e2e19ShiftAdditiveAndInvert();
    void e2e20SelectionSurvivalDeleteUndo();
    void e2e21SceneTreeVisColumn();
    void e2e22ShiftAdditiveOnOverlapAndEmpty();
    void e2e23SelectionSyncInspectorAndTree();
    void e2e24DrawingToolChain();
    void e2e25SwitchTo3D();
    void e2e26ThreeDToolbarAndContextMenu();
    void e2e27Shell3DModelingCommands();
    void e2e28FileDropImport();
    void e2e29ImportDialogSelectAndCancel();
    void e2e14PanelOutlivesBinding();
    void cleanupTestCase();

private:
    void resetScene();
    void waitUiSettled();
    QString addLine(const QPointF& start, const QPointF& end);
    QPoint screenPointForWorld(const QPointF& world) const;
    QPoint toRenderWidgetPoint(const QPoint& viewportPoint) const;
    void recordCase(const QString& caseId, const QJsonObject& trace);
    QStringList selectedIds() const;
    QString entityName(const QString& id) const;

    std::unique_ptr<QMainWindow> m_window;
    CustomerModule m_module{};
    ApiPtr<IFeatureFlagStore> m_flags;
    ApiPtr<IWidgetFactoryRegistry> m_widgets;
    ApiPtr<IDialogFactoryRegistry> m_dialogs;
    about::AboutDialogFactory m_aboutFactory;
    ApiPtr<IShellRuntime> m_runtime;
    CadPorts::ICadViewportProvider* m_viewportProvider = nullptr;
    CadPorts::RenderViewport2DAdapter* m_adapter = nullptr;
    RenderViewport2D* m_viewport = nullptr;
    SceneDocument2D* m_document = nullptr;
    ISelectionService* m_selection = nullptr;
    bool m_booted = false;
};

void E2ETest::initTestCase()
{
    const QString platform = QGuiApplication::platformName();
    if (platform == QLatin1String("offscreen") || platform == QLatin1String("minimal") || platform.isEmpty())
    {
        QFAIL("UiE2E requires a real GUI display; refusing to run with QT_QPA_PLATFORM=offscreen/minimal");
    }

    m_window = std::make_unique<QMainWindow>();
    m_window->setWindowTitle(QStringLiteral("April E2E Regression"));
    AprLogger::GetInstance().Initialize("UiE2E", AprLogLevel::Debug, true, false);
    AA::setHostMainWindow(m_window.get());

    m_module = AA::createCustomerModule();
    if (!m_module.owner)
    {
        QFAIL("createCustomerModule returned no owner");
    }

    m_flags.reset(AA::createFeatureFlagStore());
    m_widgets.reset(AA::createWidgetFactoryRegistry());
    m_dialogs.reset(AA::createDialogRegistry());
    if (!m_flags || !m_widgets || !m_dialogs)
    {
        QFAIL("shell registries could not be created");
    }
    m_dialogs->registerFactory(QString::fromLatin1(about::kAboutDlgId), &m_aboutFactory);

    for (const WidgetFactoryBinding& binding : m_module.listWidgetFactoriesBind)
    {
        if (!binding.strFactoryId.isEmpty() && binding.factory)
        {
            m_widgets->registerFactory(binding.strFactoryId, binding.factory);
        }
    }
    for (const DlgFactoryBinding& binding : m_module.listDlgFactoriesBind)
    {
        if (!binding.strDialogId.isEmpty() && binding.factory)
        {
            m_dialogs->registerFactory(binding.strDialogId, binding.factory);
        }
    }

    ShellServices services;
    services.titleBarFactory = m_module.titleBar;
    services.centerView = m_module.centerView;
    services.cmdCatalog = m_module.cmdCatalog;
    services.cmdInvoker = m_module.cmdInvoker;
    services.cmdProfileRegistrar = m_module.cmdProfileRegistrar;
    services.cmdState = m_module.cmdState;
    services.strStyleSeries = m_module.strStyleSeries;
    services.featureFlags = m_flags.get();
    services.widgetReg = m_widgets.get();
    services.dlgReg = m_dialogs.get();
    services.dialogBindings = m_module.listDialogBind;

    m_runtime = ApiPtr<IShellRuntime>(AA::createShellRuntime(services));
    if (!m_runtime)
    {
        QFAIL("createShellRuntime returned null");
    }
    if (m_module.runtimeBinding)
    {
        m_module.runtimeBinding->bindRuntime(m_runtime.get());
    }

    m_window->resize(1200, 800);
    if (!m_runtime->loadFromFile(m_module.strProfilePath))
    {
        QFAIL(qPrintable(QStringLiteral("profile load failed: %1").arg(m_runtime->lastError())));
    }
    if (!m_runtime->attachWindow(m_window.get()))
    {
        QFAIL("attachWindow failed");
    }

    m_window->show();
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->isVisible() && m_window->windowHandle() != nullptr
            && m_window->windowHandle()->isExposed();
    }, kWaitMs));

    m_viewportProvider = dynamic_cast<CadPorts::ICadViewportProvider*>(m_module.centerView);
    QVERIFY2(m_viewportProvider != nullptr, "centerView does not provide CAD viewport diagnostics");
    QTRY_VERIFY_WITH_TIMEOUT(m_viewportProvider->cadViewport() != nullptr, kWaitMs);

    m_adapter = dynamic_cast<CadPorts::RenderViewport2DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(m_adapter != nullptr, "viewport is not RenderViewport2DAdapter");
    m_viewport = m_adapter->raw();
    QVERIFY(m_viewport != nullptr);

    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->isVisible() && m_viewport->width() > 100, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->renderWidget() != nullptr
        && m_viewport->renderWidget()->isInitialized(), kWaitMs);

    m_document = m_viewport->document();
    m_selection = m_viewport->selectionService();
    QVERIFY(m_document != nullptr);
    QVERIFY(m_selection != nullptr);
    QVERIFY(m_viewport->refreshCoordinator() != nullptr);

    m_booted = true;
}

void E2ETest::init()
{
    if (!m_booted)
    {
        return;
    }
    resetScene();
}

void E2ETest::resetScene()
{
    m_selection->clear();
    m_viewport->setActiveTool(QStringLiteral("SelectTool"));
    m_document->clear();
    // 清空撤销栈：每个用例都从「无历史」开始，F8 的连续撤销到空才有确定终点。
    if (SceneEditService* edit = m_document->editService())
    {
        if (IUndoRedoManager* undo = edit->undoManager())
        {
            undo->clear();
        }
    }
    m_viewport->resetView();
    QTRY_COMPARE_WITH_TIMEOUT(m_document->allEntityIdsQ().size(), 0, kWaitMs);
    waitUiSettled();
}

void E2ETest::waitUiSettled()
{
    QTRY_VERIFY_WITH_TIMEOUT(
        m_viewport->refreshCoordinator()->pendingLevel() == UI::SceneRefreshLevel::None, kWaitMs);
}

QString E2ETest::addLine(const QPointF& start, const QPointF& end)
{
    const QString id = m_document->createLine(start, end);
    waitUiSettled();
    m_viewport->zoomToFit();
    waitUiSettled();
    return id;
}

QPoint E2ETest::screenPointForWorld(const QPointF& world) const
{
    const QPointF origin = m_viewport->mapToScene(QPoint(100, 100));
    const QPointF xSample = m_viewport->mapToScene(QPoint(300, 100));
    const QPointF ySample = m_viewport->mapToScene(QPoint(100, 300));
    const double scaleX = (xSample.x() - origin.x()) / 200.0;
    const double scaleY = (ySample.y() - origin.y()) / 200.0;
    if (std::fabs(scaleX) < 1.0e-9 || std::fabs(scaleY) < 1.0e-9)
    {
        return QPoint(-1, -1);
    }
    return QPoint(qRound(100.0 + (world.x() - origin.x()) / scaleX),
        qRound(100.0 + (world.y() - origin.y()) / scaleY));
}

QStringList E2ETest::selectedIds() const
{
    QStringList ids;
    if (m_selection)
    {
        m_selection->visitSelectedIds(
            [](const char* id, void* context) {
                static_cast<QStringList*>(context)->append(QString::fromUtf8(id));
            },
            &ids);
    }
    return ids;
}

QPoint E2ETest::toRenderWidgetPoint(const QPoint& viewportPoint) const
{
    return m_viewport->renderWidget()->mapFromGlobal(m_viewport->mapToGlobal(viewportPoint));
}

QString E2ETest::entityName(const QString& id) const
{
    bool ok = false;
    const Eg::EntityId eid = static_cast<Eg::EntityId>(id.toULongLong(&ok));
    if (!ok || !m_document || !m_document->editService())
    {
        return {};
    }
    Eg::SceneManager* scene = m_document->editService()->sceneManager();
    Eg::AprEntity* entity = scene ? scene->findAprEntityById(eid) : nullptr;
    if (!entity)
    {
        return {};
    }
    return QString::fromUtf8(entity->name() ? entity->name() : "");
}

void E2ETest::recordCase(const QString& caseId, const QJsonObject& trace)
{
    const bool update = qEnvironmentVariableIsSet("UI_E2E_UPDATE_BASELINE");

    QJsonObject actual = readJsonObject(actualFilePath());
    QJsonObject actualCases = actual.value(QStringLiteral("cases")).toObject();
    actualCases.insert(caseId, trace);
    actual.insert(QStringLiteral("cases"), actualCases);
    actual.insert(QStringLiteral("platform"), QGuiApplication::platformName());
    writeJsonObject(actualFilePath(), actual);

    if (update)
    {
        QJsonObject baseline = readJsonObject(baselineFilePath());
        QJsonObject cases = baseline.value(QStringLiteral("cases")).toObject();
        cases.insert(caseId, trace);
        baseline.insert(QStringLiteral("schemaVersion"), 1);
        baseline.insert(QStringLiteral("cases"), cases);
        writeJsonObject(baselineFilePath(), baseline);
        return;
    }

    const QJsonObject baseline = readJsonObject(baselineFilePath());
    const QJsonObject cases = baseline.value(QStringLiteral("cases")).toObject();
    if (!cases.contains(caseId))
    {
        QFAIL(qPrintable(QStringLiteral("missing baseline case '%1' in %2").arg(caseId, baselineFilePath())));
    }
    const QString error = compareJson(caseId, cases.value(caseId), trace);
    if (!error.isEmpty())
    {
        QFAIL(qPrintable(QStringLiteral("baseline mismatch: %1").arg(error)));
    }
}

// E2E-01：在已知图元上真实点击，命中 id 与选择集一致。
void E2ETest::e2e01PickingHit()
{
    const QString id = addLine(QPointF(100, 100), QPointF(300, 100));
    QVERIFY(!id.isEmpty());

    const QPoint hitPoint = screenPointForWorld(QPointF(200, 100));
    QVERIFY(hitPoint.x() >= 0);
    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier, toRenderWidgetPoint(hitPoint));

    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().value(0), id);

    const QString expectedHit = m_document->entityIdAt(QPointF(200, 100));
    QCOMPARE(expectedHit, id);

    QJsonObject trace;
    trace.insert(QStringLiteral("selectedCount"), 1);
    trace.insert(QStringLiteral("selectedMatchesCreated"), true);
    trace.insert(QStringLiteral("documentHitMatchesCreated"), expectedHit == id);
    recordCase(QStringLiteral("E2E-01"), trace);
}

// E2E-02：真实鼠标移动后，状态栏坐标与视口坐标换算一致；屏幕↔世界往返稳定。
void E2ETest::e2e02CoordinateConversion()
{
    addLine(QPointF(0, 0), QPointF(200, 0));

    auto* status = m_window->findChild<StatusBar*>(QStringLiteral("panel:status"));
    QVERIFY(status != nullptr);

    const QPoint p1(400, 300);
    // 注意：这里直接向 renderWidget 投递 MouseMove，**不覆盖**「真实 OS 光标 → 窗口坐标」
    // 这一段（QTest::mouseMove 依赖前台窗口与真实光标位置，未激活时会落到别的窗口）。
    // 本用例只锁定：视口收到 MouseMove 后，坐标换算与状态栏单位文案正确。
    // 真实光标路径由独立的 opt-in 用例 E2E-12（UI_E2E_REAL_CURSOR=1）单独覆盖，不让本用例降级背锅。
    sendMouse(m_viewport->renderWidget(), QEvent::MouseMove, toRenderWidgetPoint(p1), Qt::NoButton, Qt::NoButton);
    // 状态栏必须先给出带单位的真实坐标；初始占位文案 "Position: -" 不算数。
    QTRY_VERIFY_WITH_TIMEOUT(status->positionIndicatorText().contains(QStringLiteral("mm")), kWaitMs);
    const QString text1 = status->positionIndicatorText();

    const QPoint p2(700, 500);
    sendMouse(m_viewport->renderWidget(), QEvent::MouseMove, toRenderWidgetPoint(p2), Qt::NoButton, Qt::NoButton);

    double maxError = 0.0;
    const QVector<QPointF> worlds{
        QPointF(-50.0, 30.0), QPointF(0.0, 0.0), QPointF(80.0, -40.0), QPointF(220.0, 110.0)
    };
    for (const QPointF& world : worlds)
    {
        const QPoint screen = screenPointForWorld(world);
        QVERIFY(screen.x() >= 0);
        const QPointF roundTrip = m_viewport->mapToScene(screen);
        maxError = std::max(maxError, std::hypot(roundTrip.x() - world.x(), roundTrip.y() - world.y()));
    }

    // 归一化为「像素误差」：world 误差 × 相机 zoom 即屏幕像素量化误差，
    // 不随视口尺寸/DPI 变化，避免基线因面板布局改变而漂移。
    const double zoom = std::max(1.0e-9, static_cast<double>(m_viewport->cameraState().zoomX));
    const double pixelError = maxError * zoom;

    QVERIFY2(pixelError < 2.0,
        qPrintable(QStringLiteral("coordinate round-trip pixel error too large: %1 (world=%2 zoom=%3)")
                       .arg(pixelError)
                       .arg(maxError)
                       .arg(zoom)));
    QJsonObject trace;
    // 屏幕坐标取整会随窗口布局/DPI 产生 ~0.1px 级抖动；基线只锁定
    // “往返误差在容差内”这一稳定事实，不记录与具体分辨率绑定的精确值。
    trace.insert(QStringLiteral("roundTripWithinTolerance"), pixelError < 2.0);
    trace.insert(QStringLiteral("statusTextNotEmpty"), !text1.isEmpty());
    trace.insert(QStringLiteral("statusHasUnit"), text1.contains(QStringLiteral("mm")));
    recordCase(QStringLiteral("E2E-02"), trace);
}

// E2E-03：真实滚轮缩放 + 中键拖拽平移，相机状态可预期变化并可复位。
void E2ETest::e2e03ZoomAndPan()
{
    addLine(QPointF(0, 0), QPointF(200, 100));

    const Camera2D before = m_viewport->cameraState();
    const QPoint center = m_viewport->rect().center();
    const QPoint global = m_viewport->mapToGlobal(center);
    QWheelEvent zoomIn(QPointF(center), QPointF(global), QPoint(), QPoint(0, 120),
        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(m_viewport, &zoomIn);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().zoomX > before.zoomX * 1.0001, kWaitMs);
    const double zoomed = m_viewport->cameraState().zoomX;

    QWheelEvent zoomOut(QPointF(center), QPointF(global), QPoint(), QPoint(0, -120),
        Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(m_viewport, &zoomOut);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().zoomX < zoomed, kWaitMs);
    const double zoomedOut = m_viewport->cameraState().zoomX;

    const QPointF panBefore = m_viewport->cameraState().panOffset;
    QWidget* renderWidget = m_viewport->renderWidget();
    const QPoint childCenter = toRenderWidgetPoint(center);
    sendMouse(renderWidget, QEvent::MouseButtonPress, childCenter, Qt::MiddleButton, Qt::MiddleButton);
    sendMouse(renderWidget, QEvent::MouseMove, childCenter + QPoint(80, 50), Qt::NoButton, Qt::MiddleButton);
    sendMouse(renderWidget, QEvent::MouseButtonRelease, childCenter + QPoint(80, 50), Qt::MiddleButton, Qt::NoButton);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().panOffset != panBefore, kWaitMs);

    // 连续快速操作：连发 20 次滚轮，不允许崩溃/NaN，方向必须累积。
    const double rapidBefore = m_viewport->cameraState().zoomX;
    for (int i = 0; i < 20; ++i)
    {
        QWheelEvent rapid(QPointF(center), QPointF(global), QPoint(), QPoint(0, 120),
            Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_viewport, &rapid);
    }
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().zoomX > rapidBefore, kWaitMs);
    const bool rapidStable = std::isfinite(m_viewport->cameraState().zoomX)
        && std::isfinite(m_viewport->cameraState().panOffset.x());

    QJsonObject trace;
    trace.insert(QStringLiteral("zoomInRatio"), zoomed / before.zoomX);
    trace.insert(QStringLiteral("zoomOutLessThanZoomIn"), zoomedOut < zoomed);
    trace.insert(QStringLiteral("panChanged"), m_viewport->cameraState().panOffset != panBefore);
    trace.insert(QStringLiteral("rapidZoomStable"), rapidStable);
    trace.insert(QStringLiteral("rapidZoomGrew"), m_viewport->cameraState().zoomX > rapidBefore);
    recordCase(QStringLiteral("E2E-03"), trace);
}

// E2E-04：真实点击 + Ctrl 点击 + 空白点击 + 全选命令，选择集数量稳定。
void E2ETest::e2e04SelectionSet()
{
    const QString first = addLine(QPointF(0, 0), QPointF(100, 0));
    const QString second = addLine(QPointF(0, 50), QPointF(100, 50));
    const QString third = addLine(QPointF(0, 100), QPointF(100, 100));
    QVERIFY(!first.isEmpty() && !second.isEmpty() && !third.isEmpty());

    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(50, 0))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);

    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::ControlModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(50, 50))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);

    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(50, 300))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);

    auto* status = m_window->findChild<StatusBar*>(QStringLiteral("panel:status"));
    QVERIFY2(status != nullptr, "status panel not found");
    QTRY_VERIFY_WITH_TIMEOUT(status->selectionIndicatorText().isEmpty(), kWaitMs);
    const bool statusEmptyAfterClear = status->selectionIndicatorText().isEmpty();

    m_runtime->invoke(QStringLiteral("edit.select_all"));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 3, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(status->selectionIndicatorText().contains(QStringLiteral("3")), kWaitMs);
    const QString statusAfterSelectAll = status->selectionIndicatorText();

    QJsonObject trace;
    trace.insert(QStringLiteral("afterCtrlClick"), 2);
    trace.insert(QStringLiteral("afterEmptyClick"), 0);
    trace.insert(QStringLiteral("afterSelectAll"), 3);
    trace.insert(QStringLiteral("statusSelectionEmptyAfterClear"), statusEmptyAfterClear);
    trace.insert(QStringLiteral("statusSelectionCountAfterSelectAll"), statusAfterSelectAll);
    recordCase(QStringLiteral("E2E-04"), trace);
}

// E2E-05：菜单动作存在且启用，触发后命令真实生效（全选 + 视图缩放）。
// Zoom 走 MenuController → OperationBus → ViewOperationRegistry → ViewportActionHub
// → RenderViewport2D，覆盖“外壳注入活动视口”这条此前断掉的链路。
void E2ETest::e2e05MenuCommand()
{
    addLine(QPointF(0, 0), QPointF(200, 0));
    addLine(QPointF(0, 50), QPointF(200, 50));
    addLine(QPointF(0, 100), QPointF(200, 100));

    QAction* selectAll = m_runtime->commandAction(QStringLiteral("edit.select_all"));
    QVERIFY2(selectAll != nullptr, "edit.select_all action not found");
    QVERIFY(selectAll->isEnabled());
    auto* menuBar = m_window->findChild<QMenuBar*>(QStringLiteral("msui.menubar"));
    QVERIFY(menuBar != nullptr);
    const bool inMenu = menuBarContainsAction(menuBar, selectAll);

    selectAll->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 3, kWaitMs);

    QAction* zoomIn = m_runtime->commandAction(QStringLiteral("view.zoom_in"));
    QVERIFY2(zoomIn != nullptr, "view.zoom_in action not found");
    QVERIFY2(zoomIn->isEnabled(), "view.zoom_in action is disabled");
    const bool zoomInMenu = menuBarContainsAction(menuBar, zoomIn);

    const double zoomBefore = m_viewport->cameraState().zoomX;
    zoomIn->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().zoomX > zoomBefore, kWaitMs);

    auto* snap = m_viewport->gridSnapManager();
    QVERIFY(snap != nullptr);
    auto* environment = m_viewport->renderWidget() ? m_viewport->renderWidget()->sceneEnvironment() : nullptr;
    QVERIFY(environment != nullptr);
    struct ToggleCase
    {
        const char* commandId;
        bool initial;
        std::function<bool()> read;
    };
    const QVector<ToggleCase> toggles = {
        { "view.grid_visible", environment->settings().grid.visible,
            [snap, environment] { return environment->settings().grid.visible && snap->isGridVisible(); } },
        { "view.snap_enabled", snap->isSnapEnabled(), [snap] { return snap->isSnapEnabled(); } },
        { "view.ortho_mode", snap->isOrthoEnabled(), [snap] { return snap->isOrthoEnabled(); } },
        { "view.angle_snap", snap->isPolarTrackingEnabled(), [snap] { return snap->isPolarTrackingEnabled(); } },
    };
    m_runtime->refreshCommands();
    for (const auto& toggle : toggles)
    {
        QAction* action = m_runtime->commandAction(QString::fromLatin1(toggle.commandId));
        QVERIFY2(action != nullptr, toggle.commandId);
        QVERIFY2(action->isEnabled(), toggle.commandId);
        QVERIFY(action->isCheckable());
        QCOMPARE(action->isChecked(), toggle.initial);
        action->trigger();
        QCOMPARE(toggle.read(), !toggle.initial);
        QTRY_COMPARE(action->isChecked(), !toggle.initial);
        action->trigger();
        QCOMPARE(toggle.read(), toggle.initial);
        QTRY_COMPARE(action->isChecked(), toggle.initial);
    }

    QJsonObject trace;
    trace.insert(QStringLiteral("actionFound"), true);
    trace.insert(QStringLiteral("actionEnabled"), true);
    trace.insert(QStringLiteral("reachableFromMenuBar"), inMenu);
    trace.insert(QStringLiteral("selectedAfterTrigger"), 3);
    trace.insert(QStringLiteral("zoomInActionFound"), true);
    trace.insert(QStringLiteral("zoomInReachableFromMenuBar"), zoomInMenu);
    trace.insert(QStringLiteral("zoomChangedAfterMenu"),
        m_viewport->cameraState().zoomX > zoomBefore);
    recordCase(QStringLiteral("E2E-05"), trace);
}

// E2E-06：场景树选择驱动属性面板读取；双击数值单元格改写属性并落到场景数据。
void E2ETest::e2e06PropertyPanelReadWrite()
{
    const QString id = addLine(QPointF(0, 0), QPointF(200, 0));

    m_runtime->activatePanel(QStringLiteral("scene"));
    m_runtime->activatePanel(QStringLiteral("inspector"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:scene")) != nullptr
            && m_window->findChild<QWidget*>(QStringLiteral("panel:inspector")) != nullptr;
    }, kWaitMs));

    auto* scenePanel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    auto* propsPanel = m_window->findChild<QWidget*>(QStringLiteral("panel:inspector"));
    QVERIFY(scenePanel != nullptr);
    QVERIFY(propsPanel != nullptr);

    auto* sceneView = scenePanel->findChild<QTreeView*>();
    QVERIFY(sceneView != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(sceneView->model() != nullptr && sceneView->model()->rowCount() > 0, kWaitMs);

    const QModelIndex firstRow = sceneView->model()->index(0, 0);
    sceneView->scrollTo(firstRow);
    const QRect rowRect = sceneView->visualRect(firstRow);
    QVERIFY(rowRect.isValid());
    QTest::mouseClick(sceneView->viewport(), Qt::LeftButton, Qt::NoModifier, rowRect.center());

    // 属性面板已迁到 PropertyInspectorWidget：常显行内编辑器，不再是 QTreeWidget。
    auto* inspector = propsPanel->findChild<PropertyInspectorWidget*>();
    QVERIFY(inspector != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);

    auto* nameEditor = qobject_cast<QLineEdit*>(inspector->editorFor(QStringLiteral("Name")));
    QVERIFY(nameEditor != nullptr);
    const QString nameBefore = nameEditor->text();

    const auto* objectLabel = qobject_cast<QLabel*>(inspector->editorFor(QStringLiteral("Object")));
    const QString typeName = objectLabel ? objectLabel->text() : QString();

    QVERIFY(!nameEditor->isReadOnly());
    nameEditor->selectAll();
    QTest::keyClicks(nameEditor, QStringLiteral("E2E_Line"));
    QTest::keyClick(nameEditor, Qt::Key_Return);

    Eg::SceneManager* scene = m_document->editService()->sceneManager();
    QVERIFY(scene != nullptr);
    bool ok = false;
    const Eg::EntityId entityId = static_cast<Eg::EntityId>(id.toULongLong(&ok));
    QVERIFY(ok);
    QTRY_VERIFY_WITH_TIMEOUT(scene->findAprEntityById(entityId) != nullptr, kWaitMs);
    Eg::AprEntity* entity = scene->findAprEntityById(entityId);
    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(entity->name()), QStringLiteral("E2E_Line"), kWaitMs);

    // 程序化选择（图层条「选整层」）也必须刷新属性面板：
    // 属性面板订阅统一选择通知，而不是由某个入口手工补刷新。
    m_selection->clear();
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) == nullptr, kWaitMs);

    m_runtime->activatePanel(QStringLiteral("layers"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:layers")) != nullptr;
    }, kWaitMs));
    auto* layersPanel = m_window->findChild<QWidget*>(QStringLiteral("panel:layers"));
    QVERIFY(layersPanel != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(
        !layersPanel->findChildren<QPushButton*>(QStringLiteral("LayerSwatchButton")).isEmpty(), kWaitMs);

    LayerManager* layers = m_document->editService()->layerManager();
    QVERIFY(layers != nullptr);
    QPushButton* swatch = nullptr;
    for (QPushButton* button : layersPanel->findChildren<QPushButton*>(QStringLiteral("LayerSwatchButton")))
    {
        if (button->property("layerId").toInt() == layers->currentLayerId())
        {
            swatch = button;
            break;
        }
    }
    QVERIFY2(swatch != nullptr, "current layer swatch not found");
    QTest::mouseClick(swatch, Qt::LeftButton);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);

    QJsonObject trace;
    trace.insert(QStringLiteral("typeName"), typeName);
    trace.insert(QStringLiteral("nameItemFound"), inspector->editorFor(QStringLiteral("Name")) != nullptr);
    trace.insert(QStringLiteral("nameBefore"), nameBefore);
    trace.insert(QStringLiteral("nameAfter"), QString::fromUtf8(entity->name()));
    trace.insert(QStringLiteral("editorAppeared"), nameEditor != nullptr);
    recordCase(QStringLiteral("E2E-06"), trace);

    // 就地编辑提交必须走现有撤销栈：Undo 后实体名恢复，程序化重选后面板展示回退值。
    auto* undoEditor = qobject_cast<QLineEdit*>(inspector->editorFor(QStringLiteral("Name")));
    QVERIFY(undoEditor != nullptr);
    const QString undoBefore = undoEditor->text();
    QVERIFY(!undoBefore.isEmpty());
    QVERIFY(undoBefore != QStringLiteral("E2E_Undo"));

    undoEditor->selectAll();
    QTest::keyClicks(undoEditor, QStringLiteral("E2E_Undo"));
    QTest::keyClick(undoEditor, Qt::Key_Return);
    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(entity->name()), QStringLiteral("E2E_Undo"), kWaitMs);

    m_runtime->invoke(QStringLiteral("edit.undo"));
    // 撤销会重建实体索引，旧指针可能失效，按 id 重新解析后再断言。
    QTRY_VERIFY_WITH_TIMEOUT(scene->findAprEntityById(entityId) != nullptr, kWaitMs);
    entity = scene->findAprEntityById(entityId);
    QVERIFY(entity != nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(QString::fromUtf8(entity->name()), undoBefore, kWaitMs);

    m_selection->clear();
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) == nullptr, kWaitMs);
    m_selection->select(id.toUtf8().constData());
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);
    // 每次轮询都重新取编辑器：模型重建会替换控件，不能缓存旧指针。
    auto nameText = [inspector]() -> QString {
        auto* edit = qobject_cast<QLineEdit*>(inspector->editorFor(QStringLiteral("Name")));
        return edit ? edit->text() : QString();
    };
    QTRY_COMPARE_WITH_TIMEOUT(nameText(), undoBefore, kWaitMs);
}

// E2E-07：批量变更合并为一次全量提交；删除走一次增量；待办最终排空。
void E2ETest::e2e07RenderSubmitTiming()
{
    m_viewport->zoomToFit();
    waitUiSettled();

    SceneRefreshCoordinator* coordinator = m_viewport->refreshCoordinator();
    const quint64 full0 = coordinator->executedFullCount();
    const quint64 light0 = coordinator->executedLightCount();
    const quint64 repaint0 = coordinator->executedRepaintCount();

    QStringList ids;
    for (int i = 0; i < 5; ++i)
    {
        ids.append(m_document->createLine(QPointF(0, i * 20.0), QPointF(100, i * 20.0)));
    }
    QTRY_VERIFY_WITH_TIMEOUT(coordinator->executedFullCount() + coordinator->executedLightCount()
        + coordinator->executedRepaintCount() > full0 + light0 + repaint0, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(coordinator->pendingLevel() == UI::SceneRefreshLevel::None, kWaitMs);
    const quint64 afterBatch = coordinator->executedFullCount() + coordinator->executedLightCount()
        + coordinator->executedRepaintCount();
    const quint64 batchDelta = afterBatch - full0 - light0 - repaint0;
    QCOMPARE(batchDelta, static_cast<quint64>(1));

    QVERIFY(!ids.isEmpty());
    const bool removed = m_document->tryRemoveEntity(ids.front());
    QVERIFY(removed);
    QTRY_VERIFY_WITH_TIMEOUT(coordinator->executedFullCount() + coordinator->executedLightCount()
        + coordinator->executedRepaintCount() > afterBatch, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(coordinator->pendingLevel() == UI::SceneRefreshLevel::None, kWaitMs);
    const quint64 deleteDelta = coordinator->executedFullCount() + coordinator->executedLightCount()
        + coordinator->executedRepaintCount() - afterBatch;

    QJsonObject trace;
    trace.insert(QStringLiteral("batchRefreshDelta"), static_cast<double>(batchDelta));
    trace.insert(QStringLiteral("deleteRefreshDelta"), static_cast<double>(deleteDelta));
    trace.insert(QStringLiteral("fullRefreshDelta"), static_cast<double>(coordinator->executedFullCount() - full0));
    trace.insert(QStringLiteral("lightRefreshDelta"), static_cast<double>(coordinator->executedLightCount() - light0));
    trace.insert(QStringLiteral("pendingLevelAfter"), 0);
    trace.insert(QStringLiteral("pendingCurveLodAfter"), static_cast<double>(coordinator->pendingCurveLodCount()));
    recordCase(QStringLiteral("E2E-07"), trace);
}

// E2E-08：窗口 resize 后，区域/面板不丢失，视口坐标换算与拾取仍然成立。
void E2ETest::e2e08WindowResize()
{
    const QSize originalSize = m_window->size();
    const QString target = addLine(QPointF(0, 0), QPointF(200, 0));

    m_window->resize(900, 640);
    QVERIFY(QTest::qWaitFor([this]() { return m_window->width() == 900 && m_window->height() == 640; }, kWaitMs));
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->width() < 1000, kWaitMs);

    auto* scenePanel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    auto* inspectorPanel = m_window->findChild<QWidget*>(QStringLiteral("panel:inspector"));
    QVERIFY2(scenePanel != nullptr, "scene panel not found after resize");
    QVERIFY2(inspectorPanel != nullptr, "inspector panel not found after resize");
    const bool panelsVisible = scenePanel->isVisible() && inspectorPanel->isVisible();
    const bool panelSizesPositive = scenePanel->width() > 0 && scenePanel->height() > 0
        && inspectorPanel->width() > 0 && inspectorPanel->height() > 0;

    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(100, 0))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);

    QJsonObject trace;
    trace.insert(QStringLiteral("panelsVisibleAfterResize"), panelsVisible);
    trace.insert(QStringLiteral("panelSizesPositive"), panelSizesPositive);
    trace.insert(QStringLiteral("pickWorksAfterResize"), selectedIds().contains(target));
    trace.insert(QStringLiteral("windowWidthAfter"), m_window->width());
    trace.insert(QStringLiteral("windowHeightAfter"), m_window->height());
    recordCase(QStringLiteral("E2E-08"), trace);

    // 还原尺寸，避免影响后续用例与手工复跑。
    m_window->resize(originalSize);
    QVERIFY(QTest::qWaitFor([this, originalSize]() { return m_window->size() == originalSize; }, kWaitMs));
}

// E2E-09（F8）：撤销/重做整链 —— 选中 → 改属性 → 撤销 → 重做。
// 断言每一步的 id、属性值、选择集稳定；并连续撤销到空、重做到尾。
void E2ETest::e2e09UndoRedoChain()
{
    const QString idA = addLine(QPointF(0, 0), QPointF(100, 0));
    const QString idB = addLine(QPointF(0, 50), QPointF(100, 50));
    QVERIFY(!idA.isEmpty() && !idB.isEmpty());

    IUndoRedoManager* undo = m_document->editService()->undoManager();
    QVERIFY2(undo != nullptr, "undo manager is not wired to the document edit service");
    QVERIFY2(undo->canUndo(), "creating entities should leave an undoable command");

    // 选中：真实点击第一条线，选择集必须只含它。
    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(50, 0))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().value(0), idA);
    const QStringList selectionBeforeEdit = selectedIds();

    const QString nameBefore = entityName(idA);
    const QString renamed = QStringLiteral("F8_Renamed");

    bool ok = false;
    const Eg::EntityId eidA = static_cast<Eg::EntityId>(idA.toULongLong(&ok));
    QVERIFY(ok);
    // 属性修改走 SceneEditService（属性面板落库的同一入口，面板控件路径由 E2E-06 覆盖）。
    m_document->editService()->renameEntity(eidA, renamed.toStdString());
    QTRY_COMPARE_WITH_TIMEOUT(entityName(idA), renamed, kWaitMs);

    // 撤销属性修改：属性回滚，id 仍在，选择集不变。
    m_runtime->invoke(QStringLiteral("edit.undo"));
    QTRY_COMPARE_WITH_TIMEOUT(entityName(idA), nameBefore, kWaitMs);
    QVERIFY2(m_document->allEntityIdsQ().contains(idA), "entity id changed after undo");
    QCOMPARE(selectedIds(), selectionBeforeEdit);

    // 重做属性修改：属性恢复，id 不变，选择集不变。
    m_runtime->invoke(QStringLiteral("edit.redo"));
    QTRY_COMPARE_WITH_TIMEOUT(entityName(idA), renamed, kWaitMs);
    QVERIFY2(m_document->allEntityIdsQ().contains(idA), "entity id changed after redo");
    QCOMPARE(selectedIds(), selectionBeforeEdit);

    // 连续撤销到空：没有可撤销项、场景为空、无残留选择。
    int undoSteps = 0;
    while (undo->canUndo() && undoSteps < 64)
    {
        undo->undo();
        ++undoSteps;
    }
    QVERIFY2(!undo->canUndo(), "undo stack did not drain to empty");
    QCOMPARE(m_document->allEntityIdsQ().size(), 0);
    QVERIFY2(selectedIds().isEmpty(), "selection should be pruned when entities are undone away");

    // 重做到尾：图元数与 id 全部恢复，属性回到重做后的终态。
    int redoSteps = 0;
    while (undo->canRedo() && redoSteps < 64)
    {
        undo->redo();
        ++redoSteps;
    }
    QVERIFY2(!undo->canRedo(), "redo stack did not drain to the end");
    const QVector<QString> finalIds = m_document->allEntityIdsQ();
    QCOMPARE(finalIds.size(), 2);
    QVERIFY2(finalIds.contains(idA) && finalIds.contains(idB), "entity ids are not stable across undo/redo");
    QCOMPARE(entityName(idA), renamed);
    QCOMPARE(entityName(idB), QString());
    QVERIFY2(selectedIds().isEmpty(), "redo should not resurrect a stale selection");

    QJsonObject trace;
    trace.insert(QStringLiteral("undoStepsToEmpty"), undoSteps);
    trace.insert(QStringLiteral("redoStepsToEnd"), redoSteps);
    trace.insert(QStringLiteral("idsStableAcrossUndoRedo"), true);
    trace.insert(QStringLiteral("propertyReturnedOnUndo"), true);
    trace.insert(QStringLiteral("selectionStableDuringPropertyUndoRedo"), true);
    trace.insert(QStringLiteral("finalEntityCount"), 2);
    recordCase(QStringLiteral("E2E-09"), trace);
}

// E2E-10（F9）：场景规模三档 —— 空场景 / 单图元 / 数千图元。
// 场景树构建、全选、刷新排空各有明确时间预算，实测值打印到输出。
//
// 测量点定义（避免以后拿不同起止点对比）：
//   topologyBuildMs  = 调用 SceneTreeBuilder2D::buildTopology() 到返回。
//                      含 O(N) 遍历 + 顶层行索引（id + isGroup）填充；
//                      不含 UI 模型 reset、视图绘制、行元数据懒读取。
//                      计时点后立即断言：行数 == 场景实体数、每行 id 可解析、无重复，
//                      证明量到的是「完整顶层拓扑」，不是空壳。
//   metaRealizeMs    = 对每条顶层行调用 rowMeta()，读取名称/类型/显隐/锁定/选中。
//                      等价于「模型为渲染/选择提供全量行数据」的算法层成本（图层名传 nullptr 略过）。
//   modelRealizeMs   = 遍历场景树面板模型，对每条顶层行取 Qt::DisplayRole 显示文本。
//                      强制触发 UI 模型的懒读取，证明不是「只有行索引、没有行内容」的空壳。
//   refreshMs        = addEntities() 调用前开始，到实体数到位且 pendingLevel==None。
//                      含场景变更通知、刷新协调器提交与 UI 模型刷新。
//   selectMs         = edit.select_all 命令前开始，到选择集数量到位且刷新排空。
void E2ETest::e2e10SceneScale()
{
    constexpr int kScale = 3000;
    constexpr double kEmptyBuildBudgetMs = 200.0;
    constexpr double kSingleBuildBudgetMs = 200.0;
    constexpr double kScaleBuildBudgetMs = 1500.0;
    constexpr double kScaleMetaBudgetMs = 500.0;
    constexpr double kScaleSelectBudgetMs = 5000.0;
    constexpr double kScaleRefreshBudgetMs = 5000.0;

    Eg::SceneManager* scene = m_document->editService()->sceneManager();
    QVERIFY(scene != nullptr);

    // 一次构建同时返回耗时与完整性证据；断言放在 lambda 外（QVERIFY 在非 void lambda 里无法正确返回）。
    struct TopologySample
    {
        double ms = 0.0;
        qsizetype rows = 0;
        qsizetype resolved = 0;  // 能在场景/群组管理器里解析到的行数
        qsizetype unique = 0;    // 去重后的行 id 数
        SceneTreeTopology2D topology;
    };

    auto buildTopology = [scene]() {
        QElapsedTimer timer;
        timer.start();
        TopologySample sample;
        sample.topology = SceneTreeBuilder2D::buildTopology(scene);
        sample.ms = static_cast<double>(timer.nsecsElapsed()) / 1.0e6;
        sample.rows = sample.topology.topLevel.size();

        QSet<qint64> seen;
        for (const SceneTreeRow2D& row : sample.topology.topLevel)
        {
            seen.insert(row.id);
            const Eg::EntityId id = static_cast<Eg::EntityId>(row.id);
            const bool found = row.isGroup ? (scene->groupManager().findGroup(id) != nullptr)
                                           : (scene->findEntityById(id) != nullptr);
            if (found)
            {
                ++sample.resolved;
            }
        }
        sample.unique = seen.size();
        return sample;
    };

    // 全量行元数据读取：这是渲染/选择真正需要的「行内容」，与拓扑索引分开计时。
    auto realizeAllRows = [scene](const SceneTreeTopology2D& topology) {
        QElapsedTimer timer;
        timer.start();
        qsizetype named = 0;
        for (const SceneTreeRow2D& row : topology.topLevel)
        {
            const SceneTreeRowMeta2D meta = SceneTreeBuilder2D::rowMeta(scene, nullptr, row);
            if (!meta.typeName.isEmpty())
            {
                ++named;
            }
        }
        return std::make_pair(static_cast<double>(timer.nsecsElapsed()) / 1.0e6, named);
    };

    // 档 1：空场景
    QCOMPARE(m_document->allEntityIdsQ().size(), 0);
    const TopologySample emptyBuild = buildTopology();
    QCOMPARE(emptyBuild.rows, 0);
    QCOMPARE(emptyBuild.resolved, emptyBuild.rows);
    QCOMPARE(emptyBuild.unique, emptyBuild.rows);
    QVERIFY2(emptyBuild.ms < kEmptyBuildBudgetMs,
        qPrintable(QStringLiteral("empty topology build %1 ms > %2 ms")
                       .arg(emptyBuild.ms)
                       .arg(kEmptyBuildBudgetMs)));

    // 档 2：单图元
    const QString singleId = addLine(QPointF(0, 0), QPointF(100, 0));
    QVERIFY(!singleId.isEmpty());
    const TopologySample singleBuild = buildTopology();
    QCOMPARE(singleBuild.rows, 1);
    QCOMPARE(singleBuild.resolved, singleBuild.rows);
    QCOMPARE(singleBuild.unique, singleBuild.rows);
    QVERIFY2(singleBuild.ms < kSingleBuildBudgetMs,
        qPrintable(QStringLiteral("single topology build %1 ms > %2 ms")
                       .arg(singleBuild.ms)
                       .arg(kSingleBuildBudgetMs)));

    // 档 3：数千图元 —— 批量直提，避免把 3000 次撤销记录算进性能样本。
    std::vector<std::unique_ptr<Eg::AprEntity>> batch;
    batch.reserve(kScale);
    for (int i = 0; i < kScale; ++i)
    {
        const double y = i * 1.0;
        batch.push_back(std::make_unique<Eg::AprLine>(
            std::vector<Ut::Vec2d>{ Ut::Vec2d(0.0, y), Ut::Vec2d(100.0, y) }));
    }

    QElapsedTimer refreshTimer;
    refreshTimer.start();
    const std::vector<Eg::EntityId> added =
        m_document->editService()->addEntities(std::move(batch), "E2E scale", CommitMode::Direct);
    QCOMPARE(static_cast<int>(added.size()), kScale);
    QTRY_COMPARE_WITH_TIMEOUT(m_document->allEntityIdsQ().size(), kScale + 1, kWaitMs);
    waitUiSettled();
    const double refreshMs = static_cast<double>(refreshTimer.nsecsElapsed()) / 1.0e6;

    const TopologySample scaleBuild = buildTopology();
    // 完整性证据：拓扑行数必须等于场景实体数，且每行 id 都能解析、无重复。
    const qsizetype sceneCount = static_cast<qsizetype>(scene->getEntityCount());
    QCOMPARE(sceneCount, kScale + 1);
    QCOMPARE(scaleBuild.rows, sceneCount);
    QCOMPARE(scaleBuild.resolved, scaleBuild.rows);
    QCOMPARE(scaleBuild.unique, scaleBuild.rows);
    QVERIFY2(scaleBuild.ms < kScaleBuildBudgetMs,
        qPrintable(QStringLiteral("scale topology build %1 ms > %2 ms")
                       .arg(scaleBuild.ms)
                       .arg(kScaleBuildBudgetMs)));

    const auto metaRealize = realizeAllRows(scaleBuild.topology);
    QCOMPARE(metaRealize.second, scaleBuild.rows);
    QVERIFY2(metaRealize.first < kScaleMetaBudgetMs,
        qPrintable(QStringLiteral("scale row metadata %1 ms > %2 ms")
                       .arg(metaRealize.first)
                       .arg(kScaleMetaBudgetMs)));

    // 场景树面板也要真实刷新到相同行数。
    m_runtime->activatePanel(QStringLiteral("scene"));
    auto* scenePanel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    QVERIFY2(scenePanel != nullptr, "scene panel not found");
    auto* sceneView = scenePanel->findChild<QTreeView*>();
    QVERIFY2(sceneView != nullptr, "scene tree view not found");
    QTRY_VERIFY_WITH_TIMEOUT(sceneView->model() != nullptr && sceneView->model()->rowCount() == kScale + 1, kWaitMs);

    // 强制让面板模型为每条顶层行产出显示数据（等价于渲染/选择所需的行内容），
    // 避免「只有行索引、元数据还没读」的空壳被当成已就绪。
    QElapsedTimer modelTimer;
    modelTimer.start();
    qsizetype modelRowsWithText = 0;
    QAbstractItemModel* treeModel = sceneView->model();
    for (int row = 0; row < treeModel->rowCount(); ++row)
    {
        // 名称/类型在列 1/2；列 0 只有复选框，DisplayRole 本来为空。
        const QModelIndex index = treeModel->index(row, 1);
        if (!treeModel->data(index, Qt::DisplayRole).toString().isEmpty())
        {
            ++modelRowsWithText;
        }
    }
    const double modelRealizeMs = static_cast<double>(modelTimer.nsecsElapsed()) / 1.0e6;
    QCOMPARE(modelRowsWithText, kScale + 1);
    QVERIFY2(modelRealizeMs < kScaleMetaBudgetMs,
        qPrintable(QStringLiteral("panel model full-row realize %1 ms > %2 ms")
                       .arg(modelRealizeMs)
                       .arg(kScaleMetaBudgetMs)));

    // 选择：全选后选择集数量与场景一致，并排空刷新。
    QElapsedTimer selectTimer;
    selectTimer.start();
    m_runtime->invoke(QStringLiteral("edit.select_all"));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), kScale + 1, kWaitMs);
    waitUiSettled();
    const double selectMs = static_cast<double>(selectTimer.nsecsElapsed()) / 1.0e6;

    QVERIFY2(selectMs < kScaleSelectBudgetMs,
        qPrintable(QStringLiteral("select-all %1 ms > %2 ms").arg(selectMs).arg(kScaleSelectBudgetMs)));
    QVERIFY2(refreshMs < kScaleRefreshBudgetMs,
        qPrintable(QStringLiteral("refresh drain %1 ms > %2 ms").arg(refreshMs).arg(kScaleRefreshBudgetMs)));

    qInfo().nospace() << "[E2E-10] emptyBuildMs=" << emptyBuild.ms
                      << " singleBuildMs=" << singleBuild.ms
                      << " scaleBuildMs=" << scaleBuild.ms
                      << " scaleRows=" << scaleBuild.rows
                      << " sceneCount=" << sceneCount
                      << " resolved=" << scaleBuild.resolved
                      << " unique=" << scaleBuild.unique
                      << " metaRealizeMs=" << metaRealize.first
                      << " metaRows=" << metaRealize.second
                      << " modelRealizeMs=" << modelRealizeMs
                      << " modelRowsWithText=" << modelRowsWithText
                      << " refreshMs=" << refreshMs
                      << " selectMs=" << selectMs
                      << " budgets(ms)=" << kScaleBuildBudgetMs << "/" << kScaleMetaBudgetMs << "/"
                      << kScaleRefreshBudgetMs << "/" << kScaleSelectBudgetMs;

    QJsonObject trace;
    trace.insert(QStringLiteral("emptyTopologyRows"), 0);
    trace.insert(QStringLiteral("singleTopologyRows"), 1);
    trace.insert(QStringLiteral("scaleTopologyRows"), kScale + 1);
    // 拓扑完整性证据：行数 == 场景实体数，且每行可解析、无重复。
    trace.insert(QStringLiteral("scaleRowsEqualSceneCount"), scaleBuild.rows == sceneCount);
    trace.insert(QStringLiteral("scaleRowsResolved"), static_cast<double>(scaleBuild.resolved));
    trace.insert(QStringLiteral("scaleRowsUnique"), static_cast<double>(scaleBuild.unique));
    trace.insert(QStringLiteral("scaleMetaRowsRealized"), static_cast<double>(metaRealize.second));
    trace.insert(QStringLiteral("scaleModelRowsRealized"), static_cast<double>(modelRowsWithText));
    trace.insert(QStringLiteral("emptyBuildWithinBudget"), emptyBuild.ms < kEmptyBuildBudgetMs);
    trace.insert(QStringLiteral("singleBuildWithinBudget"), singleBuild.ms < kSingleBuildBudgetMs);
    trace.insert(QStringLiteral("scaleBuildWithinBudget"), scaleBuild.ms < kScaleBuildBudgetMs);
    trace.insert(QStringLiteral("scaleMetaWithinBudget"), metaRealize.first < kScaleMetaBudgetMs);
    trace.insert(QStringLiteral("scaleModelRealizeWithinBudget"), modelRealizeMs < kScaleMetaBudgetMs);
    trace.insert(QStringLiteral("refreshWithinBudget"), refreshMs < kScaleRefreshBudgetMs);
    trace.insert(QStringLiteral("selectWithinBudget"), selectMs < kScaleSelectBudgetMs);
    trace.insert(QStringLiteral("selectedAfterSelectAll"), kScale + 1);
    recordCase(QStringLiteral("E2E-10"), trace);
}

// E2E-11（F11）：绘制中途 Esc 取消 —— 无残留图元、无残留选择、无未完成刷新。
void E2ETest::e2e11EscapeCancelDraw()
{
    QVERIFY2(m_viewport->setActiveTool(QStringLiteral("LineTool")), "LineTool is not registered");
    QCOMPARE(m_viewport->activeToolName(), QStringLiteral("LineTool"));

    ToolManager* tools = m_viewport->toolManager();
    QVERIFY(tools != nullptr);
    QVERIFY(tools->getActiveTool() != nullptr);

    const int entityCountBefore = m_document->allEntityIdsQ().size();
    QCOMPARE(entityCountBefore, 0);

    // 第一点：进入绘制态，但还没有提交任何图元。
    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(20, 20))));
    QTRY_VERIFY_WITH_TIMEOUT(tools->getActiveTool()->isDrawingActive(), kWaitMs);
    QCOMPARE(m_document->allEntityIdsQ().size(), entityCountBefore);

    // Esc 取消当前构造。
    QTest::keyClick(m_viewport, Qt::Key_Escape);
    QTRY_VERIFY_WITH_TIMEOUT(!tools->getActiveTool()->isDrawingActive(), kWaitMs);

    QCOMPARE(m_document->allEntityIdsQ().size(), entityCountBefore);
    QVERIFY2(selectedIds().isEmpty(), "cancelled drawing left a selection behind");
    // 一级取消语义：留在当前绘图工具，不退回选择工具。
    QCOMPARE(m_viewport->activeToolName(), QStringLiteral("LineTool"));

    waitUiSettled();
    QVERIFY2(m_viewport->refreshCoordinator()->pendingLevel() == UI::SceneRefreshLevel::None,
        "cancelled drawing left an unfinished refresh");

    QJsonObject trace;
    trace.insert(QStringLiteral("drawingStarted"), true);
    trace.insert(QStringLiteral("entitiesAfterCancel"), entityCountBefore);
    trace.insert(QStringLiteral("selectionAfterCancel"), 0);
    trace.insert(QStringLiteral("stayedInDrawingTool"), true);
    trace.insert(QStringLiteral("pendingLevelAfterCancel"), 0);
    recordCase(QStringLiteral("E2E-11"), trace);
}

// E2E-12（opt-in）：真实 OS 光标 → 窗口坐标 → 状态栏。
// 默认跳过：QTest::mouseMove 依赖前台窗口与真实光标位置，在无人值守环境会抖动。
// 需要时单独跑：UI_E2E_REAL_CURSOR=1 ./UiE2E e2e12RealCursorCoordinateMapping
void E2ETest::e2e12RealCursorCoordinateMapping()
{
    if (!qEnvironmentVariableIsSet("UI_E2E_REAL_CURSOR"))
    {
        QSKIP("opt-in real-cursor case; set UI_E2E_REAL_CURSOR=1 to run it");
    }

    addLine(QPointF(0, 0), QPointF(200, 0));
    auto* status = m_window->findChild<StatusBar*>(QStringLiteral("panel:status"));
    QVERIFY2(status != nullptr, "status panel not found");

    m_window->raise();
    m_window->activateWindow();
    QVERIFY2(QTest::qWaitForWindowActive(m_window.get(), kWaitMs),
        "real-cursor case requires an active window; bring it to the foreground and retry");

    const QPoint target(400, 300);
    const QString before = status->positionIndicatorText();
    QTest::mouseMove(m_viewport->renderWidget(), toRenderWidgetPoint(target));
    QTRY_VERIFY_WITH_TIMEOUT(status->positionIndicatorText().contains(QStringLiteral("mm")), kWaitMs);
    const QString after = status->positionIndicatorText();

    const QPointF world = m_viewport->mapToScene(target);
    QVERIFY(std::isfinite(world.x()) && std::isfinite(world.y()));
    QVERIFY2(after != before, "real cursor move did not change the position indicator");

    qInfo().nospace() << "[E2E-12] target=" << target.x() << "," << target.y()
                      << " world=" << world.x() << "," << world.y()
                      << " statusChanged=" << (after != before)
                      << " statusHasUnit=" << after.contains(QStringLiteral("mm"));
}

// E2E-13：场景树增量契约——纯新增只追加行；结构/图层/显隐/锁定变化回退全量刷新。
void E2ETest::e2e13TreeIncrementalAndFullRefresh()
{
    m_runtime->activatePanel(QStringLiteral("scene"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:scene")) != nullptr;
    }, kWaitMs));

    auto* panel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    QVERIFY(panel != nullptr);
    auto* view = panel->findChild<QTreeView*>();
    QVERIFY(view != nullptr);

    // 不缓存 model 指针：绑定刷新会 deleteLater 旧模型再 setModel，
    // 跨事件循环重试时旧指针已悬空。等待条件始终从 view 现取。
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != nullptr && view->model()->rowCount() == 0, kWaitMs);
    QTest::qWait(50);  // 等上一条清空触发的 16ms 合并刷新落地

    QAbstractItemModel* initialModel = view->model();
    QSignalSpy inserted(initialModel, &QAbstractItemModel::rowsInserted);

    // 纯新增：模型实例不变，只追加行（不走 setMode2D 重建）。
    const QString idA = m_document->createLine(QPointF(0, 0), QPointF(100, 0));
    QVERIFY(!idA.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(view->model(), initialModel, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(initialModel->rowCount(), 1, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(inserted.count() >= 1, kWaitMs);
    waitUiSettled();

    SceneEditService* edit = m_document->editService();
    QVERIFY(edit != nullptr);
    Eg::SceneManager* scene = edit->sceneManager();
    QVERIFY(scene != nullptr);
    bool ok = false;
    const Eg::EntityId eidA = static_cast<Eg::EntityId>(idA.toULongLong(&ok));
    QVERIFY(ok);

    // 显隐/锁定/图层：非纯新增，绑定必须走 refresh()，面板重建模型实例。
    QAbstractItemModel* before = view->model();
    edit->setEntitiesVisible({ eidA }, false);
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != before, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(view->model()->rowCount(), 1, kWaitMs);

    before = view->model();
    edit->setEntitiesVisible({ eidA }, true);
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != before, kWaitMs);

    before = view->model();
    edit->setEntitiesLocked({ eidA }, true);
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != before, kWaitMs);

    before = view->model();
    edit->setEntitiesLocked({ eidA }, false);
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != before, kWaitMs);

    LayerManager* layers = edit->layerManager();
    QVERIFY(layers != nullptr);
    const int newLayer = layers->createLayer("E2E_Layer");
    QVERIFY(newLayer >= 0);
    Eg::AprEntity* entityA = scene->findAprEntityById(eidA);
    QVERIFY(entityA != nullptr);

    before = view->model();
    QVERIFY(layers->assignEntityToLayer(entityA, newLayer));
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != before, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(view->model()->rowCount(), 1, kWaitMs);

    // 第二个纯新增仍然只追加，不重建模型。
    QAbstractItemModel* beforeAddB = view->model();
    const QString idB = m_document->createLine(QPointF(0, 50), QPointF(100, 50));
    QVERIFY(!idB.isEmpty());
    QTRY_COMPARE_WITH_TIMEOUT(view->model(), beforeAddB, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(beforeAddB->rowCount(), 2, kWaitMs);
    bool okB = false;
    const Eg::EntityId eidB = static_cast<Eg::EntityId>(idB.toULongLong(&okB));
    QVERIFY(okB);

    // 结构变化（入群改变拓扑 revision）：必须全量重建，且群组子节点可懒加载。
    QAbstractItemModel* beforeGroup = view->model();
    edit->groupEntities({ eidA, eidB }, "E2E_Group");
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != beforeGroup, kWaitMs);
    QAbstractItemModel* grouped = view->model();
    QVERIFY(grouped != nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(grouped->rowCount(), 1, kWaitMs);

    const QModelIndex groupIndex = grouped->index(0, 0);
    QVERIFY(groupIndex.isValid());
    grouped->fetchMore(groupIndex);
    QTRY_COMPARE_WITH_TIMEOUT(grouped->rowCount(groupIndex), 2, kWaitMs);
}

// E2E-15：拾取边界——重叠取最后创建、边缘容差内命中/外不命中、极小图元可命中。
void E2ETest::e2e15PickingBoundaries()
{
    const QString idA = addLine(QPointF(0, 0), QPointF(200, 0));
    const QString idB = addLine(QPointF(0, 0), QPointF(200, 0));
    const QString idC = addLine(QPointF(0, 200), QPointF(200, 200));
    const QString idTiny = addLine(QPointF(0, 400), QPointF(0.01, 400));
    QVERIFY(!idA.isEmpty() && !idB.isEmpty() && !idC.isEmpty() && !idTiny.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    auto clickWorld = [this](const QPointF& p, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, mods,
            toRenderWidgetPoint(screenPointForWorld(p)));
    };

    // 重叠：后创建的 B 在 z 序（绘制顺序）最上层。
    clickWorld(QPointF(100, 0));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idB);

    clickWorld(QPointF(150, 300));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);

    // 边缘容差：5px 对应的世界距离内命中，10 倍之外不命中。
    const double tolWorld = 5.0 / std::max(1.0e-9, static_cast<double>(m_viewport->cameraState().zoomX));
    clickWorld(QPointF(100, 200 + tolWorld * 0.5));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idC);

    clickWorld(QPointF(150, 300));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);
    clickWorld(QPointF(100, 200 + tolWorld * 10.0));
    QTest::qWait(100);
    QCOMPARE(selectedIds().size(), 0);

    // 极小图元（长度 0.01）仍可被拾取。
    clickWorld(QPointF(0.005, 400));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idTiny);
}

// E2E-16：滚轮缩放限位（MIN/MAX）与光标锚定——缩放前后光标下的世界点不漂移。
void E2ETest::e2e16ZoomAnchorAndLimits()
{
    addLine(QPointF(0, 0), QPointF(200, 100));
    m_viewport->zoomToFit();
    waitUiSettled();

    // 偏心锚点：中心点的锚定误差可能被对称采样掩盖，偏一点更灵敏。
    const QPoint anchor = m_viewport->rect().center() + QPoint(60, 40);
    auto wheelAt = [this, anchor](int deltaY) {
        QWheelEvent event(QPointF(anchor), QPointF(m_viewport->mapToGlobal(anchor)), QPoint(), QPoint(0, deltaY),
            Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_viewport, &event);
    };

    const Camera2D before = m_viewport->cameraState();
    const QPointF anchorWorldBefore = m_viewport->mapToScene(anchor);

    wheelAt(120);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().zoomX > before.zoomX * 1.0001, kWaitMs);
    const double zoomIn = m_viewport->cameraState().zoomX;
    const QPointF anchorWorldAfter = m_viewport->mapToScene(anchor);
    const double driftInPx = std::hypot(anchorWorldAfter.x() - anchorWorldBefore.x(),
                                      anchorWorldAfter.y() - anchorWorldBefore.y()) * zoomIn;

    wheelAt(-120);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().zoomX < zoomIn, kWaitMs);
    const QPointF anchorWorldBack = m_viewport->mapToScene(anchor);
    const double driftOutPx = std::hypot(anchorWorldBack.x() - anchorWorldBefore.x(),
                                       anchorWorldBack.y() - anchorWorldBefore.y()) * m_viewport->cameraState().zoomX;

    QVERIFY2(driftInPx < 2.0, qPrintable(QStringLiteral("zoom-in anchor drifted %1 px").arg(driftInPx)));
    QVERIFY2(driftOutPx < 2.0, qPrintable(QStringLiteral("zoom-out anchor drifted %1 px").arg(driftOutPx)));

    // 上限：先逼近 MAX_ZOOM，再滚一格必须停在 MAX_ZOOM，不能越界。
    Camera2D nearMax = m_viewport->cameraState();
    nearMax.zoomX = Camera2D::MAX_ZOOM * 0.95f;
    nearMax.zoomY = Camera2D::MAX_ZOOM * 0.95f;
    m_viewport->setCameraState(nearMax);
    wheelAt(120);
    const double zoomAtMax = m_viewport->cameraState().zoomX;
    QVERIFY2(std::isfinite(zoomAtMax) && std::fabs(zoomAtMax - Camera2D::MAX_ZOOM) <= Camera2D::MAX_ZOOM * 1.0e-4,
        qPrintable(QStringLiteral("max zoom not clamped: %1").arg(zoomAtMax)));

    // 下限：逼近 MIN_ZOOM 后滚一格必须停在 MIN_ZOOM。
    Camera2D nearMin = m_viewport->cameraState();
    nearMin.zoomX = Camera2D::MIN_ZOOM * 1.05f;
    nearMin.zoomY = Camera2D::MIN_ZOOM * 1.05f;
    m_viewport->setCameraState(nearMin);
    wheelAt(-120);
    const double zoomAtMin = m_viewport->cameraState().zoomX;
    QVERIFY2(std::isfinite(zoomAtMin) && std::fabs(zoomAtMin - Camera2D::MIN_ZOOM) <= Camera2D::MIN_ZOOM * 1.0e-4,
        qPrintable(QStringLiteral("min zoom not clamped: %1").arg(zoomAtMin)));

    // 顺带锁定工具名错误分支：未知工具必须被拒绝，不能静默接受。
    QVERIFY2(!m_viewport->setActiveTool(QStringLiteral("E2E_NoSuchTool")), "unknown tool name must be rejected");
}

// E2E-17：中键平移后 screen→world 一致——图元随拖动同量位移，回算世界点不变。
void E2ETest::e2e17PanScreenWorldConsistency()
{
    // 斜线：水平单线会让 zoomToFit 的包围盒高度退化为 0，刷新节流可能长期不收敛。
    const QString id = addLine(QPointF(0, 0), QPointF(200, 100));
    QVERIFY(!id.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    const QPointF worldPoint(100.0, 50.0);
    const QPoint screenBefore = screenPointForWorld(worldPoint);
    QVERIFY(screenBefore.x() >= 0);

    const QPointF panBefore = m_viewport->cameraState().panOffset;
    const double zoom = std::max(1.0e-9, static_cast<double>(m_viewport->cameraState().zoomX));
    QWidget* widget = m_viewport->renderWidget();
    const QPoint start = toRenderWidgetPoint(screenBefore);
    const QPoint drag(90, 60);
    sendMouse(widget, QEvent::MouseButtonPress, start, Qt::MiddleButton, Qt::MiddleButton);
    sendMouse(widget, QEvent::MouseMove, start + drag, Qt::NoButton, Qt::MiddleButton);
    sendMouse(widget, QEvent::MouseButtonRelease, start + drag, Qt::MiddleButton, Qt::NoButton);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->cameraState().panOffset != panBefore, kWaitMs);

    // 这里不再等刷新收敛：平移会触发视口扩展/重绘，刷新节流与坐标换算无关；
    // 本用例只验证 screen→world 映射，拾取走场景数据而非渲染账本。

    // 抓取拖动语义：同一世界点的屏幕位置随拖动移动同样的像素量。
    const QPoint screenAfter = screenPointForWorld(worldPoint);
    const QPoint screenDelta = screenAfter - screenBefore;
    const bool panDeltaMatches =
        qAbs(screenDelta.x() - drag.x()) <= 2 && qAbs(screenDelta.y() - drag.y()) <= 2;

    // 在新屏幕位置上回算世界坐标，仍应落在原世界点。
    const QPointF worldAfter = m_viewport->mapToScene(screenAfter);
    const double roundTripPx =
        std::hypot(worldAfter.x() - worldPoint.x(), worldAfter.y() - worldPoint.y()) * zoom;

    // 输入路由走同一条换算：平移后点该屏幕位置仍命中同一条线。
    m_selection->clear();
    QTest::mouseClick(widget, Qt::LeftButton, Qt::NoModifier, toRenderWidgetPoint(screenAfter));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    const bool pickAfterPan = selectedIds().value(0) == id;

    QVERIFY2(panDeltaMatches,
        qPrintable(QStringLiteral("screen delta after pan mismatch: (%1,%2) vs drag (%3,%4)")
                       .arg(screenDelta.x())
                       .arg(screenDelta.y())
                       .arg(drag.x())
                       .arg(drag.y())));
    QVERIFY2(roundTripPx < 2.0, qPrintable(QStringLiteral("post-pan round-trip error %1 px").arg(roundTripPx)));
    QVERIFY2(pickAfterPan, "picking at the panned screen position did not hit the original entity");
}

// E2E-18：框选方向——左→右相交，右→左完全包含；Ctrl/Shift 均为追加。
void E2ETest::e2e18BoxSelectionDirection()
{
    const QString idInside = addLine(QPointF(10, 0), QPointF(20, 0));
    const QString idCross = addLine(QPointF(50, -100), QPointF(50, 100));
    QVERIFY(!idInside.isEmpty() && !idCross.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    auto clickWorld = [this](const QPointF& p, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, mods,
            toRenderWidgetPoint(screenPointForWorld(p)));
    };
    auto dragBox = [this](const QPointF& from, const QPointF& to, Qt::KeyboardModifiers mods) {
        QWidget* w = m_viewport->renderWidget();
        const QPoint a = toRenderWidgetPoint(screenPointForWorld(from));
        const QPoint b = toRenderWidgetPoint(screenPointForWorld(to));
        sendMouse(w, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton, mods);
        sendMouse(w, QEvent::MouseMove, b, Qt::NoButton, Qt::LeftButton, mods);
        sendMouse(w, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton, mods);
    };

    // 左→右：相交即选（内部线 + 穿过选框的竖线）。
    dragBox(QPointF(0, -50), QPointF(100, 50), Qt::NoModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    QVERIFY(selectedIds().contains(idInside));
    QVERIFY(selectedIds().contains(idCross));

    clickWorld(QPointF(30, 80));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);

    // 右→左：完全包含才选（穿过选框的竖线被排除）。
    dragBox(QPointF(100, 50), QPointF(0, -50), Qt::NoModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idInside);

    // Ctrl 框选追加。
    clickWorld(QPointF(15, 0));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    dragBox(QPointF(40, -50), QPointF(60, 50), Qt::ControlModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    QVERIFY(selectedIds().contains(idInside));
    QVERIFY(selectedIds().contains(idCross));

    // Shift 框选同样只追加。
    clickWorld(QPointF(30, 80));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);
    clickWorld(QPointF(15, 0));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    dragBox(QPointF(40, -50), QPointF(60, 50), Qt::ShiftModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    QVERIFY(selectedIds().contains(idInside));
    QVERIFY(selectedIds().contains(idCross));
}

// E2E-19：Shift 只加选不切换；Ctrl 负责切换；反选命令生效。
void E2ETest::e2e19ShiftAdditiveAndInvert()
{
    const QString idA = addLine(QPointF(0, 0), QPointF(100, 0));
    const QString idB = addLine(QPointF(0, 50), QPointF(100, 50));
    QVERIFY(!idA.isEmpty() && !idB.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    auto clickWorld = [this](const QPointF& p, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, mods,
            toRenderWidgetPoint(screenPointForWorld(p)));
    };

    clickWorld(QPointF(50, 0));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idA);

    // Shift 加选。
    clickWorld(QPointF(50, 50), Qt::ShiftModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    QVERIFY(selectedIds().contains(idA));
    QVERIFY(selectedIds().contains(idB));

    // 同一位置连续点击会命中 Qt 的双击判定（第二次按下被合成为 MouseButtonDblClick，
    // 走节点编辑而不是点选），这里每次同点点击前先越过双击间隔。
    const int clickGap = QApplication::doubleClickInterval() + 50;

    // Shift 再点已选中的 B：只追加、不切换，集合不变。
    QTest::qWait(clickGap);
    clickWorld(QPointF(50, 50), Qt::ShiftModifier);
    QTest::qWait(100);
    QCOMPARE(selectedIds().size(), 2);
    QVERIFY(selectedIds().contains(idB));

    // Ctrl 才切换：再点 B 取消。
    QTest::qWait(clickGap);
    clickWorld(QPointF(50, 50), Qt::ControlModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idA);

    // Ctrl 点空白：不改变选择。
    clickWorld(QPointF(80, 25), Qt::ControlModifier);
    QTest::qWait(100);
    QCOMPARE(selectedIds().size(), 1);

    // 反选：当前 {A} → {B}。
    m_runtime->invoke(QStringLiteral("edit.invert_selection"));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idB);
}

// E2E-20：删除与撤销后的选择集存活；删除未选中不影响选择。
void E2ETest::e2e20SelectionSurvivalDeleteUndo()
{
    const QString idA = addLine(QPointF(0, 0), QPointF(100, 0));
    const QString idB = addLine(QPointF(0, 50), QPointF(100, 50));
    const QString idC = addLine(QPointF(0, 100), QPointF(100, 100));
    QVERIFY(!idA.isEmpty() && !idB.isEmpty() && !idC.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    auto clickWorld = [this](const QPointF& p, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, mods,
            toRenderWidgetPoint(screenPointForWorld(p)));
    };

    SceneEditService* edit = m_document->editService();
    QVERIFY(edit != nullptr);
    IUndoRedoManager* undo = edit->undoManager();
    QVERIFY(undo != nullptr);
    Eg::SceneManager* scene = edit->sceneManager();
    QVERIFY(scene != nullptr);

    bool ok = false;
    const Eg::EntityId eidA = static_cast<Eg::EntityId>(idA.toULongLong(&ok));
    QVERIFY(ok);
    const Eg::EntityId eidB = static_cast<Eg::EntityId>(idB.toULongLong(&ok));
    QVERIFY(ok);

    clickWorld(QPointF(50, 0));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idA);

    // 删除未选中的 B：选择集保持 {A}。
    edit->deleteEntities({ eidB }, "Delete B");
    waitUiSettled();
    QVERIFY(scene->findAprEntityById(eidB) == nullptr);
    QCOMPARE(selectedIds().size(), 1);
    QCOMPARE(selectedIds().front(), idA);

    // 撤销恢复 B，选择集仍为 {A}。
    undo->undo();
    waitUiSettled();
    QVERIFY(scene->findAprEntityById(eidB) != nullptr);
    QCOMPARE(selectedIds().size(), 1);
    QCOMPARE(selectedIds().front(), idA);

    // 选中 A+B 后删除：选择集清空。
    clickWorld(QPointF(50, 50), Qt::ControlModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    edit->deleteSelected("Delete selected");
    waitUiSettled();
    QVERIFY(scene->findAprEntityById(eidA) == nullptr);
    QVERIFY(scene->findAprEntityById(eidB) == nullptr);
    QCOMPARE(selectedIds().size(), 0);

    // 撤销删除：图元回来，选择集恢复到删除前的 {A,B}。
    undo->undo();
    waitUiSettled();
    QVERIFY(scene->findAprEntityById(eidA) != nullptr);
    QVERIFY(scene->findAprEntityById(eidB) != nullptr);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    QVERIFY(selectedIds().contains(idA));
    QVERIFY(selectedIds().contains(idB));

    // 重做删除：再次清空选择。
    undo->redo();
    waitUiSettled();
    QCOMPARE(selectedIds().size(), 0);

    // 多轮撤销/重做交替：每轮撤销都必须回到删除那一刻的 {A,B}，重做都清空。
    for (int round = 0; round < 2; ++round)
    {
        undo->undo();
        waitUiSettled();
        QVERIFY(scene->findAprEntityById(eidA) != nullptr);
        QVERIFY(scene->findAprEntityById(eidB) != nullptr);
        QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
        QVERIFY(selectedIds().contains(idA));
        QVERIFY(selectedIds().contains(idB));

        undo->redo();
        waitUiSettled();
        QVERIFY(scene->findAprEntityById(eidA) == nullptr);
        QVERIFY(scene->findAprEntityById(eidB) == nullptr);
        QCOMPARE(selectedIds().size(), 0);
    }
}

// E2E-21：场景树 Vis 列——勾选指示器在真实窗口可见，点击后图元显隐立即生效，
// 场景广播回流为面板行刷新（勾选态跟随实际可见状态）。
void E2ETest::e2e21SceneTreeVisColumn()
{
    const QString id = addLine(QPointF(0, 0), QPointF(100, 0));
    QVERIFY(!id.isEmpty());
    m_runtime->activatePanel(QStringLiteral("scene"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:scene")) != nullptr;
    }, kWaitMs));

    auto* panel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    QVERIFY(panel != nullptr);
    auto* view = panel->findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != nullptr && view->model()->rowCount() == 1, kWaitMs);

    QAbstractItemModel* model = view->model();
    const QModelIndex index = model->index(0, 0);
    QVERIFY(index.isValid());
    QCOMPARE(model->headerData(0, Qt::Horizontal).toString(), QStringLiteral("Vis"));
    QCOMPARE(model->data(index, Qt::CheckStateRole).toInt(), static_cast<int>(Qt::Checked));

    // 真实渲染证据：Vis 列单元格内必须存在可见内容（勾选指示器），不能整列空白。
    const QRect cell = view->visualRect(index);
    QVERIFY2(cell.isValid() && cell.width() > 0, "Vis column cell has no visible rect");
    const QImage checkedShot = view->viewport()->grab().toImage();
    const QColor base = view->viewport()->palette().color(QPalette::Base);
    int paintedPixels = 0;
    for (int y = cell.top(); y <= cell.bottom(); ++y)
    {
        for (int x = cell.left(); x <= cell.right(); ++x)
        {
            const QColor pixel = checkedShot.pixelColor(x, y);
            if (qAbs(pixel.red() - base.red()) + qAbs(pixel.green() - base.green())
                    + qAbs(pixel.blue() - base.blue())
                > 24)
            {
                ++paintedPixels;
            }
        }
    }
    QVERIFY2(paintedPixels > 0, "Vis column is blank in the real shell");
    const QImage checkedCell = checkedShot.copy(cell);

    SceneEditService* edit = m_document->editService();
    QVERIFY(edit != nullptr);
    Eg::SceneManager* scene = edit->sceneManager();
    QVERIFY(scene != nullptr);
    bool ok = false;
    const Eg::EntityId eid = static_cast<Eg::EntityId>(id.toULongLong(&ok));
    QVERIFY(ok);
    QVERIFY(scene->findAprEntityById(eid) != nullptr);
    QVERIFY(scene->findAprEntityById(eid)->visible());

    // 点击 Vis 列指示器：场景中的图元必须变为不可见。
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
        QPoint(cell.left() + 12, cell.center().y()));
    QTRY_VERIFY_WITH_TIMEOUT(!scene->findAprEntityById(eid)->visible(), kWaitMs);
    waitUiSettled();

    // 场景广播回流：面板刷新后 Vis 列显示未勾选。
    QTRY_VERIFY_WITH_TIMEOUT(view->model() != nullptr && view->model()->rowCount() == 1, kWaitMs);
    QAbstractItemModel* refreshed = view->model();
    QTRY_COMPARE_WITH_TIMEOUT(refreshed->data(refreshed->index(0, 0), Qt::CheckStateRole).toInt(),
        static_cast<int>(Qt::Unchecked), kWaitMs);

    // 列内容随状态改变（勾选 → 未勾选必须重绘）。
    const QRect refreshedCell = view->visualRect(refreshed->index(0, 0));
    QVERIFY2(refreshedCell.isValid(), "refreshed Vis column cell has no visible rect");
    const QImage uncheckedCell = view->viewport()->grab().toImage().copy(refreshedCell);
    QVERIFY2(checkedCell != uncheckedCell, "Vis column did not reflect the visibility change");

    // 再次点击恢复可见。
    QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
        QPoint(refreshedCell.left() + 12, refreshedCell.center().y()));
    QTRY_VERIFY_WITH_TIMEOUT(scene->findAprEntityById(eid)->visible(), kWaitMs);
    waitUiSettled();
}

// E2E-22：Shift 只加选不切换；Shift 点空白保持选择；重叠命中加选 z 序最上层。
void E2ETest::e2e22ShiftAdditiveOnOverlapAndEmpty()
{
    const QString idA = addLine(QPointF(0, 0), QPointF(100, 0));
    const QString idB = addLine(QPointF(0, 0), QPointF(100, 0));  // 后创建，z 序在上
    const QString idC = addLine(QPointF(0, 100), QPointF(100, 100));
    QVERIFY(!idA.isEmpty() && !idB.isEmpty() && !idC.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    auto clickWorld = [this](const QPointF& p, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, mods,
            toRenderWidgetPoint(screenPointForWorld(p)));
    };

    SceneEditService* edit = m_document->editService();
    QVERIFY(edit != nullptr);
    Eg::SceneManager* scene = edit->sceneManager();
    QVERIFY(scene != nullptr);
    bool ok = false;
    const Eg::EntityId eidA = static_cast<Eg::EntityId>(idA.toULongLong(&ok));
    QVERIFY(ok);
    Eg::AprEntity* entityA = scene->findAprEntityById(eidA);
    QVERIFY(entityA != nullptr);

    // 程序化预选 A，再用 Shift 点重叠位置：必须追加最上层的 B，且不碰已选的 A。
    // 若实现取「最近」或取底层，这里会追加 A（集合不变）或 B 之外的东西。
    scene->selectEntities(Eg::VecAprEntityPtr{ entityA });
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    QCOMPARE(selectedIds().front(), idA);

    clickWorld(QPointF(50, 0), Qt::ShiftModifier);
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 2, kWaitMs);
    QVERIFY(selectedIds().contains(idA));
    QVERIFY(selectedIds().contains(idB));

    // Shift 点空白：只加选，不清空、不切换。
    clickWorld(QPointF(80, 300), Qt::ShiftModifier);
    QTest::qWait(100);
    QCOMPARE(selectedIds().size(), 2);
    QVERIFY(selectedIds().contains(idA));
    QVERIFY(selectedIds().contains(idB));

    // 无修饰点另一处空白：普通点击才清空。
    clickWorld(QPointF(80, 340));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);
}

// E2E-23：选择变化后，属性面板与场景树的联动刷新必须真实发生。
void E2ETest::e2e23SelectionSyncInspectorAndTree()
{
    const QString id = addLine(QPointF(0, 0), QPointF(100, 0));
    QVERIFY(!id.isEmpty());
    m_viewport->zoomToFit();
    waitUiSettled();

    m_runtime->activatePanel(QStringLiteral("scene"));
    m_runtime->activatePanel(QStringLiteral("inspector"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:scene")) != nullptr
            && m_window->findChild<QWidget*>(QStringLiteral("panel:inspector")) != nullptr;
    }, kWaitMs));

    auto* scenePanel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    auto* propsPanel = m_window->findChild<QWidget*>(QStringLiteral("panel:inspector"));
    QVERIFY(scenePanel != nullptr);
    QVERIFY(propsPanel != nullptr);
    auto* sceneView = scenePanel->findChild<QTreeView*>();
    auto* inspector = propsPanel->findChild<PropertyInspectorWidget*>();
    QVERIFY(sceneView != nullptr);
    QVERIFY(inspector != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(sceneView->model() != nullptr && sceneView->model()->rowCount() == 1, kWaitMs);

    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(50, 0))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);

    // 属性面板：选中后出现 Name 行，值为该图元名称。
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);
    auto* nameEditor = qobject_cast<QLineEdit*>(inspector->editorFor(QStringLiteral("Name")));
    QVERIFY(nameEditor != nullptr);
    QCOMPARE(nameEditor->text(), entityName(id));

    // 场景树：对应行被反选同步选中。
    QTRY_VERIFY_WITH_TIMEOUT(sceneView->selectionModel() != nullptr
            && !sceneView->selectionModel()->selectedIndexes().isEmpty(), kWaitMs);
    bool treeRowSelected = false;
    for (const QModelIndex& index : sceneView->selectionModel()->selectedIndexes())
    {
        if (index.row() == 0)
        {
            treeRowSelected = true;
        }
    }
    QVERIFY2(treeRowSelected, "scene tree did not sync the viewport selection");

    // 清空选择：两处联动都必须回落。
    QTest::mouseClick(m_viewport->renderWidget(), Qt::LeftButton, Qt::NoModifier,
        toRenderWidgetPoint(screenPointForWorld(QPointF(80, 300))));
    QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 0, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) == nullptr, kWaitMs);
    QTRY_VERIFY_WITH_TIMEOUT(sceneView->selectionModel()->selectedIndexes().isEmpty(), kWaitMs);
}

// E2E-24：绘制全链路——真实窗口里逐个激活绘图工具，走「悬停预览 → 逐点落点 →
// 回退 → 完成 → 退出」，断言每次都能落成图元。用于把 DrawTools 从单测覆盖不到的
// 复杂工具（智能线/NURBS/样条/贝塞尔/多边形/多段线/形状/圆弧）拉到真实链路上。
void E2ETest::e2e24DrawingToolChain()
{
    RenderWidget* widget = m_viewport->renderWidget();
    QVERIFY(widget != nullptr);

    auto toPoint = [this](const QPointF& world) {
        return toRenderWidgetPoint(screenPointForWorld(world));
    };
    auto hover = [&](const QPointF& world) {
        sendMouse(widget, QEvent::MouseMove, toPoint(world), Qt::NoButton, Qt::NoButton);
    };
    auto click = [&](const QPointF& world) {
        hover(world);
        QTest::mouseClick(widget, Qt::LeftButton, Qt::NoModifier, toPoint(world));
    };
    auto dblclick = [&](const QPointF& world) {
        hover(world);
        QTest::mouseDClick(widget, Qt::LeftButton, Qt::NoModifier, toPoint(world));
    };
    auto drag = [&](const QPointF& from, const QPointF& to) {
        const QPoint a = toPoint(from);
        const QPoint b = toPoint(to);
        sendMouse(widget, QEvent::MouseButtonPress, a, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(widget, QEvent::MouseMove, a + (b - a) * i / 4, Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(widget, QEvent::MouseButtonRelease, b, Qt::LeftButton, Qt::NoButton);
    };
    auto key = [this](Qt::Key k) { QTest::keyClick(m_viewport, k); };

    auto activate = [this](const QString& name) {
        QVERIFY2(m_viewport->setActiveTool(name), qPrintable(name));
        QCOMPARE(m_viewport->activeToolName(), name);
    };
    auto entityCount = [this]() { return m_document->allEntityIdsQ().size(); };

    // 本用例只断言场景数据与相机几何，不依赖渲染刷新收敛：窗口未拿到前台/未在绘制时，
    // pendingLevel 可能长期不落 None，等它会让用例在无人值守环境里成倍变慢甚至卡住。
    auto fastReset = [this]() {
        m_selection->clear();
        m_viewport->setActiveTool(QStringLiteral("SelectTool"));
        m_document->clear();
        if (SceneEditService* edit = m_document->editService())
        {
            if (IUndoRedoManager* undo = edit->undoManager())
            {
                undo->clear();
            }
        }
        m_viewport->resetView();
    };

    // 单工具：清场 → 激活 → 逐点（每次落点前先悬停，覆盖预览）→ 可选回退 → 完成。
    auto run = [&](const QString& tool, const QVector<QPointF>& points, bool finishWithDoubleClick,
                   bool stepBack) {
        fastReset();
        activate(tool);
        const int before = entityCount();
        QVERIFY(!points.isEmpty());
        click(points.first());
        for (int i = 1; i < points.size(); ++i)
        {
            hover((points[i - 1] + points[i]) / 2.0);
            click(points[i]);
            if (stepBack && i == 1)
            {
                // 回退一个落点，再补回来：覆盖 stepBack/Backspace 分支。
                key(Qt::Key_Backspace);
                hover(points[i]);
            }
        }
        if (finishWithDoubleClick)
        {
            dblclick(points.back());
        }
        else
        {
            key(Qt::Key_Return);
        }
        const int created = entityCount() - before;
        QVERIFY2(created > 0, qPrintable(QStringLiteral("%1 created no entity").arg(tool)));
        key(Qt::Key_Escape);
    };

    // 1 点/2 点定形工具：第 2 次点击即完成。
    run(QStringLiteral("PointTool"), { QPointF(-40, -40) }, false, false);
    run(QStringLiteral("LineTool"), { QPointF(-100, -60), QPointF(60, -20) }, false, false);
    run(QStringLiteral("RectangleTool"), { QPointF(-100, -60), QPointF(60, 20) }, false, false);
    run(QStringLiteral("EllipseTool"), { QPointF(-40, -20), QPointF(80, 60) }, false, false);
    run(QStringLiteral("TriangleTool"), { QPointF(-100, -40), QPointF(60, -40) }, false, false);
    run(QStringLiteral("CircleTool"), { QPointF(-20, 0), QPointF(60, 0) }, false, false);

    // 圆弧：圆心 → 起点 → 终点（第 3 次点击完成）。
    run(QStringLiteral("ArcTool"), { QPointF(-20, 0), QPointF(60, 0), QPointF(-20, 60) }, false, false);

    // 多段构造工具：悬停预览 + 回退 + Enter/双击两种完成手势。
    run(QStringLiteral("PolyLineTool"),
        { QPointF(-100, -80), QPointF(-40, -20), QPointF(20, -80), QPointF(80, -20) }, true, true);
    run(QStringLiteral("PolygonTool"),
        { QPointF(-100, -80), QPointF(0, -100), QPointF(80, -20), QPointF(0, 40) }, false, true);
    run(QStringLiteral("BezierTool"),
        { QPointF(-100, -40), QPointF(-60, -100), QPointF(-20, 20), QPointF(60, -40) }, false, false);
    run(QStringLiteral("Bezier2Tool"),
        { QPointF(-100, -40), QPointF(-20, -100), QPointF(60, 20), QPointF(100, -40) }, true, false);
    run(QStringLiteral("SplineTool"),
        { QPointF(-100, -40), QPointF(-60, -100), QPointF(-20, 20), QPointF(60, -40) }, false, true);
    run(QStringLiteral("NurbsTool"),
        { QPointF(-100, -40), QPointF(-60, -100), QPointF(-20, 20), QPointF(60, -40) }, true, false);

    // 智能线：点击成直线段 + 拖动成曲线段两种输入，最后 Enter 收束。
    fastReset();
    activate(QStringLiteral("SmartLineTool"));
    {
        const int before = entityCount();
        click(QPointF(-100, -60));
        click(QPointF(0, -60));
        drag(QPointF(-80, 0), QPointF(-20, 40));
        click(QPointF(60, 20));
        key(Qt::Key_Return);
        QVERIFY2(entityCount() > before, "SmartLineTool created no entity");
        key(Qt::Key_Escape);
    }

    // 智能线第二段：Backspace 回退已落点 + 双击收束，覆盖多段与双击完成。
    fastReset();
    activate(QStringLiteral("SmartLineTool"));
    {
        const int before = entityCount();
        click(QPointF(-100, -60));
        click(QPointF(0, -60));
        key(Qt::Key_Backspace);
        click(QPointF(-40, -20));
        click(QPointF(60, -20));
        dblclick(QPointF(100, 20));
        QVERIFY2(entityCount() > before, "SmartLineTool double-click finish created no entity");
        key(Qt::Key_Escape);
    }

    // 圆弧回退：第二点后 Backspace 回退，再补齐三点完成。
    fastReset();
    activate(QStringLiteral("ArcTool"));
    {
        const int before = entityCount();
        click(QPointF(-60, -20));
        click(QPointF(40, -20));
        hover(QPointF(-60, 40));
        key(Qt::Key_Backspace);
        click(QPointF(40, -20));
        click(QPointF(-60, 40));
        QVERIFY2(entityCount() > before, "ArcTool stepBack then complete created no entity");
    }

    // 取消分支：每个多段工具落第一个点后 Esc，必须回到空闲且不落图元。
    for (const QString& tool : { QStringLiteral("SmartLineTool"), QStringLiteral("PolyLineTool"),
             QStringLiteral("PolygonTool"), QStringLiteral("BezierTool"), QStringLiteral("Bezier2Tool"),
             QStringLiteral("SplineTool"), QStringLiteral("NurbsTool") })
    {
        fastReset();
        activate(tool);
        click(QPointF(-40, -40));
        hover(QPointF(0, 0));
        key(Qt::Key_Escape);
        QVERIFY2(entityCount() == 0, qPrintable(tool + QStringLiteral(" left an entity after Esc")));
        ITool* active = m_viewport->toolManager()->getActiveTool();
        QVERIFY(active != nullptr);
        QVERIFY2(!active->isDrawingActive(), qPrintable(tool + QStringLiteral(" did not return to idle")));
    }

    // NURBS：Ctrl+滚轮调权重（工具先于导航消费滚轮）。
    fastReset();
    activate(QStringLiteral("NurbsTool"));
    click(QPointF(-80, -40));
    click(QPointF(-20, -80));
    click(QPointF(40, -40));
    {
        const QPointF anchor = QPointF(toPoint(QPointF(40, -40)));
        QWheelEvent wheel(anchor, QPointF(m_viewport->mapToGlobal(anchor.toPoint())), QPoint(),
            QPoint(0, 120), Qt::NoButton, Qt::ControlModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(m_viewport, &wheel);
    }
    key(Qt::Key_Return);
    QVERIFY2(entityCount() > 0, "NurbsTool created no entity after weight adjust");
    key(Qt::Key_Escape);

    // Gizmo 变换：整体平移 / 角点缩放 / 旋转手柄，均需真实改变包围盒。
    fastReset();
    {
        const QString polyId = m_document->createPolygon(
            QVector<QPointF>{ QPointF(0, 0), QPointF(200, 0), QPointF(200, 100), QPointF(0, 100) });
        QVERIFY(!polyId.isEmpty());
        m_viewport->zoomToFit();

        auto entityBBox = [this](const QString& id) {
            bool ok = false;
            const Eg::EntityId eid = static_cast<Eg::EntityId>(id.toULongLong(&ok));
            Eg::SceneManager* scene = m_document->editService() ? m_document->editService()->sceneManager() : nullptr;
            Eg::AprEntity* entity = (ok && scene) ? scene->findAprEntityById(eid) : nullptr;
            return entity ? entity->getBbox() : Ut::BBox2d();
        };

        // 点在底边上选中（避开底边中点的缩放手柄）。
        click(QPointF(50, 0));
        QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);

        const Ut::BBox2d movedFrom = entityBBox(polyId);
        QVERIFY(movedFrom.isValid());
        const QPoint bodyStart = toPoint(QPointF(50, 0));
        const QPoint dragPx(60, 40);
        sendMouse(widget, QEvent::MouseButtonPress, bodyStart, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(widget, QEvent::MouseMove, bodyStart + dragPx * i / 4, Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(widget, QEvent::MouseButtonRelease, bodyStart + dragPx, Qt::LeftButton, Qt::NoButton);
        QTRY_VERIFY_WITH_TIMEOUT(entityBBox(polyId).center().x() > movedFrom.center().x() + 5.0
                && entityBBox(polyId).center().y() < movedFrom.center().y() - 5.0,
            kWaitMs);

        // 角点缩放：从右上角手柄向外拖。
        const Ut::BBox2d scaledFrom = entityBBox(polyId);
        const QPointF corner(scaledFrom.maxPt.x(), scaledFrom.maxPt.y());
        const QPoint cornerScreen = toPoint(corner);
        const QPointF scaleTo(corner.x() + 60.0, corner.y() + 40.0);
        const QPoint scaleEnd = toPoint(scaleTo);
        sendMouse(widget, QEvent::MouseButtonPress, cornerScreen, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(widget, QEvent::MouseMove, cornerScreen + (scaleEnd - cornerScreen) * i / 4,
                Qt::NoButton, Qt::LeftButton);
        }
        sendMouse(widget, QEvent::MouseButtonRelease, scaleEnd, Qt::LeftButton, Qt::NoButton);
        QTRY_VERIFY_WITH_TIMEOUT(entityBBox(polyId).width() > scaledFrom.width() + 5.0
                && entityBBox(polyId).height() > scaledFrom.height() + 5.0,
            kWaitMs);

        // 旋转：手柄在角点外侧 28 物理像素，按 worldPinned 公式换算。
        const Ut::BBox2d rotatedFrom = entityBBox(polyId);
        const QPointF center(rotatedFrom.center().x(), rotatedFrom.center().y());
        const QPointF topRight(rotatedFrom.maxPt.x(), rotatedFrom.maxPt.y());
        QPointF dir(topRight.x() - center.x(), topRight.y() - center.y());
        const double dirLen = std::hypot(dir.x(), dir.y());
        QVERIFY(dirLen > 1e-9);
        dir /= dirLen;
        const double p2w = widget->pixelToWorldScale();
        const QPointF rotateHandle = topRight + dir * (28.0 * p2w);
        const QPoint rotateStart = toPoint(rotateHandle);
        // 沿「角点→中心」的屏幕法向做切向拖动；径向拖动不产生角度变化。
        const QPointF screenRadial(rotateStart - toPoint(center));
        const double radialLen = std::hypot(screenRadial.x(), screenRadial.y());
        QVERIFY(radialLen > 1e-9);
        const QPointF tangent(-screenRadial.y() / radialLen, screenRadial.x() / radialLen);
        const QPoint dragDelta(qRound(tangent.x() * 50.0), qRound(tangent.y() * 50.0));
        sendMouse(widget, QEvent::MouseButtonPress, rotateStart, Qt::LeftButton, Qt::LeftButton);
        for (int i = 1; i <= 4; ++i)
        {
            sendMouse(widget, QEvent::MouseMove, rotateStart + dragDelta * i / 4, Qt::NoButton,
                Qt::LeftButton);
        }
        sendMouse(widget, QEvent::MouseButtonRelease, rotateStart + dragDelta, Qt::LeftButton, Qt::NoButton);
        QTRY_VERIFY_WITH_TIMEOUT(std::fabs(entityBBox(polyId).width() - rotatedFrom.width()) > 2.0
                || std::fabs(entityBBox(polyId).height() - rotatedFrom.height()) > 2.0,
            kWaitMs);
    }

    // 选择工具键盘分支：方向键微移 + Ctrl+A 全选。
    fastReset();
    {
        const QString lineId = m_document->createLine(QPointF(0, 0), QPointF(200, 0));
        QVERIFY(!lineId.isEmpty());
        m_viewport->zoomToFit();
        m_selection->select(lineId.toUtf8().constData());
        QCOMPARE(selectedIds().size(), 1);

        const Ut::BBox2d beforeNudge = [this, lineId]() {
            bool ok = false;
            const Eg::EntityId eid = static_cast<Eg::EntityId>(lineId.toULongLong(&ok));
            Eg::SceneManager* scene = m_document->editService() ? m_document->editService()->sceneManager() : nullptr;
            Eg::AprEntity* entity = (ok && scene) ? scene->findAprEntityById(eid) : nullptr;
            return entity ? entity->getBbox() : Ut::BBox2d();
        }();
        QVERIFY(beforeNudge.isValid());
        auto nudgedRight = [this, lineId, beforeNudge]() {
            bool ok = false;
            const Eg::EntityId eid = static_cast<Eg::EntityId>(lineId.toULongLong(&ok));
            Eg::SceneManager* scene = m_document->editService() ? m_document->editService()->sceneManager() : nullptr;
            Eg::AprEntity* entity = (ok && scene) ? scene->findAprEntityById(eid) : nullptr;
            return entity && entity->getBbox().center().x() > beforeNudge.center().x();
        };
        QTest::keyClick(m_viewport, Qt::Key_Right);
        QTRY_VERIFY_WITH_TIMEOUT(nudgedRight(), kWaitMs);

        QTest::keyClick(m_viewport, Qt::Key_A, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(selectedIds().size(), 1, kWaitMs);
    }
}

// E2E-14：面板比 SceneTreeBinding 活得更久——绑定销毁后懒加载回调必须返回空，
// 不得解引用已销毁的场景（防 UAF）。本用例会销毁客户模块，必须放在最后。
// 3D 入口冒烟：profile 的 view.switch_to_3d 最终必须挂出 Viewport3D，
// 并且渲染控件已完成 initialize；否则用户只会看到一块空占位。
// 放在 e2e14 之前（e2e14 会销毁客户模块），跑完切回 2D 供后续用例继续使用。
void E2ETest::e2e25SwitchTo3D()
{
#if BUILD_UI3D
    QVERIFY(m_viewportProvider != nullptr);

    // 先在 2D 选中一条线，让共享属性面板/场景树装载 2D 数据。
    const QString lineId = addLine(QPointF(0, 0), QPointF(100, 0));
    QVERIFY(!lineId.isEmpty());
    m_selection->select(lineId.toUtf8().constData());
    m_runtime->activatePanel(QStringLiteral("scene"));
    m_runtime->activatePanel(QStringLiteral("inspector"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:scene")) != nullptr
            && m_window->findChild<QWidget*>(QStringLiteral("panel:inspector")) != nullptr;
    }, kWaitMs));

    auto* scenePanel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    auto* propsPanel = m_window->findChild<QWidget*>(QStringLiteral("panel:inspector"));
    QVERIFY(scenePanel != nullptr);
    QVERIFY(propsPanel != nullptr);
    auto* sceneView = scenePanel->findChild<QTreeView*>();
    auto* inspector = propsPanel->findChild<PropertyInspectorWidget*>();
    QVERIFY(sceneView != nullptr);
    QVERIFY(inspector != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(sceneView->model()->rowCount(), 1, kWaitMs);

    // 顶部工具栏按模式重建：2D 命令集 / 3D 命令集（旧 top.toolbar.3d）。
    auto topToolBarActionIds = [this]() {
        QStringList ids;
        auto* bar = m_window->findChild<QToolBar*>(QStringLiteral("panel:editToolbar"));
        if (!bar)
            return ids;
        const QList<QAction*> actions = bar->actions();
        for (const QAction* action : actions)
        {
            if (action && !action->isSeparator())
                ids.append(action->objectName());
        }
        return ids;
    };
    QVERIFY2(topToolBarActionIds().contains(QStringLiteral("msui.action.edit.mirror_horizontal")),
        "2D top toolbar must show the 2D command set");

    m_runtime->invoke(QStringLiteral("view.switch_to_3d"));

    auto* adapter3D = dynamic_cast<CadPorts::Viewport3DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(adapter3D != nullptr, "3D switch must mount a Viewport3DAdapter");
    Viewport3D* viewport3D = adapter3D->raw();
    QVERIFY2(viewport3D != nullptr, "3D adapter must own a Viewport3D");
    QTRY_VERIFY_WITH_TIMEOUT(viewport3D->isVisible(), kWaitMs);
    QVERIFY2(viewport3D->renderer() != nullptr, "3D renderer must be created");
    QTRY_VERIFY_WITH_TIMEOUT(viewport3D->isRendererReady(), kWaitMs);
    QVERIFY2(adapter3D->hasBoundRenderWidget(), "3D edit service must bind the render widget");

    // 切到 3D 后，共享面板必须改用 3D 数据源：2D 选中内容不得残留，
    // 场景树切到 3D 模型（当前 3D 场景为空）。
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) == nullptr, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(sceneView->model()->rowCount(), 0, kWaitMs);

    // 3D 顶部工具栏必须切到 3D 命令集（对齐旧 top.toolbar.3d），不能继续挂 2D 编辑命令。
    const QStringList topBar3D = topToolBarActionIds();
    QVERIFY2(topBar3D.contains(QStringLiteral("msui.action.edit.select_all")),
        "3D top toolbar must contain edit.select_all");
    QVERIFY2(topBar3D.contains(QStringLiteral("msui.action.edit.clear_selection")),
        "3D top toolbar must contain edit.clear_selection");
    QVERIFY2(topBar3D.contains(QStringLiteral("msui.action.edit.delete")),
        "3D top toolbar must contain edit.delete");
    QVERIFY2(!topBar3D.contains(QStringLiteral("msui.action.edit.mirror_horizontal")),
        "3D top toolbar must not keep 2D-only commands");

    // 图层色块只属于 2D 场景：3D 工作台必须隐藏。
    auto* layersPanel = m_window->findChild<QWidget*>(QStringLiteral("panel:layers"));
    QVERIFY2(layersPanel != nullptr, "layers panel must exist in the profile");
    QVERIFY2(layersPanel->isHidden(), "2D layers strip must be hidden in 3D");

    QPointer<Viewport3D> firstViewport3D(viewport3D);

    // 切回 2D，避免 e2e14 及清理阶段拿到悬空的旧视口。
    m_runtime->invoke(QStringLiteral("view.switch_to_2d"));

    // 旧 3D 视口必须真正销毁，编辑服务也要随之解绑。
    QTRY_VERIFY_WITH_TIMEOUT(firstViewport3D.isNull(), kWaitMs);

    // 切回 2D 后恢复 2D 数据源。
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(sceneView->model()->rowCount(), 1, kWaitMs);
    QVERIFY2(!layersPanel->isHidden(), "2D layers strip must come back after leaving 3D");

    // 切回 2D：顶部工具栏必须恢复 2D 命令集。
    const QStringList topBar2D = topToolBarActionIds();
    QVERIFY2(topBar2D.contains(QStringLiteral("msui.action.edit.mirror_horizontal")),
        "2D top toolbar must come back after leaving 3D");
    QVERIFY2(!topBar2D.contains(QStringLiteral("msui.action.edit.clear_selection")),
        "2D top toolbar must not keep 3D-only commands");

    // 再切一次 3D：旧渲染控件已销毁，若服务没有解绑，这次绑定会解引用悬空指针。
    m_runtime->invoke(QStringLiteral("view.switch_to_3d"));
    auto* adapter3DAgain = dynamic_cast<CadPorts::Viewport3DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(adapter3DAgain != nullptr, "second 3D switch must mount a Viewport3DAdapter");
    Viewport3D* secondViewport3D = adapter3DAgain->raw();
    QVERIFY2(secondViewport3D != nullptr, "second 3D adapter must own a Viewport3D");
    QTRY_VERIFY_WITH_TIMEOUT(secondViewport3D->isRendererReady(), kWaitMs);
    QVERIFY2(adapter3DAgain->hasBoundRenderWidget(), "second 3D viewport must rebind the edit service");

    // 最后切回 2D，供后续用例继续使用。
    m_runtime->invoke(QStringLiteral("view.switch_to_2d"));
    QTRY_VERIFY_WITH_TIMEOUT(inspector->editorFor(QStringLiteral("Name")) != nullptr, kWaitMs);
    QTRY_COMPARE_WITH_TIMEOUT(sceneView->model()->rowCount(), 1, kWaitMs);

    m_adapter = dynamic_cast<CadPorts::RenderViewport2DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(m_adapter != nullptr, "switching back must remount RenderViewport2DAdapter");
    m_viewport = m_adapter->raw();
    QVERIFY(m_viewport != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->renderWidget() != nullptr
            && m_viewport->renderWidget()->isInitialized(),
        kWaitMs);
#else
    QSKIP("BUILD_UI3D is off; 3D viewport is intentionally a placeholder");
#endif
}

void E2ETest::e2e26ThreeDToolbarAndContextMenu()
{
#if BUILD_UI3D
    QVERIFY(m_viewportProvider != nullptr);

    m_runtime->invoke(QStringLiteral("view.switch_to_3d"));

    auto* adapter3D = dynamic_cast<CadPorts::Viewport3DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(adapter3D != nullptr, "3D switch must mount a Viewport3DAdapter");
    Viewport3D* viewport3D = adapter3D->raw();
    QVERIFY2(viewport3D != nullptr, "3D adapter must own a Viewport3D");
    QTRY_VERIFY_WITH_TIMEOUT(viewport3D->isRendererReady(), kWaitMs);

    auto topToolBarActionIds = [this]() {
        QStringList ids;
        auto* bar = m_window->findChild<QToolBar*>(QStringLiteral("panel:editToolbar"));
        if (!bar)
            return ids;
        for (const QAction* action : bar->actions())
        {
            if (action && !action->isSeparator())
                ids.append(action->objectName());
        }
        return ids;
    };

    // 3D 工具条必须覆盖变换模式、视图预设和显示勾选，而不是固定三条。
    const QStringList topBar3D = topToolBarActionIds();
    for (const char* commandId : { "msui.action.edit.transform_translate",
             "msui.action.edit.transform_rotate",
             "msui.action.edit.transform_scale",
             "msui.action.edit.mirror",
             "msui.action.view.isometric",
             "msui.action.view.fit_all",
             "msui.action.view.reset",
             "msui.action.view.wireframe",
             "msui.action.view.grid",
             "msui.action.view.bbox",
             "msui.action.view.floor",
             "msui.action.view.toolpath_xray" })
    {
        QVERIFY2(topBar3D.contains(QString::fromLatin1(commandId)),
            qPrintable(QStringLiteral("3D top toolbar missing %1").arg(QString::fromLatin1(commandId))));
    }
    QVERIFY2(!topBar3D.contains(QStringLiteral("msui.action.edit.mirror_horizontal")),
        "3D top toolbar must not keep 2D-only commands");

    // 显示勾选命令必须由共享 QAction 承载 checkable 态。
    for (const char* commandId : { "view.wireframe", "view.grid", "view.bbox", "view.floor" })
    {
        QAction* action = m_runtime->commandAction(QString::fromLatin1(commandId));
        QVERIFY2(action != nullptr, qPrintable(QStringLiteral("missing action for %1").arg(QString::fromLatin1(commandId))));
        QVERIFY2(action->isCheckable(), qPrintable(QStringLiteral("action must be checkable: %1").arg(QString::fromLatin1(commandId))));
    }

    // 右键 canvas.3d 补齐与 2D 对等的编辑/选择/视图项。
    {
        std::unique_ptr<QMenu> menu(m_runtime->createContextMenu(QStringLiteral("canvas.3d"), nullptr));
        QVERIFY2(menu != nullptr, "canvas.3d context menu must exist");
        QStringList ids;
        for (const QAction* action : menu->actions())
        {
            if (action && !action->isSeparator())
                ids.append(action->objectName());
        }
        for (const char* commandId : { "msui.action.edit.delete",
                 "msui.action.edit.select_all",
                 "msui.action.edit.clear_selection",
                 "msui.action.edit.invert_selection",
                 "msui.action.edit.transform_translate",
                 "msui.action.view.zoom_in",
                 "msui.action.view.fit_all",
                 "msui.action.view.reset",
                 "msui.action.view.wireframe",
                 "msui.action.view.grid",
                 "msui.action.view.toolpath_xray" })
        {
            QVERIFY2(ids.contains(QString::fromLatin1(commandId)),
                qPrintable(QStringLiteral("canvas.3d missing %1").arg(QString::fromLatin1(commandId))));
        }
        QVERIFY2(!ids.contains(QStringLiteral("msui.action.edit.copy")),
            "canvas.3d must not expose 2D-only copy");
        QVERIFY2(!ids.contains(QStringLiteral("msui.action.view.layer_manager")),
            "canvas.3d must not expose 2D layer manager");
    }

    // 工具栏重建后，共享 QAction 的勾选态必须保持（wireframe/grid/bbox/floor 同一口径）。
    // 显示勾选命令使用共享 QAction：切换后动作对象/可勾选状态不变，触发后 checked 翻转。
    QAction* grid = m_runtime->commandAction(QStringLiteral("view.grid"));
    QVERIFY(grid != nullptr);
    const bool gridBefore = grid->isChecked();
    grid->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(grid->isChecked(), !gridBefore, kWaitMs);

    // 恢复默认，避免影响后续用例。
    grid->trigger();
    QTRY_COMPARE_WITH_TIMEOUT(grid->isChecked(), gridBefore, kWaitMs);

    // 切回 2D，供后续用例继续使用。
    // 说明：2D<->3D 往返重绑契约已由 e2e25 覆盖；此处不再做第二轮 3D 往返，
    // 避免部分 NVIDIA OpenGL 驱动在快速重建 3D viewport 时于 nvoglv64 中崩溃。
    m_runtime->invoke(QStringLiteral("view.switch_to_2d"));
    m_adapter = dynamic_cast<CadPorts::RenderViewport2DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(m_adapter != nullptr, "switching back must remount RenderViewport2DAdapter");
    m_viewport = m_adapter->raw();
    QVERIFY(m_viewport != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->renderWidget() != nullptr
            && m_viewport->renderWidget()->isInitialized(),
        kWaitMs);
#else
    QSKIP("BUILD_UI3D is off; 3D viewport is intentionally a placeholder");
#endif
}

// E2E-27：Shell 的 3D 工作台必须真正接通建模/反选/撤销，而不只是把按钮亮着。
void E2ETest::e2e27Shell3DModelingCommands()
{
#if BUILD_UI3D && defined(ENABLE_GEOMODELCORE)
    QVERIFY(m_viewportProvider != nullptr);

    m_runtime->invoke(QStringLiteral("view.switch_to_3d"));
    auto* adapter3D = dynamic_cast<CadPorts::Viewport3DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(adapter3D != nullptr, "3D switch must mount a Viewport3DAdapter");
    Viewport3D* viewport3D = adapter3D->raw();
    QVERIFY2(viewport3D != nullptr, "3D adapter must own a Viewport3D");
    QTRY_VERIFY_WITH_TIMEOUT(viewport3D->isRendererReady(), kWaitMs);

    auto* scene = viewport3D->sceneManager();
    QVERIFY2(scene != nullptr, "3D viewport must bind a SceneManager3D");
    const size_t countBefore = scene->getEntityCount();

    QAction* makeBox = m_runtime->commandAction(QStringLiteral("model.make_box"));
    QVERIFY2(makeBox != nullptr, "model.make_box action not found");
    QVERIFY2(makeBox->isEnabled(), "model.make_box must be enabled on registered 3D bus");
    makeBox->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(scene->getEntityCount() == countBefore + 1, kWaitMs);
    const size_t countAfterMake = scene->getEntityCount();

    Eg::AprMeshEntity* entity = nullptr;
    scene->forEachEntity([](Eg::AprMeshEntity* e, void* ctx) {
        auto* out = static_cast<Eg::AprMeshEntity**>(ctx);
        if (!*out)
            *out = e;
    }, &entity);
    QVERIFY2(entity != nullptr, "make_box must add a mesh entity to the 3D scene");

    scene->selectEntity(entity);
    QCOMPARE(scene->getSelectedEntityCount(), size_t{1});

    QAction* invert = m_runtime->commandAction(QStringLiteral("edit.invert_selection"));
    QVERIFY2(invert != nullptr, "edit.invert_selection action not found");
    QVERIFY2(invert->isEnabled(), "edit.invert_selection must be enabled on registered 3D bus");
    invert->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(scene->getSelectedEntityCount() == size_t{0}, kWaitMs);
    invert->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(scene->getSelectedEntityCount() == size_t{1}, kWaitMs);

    // 反选不应进撤销栈；undo 只回退刚才的建模操作。
    QAction* undo = m_runtime->commandAction(QStringLiteral("edit.undo"));
    QVERIFY2(undo != nullptr, "edit.undo action not found");
    QVERIFY2(undo->isEnabled(), "edit.undo must be enabled after model.make_box");
    undo->trigger();
    QTRY_VERIFY_WITH_TIMEOUT(scene->getEntityCount() == countBefore, kWaitMs);

    QJsonObject trace;
    trace.insert(QStringLiteral("entitiesCreated"), static_cast<int>(countAfterMake - countBefore));
    trace.insert(QStringLiteral("invertSelectionWorked"), true);
    trace.insert(QStringLiteral("undoRestoredEntityCount"), true);
    recordCase(QStringLiteral("E2E-27"), trace);

    m_runtime->invoke(QStringLiteral("view.switch_to_2d"));
    m_adapter = dynamic_cast<CadPorts::RenderViewport2DAdapter*>(m_viewportProvider->cadViewport());
    QVERIFY2(m_adapter != nullptr, "switching back must remount RenderViewport2DAdapter");
    m_viewport = m_adapter->raw();
    QVERIFY(m_viewport != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(m_viewport->renderWidget() != nullptr
            && m_viewport->renderWidget()->isInitialized(),
        kWaitMs);
#else
    QSKIP("BUILD_UI3D/GeoModelCore is off; 3D modeling commands are unavailable in this build");
#endif
}

void E2ETest::e2e14PanelOutlivesBinding()
{
    addLine(QPointF(0, 0), QPointF(100, 0));
    m_runtime->activatePanel(QStringLiteral("scene"));
    QVERIFY(QTest::qWaitFor([this]() {
        return m_window->findChild<QWidget*>(QStringLiteral("panel:scene")) != nullptr;
    }, kWaitMs));

    auto* panel = m_window->findChild<QWidget*>(QStringLiteral("panel:scene"));
    QVERIFY(panel != nullptr);
    auto* view = panel->findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QAbstractItemModel* model = view->model();
    QVERIFY(model != nullptr);
    QTRY_VERIFY_WITH_TIMEOUT(model->rowCount() > 0, kWaitMs);

    const QString nameBefore = model->index(0, 1).data(Qt::DisplayRole).toString();
    QVERIFY2(!nameBefore.isEmpty(), "precondition: row meta provider must be alive");

    // 销毁客户模块：绑定与场景先于面板销毁，面板仍由外壳运行时/窗口持有。
    if (m_module.runtimeBinding)
    {
        m_module.runtimeBinding->bindRuntime(nullptr);
    }
    if (m_module.owner)
    {
        m_module.owner->destroy();
        m_module.owner = nullptr;
    }
    m_module.runtimeBinding = nullptr;
    m_booted = false;
    m_document = nullptr;
    m_viewport = nullptr;
    m_selection = nullptr;
    m_viewportProvider = nullptr;
    m_adapter = nullptr;

    // 行仍在模型里；回调若不判绑定存活就会解引用死场景。
    QCOMPARE(model->rowCount(), 1);
    QVERIFY(model->index(0, 1).data(Qt::DisplayRole).toString().isEmpty());
    QVERIFY(model->index(0, 2).data(Qt::DisplayRole).toString().isEmpty());
}

// ---------------------------------------------------------------------------
// S9 自动化冒烟（原手工清单）：合成拖放 + 驱动文件对话框，覆盖两条导入入口。
// ---------------------------------------------------------------------------

namespace
{
    // 与手工冒烟样例 dist/smoke-assets/smoke-line.dxf 同内容：最小 DXF，一条 LINE。
    const char kSmokeLineDxf[] =
        "0\nSECTION\n  2\nENTITIES\n  0\nLINE\n  8\n0\n 10\n0\n 20\n0\n 11\n100\n 21\n50\n"
        "  0\nENDSEC\n  0\nEOF\n";

    bool writeSmokeLineDxf(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly))
            return false;
        return file.write(kSmokeLineDxf) == qint64(sizeof(kSmokeLineDxf) - 1);
    }

    // 对话框探测（同 tstFileDialog 的 DialogProbe 手法）：exec() 阻塞期间经定时器
    // 找到对话框后记录父窗口归属并执行 accept/reject；超时兜底放行，显式失败。
    // 诊断增强：除 QFileDialog 外也抓任意 QDialog（记录真实类名），保证 exec() 一定放行。
    struct E2EDialogProbe : QObject
    {
        QFileDialog* dialog = nullptr;
        QDialog* anyDialog = nullptr;
        QString dialogClass;
        bool parentedToWindow = false;
        bool timedOut = false;
        std::function<void(QFileDialog*)> onShown;
        QMainWindow* expectedParent = nullptr;

        ~E2EDialogProbe() override
        {
            if (qApp)
                qApp->removeEventFilter(this);
        }

        // 事件驱动捕获：Show 事件无论何时到达都能立即命中；
        // 轮询窗口一旦错过迟到对话框，exec() 就会永久阻塞到 watchdog。
        void arm(QMainWindow* parent)
        {
            expectedParent = parent;
            qApp->installEventFilter(this);
            // 看门狗兜底：30s 内未捕获则置 timedOut 并关掉已出现的模态框，让 exec() 返回。
            QPointer<E2EDialogProbe> guard(this);
            QTimer::singleShot(30000, qApp, [guard]() {
                if (!guard || guard->dialog || guard->anyDialog)
                    return;
                guard->timedOut = true;
                for (QWidget* widget : QApplication::topLevelWidgets())
                {
                    if (auto* modal = qobject_cast<QDialog*>(widget))
                        modal->reject();
                }
            });
        }

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override
        {
            if (dialog || anyDialog || event->type() != QEvent::Show)
                return QObject::eventFilter(watched, event);
            if (auto* fileDialog = qobject_cast<QFileDialog*>(watched))
            {
                dialog = fileDialog;
                anyDialog = fileDialog;
                dialogClass = QString::fromUtf8(fileDialog->metaObject()->className());
                // QDialog 自身即 window()，判父归属要看 parentWidget() 的顶层是否宿主。
                parentedToWindow = fileDialog->parentWidget() != nullptr
                    && fileDialog->parentWidget()->window() == expectedParent;
                if (onShown)
                {
                    // 延迟到 exec() 的事件循环启动后执行，避免 Show 期间 accept()/reject() 被吞。
                    QPointer<QFileDialog> captured(fileDialog);
                    const auto action = onShown;
                    QTimer::singleShot(0, qApp, [captured, action]() {
                        if (captured)
                            action(captured);
                    });
                }
                return QObject::eventFilter(watched, event);
            }
            if (auto* modal = qobject_cast<QDialog*>(watched); modal && modal->isModal() && modal->isVisible())
            {
                // 非 QFileDialog 的模态对话框：记录并关闭，让 exec() 放行。
                anyDialog = modal;
                dialogClass = QString::fromUtf8(modal->metaObject()->className());
                modal->reject();
            }
            return QObject::eventFilter(watched, event);
        }
    };
}

// 合成拖放事件走完整链路（DropEventRouter → FileDropHandler 适配/文档落点 → 导入）：
// 受支持扩展名导入到活动文档；不支持的扩展名不接受、不导入。
void E2ETest::e2e28FileDropImport()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dxfPath = dir.filePath(QStringLiteral("smoke-line.dxf"));
    QVERIFY(writeSmokeLineDxf(dxfPath));
    const QString txtPath = dir.filePath(QStringLiteral("smoke-unsupported.txt"));
    QFile txt(txtPath);
    QVERIFY(txt.open(QIODevice::WriteOnly));
    txt.write("not importable");
    txt.close();

    const QPoint center = m_window->rect().center();

    auto* mime = new QMimeData;
    mime->setUrls({ QUrl::fromLocalFile(dxfPath) });
    QDragEnterEvent enter(center, Qt::CopyAction, mime, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(m_window.get(), &enter);
    QVERIFY2(enter.isAccepted(), "supported extension drag was not accepted");

    QDropEvent drop(center, Qt::CopyAction, mime, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(m_window.get(), &drop);
    QTRY_COMPARE_WITH_TIMEOUT(m_document->allEntityIdsQ().size(), 1, kWaitMs);
    waitUiSettled();

    // 反例：不支持的扩展名不得被接受，也不得产生导入。
    auto* badMime = new QMimeData;
    badMime->setUrls({ QUrl::fromLocalFile(txtPath) });
    QDragEnterEvent badEnter(center, Qt::CopyAction, badMime, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(m_window.get(), &badEnter);
    QVERIFY2(!badEnter.isAccepted(), "unsupported extension drag must not be accepted");

    QDropEvent badDrop(center, Qt::CopyAction, badMime, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(m_window.get(), &badDrop);
    QTest::qWait(300);  // 给潜在误导入留观察窗口
    QCOMPARE(m_document->allEntityIdsQ().size(), 1);
    waitUiSettled();
}

// 驱动 shell 文件对话框链路（选中导入 / 取消）：对话框必须挂在宿主主窗口下。
void E2ETest::e2e29ImportDialogSelectAndCancel()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString dxfPath = dir.filePath(QStringLiteral("smoke-line.dxf"));
    QVERIFY(writeSmokeLineDxf(dxfPath));

    QAction* importAction = m_runtime->commandAction(QStringLiteral("file.import_dxf"));
    QVERIFY2(importAction != nullptr, "file.import_dxf action not found");
    QVERIFY(importAction->isEnabled());

    // 选中路径：对话框挂主窗口（冒烟项 5 自动化），接受后导入一条线。
    E2EDialogProbe acceptProbe;
    acceptProbe.onShown = [&dxfPath](QFileDialog* dialog) {
        dialog->selectFile(dxfPath);
        QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection);
    };
    acceptProbe.arm(m_window.get());
    importAction->trigger();
    if (!acceptProbe.dialog)
        qWarning().noquote() << "[E2E] import dialog probe saw:" << acceptProbe.dialogClass
                             << "timedOut=" << acceptProbe.timedOut;
    QVERIFY(!acceptProbe.timedOut);
    QVERIFY(acceptProbe.dialog != nullptr);
    QVERIFY2(acceptProbe.parentedToWindow,
        "import dialog must be parented to the host main window");
    QTRY_COMPARE_WITH_TIMEOUT(m_document->allEntityIdsQ().size(), 1, kWaitMs);
    waitUiSettled();

    // 取消路径：命令视为已处理，无导入。
    E2EDialogProbe rejectProbe;
    rejectProbe.onShown = [](QFileDialog* dialog) {
        QMetaObject::invokeMethod(dialog, "reject", Qt::DirectConnection);
    };
    rejectProbe.arm(m_window.get());
    importAction->trigger();
    QVERIFY(!rejectProbe.timedOut);
    QVERIFY(rejectProbe.dialog != nullptr);
    QTest::qWait(300);
    QCOMPARE(m_document->allEntityIdsQ().size(), 1);
    waitUiSettled();
}

void E2ETest::cleanupTestCase()
{
    if (m_module.runtimeBinding)
    {
        m_module.runtimeBinding->bindRuntime(nullptr);
    }
    m_runtime.reset();
    if (m_module.owner)
    {
        m_module.owner->destroy();
        m_module.owner = nullptr;
    }
    m_dialogs.reset();
    m_widgets.reset();
    m_flags.reset();
    m_window.reset();
}

// 自动化前置：widget 形态文件对话框（macOS 原生面板不是 QWidget，无法寻址），
// 且不弹崩溃恢复对话框（残留恢复文件会无限等待人工点击）。
int main(int argc, char** argv)
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs, true);
    qputenv("APR_DISABLE_DOCUMENT_RECOVERY", "1");
    QApplication app(argc, argv);
    E2ETest test;
    return QTest::qExec(&test, argc, argv);
}
#include "tstE2E.moc"
