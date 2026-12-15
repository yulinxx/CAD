#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION
#include "ports/DocumentExportBinding.h"

#include <utility>

#include "Export/ExportService.h"

namespace AprX
{
    DocumentExportBinding::DocumentExportBinding(DocumentSceneContext& context,
        ExportDispatcher* dispatcher, std::function<NativeDocumentSnapshot()> snapshotProvider)
        : m_context(&context)
        , m_service(std::make_shared<ExportService>())
    {
        m_service->setDispatcher(dispatcher);
        // 只采集目标文档的图层/硬件快照；不设置 persistence，因此不会写历史或最近文件。
        m_service->setNativeMachiningSnapshotProvider(std::move(snapshotProvider));
    }

    DocumentExportBinding::~DocumentExportBinding() = default;

    void DocumentExportBinding::exportFile(const DocumentExportRequest& request,
        const std::function<void(bool, const QString&)>& completion)
    {
        if (!m_context || !m_service)
        {
            if (completion)
                completion(false, QStringLiteral("Export service is unavailable."));
            return;
        }

        if (request.threeD)
        {
#if BUILD_UI3D
            // 按发起维度注入唯一场景，禁止把 2D/3D 合并导出。
            m_service->setSceneManager3D(m_context->scene3D.get());
            m_service->setSceneManager(nullptr);
#else
            if (completion)
                completion(false, QStringLiteral("3D export is unavailable in this build."));
            return;
#endif
        }
        else
        {
            m_service->setSceneManager(m_context->scene2D.get());
            m_service->setSceneManager3D(nullptr);
        }

        ExportContext exportContext;
        exportContext.targetPath = request.filePath;
        exportContext.sourceDocumentId = m_context->documentId;
        exportContext.includeSelectionOnly = request.selectionOnly;
        ExportOptions options;
        options.overwrite = request.overwrite;

        // 服务由 weak_from_this 与主线程完成闭包保活；回调本身不能再捕获强引用，
        // 否则最后一个 shared_ptr 可能随 worker 闭包在后台线程释放并触发自 join。
        m_service->exportAsync(exportContext, options, [completion](const ExportResult& result) {
            if (completion)
                completion(result.success, result.message);
        });
    }
}

#endif  // APRILX_WITH_CAD_APPLICATION
