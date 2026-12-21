/**
 * @file AlgorithmOperationRegistry.cpp
 * @brief 算法操作注册实现
 *
 * 注册和管理算法相关的操作命令。
 */
#include "AlgorithmOperationRegistry.h"
#include "OpRegistryTypes.h"

#include <QUuid>

#include "Algorithms/AlgorithmProgressHost.h"
#include "Algorithms/TestGenerate/TestGenerateAlgorithmSlice.h"
#include "Algorithms/Boolean/BooleanAlgorithmSlice.h"
#include "Algorithms/Offset/OffsetAlgorithmSlice.h"
#include "Engine2D/Algorithm/Boolean/BooleanParameters.h"
#include "UiCad/Algorithms.h"

#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"
#include "UI2D/Operation/IOperation.h"
#include "UI2D/Operation/AlgorithmRunner.h"

#include "Operation/ReliefEngravingOperation2D.h"
#ifdef BUILD_RASTER
#include "Operation/RasterProcessOperation2D.h"
#endif

AlgorithmOperationRegistry::AlgorithmOperationRegistry(
    OperationBus* bus, AlgorithmRunner* algorithmRunner, SceneEditService* sceneEdit, QWidget* parentWidget,
    CadUi::IAlgorithmHost* algorithmHost, QString documentId)
    : m_bus(bus)
    , m_algorithmRunner(algorithmRunner)
    , m_sceneEdit(sceneEdit)
    , m_parentWidget(parentWidget)
    , m_algorithmHost(algorithmHost)
    , m_documentId(std::move(documentId))
{
}

