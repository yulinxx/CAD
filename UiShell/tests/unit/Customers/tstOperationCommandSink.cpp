#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <memory>

#include "OperationCommandSink.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#endif

namespace
{
    class RecordingOperation final : public IOperation
    {
    public:
        explicit RecordingOperation(OperationId id, int* calls, QVariantMap* params = nullptr)
            : m_id(id)
            , m_calls(calls)
            , m_params(params)
        {
        }

        OperationId id() const override { return m_id; }
        bool canExecute() const override { return true; }

        OperationResult execute(const OperationRequest& request) override
        {
            ++*m_calls;
            if (m_params)
                *m_params = request.params;
            OperationResult result;
            result.success = true;
            return result;
        }

    private:
        OperationId m_id;
        int* m_calls = nullptr;
        QVariantMap* m_params = nullptr;
    };

#if BUILD_UI3D
    void register3dRecording(OperationBus3D& bus, OperationId3D id, int* calls)
    {
        bus.registerOperation(std::make_unique<LambdaOperation3D>(id,
            [calls](OperationContext3D&, const OperationRequest3D&) {
                ++*calls;
                OperationResult3D result;
                result.success = true;
                return result;
            }));
    }
#endif
}

class OperationCommandSinkTest final : public QObject
{
    Q_OBJECT

private slots:
    // A01：普通 2D 菜单命令只进入当前 2D bus。
    void twoDMenuCommandUsesCurrentBus()
    {
        OperationBus bus;
        int calls = 0;
        QVariantMap params;
        bus.registry().registerOperation(std::make_unique<RecordingOperation>(
            OperationId::Edit_Undo, &calls, &params));
        Apr::OperationCommandSink sink;
        sink.setBus(&bus);
        sink.setThreeD(false);

        sink.dispatch(QStringLiteral("edit.undo"));

        QCOMPARE(calls, 1);
        QVERIFY(params.isEmpty());
    }

#if BUILD_UI3D
    // A02：3D 命中时不得执行隐藏的 2D 操作。
    void threeDHandlerWinsWithoutTwoDFallback()
    {
        Eg::SceneManager3D scene;
        OperationBus3D bus3d;
        OperationContext3D context;
        context.sceneManager = &scene;
        bus3d.setContext(context);
        int calls3d = 0;
        register3dRecording(bus3d, OperationId3D::Edit_Undo, &calls3d);
        OperationBus bus2d;
        int calls2d = 0;
        bus2d.registry().registerOperation(std::make_unique<RecordingOperation>(
            OperationId::Edit_Undo, &calls2d));

        Apr::OperationCommandSink sink;
        sink.setBus(&bus2d);
        sink.setBus3D(&bus3d);
        sink.setThreeD(true);
        sink.dispatch(QStringLiteral("edit.undo"));

        QCOMPARE(calls3d, 1);
        QCOMPARE(calls2d, 0);
    }

    // A03：3D 模式没有对应操作时不能落入隐藏的 2D bus。
    void threeDMissDoesNotRunHiddenTwoDOperation()
    {
        Eg::SceneManager3D scene;
        OperationBus3D bus3d;
        OperationContext3D context;
        context.sceneManager = &scene;
        bus3d.setContext(context);
        OperationBus bus2d;
        int calls2d = 0;
        bus2d.registry().registerOperation(std::make_unique<RecordingOperation>(
            OperationId::Edit_Align, &calls2d));

        Apr::OperationCommandSink sink;
        sink.setBus(&bus2d);
        sink.setBus3D(&bus3d);
        sink.setThreeD(true);
        sink.dispatch(QStringLiteral("edit.align_left"));

        QCOMPARE(calls2d, 0);
    }

    // A04：2D bus 缺失时保留原有 3D 回退。
    void missingTwoDBusStillFallsBackToThreeD()
    {
        Eg::SceneManager3D scene;
        OperationBus3D bus3d;
        OperationContext3D context;
        context.sceneManager = &scene;
        bus3d.setContext(context);
        int calls3d = 0;
        register3dRecording(bus3d, OperationId3D::Edit_Undo, &calls3d);

        Apr::OperationCommandSink sink;
        sink.setBus(nullptr);
        sink.setBus3D(&bus3d);
        sink.setThreeD(false);
        sink.dispatch(QStringLiteral("edit.undo"));

        QCOMPARE(calls3d, 1);
    }
#endif

    // A05：菜单映射存在但缺少 handler 时，旧控制流在菜单路由后结束，不继续 3D 回退。
    void menuRouteStopsFallbackEvenWhenHandlerMissing()
    {
        OperationBus bus2d;
#if BUILD_UI3D
        Eg::SceneManager3D scene;
        OperationBus3D bus3d;
        OperationContext3D context;
        context.sceneManager = &scene;
        bus3d.setContext(context);
        int calls3d = 0;
        register3dRecording(bus3d, OperationId3D::Edit_Undo, &calls3d);
#endif

        int importCalls = 0;
        Apr::OperationCommandSink sink;
        sink.setBus(&bus2d);
#if BUILD_UI3D
        sink.setBus3D(&bus3d);
#endif
        sink.setThreeD(false);
        sink.setImportDispatcher([&importCalls](const QString&, const QVariantMap&) {
            ++importCalls;
            return true;
        });
        sink.dispatch(QStringLiteral("edit.undo"));

#if BUILD_UI3D
        QCOMPARE(calls3d, 0);
#endif
        QCOMPARE(importCalls, 0);
        QVERIFY(!bus2d.registry().has(OperationId::Edit_Undo));
    }
};

QTEST_MAIN(OperationCommandSinkTest)
#include "tstOperationCommandSink.moc"
