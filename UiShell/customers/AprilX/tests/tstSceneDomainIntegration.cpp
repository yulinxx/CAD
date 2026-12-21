#include <QtTest/QtTest>

#include <memory>
#include <atomic>
#include <condition_variable>
#include <mutex>

#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonObject>
#include <QMainWindow>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QUuid>

#include "Engine2D/Core/SceneManager.h"
#include "Engine2D/Edit/SceneEditService.h"
#include "Engine2D/Algorithm/FillGeometryUpdater.h"
#include "Engine2D/Edit/LayerEditService.h"
#include "Engine2D/Edit/UndoRedoManager.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine2D/Interaction/GridSnapManager.h"
#include "UiCad/Document.h"
#include "UiCad/Services.h"
#include "UI2D/Operation/AlgorithmRunner.h"
#include "UI2D/Operation/CommandCatalog.h"
#include "UI2D/Operation/OperationBus.h"
#include "ports/CadCommandPort.h"
#include "UiCad/commands/CadCommandExecution.h"
#include "UI2D/DrawTools/ToolManager.h"
#include "UI2D/ViewWidget/ToolInitializer.h"
#include "ports/CadSceneBindingPort.h"
#include "UiCad/src/MultiDoc/DocumentExportBinding.h"
#include "UiCad/src/MultiDoc/DocumentOperationBindings.h"
#include "UiCad/src/MultiDoc/DocumentSceneStore.h"
#include "UiCad/ports/DrawnEntity2DResultApplier.h"
#include "UiCad/ports/SceneCommand3DResultApplier.h"
#include "ports/CadLaserProcessPort.h"
#include "laser/LaserJobController.h"
#include "UiCad/Laser.h"
#include "UiCad/ProductInfo.h"
#include "Export/ExportDispatcher.h"
#include "Export/ExportService.h"
#include "Export/IExportWriter.h"
#include "Import/ImportDispatcher.h"
#include "Import/ImportService.h"
#include "Import/Readers/DxfImportReader.h"
#include "Import/Readers/NativeImportReader.h"
#include "Import/Readers/ObjImportReader.h"
#include "Import/Readers/StepImportReader.h"
#include "UiCad/Client/FileDropHandler.h"
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QImage>
#include <QMimeData>
#include <QUrl>
#include "UiCad/src/UI/Documents/SceneDocument2D.h"
#include "UiCad/src/UI/Render/SceneRefreshCoordinator.h"
#include "UiCad/src/UI/Services/ViewportActionHub.h"
#include "UiCad/ports/RenderViewport2DAdapter.h"
#include "UiCad/View.h"
#include "UI2D/Manager/UnitManager.h"
#include "UiCad/Runtime.h"
#include "UiCad/MultiDocWiring.h"
#include "Engine2D/AprEntity/AprLine.h"

#if BUILD_UI3D
#include "Engine3D/SceneManager3D.h"
#include "Engine3D/Edit/SceneWriteGateway3D.h"
#include "Engine3D/Selection/SelectionManager3D.h"
#include "Engine3D/AprEntity/AprMeshEntity.h"
#include "UI3D/Operation/OperationBus3D.h"
#include "UI3D/Operation/CommandCatalog3D.h"
#include "UI3D/Edit/SceneEditService3D.h"
#include "UI3D/Edit/UndoRedoManager3D.h"
#include "UI3D/Render3D/Camera3D.h"
#include "UI3D/Service/CameraController3D.h"
#include "UiCad/ports/Viewport3DServices.h"
#endif

using namespace AprX;

namespace
{
    class TestIdentity final : public CadUi::IDocumentIdentitySource
    {
    public:
        QString activeDocumentId() const override { return activeId; }
        bool containsDocument(const QString& documentId) const override { return ids.contains(documentId); }
        bool isThreeD(const QString& documentId) const override { return threeDIds.contains(documentId); }

        QSet<QString> ids;
        QSet<QString> threeDIds;
        QString activeId;
    };

    // B2：端口不再持有 store，测试经此 fake 注入活动场景访问口。
    class TestActiveSceneAccess final : public CadUi::IActiveSceneAccess
    {
    public:
        bool importFileGuarded(const QString& documentId, const QString& path, QString* error) override
        {
            ++importCalls;
            seenDocumentId = documentId;
            seenPath = path;
            if (importResult)
                return true;
            if (error)
                *error = QStringLiteral("fake import refused");
            return false;
        }

        bool importFileGuarded(const QString& documentId, const QString& path,
                               QString* error, QString* workbenchId) override
        {
            if (workbenchId)
                *workbenchId = importWorkbenchId;
            return importFileGuarded(documentId, path, error);
        }

        bool importImageAtGuarded(const QString& documentId, const QString& path,
                                  double worldX, double worldY, QString* error) override
        {
            ++imageImportCalls;
            seenImageDocumentId = documentId;
            seenImagePath = path;
            seenImageX = worldX;
            seenImageY = worldY;
            if (imageImportResult)
                return true;
            if (error)
                *error = QStringLiteral("fake image import refused");
            return false;
        }

        bool withActiveScene2D(const CadUi::ActiveSceneOp& op, QString* error) override
        {
            ++sceneCalls;
            if (boundStore)
            {
                // 绑定 store 时动态取活动文档（与生产 MultiDocService 同语义），保持轻单测。
                CadUi::DocumentSceneContext* ctx = boundStore->activeContext();
                if (!ctx || !ctx->scene2D || !ctx->lifecycle
                    || !ctx->lifecycle->beginSynchronousOperation())
                {
                    if (error)
                        *error = QStringLiteral("fake active scene is closing or unavailable");
                    return false;
                }
                struct CloseGuard
                {
                    CadUi::DocumentLifecycle* lifecycle;
                    ~CloseGuard() { lifecycle->endSynchronousOperation(); }
                } guard{ctx->lifecycle};
                CadUi::ActiveSceneHandle handle{ctx->scene2D.get(), ctx->layerManager2D.get()};
                return op(handle);
            }
            if (!sceneHandle.scene)
            {
                if (error)
                    *error = QStringLiteral("fake has no scene");
                return false;
            }
            return op(sceneHandle);
        }

        int importCalls = 0;
        int sceneCalls = 0;
        QString seenDocumentId;
        QString seenPath;
        bool importResult = true;
        QString importWorkbenchId = QStringLiteral("2D");
        int imageImportCalls = 0;
        QString seenImageDocumentId;
        QString seenImagePath;
        double seenImageX = 0.0;
        double seenImageY = 0.0;
        bool imageImportResult = true;
        CadUi::ActiveSceneHandle sceneHandle;
        CadUi::DocumentSceneStore* boundStore = nullptr;
    };

    class CaptureExportWriter final : public IExportWriter
    {
    public:
        Fio::FileFormat format() const override { return Fio::FileFormat::DXF; }
        QStringList supportedExtensions() const override { return {QStringLiteral("dxf")}; }
        QString formatName() const override { return QStringLiteral("Capture"); }
        QString defaultExtension() const override { return QStringLiteral("dxf"); }

        ExportResult write(const ExportContext& context, const Fio::VecAprEntityPtr& entities) override
        {
            ++writes;
            lastSourceId = context.sourceDocumentId;
            lastCount = static_cast<int>(entities.size());
            lastContextHas2D = context.sceneManager != nullptr;
            lastContextHas3D = context.sceneManager3D != nullptr;
            for (const auto& entity : entities)
                kinds.push_back(static_cast<Eg::EType>(entity->getType()));
            return ExportResult::ok(QStringLiteral("captured"), static_cast<int>(entities.size()));
        }

        int writes = 0;
        int lastCount = 0;
        QString lastSourceId;
        bool lastContextHas2D = true;
        bool lastContextHas3D = true;
        QList<Eg::EType> kinds;
    };

    class TwoLineImportReader final : public IImportReader
    {
    public:
        Fio::FileFormat format() const override { return Fio::FileFormat::DXF; }
        QStringList supportedExtensions() const override { return {QStringLiteral("dxf")}; }
        ImportDimension dimension() const override { return ImportDimension::Dim2D; }
        QString formatName() const override { return QStringLiteral("TwoLineTest"); }

        ImportResult read(const ImportContext&, Fio::VecAprEntityPtr& outEntities) override
        {
            for (int index = 0; index < 2; ++index)
            {
                auto line = std::make_unique<Eg::AprLine>(std::vector<Ut::Vec2d>{
                    Ut::Vec2d(index * 20.0, 0.0), Ut::Vec2d(index * 20.0 + 5.0, 8.0)});
                outEntities.push_back(std::move(line));
            }
            return ImportResult::ok(QStringLiteral("two lines"), 2);
        }
    };

#if BUILD_UI3D
    class OneMeshImportReader final : public IImportReader
    {
    public:
        Fio::FileFormat format() const override { return Fio::FileFormat::STEP; }
        QStringList supportedExtensions() const override { return {QStringLiteral("step")}; }
        ImportDimension dimension() const override { return ImportDimension::Dim3D; }
        QString formatName() const override { return QStringLiteral("OneMeshTest"); }

        ImportResult read(const ImportContext&, Fio::VecAprEntityPtr& outEntities) override
        {
            auto mesh = std::make_unique<Eg::AprMeshEntity>("imported-mesh");
            mesh->vertices = {Ut::Vec3f(0, 0, 0), Ut::Vec3f(1, 0, 0), Ut::Vec3f(0, 1, 0)};
            outEntities.push_back(std::move(mesh));
            return ImportResult::ok(QStringLiteral("one mesh"), 1);
        }
    };
#endif

    class BarrierExportWriter final : public IExportWriter
    {
    public:
        Fio::FileFormat format() const override { return Fio::FileFormat::DXF; }
        QStringList supportedExtensions() const override { return {QStringLiteral("dxf")}; }
        QString formatName() const override { return QStringLiteral("BarrierCapture"); }
        QString defaultExtension() const override { return QStringLiteral("dxf"); }

        ExportResult write(const ExportContext&, const Fio::VecAprEntityPtr& entities) override
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                started = true;
                capturedCount = static_cast<int>(entities.size());
            }
            startedCv.notify_all();
            if (blockWrite)
            {
                std::unique_lock<std::mutex> lock(mutex);
                releaseCv.wait(lock, [this] { return released; });
            }
            ++writes;
            return ExportResult::ok(QStringLiteral("captured"), static_cast<int>(entities.size()));
        }

        bool waitUntilStarted()
        {
            std::unique_lock<std::mutex> lock(mutex);
            return startedCv.wait_for(lock, std::chrono::seconds(10), [this] { return started; });
        }

        void release()
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                released = true;
            }
            releaseCv.notify_all();
        }

        int capturedCount = 0;
        int writes = 0;
        bool blockWrite = true;

    private:
        std::mutex mutex;
        std::condition_variable startedCv;
        std::condition_variable releaseCv;
        bool started = false;
        bool released = false;
    };

    class BarrierBackgroundHandler final : public IAlgorithmTaskHandler
    {
    public:
        AlgorithmTaskId taskId() const override { return AlgorithmTaskId::TestGenerate2D; }
        bool canRun(const AlgorithmTaskContext&) const override { return true; }
        AlgorithmTaskResult run(const AlgorithmTaskContext&, const AlgorithmTaskRequest&) override
        {
            AlgorithmTaskResult result;
            result.success = true;
            return result;
        }
        bool canRunInBackground() const override { return true; }
        bool prepareBackgroundRun(const AlgorithmTaskContext&, const AlgorithmTaskRequest&,
            AlgorithmTaskResult&) override
        {
            return true;
        }
        void computeBackgroundRun() override
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                started = true;
            }
            startedCv.notify_all();
            std::unique_lock<std::mutex> lock(mutex);
            releaseCv.wait(lock, [this] { return released; });
        }
        void applyBackgroundRun(const AlgorithmTaskContext& context, AlgorithmTaskResult& result) override
        {
            ++applyCalls;
            if (applyHook)
                applyHook(context);
            result.success = true;
        }

        void waitUntilStarted()
        {
            std::unique_lock<std::mutex> lock(mutex);
            QVERIFY(startedCv.wait_for(lock, std::chrono::seconds(10), [this] { return started; }));
        }
        void releaseCompute()
        {
            {
                std::lock_guard<std::mutex> lock(mutex);
                released = true;
            }
            releaseCv.notify_all();
        }

        std::atomic<int> applyCalls{0};
        std::function<void(const AlgorithmTaskContext&)> applyHook;

    private:
        std::mutex mutex;
        std::condition_variable startedCv;
        std::condition_variable releaseCv;
        bool started = false;
        bool released = false;
    };

    class SyncTestHandler final : public IAlgorithmTaskHandler
    {
    public:
        AlgorithmTaskId taskId() const override { return AlgorithmTaskId::TestGenerate2D; }
        bool canRun(const AlgorithmTaskContext&) const override { return true; }
        AlgorithmTaskResult run(const AlgorithmTaskContext&, const AlgorithmTaskRequest&) override
        {
            AlgorithmTaskResult result;
            result.success = true;
            return result;
        }
    };

    class RecordingLaserTransport final : public AprX::ILaserJobTransport
    {
    public:
        struct StartRecord
        {
            QString documentId;
            QString jobId;
        };

        // B1d：请求只携带 documentId + 加工参数；文档存在性由绑定的 store 判定。
        void bindDocumentStore(CadUi::DocumentSceneStore* store) { m_documentStore = store; }

        bool startJob(const CadUi::LaserJobRequest& request, QString& error) override
        {
            if (m_documentStore && !m_documentStore->find(request.documentId))
            {
                error = QStringLiteral("document not found");
                return false;
            }
            StartRecord record;
            record.documentId = request.documentId;
            record.jobId = request.spec.jobId;
            starts.push_back(record);
            activeDocumentId = request.documentId;
            running = true;
            paused = false;
            return true;
        }
        bool pauseJob(QString&) override
        {
            ++pauses;
            paused = true;
            running = false;
            return true;
        }
        bool resumeJob(QString&) override
        {
            ++resumes;
            paused = false;
            running = true;
            return true;
        }
        bool abortJob(QString&) override
        {
            ++aborts;
            running = false;
            paused = false;
            return true;
        }
        bool isRunning() const override { return running; }
        bool isPaused() const override { return paused; }

        std::vector<StartRecord> starts;
        QString activeDocumentId;
        int pauses = 0;
        int resumes = 0;
        int aborts = 0;
        bool running = false;
        bool paused = false;

    private:
        CadUi::DocumentSceneStore* m_documentStore = nullptr;
    };
}

