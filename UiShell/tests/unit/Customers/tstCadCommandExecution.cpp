#include <QtTest/QtTest>
#include "../../../customers/_compat/CadPortsAliases.h"

#include <memory>

#include "UiCad/CadCommandExecution.h"
#include "UI/Command/OperationRoutingBase.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationRouting.h"
#include "UiEngineAccess/Geo2DTypes.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Operation/OperationBus3D.h"
#endif

namespace
{
    class ConfigurableOperation final : public IOperation
    {
    public:
        using ResultFactory = std::function<OperationResult(const OperationRequest&)>;

        ConfigurableOperation(OperationId id, int* calls, QVariantMap* params, ResultFactory factory = {})
            : m_id(id)
            , m_calls(calls)
            , m_params(params)
            , m_factory(std::move(factory))
        {
        }

        OperationId id() const override { return m_id; }
        bool canExecute() const override { return true; }

        OperationResult execute(const OperationRequest& request) override
        {
            ++*m_calls;
            if (m_params)
                *m_params = request.params;
            if (m_factory)
                return m_factory(request);
            OperationResult result;
            result.success = true;
            result.phase = Cmd::OperationPhase::Completed;
            return result;
        }

    private:
        OperationId m_id;
        int* m_calls = nullptr;
        QVariantMap* m_params = nullptr;
        ResultFactory m_factory;
    };

    void registerOperation(OperationBus& bus, OperationId id, int* calls, QVariantMap* params = nullptr,
        ConfigurableOperation::ResultFactory factory = {})
    {
        bus.registry().registerOperation(
            std::make_unique<ConfigurableOperation>(id, calls, params, std::move(factory)));
    }

    QStringList importCommandIds()
    {
        return {
            QStringLiteral("file.import_all"),
            QStringLiteral("file.import_model"),
            QStringLiteral("file.import_dxf"),
            QStringLiteral("file.import_plt"),
            QStringLiteral("file.import_svg"),
            QStringLiteral("file.import_pdf"),
            QStringLiteral("file.import_ai"),
            QStringLiteral("file.import_ug"),
            QStringLiteral("file.import_image"),
            QStringLiteral("file.import_step"),
            QStringLiteral("file.import_obj"),
            QStringLiteral("file.import_stl"),
        };
    }

#if BUILD_UI3D
    void register3dResult(OperationBus3D& bus, OperationId3D id, int* calls, bool success = true)
    {
        bus.registerOperation(std::make_unique<LambdaOperation3D>(id,
            [calls, success](OperationContext3D&, const OperationRequest3D&) {
                ++*calls;
                OperationResult3D result;
                result.success = success;
                result.phase = Cmd::OperationPhase::Completed;
                return result;
            }));
    }
#endif
}

class CadCommandExecutionTest final : public QObject
{
    Q_OBJECT

private slots:
    void init()
    {
        // 旋转菜单存在进程级对话框回调；本组只验证 bus 路由，避免外部 UI 短路。
        OperationRouting::setDialogDispatchFn({});
    }

    // C01：旋转菜单经过 menuId 路径，并保留目录规定的顺时针 90 度。
    void rotationMenuEnrichesAngle()
    {
        OperationBus bus;
        int calls = 0;
        QVariantMap params;
        registerOperation(bus, OperationId::Edit_Rotate, &calls, &params);

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.rotate_90_cw"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(result.route, CadPorts::CadCommandRoute::Menu);
        QCOMPARE(result.state, CadPorts::CadCommandState::Succeeded);
        QVERIFY(result.legacyRoutingResult);
        QCOMPARE(calls, 1);
        QCOMPARE(params.value(QStringLiteral("angle")).toDouble(), 90.0);
    }

    // C02：对齐 mode 由菜单富化，调用方已有自定义键仍被保留。
    void alignmentMenuEnrichesModeAndKeepsCallerParams()
    {
        OperationBus bus;
        int calls = 0;
        QVariantMap params;
        registerOperation(bus, OperationId::Edit_Align, &calls, &params);

        const QVariantMap incoming{{QStringLiteral("trace"), QStringLiteral("keep")}};
        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.align_left"), &bus, incoming, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(result.route, CadPorts::CadCommandRoute::Menu);
        QCOMPARE(result.state, CadPorts::CadCommandState::Succeeded);
        QCOMPARE(calls, 1);
        QCOMPARE(params.value(QStringLiteral("mode")).toInt(), 0);
        QCOMPARE(params.value(QStringLiteral("trace")).toString(), QStringLiteral("keep"));
    }

