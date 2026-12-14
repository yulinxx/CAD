/**
 * @file ImportExportServiceSetup.cpp
 * @brief 导入/导出服务装配实现（从 ApplicationCompositionRoot 提取）
 */
#include "ImportExportServiceSetup.h"
#include "DocumentPersistenceHelper.h"

#include <QCoreApplication>

#include "UI/Services/UiServices.h"
#include "UI/Services/UiStateCenter.h"
#include "UI/Service/ViewCaptureService.h"

#include "Import/ImportService.h"
#include "Import/ImportDispatcher.h"
#include "Import/Readers/DxfImportReader.h"
#include "Import/Readers/SvgImportReader.h"
#include "Import/Readers/PdfImportReader.h"
#include "Import/Readers/StepImportReader.h"
#include "Import/Readers/ObjImportReader.h"
#include "Import/Readers/StlImportReader.h"
#include "Import/Readers/PltImportReader.h"
#include "Import/Readers/AiImportReader.h"
#include "Import/Readers/NativeImportReader.h"
#include "Import/Readers/UgImportReader.h"

#include "Export/ExportService.h"
#include "Export/ExportDispatcher.h"
#include "Export/Writers/DxfExportWriter.h"
#include "Export/Writers/SvgExportWriter.h"
#include "Export/Writers/PdfExportWriter.h"
#ifdef BUILD_RASTER
    #include "Export/Writers/BmpExportWriter.h"
    #include "Export/Writers/PngExportWriter.h"
#endif
#include "Export/Writers/ObjExportWriter.h"
#include "Export/Writers/StepExportWriter.h"
#include "Export/Writers/NativeExportWriter.h"

#include "Engine2D/Import/Fio2DEntityConverter.h"
#include "Engine2D/Export/Fio2DExportConverter.h"
#include "Engine2D/Interaction/LayerManager.h"
#include "Engine2D/Interaction/HardwareProfileManager.h"
#include "Engine3D/Import/FioEntityConverter.h"
#include "Engine3D/Export/FioExportConverter.h"
#include "Color/Color.hpp"