// 组合根访问器由 UiCad 提供（本目标链接 UiCad）；测试不装配真实组合根，
// 激光用例注入 transport，这些访问器不会被调用。

class TstSceneDomainIntegration final : public QObject
{
    Q_OBJECT

private slots:
    // 回归：S3 ② 之后客户工厂不再 ensure 上下文，MultiDocService::createViewport 必须自己 ensure，
    // 否则视图降级为占位面（无渲染视图）。
    void createViewportEnsuresDocumentContext()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QWidget parent;  // 先声明：runtime 先析构，再销毁父窗口，避免视口控件悬空。
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QMainWindow window;
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        QVERIFY(store->find(QStringLiteral("A")) == nullptr);  // 前提：上下文尚不存在

        services.multiDocument().createViewport(QStringLiteral("A"), &parent,
            CadUi::DocumentViewportCallbacks{});

        QVERIFY2(store->find(QStringLiteral("A")) != nullptr,
            "createViewport must ensure the document context, else the view degrades to placeholder");
    }

    // 真实 DXF：经真实 ImportDispatcher/ImportService 落入目标文档，图层按名映射，
    // 其他文档不受影响（逐文档场景隔离的导入侧验收）。
    void realDxfImportMapsLayersIntoOnlyTargetDocument()
    {
        // 最小 DXF：TABLES 段声明 Cut / Mark 图层，ENTITIES 段两条 LINE 分属两图层（组码 8）。
        static const char kLayeredDxf[] =
            "0\nSECTION\n  2\nTABLES\n  0\nTABLE\n  2\nLAYER\n 70\n2\n"
            "  0\nLAYER\n  2\nCut\n 70\n0\n 62\n7\n  6\nCONTINUOUS\n"
            "  0\nLAYER\n  2\nMark\n 70\n0\n 62\n1\n  6\nCONTINUOUS\n"
            "  0\nENDTAB\n  0\nENDSEC\n"
            "0\nSECTION\n  2\nENTITIES\n"
            "  0\nLINE\n  8\nCut\n 10\n0\n 20\n0\n 11\n100\n 21\n0\n"
            "  0\nLINE\n  8\nMark\n 10\n0\n 20\n10\n 11\n100\n 21\n10\n"
            "  0\nENDSEC\n  0\nEOF\n";
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("layers.dxf"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        QVERIFY(file.write(kLayeredDxf) > 0);
        file.close();

        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A"), QStringLiteral("B")},
            identity.activeId, [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        // 与生产一致：先建视口（装配共享服务与操作绑定），再做导入。
        QWidget parent;
        services.multiDocument().createViewport(QStringLiteral("A"), &parent,
            CadUi::DocumentViewportCallbacks{});
        services.multiDocument().createViewport(QStringLiteral("B"), &parent,
            CadUi::DocumentViewportCallbacks{});
        CadUi::DocumentSceneContext* a = store->find(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->find(QStringLiteral("B"));
        QVERIFY(a && b);
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));

        QString error;
        QVERIFY2(services.multiDocument().importFile(QStringLiteral("A"), path, &error),
            qPrintable(error));

        QCOMPARE(a->scene2D->entityCount(), size_t(2));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));  // 文档隔离：B 不受影响
        // 非原生格式按颜色落层（DXF 图层名不保留）：两个不同颜色的图层各 1 个图元。
        int nonEmptyLayers = 0;
        size_t layeredEntities = 0;
        for (int layerId : a->layerManager2D->getAllLayerIds())
        {
            const auto entities = a->layerManager2D->getLayerEntities(layerId);
            if (!entities.empty())
                ++nonEmptyLayers;
            layeredEntities += entities.size();
        }
        QCOMPARE(nonEmptyLayers, 2);
        QCOMPARE(layeredEntities, size_t(2));
    }

    // 真实 3D 视口：按文档各建一个真实视口控件，切换活动文档不摧毁对方视口。
    void threeDViewportCreatesAndSwitchesPerDocument()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.threeDIds.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QWidget parent;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QMainWindow window;
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A"), QStringLiteral("B")},
            identity.activeId, [&](const QString& id) { return identity.isThreeD(id); });

        auto* widgetA = services.multiDocument().createViewport(
            QStringLiteral("A"), &parent, CadUi::DocumentViewportCallbacks{});
        auto* widgetB = services.multiDocument().createViewport(
            QStringLiteral("B"), &parent, CadUi::DocumentViewportCallbacks{});
        QVERIFY(widgetA != nullptr);
        QVERIFY(widgetB != nullptr);
        QVERIFY(widgetA != widgetB);
        QVERIFY2(services.multiDocument().viewportForDocument(QStringLiteral("A")) != nullptr,
            "2D viewport must be attached");
        QVERIFY2(services.multiDocument().viewportForDocument(QStringLiteral("B")) != nullptr,
            "3D viewport must be attached");

        // 切换活动文档：两个视口都必须存活，且各自仍可寻址。
        QVERIFY(services.multiDocument().activateDocument(QStringLiteral("B")));
        QVERIFY(services.multiDocument().viewportForDocument(QStringLiteral("A")) != nullptr);
        QVERIFY(services.multiDocument().viewportForDocument(QStringLiteral("B")) != nullptr);
        QVERIFY(services.multiDocument().activateDocument(QStringLiteral("A")));
        QVERIFY(services.multiDocument().viewportForDocument(QStringLiteral("B")) != nullptr);
    }
    void realTwoDContextsAreIndependentAndReleaseOnce()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));

        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure2D(QStringLiteral("B"));
        QVERIFY(a != nullptr);
        QVERIFY(b != nullptr);
        QVERIFY(a != b);
        QVERIFY(a->scene2D != nullptr);
        QVERIFY(a->undoRedo2D != nullptr);
        QVERIFY(a->layerManager2D != nullptr);
        QVERIFY(a->layerEdit2D != nullptr);
        QVERIFY(a->layerBridge2D != nullptr);
        QVERIFY(a->operationBus2D != nullptr);
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(a->undoRedo2D->undoCount(), size_t(0));

        QHash<QString, bool> dirtyStates;
        store.documentDirtyChanged = [&dirtyStates](const QString& id, bool dirty) {
            dirtyStates.insert(id, dirty);
        };

        const QString entityId = a->document2D->createLine(QPointF(0, 0), QPointF(10, 20));
        QVERIFY(!entityId.isEmpty());
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(a->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(0));

        a->undoRedo2D->undo();
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(a->undoRedo2D->redoCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        a->undoRedo2D->redo();
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(a->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);
        QVERIFY(!dirtyStates.contains(QStringLiteral("B")));
        a->scene2D->clearDirty();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), true), false);
        a->scene2D->notifySceneChanged();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);

        const int initialLayers = a->layerManager2D->layerCount();
        const int initialLayersB = b->layerManager2D->layerCount();
        QVERIFY(a->layerEdit2D->createLayer("Isolation") >= 0);
        QCOMPARE(a->layerManager2D->layerCount(), initialLayers + 1);
        QCOMPARE(b->layerManager2D->layerCount(), initialLayersB);

        QSignalSpy released(&store.lifecycleHost(), &CadUi::DocumentLifecycleHost::releaseConfirmed);
        store.setViewportAttached(QStringLiteral("A"), true);
        QVERIFY(store.lifecycleHost().beginAlgorithmTask(QStringLiteral("A")));
        store.closeDocument(QStringLiteral("A"));
        identity.ids.remove(QStringLiteral("A"));  // 与 DocumentManager：先移除身份，再发关闭通知。
        QVERIFY(store.find(QStringLiteral("A")) == nullptr);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == a);
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);

        store.markViewportDetached(QStringLiteral("A"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 0);
        store.lifecycleHost().endAlgorithmTask(QStringLiteral("A"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 1);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == nullptr);
        QVERIFY(store.lifecycle(QStringLiteral("A")) == nullptr);
        QVERIFY(store.find(QStringLiteral("B")) == b);
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(0));

        // 旧代次的迟到结束通知不能影响 B，也不能重新创建 A。
        store.lifecycleHost().endAlgorithmTask(QStringLiteral("A"));
        QVERIFY(store.ensure2D(QStringLiteral("A")) == nullptr);
        QVERIFY(store.find(QStringLiteral("A")) == nullptr);
        QCOMPARE(released.count(), 1);

        store.closeDocument(QStringLiteral("B"));
        identity.ids.remove(QStringLiteral("B"));
        QCoreApplication::processEvents();
        QCOMPARE(released.count(), 2);
        QVERIFY(store.findForTeardown(QStringLiteral("B")) == nullptr);
        QVERIFY(store.lifecycle(QStringLiteral("B")) == nullptr);
    }

    void storeDestructionLeavesNoDanglingFillGeometryBinding()
    {
        Eg::FillGeometryUpdater::instance().detach();
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        {
            CadUi::DocumentSceneStore store;
            store.setIdentitySource(&identity);
            QVERIFY(store.ensure2D(QStringLiteral("A")));
            store.rebindActiveFillGeometry();
        }
        // 模拟组合根随后执行 teardownAssembled：不得经已销毁的 edit 服务注销回调。
        Eg::FillGeometryUpdater::instance().detach();
    }

    void viewportRebuildPreservesDocumentContentAndUndoHistory()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store.ensure2D(QStringLiteral("A"));
        QVERIFY(ctx && ctx->document2D && ctx->undoRedo2D);
        const QString firstId = ctx->document2D->createLine(QPointF(0, 0), QPointF(1, 1));
        QVERIFY(!firstId.isEmpty());
        ctx->undoRedo2D->undo();
        QCOMPARE(ctx->scene2D->entityCount(), size_t(0));
        QCOMPARE(ctx->undoRedo2D->redoCount(), size_t(1));
        QCOMPARE(ctx->undoRedo2D->undoCount(), size_t(0));

        store.setViewportAttached(QStringLiteral("A"), true);
        store.markViewportDetached(QStringLiteral("A"));
        QCoreApplication::processEvents();
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == ctx);
        QVERIFY(store.find(QStringLiteral("A")) == ctx);

        store.setViewportAttached(QStringLiteral("A"), true);
        QVERIFY(store.ensure2D(QStringLiteral("A")) == ctx);
        QCOMPARE(ctx->scene2D->entityCount(), size_t(0));
        QCOMPARE(ctx->undoRedo2D->undoCount(), size_t(0));
        QCOMPARE(ctx->undoRedo2D->redoCount(), size_t(1));
        ctx->undoRedo2D->redo();
        QCOMPARE(ctx->scene2D->entityCount(), size_t(1));
        QCOMPARE(ctx->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(ctx->undoRedo2D->redoCount(), size_t(0));
    }

    void commandsUseExplicitTargetAndRejectBackgroundOrUnknownDocuments()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);

        // 注册与生产组合层相同的真实撤销操作，而不是只统计回调次数。
        a->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
            OperationId::Edit_Undo, [a] { a->undoRedo2D->undo(); }));
        b->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
            OperationId::Edit_Undo, [b] { b->undoRedo2D->undo(); }));
        a->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
            OperationId::Edit_Redo, [a] { a->undoRedo2D->redo(); }));
        b->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
            OperationId::Edit_Redo, [b] { b->undoRedo2D->redo(); }));
        QVERIFY(!a->document2D->createLine(QPointF(0, 0), QPointF(1, 1)).isEmpty());
        QVERIFY(!b->document2D->createLine(QPointF(10, 10), QPointF(11, 11)).isEmpty());

        CadCommandPort port;
        port.attach(*runtime);
        QVariantMap targetA{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        QVariantMap targetB = targetA;
        targetB.insert(QStringLiteral("documentId"), QStringLiteral("B"));
        QVERIFY(port.dispatch(QStringLiteral("edit.undo"), targetB));
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QCOMPARE(a->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(b->undoRedo2D->redoCount(), size_t(1));
        QVERIFY(port.dispatch(QStringLiteral("edit.undo"), targetA));
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QVERIFY(port.dispatch(QStringLiteral("edit.redo"), targetA));
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->undoRedo2D->redoCount(), size_t(1));

        QVERIFY(!port.dispatch(QStringLiteral("view.zoom_in"), targetB));
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"),
            {{QStringLiteral("documentId"), QStringLiteral("missing")}}));
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"), {}));
        QVERIFY(!port.dispatch(QStringLiteral("file.save"), targetA));
        for (const QString& commandId : {QStringLiteral("file.new"), QStringLiteral("file.new_scene"),
                 QStringLiteral("file.open"), QStringLiteral("file.save_as"),
                 QStringLiteral("file.open_recent")})
        {
            const size_t entitiesA = a->scene2D->entityCount();
            const size_t entitiesB = b->scene2D->entityCount();
            const size_t undoA = a->undoRedo2D->undoCount();
            const size_t redoB = b->undoRedo2D->redoCount();
            const bool dirtyA = a->scene2D->isDirty();
            QVERIFY(!port.dispatch(commandId, targetA));
            QCOMPARE(a->scene2D->entityCount(), entitiesA);
            QCOMPARE(b->scene2D->entityCount(), entitiesB);
            QCOMPARE(a->undoRedo2D->undoCount(), undoA);
            QCOMPARE(b->undoRedo2D->redoCount(), redoB);
            QCOMPARE(a->scene2D->isDirty(), dirtyA);
        }

        store->closeDocument(QStringLiteral("B"));
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"), targetB));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->undoRedo2D->redoCount(), size_t(1));
        runtime->shutdown();
    }

    void commandRoutingKeepsLegacyMenuAndMissingHandlerBoundaries()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store->ensure2D(QStringLiteral("A"));
        QVERIFY(ctx && ctx->operationBus2D);

        // 菜单命令即使没有可执行操作，也保持既有“已路由”语义，不落入导入流程。
        QCOMPARE(CommandCatalog::menuIdForCommandId(QStringLiteral("edit.copy")),
            UI::MenuActionId::Edit_Copy);
        QVERIFY(!ctx->operationBus2D->registry().has(OperationId::Edit_Copy));
        int importCalls = 0;
        CadCommandPort port;
        port.attach(*runtime);
        port.setImportDispatcher([&importCalls](const QString&, const QVariantMap&) {
            ++importCalls;
            return true;
        });
        const QVariantMap target{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        QVERIFY(port.dispatch(QStringLiteral("edit.copy"), target));
        QCOMPARE(importCalls, 0);

        // 2d.* 不经过菜单富化；裸 operation 缺少 handler 时必须明确返回未处理。
        QCOMPARE(CommandCatalog::menuIdForCommandId(QStringLiteral("2d.draw_line")),
            static_cast<UI::MenuActionId>(0));
        QVERIFY(CommandCatalog::operationForCommandId(QStringLiteral("2d.draw_line"))
            == OperationId::Tool_Line);
        QVERIFY(ctx->operationBus2D->registry().has(OperationId::Tool_Line));
        QVERIFY(!port.dispatch(QStringLiteral("2d.draw_line"), target));
        runtime->shutdown();
    }

    // S9 收口：导入无路径时不再直连 QFileDialog/activeWindow，而是用注入的文件选择回调。
    // 夹具与 commandRoutingKeepsLegacyMenuAndMissingHandlerBoundaries 同款真实 Runtime。
    void importWithoutPathUsesInjectedDialogCallback()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);

        ImportDispatcher importDispatcher;
        importDispatcher.registerReader(std::make_unique<TwoLineImportReader>());
        UnitManager unitManager;
        ViewportActionHub actionHub;
        CadUi::DocumentSharedServices shared;
        shared.viewportActionHub = &actionHub;
        shared.unitManager = &unitManager;
        shared.importDispatcher = &importDispatcher;
        shared.createOperationBindings = [&shared, store](CadUi::DocumentSceneContext& context)
            -> std::unique_ptr<CadUi::IDocumentOperationBindings>
        {
            return CadUi::createDocumentOperationBindings(context, shared, *store);
        };
        store->setSharedServices(shared);
        CadUi::DocumentSceneContext* ctx = store->ensure2D(QStringLiteral("A"));
        QVERIFY(ctx && ctx->operationBindings2D);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString importPath = dir.filePath(QStringLiteral("input.dxf"));
        QFile importFile(importPath);
        QVERIFY(importFile.open(QIODevice::WriteOnly));
        importFile.write("test reader container");
        importFile.close();

        int dialogCalls = 0;
        QString seenTitle;
        QString seenFilter;
        CadCommandPort port;
        port.attach(*runtime);
        port.setImportDialogCallback([&](const QString& title, const QString& filter) {
            ++dialogCalls;
            seenTitle = title;
            seenFilter = filter;
            return importPath;
        });
        const QVariantMap target{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        QVERIFY(port.dispatch(QStringLiteral("file.import_dxf"), target));
        QCOMPARE(dialogCalls, 1);
        QCOMPARE(seenTitle, QStringLiteral("Import DXF"));
        QCOMPARE(seenFilter, QStringLiteral("DXF (*.dxf)"));
        // TwoLineImportReader 每次读入 2 条线（对照 operationBindingsReceivePerDocumentServices：
        // 该用例场景先有 1 条线，导入后共 3 条）。
        QCOMPARE(ctx->scene2D->entityCount(), size_t(2));
        runtime->shutdown();
    }

    // B2：导入读点走注入的 IActiveSceneAccess，端口不再持有 store（本用例不 attach runtime）。
    void importUsesInjectedActiveSceneAccess()
    {
        // dispatch 整体依赖 services（view/export/tool 命令），故仍 build runtime；
        // 但导入读点用 setter 覆盖为 fake，验证端口不再直取 store。
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));

        TestActiveSceneAccess access;
        CadCommandPort port;
        port.attach(*runtime);
        port.setActiveSceneAccess(&access);   // 覆盖 attach 取到的真实 access
        port.setImportDialogCallback([](const QString&, const QString&) {
            return QStringLiteral("chosen.dxf");
        });

        const QVariantMap target{{QStringLiteral("documentId"), QStringLiteral("doc-42")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        QVERIFY(port.dispatch(QStringLiteral("file.import_dxf"), target));
        QCOMPARE(access.importCalls, 1);
        QCOMPARE(access.seenDocumentId, QStringLiteral("doc-42"));
        QCOMPARE(access.seenPath, QStringLiteral("chosen.dxf"));
        runtime->shutdown();
    }

    void importDialogCancelCountsAsHandledWithoutImport()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);

        ImportDispatcher importDispatcher;
        importDispatcher.registerReader(std::make_unique<TwoLineImportReader>());
        UnitManager unitManager;
        ViewportActionHub actionHub;
        CadUi::DocumentSharedServices shared;
        shared.viewportActionHub = &actionHub;
        shared.unitManager = &unitManager;
        shared.importDispatcher = &importDispatcher;
        shared.createOperationBindings = [&shared, store](CadUi::DocumentSceneContext& context)
            -> std::unique_ptr<CadUi::IDocumentOperationBindings>
        {
            return CadUi::createDocumentOperationBindings(context, shared, *store);
        };
        store->setSharedServices(shared);
        CadUi::DocumentSceneContext* ctx = store->ensure2D(QStringLiteral("A"));
        QVERIFY(ctx && ctx->operationBindings2D);

        int dialogCalls = 0;
        CadCommandPort port;
        port.attach(*runtime);
        port.setImportDialogCallback([&dialogCalls](const QString&, const QString&) {
            ++dialogCalls;
            return QString();  // 用户取消
        });
        const QVariantMap target{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        QVERIFY(port.dispatch(QStringLiteral("file.import_dxf"), target));  // 取消也算已处理
        QCOMPARE(dialogCalls, 1);
        QCOMPARE(ctx->scene2D->entityCount(), size_t(0));
        runtime->shutdown();
    }

    void importDialogCallbackUnwiredFailsLoud()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);

        ImportDispatcher importDispatcher;
        importDispatcher.registerReader(std::make_unique<TwoLineImportReader>());
        UnitManager unitManager;
        ViewportActionHub actionHub;
        CadUi::DocumentSharedServices shared;
        shared.viewportActionHub = &actionHub;
        shared.unitManager = &unitManager;
        shared.importDispatcher = &importDispatcher;
        shared.createOperationBindings = [&shared, store](CadUi::DocumentSceneContext& context)
            -> std::unique_ptr<CadUi::IDocumentOperationBindings>
        {
            return CadUi::createDocumentOperationBindings(context, shared, *store);
        };
        store->setSharedServices(shared);
        QVERIFY(store->ensure2D(QStringLiteral("A")));

        CadCommandPort port;
        port.attach(*runtime);
        const QVariantMap target{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        // 未注入回调是漏接线：qWarning + 返回未处理，不许伪装成用户取消。
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*not wired.*")));
        QVERIFY(!port.dispatch(QStringLiteral("file.import_dxf"), target));
        runtime->shutdown();
    }

    // 带 filePath 的导入命令不经对话框，统一走活动场景访问口，并在成功后触发后处理；
    // 位图按扩展名分流到图片导入（与拖放同一判据）。
    void importWithFilePathUsesActiveSceneAccessAndPostImport()
    {
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));

        TestActiveSceneAccess access;
        CadCommandPort port;
        port.attach(*runtime);
        port.setActiveSceneAccess(&access);
        QStringList postDocuments;
        QStringList postWorkbenches;
        port.setPostImportCallback([&](const QString& documentId, const QString& workbenchId) {
            postDocuments.append(documentId);
            postWorkbenches.append(workbenchId);
        });

        // 未注入对话框回调：显式提供 filePath 时不应要求弹窗。
        const QVariantMap dxfTarget{{QStringLiteral("documentId"), QStringLiteral("doc-7")},
            {QStringLiteral("kind"), QStringLiteral("2D")},
            {QStringLiteral("filePath"), QStringLiteral("chosen.dxf")}};
        QVERIFY(port.dispatch(QStringLiteral("file.import_dxf"), dxfTarget));
        QCOMPARE(access.importCalls, 1);
        QCOMPARE(access.seenDocumentId, QStringLiteral("doc-7"));
        QCOMPARE(access.seenPath, QStringLiteral("chosen.dxf"));
        QCOMPARE(postDocuments, QStringList{QStringLiteral("doc-7")});
        QCOMPARE(postWorkbenches, QStringList{QStringLiteral("2D")});

        const QVariantMap imageTarget{{QStringLiteral("documentId"), QStringLiteral("doc-7")},
            {QStringLiteral("kind"), QStringLiteral("2D")},
            {QStringLiteral("filePath"), QStringLiteral("picture.png")}};
        QVERIFY(port.dispatch(QStringLiteral("file.import_image"), imageTarget));
        QCOMPARE(access.imageImportCalls, 1);
        QCOMPARE(access.seenImageDocumentId, QStringLiteral("doc-7"));
        QCOMPARE(access.seenImagePath, QStringLiteral("picture.png"));
        QCOMPARE(access.importCalls, 1);   // 图片不落入通用读取器导入
        QCOMPARE(postDocuments.size(), 2);
        QCOMPARE(postWorkbenches.last(), QStringLiteral("2D"));

        // 导入失败不触发后处理（命令仍算已处理，错误由日志记录）。
        access.importResult = false;
        QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral(".*Import failed.*")));
        const QVariantMap failingTarget{{QStringLiteral("documentId"), QStringLiteral("doc-7")},
            {QStringLiteral("kind"), QStringLiteral("2D")},
            {QStringLiteral("filePath"), QStringLiteral("broken.dxf")}};
        QVERIFY(port.dispatch(QStringLiteral("file.import_dxf"), failingTarget));
        QCOMPARE(postDocuments.size(), 2);
        runtime->shutdown();
    }

    // 2D/3D 工作台只能看到各自维度对应的格式：原生 .apr/.apr3d 按后缀拆分，
    // 位图只属于 2D 工作台。
    void importableExtensionsAreDimensionSpecific()
    {
        ImportDispatcher dispatcher;
        dispatcher.registerReader(std::make_unique<DxfImportReader>());
        dispatcher.registerReader(std::make_unique<StepImportReader>());
        dispatcher.registerReader(std::make_unique<ObjImportReader>());
        dispatcher.registerReader(std::make_unique<NativeImportReader>());

        const QStringList exts2D = dispatcher.supportedExtensions(QStringLiteral("2D"));
        const QStringList exts3D = dispatcher.supportedExtensions(QStringLiteral("3D"));
        QVERIFY(exts2D.contains(QStringLiteral("dxf")));
        QVERIFY(exts2D.contains(QStringLiteral("apr")));
        QVERIFY(!exts2D.contains(QStringLiteral("apr3d")));
        QVERIFY(!exts2D.contains(QStringLiteral("step")));
        QVERIFY(!exts2D.contains(QStringLiteral("obj")));
        QVERIFY(exts3D.contains(QStringLiteral("step")));
        QVERIFY(exts3D.contains(QStringLiteral("obj")));
        QVERIFY(exts3D.contains(QStringLiteral("apr3d")));
        QVERIFY(!exts3D.contains(QStringLiteral("dxf")));
        QVERIFY(!exts3D.contains(QStringLiteral("apr")));

        ImportService service;
        service.setDispatcher(&dispatcher);
        const QStringList service2D = service.importableExtensions(QStringLiteral("2D"));
        const QStringList service3D = service.importableExtensions(QStringLiteral("3D"));
        QVERIFY(service2D.contains(QStringLiteral("dxf")));
        QVERIFY(service2D.contains(QStringLiteral("png")));
        QVERIFY(!service2D.contains(QStringLiteral("apr3d")));
        QVERIFY(!service2D.contains(QStringLiteral("step")));
        QVERIFY(service3D.contains(QStringLiteral("step")));
        QVERIFY(service3D.contains(QStringLiteral("apr3d")));
        QVERIFY(!service3D.contains(QStringLiteral("png")));
        QVERIFY(!service3D.contains(QStringLiteral("dxf")));
    }

    // 多文档导入落点：2D 文件落在 2D 场景，网格文件按需懒创建 3D 场景并回报 3D 工作台。
    void importFileGuardedReportsImportedWorkbenchAndLazilyCreates3D()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);

        ImportDispatcher importDispatcher;
        importDispatcher.registerReader(std::make_unique<TwoLineImportReader>());