    // C03：布尔操作必须带上具体 booleanOp，不能退化成默认并集。
    void booleanMenuEnrichesOperation()
    {
        OperationBus bus;
        int calls = 0;
        QVariantMap params;
        registerOperation(bus, OperationId::Algo_BooleanDifference, &calls, &params);

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.boolean_difference"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(result.route, CadPorts::CadCommandRoute::Menu);
        QCOMPARE(result.state, CadPorts::CadCommandState::Succeeded);
        QCOMPARE(calls, 1);
        QCOMPARE(params.value(QStringLiteral("booleanOp")).toInt(),
            static_cast<int>(Eg::EBooleanOp::Difference));
    }

    // C04：2d.* 绕过菜单预设，调用方 angle 原样到达裸 operation。
    void directToolCommandBypassesMenuEnrichment()
    {
        OperationBus bus;
        int calls = 0;
        QVariantMap params;
        registerOperation(bus, OperationId::Tool_Line, &calls, &params);

        const QVariantMap incoming{{QStringLiteral("angle"), 37.5},
            {QStringLiteral("custom"), QStringLiteral("value")}};
        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("2d.draw_line"), &bus, incoming, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(result.route, CadPorts::CadCommandRoute::BareOperation);
        QCOMPARE(result.state, CadPorts::CadCommandState::Succeeded);
        QCOMPARE(calls, 1);
        QCOMPARE(params.value(QStringLiteral("angle")).toDouble(), 37.5);
        QCOMPARE(params.value(QStringLiteral("custom")).toString(), QStringLiteral("value"));
    }

    // C05：菜单映射存在但 handler 缺失时详细结果为 NoHandler，旧 bool 仍为 true。
    void missingMenuHandlerKeepsLegacyBoolean()
    {
        OperationBus bus;
        Cmd::OperationRoutingDetail detail;
        const bool legacy = OperationRouting::dispatchDetailed(UI::MenuActionId::Edit_Undo, &bus,
            OperationSource::Menu, {}, detail);
        QVERIFY(legacy);
        QVERIFY(detail.mapped);
        QVERIFY(!detail.handlerPresent);
        QVERIFY(detail.runInvoked);

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.undo"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);
        QCOMPARE(result.route, CadPorts::CadCommandRoute::Menu);
        QCOMPARE(result.state, CadPorts::CadCommandState::NoHandler);
        QVERIFY(result.legacyRoutingResult);
        QVERIFY(result.mapped);
        QVERIFY(!result.handlerPresent);
        QVERIFY(result.busRunInvoked);
    }

    // C06：操作失败是已执行后的失败，不能归为未映射或缺 handler。
    void failedOperationIsExecutionFailure()
    {
        OperationBus bus;
        int calls = 0;
        registerOperation(bus, OperationId::Edit_Redo, &calls, nullptr,
            [](const OperationRequest&) {
                OperationResult result;
                result.success = false;
                result.message = QStringLiteral("test failure");
                result.phase = Cmd::OperationPhase::Completed;
                return result;
            });

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.redo"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(calls, 1);
        QCOMPARE(result.state, CadPorts::CadCommandState::Failed);
        QVERIFY(result.mapped);
        QVERIFY(result.handlerPresent);
        QVERIFY(result.busRunInvoked);
        QVERIFY(!result.operationResult.success);
        QCOMPARE(result.operationResult.message, QStringLiteral("test failure"));
    }

    // C07：取消标志优先于 success 字段，单独归类为 Canceled。
    void canceledOperationIsNotOrdinaryFailure()
    {
        OperationBus bus;
        int calls = 0;
        registerOperation(bus, OperationId::Edit_Redo, &calls, nullptr,
            [](const OperationRequest&) {
                OperationResult result;
                result.success = false;
                result.flags = Cmd::OpFlagCanceled;
                return result;
            });

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.redo"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(calls, 1);
        QCOMPARE(result.state, CadPorts::CadCommandState::Canceled);
        QVERIFY(result.operationResult.canceled());
    }