void AlgorithmOperationRegistry::registerAll()
{
    if (!m_bus || !m_algorithmRunner)
        return;

    QWidget* parentWidget = m_parentWidget;
    auto& reg = m_bus->registry();

    AlgorithmRunner* runner = m_algorithmRunner;
    // 算法是异步执行的：OperationBus 在 dispatch 返回时只看到"已受理"，
    // 真实完成后再由 declareParam 注册的闭包链路补发 operationCompleted，
    // 让状态栏/场景树等统一刷新，无需 AlgorithmRunner 手工调用 notifySceneChanged。
    if (runner)
    {
        runner->setCompletionCallback([bus = m_bus](OperationId id, bool success, const QString& message) {
            if (bus)
            {
                bus->notifyOperationCompleted(id, success, message);
            }
        });
    }
    const auto registerAlgoOp = [&reg, runner](OperationId id) {
        Ops::declareParam(reg, id, [id, runner](const QVariantMap& params) {
            if (!runner)
                return;
            OperationRequest req;
            req.id = id;
            req.params = params;
            req.source = OperationSource::Menu;
            runner->runForOperation(id, req);
        });
    };

    registerAlgoOp(OperationId::Algo_Fill);
    registerAlgoOp(OperationId::Algo_FillColor);
#ifdef ENABLE_NESTING
    registerAlgoOp(OperationId::Algo_Nesting);
#endif
    registerAlgoOp(OperationId::Algo_Array);
    // 4g 批 2：布尔运算已迁到新算法服务；有算法宿主时走新路径（对话框/快照/进度宿主），
    // 否则回退旧 Runner。
    if (m_algorithmHost)
    {
        QWidget* parentWidget = m_parentWidget;
        OperationBus* bus = m_bus;
        SceneEditService* sceneEdit = m_sceneEdit;
        const QString documentId = m_documentId;
        CadUi::IAlgorithmHost* host = m_algorithmHost;
        const auto registerBoolean = [&reg, parentWidget, bus, sceneEdit, documentId, host](
                                          OperationId id, Eg::EBooleanOp op) {
            Ops::declareParam(reg, id, [=](const QVariantMap&) {
                Eg::SceneManager* scene = sceneEdit ? sceneEdit->sceneManager() : nullptr;
                Apr::runBooleanOperation(*host, scene, parentWidget, documentId, static_cast<int>(op),
                    [bus, id](AA::AlgorithmResult result) {
                        if (!bus)
                            return;
                        bus->notifyOperationCompleted(id,
                            result.state == AA::AlgorithmState::Succeeded,
                            result.errorMessage.isEmpty() ? result.errorCode : result.errorMessage);
                    });
            });
        };
        Ops::declareParam(reg, OperationId::Algo_Offset, [=](const QVariantMap&) {
            Eg::SceneManager* scene = sceneEdit ? sceneEdit->sceneManager() : nullptr;
            Apr::runOffsetOperation(*host, scene, parentWidget, documentId,
                [bus](AA::AlgorithmResult result) {
                    if (!bus)
                        return;
                    bus->notifyOperationCompleted(OperationId::Algo_Offset,
                        result.state == AA::AlgorithmState::Succeeded,
                        result.errorMessage.isEmpty() ? result.errorCode : result.errorMessage);
                });
        });
        registerBoolean(OperationId::Algo_BooleanUnion, Eg::EBooleanOp::Union);
        registerBoolean(OperationId::Algo_BooleanIntersection, Eg::EBooleanOp::Intersection);
        registerBoolean(OperationId::Algo_BooleanDifference, Eg::EBooleanOp::Difference);
        registerBoolean(OperationId::Algo_BooleanXor, Eg::EBooleanOp::Xor);
    }
    else
    {
        registerAlgoOp(OperationId::Algo_Offset);
        registerAlgoOp(OperationId::Algo_BooleanUnion);
        registerAlgoOp(OperationId::Algo_BooleanIntersection);
        registerAlgoOp(OperationId::Algo_BooleanDifference);
        registerAlgoOp(OperationId::Algo_BooleanXor);
    }
    // 4g 批 1：测试图形生成已迁到新算法服务；仅在注入算法宿主时走新路径，
    // 未注入（无 Services 的旧装配）仍回退旧 Runner。
    if (m_algorithmHost)
    {
        QWidget* parentWidget = m_parentWidget;
        OperationBus* bus = m_bus;
        SceneEditService* sceneEdit = m_sceneEdit;
        const QString documentId = m_documentId;
        CadUi::IAlgorithmHost* host = m_algorithmHost;
        Ops::declareParam(reg, OperationId::Algo_GenerateTestShapes, [=](const QVariantMap&) {
            AA::AlgorithmRequest request;
            request.taskId = QStringLiteral("test-generate-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
            request.algorithmId = Apr::kTestGenerateAlgorithmId;
            request.workbenchId = QStringLiteral("2D");
            request.documentId = documentId;
            request.documentRevision = sceneEdit && sceneEdit->sceneManager()
                ? static_cast<quint64>(sceneEdit->sceneManager()->currentRevision()) : 0;
            CadUi::AlgorithmProgressHost::submit(host->service(), request,
                QStringLiteral("Generate Test Shapes"), parentWidget,
                [bus](AA::AlgorithmResult result) {
                    if (!bus)
                        return;
                    const bool success = result.state == AA::AlgorithmState::Succeeded;
                    bus->notifyOperationCompleted(OperationId::Algo_GenerateTestShapes, success,
                        result.errorMessage.isEmpty() ? result.errorCode : result.errorMessage);
                });
        });
    }
    else
    {
        registerAlgoOp(OperationId::Algo_GenerateTestShapes);
    }

    Ops::declare(reg, OperationId::Algo_ReliefEngravingFromImage, [parentWidget = m_parentWidget] {
        ReliefEngravingOperation2D::run(parentWidget);
    });

#ifdef BUILD_RASTER
    // 位图工艺处理：弹对话框 → Raster 处理 → AprImage 入场景 → Undo 压栈
    if (m_sceneEdit)
    {
        Ops::declare(reg, OperationId::Algo_BitmapProcess,
            [sceneEdit = m_sceneEdit, parentWidget = m_parentWidget] {
                RasterProcessOperation2D::runProcess(sceneEdit, parentWidget);
            });

        Ops::declare(reg, OperationId::Algo_VectorizeBitmap,
            [sceneEdit = m_sceneEdit, parentWidget = m_parentWidget] {
                RasterProcessOperation2D::runVectorize(sceneEdit, parentWidget);
            });
    }
#endif
}