#if BUILD_UI3D
        importDispatcher.registerReader(std::make_unique<OneMeshImportReader>());
#endif
        UnitManager unitManager;
        ViewportActionHub actionHub;
        CadUi::DocumentSharedServices shared;
        shared.viewportActionHub = &actionHub;
        shared.unitManager = &unitManager;
        shared.importDispatcher = &importDispatcher;
        shared.createOperationBindings = [&shared, store](CadUi::DocumentSceneContext& context)
            -> std::unique_ptr<CadUi::IDocumentOperationBindings>
        {
            return CadUi::createDocumentOperationBindings(context, shared, *store);
        };
        store->setSharedServices(shared);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        QVERIFY(a && a->operationBindings2D);
        QVERIFY(!a->scene3D);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString dxfPath = dir.filePath(QStringLiteral("input.dxf"));
        {
            QFile file(dxfPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("test reader container");
        }
        QString error;
        QString workbenchId = QStringLiteral("unset");
        QVERIFY2(services.activeSceneAccess().importFileGuarded(
                     QStringLiteral("A"), dxfPath, &error, &workbenchId),
            qPrintable(error));
        QCOMPARE(workbenchId, QStringLiteral("2D"));
        QCOMPARE(a->scene2D->entityCount(), size_t(2));
        QVERIFY(!a->scene3D);

#if BUILD_UI3D
        const QString stepPath = dir.filePath(QStringLiteral("model.step"));
        {
            QFile file(stepPath);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("test reader container");
        }
        workbenchId.clear();
        error.clear();
        QVERIFY2(services.activeSceneAccess().importFileGuarded(
                     QStringLiteral("A"), stepPath, &error, &workbenchId),
            qPrintable(error));
        QCOMPARE(workbenchId, QStringLiteral("3D"));
        QVERIFY(a->scene3D);
        QCOMPARE(a->scene3D->entityCount(), size_t(1));
        QCOMPARE(a->scene2D->entityCount(), size_t(2));
#endif
        runtime->shutdown();
    }

    // 位图只能落到 2D 文档：2D 文档成功并可撤销，3D 文档明确拒绝。
    void importImageAtGuardedAcceptsOnlyTwoDDocuments()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        identity.threeDIds.insert(QStringLiteral("B"));
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);

        ImportDispatcher importDispatcher;
        UnitManager unitManager;
        ViewportActionHub actionHub;
        CadUi::DocumentSharedServices shared;
        shared.viewportActionHub = &actionHub;
        shared.unitManager = &unitManager;
        shared.importDispatcher = &importDispatcher;
        shared.createOperationBindings = [&shared, store](CadUi::DocumentSceneContext& context)
            -> std::unique_ptr<CadUi::IDocumentOperationBindings>
        {
            return CadUi::createDocumentOperationBindings(context, shared, *store);
        };
        store->setSharedServices(shared);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