    // C08：Started 必须保持异步已启动，不能转换成同步成功。
    void startedOperationRemainsStarted()
    {
        OperationBus bus;
        int calls = 0;
        registerOperation(bus, OperationId::Edit_Redo, &calls, nullptr,
            [](const OperationRequest&) {
                OperationResult result;
                result.success = true;
                result.phase = Cmd::OperationPhase::Started;
                return result;
            });

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("edit.redo"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(calls, 1);
        QCOMPARE(result.state, CadPorts::CadCommandState::Started);
        QCOMPARE(result.operationResult.phase, Cmd::OperationPhase::Started);
    }

    // C09：目录未映射返回 Unmapped，且不接触 bus。
    void unmappedCommandDoesNotRun()
    {
        OperationBus bus;
        int calls = 0;
        registerOperation(bus, OperationId::Edit_Undo, &calls);

        const CadPorts::CadCommandResult result = CadPorts::executeSingle2D(
            QStringLiteral("not.a_cad_command"), &bus, {}, CadPorts::BareOperationPolicy::RequireHandler);

        QCOMPARE(result.route, CadPorts::CadCommandRoute::Unmapped);
        QCOMPARE(result.state, CadPorts::CadCommandState::Unmapped);
        QVERIFY(!result.mapped);
        QVERIFY(!result.busRunInvoked);
        QCOMPARE(calls, 0);
    }

#if BUILD_UI3D
    // C10：3D 命令只执行指定 3D operation，并返回真实结果。
    void threeDCommandRunsOnThreeDBus()
    {
        Eg::SceneManager3D scene;
        OperationBus3D bus3d;
        OperationContext3D context;
        context.sceneManager = &scene;
        bus3d.setContext(context);
        int calls3d = 0;
        register3dResult(bus3d, OperationId3D::Edit_Undo, &calls3d);
        OperationBus bus2d;
        int calls2d = 0;
        registerOperation(bus2d, OperationId::Edit_Undo, &calls2d);

        const CadPorts::CadCommandResult result = CadPorts::executeSingle3D(
            QStringLiteral("edit.undo"), &bus3d, {});

        QCOMPARE(result.route, CadPorts::CadCommandRoute::Operation3D);
        QCOMPARE(result.state, CadPorts::CadCommandState::Succeeded);
        QCOMPARE(calls3d, 1);
        QCOMPARE(calls2d, 0);
    }

    // C11：3D 缺 handler 是 NoHandler，不调用 2D bus。
    void missingThreeDHandlerDoesNotRunTwoD()
    {
        Eg::SceneManager3D scene;
        OperationBus3D bus3d;
        OperationContext3D context;
        context.sceneManager = &scene;
        bus3d.setContext(context);
        OperationBus bus2d;
        int calls2d = 0;
        registerOperation(bus2d, OperationId::Edit_Undo, &calls2d);

        const CadPorts::CadCommandResult result = CadPorts::executeSingle3D(
            QStringLiteral("edit.undo"), &bus3d, {});

        QCOMPARE(result.route, CadPorts::CadCommandRoute::Operation3D);
        QCOMPARE(result.state, CadPorts::CadCommandState::NoHandler);
        QVERIFY(result.mapped);
        QVERIFY(!result.handlerPresent);
        QVERIFY(!result.busRunInvoked);
        QCOMPARE(calls2d, 0);
    }
#endif

    // C12：导入描述恰好 12 条、命令唯一，未知导入前缀不能凭空匹配。
    void importCatalogIsCompleteAndUnique()
    {
        std::size_t count = 0;
        const CadPorts::ImportCommandSpec* specs = CadPorts::importCommandSpecs(count);
        QCOMPARE(static_cast<int>(count), 12);
        QSet<QString> ids;
        for (std::size_t index = 0; index < count; ++index)
        {
            const QString id = QString::fromLatin1(specs[index].command);
            QVERIFY(!id.isEmpty());
            QVERIFY(specs[index].title);
            QVERIFY(specs[index].filter);
            QVERIFY(!QString::fromLatin1(specs[index].title).isEmpty());
            QVERIFY(!QString::fromLatin1(specs[index].filter).isEmpty());
            QVERIFY(!ids.contains(id));
            ids.insert(id);
            QVERIFY(CadPorts::findImportCommandSpec(id) == &specs[index]);
        }
        const QStringList expectedIds = importCommandIds();
        const QSet<QString> expectedSet(expectedIds.begin(), expectedIds.end());
        QCOMPARE(ids, expectedSet);
        QVERIFY(CadPorts::findImportCommandSpec(QStringLiteral("file.import_unknown")) == nullptr);
        QVERIFY(!CadPorts::isImportCommand(QStringLiteral("file.import_unknown")));
    }
};

QTEST_MAIN(CadCommandExecutionTest)
#include "tstCadCommandExecution.moc"