#include "Log/AprLogger.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace
{
    // 共享连接：开始信号 → setBusy(true)
    template<typename ServiceT>
    void connectStartToBusy(UiStateCenter* stateCenter, ServiceT* service, void (ServiceT::*started)(const QString&))
    {
        QObject::connect(service, started, stateCenter, [stateCenter]() {
            if (stateCenter)
            {
                stateCenter->pushBusy();
            }
        });
    }

    // 共享回调：busy 状态 + 状态提示 → UiStateCenter（适用于 ImportService/ExportService）
    template<typename ServiceT>
    void wireCommonCallbacks(UiStateCenter* stateCenter, ServiceT* service)
    {
        service->setBusyStateCallback([stateCenter](bool busy) {
            if (stateCenter)
            {
                if (busy)
                {
                    stateCenter->pushBusy();
                }
                else
                {
                    stateCenter->popBusy();
                }
            }
        });
        service->setStatusPromptCallback([stateCenter](const QString& prompt) {
            if (stateCenter)
            {
                stateCenter->setStatusPrompt(prompt);
            }
        });
    }

    // Ut::Color(0..1) → ARGB uint32（高 8 位 alpha）。FileIO 的 proto 用这个格式存图层色。
    uint32_t aprSetupColorToArgb(const Ut::Color& c)
    {
        return (static_cast<uint32_t>(c.alpha255() & 0xFF) << 24) |
            (static_cast<uint32_t>(c.red255() & 0xFF) << 16) |
            (static_cast<uint32_t>(c.green255() & 0xFF) << 8) |
            (static_cast<uint32_t>(c.blue255() & 0xFF));
    }

    // Eg::ProcessParams → FileIO 工艺参数 POD（单位不换算：两边都是 mm/mm/s/Hz/度）
    void aprSetupProcessParamsToApr(const Eg::ProcessParams& src, Fio::AprProcessParamsInfo& out)
    {
        out.enabled = src.enabled;
        out.powerPercent = src.powerPercent;
        out.speedMmPerSec = src.speedMmPerSec;
        out.frequencyHz = src.frequencyHz;
        out.pulseWidthUs = src.pulseWidthUs;
        out.waveformIndex = src.waveformIndex;
        out.passes = src.passes;
        out.fillEnabled = src.fillEnabled;
        out.fillIntervalMm = src.fillIntervalMm;
        out.fillAngleDeg = src.fillAngleDeg;
        out.fillMode = static_cast<int32_t>(src.fillMode);
        out.kerfMm = src.kerfMm;
        out.rapidSpeedMmPerSec = src.rapidSpeedMmPerSec;
        out.leadInEnabled = src.leadInEnabled;
        out.leadInLengthMm = src.leadInLengthMm;
        out.leadInMode = src.leadInMode;
        out.leadInAngleDeg = src.leadInAngleDeg;
        out.contourOrdering = src.contourOrdering;
    }

    // 原生 .apr 的加工语义快照：图层表 + 硬件 Profile 值集 + ProcessData。
    //
    // 只在主线程被 ExportService 调用（导出 Phase 1）。这里读的是 LayerManager
    // 的管理态字段，不是 AprLayer 的镜像副本：hardwareProfileId / fillHardwareProfileId
    // / output / defaultProcessId 只存在于前者，从 AprLayer 取会漏掉加工语义。
    // 结果全部是 FileIO 的跨 DLL POD，可安全按值交给后台线程。
    NativeDocumentSnapshot aprSetupCaptureSnapshotImpl(LayerManager* layerManager)
    {
        NativeDocumentSnapshot snapshot;
        if (!layerManager)
        {
            return snapshot;
        }

        std::vector<int> layerIds = layerManager->getAllLayerIds();
        snapshot.layers.reserve(layerIds.size());
        snapshot.processes.reserve(layerIds.size());
        int order = 0;
        for (int id : layerIds)
        {
            Fio::AprLayerInfo info;
            info.id = static_cast<uint32_t>(id);
            const std::string name = layerManager->layerName(id);
            std::strncpy(info.name, name.c_str(), sizeof(info.name) - 1);
            info.name[sizeof(info.name) - 1] = '\0';
            info.color = aprSetupColorToArgb(layerManager->layerColor(id));
            info.visible = layerManager->isLayerVisible(id);
            info.locked = layerManager->isLayerLocked(id);
            info.output = layerManager->isLayerOutput(id);
            info.defaultProcessId = layerManager->layerDefaultProcessId(id);
            info.layerType = static_cast<uint32_t>(layerManager->layerType(id));
            info.fill = layerManager->isLayerFill(id);
            info.fillColor = aprSetupColorToArgb(layerManager->layerFillColor(id));
            info.hardwareProfileId = layerManager->layerHardwareProfileId(id);
            info.fillHardwareProfileId = layerManager->layerFillHardwareProfileId(id);

            // 图层带文档工艺参数（.apr ProcessData 回灌的）时，才写 ProcessData。
            // 工艺 ID 用「图层 ID + 1」：文档要求 >= 1，且同一文档内唯一；
            // 图层表里的 default_process_id 同步指向它，形成双向绑定。
            if (layerManager->hasLayerProcessParams(id))
            {
                NativeDocumentSnapshot::ProcessEntry entry;
                entry.info.id = static_cast<uint32_t>(id) + 1u;
                std::strncpy(entry.info.name, name.c_str(), sizeof(entry.info.name) - 1);
                entry.info.name[sizeof(entry.info.name) - 1] = '\0';
                entry.info.order = order++;
                entry.info.output = info.output;
                aprSetupProcessParamsToApr(layerManager->layerProcessParams(id), entry.info.params);
                entry.targetLayerIds.push_back(static_cast<uint32_t>(id));
                snapshot.processes.push_back(std::move(entry));
                info.defaultProcessId = static_cast<uint32_t>(id) + 1u;
            }

            snapshot.layers.push_back(info);
        }

        // 加工顺序：只有自定义过才写（空 = 跟随显示顺序）
        if (layerManager->hasCustomMachiningOrder())
        {
            for (int id : layerManager->machiningLayerOrder())
            {
                snapshot.machiningLayerOrder.push_back(static_cast<uint32_t>(id));
            }
        }

        // 作业级工艺模型（割缝/引线/穿孔等细节 + 作业全局设置）：有就原样存
        if (const Eg::ProcessModel* model = layerManager->processModel())
        {
            snapshot.hasProcessModel = true;
            snapshot.processModel = *model;
        }

        // Profile 管理器由 OperationRegistrar 在启动稍后阶段才注入 LayerManager，
        // 所以必须每次现取，不能在 setup() 时把指针缓存下来（那时还是 nullptr）。
        HardwareProfileManager* profiles = layerManager->hardwareProfileManager();
        if (!profiles)
        {
            return snapshot;
        }
        std::vector<int> profileIds = profiles->allProfileIds();
        std::sort(profileIds.begin(), profileIds.end());  // 保证同一次文档产出字节稳定
        snapshot.profiles.reserve(profileIds.size());
        for (int pid : profileIds)
        {
            if (pid < 0)
            {
                continue;
            }
            const HardwareProfile hp = profiles->profile(pid);
            Fio::AprHardwareProfileInfo info;
            info.id = pid;
            std::strncpy(info.name, hp.name.c_str(), sizeof(info.name) - 1);
            info.name[sizeof(info.name) - 1] = '\0';
            info.power = hp.power;
            info.speed = hp.speed;
            info.frequency = hp.frequency;  // kHz，与 Eg::ProcessParams 的 Hz 不同
            info.focusOffset = hp.focusOffset;
            info.passes = hp.passes;
            info.kerfMm = hp.kerfMm;
            info.leadInLengthMm = hp.leadInLengthMm;
            info.leadInMode = hp.leadInMode;
            info.leadInAngleDeg = hp.leadInAngleDeg;
            info.contourOrdering = hp.contourOrdering;
            snapshot.profiles.push_back(info);
        }
        return snapshot;
    }

    // 共享连接：完成信号 → setBusy(false) + 状态提示
    template<typename ServiceT, typename ResultT, typename CountT>
    void connectFinishToBusy(UiStateCenter* stateCenter,
        ServiceT* service,
        void (ServiceT::*finished)(const ResultT&),
        CountT count,
        const QString& completeText,
        const QString& failText)
    {
        QObject::connect(service, finished, stateCenter, [stateCenter, count, completeText, failText](
                                                             const ResultT& result) {
            if (!stateCenter)
            {
                return;
            }
            stateCenter->popBusy();
            QString text = result.success ? completeText.arg(count(result)) : failText.arg(result.message);
            if (!result.warnings.isEmpty())
            {
                text += QStringLiteral(" (") + result.warnings.join(QStringLiteral("; ")) + QStringLiteral(")");
            }
            stateCenter->setStatusPrompt(text);
            QVariantMap meta = stateCenter->metadata();
            meta["statusPrompt"] = text;
            meta["notificationType"] = result.success ? "info" : "error";
            stateCenter->setMetadata(meta);
        });
    }
}  // namespace