#if BUILD_UI3D
        b = store->ensure3D(QStringLiteral("B"));
        QVERIFY(b && b->scene3D);
#endif

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString imagePath = dir.filePath(QStringLiteral("photo.png"));
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(imagePath));

        QString error;
        QVERIFY2(services.activeSceneAccess().importImageAtGuarded(
                     QStringLiteral("A"), imagePath, 1.0, 2.0, &error),
            qPrintable(error));
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QVERIFY(a->scene2D->isDirty());

#if BUILD_UI3D
        error.clear();
        QVERIFY(!services.activeSceneAccess().importImageAtGuarded(
            QStringLiteral("B"), imagePath, 0.0, 0.0, &error));
        QVERIFY(error.contains(QStringLiteral("2D documents")));
        QCOMPARE(b->scene3D->entityCount(), size_t(0));
#endif
        runtime->shutdown();
    }

    // 拖放按当前工作台过滤扩展名，并通过文档导入回调落到活动文档（2D/3D 互斥）。
    void fileDropHandlerFiltersByWorkbenchAndDelegatesToDocumentImport()
    {
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));

        CadUi::FileDropHandler handler;
        handler.setServices(&runtime->services());
        handler.setCurrentWorkbenchId(QStringLiteral("2D"));
        struct DropCall
        {
            QString path;
            bool isImage = false;
            QPointF anchor;
        };
        QList<DropCall> calls;
        handler.setDocumentImportCallback([&](const QString& path, bool isImage, const QPointF& anchor) {
            DropCall call;
            call.path = path;
            call.isImage = isImage;
            call.anchor = anchor;
            calls.append(call);
            CadUi::ImportResult result;
            result.ok = true;
            result.workbenchId = isImage ? QStringLiteral("2D") : QStringLiteral("3D");
            return result;
        });

        const QString dxfPath = QDir::temp().filePath(QStringLiteral("aprilx-drop.dxf"));
        const QString imagePath = QDir::temp().filePath(QStringLiteral("aprilx-drop.png"));
        const QString modelPath = QDir::temp().filePath(QStringLiteral("aprilx-drop.apr3d"));

        // 2D 工作台：.apr3d 不可拖入；.dxf 与图片可拖入并分别分流。
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(modelPath)});
            QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(!handler.handleDragEnter(&enter));
            QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(!handler.handleDrop(&drop));
            QVERIFY(calls.isEmpty());
        }
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(dxfPath)});
            QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(handler.handleDragEnter(&enter));
            QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(handler.handleDrop(&drop));
            QCOMPARE(calls.size(), 1);
            QCOMPARE(calls.first().path, dxfPath);
            QVERIFY(!calls.first().isImage);
        }
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(imagePath)});
            QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(handler.handleDrop(&drop));
            QCOMPARE(calls.size(), 2);
            QCOMPARE(calls.last().path, imagePath);
            QVERIFY(calls.last().isImage);
        }

        // 3D 工作台：图片不可拖入；.apr3d 可拖入且按非位图导入。
        handler.setCurrentWorkbenchId(QStringLiteral("3D"));
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(imagePath)});
            QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(!handler.handleDragEnter(&enter));
        }
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(modelPath)});
            QDragEnterEvent enter(QPoint(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(handler.handleDragEnter(&enter));
            QDropEvent drop(QPointF(10, 10), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QVERIFY(handler.handleDrop(&drop));
            QCOMPARE(calls.size(), 3);
            QCOMPARE(calls.last().path, modelPath);
            QVERIFY(!calls.last().isImage);
        }
        runtime->shutdown();
    }

    void toolCommandsResolveCatalogNamesAndStayInTargetDocument()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);

        QCOMPARE(CadPorts::toolNameForCommandId(QStringLiteral("tool.line")), QStringLiteral("LineTool"));
        QCOMPARE(CadPorts::toolNameForCommandId(QStringLiteral("2d.draw_line")), QStringLiteral("LineTool"));
        QCOMPARE(CadPorts::toolNameForCommandId(QStringLiteral("tool.text")), QStringLiteral("TextInputTool"));
        QCOMPARE(CadPorts::commandIdForToolName(QStringLiteral("LineTool")), QStringLiteral("tool.line"));
        QCOMPARE(CadPorts::commandIdForToolName(QStringLiteral("SelectTool")), QStringLiteral("tool.select"));
        QVERIFY(CadPorts::toolNameForCommandId(QStringLiteral("tool.unknown")).isEmpty());
        int catalogTools = 0;
        for (const CommandEntry2D& entry : CommandCatalog::commands())
        {
            if (!entry.toolName)
                continue;
            ++catalogTools;
            const QString toolName = QString::fromUtf8(entry.toolName);
            const QString commandId = QString::fromUtf8(entry.shortcutId);
            QCOMPARE(CadPorts::toolNameForCommandId(commandId), toolName);
            QCOMPARE(CadPorts::commandIdForToolName(toolName), commandId);
            QVERIFY2(a->operationBus2D->registry().has(entry.operationId), qPrintable(commandId));
        }
        QCOMPARE(catalogTools, 18);

        QStringList calls;
        bool acceptDirectTool = true;
        CadCommandPort port;
        port.attach(*runtime);
        port.setToolCommandHandler([&calls, &acceptDirectTool](const QString& documentId, const QString& toolName) {
            calls.append(documentId + QLatin1Char(':') + toolName);
            return acceptDirectTool;
        });
        const QVariantMap targetA{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};
        const QVariantMap targetB{{QStringLiteral("documentId"), QStringLiteral("B")},
            {QStringLiteral("kind"), QStringLiteral("2D")}};

        QVERIFY(port.dispatch(QStringLiteral("tool.line"), targetA));
        QVERIFY(port.dispatch(QStringLiteral("2d.draw_circle"), targetB));
        QCOMPARE(calls, QStringList({QStringLiteral("A:LineTool"), QStringLiteral("B:CircleTool")}));

        // Esc 等 OperationBus 入口也必须落到所属文档，不能使用全局活动视口。
        bool acceptBusTool = true;
        CadUi::DocumentSharedServices shared;
        shared.activateTool = [&calls, &acceptBusTool](const QString& documentId, const QString& toolName) {
            calls.append(QStringLiteral("bus:") + documentId + QLatin1Char(':') + toolName);
            return acceptBusTool;
        };
        store->setSharedServices(shared);
        QVERIFY(a->operationBus2D->run(OperationId::Tool_Select).success);
        QCOMPARE(calls.last(), QStringLiteral("bus:A:SelectTool"));
        QVERIFY(b->operationBus2D->run(OperationId::Tool_Arc).success);
        QCOMPARE(calls.last(), QStringLiteral("bus:B:ArcTool"));

        acceptDirectTool = false;
        acceptBusTool = false;
        QVERIFY(!port.dispatch(QStringLiteral("tool.line"), targetA));
        QVERIFY(!a->operationBus2D->run(OperationId::Tool_Line).success);
        runtime->shutdown();
    }

    void deleteCommandUsesTargetDocumentAndSupportsUndo()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        for (CadUi::DocumentSceneContext* ctx : {a, b})
        {
            ctx->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
                OperationId::Edit_Undo, [ctx] { ctx->undoRedo2D->undo(); }));
            ctx->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
                OperationId::Edit_Redo, [ctx] { ctx->undoRedo2D->redo(); }));
            ctx->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
                OperationId::Edit_Delete, [ctx] { ctx->sceneEdit2D->deleteSelected("Delete"); }));
        }

        auto lineA = std::make_unique<Eg::AprLine>(std::vector<Ut::Vec2d>{
            Ut::Vec2d(0.0, 0.0), Ut::Vec2d(10.0, 0.0)});
        auto lineB = std::make_unique<Eg::AprLine>(std::vector<Ut::Vec2d>{
            Ut::Vec2d(0.0, 10.0), Ut::Vec2d(10.0, 10.0)});
        a->sceneEdit2D->addEntityFromPointer(lineA.get(), "test-line-a");
        b->sceneEdit2D->addEntityFromPointer(lineB.get(), "test-line-b");
        const auto entitiesA = a->scene2D->getAllEntities();
        const auto entitiesB = b->scene2D->getAllEntities();
        QCOMPARE(entitiesA.size(), size_t(1));
        QCOMPARE(entitiesB.size(), size_t(1));
        Eg::AprEntity* rawA = entitiesA.front();
        Eg::AprEntity* rawB = entitiesB.front();
        QVERIFY(rawA && rawB);
        a->scene2D->selectEntity(rawA);
        b->scene2D->selectEntity(rawB);

        CadCommandPort port;
        port.attach(*runtime);
        QVERIFY(port.dispatch(QStringLiteral("edit.delete"),
            {{QStringLiteral("documentId"), QStringLiteral("A")},
                {QStringLiteral("kind"), QStringLiteral("2D")}}));
        QCOMPARE(a->scene2D->getEntityCount(), size_t(0));
        QCOMPARE(b->scene2D->getEntityCount(), size_t(1));
        QVERIFY(a->undoRedo2D->canUndo());
        QVERIFY(b->undoRedo2D->canUndo());

        QVERIFY(port.dispatch(QStringLiteral("edit.undo"),
            {{QStringLiteral("documentId"), QStringLiteral("A")},
                {QStringLiteral("kind"), QStringLiteral("2D")}}));
        QCOMPARE(a->scene2D->getEntityCount(), size_t(1));
        QCOMPARE(b->scene2D->getEntityCount(), size_t(1));
        runtime->shutdown();
    }

    void catalogToolNamesAreAcceptedByRealToolManager()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store.ensure2D(QStringLiteral("A"));
        QVERIFY(ctx);

        ToolManager manager;
        ToolContext2D toolContext;
        toolContext.sceneContext = ctx->scene2D.get();
        toolContext.sceneEditService = ctx->sceneEdit2D.get();
        toolContext.layerManager = ctx->layerManager2D.get();
        toolContext.operationBus = ctx->operationBus2D.get();
        ToolInitializer::registerAllTools(manager, toolContext);
        const QSet<QString> dialogTools = {
            QStringLiteral("TextInputTool"), QStringLiteral("BitmapInputTool"),
            QStringLiteral("QRCodeInputTool")
        };
        int activated = 0;
        for (const CommandEntry2D& entry : CommandCatalog::commands())
        {
            if (!entry.toolName)
                continue;
            const QString toolName = QString::fromUtf8(entry.toolName);
            if (dialogTools.contains(toolName))
            {
                QVERIFY(manager.getTool(toolName));
                continue;
            }
            QVERIFY2(manager.setActiveTool(toolName), qPrintable(toolName));
            QCOMPARE(manager.getActiveToolName(), toolName);
            QVERIFY(manager.setActiveTool(QStringLiteral("SelectTool")));
            ++activated;
        }
        QCOMPARE(activated, 15);
        QVERIFY(!manager.setActiveTool(QStringLiteral("NoSuchTool")));
    }

    void algorithmRunnerTracksValidationFallbackAndClosingRejection()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store.ensure2D(QStringLiteral("A"));
        QVERIFY(ctx != nullptr);
        QVERIFY(ctx->algorithmService2D != nullptr);
        QCOMPARE(ctx->lifecycle->algorithmTasks(), 0);

        int finishedCallbacks = 0;
        ctx->algorithmRunner2D->setCompletionCallback(
            [&finishedCallbacks](OperationId, bool success, const QString&) {
                ++finishedCallbacks;
                if (finishedCallbacks == 2)
                    QVERIFY(success);
                else
                    QVERIFY(!success);
            });

        OperationRequest unmapped;
        ctx->algorithmRunner2D->runForOperation(OperationId::None, unmapped);
        QCOMPARE(finishedCallbacks, 0);
        QCOMPARE(ctx->lifecycle->algorithmTasks(), 0);

        ctx->algorithmRunner2D->runTask(AlgorithmTaskId::None);
        QCOMPARE(finishedCallbacks, 1);
        QCOMPARE(ctx->lifecycle->algorithmTasks(), 0);

        ctx->algorithmService2D->registerHandler(std::make_unique<SyncTestHandler>());
        ctx->algorithmRunner2D->runTask(AlgorithmTaskId::TestGenerate2D);
        QCOMPARE(finishedCallbacks, 2);
        QCOMPARE(ctx->lifecycle->algorithmTasks(), 0);

        store.closeDocument(QStringLiteral("A"));
        ctx->algorithmRunner2D->runTask(AlgorithmTaskId::TestGenerate2D);
        QCOMPARE(finishedCallbacks, 2);
        QCOMPARE(ctx->lifecycle->algorithmTasks(), 0);
    }

