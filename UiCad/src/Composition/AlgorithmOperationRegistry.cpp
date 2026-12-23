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
#include "Algorithms/Fill/FillAlgorithmSlice.h"
#include "Algorithms/Nesting/NestingAlgorithmSlice.h"
#include "Engine2D/Algorithm/Boolean/BooleanParameters.h"
#include "UiCad/Algorithms.h"
#include "Algorithms/Array/ArrayCommandController.h"
#include "UiDialogs/SchemaParameterDialog.h"

#include <QCoreApplication>
#include <QDialog>
#include <QJsonObject>

#include "UI2D/Operation/OperationBus.h"
#include "UI2D/Operation/OperationId.h"
#include "UI2D/Operation/IOperation.h"

#include "Operation/ReliefEngravingOperation2D.h"
#ifdef BUILD_RASTER
#include "Operation/RasterProcessOperation2D.h"
#endif

AlgorithmOperationRegistry::AlgorithmOperationRegistry(
    OperationBus* bus, SceneEditService* sceneEdit, QWidget* parentWidget,
    CadUi::IAlgorithmHost* algorithmHost, QString documentId)
    : m_bus(bus)
    , m_sceneEdit(sceneEdit)
    , m_parentWidget(parentWidget)
    , m_algorithmHost(algorithmHost)
    , m_documentId(std::move(documentId))
{
}

void AlgorithmOperationRegistry::registerAll()
{
    if (!m_bus)
        return;

    QWidget* parentWidget = m_parentWidget;
    OperationBus* bus = m_bus;
    SceneEditService* sceneEdit = m_sceneEdit;
    const QString documentId = m_documentId;
    CadUi::IAlgorithmHost* host = m_algorithmHost;
    Eg::SceneManager* scene = sceneEdit ? sceneEdit->sceneManager() : nullptr;
    auto& reg = m_bus->registry();

    // 新服务路径的完成回调：统一把算法结果通知 OperationBus。
    const auto finishedFor = [bus](OperationId id) {
        return [bus, id](AA::AlgorithmResult result) {
            if (!bus)
                return;
            bus->notifyOperationCompleted(id,
                result.state == AA::AlgorithmState::Succeeded,
                result.errorMessage.isEmpty() ? result.errorCode : result.errorMessage);
        };
    };
    // 4g：已迁到新算法服务的操作在有算法宿主时直接提交（对话框/快照/进度宿主在命令层），
    // 否则回退旧 Runner（无 Services 的旧装配）。
    using MigratedRun = std::function<void(std::function<void(const AA::AlgorithmResult&)>)>;
    const auto registerMigrated = [&reg, host, &finishedFor](OperationId id, MigratedRun run) {
        if (!host)
        {
            qWarning("[AlgorithmOperationRegistry] no algorithm host; operation %d not registered",
                static_cast<int>(id));
            return;
        }
        Ops::declareParam(reg, id, [run = std::move(run), done = finishedFor(id)](const QVariantMap&) {
            if (run)
                run(done);
        });
    };

    registerMigrated(OperationId::Algo_Fill, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runFillOperation(*host, scene, parentWidget, documentId, false, std::move(done));
    });
    registerMigrated(OperationId::Algo_FillColor, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runFillOperation(*host, scene, parentWidget, documentId, true, std::move(done));
    });
    registerMigrated(OperationId::Algo_Offset, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runOffsetOperation(*host, scene, parentWidget, documentId, std::move(done));
    });
    registerMigrated(OperationId::Algo_BooleanUnion, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runBooleanOperation(*host, scene, parentWidget, documentId, static_cast<int>(Eg::EBooleanOp::Union), std::move(done));
    });
    registerMigrated(OperationId::Algo_BooleanIntersection, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runBooleanOperation(*host, scene, parentWidget, documentId, static_cast<int>(Eg::EBooleanOp::Intersection), std::move(done));
    });
    registerMigrated(OperationId::Algo_BooleanDifference, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runBooleanOperation(*host, scene, parentWidget, documentId, static_cast<int>(Eg::EBooleanOp::Difference), std::move(done));
    });
    registerMigrated(OperationId::Algo_BooleanXor, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runBooleanOperation(*host, scene, parentWidget, documentId, static_cast<int>(Eg::EBooleanOp::Xor), std::move(done));
    });
    registerMigrated(OperationId::Algo_GenerateTestShapes, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        AA::AlgorithmRequest request;
        request.taskId = QStringLiteral("test-generate-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
        request.algorithmId = CadUi::kTestGenerateAlgorithmId;
        request.workbenchId = QStringLiteral("2D");
        request.documentId = documentId;
        request.documentRevision = scene ? static_cast<quint64>(scene->currentRevision()) : 0;
        CadUi::AlgorithmProgressHost::submit(host->service(), request,
            QStringLiteral("Generate Test Shapes"), parentWidget, std::move(done));
    });

#ifdef ENABLE_NESTING
    registerMigrated(OperationId::Algo_Nesting, [=](std::function<void(const AA::AlgorithmResult&)> done) {
        CadUi::runNestingOperation(*host, scene, sceneEdit, parentWidget, documentId, std::move(done));
    });
#endif

    // 4g：阵列统一走新服务（参数表单/选择捕获/提交由控制器完成）；
    // Edit_Array 与 Algo_Array 同一入口。
    if (host)
    {
        const auto submitArray = [=](const QVariantMap& params) {
            QJsonObject values = QJsonObject::fromVariantMap(params);
            if (values.isEmpty())
            {
                UiDialogs::SchemaParameterDialog dialog(
                    CadUi::createArrayAlgorithmDescriptor(), {}, parentWidget);
                if (dialog.exec() != QDialog::Accepted)
                    return;
                values = dialog.values();
            }
            CadUi::ArrayCommandController controller(host, scene);
            controller.setDocumentId(documentId);
            controller.setParentWidget(parentWidget);
            controller.setStatusSink(QCoreApplication::instance(),
                [bus](const QString& message, bool error) {
                    if (bus)
                        bus->notifyOperationCompleted(OperationId::Algo_Array, !error, message);
                });
            controller.submit(values);
        };
        Ops::declareParam(reg, OperationId::Algo_Array,
            [submitArray](const QVariantMap& params) { submitArray(params); });
        Ops::declare(reg, OperationId::Edit_Array, [submitArray]() { submitArray({}); });
    }
    else
    {
        qWarning("[AlgorithmOperationRegistry] no algorithm host; array operation not registered");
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