// 对外入口：模块级函数（而非匿名命名空间）是为了让回归测试复用同一份采集逻辑，
// 直接验证「图层工艺参数 → 文档 ProcessData」这一段对称性。
NativeDocumentSnapshot aprSetupCaptureMachiningSnapshot(LayerManager* layerManager)
{
    return aprSetupCaptureSnapshotImpl(layerManager);
}

ImportExportServiceSetup::ImportExportServiceSetup(const ImportExportSetupContext& context)
    : m_stateCenter(context.stateCenter)
    , m_importService(context.importService)
    , m_importDispatcher(context.importDispatcher)
    , m_exportService(context.exportService)
    , m_exportDispatcher(context.exportDispatcher)
    , m_sceneManager(context.sceneManager)
    , m_sceneManager3D(context.sceneManager3D)
    , m_editService(context.editService)
    , m_layerManager(context.layerManager)
    , m_persistence(context.persistence)
    , m_captureService(context.captureService)
{
}

void ImportExportServiceSetup::setup(UiServices& uiServices)
{
    registerReaders();
    registerWriters();
    wireCallbacks();

    // 注入到 UI 服务集合。导出服务不进 UiServices：唯一的消费者
    // FileOperationRegistry 走 FileOperationConfig::exportService 单独注入。
    uiServices.persistence.importService = m_importService;
    // 视图导出服务：2D 与 3D 的「导出视图」命令都要用同一个实例，
    // 保证两次导出的落盘目录与命名规则一致。
    uiServices.view.captureService = m_captureService;

    connectProgressSignals();
}

void ImportExportServiceSetup::registerReaders()
{
    m_importDispatcher->registerReader(std::make_unique<DxfImportReader>());
    m_importDispatcher->registerReader(std::make_unique<SvgImportReader>());
    m_importDispatcher->registerReader(std::make_unique<PdfImportReader>());
    m_importDispatcher->registerReader(std::make_unique<StepImportReader>());
    m_importDispatcher->registerReader(std::make_unique<ObjImportReader>());
    m_importDispatcher->registerReader(std::make_unique<StlImportReader>());
    m_importDispatcher->registerReader(std::make_unique<PltImportReader>());
    // 新增导入格式：Adobe Illustrator (AI) 与 Unigraphics/NX (UG, 经 IGES)
    m_importDispatcher->registerReader(std::make_unique<AiImportReader>());
    m_importDispatcher->registerReader(std::make_unique<NativeImportReader>());
    m_importDispatcher->registerReader(std::make_unique<UgImportReader>());
    APR_DEBUGF("[ImportDispatcher] Registered %lld reader(s): %s",
        static_cast<long long>(m_importDispatcher->supportedExtensions().size()),
        m_importDispatcher->supportedExtensions().join(QLatin1String(", ")).toUtf8().constData());
}