#if BUILD_UI3D
    void threeDContextsAndCommandsAreIndependent()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        a = store->ensure3D(QStringLiteral("A"));
        b = store->ensure3D(QStringLiteral("B"));
        QVERIFY(a && b);
        QVERIFY(a->scene3D && b->scene3D);
        QVERIFY(a->scene3D != b->scene3D);
        QVERIFY(a->services3D && b->services3D);
        QVERIFY(a->services3D->operationBus() && b->services3D->operationBus());
        QVERIFY(a->services3D->operationBus() != b->services3D->operationBus());
        QVERIFY(a->operationBus2D && b->operationBus2D);
        QVERIFY(a->algorithmRunner3D && b->algorithmRunner3D);

        QHash<QString, bool> dirtyStates;
        store->documentDirtyChanged = [&dirtyStates](const QString& id, bool dirty) {
            dirtyStates.insert(id, dirty);
        };

        auto meshA = std::make_unique<Eg::AprMeshEntity>("mesh-a");
        meshA->vertices = {Ut::Vec3f(0.0f, 0.0f, 0.0f), Ut::Vec3f(1.0f, 0.0f, 0.0f),
            Ut::Vec3f(0.0f, 1.0f, 0.0f)};
        auto* rawA = meshA.get();
        Eg::SceneWriteGateway3D::addEntity(*a->scene3D, std::move(meshA));
        QCOMPARE(a->scene3D->getEntityCount(), size_t(1));
        QCOMPARE(b->scene3D->getEntityCount(), size_t(0));
        a->scene3D->selectionManager().select(rawA);
        QCOMPARE(a->scene3D->selectionManager().selectionCount(), size_t(1));
        QCOMPARE(b->scene3D->selectionManager().selectionCount(), size_t(0));
        b->scene3D->clearSelection();
        QCOMPARE(a->scene3D->selectionManager().selectionCount(), size_t(1));

        store->refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);
        QVERIFY(!dirtyStates.contains(QStringLiteral("B")));

        QStringList directToolCalls;
        CadCommandPort port;
        port.attach(*runtime);
        port.setToolCommandHandler([&directToolCalls](const QString& id, const QString& tool) {
            directToolCalls.append(id + QLatin1Char(':') + tool);
            return true;
        });
        QVariantMap targetA{{QStringLiteral("documentId"), QStringLiteral("A")},
            {QStringLiteral("kind"), QStringLiteral("3D")}};
        QVariantMap targetB = targetA;
        targetB.insert(QStringLiteral("documentId"), QStringLiteral("B"));
        QVERIFY(port.dispatch(QStringLiteral("edit.undo"), targetA));
        for (const QString& commandId : {QStringLiteral("edit.transform_translate"),
                 QStringLiteral("edit.transform_rotate"), QStringLiteral("edit.transform_scale")})
        {
            QVERIFY2(port.dispatch(commandId, targetA), qPrintable(commandId));
            QVERIFY(a->services3D->operationBus()->hasOperation(
                CommandCatalog3D::operationForCommandId(commandId)));
        }
        QVERIFY(a->services3D->operationBus()->hasOperation(OperationId3D::Edit_TransformNone));
        QVERIFY(port.dispatch(QStringLiteral("tool.select"), targetA));
        QVERIFY(directToolCalls.isEmpty());
        QVERIFY(!port.dispatch(QStringLiteral("edit.transform_translate"),
            {{QStringLiteral("documentId"), QStringLiteral("missing")},
                {QStringLiteral("kind"), QStringLiteral("3D")}}));
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"),
            {{QStringLiteral("documentId"), QStringLiteral("missing")},
                {QStringLiteral("kind"), QStringLiteral("3D")}}));
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"), {}));

        // 3D 未命中不得落入隐藏的 2D bus；在 2D 放置计数操作以便察觉误路由。
        int twoDExecutions = 0;
        QVERIFY(a && a->operationBus2D);
        a->operationBus2D->registry().registerOperation(std::make_unique<LambdaOperation>(
            OperationId::Edit_Align, [&twoDExecutions] { ++twoDExecutions; }));
        QVERIFY(!port.dispatch(QStringLiteral("edit.align_left"), targetA));
        QCOMPARE(twoDExecutions, 0);

        store->closeDocument(QStringLiteral("B"));
        identity.ids.remove(QStringLiteral("B"));
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"), targetB));
        QVERIFY(store->findForTeardown(QStringLiteral("B")) == b);
        QCoreApplication::processEvents();
        QVERIFY(store->findForTeardown(QStringLiteral("B")) == nullptr);
        QVERIFY(store->find(QStringLiteral("A")) == a);
        QCOMPARE(a->scene3D->getEntityCount(), size_t(1));
        runtime->shutdown();
    }
#endif

    void importsLandOnlyInExplicitDocumentWithoutPersistenceCallbacks()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        QVERIFY(!a->document2D->createLine(QPointF(0, 0), QPointF(1, 1)).isEmpty());
        QVERIFY(!b->document2D->createLine(QPointF(5, 5), QPointF(6, 6)).isEmpty());
        a->scene2D->clearDirty();
        b->scene2D->clearDirty();

        const size_t bBefore = b->scene2D->entityCount();
        const size_t bUndoBefore = b->undoRedo2D->undoCount();
        const size_t aBefore = a->scene2D->entityCount();

        ImportDispatcher dispatcher;
        dispatcher.registerReader(std::make_unique<TwoLineImportReader>());
        ImportService importService;
        importService.setDispatcher(&dispatcher);
        importService.setSceneManager(a->scene2D.get());
        importService.setEditService(a->sceneEdit2D.get());
        importService.setLayerManager(a->layerManager2D.get());
        importService.setSceneManager3D(nullptr);

        // 与 AprilX 组合层一致：不安装 recent/filePath/persistence 全局回调。
        ImportOptions options;
        options.importAsNewDocument = false;
        options.autoFit = false;
        options.autoCenter = false;
        options.autoSwitchWorkbench = false;
        const QString importPath = QDir::temp().filePath(
            QStringLiteral("aprilx-two-line-import-%1.dxf").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QFile importFile(importPath);
        QVERIFY(importFile.open(QIODevice::WriteOnly));
        importFile.write("test reader container");
        importFile.close();
        struct ImportFileCleanup
        {
            QString path;
            ~ImportFileCleanup() { QFile::remove(path); }
        } cleanup{importPath};

        ImportContext context;
        context.sourcePath = importPath;
        context.targetWorkbenchId = QStringLiteral("2D");

        QVERIFY(a->lifecycle->beginSynchronousOperation());
        QVERIFY(a->lifecycle->beginSynchronousOperation());
        QVERIFY(!store.lifecycleHost().closeBlockReason(QStringLiteral("A")).isEmpty());
        a->lifecycle->endSynchronousOperation();
        QVERIFY(!store.lifecycleHost().closeBlockReason(QStringLiteral("A")).isEmpty());
        a->lifecycle->endSynchronousOperation();
        QVERIFY(store.lifecycleHost().closeBlockReason(QStringLiteral("A")).isEmpty());
        const ImportResult result = importService.importWithContext(context, options);
        QVERIFY2(result.success, result.message.toUtf8().constData());
        QCOMPARE(result.entityCount, 2);

        QCOMPARE(a->scene2D->entityCount(), aBefore + 2);
        QCOMPARE(b->scene2D->entityCount(), bBefore);
        QCOMPARE(b->undoRedo2D->undoCount(), bUndoBefore);
        QCOMPARE(b->scene2D->isDirty(), false);
        QVERIFY(a->scene2D->isDirty());
    }

    void exportsUseOnlyTargetDimensionAndPreserveDirtyState()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store.ensure2D(QStringLiteral("A"));
        QVERIFY(ctx);
        const QString entityId = ctx->document2D->createLine(QPointF(0, 0), QPointF(10, 20));
        QVERIFY(!entityId.isEmpty());
        QVERIFY(ctx->scene2D->isDirty());

        ExportDispatcher dispatcher;
        auto writerOwner = std::make_unique<CaptureExportWriter>();
        CaptureExportWriter* writer = writerOwner.get();
        dispatcher.registerWriter(std::move(writerOwner));
        CadUi::DocumentExportBinding binding(*ctx, &dispatcher, [] { return NativeDocumentSnapshot{}; });
        QSignalSpy finished(&binding.service(), &ExportService::exportFinished);
        int completions = 0;
        bool lastSuccess = false;
        CadUi::DocumentExportRequestInternal request;
        request.filePath = QStringLiteral("memory://target.dxf");
        request.overwrite = true;
        binding.exportFile(request, [&completions, &lastSuccess](bool success, const QString&) {
            ++completions;
            lastSuccess = success;
        });
        QVERIFY(finished.wait(15000));
        QCOMPARE(completions, 1);
        QVERIFY(lastSuccess);
        QCOMPARE(writer->writes, 1);
        QCOMPARE(writer->lastCount, 1);
        QCOMPARE(writer->lastSourceId, QStringLiteral("A"));
        QVERIFY(writer->kinds.size() == 1);
        QVERIFY(ctx->scene2D->isDirty());
        QCOMPARE(finished.count(), 1);

#if BUILD_UI3D
        ctx = store.ensure3D(QStringLiteral("A"));
        QVERIFY(ctx && ctx->scene3D);
        auto mesh = std::make_unique<Eg::AprMeshEntity>("export-mesh");
        mesh->vertices = {Ut::Vec3f(0, 0, 0), Ut::Vec3f(1, 0, 0), Ut::Vec3f(0, 1, 0)};
        Eg::SceneWriteGateway3D::addEntity(*ctx->scene3D, std::move(mesh));
        QCOMPARE(ctx->scene3D->getEntityCount(), size_t(1));

        CadUi::DocumentExportRequestInternal meshRequest = request;
        meshRequest.threeD = true;
        binding.exportFile(meshRequest, [&completions, &lastSuccess](bool success, const QString&) {
            ++completions;
            lastSuccess = success;
        });
        QVERIFY(finished.wait(15000));
        QCOMPARE(completions, 2);
        QVERIFY(lastSuccess);
        QCOMPARE(writer->writes, 2);
        QCOMPARE(writer->lastCount, 1);
        QCOMPARE(writer->kinds.size(), 2);
        QVERIFY(writer->kinds.at(0) != writer->kinds.at(1));
        QVERIFY(ctx->scene2D->isDirty());
