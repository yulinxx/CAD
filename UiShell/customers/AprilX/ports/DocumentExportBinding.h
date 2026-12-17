#pragma once

#ifndef APRILX_WITH_CAD_APPLICATION
#define APRILX_WITH_CAD_APPLICATION 0
#endif

#if APRILX_WITH_CAD_APPLICATION

#include <functional>
#include <memory>

#include <QString>

#include "ports/DocumentSceneStore.h"
#include "Export/ExportContext.h"

class ExportDispatcher;
class ExportService;

namespace AprX
{
    // 单个文档的导出协调器：只持有本文档场景/图层，不接触持久化或最近文件。
    class DocumentExportBinding final : public IDocumentExportBinding
    {
    public:
        DocumentExportBinding(DocumentSceneContext& context, ExportDispatcher* dispatcher,
            std::function<NativeDocumentSnapshot()> snapshotProvider);
        ~DocumentExportBinding() override;

        void exportFile(const DocumentExportRequest& request,
            const std::function<void(bool, const QString&)>& completion) override;

        ExportService& service() { return *m_service; }

    private:
        DocumentSceneContext* m_context = nullptr;
        std::shared_ptr<ExportService> m_service;
    };
}

#endif  // APRILX_WITH_CAD_APPLICATION