void ImportExportServiceSetup::registerWriters()
{
    m_exportDispatcher->registerWriter(std::make_unique<DxfExportWriter>());
    m_exportDispatcher->registerWriter(std::make_unique<SvgExportWriter>());
    m_exportDispatcher->registerWriter(std::make_unique<PdfExportWriter>());
#ifdef BUILD_RASTER
    m_exportDispatcher->registerWriter(std::make_unique<BmpExportWriter>());
    m_exportDispatcher->registerWriter(std::make_unique<PngExportWriter>());
#endif
    m_exportDispatcher->registerWriter(std::make_unique<ObjExportWriter>());
    m_exportDispatcher->registerWriter(std::make_unique<StepExportWriter>());
    m_exportDispatcher->registerWriter(std::make_unique<NativeExportWriter>());
    APR_DEBUGF("[ExportDispatcher] Registered %lld writer(s): %s",
        static_cast<long long>(m_exportDispatcher->supportedExtensions().size()),
        m_exportDispatcher->supportedExtensions().join(QLatin1String(", ")).toUtf8().constData());
}

void ImportExportServiceSetup::wireCallbacks()
{
    // 配置导入服务
    m_importService->setDispatcher(m_importDispatcher);
    m_importService->setSceneManager(m_sceneManager);
    m_importService->setSceneManager3D(m_sceneManager3D);
    m_importService->setEditService(m_editService);

    // 注册 2D 图元工厂：Engine3D 的 FioEntityConverter 只构造 Mesh3D，
    // 2D 图元（Line/Arc/Circle/... ）委托给 Engine2D。组合根同时能看到两侧，
    // 这是打破 Engine3D → Engine2D 依赖的唯一注册点，必须在任何导入之前完成。
    Eg::FioEntityConverter::set2DEntityFactory(&Eg::convertFio2DEntity);

    // 注册导出侧的 2D 工厂：Engine3D 的 FioExportConverter 只读 Mesh3D，
    // 其余 2D 图元交给 Engine2D 反向映射成 IR。与导入侧同一注册点。
    Eg::FioExportConverter::set2DExportFactory(&Eg::convertFio2DExportEntity);

    // 注入图层管理器：DXF 等导入后按源图层表还原图层结构
    m_importService->setLayerManager(m_layerManager);
    wireCommonCallbacks(m_stateCenter, m_importService);

    m_importService->setDocumentPersistenceCallback(
        [persistence = m_persistence](const QString& filePath, int entityCount, const QString& workbenchId) {
            return DocumentPersistenceHelper::recordImport(persistence, filePath, entityCount, workbenchId);
        });

    // 配置导出服务
    m_exportService->setDispatcher(m_exportDispatcher);
    m_exportService->setSceneManager(m_sceneManager);
    m_exportService->setSceneManager3D(m_sceneManager3D);
    m_exportService->setPersistenceService(m_persistence);
    // .apr 保存必须带走图层表与硬件 Profile 值集；provider 每次在主线程现场读取，
    // 因为 HardwareProfileManager 是在本 setup() 之后才由 OperationRegistrar 注入的。
    m_exportService->setNativeMachiningSnapshotProvider(
        [layerManager = m_layerManager]() { return aprSetupCaptureMachiningSnapshot(layerManager); });
    wireCommonCallbacks(m_stateCenter, m_exportService);
}

void ImportExportServiceSetup::connectProgressSignals()
{
    // 导入进度 → 状态中心
    connectStartToBusy(m_stateCenter, m_importService, &ImportService::importStarted);
    connectFinishToBusy(
        m_stateCenter,
        m_importService,
        &ImportService::importFinished,
        [](const ImportResult& r) {
            return r.entityCount;
        },
        QCoreApplication::translate("ImportService", "Import completed: %1 entities"),
        QCoreApplication::translate("ImportService", "Import failed: %1"));

    // 导出进度 → 状态中心
    connectStartToBusy(m_stateCenter, m_exportService, &ExportService::exportStarted);
    connectFinishToBusy(
        m_stateCenter,
        m_exportService,
        &ExportService::exportFinished,
        [](const ExportResult& r) {
            return r.exportedEntityCount;
        },
        QCoreApplication::translate("ExportService", "Export completed: %1 entities"),
        QCoreApplication::translate("ExportService", "Export failed: %1"));
}