#endif
    }

    void operationBindingsReceivePerDocumentServices()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        QVERIFY(!a->document2D->createLine(QPointF(0, 0), QPointF(1, 1)).isEmpty());
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));

        UnitManager unitManager;
        ViewportActionHub actionHub;
        CadPorts::RenderViewport2DAdapter viewport;
        viewport.bindViewportActionHub(&actionHub);
        viewport.makeActive();
        ImportDispatcher importDispatcher;
        importDispatcher.registerReader(std::make_unique<TwoLineImportReader>());
        ExportDispatcher exportDispatcher;
        auto writerOwner = std::make_unique<CaptureExportWriter>();
        CaptureExportWriter* writer = writerOwner.get();
        exportDispatcher.registerWriter(std::move(writerOwner));

        CadUi::DocumentSharedServices shared;
        shared.viewportActionHub = &actionHub;
        shared.unitManager = &unitManager;
        shared.importDispatcher = &importDispatcher;
        shared.exportDispatcher = &exportDispatcher;

        auto bindings = CadUi::createDocumentOperationBindings(*a, shared, store);
        QVERIFY(bindings);
        QVERIFY(a->exportBinding);

        // 网格开关的唯一事实源已收敛到活动视口；经公开动作中枢验证命令确实翻转可见性。
        const bool gridVisibleBefore = actionHub.isEnabled(QStringLiteral("grid_visible"));
        a->operationBus2D->run(OperationId::View_GridVisible);
        QCOMPARE(actionHub.isEnabled(QStringLiteral("grid_visible")), !gridVisibleBefore);

        // unit manager：显示单位命令真正改变单位管理器。
        QCOMPARE(unitManager.displayUnit(), UnitManager::Unit::Millimeter);
        a->operationBus2D->run(OperationId::View_SetDisplayUnit,
            QVariantMap{{QStringLiteral("unit"), static_cast<int>(UnitManager::Unit::Inch)}});
        QCOMPARE(unitManager.displayUnit(), UnitManager::Unit::Inch);

        // 每文档导入：读入的目标是 A 的场景，B 不受影响。
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString importPath = dir.filePath(QStringLiteral("input.dxf"));
        QFile importFile(importPath);
        QVERIFY(importFile.open(QIODevice::WriteOnly));
        importFile.write("test reader container");
        importFile.close();
        QString error;
        QVERIFY2(bindings->importFile(importPath, &error), qPrintable(error));
        QCOMPARE(a->scene2D->entityCount(), size_t(3));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));

        // 每文档导出：源文档 ID 与场景都是 A，包含 A 的全部 3 个图元。
        CadUi::DocumentExportRequestInternal request;
        request.filePath = QStringLiteral("memory://document-a.dxf");
        request.overwrite = true;
        int completions = 0;
        bool lastSuccess = false;
        a->exportBinding->exportFile(request, [&completions, &lastSuccess](bool success, const QString&) {
            ++completions;
            lastSuccess = success;
        });
        QElapsedTimer timer;
        timer.start();
        while (completions == 0 && timer.elapsed() < 15000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCOMPARE(completions, 1);
        QVERIFY(lastSuccess);
        QCOMPARE(writer->lastSourceId, QStringLiteral("A"));
        QCOMPARE(writer->lastCount, 3);
    }

    void asynchronousExportSurvivesDocumentReleaseAndCompletesOnce()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store.ensure2D(QStringLiteral("A"));
        QVERIFY(ctx);
        QVERIFY(!ctx->document2D->createLine(QPointF(0, 0), QPointF(10, 10)).isEmpty());

        ExportDispatcher dispatcher;
        auto writerOwner = std::make_unique<BarrierExportWriter>();
        BarrierExportWriter* writer = writerOwner.get();
        writer->blockWrite = true;
        dispatcher.registerWriter(std::move(writerOwner));

        int completions = 0;
        bool lastSuccess = false;
        {
            CadUi::DocumentExportBinding binding(*ctx, &dispatcher, [] { return NativeDocumentSnapshot{}; });
            CadUi::DocumentExportRequestInternal request;
            request.filePath = QStringLiteral("memory://export-closing.dxf");
            request.overwrite = true;
            binding.exportFile(request, [&completions, &lastSuccess](bool success, const QString&) {
                ++completions;
                lastSuccess = success;
            });
            QVERIFY(writer->waitUntilStarted());
            QCOMPARE(writer->capturedCount, 1);
            // exportAsync 返回后场景已完成 clone，同步操作深度必须归零，不能阻止正常关闭。
            QCOMPARE(ctx->lifecycle->synchronousOperations(), 0);
        }

        identity.ids.remove(QStringLiteral("A"));
        store.closeDocument(QStringLiteral("A"));
        QCoreApplication::processEvents();
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == nullptr);
        QVERIFY(store.lifecycle(QStringLiteral("A")) == nullptr);
        QCOMPARE(completions, 0);

        writer->release();
        QElapsedTimer timer;
        timer.start();
        while (completions == 0 && timer.elapsed() < 15000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCOMPARE(completions, 1);
        QVERIFY(lastSuccess);
        QCOMPARE(writer->writes, 1);
        QCoreApplication::processEvents();
        QCOMPARE(completions, 1);
    }

    void closingWaitsForBarrierAlgorithmAndKeepsOtherDocumentAvailable()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        auto handler = std::make_unique<BarrierBackgroundHandler>();
        BarrierBackgroundHandler* rawHandler = handler.get();
        a->algorithmService2D->registerHandler(std::move(handler));
        int completions = 0;
        int applyCallsAtCompletion = 0;
        a->algorithmRunner2D->setCompletionCallback(
            [&completions, &applyCallsAtCompletion, rawHandler](OperationId, bool success, const QString&) {
                QVERIFY(success);
                applyCallsAtCompletion = rawHandler->applyCalls.load();
                ++completions;
            });

        int releasesA = 0;
        QEventLoop releaseLoop;
        store->contextReleasing = [&releasesA, &releaseLoop](const QString& id) {
            if (id == QStringLiteral("A"))
            {
                ++releasesA;
                releaseLoop.quit();
            }
        };

        AlgorithmRunOptions options;
        a->algorithmRunner2D->runTask(AlgorithmTaskId::TestGenerate2D, options);
        rawHandler->waitUntilStarted();
        QCOMPARE(a->lifecycle->algorithmTasks(), 1);

        identity.ids.remove(QStringLiteral("A"));
        store->closeDocument(QStringLiteral("A"));
        QVERIFY(store->find(QStringLiteral("A")) == nullptr);
        QVERIFY(store->findForTeardown(QStringLiteral("A")) == a);
        QCOMPARE(a->lifecycle->algorithmTasks(), 1);
        QCOMPARE(completions, 0);

        CadCommandPort port;
        port.attach(*runtime);
        QVERIFY(!port.dispatch(QStringLiteral("edit.undo"),
            {{QStringLiteral("documentId"), QStringLiteral("A")}, {QStringLiteral("kind"), QStringLiteral("2D")}}));
        QVERIFY(store->find(QStringLiteral("B")) == b);

        rawHandler->releaseCompute();
        QTimer::singleShot(15000, &releaseLoop, &QEventLoop::quit);
        releaseLoop.exec();
        QCOMPARE(releasesA, 1);
        QCOMPARE(completions, 1);
        QCOMPARE(applyCallsAtCompletion, 1);
        QVERIFY(store->findForTeardown(QStringLiteral("A")) == nullptr);
        QVERIFY(store->find(QStringLiteral("B")) == b);
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        runtime->shutdown();
    }

    void backgroundResultApplierUsesSourceTwoDContextAfterDocumentSwitch()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);

        auto handler = std::make_unique<BarrierBackgroundHandler>();
        BarrierBackgroundHandler* rawHandler = handler.get();
        std::atomic<int> applyStatus{ -1 };
        rawHandler->applyHook = [&applyStatus](const AlgorithmTaskContext& context) {
            // 模拟生产后台算法：计算阶段只产出值，UI 落库阶段由来源 runner 注入 A 的编辑服务。
            CadPorts::AprEntitySubmission submission;
            submission.entity.kind = QStringLiteral("circle");
            submission.entity.fields = QJsonObject{
                { QStringLiteral("basePoint"), QJsonObject{ { QStringLiteral("x"), 4.0 }, { QStringLiteral("y"), 6.0 } } },
                { QStringLiteral("radius"), 3.0 },
            };
            CadPorts::DrawnEntity2DResultApplier applier(context.sceneEdit2d);
            AA::ApplyContext applyContext;
            applyContext.documentId = QStringLiteral("A");
            applyContext.sourceCommandId = QStringLiteral("test.background_result");
            const AA::ApplyOutcome outcome = applier.apply(submission, applyContext);
            applyStatus.store(static_cast<int>(outcome.status));
        };
        a->algorithmService2D->registerHandler(std::move(handler));

        QEventLoop completionLoop;
        int completions = 0;
        a->algorithmRunner2D->setCompletionCallback(
            [&completions, &completionLoop](OperationId, bool success, const QString&) {
                QVERIFY(success);
                ++completions;
                completionLoop.quit();
            });

        AlgorithmRunOptions options;
        a->algorithmRunner2D->runTask(AlgorithmTaskId::TestGenerate2D, options);
        rawHandler->waitUntilStarted();

        // 计算未完成时切到 B；后续 apply 不能改用 B 的编辑服务。
        identity.activeId = QStringLiteral("B");

        rawHandler->releaseCompute();
        QTimer::singleShot(15000, &completionLoop, &QEventLoop::quit);
        completionLoop.exec();
        QCOMPARE(completions, 1);
        QCOMPARE(rawHandler->applyCalls.load(), 1);
        QCOMPARE(applyStatus.load(), static_cast<int>(AA::ApplyStatus::Applied));
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(0));
        QCOMPARE(a->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(0));
        QVERIFY(a->scene2D->isDirty());
        QVERIFY(!b->scene2D->isDirty());

        // B 自己的结果仍落在 B；两个文档的实体与撤销栈继续独立。
        CadPorts::AprEntitySubmission submissionB;
        submissionB.entity.kind = QStringLiteral("line");
        submissionB.entity.fields = QJsonObject{
            { QStringLiteral("basePoint"), QJsonObject{ { QStringLiteral("x"), 0.0 }, { QStringLiteral("y"), 0.0 } } },
            { QStringLiteral("endPoint"), QJsonObject{ { QStringLiteral("x"), 8.0 }, { QStringLiteral("y"), 2.0 } } },
        };
        CadPorts::DrawnEntity2DResultApplier applierB(b->sceneEdit2D.get());
        AA::ApplyContext contextB;
        contextB.documentId = QStringLiteral("B");
        QCOMPARE(applierB.apply(submissionB, contextB).status, AA::ApplyStatus::Applied);
        QCOMPARE(a->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->scene2D->entityCount(), size_t(1));
        QCOMPARE(a->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(1));

        a->undoRedo2D->undo();
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(b->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(1));
    }

    // B1d：加工读点按 documentId 解析（UiCad 内部取场景/图层），端口不再持有 store。
    void laserStartJobResolvesDocumentFromServices()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        QVERIFY(store->ensure2D(QStringLiteral("A")));

        RecordingLaserTransport transport;
        transport.bindDocumentStore(store);
        CadLaserProcessPort port;
        port.attach(*runtime);
        port.setJobTransport(&transport);
        QVERIFY(port.isConnected());

        LaserParams params;
        QString error;
        QVERIFY(port.startJob(params, &error));
        QCOMPARE(transport.starts.size(), size_t(1));
        QCOMPARE(transport.starts.front().documentId, QStringLiteral("A"));
        QCOMPARE(transport.starts.front().jobId, QStringLiteral("aprilx-job"));
    }

    void laserTransportCapturesOnlyActiveDocumentAndKeepsInFlightData()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);

        const auto addCircle = [](CadUi::DocumentSceneContext* context, double x, double radius) {
            CadPorts::AprEntitySubmission submission;
            submission.entity.kind = QStringLiteral("circle");
            submission.entity.fields = QJsonObject{
                { QStringLiteral("basePoint"), QJsonObject{ { QStringLiteral("x"), x }, { QStringLiteral("y"), 1.0 } } },
                { QStringLiteral("radius"), radius },
            };
            CadPorts::DrawnEntity2DResultApplier applier(context->sceneEdit2D.get());
            AA::ApplyContext applyContext;
            return applier.apply(submission, applyContext).status == AA::ApplyStatus::Applied;
        };
        QVERIFY(addCircle(a, 0.0, 2.0));
        QVERIFY(addCircle(b, 10.0, 3.0));

        RecordingLaserTransport transport;
        transport.bindDocumentStore(store);
        CadLaserProcessPort port;
        port.attach(*runtime);
        port.setJobTransport(&transport);
        QVERIFY(port.isConnected());

        QStringList previewDocumentIds;
        QStringList previewJobIds;
        int previewCalls = 0;
        port.setPreviewCompiler([&](const QString& documentId,
                                    const CadUi::LaserJobSpec& spec, QString& compileError) {
            // B1d：预览同样按 documentId 解析；文档缺失/关闭中必须拒绝。
            if (!store->find(documentId))
            {
                compileError = QStringLiteral("document not found");
                return false;
            }
            previewDocumentIds.append(documentId);
            previewJobIds.append(spec.jobId);
            ++previewCalls;
            return true;
        });

        LaserParams params;
        QString error;
        QVERIFY2(port.startJob(params, &error), qPrintable(error));
        QCOMPARE(transport.starts.size(), size_t(1));
        QCOMPARE(transport.starts.front().documentId, QStringLiteral("A"));
        QCOMPARE(transport.starts.front().jobId, QStringLiteral("aprilx-job"));
        QVERIFY2(port.previewJob(params, &error), qPrintable(error));
        QCOMPARE(previewCalls, 1);
        QCOMPARE(previewDocumentIds, QStringList{QStringLiteral("A")});
        QCOMPARE(previewJobIds, QStringList{QStringLiteral("aprilx-preview")});

        identity.activeId = QStringLiteral("B");
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        QVERIFY2(port.startJob(params, &error), qPrintable(error));
        QVERIFY2(port.previewJob(params, &error), qPrintable(error));
        QCOMPARE(transport.starts.size(), size_t(2));
        QCOMPARE(transport.starts[1].documentId, QStringLiteral("B"));
        QCOMPARE(previewCalls, 2);
        QCOMPARE(previewDocumentIds.size(), 2);
        QCOMPARE(previewDocumentIds[0], QStringLiteral("A"));
        QCOMPARE(previewDocumentIds[1], QStringLiteral("B"));

        // A 的作业开始后切到 B；后续全局控制不能重新取 B 的文档，也不能替换在制作业来源。
        identity.activeId = QStringLiteral("A");
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        QVERIFY2(port.startJob(params, &error), qPrintable(error));
        QCOMPARE(transport.starts.size(), size_t(3));
        QCOMPARE(transport.starts.back().documentId, QStringLiteral("A"));

        identity.activeId = QStringLiteral("B");
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        QVERIFY(port.pauseJob(&error));
        QVERIFY(port.resumeJob(&error));
        QVERIFY(port.stopJob(&error));
        QCOMPARE(transport.pauses, 1);
        QCOMPARE(transport.resumes, 1);
        QCOMPARE(transport.aborts, 1);
        QCOMPARE(transport.starts.size(), size_t(3));

        b->lifecycle->requestClose();
        const size_t startsBeforeCloseReject = transport.starts.size();
        QVERIFY(!port.startJob(params, &error));
        QVERIFY(!port.previewJob(params, &error));
        QCOMPARE(transport.starts.size(), startsBeforeCloseReject);
    }

    void laserControllerDrivesGlobalStatesAndRejectsUnavailableScene()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.activeId = QStringLiteral("A");
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));
        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services, {QStringLiteral("A")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        QVERIFY(a);

        RecordingLaserTransport transport;
        transport.bindDocumentStore(store);
        CadLaserProcessPort port;
        port.attach(*runtime);
        port.setJobTransport(&transport);
        AprX::LaserJobController controller(&port);
        QCOMPARE(controller.state(), AprX::LaserJobState::Ready);
        QVERIFY(controller.start());
        QCOMPARE(controller.state(), AprX::LaserJobState::Running);
        QVERIFY(controller.pause());
        QCOMPARE(controller.state(), AprX::LaserJobState::Paused);
        QVERIFY(controller.resume());
        QCOMPARE(controller.state(), AprX::LaserJobState::Running);
        QVERIFY(controller.stop());
        QCOMPARE(controller.state(), AprX::LaserJobState::Stopped);
        QCOMPARE(transport.aborts, 1);

        QVERIFY(controller.start());
        QVERIFY(controller.emergencyStop());
        QCOMPARE(controller.state(), AprX::LaserJobState::Error);
        QCOMPARE(transport.aborts, 2);
        controller.resetError();
        QCOMPARE(controller.state(), AprX::LaserJobState::Ready);

        a->lifecycle->requestClose();
        const size_t startsBeforeReject = transport.starts.size();
        QVERIFY(!controller.start());
        QCOMPARE(controller.state(), AprX::LaserJobState::Error);
        QCOMPARE(transport.starts.size(), startsBeforeReject);

        LaserParams params;
        QString error;
        QVERIFY(!port.startJob(params, &error));
        QVERIFY(!port.previewJob(params, &error));
    }

#if BUILD_UI3D
    void threeDResultAppliersStayBoundToSourceDocumentAfterSwitch()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        QVERIFY(store.ensure2D(QStringLiteral("A")));
        QVERIFY(store.ensure2D(QStringLiteral("B")));
        CadUi::DocumentSceneContext* a = store.ensure3D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure3D(QStringLiteral("B"));
        QVERIFY(a && b);

        auto meshA = std::make_unique<Eg::AprMeshEntity>("mesh-a");
        meshA->vertices = {Ut::Vec3f(0, 0, 0), Ut::Vec3f(1, 0, 0), Ut::Vec3f(0, 1, 0)};
        Eg::AprMeshEntity* rawA = meshA.get();
        Eg::SceneWriteGateway3D::addEntity(*a->scene3D, std::move(meshA));
        auto meshB = std::make_unique<Eg::AprMeshEntity>("mesh-b");
        meshB->vertices = {Ut::Vec3f(0, 0, 0), Ut::Vec3f(2, 0, 0), Ut::Vec3f(0, 2, 0)};
        Eg::AprMeshEntity* rawB = meshB.get();
        Eg::SceneWriteGateway3D::addEntity(*b->scene3D, std::move(meshB));
        a->services3D->sceneEditService()->setEntitiesLocked({rawA->id}, true);
        b->services3D->sceneEditService()->setEntitiesLocked({rawB->id}, true);
        QVERIFY(rawA->locked());
        QVERIFY(rawB->locked());

        identity.activeId = QStringLiteral("B");

        // 即使活动文档已是 B，为 A 创建的 Undo applier 仍只能撤销 A 的锁定命令。
        CadPorts::SceneCommand3DResultApplier undoA(
            CadPorts::SceneCommand3D::Undo, a->services3D->undoRedoManager(), a->scene3D.get());
        AA::ApplyContext contextA;
        contextA.documentId = QStringLiteral("A");
        QCOMPARE(undoA.apply({}, contextA).status, AA::ApplyStatus::Applied);
        QVERIFY(!rawA->locked());
        QVERIFY(rawB->locked());
        QVERIFY(a->services3D->undoRedoManager()->canRedo());
        QVERIFY(!b->services3D->undoRedoManager()->canRedo());

        a->scene3D->selectionManager().select(rawA);
        b->scene3D->selectionManager().select(rawB);
        QCOMPARE(a->scene3D->selectionManager().selectionCount(), size_t(1));
        QCOMPARE(a->scene3D->selectionManager().getPrimarySelection(), rawA);
        QCOMPARE(b->scene3D->selectionManager().selectionCount(), size_t(1));
        QCOMPARE(b->scene3D->selectionManager().getPrimarySelection(), rawB);
        CadPorts::SceneCommand3DResultApplier clearA(
            CadPorts::SceneCommand3D::ClearSelection, a->services3D->undoRedoManager(), a->scene3D.get());
        QCOMPARE(clearA.apply({}, contextA).status, AA::ApplyStatus::Applied);
        QCOMPARE(a->scene3D->selectionManager().selectionCount(), size_t(0));
        QCOMPARE(b->scene3D->selectionManager().selectionCount(), size_t(1));
        QCOMPARE(b->scene3D->selectionManager().getPrimarySelection(), rawB);

        CadPorts::SceneCommand3DResultApplier undoB(
            CadPorts::SceneCommand3D::Undo, b->services3D->undoRedoManager(), b->scene3D.get());
        AA::ApplyContext contextB;
        contextB.documentId = QStringLiteral("B");
        QCOMPARE(undoB.apply({}, contextB).status, AA::ApplyStatus::Applied);
        QVERIFY(!rawB->locked());
        QVERIFY(!rawA->locked());
    }

    void meshImportLazilyCreatesOnlyTargetThreeDContext()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        QVERIFY(!a->scene3D);
        QVERIFY(!b->scene3D);

        ImportDispatcher dispatcher;
        dispatcher.registerReader(std::make_unique<OneMeshImportReader>());
        ImportService importService;
        importService.setDispatcher(&dispatcher);
        importService.setSceneManager(a->scene2D.get());
        importService.setEditService(a->sceneEdit2D.get());
        importService.setLayerManager(a->layerManager2D.get());
        int ensureCalls = 0;
        importService.setEnsureScene3DCallback([&]() -> Eg::SceneManager3D* {
            ++ensureCalls;
            CadUi::DocumentSceneContext* current = store.ensure3D(QStringLiteral("A"));
            if (!current)
                return nullptr;
            importService.setSceneManager3D(current->scene3D.get());
            importService.setSceneEditService3D(current->services3D->sceneEditService());
            return current->scene3D.get();
        });

        const QString importPath = QDir::temp().filePath(
            QStringLiteral("aprilx-one-mesh-import-%1.step").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QFile importFile(importPath);
        QVERIFY(importFile.open(QIODevice::WriteOnly));
        importFile.write("test reader container");
        importFile.close();
        struct MeshImportFileCleanup
        {
            QString path;
            ~MeshImportFileCleanup() { QFile::remove(path); }
        } cleanup{importPath};

        ImportOptions options;
        options.importAsNewDocument = false;
        options.autoFit = false;
        options.autoCenter = false;
        options.autoSwitchWorkbench = false;
        ImportContext context;
        context.sourcePath = importPath;
        context.targetWorkbenchId = QStringLiteral("3D");
        const ImportResult result = importService.importWithContext(context, options);
        QVERIFY2(result.success, result.message.toUtf8().constData());
        QCOMPARE(result.entityCount, 1);
        QCOMPARE(ensureCalls, 1);
        QVERIFY(a->scene3D);
        QVERIFY(a->services3D);
        QCOMPARE(a->scene3D->entityCount(), size_t(1));
        QCOMPARE(a->services3D->undoRedoManager()->undoCount(), size_t(1));
        QVERIFY(!b->scene3D);
        QVERIFY(!b->services3D);
    }

    void meshImportWithoutThreeDRejectsInsteadOfFallingBackTo2D()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        QVERIFY(a);
        QVERIFY(!a->document2D->createLine(QPointF(0, 0), QPointF(1, 1)).isEmpty());
        const size_t entitiesBefore = a->scene2D->entityCount();
        const size_t undoBefore = a->undoRedo2D->undoCount();

        ImportDispatcher dispatcher;
        dispatcher.registerReader(std::make_unique<OneMeshImportReader>());
        ImportService importService;
        importService.setDispatcher(&dispatcher);
        importService.setSceneManager(a->scene2D.get());
        importService.setEditService(a->sceneEdit2D.get());
        importService.setLayerManager(a->layerManager2D.get());
        importService.setAllowMeshFallbackTo2D(false);
        int ensureCalls = 0;
        importService.setEnsureScene3DCallback([&]() -> Eg::SceneManager3D* {
            ++ensureCalls;
            return nullptr;
        });

        const QString importPath = QDir::temp().filePath(
            QStringLiteral("aprilx-mesh-unavailable-%1.step").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
        QFile importFile(importPath);
        QVERIFY(importFile.open(QIODevice::WriteOnly));
        importFile.write("test reader container");
        importFile.close();
        struct MeshUnavailableCleanup
        {
            QString path;
            ~MeshUnavailableCleanup() { QFile::remove(path); }
        } cleanup{importPath};

        ImportOptions options;
        options.importAsNewDocument = true;
        options.autoFit = false;
        options.autoCenter = false;
        options.autoSwitchWorkbench = false;
        ImportContext context;
        context.sourcePath = importPath;
        context.targetWorkbenchId = QStringLiteral("3D");
        const ImportResult result = importService.importWithContext(context, options);
        QVERIFY(!result.success);
        QVERIFY(!result.documentCleared);
        QVERIFY(result.message.contains(QStringLiteral("3D scene is unavailable")));
        QCOMPARE(ensureCalls, 1);
        QCOMPARE(a->scene2D->entityCount(), entitiesBefore);
        QCOMPARE(a->undoRedo2D->undoCount(), undoBefore);
        QVERIFY(!a->scene3D);
    }

    void threeDContentDirtyIsDocumentLocalAndIgnoresSelectionAndCamera()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        QHash<QString, bool> dirtyStates;
        store.documentDirtyChanged = [&dirtyStates](const QString& id, bool dirty) {
            dirtyStates.insert(id, dirty);
        };
        QVERIFY(store.ensure2D(QStringLiteral("A")));
        QVERIFY(store.ensure2D(QStringLiteral("B")));
        CadUi::DocumentSceneContext* a = store.ensure3D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure3D(QStringLiteral("B"));
        QVERIFY(a && b);
        QVERIFY(a->scene2D && b->scene2D);

        a->scene2D->clearDirty();
        b->scene2D->clearDirty();
        a->scene3D->clearDirty();
        b->scene3D->clearDirty();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), true), false);
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), true), false);

        auto mesh = std::make_unique<Eg::AprMeshEntity>("dirty-mesh");
        mesh->vertices = {Ut::Vec3f(0, 0, 0), Ut::Vec3f(1, 0, 0), Ut::Vec3f(0, 1, 0)};
        Eg::AprMeshEntity* raw = mesh.get();
        Eg::SceneWriteGateway3D::addEntity(*a->scene3D, std::move(mesh));
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), true), false);

        a->scene3D->clearDirty();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), true), false);
        a->scene3D->selectionManager().select(raw);
        Camera3D camera;
        camera.setEyePosition(5, 6, 7);
        camera.orbit(12.0f, 4.0f);
        camera.pan(3.0f, -2.0f);
        camera.zoom(2.0f);
        a->services3D->cameraController()->setCamera(&camera);
        a->services3D->cameraController()->resetView();
        store.refreshDocumentDirty();
        QCOMPARE(a->scene3D->isDirty(), false);
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), true), false);
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), true), false);

        a->services3D->sceneEditService()->setEntitiesLocked({raw->id}, true);
        QCOMPARE(a->scene3D->isDirty(), true);
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), true), false);
        a->scene3D->clearDirty();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), true), false);

        a->services3D->undoRedoManager()->undo();
        QCOMPARE(raw->locked(), false);
        QCOMPARE(a->scene3D->isDirty(), true);
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);
        a->scene3D->clearDirty();
        store.refreshDocumentDirty();
        a->services3D->undoRedoManager()->redo();
        QCOMPARE(raw->locked(), true);
        QCOMPARE(a->scene3D->isDirty(), true);
        a->scene3D->clearDirty();
        store.refreshDocumentDirty();

        a->services3D->sceneEditService()->setEntitiesVisible({raw->id}, false);
        QCOMPARE(raw->visible(), false);
        QVERIFY(a->scene3D->isDirty());
        a->scene3D->clearDirty();
        store.refreshDocumentDirty();
        a->services3D->sceneEditService()->renameEntity(raw->id, QStringLiteral("renamed").toStdString());
        QCOMPARE(QString::fromStdString(raw->name()), QStringLiteral("renamed"));
        QVERIFY(a->scene3D->isDirty());
        a->scene3D->clearDirty();
        store.refreshDocumentDirty();

        raw->vertices[0] = Ut::Vec3f(0.25f, 0.25f, 0.0f);
        a->scene3D->markEntityGeometryChanged(raw);
        QVERIFY(a->scene3D->isDirty());
        a->scene3D->clearDirty();
        a->scene2D->notifySceneChanged();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), false), true);
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), true), false);

        b->scene3D->markDirty();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), false), true);
        a->scene2D->clearDirty();
        store.refreshDocumentDirty();
        QCOMPARE(dirtyStates.value(QStringLiteral("A"), true), false);
        QCOMPARE(dirtyStates.value(QStringLiteral("B"), false), true);
    }

    void dimensionAndDocumentSwitchesPreserveBothSceneDomains()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store.ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store.ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        QVERIFY(!a->document2D->createLine(QPointF(0, 0), QPointF(1, 1)).isEmpty());
        QVERIFY(!b->document2D->createLine(QPointF(5, 5), QPointF(6, 6)).isEmpty());
        a->undoRedo2D->undo();
        QCOMPARE(a->undoRedo2D->redoCount(), size_t(1));

        CadUi::DocumentSceneContext* a3d = store.ensure3D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b3d = store.ensure3D(QStringLiteral("B"));
        QVERIFY(a3d == a && b3d == b);
        auto meshA = std::make_unique<Eg::AprMeshEntity>("switch-a");
        meshA->vertices = {Ut::Vec3f(0, 0, 0), Ut::Vec3f(1, 0, 0), Ut::Vec3f(0, 1, 0)};
        Eg::AprMeshEntity* rawA = meshA.get();
        Eg::SceneWriteGateway3D::addEntity(*a->scene3D, std::move(meshA));
        auto meshB = std::make_unique<Eg::AprMeshEntity>("switch-b");
        meshB->vertices = {Ut::Vec3f(2, 0, 0), Ut::Vec3f(3, 0, 0), Ut::Vec3f(2, 1, 0)};
        Eg::AprMeshEntity* rawB = meshB.get();
        Eg::SceneWriteGateway3D::addEntity(*b->scene3D, std::move(meshB));
        QCOMPARE(a->scene3D->getEntityCount(), size_t(1));
        QCOMPARE(b->scene3D->getEntityCount(), size_t(1));
        a->services3D->sceneEditService()->setEntitiesLocked({rawA->id}, true);
        b->services3D->sceneEditService()->setEntitiesLocked({rawB->id}, true);
        const size_t a3dUndo = a->services3D->undoRedoManager()->undoCount();
        const size_t b3dUndo = b->services3D->undoRedoManager()->undoCount();
        QVERIFY(a3dUndo > 0 && b3dUndo > 0);

        identity.threeDIds.insert(QStringLiteral("A"));
        QVERIFY(store.activeIsThreeD());
        QVERIFY(store.activeContext() == a);
        identity.threeDIds.remove(QStringLiteral("A"));
        QVERIFY(!store.activeIsThreeD());
        QVERIFY(store.activeContext() == a);
        QVERIFY(store.ensure2D(QStringLiteral("A")) == a);
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(a->undoRedo2D->redoCount(), size_t(1));
        QCOMPARE(a->scene3D->getEntityCount(), size_t(1));
        QCOMPARE(a->services3D->undoRedoManager()->undoCount(), a3dUndo);

        identity.activeId = QStringLiteral("B");
        identity.threeDIds.insert(QStringLiteral("B"));
        QVERIFY(store.activeContext() == b);
        QVERIFY(store.activeIsThreeD());
        identity.activeId = QStringLiteral("A");
        identity.threeDIds.clear();
        QVERIFY(store.activeContext() == a);
        QVERIFY(!store.activeIsThreeD());
        identity.activeId = QStringLiteral("B");
        identity.threeDIds.clear();
        QVERIFY(store.activeContext() == b);
        QCOMPARE(b->scene2D->entityCount(), size_t(1));
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(1));
        QCOMPARE(b->scene3D->getEntityCount(), size_t(1));
        QCOMPARE(b->services3D->undoRedoManager()->undoCount(), b3dUndo);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == a);
        QCOMPARE(a->scene2D->entityCount(), size_t(0));
        QCOMPARE(a->scene3D->getEntityCount(), size_t(1));
    }
#endif

    void shutdownWaitsForAlgorithmAndCompletesOnce()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        CadUi::DocumentSceneContext* ctx = store.ensure2D(QStringLiteral("A"));
        QVERIFY(ctx);
        QVERIFY(!ctx->document2D->createLine(QPointF(0, 0), QPointF(10, 10)).isEmpty());
        auto handler = std::make_unique<BarrierBackgroundHandler>();
        BarrierBackgroundHandler* rawHandler = handler.get();
        ctx->algorithmService2D->registerHandler(std::move(handler));

        int shutdownCompletions = 0;
        store.shutdownCompleted = [&shutdownCompletions]() { ++shutdownCompletions; };
        int algorithmCompletions = 0;
        QString algorithmMessage;
        ctx->algorithmRunner2D->setCompletionCallback(
            [&algorithmCompletions, &algorithmMessage](OperationId, bool, const QString& message) {
                ++algorithmCompletions;
                algorithmMessage = message;
            });
        AlgorithmRunOptions options;
        ctx->algorithmRunner2D->runTask(AlgorithmTaskId::TestGenerate2D, options);
        QVERIFY2(algorithmMessage.isEmpty(), algorithmMessage.toUtf8().constData());
        QCOMPARE(algorithmCompletions, 0);
        rawHandler->waitUntilStarted();
        QCOMPARE(ctx->lifecycle->algorithmTasks(), 1);

        store.beginShutdown();
        QVERIFY(store.isShuttingDown());
        QVERIFY(store.ensure2D(QStringLiteral("A")) == nullptr);
        QVERIFY(store.find(QStringLiteral("A")) == nullptr);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == ctx);
        store.beginShutdown();
        QCOMPARE(shutdownCompletions, 0);
        store.markViewportDetached(QStringLiteral("A"));
        QCoreApplication::processEvents();
        QCOMPARE(shutdownCompletions, 0);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == ctx);

        rawHandler->releaseCompute();
        QElapsedTimer timer;
        timer.start();
        while (shutdownCompletions == 0 && timer.elapsed() < 15000)
            QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCOMPARE(shutdownCompletions, 1);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == nullptr);
        QVERIFY(store.lifecycle(QStringLiteral("A")) == nullptr);
        store.beginShutdown();
        QCOMPARE(shutdownCompletions, 1);
    }

    void activeSceneObserverRebindsWithoutNotificationsFromInactiveDocument()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");

        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));

        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });

        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        const QString aEntityId = a->document2D->createLine(QPointF(0, 0), QPointF(1, 1));
        const QString bEntityId = b->document2D->createLine(QPointF(5, 5), QPointF(6, 6));
        QVERIFY(!aEntityId.isEmpty() && !bEntityId.isEmpty());

        CadSceneBindingPort port;
        port.attach(*runtime);
        int changes = 0;
        port.setChangeHandler([&changes]() { ++changes; });
        port.refreshActiveContext();
        QCOMPARE(port.sceneItems().size(), 1);
        QCOMPARE(port.sceneItems().first().toMap().value(QStringLiteral("id")).toString(), aEntityId);

        changes = 0;
        a->scene2D->notifySceneChanged();
        QCoreApplication::processEvents();
        QCOMPARE(changes, 1);

        identity.activeId = QStringLiteral("B");
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        port.refreshActiveContext();
        QCOMPARE(port.sceneItems().size(), 1);
        QCOMPARE(port.sceneItems().first().toMap().value(QStringLiteral("id")).toString(), bEntityId);
        changes = 0;
        a->scene2D->notifySceneChanged();
        QCoreApplication::processEvents();
        QCOMPARE(changes, 0);
        b->scene2D->notifySceneChanged();
        QCoreApplication::processEvents();
        QCOMPARE(changes, 1);
        QCOMPARE(port.sceneItems().first().toMap().value(QStringLiteral("id")).toString(), bEntityId);

        identity.activeId = QStringLiteral("A");
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        port.refreshActiveContext();
        QCOMPARE(port.sceneItems().first().toMap().value(QStringLiteral("id")).toString(), aEntityId);
        changes = 0;
        b->scene2D->notifySceneChanged();
        QCoreApplication::processEvents();
        QCOMPARE(changes, 0);
        a->scene2D->notifySceneChanged();
        QCoreApplication::processEvents();
        QCOMPARE(changes, 1);
        runtime->shutdown();
    }

    void closingFirstDocumentKeepsSecondDocumentServicesAndReleasesFirst()
    {
        TestIdentity identity;
        identity.ids.insert(QStringLiteral("A"));
        identity.ids.insert(QStringLiteral("B"));
        identity.activeId = QStringLiteral("A");

        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);
        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));

        auto& services = runtime->services();
        CadUi::bindMultiDocumentIdentity(services,
            [&]() { return identity.activeDocumentId(); },
            [&](const QString& id) { return identity.containsDocument(id); },
            [&](const QString& id) { return identity.isThreeD(id); });
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("A"), QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });

        auto* store = static_cast<CadUi::DocumentSceneStore*>(CadUi::multiDocumentStoreOpaque(services));
        QVERIFY(store);
        store->setIdentitySource(&identity);
        CadUi::DocumentSceneContext* a = store->ensure2D(QStringLiteral("A"));
        CadUi::DocumentSceneContext* b = store->ensure2D(QStringLiteral("B"));
        QVERIFY(a && b);
        const QString aEntityId = a->document2D->createLine(QPointF(0, 0), QPointF(1, 1));
        const QString bEntityId = b->document2D->createLine(QPointF(5, 5), QPointF(6, 6));
        QVERIFY(!aEntityId.isEmpty() && !bEntityId.isEmpty());

        CadSceneBindingPort port;
        port.attach(*runtime);
        QCOMPARE(port.sceneItems().size(), 1);
        QCOMPARE(port.sceneItems().first().toMap().value(QStringLiteral("id")).toString(), aEntityId);

        QPointer<OperationBus> busA(a->operationBus2D.get());
        QPointer<OperationBus> busB(b->operationBus2D.get());
        QVERIFY(!busA.isNull());
        QVERIFY(!busB.isNull());

        identity.activeId = QStringLiteral("B");
        identity.ids.remove(QStringLiteral("A"));
        CadUi::syncMultiDocumentState(services,
            {QStringLiteral("B")}, identity.activeId,
            [&](const QString& id) { return identity.isThreeD(id); });
        store->closeDocument(QStringLiteral("A"));
        QVERIFY(store->find(QStringLiteral("A")) == nullptr);
        QCoreApplication::processEvents();
        QVERIFY(store->findForTeardown(QStringLiteral("A")) == nullptr);

        QVERIFY(busA.isNull());
        QVERIFY(!busB.isNull());

        port.refreshActiveContext();
        QCOMPARE(port.sceneItems().size(), 1);
        QCOMPARE(port.sceneItems().first().toMap().value(QStringLiteral("id")).toString(), bEntityId);
        QCOMPARE(b->scene2D->entityCount(), size_t(1));
        QVERIFY(b->selectionService2D != nullptr);
        port.select(bEntityId, false);
        QCOMPARE(port.selectedCount(), 1);
        QCOMPARE(b->undoRedo2D->undoCount(), size_t(1));

        QVERIFY(store->find(QStringLiteral("B")) == b);
        QVERIFY(store->ensure2D(QStringLiteral("A")) == nullptr);
        runtime->shutdown();
    }

    // 生产接线：Runtime 装配后，激光端口必须经 Services 的加工作业域判定为已连接。
    // 只注入记录桩的旧测试无法发现“生产路径没有 transport”的回归。
    void productionLaserTransportIsConnected()
    {
        QMainWindow window;
        std::unique_ptr<CadUi::Runtime, void (*)(CadUi::Runtime*)> runtime(
            CadUi::createRuntime(), &CadUi::destroyRuntime);
        QVERIFY(runtime != nullptr);

        CadUi::ProductInfo info;
        info.applicationName = QStringLiteral("AprilXTest");
        info.organizationName = QStringLiteral("AprilXTest");
        info.fileFilterName = QStringLiteral("AprilX Test File");
        info.screenshotsSubdir = QStringLiteral("AprilXTest/Screenshots");
        QVERIFY(runtime->build(&window, info));

        CadLaserProcessPort port;
        port.attach(*runtime);
        QVERIFY2(port.isConnected(), "attached Runtime must connect the laser port through Services");

        // CustomerModule 注入的生产 transport 与端口直连 Services 必须给出同一结论。
        CadLaserJobTransport transport;
        transport.attach(runtime->services());
        QVERIFY(transport.isConnected());
        port.setJobTransport(&transport);
        QVERIFY(port.isConnected());
        port.setJobTransport(nullptr);

        runtime->shutdown();
    }

    void unknownAndClosingIdsCannotCreateContext()
    {
        TestIdentity identity;
        CadUi::DocumentSceneStore store;
        store.setIdentitySource(&identity);
        QVERIFY(store.ensure2D(QString()) == nullptr);
        QVERIFY(store.ensure2D(QStringLiteral("missing")) == nullptr);

        identity.ids.insert(QStringLiteral("A"));
        QVERIFY(store.ensure2D(QStringLiteral("A")) != nullptr);
        store.closeDocument(QStringLiteral("A"));
        identity.ids.remove(QStringLiteral("A"));
        QVERIFY(store.ensure2D(QStringLiteral("A")) == nullptr);
        QVERIFY(store.find(QStringLiteral("A")) == nullptr);
        QVERIFY(store.findForTeardown(QStringLiteral("A")) != nullptr);
        QCoreApplication::processEvents();
        QVERIFY(store.findForTeardown(QStringLiteral("A")) == nullptr);
    }
};

QTEST_MAIN(TstSceneDomainIntegration)
#include "tstSceneDomainIntegration.moc"
